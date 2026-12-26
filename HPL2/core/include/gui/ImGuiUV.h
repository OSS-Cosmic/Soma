/*
 * Splits an immediate-mode GUI picture (cImGuiGfx) into quads by its UV range.
 *
 * A port of the splitting in retail hpl::cImGui::DrawGfx (macOS Soma x86_64:
 * 0x100336660). A range outside 0..1 repeats the picture, one quad per repeat,
 * so it works for pictures packed in an atlas too. Header only, so it is tested
 * without the engine (tests/gui/imgui_uv.cpp).
 */
#pragma once

#include <algorithm>
#include <cmath>
#include <utility>

namespace hpl {

	/** One quad: where it lies in the drawn rectangle (0..1) and what it shows (0..1). */
	struct cImGuiUVQuad
	{
		float mfX0, mfY0, mfX1, mfY1;
		float mfU0, mfV0, mfU1, mfV1;
	};

	namespace imgui_uv {

		/** Calls aFunc(pos0, pos1, uv0, uv1) for each part of one axis, cut at whole numbers. The range may run backwards. */
		template <class F> void ForEachPart(float afMin, float afMax, F aFunc)
		{
			const float fLength = afMax - afMin;
			if(std::isfinite(fLength) == false) return;
			const int lMaxParts = 1024; // a broken range must not hang the game
			float fStart = afMin;
			for(int i = 0; i < lMaxParts && fStart != afMax; ++i)
			{
				const float fEnd = fLength > 0 ? std::min(std::floor(fStart) + 1.0f, afMax) : std::max(std::ceil(fStart) - 1.0f, afMax);
				const float fBase = std::floor(std::min(fStart, fEnd));
				aFunc((fStart - afMin) / fLength, (fEnd - afMin) / fLength, fStart - fBase, fEnd - fBase);
				fStart = fEnd;
			}
		}
	}

	/** Calls aFunc(const cImGuiUVQuad&) for each quad to draw. An empty range draws nothing, as retail. */
	template <class F>
	void ForEachImGuiUVQuad(float afMinU, float afMinV, float afMaxU, float afMaxV, bool abFlipH, bool abFlipV, F aFunc)
	{
		imgui_uv::ForEachPart(afMinV, afMaxV, [&](float y0, float y1, float v0, float v1) {
			if(abFlipV) std::swap(v0, v1);
			imgui_uv::ForEachPart(afMinU, afMaxU, [&](float x0, float x1, float u0, float u1) {
				if(abFlipH) std::swap(u0, u1);
				aFunc(cImGuiUVQuad{x0, y0, x1, y1, u0, v0, u1, v1});
			});
		});
	}

}
