#ifndef HPL_LIGHT_PARAMETERS_H
#define HPL_LIGHT_PARAMETERS_H

#include <algorithm>
#include <cmath>

namespace hpl {

    //------------------------------------------------------------------------
    // Point, spot, cylinder, box emitter and baked lights author the retail
    // attributes, and everything is calculated from them:
    //     intensity         = Radius * Brightness
    //     reach             = Radius
    //     flicker-off value = FlickerOffRadius * Brightness
    //
    // AreaLight and DirectionalLight have no retail class: they author
    // Intensity, Radius (the reach), SourceRadius and FlickerOffIntensity.

    // The emitter's physical size on a light with retail attributes, which have
    // no name for it.
    constexpr const char *kLightSourceRadiusAttribute = "Re_SourceRadius";

    enum eLightElementShape
    {
        eLightElementShape_Point,
        eLightElementShape_Spot,
        eLightElementShape_Area,
        eLightElementShape_Box,
        eLightElementShape_Directional,
        // A point light with a SourceLength: a fluorescent-tube emitter along
        // the light's local X axis (cLightPoint::SetSourceLength).
        eLightElementShape_Cylinder,
        // A point light with a SourceSize: an oriented box emitter in the
        // light's local axes, every face shining (cLightPoint::SetSourceBox).
        // Not the retail BoxLight (ambient fill volume) above.
        eLightElementShape_BoxEmitter,
        // The baked glass of one sub mesh of the lamp the light belongs to: a
        // box emitter around it, with the glow and lobe maps of a glass
        // emission bake (scripts/fixture_profiles.md).
        eLightElementShape_Baked,
    };

    struct cLightElementInfo
    {
        bool mbValid = false;
        eLightElementShape mShape = eLightElementShape_Point;
        // The shape has no retail class: it authors Intensity and Radius
        // directly instead of Radius and Brightness.
        bool mbRayTracedOnly = false;
    };

    // Maps an XML element name to its light shape and model. "AreaLight" and
    // "DirectionalLight" are ray-traced only (neither has a legacy class).
    cLightElementInfo GetLightElementInfo(const char *asTag);

    // HPL3 map "GoboType". Specular lights add only the gobo highlight in
    // retail; the world light upload skips them.
    enum eLightGoboType
    {
        eLightGoboType_Diffuse,
        eLightGoboType_Specular,
        eLightGoboType_DiffuseSpecular,
    };

    // The GoboType attribute, case-insensitive ("Specular", "DiffuseSpecular",
    // anything else = Diffuse). Shared by the map loader and the editor so
    // both treat a light the same way. nullptr = Diffuse.
    eLightGoboType ParseLightGoboType(const char *asValue);

    // Intensity of a light with the retail attributes, also at its flicker-off
    // radius. Negative values read as 0.
    inline float RetailLightIntensity(float afRadius, float afBrightness)
    {
        return std::max(0.0f, afRadius) * std::max(0.0f, afBrightness);
    }

    // Capped cylinder light: only the tube's side emits, not its end discs. A
    // Lambertian cylinder side seen at angle theta to its axis shows a projected
    // area proportional to sin(theta), so the light scales by sin(theta):
    // 1 beside the tube, fading smoothly to 0 on its axis past either end.
    // afCosToAxis = dot(unit direction to the emitter point, unit tube axis).
    // Mirrors tubeCapFactor in ILight.slang.
    inline float CappedTubeFactor(float afCosToAxis)
    {
        const float fSinSq = 1.0f - afCosToAxis * afCosToAxis;
        return fSinSq > 0.0f ? std::sqrt(fSinSq) : 0.0f;
    }

    // Cylinder light emission profile: a 2D "capsule map" in place of the cube.
    // A tube is shaded from the closest point on its segment, so the profile is
    // indexed by where that point is and which way round the tube the receiver
    // sits, not by the direction from the light's centre.
    //   afAxial  = receiver offset along the tube axis from its centre
    //   afY, afZ = receiver offset along the light's local Y and Z
    //   afLength = tube length (same units)
    //   v = atan2(z, y) / 2pi + 0.5, wrapping around the tube
    //   u = [0, 1/8]   past the -X end: 0 on the axis, 1/8 beside the end
    //       [1/8, 7/8] along the tube body
    //       [7/8, 1]   past the +X end
    // Mirrors tubeProfileUV in ILight.slang and tube_profile_uv in
    // scripts/bake_fixture_profile.py.
    inline void TubeProfileUV(float afAxial, float afY, float afZ, float afLength, float *apU, float *apV)
    {
        const float kPi = 3.14159265f;
        const float fHalf = 0.5f * afLength;
        const float fRho = std::sqrt(afY * afY + afZ * afZ);
        const float fOver = std::fabs(afAxial) - fHalf;
        float fU;
        if (fOver > 0.0f)
        {
            const float fEnd = 0.125f * (1.0f - std::atan2(fOver, fRho) / (0.5f * kPi));
            fU = afAxial < 0.0f ? fEnd : 1.0f - fEnd;
        }
        else
        {
            fU = 0.125f + 0.75f * (afLength > 0.0f ? afAxial / afLength + 0.5f : 0.5f);
        }
        *apU = fU;
        *apV = fRho > 0.0f ? std::atan2(afZ, afY) / (2.0f * kPi) + 0.5f : 0.5f;
    }
}

#endif
