#pragma once
#include "HostDefinitions.h"
// SceneTypes is the canonical Slang home for the SHARED_CONST capacity /
// grid / counter-slot constants declared in Constants.h. Setting
// HPL_DEFINE_SHARED_CONSTS makes Constants.h emit them here; other Slang
// modules that need them `import SceneTypes` instead of re-#including.
#define HPL_DEFINE_SHARED_CONSTS
#include "Constants.h"
#undef HPL_DEFINE_SHARED_CONSTS

HOST_NAMESPACE_BEGIN

// -----------------------------------------------------------------------------
// Type discriminators. Every Light/Material struct stores its discriminator
// in `type` at offset 0, so any consumer can read the first 4 bytes of a
// record to identify its concrete kind without knowing which buffer it came
// from. This is the contract the ILight interface, the Material.slang loaders,
// and the light-grid build / NEE sampling loops rely on.
// -----------------------------------------------------------------------------


// -----------------------------------------------------------------------------
// Scalar-layout point light. `type` discriminator at offset 0 (ILight contract).
// `intensity` is the light's radiance (Falcor LightData semantics — the
// authored engine radius uploads verbatim in cWorld's light upload, no
// scale knobs; color already carries brightness). The radiance falloff
// (interface.slang) is a plain WINDOWLESS inverse-square, so intensity only sets
// brightness there; the reach cutoff (reach² = maxChannel(color)·intensity /
// kLightRadianceFloor − kPointLightSourceRadiusSq) lives solely in
// LightGridBuildPass binning. `color` is the linear diffuse
// colour. `goboTextureIndex` points into
// textures_cube[] (set 0, binding 1); when set, sample the cube in light-local
// space using the worldToLight* rows — the rows of the light's world rotation (R).
// `float3x3(worldToLightX, worldToLightY, worldToLightZ)` is R itself, so
// world-to-light is mul(d, that) = R^T d (tube and box lights, ILight.slang);
// point lights keep mul(that, d) = R d, as retail cube gobos expect.
// -----------------------------------------------------------------------------
SLANG_PUBLIC struct PointLight {
    SLANG_PUBLIC uint  emissionProfileIndex;
    SLANG_PUBLIC uint  goboTextureIndex;
    SLANG_PUBLIC float3  position;
    SLANG_PUBLIC float intensity;                    // luminous power (CPU-derived)
    SLANG_PUBLIC float3  color;
    SLANG_PUBLIC float3  worldToLightX;
    SLANG_PUBLIC float3  worldToLightY;
    SLANG_PUBLIC float3  worldToLightZ;
    SLANG_PUBLIC float radius;                       // CPU-precomputed light-grid bin reach (world units); 0 ⇒ skip
    SLANG_PUBLIC float sourceRadius;                 // physical source radius (world units); 0 ⇒ hard shadow. Penumbra.
    SLANG_PUBLIC uint  shadowEnabled;                // 0 or 1 — gate the NEE shadow ray (GetCastShadows)
    SLANG_PUBLIC float prevPower;                    // last frame's power (LightChange.h); 0 ⇒ was dark / hole
    SLANG_PUBLIC float prevRadius;                   // last frame's grid reach; 0 ⇒ was skipped
    SLANG_PUBLIC float specularScale;                // legacy diffuse-colour alpha: highlight amount, 0 = no specular
    SLANG_PUBLIC float falloff;                      // retail HPL3 falloff exponent: pow(1 - d/radius, falloff), = 2 * FalloffPow
    SLANG_PUBLIC float3  maskCenter;                 // retail light mask box (world AABB) centre
    SLANG_PUBLIC float3  maskHalfExtent;             // half size; x <= 0 => no mask. Lit only inside the box.
    SLANG_PUBLIC float3  bounceColor;                // recent peak, flicker ignored (iLight::GetSteadyLight): bounce shading
    SLANG_PUBLIC float bounceIntensity;              //   so radiance-cascade GI ignores flicker
    SLANG_PUBLIC float bounceRadius;                 //   steady reach; 0 ⇒ no bounce
    // Cylinder (tube) light: the emitter is the segment position ± axis·sourceLength/2
    // (a capsule of sourceRadius). 0 ⇒ an ordinary point light. Shading, the reach and
    // the shadow source all measure from the closest point on that segment.
    // Emitter ownership: the owning mesh's emitter id (cMeshEntity::GetEmitterOwnerId),
    // 0 = none. A path-tracer bounce ray that hits a mesh with the same
    // UniformObject.emitterOwnerId (the lamp's own bulb/shade) continues
    // analytically to this light's emitter shape instead of stopping at the mesh.
    SLANG_PUBLIC uint  ownerId;
    // Emitter shape, a tagged union: `shape` bits 0-3 = kPointShapeSphere /
    // Capsule / Box, bit 4 = kPointShapeCapEnds (capsule), bit 5 =
    // kPointShapeProfile2D (capsule: emissionProfileIndex is a 2D capsule map). The block below means
    // what the tag says (read it through ILight.slang's PointLight accessors):
    //   capsule: shapeAxisX = unit segment direction (light local +X),
    //            shapeExtent.x = half length (radius is sourceRadius)
    //   box:     shapeAxisX / shapeAxisY = unit local X / Y (Z = cross),
    //            shapeExtent = half extents along X / Y / Z
    //   sphere:  unused (radius is sourceRadius)
    SLANG_PUBLIC uint  shape;
    SLANG_PUBLIC float3  shapeAxisX;
    SLANG_PUBLIC float3  shapeAxisY;
    SLANG_PUBLIC float3  shapeExtent;
    // LightExclude areas naming this light: (offset << 8) | count into
    // gLightExcludeBoxes; 0 = none (LightExclude.h).
    SLANG_PUBLIC uint  excludeList;
};

// Scalar-layout spot light. `intensity` = luminous power (same convention as
// PointLight; bin reach derived from the radiance floor in-shader — see PointLight
// above). The shader uses the windowless inverse-square radial falloff plus an
// angular cone term. Carries
// the cone forward + pre-baked cos(angle/2), an optional projected gobo, a
// shadow bit, and the light's view-projection matrix (gobo / future shadow-map
// UVs).
SLANG_PUBLIC struct SpotLight {
    SLANG_PUBLIC uint  emissionProfileIndex;
    SLANG_PUBLIC uint  goboTextureIndex;
    SLANG_PUBLIC float3  position;
    SLANG_PUBLIC float intensity;                    // luminous power (CPU-derived)
    SLANG_PUBLIC float3  direction;                    // world-space outward forward
    SLANG_PUBLIC float cosOuterAngle;                // cos(GetFOV() * 0.5)
    SLANG_PUBLIC float3  color;
    SLANG_PUBLIC uint  shadowEnabled;                // 0 or 1
    SLANG_PUBLIC float4x4  viewProjection;               // light-space ViewProj for gobo UVs
    SLANG_PUBLIC float radius;                       // CPU-precomputed light-grid bin reach (world units); 0 ⇒ skip
    SLANG_PUBLIC float sourceRadius;                 // physical source radius (world units); 0 ⇒ hard shadow. Penumbra.
    SLANG_PUBLIC float prevPower;                    // last frame's power (LightChange.h); 0 ⇒ was dark / hole
    SLANG_PUBLIC float prevRadius;                   // last frame's grid reach; 0 ⇒ was skipped
    SLANG_PUBLIC float specularScale;                // legacy diffuse-colour alpha: highlight amount, 0 = no specular
    SLANG_PUBLIC float falloff;                      // retail HPL3 falloff exponent: pow(1 - d/radius, falloff), = 2 * FalloffPow
    SLANG_PUBLIC float3  maskCenter;                 // retail light mask box (world AABB) centre
    SLANG_PUBLIC float3  maskHalfExtent;             // half size; x <= 0 => no mask. Lit only inside the box.
    SLANG_PUBLIC float nearClip;                     // NearClipPlane (world units): unlit in front of it; shadows start there
    SLANG_PUBLIC float spotFalloffPow;               // retail SOMA cone edge exponent over projected UV; 0 => smoothstep cone (Amnesia)
    SLANG_PUBLIC float3  bounceColor;                // recent peak, flicker ignored (iLight::GetSteadyLight): bounce shading
    SLANG_PUBLIC float bounceIntensity;              //   so radiance-cascade GI ignores flicker
    SLANG_PUBLIC float bounceRadius;                 //   steady reach; 0 ⇒ no bounce
    SLANG_PUBLIC uint  ownerId;                      // owning mesh emitter id, 0 = none (see PointLight.ownerId)
    // LightExclude areas naming this light: (offset << 8) | count into
    // gLightExcludeBoxes; 0 = none (LightExclude.h).
    SLANG_PUBLIC uint  excludeList;
    SLANG_PUBLIC float goboAnimStart;                // GoboAnimStartTime: seconds an animated gobo runs ahead
    SLANG_PUBLIC uint  handheld;                     // 1: at the player's eye; never brighter than the retail falloff
};

// Scalar-layout rectangular area light, modeled on Unreal's Rect Light. The
// emitter is a width×height rectangle centered at `position`, lying in the local
// Y–Z plane: `right` (local +Y, source-width axis), `up` (local +Z, source-height
// axis), and `normal` (local +X, one-sided emission direction). `intensity` is the
// TOTAL energy averaged over the surface — radiance = intensity / (width·height),
// so enlarging the rect dims it (UE semantics). The shader (RectLight.sample in
// ILight.slang) shades the closest point on the rect as a softened inverse-square
// source windowed to 0 at `radius` (the spherical attenuation radius), tinted by an
// optional `sourceTextureIndex` (textures_2d[], rect-local UV). Soft shadows sample
// the rectangle itself (RectLight.sampleSourcePoint) — the area IS the source.
// `barnDoorAngle`/`barnDoorLength` shape the beam: four flaps hinged on the rect
// edges, tilted from the normal by the angle and extended by the length, occlude
// part of the emitter per shading point. barnClipRect (ILight.slang) turns that into
// a clipped source rectangle used for BOTH the closest-point shade (scaled by the
// visible area fraction) and the shadow-ray source sampling, so the beam narrows,
// dims at its edge, and its penumbra matches. Angle → 90° or length 0 leaves the
// flaps open (no-op).
// `beamTan` > 0 (Beam Spread) turns the panel into a window onto a sun: parallel
// light without the inverse-square falloff (AreaLightBeam.h). Barn doors and the
// emission profile do not apply then.
SLANG_PUBLIC struct RectLight {
    SLANG_PUBLIC uint  emissionProfileIndex;         // angular transmission cube in light-local coordinates
    SLANG_PUBLIC uint  disk;                         // ellipse inscribed in width x height
    SLANG_PUBLIC uint  sourceTextureIndex;           // textures_2d[]; kInvalidTextureIndex when absent
    SLANG_PUBLIC float3 position;                   // rect center, world space
    SLANG_PUBLIC float intensity;                    // total energy (radiance = intensity / area)
    SLANG_PUBLIC float3  color;                      // linear diffuse
    SLANG_PUBLIC float3  right;                      // local +Y (unit), source-width axis
    SLANG_PUBLIC float3  up;                         // local +Z (unit), source-height axis
    SLANG_PUBLIC float3  normal;                     // local +X (unit), emission direction
    SLANG_PUBLIC float width;                        // source width  (world units, along right)
    SLANG_PUBLIC float height;                       // source height (world units, along up)
    SLANG_PUBLIC float radius;                       // attenuation radius (world units); falloff windows to 0 here; 0 ⇒ skip
    SLANG_PUBLIC float barnDoorAngle;                // flap tilt from normal (radians); 90° ⇒ open
    SLANG_PUBLIC float barnDoorLength;               // flap length (world units); 0 ⇒ disabled
    SLANG_PUBLIC float beamTan;                      // tangent of the Beam Spread; 0 ⇒ an ordinary area light
    SLANG_PUBLIC uint  shadowEnabled;                // 0 or 1 — gate the NEE shadow ray (GetCastShadows)
    SLANG_PUBLIC float prevPower;                    // last frame's power (LightChange.h); 0 ⇒ was dark / hole
    SLANG_PUBLIC float prevRadius;                   // last frame's grid reach; 0 ⇒ was skipped
    SLANG_PUBLIC float specularScale;                // legacy diffuse-colour alpha: highlight amount, 0 = no specular
    SLANG_PUBLIC float3  maskCenter;                 // retail light mask box (world AABB) centre
    SLANG_PUBLIC float3  maskHalfExtent;             // half size; x <= 0 => no mask. Lit only inside the box.
    SLANG_PUBLIC float3  bounceColor;                // recent peak, flicker ignored (iLight::GetSteadyLight): bounce shading
    SLANG_PUBLIC float bounceIntensity;              //   so radiance-cascade GI ignores flicker
    SLANG_PUBLIC float bounceRadius;                 //   steady reach; 0 ⇒ no bounce
    SLANG_PUBLIC uint  ownerId;                      // owning mesh emitter id, 0 = none (see PointLight.ownerId)
    // LightExclude areas naming this light: (offset << 8) | count into
    // gLightExcludeBoxes; 0 = none (LightExclude.h).
    SLANG_PUBLIC uint  excludeList;
};

// Scalar-layout directional (sun / moon) light. Ray-traced backend only. It has
// no position and no reach, so it never goes through the radius-binned light
// grid: DirectionalLight.sample in ILight.slang shades it at constant radiance
// from `-direction`, and the ReSTIR DI build / path-tracer NEE add every entry
// as an extra candidate next to the cell's lights. `direction` is the way the
// light travels (the element's local -Z). `cosAngularRadius` is the cosine of
// the source disk's half-angle; the soft shadow ray aims into that cone, 1 ⇒
// hard shadow. `radius` keeps the other types' hole convention: a large
// constant when lit, 0 for an invisible / masked-out light or an empty slot.
// The optional gobo is projected along `direction` and repeats:
// uv = (dot(posW, goboU) + goboOffsetU, dot(posW, goboV) + goboOffsetV), the
// axes being the light's local X / Y over the tile size in world units.
SLANG_PUBLIC struct DirectionalLight {
    SLANG_PUBLIC float3 direction;                   // world-space travel direction (unit)
    SLANG_PUBLIC float intensity;                    // radiance scale
    SLANG_PUBLIC float3 color;                       // linear diffuse
    SLANG_PUBLIC float cosAngularRadius;             // cos(source half-angle); 1 ⇒ hard shadow
    SLANG_PUBLIC float radius;                       // kDirectionalLightReach when lit; 0 ⇒ skip
    SLANG_PUBLIC uint  shadowEnabled;                // 0 or 1 — gate the NEE shadow ray (GetCastShadows)
    SLANG_PUBLIC float prevPower;                    // last frame's power (LightChange.h); 0 ⇒ was dark / hole
    SLANG_PUBLIC float prevRadius;                   // last frame's reach; 0 ⇒ was skipped
    SLANG_PUBLIC float specularScale;                // legacy diffuse-colour alpha: highlight amount, 0 = no specular
    SLANG_PUBLIC uint  goboTextureIndex;             // textures_2d[]; kInvalidTextureIndex when absent
    SLANG_PUBLIC float3 goboU;                       // world-to-u row (light local X / tile size)
    SLANG_PUBLIC float goboOffsetU;
    SLANG_PUBLIC float3 goboV;                       // world-to-v row (light local -Y / tile size)
    SLANG_PUBLIC float goboOffsetV;
    SLANG_PUBLIC float3 maskCenter;                  // light mask box (world AABB) centre
    SLANG_PUBLIC float3 maskHalfExtent;              // half size; x <= 0 => no mask. Lit only inside the box.
    // LightExclude areas naming this light: (offset << 8) | count into
    // gLightExcludeBoxes; 0 = none (LightExclude.h).
    SLANG_PUBLIC uint  excludeList;
};

// One LightExclude area as the lights it names see it: a world AABB and
// kLightExclude* flags. Shadow: the light's shadow rays pass geometry hit
// inside the box. Bounce: surfaces inside the box get none of the light in GI.
// Fixture (the light's own box after a glass emission bake, last of its list):
// the oriented box the light's rays are aimed at, the baked glow and lobe maps
// read where such a ray meets the owning mesh, and that mesh's emitter id
// (UniformObject.emitterOwnerId), and where the baked bulb sits. Sizes and
// glowScale follow the scale the lamp is placed with. Unused, and zero, on every other box.
SLANG_PUBLIC struct LightExcludeBox {
    SLANG_PUBLIC float3 boxMin;
    SLANG_PUBLIC uint   flags;
    SLANG_PUBLIC float3 boxMax;
    SLANG_PUBLIC uint   glowIndex;
    SLANG_PUBLIC float3 center;
    SLANG_PUBLIC uint   lobeIndex;
    SLANG_PUBLIC float3 axisX;
    SLANG_PUBLIC uint   ownerId;
    SLANG_PUBLIC float3 axisY;
    SLANG_PUBLIC float  glowScale;   // 1 / area scale of the placed mesh: the glow map is per baked area
    SLANG_PUBLIC float3 halfSize;
    SLANG_PUBLIC uint   subMesh;      // the owning mesh's sub mesh the maps are of (UniformObject.emitterSubMesh); 0: any
    SLANG_PUBLIC float3 bulbCenter;   // the bulb's box, in the same axes; zero size: none
    SLANG_PUBLIC uint   pad2;
    SLANG_PUBLIC float3 bulbHalfSize;
    SLANG_PUBLIC uint   pad3;
};

// Per-fog-area params for the screen-space fog iteration. One entry per
// active cFogArea each frame, capped at kFogAreaCapacity. The shader walks
// the SSBO per-pixel, intersects the eye→surface ray with each box, and
// accumulates a visibility scalar + fog colour contribution.
//
// `invModelMat` is the inverse of cFogArea::GetModelMatrix — it sends a
// world-space point into the area's unit-box local space ([-0.5, 0.5]^3).
// `flags`: bit 0 = ShowBacksideWhenInside, bit 1 = ShowBacksideWhenOutside.
// `color.rgb` is the linear fog colour; `colorA` is the legacy
// GetColor().a (fog alpha — 1.0 means fully opaque fog at full distance).
SLANG_PUBLIC struct FogAreaParams {
    SLANG_PUBLIC float4x4 invModelMat;     // 64 B
    SLANG_PUBLIC float3 absorption;
    SLANG_PUBLIC float _fogPad;
    SLANG_PUBLIC float3   color;           // 12 B (linear)
    SLANG_PUBLIC float    colorA;          //  4 B
    SLANG_PUBLIC float    start;           //  4
    SLANG_PUBLIC float    end;             //  4
    SLANG_PUBLIC float    falloffExp;      //  4
    SLANG_PUBLIC uint     flags;           //  4
    SLANG_PUBLIC float4   noise;           // xyz drift, w strength (0 = none); FogNoise.h
    SLANG_PUBLIC float4   noiseScale;      // x = 1 / NoiseSize
};

// Per-2D-array-slot animation record (gAnimTex, kBindingAnimTex). Written once by
// cTextureManager when an animated Image is assigned its array slot; read by the
// bindless sample helper to pick the current layer from gPerFrame.afT. mode uses
// kAnimModeLoop / kAnimModeOscillate.
SLANG_PUBLIC struct AnimTexRec {
    SLANG_PUBLIC uint  frameCount;  // array layer count
    SLANG_PUBLIC float frameTime;   // seconds per frame
    SLANG_PUBLIC uint  mode;        // kAnimModeLoop / kAnimModeOscillate
    SLANG_PUBLIC uint  _pad;
};

// Texture-slot indices into the bindless `textures_2d[]` array (set=0,
// binding=0). One uint32 per slot — see per_frame.resource.glsl for the
// `DiffuseMaterial_*Texture_ID` accessors that index this array.
// Slot layout: 0=Diffuse, 1=NMap, 2=Alpha, 3=Specular,
//              4=Height, 5=Illumination, 6=DissolveAlpha, 7=CubeMapAlpha.
// `cubeMapTextureIndex` is the parallel reflection-cubemap slot (textures_cube[]).
// Shared material header — overlays the first 8 bytes of every material struct
// below (each starts with `type` then `materialConfig`). gMaterials stores one
// fixed-size MaterialDataBlob per materialID; a shader reinterprets the blob's
// head as a MaterialHeader to read the type/config cheaply (for dispatch), then
// reinterprets the whole blob into the concrete struct. Falcor MaterialHeader analogue.
SLANG_PUBLIC struct MaterialHeader {
    SLANG_PUBLIC uint  type;                          // MATERIAL_TYPE_* tag
    SLANG_PUBLIC uint  materialConfig;                // shared kMaterialFlag* bits
};

SLANG_PUBLIC struct DiffuseMaterial {
    SLANG_PUBLIC uint  type;                         // MATERIAL_TYPE_DIFFUSE
    SLANG_PUBLIC uint  materialConfig;
    SLANG_PUBLIC uint  cubeMapTextureIndex;          // kInvalidTextureIndex when absent
    SLANG_PUBLIC uint  tex[8];
    SLANG_PUBLIC float heightMapScale;               // SolidDiffuse-only
    SLANG_PUBLIC float heightMapBias;                // SolidDiffuse-only
    SLANG_PUBLIC float frenselBias;                  // SolidDiffuse
    SLANG_PUBLIC float frenselPow;                   // SolidDiffuse
    // SOMA detail layer (DetailDiffuse / DetailNMap texture units). Sampled at
    // uv * detailUvMul; weights fade to 0 over [detailFadeStart,
    // detailFadeStart + detailFadeLength] of view depth (MaterialDetail.slang).
    SLANG_PUBLIC uint  detailDiffuseTex;             // kInvalidTextureIndex when absent
    SLANG_PUBLIC uint  detailNormalTex;              // kInvalidTextureIndex when absent
    SLANG_PUBLIC float detailUvMulX;
    SLANG_PUBLIC float detailUvMulY;
    SLANG_PUBLIC float detailWeightDiffuse;
    SLANG_PUBLIC float detailWeightSpecular;
    SLANG_PUBLIC float detailWeightNormal;
    SLANG_PUBLIC float detailFadeStart;
    SLANG_PUBLIC float detailFadeLength;
    // SOMA IlluminationBrightness: scales the illumination map (tex[5]) on top
    // of the per-object UniformObject.illuminationAmount. 1 for non-SOMA content.
    SLANG_PUBLIC float illuminationMul;
    // SOMA projectedUV (kMaterialFlagProjectedUV): world-space triplanar
    // mapping. The Side set is tex[0]/tex[1]/tex[3]; Top/Bottom live here
    // (bottom falls back to top when absent). Scales are meters per tile.
    SLANG_PUBLIC uint  projTopDiffuseTex;
    SLANG_PUBLIC uint  projTopNormalTex;
    SLANG_PUBLIC uint  projTopSpecularTex;
    SLANG_PUBLIC uint  projBottomDiffuseTex;
    SLANG_PUBLIC uint  projBottomNormalTex;
    SLANG_PUBLIC uint  projBottomSpecularTex;
    SLANG_PUBLIC float projScaleSide;
    SLANG_PUBLIC float projScaleTop;
    SLANG_PUBLIC float projScaleBottom;
    SLANG_PUBLIC float projBlendHardness;           // retail afBlendHardness
    SLANG_PUBLIC float projNormalMapBlendImpact;
    // SOMA Translucency: light from behind that shows through.
    SLANG_PUBLIC uint  translucencyTex;              // kInvalidTextureIndex when absent
    SLANG_PUBLIC uint  translucencyInRed;            // 1: one-channel map; 0: in the alpha
};

// SOMA terrain (MATERIAL_TYPE_TERRAIN). `base` is a complete DiffuseMaterial
// filled from the terrain's base material, so consumers that do not know the
// terrain type shade the base layer. The rest drives the per-pixel blend of
// MaterialTerrain.slang (retail cache_terrain_diffuse_frag): layer slot
// i = blendLayer * 4 + channel takes its weight from blendTex[i / 4].channel.
// All layer UVs are the vertex UV (world xz) times the layer's tile amount.
SLANG_PUBLIC struct TerrainLayer {
    SLANG_PUBLIC uint  diffuseTex;                   // kInvalidTextureIndex = empty slot
    SLANG_PUBLIC uint  normalTex;
    SLANG_PUBLIC uint  specularTex;
    SLANG_PUBLIC float tile;
    SLANG_PUBLIC float oneMinusFadeStart;            // 1 - StartFadeValue
    SLANG_PUBLIC uint  packed;                       // detail amount unorm8 x3 (bits 0-23), bit 24 = normal map BC5
};

SLANG_PUBLIC struct TerrainMaterial {
    SLANG_PUBLIC DiffuseMaterial base;               // base.type = MATERIAL_TYPE_TERRAIN
    SLANG_PUBLIC float baseTile;
    SLANG_PUBLIC uint  basePacked;                   // as TerrainLayer.packed
    SLANG_PUBLIC uint  blendTex[2];                  // RGBA weight maps, kInvalidTextureIndex when absent
    SLANG_PUBLIC float blendUvScaleX;                // blend uv = worldxz * scale + offset
    SLANG_PUBLIC float blendUvScaleZ;
    SLANG_PUBLIC float blendUvOffsetX;
    SLANG_PUBLIC float blendUvOffsetZ;
    SLANG_PUBLIC uint  layerSlotCount;               // 0..kTerrainMaxLayers
    SLANG_PUBLIC uint  detailTex[3];                 // <DetailTextures>, sampled at worldxz * detailScale
    SLANG_PUBLIC float detailScale[3];
    SLANG_PUBLIC float detailFadeStart;
    SLANG_PUBLIC float detailFadeLength;
    SLANG_PUBLIC TerrainLayer layers[8];             // kTerrainMaxLayers
    SLANG_PUBLIC uint  cliffDiffuseTex;              // kInvalidTextureIndex = no cliffs
    SLANG_PUBLIC uint  cliffNormalTex;
    SLANG_PUBLIC uint  cliffNormalIsBC5;
    SLANG_PUBLIC float cliffScale;                   // uv = world position * scale
    SLANG_PUBLIC float cliffAngleMul;                // weight of the ground against the sides
};

// GPU twin of MaterialTranslucent (Material.h). All bool flags
// (isAffectedByLightLevel, hasRefraction, refractionEdgeCheck,
// refractionNormals) and the eMaterialBlendMode pack into materialConfig.
SLANG_PUBLIC struct TranslucentMaterial {
    SLANG_PUBLIC uint  type;                         // MATERIAL_TYPE_TRANSLUCENT
    SLANG_PUBLIC uint  materialConfig;
    SLANG_PUBLIC uint  cubeMapTextureIndex;          // reflection cubemap; kInvalidTextureIndex when absent
    SLANG_PUBLIC uint  tex[8];
    SLANG_PUBLIC float refractionScale;
    SLANG_PUBLIC float frenselBias;
    SLANG_PUBLIC float frenselPow;
    SLANG_PUBLIC float rimLightMul;
    SLANG_PUBLIC float rimLightPow;
    SLANG_PUBLIC float particleOpacityScale;
    SLANG_PUBLIC float particleBrightnessScale;
    SLANG_PUBLIC float litDiffuseScale;
    // SOMA soft particle (kMaterialFlagSoftParticle), meters.
    SLANG_PUBLIC float softThickness;
    SLANG_PUBLIC float softAlphaThickness;
    SLANG_PUBLIC float softDepthBias;
    // SOMA FogWeight: scales how much fog fades the surface (1 = legacy).
    SLANG_PUBLIC float fogWeight;
};

// GPU twin of MaterialWater (Material.h). Bool flags (hasReflection,
// isLargeSurface, worldReflectionOcclusionTest) pack into materialConfig.
SLANG_PUBLIC struct WaterMaterial {
    SLANG_PUBLIC uint  type;                         // MATERIAL_TYPE_WATER
    SLANG_PUBLIC uint  materialConfig;
    SLANG_PUBLIC uint  tex[8];
    SLANG_PUBLIC float refractionScale;
    SLANG_PUBLIC float frenselBias;
    SLANG_PUBLIC float frenselPow;
    SLANG_PUBLIC float reflectionFadeStart;
    SLANG_PUBLIC float reflectionFadeEnd;
    SLANG_PUBLIC float waveSpeed;
    SLANG_PUBLIC float waveAmplitude;
    SLANG_PUBLIC float waveFreq;
    // SOMA water_surface: 1 / FadeWhenShallowMul (0 = no shore fade), its pow,
    // and the vertex waves (amplitude 0 = off).
    SLANG_PUBLIC float invFadeWhenShallowMul;
    SLANG_PUBLIC float fadeWhenShallowPow;
    SLANG_PUBLIC float vertexWaveSpeed;
    SLANG_PUBLIC float vertexWaveAmplitude;
    SLANG_PUBLIC float vertexWaveFreq;
};

// Fixed-size, type-erased material record stored in gMaterials[materialID]
// (Falcor MaterialDataBlob analogue). The host memcpys one concrete material
// struct (DiffuseMaterial / TranslucentMaterial / WaterMaterial) into `data`;
// shaders read data[0] (== type) to dispatch and reinterpret<T>(blob) to recover
// the typed struct. kMaterialBlobUints must be >= the largest material struct.
SLANG_PUBLIC struct MaterialDataBlob {
    SLANG_PUBLIC uint data[kMaterialBlobUints];
};

SLANG_PUBLIC struct UniformObject {
    SLANG_PUBLIC float4 forceFieldPositions[4];
    SLANG_PUBLIC float4 forceFieldProperties[4];
    SLANG_PUBLIC float4 forceFieldConfig;
    SLANG_PUBLIC float dissolveAmount;
    SLANG_PUBLIC uint  materialID;
    SLANG_PUBLIC float illuminationAmount;
    SLANG_PUBLIC float4x4  modelMat;
    SLANG_PUBLIC float4x4  invModelMat;
    SLANG_PUBLIC float4x4  prevModelMat;   // last frame's modelMat (== modelMat for statics); motion vectors
    SLANG_PUBLIC float4x4  uvMat;
    // Precomputed per-object decal list, packed (offset << 8) | count, indexing
    // gObjectDecalIndices[] (stable gDecals[] indices). Built once at load by
    // World::Compile from the static decal↔object intersection (the editor
    // baked decals as static meshes clipped to specific geometry). count==0 for
    // dynamic/movable objects, so they never receive decals. decalApplyToShading
    // iterates only this list — no spatial grid, no receiver-category bits.
    SLANG_PUBLIC uint  decalList;
    // Raw iRenderable render flags. Used by diagnostics (for example the
    // Shadow Flag overlay) without affecting ray masks or material data.
    SLANG_PUBLIC uint  renderFlags;
    // World-space bounding-volume center in xyz, w = 1 when the host supplied
    // it (0 = unset). AffectedByLightLevel translucents sample the surrounding
    // light level here once per object, as the legacy CPU path did, instead of
    // per pixel (which cuts the glass along light-grid cell edges).
    SLANG_PUBLIC float4 boundsCenterW;
    // SOMA per-object tints as linear multipliers, decoded from the authored
    // display-space colours. colorMul.rgb scales the diffuse albedo;
    // w is the authored alpha, which only translucents use.
    // illumColor scales the illumination-map emission by rgb * w:
    // rgb = linear tint, w = linear brightness scale (GI may use rgb alone,
    // see kObjectFlagGiIgnoreIllumBrightness). (1,1,1,1) = untinted.
    SLANG_PUBLIC float4 colorMul;
    SLANG_PUBLIC float4 illumColor;
    // Per-object vertex/index stream handles, folded in from the
    // former gOpaque*Handles bindless buffers — they were always indexed by this
    // same object slot. Vulkan stores a BDA; D3D12 stores (descriptor + 1) in
    // the upper 32 bits and the stream byte offset in the lower 32 bits. 0 =
    // absent. fetchBindlessTriangle() and the gbuffer / particle vertex shaders
    // read these instead of six parallel StructuredBuffer<uint64_t>. Placed last;
    // the uint64 block stays 8-byte aligned under scalar layout.
    SLANG_PUBLIC uint64_t posHandle;
    SLANG_PUBLIC uint64_t normalHandle;
    SLANG_PUBLIC uint64_t tangentHandle;
    SLANG_PUBLIC uint64_t uv0Handle;
    SLANG_PUBLIC uint64_t colorHandle;
    SLANG_PUBLIC uint64_t indexHandle;
    // Emitter owner id of the mesh this object belongs to (cMeshEntity::
    // GetEmitterOwnerId), matched against PointLight/SpotLight/RectLight.ownerId.
    // 0 = not a light-owning mesh. Pair-padded to keep the struct 8-byte sized.
    SLANG_PUBLIC uint  emitterOwnerId;
    // Lighting-only emission scale (instance var IllumLightMul): multiplies the
    // illumination-map emission where it lights the scene (path-tracer
    // bounces, radiance-cascade GI, light probes), never the on-screen glow.
    // 1 = unchanged; 0 = the glow lights nothing (e.g. a separate light).
    SLANG_PUBLIC float giEmissionMul;
    // Which sub mesh of the light-owning mesh this is, index + 1
    // (cSubMeshEntity::GetEmitterSlot), matched against LightExcludeBox.subMesh.
    SLANG_PUBLIC uint  emitterSubMesh;
    // Instanced draws (undergrowth): instanceVertexCount corners per copy, and
    // twice that in the draw because every copy is two-sided. instanceHandle
    // points at 80-byte records, see ForceField.slang/StandardRaster.slang.
    SLANG_PUBLIC uint  instanceVertexCount;       // 0 = ordinary mesh
    SLANG_PUBLIC uint64_t instanceHandle;
    SLANG_PUBLIC float4 instanceParams;           // atlas columns, rows, fade start, fade end
    // SOMA material sway (helper_sway_offset.hpsl).
    SLANG_PUBLIC float4 swayProperties;           // frequency, amplitude, speed, y frequency
    SLANG_PUBLIC float4 swayOctaves;              // xyz octave weights, w: 0 off, 1 all directions, 2 one direction
    SLANG_PUBLIC float4 swayDirection;            // xyz, for w == 2
    SLANG_PUBLIC float4 swaySampleDirection;      // xyz, for w == 2
};

// Clustered OOB decal. No geometry: invModelMat maps a world position into the
// decal's unit-cube box [-0.5,0.5]^3; the projection pass clips to the box and
// samples the decal texture directly via diffuseTexIndex. receiverMask is the
// eDecalReceiver filter; blendMode is eMaterialBlendMode. The geometry is baked
// once per world by cWorld::Compile into the world-owned set-2 gDecals[];
// diffuseTexIndex is refreshed each frame from the normal texture LRU
// (cWorld::RefreshDecalTextures), which keeps the texture MRU so its slot is stable.
SLANG_PUBLIC struct GpuDecal {
    SLANG_PUBLIC float4x4 invModelMat;
    SLANG_PUBLIC float4   color;
    SLANG_PUBLIC uint     diffuseTexIndex; // gTextures2D[] slot, refreshed each frame via the LRU
    SLANG_PUBLIC uint     receiverMask;
    SLANG_PUBLIC uint     blendMode;
    SLANG_PUBLIC uint     subDivX;        // texture-atlas grid (editor SubDiv)
    SLANG_PUBLIC uint     subDivY;
    SLANG_PUBLIC uint     subDivIndex;    // selected atlas cell (editor CurrentSubDiv)
    // World-space projection axis (decal local +Y). decalBoxHit rejects surfaces
    // facing away from it (matches DecalCreator's per-triangle backface cull).
    SLANG_PUBLIC float3   projAxisWS;
    // SOMA deferred_gbuffer_decal extras (kInvalidTextureIndex = absent).
    // decalConfig: kMaterialFlagNormalMapBC5 for the normal map,
    // kDecalConfigUnlit for a translucent-type decal material,
    // kDecalConfigGBuffer for a Type="Decal" one.
    SLANG_PUBLIC uint     decalConfig;
    SLANG_PUBLIC uint     normalTexIndex;
    SLANG_PUBLIC uint     specularTexIndex;
    SLANG_PUBLIC uint     detailTexIndex;
    SLANG_PUBLIC float    detailWeight;
    SLANG_PUBLIC float2   detailUvMul;
    SLANG_PUBLIC float    detailFadeStart;
    SLANG_PUBLIC float    detailFadeLength;
    // Material UV animation (cMaterial::GetUvMatrix, its 2D affine part),
    // applied to the atlas UV as HPL3 applied it to the decal mesh texcoords:
    //   uv' = float2(dot(uvMatRow0, uv), dot(uvMatRow1, uv)) + uvMatOffset
    // Identity for static decals; rewritten per frame for animated materials.
    SLANG_PUBLIC float2   uvMatRow0;
    SLANG_PUBLIC float2   uvMatRow1;
    SLANG_PUBLIC float2   uvMatOffset;
    // Parallax (decalParallaxUV); kInvalidTextureIndex = none.
    SLANG_PUBLIC uint     heightTexIndex;
    SLANG_PUBLIC float    heightScale;
};

// -----------------------------------------------------------------------------
// Physical light probes. Gameplay (RC/RcProbe*.cs / cLightProbeQuery) reads
// these back asynchronously. 16 bytes each under scalar layout.
// -----------------------------------------------------------------------------

// One world-space probe request. excludeId is one light the probe must not
// see (packLightId), or kLightProbeNoExclude: the player's sensor hides the
// lantern, a photocell in the same dispatch must still see it.
SLANG_PUBLIC struct LightProbeRequest {
    SLANG_PUBLIC float3 posW;
    SLANG_PUBLIC uint   excludeId;
};

// Shadow-tested direct LightSample.Li plus the full-sphere integral of incoming
// one-bounce surface radiance (including emission). The probe has no receiving
// surface normal and applies no N-dot-L factor. Gameplay derives luminance.
SLANG_PUBLIC struct LightProbeResult {
    SLANG_PUBLIC float3 irradiance;
    SLANG_PUBLIC float  padding;
};

// -----------------------------------------------------------------------------
// Shared hit / sampling types (HitInfo / TriangleHit / VertexData / LightSample).
// Used by the V-buffer, direct-lighting and path-trace passes for hit packing
// and NEE sampling.
// -----------------------------------------------------------------------------

// Result of sampling any ILight from a shading point. `dir` points from the
// shading point toward the light; `distance` is finite for analytic lights
// and used to terminate the shadow ray exactly at the source.
SLANG_PUBLIC struct LightSample {
    SLANG_PUBLIC float3  Li;              // incident radiance (color * intensity * falloff)
    SLANG_PUBLIC float pdf;             // sampling pdf (1.0 for analytic)
    SLANG_PUBLIC float3  dir;             // unit dir from shading point to light
    SLANG_PUBLIC float distance;        // shadow-ray tMax
};

// Packed primary hit. Mirrors the layout of `gPackedHitInfo` (a uint4
// V-buffer image written by VBufferPomBary.cs from the raster VBufferRaster.3d
// hit) used across the V-buffer / G-buffer port:
//   .x : geometry instance id
//   .y : primitive (triangle) index inside the instance
//   .z : b1 as fp32 bits (b0 = 1-b1-b2)
//   .w : b2 as fp32 bits with the sign bit forced on, so a written hit is
//        never all-zero. All-zero packed = "no hit", which `isValid()` tests.
// Encode/decode only via TriangleHit::pack() / HitInfo::getTriangleHit()
// (HitInfo.slang); do not hand-pack this layout.
// Wraps a single uint4 so shader code can do `HitInfo h = HitInfo(packed)`,
// matching Falcor's source-compatible constructor pattern.
SLANG_PUBLIC struct HitInfo {
    SLANG_PUBLIC uint4 packed;
};

// Closer-to-Falcor TriangleHit alias; same logical content as HitInfo but
// unpacked. Kept distinct so future hit kinds (procedural, displaced) can
// grow into HitInfo without disturbing the existing triangle-only paths.
SLANG_PUBLIC struct TriangleHit {
    SLANG_PUBLIC uint  instanceID;
    SLANG_PUBLIC uint  primitiveIndex;
    SLANG_PUBLIC float2  barycentrics;    // (b1, b2); b0 = 1 - b1 - b2
};

// Per-hit interpolated vertex data. World-space because every consumer of it
// (shading, light-grid cell lookup, NEE shadow origin) wants world-space.
SLANG_PUBLIC struct VertexData {
    SLANG_PUBLIC float3  posW;
    SLANG_PUBLIC float3  normalW;
    SLANG_PUBLIC float3  tangentW;
    SLANG_PUBLIC float2  texC;
};

// -----------------------------------------------------------------------------
// Per-frame scene UBO contents (scalar block layout). Bound on the GPU at
// set=1, binding=0 — see PerFrame.resource.slang. Populated by
// StandardEnvironmentPass.cpp each frame. Scalar layout means float3 packs at
// 12 B with 4-byte alignment, matching the host C++ struct exactly.
// -----------------------------------------------------------------------------
SLANG_PUBLIC struct SceneConstants {
    SLANG_PUBLIC float4x4  invViewRotationMat;
    SLANG_PUBLIC float4x4  viewMat;
    SLANG_PUBLIC float4x4  invViewMat;
    SLANG_PUBLIC float4x4  projMat;                    // current frame's actual jittered raster projection
    SLANG_PUBLIC float4x4  invProjMat;                 // inverse of the actual jittered projMat; exact depth-based world-position reconstruction
    SLANG_PUBLIC float4x4  prevViewMat;                // previous frame's UNJITTERED view matrix; motion vectors
    SLANG_PUBLIC float4x4  prevProjMat;                // previous frame's UNJITTERED projection; motion vectors
    SLANG_PUBLIC float4x4  unjitteredProjMat;          // current frame's unjittered projection; motion vectors and NRD

    SLANG_PUBLIC float worldFogStart;
    SLANG_PUBLIC float worldFogLength;
    SLANG_PUBLIC float oneMinusFogAlpha;
    SLANG_PUBLIC float fogFalloffExp;
    SLANG_PUBLIC float4  worldFogColor;
    SLANG_PUBLIC uint fogFlags; // 1 underwater, 2 use sky, 4 after areas
    SLANG_PUBLIC uint fogCubeIndex;
    SLANG_PUBLIC float secondaryFogStart;
    SLANG_PUBLIC float secondaryFogLength;
    SLANG_PUBLIC float4 secondaryFogColor;
    SLANG_PUBLIC float4 fogNoise;       // as FogAreaParams.noise
    SLANG_PUBLIC float4 fogNoiseScale;
    SLANG_PUBLIC float3 fogAbsorption;
    SLANG_PUBLIC float secondaryFogFalloffExp;

    SLANG_PUBLIC float2  viewTexel;
    SLANG_PUBLIC float2  viewportSize;
    SLANG_PUBLIC float afT;
    SLANG_PUBLIC uint  totalFrames;                // monotonic frame counter
    SLANG_PUBLIC float cameraFov;                  // main camera vertical FOV (radians)
    SLANG_PUBLIC uint  pointLightCount;            // gPointLights[] SLOT CAPACITY (high-water of stable slots; sparse, zeroed holes)
    SLANG_PUBLIC float fireflyClampThreshold;      // firefly luminance cap on per-sample path radiance; unused by the Standard renderer
    SLANG_PUBLIC float zNear;                      // view-space, positive
    SLANG_PUBLIC float zFar;                       // view-space, positive
    SLANG_PUBLIC uint  spotLightCount;             // gSpotLights[] SLOT CAPACITY (high-water of stable slots; sparse, zeroed holes)
    SLANG_PUBLIC uint  fogAreaCount;               // active entries in gFogAreas[]
    SLANG_PUBLIC uint  decalCount;                 // active entries in gDecals[]
    SLANG_PUBLIC uint  areaLightCount;             // gAreaLights[] SLOT CAPACITY (high-water of stable slots; sparse, zeroed holes)
    SLANG_PUBLIC uint  allLightsCastShadows;       // non-zero: treat every light as shadow-casting and trace shadow rays against all opaque instances

    // Camera sampling contract: top-left pixel coordinates (y down),
    // pixelUV = (pixel + 0.5) / renderExtent. jitterUV is the sample offset
    // from the pixel center in normalized render-extent units.
    SLANG_PUBLIC float3 posW;
    SLANG_PUBLIC float jitterX;                       // current jitterUV.x: top-left normalized sample offset from pixel center (jitterPixels / renderExtent, |jitterPixels| <= 0.5 render pixels), +x right
    SLANG_PUBLIC float3 cameraU;
    SLANG_PUBLIC float jitterY;                       // current jitterUV.y: top-left normalized sample offset from pixel center (jitterPixels / renderExtent, |jitterPixels| <= 0.5 render pixels), +y down
    // From here on the order is also valid under D3D12 cbuffer packing (no
    // float3 straddles a 16-byte row; arrays start on a row and use 16-byte
    // elements), so the DXIL gPerFrame layout matches the host struct.
    SLANG_PUBLIC float3 cameraV;
    SLANG_PUBLIC float prevJitterX;                   // previous frame's jitterUV.x, same units and sign convention
    SLANG_PUBLIC float3 cameraW;
    SLANG_PUBLIC float prevJitterY;                   // previous frame's jitterUV.y, same units and sign convention
    // Origin of the camera-centered world light grid: posW snapped DOWN to a
    // whole kLightGridUnit. Both LightGridBuildPass (which bins into cells) and
    // getCellLights (which looks cells up) must use this exact value or the
    // lookup reads a cell the builder filled for a different origin.
    //
    // Snapped rather than raw posW so the grid shifts one whole cell at a time
    // instead of sliding continuously: with a raw origin every surface point
    // changes cell every frame, its light list churns, and the ReSTIR reservoirs
    // keyed on that list churn with it.
    SLANG_PUBLIC float3 lightGridOriginW;
    SLANG_PUBLIC uint  directionalLightCount;         // gDirectionalLights[] SLOT CAPACITY; also keeps the next float3 on a 16-byte row (D3D12 cbuffer packing)
    SLANG_PUBLIC float materialMipBias;               // mip bias for gradient-based MATERIAL sampling when a temporal provider shades at a reduced render extent; 0 for Off/NativeAA/native-extent frames
    SLANG_PUBLIC uint _padFogAreaIndices0;            // row-align fogAreaIndices (D3D12 cbuffer arrays start on a 16-byte row)
    SLANG_PUBLIC uint _padFogAreaIndices1;
    SLANG_PUBLIC uint _padFogAreaIndices2;
    // Per-camera visible fog areas in legacy back-to-front draw order. The
    // parameter buffer is shared by all viewports and stays in world order.
    // Packed four per uint4: a D3D12 cbuffer pads every scalar array element
    // to 16 bytes. Index i lives at fogAreaIndices[i >> 2][i & 3].
    SLANG_PUBLIC uint4 fogAreaIndices[kFogAreaCapacity / 4];
    SLANG_PUBLIC uint skyBoxTextureIndex;
    SLANG_PUBLIC uint skyBoxEnabled;
    SLANG_PUBLIC uint fogEnabled;
    SLANG_PUBLIC uint orthographicCamera;
    SLANG_PUBLIC float4 skyBoxColor;
    // Renderer clear color, in the target's configured color space.  The
    // Standard environment pass uses this only when skyBoxEnabled is zero;
    // skyBoxColor remains the active sky tint/cubemap multiplier.
    SLANG_PUBLIC float4 clearColor;
    // Light model (graphics/LightingModel.h). physicalLights: 1 = point/spot/tube
    // shade as physical sphere/capsule emitters (inverse square from the source
    // surface); 0 = the retail SOMA falloff. ptLightEstimator: path-tracer light
    // estimator debug switch (kPtLightEstimator*), MIS by default.
    SLANG_PUBLIC uint physicalLights;
    SLANG_PUBLIC uint ptLightEstimator;
    SLANG_PUBLIC uint _padLightModel0;
    SLANG_PUBLIC uint _padLightModel1;
};

// =============================================================================
// GPU-driven particles
//
// The CPU keeps only emitter-level bookkeeping (spawn accounting, transform,
// material frame, lifetime). Per-particle spawn / integration lives in
// Standard.particleSim.cs.slang and per-viewport billboarding in
// Standard.particleExpand.cs.slang. Capacities are in Constants.h
// (kGpuParticleCapacity / kGpuEmitterCapacity / kGpuEmitterParamCapacity).
//
// Enum values below mirror the host enums 1:1 (ParticleEmitter.h /
// ParticleEmitter_UserData.h); the .ps loader writes them verbatim.
// =============================================================================

// eParticleEmitterType (ParticleEmitter.h:49) — how a particle becomes a quad.
SHARED_CONST uint kGpuDrawTypeFixedPoint     = 0u;  // constant emitter draw size
SHARED_CONST uint kGpuDrawTypeDynamicPoint   = 1u;  // per-particle size (+ spin)
SHARED_CONST uint kGpuDrawTypeLine           = 2u;  // stretched pos -> lastPos
SHARED_CONST uint kGpuDrawTypeAxis           = 3u;  // world-space, emitter axes

// ePEStartPosType (ParticleEmitter_UserData.h:30) — start pos AND start vel.
SHARED_CONST uint kGpuStartTypeBox           = 0u;
SHARED_CONST uint kGpuStartTypeSphere        = 1u;

// ePEGravityType (ParticleEmitter_UserData.h:44).
SHARED_CONST uint kGpuGravityNone            = 0u;
SHARED_CONST uint kGpuGravityVector          = 1u;
SHARED_CONST uint kGpuGravityCenter          = 2u;

// ePESubDivType (ParticleEmitter_UserData.h:52).
SHARED_CONST uint kGpuSubDivRandom           = 0u;
SHARED_CONST uint kGpuSubDivAnimation        = 1u;

// ePEPartSpinType (ParticleEmitter_UserData.h:59).
SHARED_CONST uint kGpuPartSpinConstant       = 0u;
SHARED_CONST uint kGpuPartSpinMovement       = 1u;

// GpuEmitterParams.flags
SHARED_CONST uint kGpuEmitterFlagRespawn            = 0x001u;
SHARED_CONST uint kGpuEmitterFlagUsesDirection      = 0x002u;
SHARED_CONST uint kGpuEmitterFlagUsePartSpin        = 0x004u;
SHARED_CONST uint kGpuEmitterFlagUseRevolution      = 0x008u;
SHARED_CONST uint kGpuEmitterFlagCollides           = 0x010u;
SHARED_CONST uint kGpuEmitterFlagMulRGBWithAlpha    = 0x020u;
SHARED_CONST uint kGpuEmitterFlagCoordSystemLocal   = 0x040u;

// GpuEmitterInstance.flags
SHARED_CONST uint kGpuInstanceFlagInvertCull        = 0x001u; // reflection frustum
SHARED_CONST uint kGpuInstanceFlagWarming           = 0x002u; // warm-up catch-up step

// GpuParticle.packed bit layout.
SHARED_CONST uint kGpuParticleAliveBit       = 0x80000000u;
SHARED_CONST uint kGpuParticleSubDivShift    = 0u;           // bits  0..11
SHARED_CONST uint kGpuParticleSubDivMask     = 0x00000fffu;
SHARED_CONST uint kGpuParticleBounceShift    = 12u;          // bits 12..23
SHARED_CONST uint kGpuParticleBounceMask     = 0x00fff000u;

// -----------------------------------------------------------------------------
// Persistent per-particle state: exactly 64 B (one cache line) under scalar
// layout. Every value cParticleEmitter_UserData::SetParticleDefaults randomises
// -- start pos, start vel, acceleration, speed multiplier, max speed, bounce
// amount, revolution velocity, start colour, start size, life span, spin
// velocity, sub-div index -- is re-derived each step from `seed` with the same
// hash instead of being stored. That is free on the GPU and keeps the record
// small enough that the whole shipped game's particle population (14,056) is
// under 1 MB.
//
// `lastPos` is needed by kGpuDrawTypeLine (the velocity streak) and by the
// depth-buffer collision sweep, so it is stored rather than re-derived.
// -----------------------------------------------------------------------------
SLANG_PUBLIC struct GpuParticle {
    SLANG_PUBLIC float3 pos;
    SLANG_PUBLIC float  life;          // counts DOWN to zero, like cParticle::mfLife
    SLANG_PUBLIC float3 vel;
    SLANG_PUBLIC float  spin;          // accumulated radians (kGpuDrawTypeDynamicPoint)
    SLANG_PUBLIC float3 lastPos;
    SLANG_PUBLIC uint   packed;        // alive bit | bounceCount | subDivIdx
    SLANG_PUBLIC uint   seed;          // hash(emitterId, slot, spawnGeneration)
    SLANG_PUBLIC float  startLife;     // for the life-relative size/colour curves
    SLANG_PUBLIC uint   emitterSlot;   // index into gParticleEmitters
    SLANG_PUBLIC uint   pad0;
};

// -----------------------------------------------------------------------------
// Static authored emitter data -- one record per <ParticleEmitter> element
// across every loaded .ps file, uploaded once when the resource loads.
// Field order follows cParticleEmitterData_UserData (ParticleEmitter_UserData.h)
// so the two stay diffable. Min/Max pairs are the authored random ranges.
// -----------------------------------------------------------------------------
SLANG_PUBLIC struct GpuEmitterParams {
    // --- start position ---
    SLANG_PUBLIC float3 minStartPos;
    SLANG_PUBLIC float3 maxStartPos;
    SLANG_PUBLIC float2 minStartAngles;      // radians
    SLANG_PUBLIC float2 maxStartAngles;      // radians
    SLANG_PUBLIC float  minStartRadius;
    SLANG_PUBLIC float  maxStartRadius;
    SLANG_PUBLIC uint   startPosType;        // kGpuStartType*

    // --- start velocity ---
    SLANG_PUBLIC uint   startVelType;        // kGpuStartType*
    SLANG_PUBLIC float3 minStartVel;
    SLANG_PUBLIC float3 maxStartVel;
    SLANG_PUBLIC float2 minStartVelAngles;   // radians
    SLANG_PUBLIC float2 maxStartVelAngles;   // radians
    SLANG_PUBLIC float  minStartVelSpeed;
    SLANG_PUBLIC float  maxStartVelSpeed;

    // --- movement ---
    SLANG_PUBLIC float  minSpeedMultiply;    // drag: vel *= pow(speedMul, dt)
    SLANG_PUBLIC float  maxSpeedMultiply;
    SLANG_PUBLIC float3 minStartAcc;
    SLANG_PUBLIC float3 maxStartAcc;
    SLANG_PUBLIC float  minVelMaximum;       // speed clamp; <= 0 disables
    SLANG_PUBLIC float  maxVelMaximum;
    SLANG_PUBLIC uint   gravityType;         // kGpuGravity*
    SLANG_PUBLIC float3 gravityAcc;

    // --- spin / revolution ---
    SLANG_PUBLIC uint   partSpinType;        // kGpuPartSpin*
    SLANG_PUBLIC float  minSpinRange;
    SLANG_PUBLIC float  maxSpinRange;
    SLANG_PUBLIC float3 minRevVel;
    SLANG_PUBLIC float3 maxRevVel;

    // --- life span ---
    SLANG_PUBLIC float  minLifeSpan;
    SLANG_PUBLIC float  maxLifeSpan;

    // --- size, life-relative curve (3 segments: start / middle / end) ---
    SLANG_PUBLIC float2 minStartSize;
    SLANG_PUBLIC float2 maxStartSize;
    SLANG_PUBLIC float  startRelSize;
    SLANG_PUBLIC float  middleRelSize;
    SLANG_PUBLIC float  middleRelSizeTime;
    SLANG_PUBLIC float  middleRelSizeLength;
    SLANG_PUBLIC float  endRelSize;

    // --- colour, life-relative curve (3 segments) ---
    SLANG_PUBLIC float4 minStartColor;
    SLANG_PUBLIC float4 maxStartColor;
    SLANG_PUBLIC float4 startRelColor;
    SLANG_PUBLIC float4 middleRelColor;
    SLANG_PUBLIC float4 endRelColor;
    SLANG_PUBLIC float  middleRelColorTime;
    SLANG_PUBLIC float  middleRelColorLength;

    // --- collision (screen-space depth sweep; replaces the physics raycast) ---
    SLANG_PUBLIC float  minBounceAmount;
    SLANG_PUBLIC float  maxBounceAmount;
    SLANG_PUBLIC uint   minCollisionMax;
    SLANG_PUBLIC uint   maxCollisionMax;

    // --- sub-division UV animation ---
    SLANG_PUBLIC uint   subDivType;          // kGpuSubDiv*
    SLANG_PUBLIC uint   subDivCount;         // mvSubDivUV.size(); 0 => whole texture
    SLANG_PUBLIC uint2  subDiv;              // authored SubDiv grid (cols, rows)

    // --- rendering ---
    SLANG_PUBLIC uint   drawType;            // kGpuDrawType*
    SLANG_PUBLIC uint   flags;               // kGpuEmitterFlag*
    SLANG_PUBLIC float2 drawSize;            // mvDrawSize (kGpuDrawTypeFixedPoint)
    SLANG_PUBLIC uint   pad0;
    SLANG_PUBLIC uint   pad1;
};

// -----------------------------------------------------------------------------
// Per-frame, per-live-emitter record. The CPU rebuilds this every frame for
// every emitter that is awake; `spawnCount` is the number of particles the
// emitter's CPU-side accounting decided to create this step, so IsDead() stays
// exact without any readback.
// -----------------------------------------------------------------------------
// -----------------------------------------------------------------------------
// One spawn, decided by the CPU shadow scheduler. The scheduler owns slot
// allocation (free stack) and expiry (min-heap keyed on death time) so that
// mlNumOfParticles / mlMaxParticles / mbDying keep exactly the values they have
// today and IsDead() needs no readback. `startLife` is drawn host-side with
// cMath::RandRectf and shipped here because both sides must agree on it.
// -----------------------------------------------------------------------------
SLANG_PUBLIC struct GpuParticleSpawn {
    SLANG_PUBLIC uint  slot;          // absolute index into gParticleState
    SLANG_PUBLIC uint  emitterSlot;   // index into gParticleEmitters
    SLANG_PUBLIC uint  seed;          // hash(emitterCookie, spawnSerial, slot)
    SLANG_PUBLIC float startLife;
};

SLANG_PUBLIC struct GpuEmitterInstance {
    SLANG_PUBLIC float4x4 worldMat;          // emitter node world transform
    SLANG_PUBLIC float4x4 prevWorldMat;
    SLANG_PUBLIC float3   direction;         // mvDirection (UsesDirection)
    SLANG_PUBLIC float    dt;                // this step's time slice
    SLANG_PUBLIC float3   worldPos;          // gravity-center origin / BV anchor
    SLANG_PUBLIC float    frameTime;
    SLANG_PUBLIC float3   right;             // mvRight  (kGpuDrawTypeAxis)
    SLANG_PUBLIC uint     paramId;           // index into gParticleEmitterParams
    SLANG_PUBLIC float3   forward;           // mvForward (kGpuDrawTypeAxis)
    SLANG_PUBLIC uint     sliceBase;         // first slot in gParticleState
    SLANG_PUBLIC uint     sliceCapacity;     // == authored MaxParticleNum
    SLANG_PUBLIC uint     spawnCount;        // particles to create this step
    SLANG_PUBLIC uint     spawnGeneration;   // bumped per step; seeds the RNG
    SLANG_PUBLIC uint     flags;             // kGpuInstanceFlag*
    SLANG_PUBLIC float4   parentColor;       // cParticleSystem::mColor
    SLANG_PUBLIC float    fadeMinStart;      // distance fade (ParticleEmitter.cpp:337)
    SLANG_PUBLIC float    fadeMinEnd;
    SLANG_PUBLIC float    fadeMaxStart;
    SLANG_PUBLIC float    fadeMaxEnd;
};
HOST_NAMESPACE_END
