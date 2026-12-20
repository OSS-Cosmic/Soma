#pragma once

// LightExclude.slang — per-light exclusion boxes (LightExclude areas).
//
// A light's `excludeList` packs (offset << 8) | count into gLightExcludeBoxes,
// built each frame by cWorld::PrepareFrame from the LightExclude areas whose
// `Lights` patterns name it. Each box is a world AABB with kLightExclude* flags:
//   kLightExcludeShadow: the light's shadow rays ignore geometry hit inside it,
//                        so a lamp shade need not block its own bulb.
//   kLightExcludeBounce: surfaces inside it get none of the light in GI
//                        bounce, so a shade lit from inside does not glow.
// Direct shading of what the camera sees is unchanged either way.

#include "HostDefinitions.h"
#include "Constants.h"

import SceneTypes;
import bindless;

// True when `p` lies inside one of the list's boxes carrying `flag`.
public bool lightExcluded(uint list, float3 p, uint flag)
{
    uint count = list & 0xFFu;
    uint offset = list >> 8;
    for (uint i = 0; i < count; ++i)
    {
        LightExcludeBox b = gLightExcludeBoxes[offset + i];
        if ((b.flags & flag) != 0u && all(p >= b.boxMin) && all(p <= b.boxMax))
            return true;
    }
    return false;
}

// True when the list has any box with `flag`, so a tracer can skip the
// per-candidate test (and keep opaque fast paths) for the common light.
public bool lightExcludeAny(uint list, uint flag)
{
    uint count = list & 0xFFu;
    uint offset = list >> 8;
    for (uint i = 0; i < count; ++i)
        if ((gLightExcludeBoxes[offset + i].flags & flag) != 0u)
            return true;
    return false;
}
