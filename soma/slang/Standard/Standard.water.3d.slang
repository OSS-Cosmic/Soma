#include "BindlessAccess.h"
#include "Constants.h"
import PerFrame.resource;
import SceneTypes;
import MaterialRaster;
import bindless;
import Volumetric.VolumetricFog; // froxel fog, falls back to Fog.slang
import Translucent.WaterCommon;
import Utils.Color.ColorHelpers;

[vk::binding(0,2)] Texture2D<float4> sceneColorInput;
[vk::binding(1,2)] Texture2D<float>  sceneDepthInput;
[vk::binding(2,2)] Texture2D<float4> waterReflectionInput;
[vk::binding(3,2)] SamplerState waterSampler;

struct WaterPush
{
    uint reflectionAvailable;
    uint refractionEnabled;
    uint reflectionEnabled;
    uint cubeMapTextureIndex;
    float4x4 reflectionViewProjection;
};
[vk::push_constant] WaterPush gPushConstants HPL_PUSH_CONSTANT_REGISTER;

struct I { float3 p:POSITION; float3 n:NORMAL; float4 t:TANGENT; float4 c:COLOR; float2 uv:TEXCOORD0; };
struct V { float3 p:POSITION; float2 uv:TEXCRD; float3 n:NORMAL; float3 t:TANGENT; float3 b:BITANGENT; float4 c:COLOR; nointerpolation uint id:OBJECTID; float4 h:SV_POSITION; };

public bool waterFinite(float x) { return x == x && abs(x) < 3.402823466e+37f; }
public float waterFiniteOr(float x, float fallback) { return waterFinite(x) ? x : fallback; }
public float3 waterSafeNormalize(float3 x, float3 fallback)
{
    float d=dot(x,x);
    return (waterFinite(d) && d>1.0e-12f) ? x*rsqrt(d) : fallback;
}
public float waterFresnelFinite(float edotN, float bias, float power)
{
    edotN=saturate(waterFiniteOr(edotN,0.0f)); bias=saturate(waterFiniteOr(bias,0.0f));
    power=max(waterFiniteOr(power,1.0f),0.0f);
    return saturate(bias+(1.0f-bias)*pow(max(1.0f-edotN,1.0e-6f),power));
}
public float waterReflectionFadeFinite(float viewZ, float start, float end)
{
    viewZ=waterFiniteOr(viewZ,0.0f); start=waterFiniteOr(start,0.0f); end=waterFiniteOr(end,0.0f);
    return end>0.0f && end>start ? 1.0f-saturate((viewZ-start)/(end-start)) : 1.0f;
}
public bool waterScreenUV(float2 uv)
{ return all(isfinite(uv)) && all(uv>=float2(0.0f)) && all(uv<=float2(1.0f)); }
public bool waterProjectReflectionUV(float3 p, float4x4 viewProjection, out float2 uv)
{
    float4 q=mul(viewProjection,float4(p,1.0f)); uv=float2(0.0f);
    if (!all(isfinite(q)) || q.w<=1.0e-6f) return false;
    uv=q.xy/q.w*float2(0.5f,-0.5f)+float2(0.5f); return waterScreenUV(uv);
}
public float3 waterCompose(float3 sampledScene, float3 surface, float3 reflected,
                           float fresnel, float visibility, float3 fogColor)
{
    // SOMA water_surface_frag: (refraction * surface + reflection * fresnel),
    // then fog, all in linear HDR scene units (computeStandardFog colour premultiplied).
    return waterSurfaceColor(sampledScene,surface,reflected,fresnel)*saturate(visibility)
         + max(fogColor,0.0f)/kSceneRadianceUnit;
}

[shader("vertex")]
V vsMain(I x,uint di:SV_InstanceID,uint bi:SV_StartInstanceLocation)
{
    uint id=di+bi; UniformObject o=BINDLESS_SCENE_OBJECTS(id);
    // SOMA water_surface_vtx vertex waves: world-position offset added to local y.
    x.p.y+=waterVertexWaveOffset(loadWaterMaterial(o.materialID),mul(o.modelMat,float4(x.p,1)).xyz,gPerFrame.afT);
    float3 p=mul(o.modelMat,float4(x.p,1)).xyz;
    float3 n=waterSafeNormalize(mul(transpose((float3x3)o.invModelMat),x.n),float3(0,1,0));
    float3 t0=mul((float3x3)o.modelMat,x.t.xyz); float3 b0=mul((float3x3)o.modelMat,cross(x.t.xyz,x.n)*x.t.w);
    V v; v.p=p; v.uv=mul(o.uvMat,float4(x.uv,0,1)).xy; v.id=id; v.c=x.c; v.n=n;
    v.t=waterSafeNormalize(t0-n*dot(n,t0),float3(1,0,0));
    float hand=dot(cross(v.t,n),b0)<0.0f?-1.0f:1.0f;
    v.b=waterSafeNormalize(cross(v.t,n)*hand,float3(0,0,1));
    v.h=mul(gPerFrame.projMat,mul(gPerFrame.viewMat,float4(p,1))); return v;
}

[shader("fragment")]
float4 psMain(V v):SV_TARGET0
{
    UniformObject o=BINDLESS_SCENE_OBJECTS(v.id); WaterMaterial w=loadWaterMaterial(o.materialID);
    if(o.dissolveAmount<=0.0f) discard;
    float2 uv=v.h.xy*gPerFrame.viewTexel; float2 distorted=uv;
    float3 eye=waterSafeNormalize(gPerFrame.posW-v.p,float3(0,1,0));
    float3 n=waterSafeNormalize(v.n,float3(0,1,0)); float3 t=waterSafeNormalize(v.t-n*dot(n,v.t),float3(1,0,0));
    float hand=dot(cross(t,n),v.b)<0.0f?-1.0f:1.0f; float3 b=waterSafeNormalize(cross(t,n)*hand,float3(0,0,1));
    float3 tangentNormal=float3(0,0,1);
    if (w.tex[1]!=kInvalidTextureIndex) {
        float3 wave=waterSafeNormalize(waterWaveNormalTangent(w,v.uv,ddx(v.uv),ddy(v.uv),gPerFrame.afT),float3(0,0,1));
        n=waterSafeNormalize(wave.x*t+wave.y*b+wave.z*n,n);
        tangentNormal=wave;
    }
    // SOMA transparency: shore fade against the scene depth behind the
    // surface, and the near-plane fade. It scales the surface colour, the
    // refraction offset and the reflection.
    float surfaceViewZ=min(mul(gPerFrame.viewMat,float4(v.p,1)).z,-1.0e-3f);
    float sceneZ=sceneDepthInput.SampleLevel(waterSampler,uv,0);
    float depthDiff=1.0e6f;
    if (isfinite(sceneZ) && sceneZ<1.0f)
        depthDiff=gPerFrame.zNear*gPerFrame.zFar/(gPerFrame.zFar-sceneZ*(gPerFrame.zFar-gPerFrame.zNear))+surfaceViewZ;
    float transparency=waterSurfaceTransparency(w,depthDiff,surfaceViewZ,gPerFrame.zNear);
    if (gPushConstants.refractionEnabled!=0u && (w.materialConfig&kMaterialFlagHasRefraction)!=0u) {
        float aspect=gPerFrame.viewTexel.y/gPerFrame.viewTexel.x;
        distorted=uv+waterRefractionOffset(tangentNormal.xy,w.refractionScale,surfaceViewZ,aspect,transparency);
        // Edge check: a nearer surface at the distorted sample is not refracted.
        if (!waterScreenUV(distorted) || sceneDepthInput.SampleLevel(waterSampler,distorted,0)<v.h.z-1.0e-3f) distorted=uv;
    }
    // Without refraction HPL3 uses a white background (authored colour 1).
    float3 scene = gPushConstants.refractionEnabled != 0u
        ? max(sceneColorInput.SampleLevel(waterSampler,distorted,0).rgb,0.0f)
        : float3(1.0f/kSceneRadianceUnit);
    float3 tint=float3(1.0f);
    if ((w.materialConfig&kMaterialFlagEnableDiffuse)!=0u && w.tex[0]!=kInvalidTextureIndex)
        tint=max(sampleBindless2D(w.tex[0],v.uv).rgb,0.0f);
    float3 surface=lerp(float3(1.0f),tint,transparency);
    // reflectionEnabled is the host's authored HasReflection setting; the
    // separate availability bit only says that a planar image was produced.
    float3 reflected=float3(0.0f); float fresnel=0.0f;
    if (gPushConstants.reflectionEnabled!=0u) {
        fresnel=waterFresnelFinite(dot(eye,n),w.frenselBias,w.frenselPow)*waterReflectionFadeFinite(-surfaceViewZ,w.reflectionFadeStart,w.reflectionFadeEnd);
        if (gPushConstants.cubeMapTextureIndex!=kInvalidTextureIndex)
            reflected=BINDLESS_TEXCUBE(NonUniformResourceIndex(gPushConstants.cubeMapTextureIndex)).SampleLevel(BINDLESS_MATERIAL_SAMPLER,reflect(-eye,n),0.0f).rgb/kSceneRadianceUnit;
        else if (gPushConstants.reflectionAvailable!=0u)
            // Reflection captures use the same viewport framing at reduced
            // resolution, sampled at the distorted position as in HPL3.
            reflected=max(waterReflectionInput.SampleLevel(waterSampler,distorted,0).rgb,0.0f);
        reflected*=transparency;
    }
    FogResult fog=computeStandardFog(v.p,gPerFrame.posW);
    return float4(waterCompose(scene,surface * fog.absorption,reflected * fog.absorption,fresnel,fog.visibility,fog.color),1.0f);
}
