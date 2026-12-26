#include "BindlessAccess.h"
#include "Constants.h"
#include "LightChange.h"   // light-grid count packing (count / saturated bit)
import PerFrame.resource;
import SceneTypes;
#include "../ForceField.slang"
import MaterialRaster;
import StandardLighting;
import Fog;
import bindless;
import BlendModes;
import TranslucentFade;
import ILight;
import Grid;               // light-grid cell lookup
import Brdf;
import RC.RcSample;
import Decal.DecalSurface;
import Utils.Color.ColorHelpers;

// Set 2 is owned by StandardTranslucentPass. The copy is made immediately
// before each refractive mesh, so it contains all preceding surfaces.
[vk::binding(0,2)] Texture2D<float4> sceneColorInput;
[vk::binding(4,2)] Texture2D<float> sceneDepthInput;
[vk::binding(5,2)] SamplerState sceneColorSampler;
// One physical probe per AffectedByLightLevel object (cStandardLightLevelProbes).
[vk::binding(80,2)] StructuredBuffer<LightProbeResult> gLightLevelProbes;
// Lights are the world's light buffers (kWorldSet), the same ones the
// ray-traced translucent pass reads.

struct I { float3 p:POSITION; float3 n:NORMAL; float4 t:TANGENT; float4 c:COLOR; float2 uv:TEXCOORD0; };
struct V { float3 viewPos:VIEWPOS; float2 uv:TEXCRD; float3 n:NORMAL; float3 t:TANGENT; float3 b:BITANGENT; float4 c:COLOR; nointerpolation uint objectId:OBJECTID; float4 posH:SV_POSITION; };
// Kept in lockstep with StandardTranslucentPass.cpp.
// reflectionOnly bit 0 selects the legacy UseIlluminationTrans additive pass;
// bits 1..7 are cGraphics::translucentDebugMask (debug window term toggles);
// bit 8 says the world light grid is valid this frame.
// clipPlane is the half-space the planar water reflection keeps. A zero normal
// disables it, which is what the main viewport passes.
// Scalars only: a float4 would be 16-aligned on some backends and move away
// from the tightly packed C++ offsets.
struct Push { uint blendMode; float sceneAlpha; uint refractive; uint lightProbeIndex; uint reflectionOnly;
    float clipPlaneA; float clipPlaneB; float clipPlaneC; float clipPlaneD;
    // Depth of field split, see translucentFocusWeight.
    float focusEnd; float focusScale;
    property float4 clipPlane { get { return float4(clipPlaneA, clipPlaneB, clipPlaneC, clipPlaneD); } } };
[vk::push_constant] Push gPushConstants HPL_PUSH_CONSTANT_REGISTER;

// Additive refracting glass: lit as standardProbeLit, and its Fresnel is an HDR
// multiplier.
bool standardLitGlass(uint cfg)
{
    const uint flags=kMaterialFlagAffectedByLightLevel|kMaterialFlagHasRefraction;
    return (cfg&flags)==flags && gPushConstants.blendMode==kBlendModeAdd;
}

// Surfaces whose RGB takes the probe's light as retail Lit does. The remaining
// additive draws and MulX2 keep the scalar light level.
bool standardProbeLit(uint cfg)
{
    return standardLitGlass(cfg)||((cfg&kMaterialFlagAffectedByLightLevel)!=0u&&
        (gPushConstants.blendMode==kBlendModeAlpha||gPushConstants.blendMode==kBlendModePremulAlpha));
}

// Light level facing `normal`: the probe's average plus its directional terms,
// weighted like half-Lambert. The moment is never longer than the integral, so
// the far side of a single lamp reaches zero without going negative, and the
// mean over all normals stays the integral.
float standardLightLevel(uint probe, float3 normal)
{
    if (probe == kLightLevelProbeNone) return 1.0f;
    if (probe == kLightLevelProbePending) return 0.0f;
    float3 rgb = gLightLevelProbes[probe].irradiance
               + normal.x * gLightLevelProbes[probe+1u].irradiance
               + normal.y * gLightLevelProbes[probe+2u].irradiance
               + normal.z * gLightLevelProbes[probe+3u].irradiance;
    rgb = select(isfinite(rgb), max(rgb, 0.0f), float3(0));
    return saturate(linearToSRGB(max(rgb.x, max(rgb.y, rgb.z))));
}

// Retail Lit evaluates the RGB probe on the geometric world normal. The
// first two bands of the clamped cosine are 1/4 + (N dot L)/2. Convert
// Lambertian irradiance to authored linear units before blend encoding.
float3 standardSurfaceLighting(uint probe, float3 normal)
{
    if (probe == kLightLevelProbeNone) return float3(1);
    if (probe == kLightLevelProbePending) return float3(0);
    float3 integral = gLightLevelProbes[probe].irradiance;
    float3 moment = normal.x * gLightLevelProbes[probe+1u].irradiance
                  + normal.y * gLightLevelProbes[probe+2u].irradiance
                  + normal.z * gLightLevelProbes[probe+3u].irradiance;
    float3 lit = (0.25f * integral + 0.5f * moment) * (kSceneRadianceUnit / 3.14159265f);
    return select(isfinite(lit), max(lit, 0.0f), float3(0));
}

float3 safeN(float3 x, float3 fallback)
{
    float d=dot(x,x);
    return isfinite(d)&&d>1.0e-12f&&d<1.0e30f ? x*rsqrt(d) : fallback;
}

[shader("vertex")]
V vsMain(I x, uint drawInst:SV_InstanceID, uint baseInst:SV_StartInstanceLocation)
{
    uint id=drawInst+baseInst; UniformObject o=BINDLESS_SCENE_OBJECTS(id);
    x.p += vertexMotionOffset(o,x.p,x.uv.xy,false);
    float3 pW=mul(o.modelMat,float4(x.p,1)).xyz;
    float3x3 modelLinear=(float3x3)o.modelMat;
    float3x3 normalW=transpose((float3x3)o.invModelMat);
    V v; v.viewPos=mul(gPerFrame.viewMat,float4(pW,1)).xyz;
    v.posH=mul(gPerFrame.projMat,float4(v.viewPos,1));
    v.uv=mul(o.uvMat,float4(x.uv,0,1)).xy; v.c=x.c; v.objectId=id;
    v.n=safeN(mul(normalW,x.n),float3(0,0,1));
    float3 authoredTangentW=mul(modelLinear,x.t.xyz);
    float3 authoredBitangentW=mul(modelLinear,cross(x.t.xyz,x.n)*x.t.w);
    v.t=safeN(authoredTangentW-v.n*dot(v.n,authoredTangentW),standardOrthoTangent(v.n));
    v.b=safeN(authoredBitangentW-v.n*dot(v.n,authoredBitangentW),standardOrthoTangent(v.n));
    return v;
}

float3 materialNormalW(V v,TranslucentMaterial m)
{
    float3 n=safeN(v.n,float3(0,0,1));
    if ((m.materialConfig&kMaterialFlagEnableNormal)!=0u&&m.tex[1]!=kInvalidTextureIndex)
    {
        float3 t=safeN(v.t-n*dot(n,v.t),standardOrthoTangent(n));
        float handedness=dot(cross(t,n),v.b)<0.0f?-1.0f:1.0f;
        float3 b=safeN(cross(t,n)*handedness,standardOrthoTangent(n));
        float3 mn=decodeNormalMap(sampleBindless2D(m.tex[1],v.uv),m.materialConfig);
        n=safeN(mn.x*t+mn.y*b+mn.z*n,n);
    }
    return n;
}

// LitDiffuse applies to alpha-blended translucents only, as in the ray-traced
// translucent pass.
bool standardTranslucentLitDiffuse(TranslucentMaterial m)
{
    return (m.materialConfig&kMaterialFlagLitDiffuse)!=0u&&
        (gPushConstants.blendMode==kBlendModeAlpha||gPushConstants.blendMode==kBlendModePremulAlpha);
}

// Irradiance (albedo-demodulated, scene scale) from every world light,
// unshadowed: the ray-traced pass's translucentDiffuseLighting without the
// shadow ray.
// Push reflectionOnly bit 8: LightGridBuildPass filled the world light grid
// this frame (cStandardTranslucentPass::SetLightGrid).
static const uint kTransPushLightGrid=1u<<8u;
static const uint kTransPushCascadeLights=1u<<9u; // the cascades' lists instead
// Packed grid light id: top 2 bits type, low 30 bits slot (Scene.slang
// packLightId; same constants as StandardLightResolve.h).
static const uint kTransLightSlotBits=30u;
static const uint kTransLightTypePoint=0u;
static const uint kTransLightTypeSpot=1u;
static const uint kTransLightTypeArea=2u;

#define TRANS_SHADE_LIGHT(l) \
    if((l).radius>0.0f&&(l).sample(p,footprint,ls)) \
        irradiance+=ls.Li*max(dot(n,ls.dir),0.0f)*evalDiffuseDemodulated(n,V,ls.dir,kDefaultDiffuseRoughness);

float3 transLighting(float3 p,float3 n,float footprint)
{
    float3 V=safeN(gPerFrame.posW-p,n);
    float3 irradiance=float3(0);
    LightSample ls;
    // Debug bit 3 (cost probe): no direct light at all.
    const bool noDirect=((gPushConstants.reflectionOnly>>1)&8u)!=0u;
    // Local lights through the frame's light grid, as the opaque resolve does:
    // only the lights whose reach touches this cell. A saturated cell, or a
    // point outside the grid, takes every light, so the sum is exact.
    const int3 gridCell=gridCellPos(p,gPerFrame.lightGridOriginW,kLightGridUnit);
    bool useGrid=(gPushConstants.reflectionOnly&kTransPushLightGrid)!=0u&&
                 gridCellValid(gridCell,kLightGridDim);
    uint gridFlat=0u,gridCount=0u;
    if(useGrid)
    {
        gridFlat=gridFlattenCellIndex(gridCell,kLightGridDim);
        const uint packed=BINDLESS_LIGHT_GRID_COUNT(gridFlat);
        gridCount=min(lightGridUnpackCount(packed),kLightsPerCellMax);
        useGrid=!lightGridUnpackSaturated(packed);
    }
    const bool cascadeLists=(gPushConstants.reflectionOnly&kTransPushCascadeLights)!=0u;
    RcLightList cascadeList={};
    if(cascadeLists)
    {
        cascadeList=rcLightList(p,0u);
        gridCount=cascadeList.count;
        useGrid=!cascadeList.full;
    }
    if(noDirect)
    {
    }
    else if(useGrid)
    {
        for(uint k=0u;k<gridCount;++k)
        {
            uint slot,type;
            if(cascadeLists)
            {
                // An index over points, spots, areas.
                const uint index=cascadeList.at(k);
                const uint np=gPerFrame.pointLightCount,ns=gPerFrame.spotLightCount;
                type=index<np?kTransLightTypePoint:index<np+ns?kTransLightTypeSpot:kTransLightTypeArea;
                slot=index-(index<np?0u:index<np+ns?np:np+ns);
            }
            else
            {
                const uint id=BINDLESS_LIGHT_GRID_LIST(gridFlat*kLightsPerCellMax+k);
                slot=id&((1u<<kTransLightSlotBits)-1u);
                type=id>>kTransLightSlotBits;
            }
            if(type==kTransLightTypePoint){PointLight l=gPointLights[slot];TRANS_SHADE_LIGHT(l)}
            else if(type==kTransLightTypeSpot){SpotLight l=gSpotLights[slot];TRANS_SHADE_LIGHT(l)}
            else if(type==kTransLightTypeArea){RectLight l=gAreaLights[slot];TRANS_SHADE_LIGHT(l)}
        }
    }
    else
    {
    for(uint i=0u;i<gPerFrame.pointLightCount;i++)
    {
        PointLight l=gPointLights[i];
        if(l.radius>0.0f&&l.sample(p,footprint,ls))
            irradiance+=ls.Li*max(dot(n,ls.dir),0.0f)*evalDiffuseDemodulated(n,V,ls.dir,kDefaultDiffuseRoughness);
    }
    for(uint i=0u;i<gPerFrame.spotLightCount;i++)
    {
        SpotLight l=gSpotLights[i];
        if(l.radius>0.0f&&l.sample(p,footprint,ls))
            irradiance+=ls.Li*max(dot(n,ls.dir),0.0f)*evalDiffuseDemodulated(n,V,ls.dir,kDefaultDiffuseRoughness);
    }
    for(uint i=0u;i<gPerFrame.areaLightCount;i++)
    {
        RectLight l=gAreaLights[i];
        if(l.radius>0.0f&&l.sample(p,footprint,ls))
            irradiance+=ls.Li*max(dot(n,ls.dir),0.0f)*evalDiffuseDemodulated(n,V,ls.dir,kDefaultDiffuseRoughness);
    }
    }
    // Directional lights reach everywhere and are not binned in the grid.
    for(uint i=0u;i<gPerFrame.directionalLightCount&&!noDirect;i++)
    {
        DirectionalLight l=gDirectionalLights[i];
        if(l.radius>0.0f&&l.sample(p,footprint,ls))
            irradiance+=ls.Li*max(dot(n,ls.dir),0.0f)*evalDiffuseDemodulated(n,V,ls.dir,kDefaultDiffuseRoughness);
    }
    // Indirect: shared world-space irradiance, in the same demodulated units.
    irradiance+=rcIndirect(p,n);
    return irradiance;
}
#undef TRANS_SHADE_LIGHT

float fresnel(float e,float bias,float power,uint cfg)
{
    float value=bias+(1.0f-bias)*pow(max(1.0f-e,1.0e-6f),power);
    // Retail uses an HDR multiplier here. Theta's glass authors a bias of 5.
    return standardLitGlass(cfg) ? max(value,0.0f) : saturate(value);
}

// Refractive draws use a blend-disabled pipeline, so the prepared, encoded
// source is composed here against the per-draw scene copy with the legacy
// fixed-function rule of its blend mode.
float3 standardTranslucentRefractionCompose(uint blendMode,float3 source,float alpha,float3 refracted)
{
    if (blendMode==kBlendModeAdd)
        return source+refracted;
    if (blendMode==kBlendModeMul)
        return source*refracted;
    if (blendMode==kBlendModeMulX2)
        return 2.0f*source*refracted;
    if (blendMode==kBlendModeAlpha||blendMode==kBlendModePremulAlpha)
        return source+refracted*(1.0f-alpha);
    return refracted;
}

// Legacy refraction direction: RefractionNormals (forced on without a normal
// map) bends by the view-space surface normal; otherwise by the raw
// tangent-space normal-map sample.
float2 standardTranslucentRefractionDirection(V v,TranslucentMaterial m,uint cfg,float3 n)
{
    bool hasNormalMap=(cfg&kMaterialFlagEnableNormal)!=0u&&m.tex[1]!=kInvalidTextureIndex;
    if((cfg&kMaterialFlagUseRefractionNormals)==0u&&hasNormalMap)
        return decodeNormalMap(sampleBindless2D(m.tex[1],v.uv),cfg).xy;
    return safeN(mul((float3x3)gPerFrame.viewMat,n),float3(0,0,1)).xy;
}

// SOMA cube reflection (deferred_transparent_frag UseEnvMap): environment
// colour (cube alpha applied) times fReflectMul = mix(fresnel, rim, rim),
// with eDotN = max(|dot|, 0.05).
bool standardTranslucentEnvironment(V v,TranslucentMaterial m,uint cfg,float3 n,
    out float3 env,out float reflectMul)
{
    env=float3(0.0f);reflectMul=0.0f;
    if((cfg&kMaterialFlagEnableCubeMap)==0u||m.cubeMapTextureIndex==kInvalidTextureIndex)
        return false;
    float3 nV=safeN(mul((float3x3)gPerFrame.viewMat,n),float3(0,0,1));float3 eye=safeN(v.viewPos,nV);
    const uint dbg=gPushConstants.reflectionOnly>>1;
    reflectMul=(dbg&4u)!=0u?0.0f:fresnel(max(abs(dot(-eye,nV)),0.05f),m.frenselBias,m.frenselPow,cfg);
    float3 dirW=mul((float3x3)gPerFrame.invViewRotationMat,reflect(eye,nV));
    float4 sampled=BINDLESS_TEXCUBE(NonUniformResourceIndex(m.cubeMapTextureIndex)).Sample(BINDLESS_MATERIAL_SAMPLER,dirW);
    env=sRGBToLinear(sampled.rgb);
    if((cfg&kMaterialFlagEnableCubeMapAlpha)!=0u&&m.tex[7]!=kInvalidTextureIndex){float4 ea=sampleBindless2D(m.tex[7],v.uv);env*=(cfg&kMaterialFlagIsCubeMapAlphaSingleChannel)!=0u?ea.r:ea.a;}
    if(m.rimLightMul>0.0f&&(dbg&2u)==0u)
    {
        float rim=min(1.0f,pow(max((1.0f-abs(nV.z))*0.95f,1.0e-6f),m.rimLightPow)*m.rimLightMul);
        reflectMul=lerp(reflectMul,rim,rim);
    }
    if((dbg&1u)!=0u)reflectMul=0.0f;
    return true;
}

// SOMA env-map term: reflection * fReflectMul * alpha * vertex colour, tinted
// by fog, as an additive radiance source in scene units. Added after the
// refraction compose, or in the separate additive pass when not refractive;
// it never enters a Mul/MulX2 multiplier.
float3 standardTranslucentReflection(float3 env,float reflectMul,float opacity,float3 vertexColor,
                                     FogResult fog,float fogWeight)
{
    float3 r=env*reflectMul*saturate(opacity)*max(vertexColor,0.0f);
    return translucentApplyReflectionFog(r * fog.absorption,fog.visibility,fog.color,fogWeight)/kSceneRadianceUnit;
}

[shader("pixel")]
float4 psMain(V v):SV_TARGET0
{
    UniformObject o=BINDLESS_SCENE_OBJECTS(v.objectId);TranslucentMaterial m=loadTranslucentMaterial(o.materialID);
    if(o.dissolveAmount<=0.0f)discard;
    float3 worldPos=mul(gPerFrame.invViewMat,float4(v.viewPos,1)).xyz;
    if(any(gPushConstants.clipPlane.xyz!=0.0f)&&dot(gPushConstants.clipPlane.xyz,worldPos)+gPushConstants.clipPlane.w<0.0f)discard;
    uint cfg=m.materialConfig;float4 source=float4(0,0,0,1);
    if ((cfg&kMaterialFlagEnableDiffuse)!=0u&&m.tex[0]!=kInvalidTextureIndex)
    {
        if(gPushConstants.blendMode==kBlendModeAdd&&(cfg&kMaterialFlagSmoothHalo)!=0u)source=smoothHaloLinearSample(v.uv,v.c);
        else source=translucentLinearSample(sampleBindless2D(m.tex[0],v.uv),v.c,gPushConstants.blendMode,(cfg&kMaterialFlagDiffuseIsMask)!=0u);
    }
    bool dissolve=o.dissolveAmount<1.0f||(cfg&(kMaterialFlagEnableDissolveAlpha|kMaterialFlagUseDissolveFilter))!=0u;
    if(dissolve)
    {
        float d=BINDLESS_DISSOLVE_MAP.SampleLevel(BINDLESS_MATERIAL_SAMPLER,v.uv,0).r;
        if((cfg&kMaterialFlagEnableDissolveAlpha)!=0u)
        {
            d=d*0.25f+0.75f;
            float da=1.0f;
            if(m.tex[6]!=kInvalidTextureIndex)da=sampleBindless2DLevel(m.tex[6],v.uv,0).r;
            d-=0.25f-da*0.25f;
        }
        else d=d*0.5f+0.5f;
        if(d-(1.0f-o.dissolveAmount*source.a)*0.5f<0.5f)discard;
    }
    // Clear glass authors a diffuse alpha of 0 and shows only its reflection, so
    // texture alpha never rejects a cube-mapped surface (retail UseEnvMap).
    const bool reflective=(cfg&kMaterialFlagEnableCubeMap)!=0u&&m.cubeMapTextureIndex!=kInvalidTextureIndex;
    if((source.a<=0.0f&&!reflective)||!isfinite(source.a))discard;
    float3 p=worldPos;
    float3 n=materialNormalW(v,m);
    // Derivatives precede the divergent light loops.
    float footprint=max(length(ddx(p)),length(ddy(p)));
    if(!isfinite(footprint))footprint=0.0f;
    const bool litDiffuse=standardTranslucentLitDiffuse(m);
    // Fog tints the prepared source per blend mode (translucentApplyFog).
    FogResult fog=computeFog(p,gPerFrame.posW, true);
    float opacity=gPushConstants.sceneAlpha;
    // SOMA AngleFadeActive / SoftParticleActive.
    if(translucentHasAngleFade(m))
        opacity*=translucentAngleFade(v.n,gPerFrame.posW-p);
    if(translucentHasSoftFade(m))
    {
        float sceneZ=sceneDepthInput.Load(int3(int2(v.posH.xy),0)).r;
        float sceneLinear=translucentLinearDepth(sceneZ,gPerFrame.zNear,gPerFrame.zFar,gPerFrame.orthographicCamera!=0u);
        opacity*=translucentSoftFade(m,-v.viewPos.z,sceneLinear,source.a*opacity,gPerFrame.zNear);
    }
    if(litDiffuse)
        source.rgb*=transLighting(p,n,footprint)*max(m.litDiffuseScale,0.0f);
    float ll=1.0f;
    float3 probeLight=float3(1);
    const bool selfLit=(cfg&kMaterialFlagSelfLitDiffuse)!=0u;
    if (standardProbeLit(cfg)&&!litDiffuse)
    {
        probeLight=standardSurfaceLighting(gPushConstants.lightProbeIndex,safeN(v.n,n));
        if(!selfLit)source.rgb*=probeLight;
    }
    else if ((cfg&kMaterialFlagAffectedByLightLevel)!=0u&&!litDiffuse)
    {
        probeLight=float3(standardLightLevel(gPushConstants.lightProbeIndex,safeN(v.n,n)));
        if(!selfLit)ll=probeLight.x;
    }
    float3 env;float envReflectMul;
    const bool hasEnvironment=standardTranslucentEnvironment(v,m,cfg,n,env,envReflectMul);
    // SOMA lights the reflection with the object's light probe
    // (vReflectionColor.xyz *= vEnvMapLit): a dark room dims its glass.
    env*=probeLight;
    const float focus=(cfg&kMaterialFlagIgnoresDepthOfField)!=0u?1.0f
        :translucentFocusWeight(-v.viewPos.z,gPushConstants.focusEnd,gPushConstants.focusScale);
    if((gPushConstants.reflectionOnly&1u)!=0u)
    {
        // Legacy UseIlluminationTrans pass: the object is drawn again with
        // additive blending and only the cube reflection and rim terms.
        if(!hasEnvironment)discard;
        float3 reflection=standardTranslucentReflection(env,envReflectMul,opacity*focus,v.c.rgb,fog,m.fogWeight);
        if(!all(isfinite(reflection)))discard;
        return float4(reflection,1.0f);
    }
    // Unlit authored colour goes to scene units; lit radiance is already on
    // that scale (as in the ray-traced translucent pass). Then SOMA's fog tint.
    float4 modulated=applyBlendModulation(gPushConstants.blendMode,source,opacity,ll);
    if(!litDiffuse)modulated=encodeStandardBlendSource(gPushConstants.blendMode,modulated);
    modulated.rgb=translucentApplyFog(gPushConstants.blendMode,modulated.rgb * fog.absorption,fog.visibility,fog.color,m.fogWeight);
    float4 out=encodeBlendOutputLinear(gPushConstants.blendMode,modulated);
    // World decals on glass and screens. Only the coverage blends have a
    // premultiplied output to stack them on.
    if((o.decalList&0xFFu)!=0u&&
        (gPushConstants.blendMode==kBlendModeAlpha||gPushConstants.blendMode==kBlendModePremulAlpha))
    {
        float3 toCamera=gPerFrame.posW-p;
        float3 faceN=safeN(v.n,float3(0,0,1));
        DecalTranslucentLayer decals=decalGatherTranslucent(o.decalList,p,faceN,gPerFrame.posW,footprint,-v.viewPos.z);
        if(decals.touched)
        {
            float3 irradiance=float3(0);
            if(decals.needsLighting())
                irradiance=transLighting(p,dot(faceN,toCamera)<0.0f?-faceN:faceN,footprint);
            out=decalComposeTranslucent(decals,out,irradiance,fog.absorption);
        }
    }
    if((out.a<=0.0f&&!reflective)||!isfinite(out.a))discard;
    if(!all(isfinite(out.rgb)))discard;
    // After the decals, so they fade with the surface that carries them.
    out=translucentFadeEncoded(gPushConstants.blendMode,out,focus);
    if(gPushConstants.refractive!=0u)
    {
        // The copy was taken immediately before this draw, so the undistorted
        // sample is exactly the destination the hardware blend would have read.
        float2 undistortedUV=v.posH.xy*gPerFrame.viewTexel;
        float2 uv=undistortedUV;
        if((cfg&kMaterialFlagHasRefraction)!=0u)
        {
            float2 dir=standardTranslucentRefractionDirection(v,m,cfg,n);
            // Legacy distance falloff; view-space +Y is up while texture V
            // grows down under the flipped viewport.
            float invDist=min(1.0f/max(-v.viewPos.z,1.0e-3f),3.0f);
            const float bend=(cfg&kMaterialFlagRefractionAlphaBlend)!=0u?saturate(source.a*opacity):1.0f;
            uv+=float2(dir.x,-dir.y)*m.refractionScale*invDist*bend;
            if(!all(isfinite(uv))||any(uv<float2(0))||any(uv>float2(1)))
                uv=undistortedUV;
            else if((cfg&kMaterialFlagUseRefractionEdgeCheck)!=0u)
            {
                // Both values are device-depth values. A nearer occluder at the
                // distorted sample must not bleed into the surface.
                float sceneZ=sceneDepthInput.SampleLevel(sceneColorSampler,uv,0);
                if(!isfinite(sceneZ)||sceneZ<v.posH.z-1.0e-3f)
                    uv=undistortedUV;
            }
        }
        float3 refracted=sceneColorInput.SampleLevel(sceneColorSampler,uv,0).rgb;
        if(focus<1.0f)
            refracted=lerp(sceneColorInput.SampleLevel(sceneColorSampler,undistortedUV,0).rgb,refracted,focus);
        if(!all(isfinite(refracted)))discard;
        float3 composed=standardTranslucentRefractionCompose(gPushConstants.blendMode,out.rgb,out.a,refracted);
        if(hasEnvironment)
            composed+=standardTranslucentReflection(env,envReflectMul,opacity*focus,v.c.rgb,fog,m.fogWeight);
        if(!all(isfinite(composed)))discard;
        return float4(composed,1.0f);
    }
    return out;
}
