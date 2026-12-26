#ifndef LUX_SOUNDSCAPE_LAYERS_H
#define LUX_SOUNDSCAPE_LAYERS_H

#include <algorithm>
#include <array>
#include <vector>

// Retail cLuxSoundscapeHandler::UpdateActiveAreas: one area plays for every level, from the
// outermost (global) to the innermost (sub room).
constexpr int glLuxSoundscapeLevels = 4;

struct cLuxSoundscapeLayer
{
	int mlLevel = 0;
	int mlPriority = 0;
	float mfParentVolumeMul = 1; // for the background sounds of the levels outside this one
};

using tLuxSoundscapePick = std::array<int, glLuxSoundscapeLevels>;

// alActive: the areas the listener is in, the one entered first at the front. It wins a tie.
inline tLuxSoundscapePick LuxPickSoundscapes(const std::vector<cLuxSoundscapeLayer>& avLayers, const std::vector<int>& avActive)
{
	tLuxSoundscapePick vPick;
	vPick.fill(-1);
	for(int i : avActive)
	{
		int& lBest = vPick[std::clamp(avLayers[i].mlLevel, 0, glLuxSoundscapeLevels-1)];
		if(lBest < 0 || avLayers[i].mlPriority > avLayers[lBest].mlPriority) lBest = i;
	}
	return vPick;
}

inline float LuxSoundscapeParentVolume(const std::vector<cLuxSoundscapeLayer>& avLayers, const tLuxSoundscapePick& avPick, int alLevel)
{
	float fMul = 1;
	for(int i = alLevel+1; i < glLuxSoundscapeLevels; ++i)
		if(avPick[i] >= 0) fMul *= avLayers[avPick[i]].mfParentVolumeMul;
	return fMul;
}

#endif // LUX_SOUNDSCAPE_LAYERS_H
