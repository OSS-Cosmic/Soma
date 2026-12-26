#pragma once
// Two-level light binning, shared by the grids that list lights per world cell
// (LightGridBuildPass.cs.slang binLights, RC/RcPrepare.cs.slang rcLightGrid).
//
// Each thread group owns a 4x4x4 block of cells. It first tests every light
// against the whole block (LightGridCulling.h lightGridSphereTouchesBlock) and
// keeps the survivors as one bit per light; its cells then run their exact tests
// on those alone, in ascending order. Lights past the mask are never rejected.

static const uint kLightBlockDim       = 4u;
static const uint kLightBlockMaskWords = 32u;
static const uint kLightBlockMaskBits  = kLightBlockMaskWords * 32u;

// The first light >= `slot` that may reach the block, or `count`.
uint nextBlockLight(groupshared uint mask[kLightBlockMaskWords], uint slot, uint count)
{
    while (slot < count)
    {
        uint word = slot >> 5u;
        if (word >= kLightBlockMaskWords)
            return slot;
        uint bits = mask[word] >> (slot & 31u);
        if (bits != 0u)
            return min(slot + firstbitlow(bits), count);
        slot = (word + 1u) << 5u;
    }
    return count;
}
