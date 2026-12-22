/*
 * Keyboard/gamepad focus movement of the HPL3 immediate-mode GUI: which widget
 * gets the focus when a direction is pressed, from the widgets' rectangles.
 *
 * A direct port of retail hpl::cImGui (Soma.bin.x86_64): UpdateUIMovement
 * 0xc54030, GetClosestUIPos 0xc6deb0, SetFocus 0xc54e00. Header only, so it is
 * tested without the engine (tests/gui/imgui_navigation.cpp).
 */
#pragma once

#include "math/MathTypes.h"

#include <cstdint>
#include <cstdlib>
#include <vector>

namespace hpl {

	enum eImGuiWrap { eImGuiWrap_None, eImGuiWrap_X, eImGuiWrap_Y, eImGuiWrap_XY, eImGuiWrap_LastEnum };

	class cImGuiNavigation
	{
	public:
		// Retail hpl::cImGuiUIPos. Whole pixels, as retail.
		struct cUIPos
		{
			cVector2l mvPos = 0;
			cVector2l mvSize = 0;
			eImGuiWrap mWrap = eImGuiWrap_XY;
			int mlGroupFlags = 1;
			uint64_t mlId = 0;
		};

		/** Forgets last frame's widgets. The last move is kept. */
		void BeginFrame() { mvUIPos.clear(); }

		/** Expansions are parts of the size, x = towards negative, y = towards positive. */
		void Add(uint64_t alId, const cVector3f& avPos, const cVector2f& avSize, const cVector2f& avHoriExpansion,
				 const cVector2f& avVertExpansion, eImGuiWrap aWrap, int alGroupFlags)
		{
			cUIPos pos;
			pos.mvPos.x = int(avPos.x - avHoriExpansion.x * avSize.x);
			pos.mvPos.y = int(avPos.y - avVertExpansion.x * avSize.y);
			pos.mvSize.x = int(avSize.x + (avHoriExpansion.x + avHoriExpansion.y) * avSize.x);
			pos.mvSize.y = int(avSize.y + (avVertExpansion.x + avVertExpansion.y) * avSize.y);
			pos.mWrap = aWrap;
			pos.mlGroupFlags = alGroupFlags;
			pos.mlId = alId;
			mvUIPos.push_back(pos);
		}

		/** Makes the next move ignore where the focus came from. */
		void ClearLastMove() { mlLastId = 0; mlLastDirX = mlLastDirY = 0; mlLastCount = 0; }

		/**
		 * The widget to focus when moving in a direction (one of the two is -1
		 * or 1) from alFocusId. Returns alFocusId when there is nowhere to go.
		 */
		uint64_t Move(uint64_t alFocusId, int alDirX, int alDirY)
		{
			if(mvUIPos.empty()) return alFocusId;
			const cUIPos* pCurrent = Find(alFocusId);
			if(pCurrent == nullptr)
			{
				ClearLastMove();
				return mvUIPos.front().mlId;
			}
			if(mvUIPos.size() < 2 || (alDirX == 0 && alDirY == 0)) return alFocusId;

			// Straight back to where the last move came from.
			uint64_t lNewId = 0;
			if(mvUIPos.size() == mlLastCount && alDirX == -mlLastDirX && alDirY == -mlLastDirY && Find(mlLastId))
			{
				lNewId = mlLastId;
			}
			else
			{
				const bool bWrap = pCurrent->mWrap == eImGuiWrap_XY || (pCurrent->mWrap == eImGuiWrap_X && alDirX != 0) ||
								   (pCurrent->mWrap == eImGuiWrap_Y && alDirY != 0);
				const cUIPos* pNew = nullptr;
				for(int i = 0; i < 2 && pNew == nullptr; ++i)
				{
					const bool bExpand = i == 1;
					pNew = GetClosest(*pCurrent, alDirX, alDirY, true, bExpand);
					if(pNew == nullptr && bWrap) pNew = GetClosest(*pCurrent, alDirX, alDirY, false, bExpand);
				}
				if(pNew == nullptr) return alFocusId;
				lNewId = pNew->mlId;
			}

			mlLastId = alFocusId;
			mlLastDirX = alDirX;
			mlLastDirY = alDirY;
			mlLastCount = mvUIPos.size();
			return lNewId;
		}

	private:
		const cUIPos* Find(uint64_t alId) const
		{
			for(const cUIPos& pos : mvUIPos)
				if(pos.mlId == alId) return &pos;
			return nullptr;
		}

		// Nearest widget in the direction or, when not abForward, the farthest
		// one the other way (wrapping). It must overlap the current one on the
		// other axis; abExpand doubles its size for that.
		const cUIPos* GetClosest(const cUIPos& aCurrent, int alDirX, int alDirY, bool abForward, bool abExpand) const
		{
			const bool bHorizontal = alDirX != 0;
			const int lDir = bHorizontal ? alDirX : alDirY;
			const int lCurPos = bHorizontal ? aCurrent.mvPos.y : aCurrent.mvPos.x;
			const int lCurSize = bHorizontal ? aCurrent.mvSize.y : aCurrent.mvSize.x;

			const cUIPos* pBest = nullptr;
			int lBestDist = 0;
			for(const cUIPos& pos : mvUIPos)
			{
				if(pos.mlId == aCurrent.mlId || (pos.mlGroupFlags & aCurrent.mlGroupFlags) == 0) continue;

				int lPos = bHorizontal ? pos.mvPos.y : pos.mvPos.x;
				int lSize = bHorizontal ? pos.mvSize.y : pos.mvSize.x;
				if(abExpand)
				{
					lPos -= lSize / 2;
					lSize *= 2;
				}
				if(lPos >= lCurPos + lCurSize || lCurPos >= lPos + lSize) continue;

				const int lDelta = bHorizontal ? pos.mvPos.x - aCurrent.mvPos.x : pos.mvPos.y - aCurrent.mvPos.y;
				if((lDelta * lDir > 0) != abForward) continue;

				const int lDist = std::abs(lDelta);
				if(pBest == nullptr || (abForward ? lDist < lBestDist : lDist > lBestDist))
				{
					pBest = &pos;
					lBestDist = lDist;
				}
			}
			return pBest;
		}

		std::vector<cUIPos> mvUIPos;
		uint64_t mlLastId = 0;
		int mlLastDirX = 0, mlLastDirY = 0;
		size_t mlLastCount = 0;
	};
}
