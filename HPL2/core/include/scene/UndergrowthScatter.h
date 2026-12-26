#pragma once

// Plant placement for SOMA terrain undergrowth. Mirrors retail
// cUndergrowthGridCache::GenerateContents / DrawAreaToGrid / CreatePlant,
// including the per-cell random numbers, so plants stand where the shipped
// game puts them. Standard library only: unit tested without the engine.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace hpl {

	// cMath::FastRandomFloat: (-1, 1], the same number for the same seed.
	inline float UndergrowthRandom(int alSeed)
	{
		uint32_t n = (uint32_t(alSeed) << 13) ^ uint32_t(alSeed);
		n = n * (n * n * 15731u + 789221u) + 1376312589u;
		return 1.0f - float(n & 0x7fffffffu) * (1.0f / 1073741824.0f);
	}

	struct cUndergrowthAreaShape
	{
		int mlMaterial = -1;
		bool mbSubtract = false;
		float mfFadeBorder = 1;
		float mfMaxInfluence = 1;

		// Circle when mvPoints is empty, else a convex polygon (world x,z pairs).
		float mfCenterX = 0, mfCenterZ = 0, mfRadius = 0;
		std::vector<float> mvPoints;

		float mfMinX = 0, mfMinZ = 0, mfMaxX = 0, mfMaxZ = 0;

		void UpdateBounds()
		{
			if(mvPoints.empty())
			{
				mfMinX = mfCenterX - mfRadius; mfMaxX = mfCenterX + mfRadius;
				mfMinZ = mfCenterZ - mfRadius; mfMaxZ = mfCenterZ + mfRadius;
				return;
			}
			mfMinX = mfMaxX = mvPoints[0];
			mfMinZ = mfMaxZ = mvPoints[1];
			mfTwiceArea = 0;
			const size_t lNum = mvPoints.size() / 2;
			for(size_t i = 0; i < lNum; ++i)
			{
				const float *a = &mvPoints[i * 2], *b = &mvPoints[((i + 1) % lNum) * 2];
				mfMinX = std::min(mfMinX, a[0]); mfMaxX = std::max(mfMaxX, a[0]);
				mfMinZ = std::min(mfMinZ, a[1]); mfMaxZ = std::max(mfMaxZ, a[1]);
				mfTwiceArea += a[0] * b[1] - b[0] * a[1];
			}
		}

		// 0 outside, rising to MaxInfluence over FadeBorder metres inwards.
		float Influence(float afX, float afZ) const
		{
			float fDepth;
			if(mvPoints.empty())
			{
				const float dx = mfCenterX - afX, dz = mfCenterZ - afZ;
				fDepth = mfRadius - std::sqrt(dx * dx + dz * dz);
				if(fDepth < 0) return 0;
			}
			else
			{
				fDepth = 1.0e9f;
				const size_t lNum = mvPoints.size() / 2;
				for(size_t i = 0; i < lNum; ++i)
				{
					const float *a = &mvPoints[i * 2], *b = &mvPoints[((i + 1) % lNum) * 2];
					const float ex = b[0] - a[0], ez = b[1] - a[1];
					const float fLen = std::sqrt(ex * ex + ez * ez);
					if(fLen <= 1.0e-6f) continue;
					float fDist = (ex * (afZ - a[1]) - ez * (afX - a[0])) / fLen;
					if(mfTwiceArea < 0) fDist = -fDist;
					if(fDist < 0) return 0;
					fDepth = std::min(fDepth, fDist);
				}
			}
			return fDepth > mfFadeBorder ? mfMaxInfluence : fDepth / mfFadeBorder * mfMaxInfluence;
		}

	private:
		float mfTwiceArea = 0; // sign = winding
	};

	struct cUndergrowthPlantRules
	{
		float mfMaxDensity = 1;	// plants per metre along one axis
		float mvBaseSize[3] = {1, 1, 1};
		float mvMinSizeMul[3] = {1, 1, 1};
		float mvMaxSizeMul[3] = {1, 1, 1};
		float mvMinColor[3] = {1, 1, 1};
		float mvMaxColor[3] = {1, 1, 1};
		int mlSubDivisions = 1;	// cells in the texture atlas
	};

	struct cUndergrowthScatterPlant
	{
		float mfX, mfZ, mfYaw;
		float mvSize[3];
		float mvColor[3];
		int mlSubDivision;
	};

	// Plants of one material in the grid cell (alCellX, alCellZ) whose min corner
	// is (afMinX, afMinZ). apAreas: the areas of that material.
	inline void ScatterUndergrowthCell(	int alCellX, int alCellZ, float afMinX, float afMinZ, float afCellSize,
										const cUndergrowthPlantRules& aRules,
										const std::vector<const cUndergrowthAreaShape*>& avAreas,
										std::vector<cUndergrowthScatterPlant>& avOut)
	{
		const int lNum = (int)std::nearbyint(afCellSize * aRules.mfMaxDensity);
		if(lNum <= 0) return;
		const float fStep = afCellSize / lNum;

		std::vector<float> vWeights((size_t)lNum * lNum, 0.0f);
		for(const cUndergrowthAreaShape* pArea : avAreas)
		{
			const float fX0 = std::max(pArea->mfMinX - afMinX, 0.0f), fX1 = std::min(pArea->mfMaxX - afMinX, afCellSize);
			const float fZ0 = std::max(pArea->mfMinZ - afMinZ, 0.0f), fZ1 = std::min(pArea->mfMaxZ - afMinZ, afCellSize);
			if(fX0 > fX1 || fZ0 > fZ1) continue;
			auto toIndex = [&](float afPos) { return (int)std::nearbyint(afPos / afCellSize * (lNum - 1)); };
			for(int z = toIndex(fZ0); z <= toIndex(fZ1); ++z)
				for(int x = toIndex(fX0); x <= toIndex(fX1); ++x)
				{
					const float fInfluence = pArea->Influence(afMinX + x * fStep, afMinZ + z * fStep);
					vWeights[(size_t)z * lNum + x] += pArea->mbSubtract ? -fInfluence : fInfluence;
				}
		}

		for(int i = 0; i < lNum * lNum; ++i)
		{
			const float fWeight = std::clamp(vWeights[i], 0.0f, 1.0f);
			if(fWeight < 1.0f && fWeight <= std::fabs(UndergrowthRandom(alCellX + alCellZ + i))) continue;

			cUndergrowthScatterPlant plant;
			// Retail moves x and z by the same amount.
			const float fJitter = UndergrowthRandom(alCellX * 13 + alCellZ + i) * fStep * 0.5f;
			plant.mfX = afMinX + (i % lNum) * fStep + fJitter;
			plant.mfZ = afMinZ + (i / lNum) * fStep + fJitter;
			plant.mfYaw = UndergrowthRandom(alCellX * 17 + alCellZ + i) * 3.14159265f;
			const float fSize = std::fabs(UndergrowthRandom(alCellX * 23 + alCellZ + i));
			const float fColor = std::fabs(UndergrowthRandom(alCellX * 31 + alCellZ + i));
			for(int c = 0; c < 3; ++c)
			{
				plant.mvSize[c] = aRules.mvBaseSize[c] * (aRules.mvMinSizeMul[c] * (1 - fSize) + aRules.mvMaxSizeMul[c] * fSize);
				plant.mvColor[c] = aRules.mvMinColor[c] * (1 - fColor) + aRules.mvMaxColor[c] * fColor;
			}
			plant.mlSubDivision = int((size_t)i * 13 % std::max(aRules.mlSubDivisions, 1));
			avOut.push_back(plant);
		}
	}
}
