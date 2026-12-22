#pragma once
// The G-buffer surface's specular BRDF, shared by the light resolve
// (StandardLightResolve.h) and the RC direct-light pass (RC/RcShadowCommon.h),
// which shades the light its shadow rays let through.
// Includers import MaterialRaster, MaterialProjected, Brdf, PerFrame.resource
// and Decal.DecalSurface.

// UV footprint of the surface, written by the G-buffer pass into the .w of the
// geometric and shading normal targets (|dUV/dx|, |dUV/dy|).
void standardUvFootprint(float footprintX, float footprintY, out float2 uvDx, out float2 uvDy)
{
    uvDx = float2(isfinite(footprintX) ? max(footprintX, 0.0f) : 0.0f, 0.0f);
    uvDy = float2(0.0f, isfinite(footprintY) ? max(footprintY, 0.0f) : 0.0f);
}

// (intensity, gloss) of the surface and whether it has a specular lobe.
// `posDx` / `posDy`: world position derivatives (projectedUV LOD).
// `decalSpecular`: Standard.decal.3d target 2 at the pixel, w 0 for none.
float2 standardSurfaceSpecular(DiffuseMaterial material, uint materialID, float2 uv,
                               float3 positionW, float3 vertexNormalW, float3 shadingNormalW,
                               float2 uvDx, float2 uvDy, float3 posDx, float3 posDy,
                               float4 decalSpecular, out float specularScale, out bool isTerrain)
{
    float2 specular = float2(0.0f);
    bool readsSpecular = material.tex[3] != kInvalidTextureIndex &&
        (material.materialConfig & kMaterialFlagEnableSpecular) != 0u;
    float viewDepth = -mul(gPerFrame.viewMat, float4(positionW, 1.0f)).z;
    isTerrain = material.type == MATERIAL_TYPE_TERRAIN;
    if (isTerrain)
    {
        // SOMA terrain blends the layers' spec maps like their albedo. The
        // stored surface UV is world xz.
        TerrainSurface ts = evalTerrain(loadTerrainMaterial(materialID), uv, viewDepth,
                                        terrainLodGrad(uvDx, uvDy),
                                        /*sampleAlbedo=*/false, /*sampleNormal=*/false,
                                        /*sampleSpecular=*/true);
        readsSpecular = ts.hasSpecular;
        specular = ts.specular;
    }
    else if (readsSpecular && materialIsProjected(material))
    {
        specular = evalProjectedSurface(material, positionW, vertexNormalW,
                                        projectedLodGrad(posDx, posDy),
                                        /*applyNormalMap=*/false,
                                        /*useGivenNormal=*/true, shadingNormalW,
                                        /*sampleAlbedo=*/false).specular;
    }
    else if (readsSpecular)
    {
        specular = sampleBindless2DGrad(material.tex[3], uv, uvDx, uvDy).xy;
        // SOMA detail layer scales the spec map like the albedo (retail
        // vSpec.xyz *= detail); here both packed channels, intensity and gloss.
        float detailSpecWeight = materialDetailWeights(material, viewDepth).y;
        if (detailSpecWeight > 0.0f && material.detailDiffuseTex != kInvalidTextureIndex)
        {
            float2 detailMul = materialDetailUvMul(material);
            specular *= detailColorMul(sampleBindless2DGrad(material.detailDiffuseTex, uv * detailMul,
                                                            uvDx * detailMul, uvDy * detailMul).rgb,
                                       detailSpecWeight).xy;
        }
    }
    specularScale = isTerrain
        ? (readsSpecular ? 1.0f : 0.0f)
        : (((material.materialConfig & kMaterialFlagEnableSpecular) != 0u &&
            material.tex[3] != kInvalidTextureIndex) ? 1.0f : 0.0f);
    // SOMA Alpha decals blend their specular map over the receiver's.
    if (decalResolveSpecular(decalSpecular, specularScale > 0.0f, specular))
        specularScale = 1.0f;
    return specular;
}

// Specular-only BRDF: the diffuse lobe is accumulated demodulated.
SurfaceBRDF standardSpecularBrdf(DiffuseMaterial material, float3 shadingNormalW,
                                 float2 specular, float specularScale)
{
    SurfaceBRDF brdf;
    float len = length(shadingNormalW);
    brdf.N = len > 1e-8f && isfinite(len) ? shadingNormalW / len : float3(0.0f, 1.0f, 0.0f);
    brdf.albedo = float3(0.0f);
    brdf.hasSpecular = specularScale > 0.0f;
    brdf.rough = clamp(glossToGGXAlpha(specular.y), kMinRough, 1.0f);
    brdf.F0 = float3(0.04f * saturate(specular.x));
    brdf.fresnelPow = max(material.frenselPow, 1.0f);
    return brdf;
}
