/*
 * Positioning state of the HPL3 immediate-mode GUI: the current group, the
 * current layout and which of the two a widget position is relative to.
 *
 * A direct port of retail hpl::cImGui (Soma.bin.x86_64): GetFinalPosition
 * 0xc57e20, GroupBegin 0xc57bb0, GroupEnd 0xc58230, LayoutBegin 0xc583f0,
 * LayoutEnd 0xc585e0, AddLayoutHorizontalSpace 0xc586d0,
 * AddLayoutVerticalSpace 0xc58720. Header only, so it is tested without the
 * engine (tests/gui/imgui_layout.cpp).
 */
#pragma once

#include "math/MathTypes.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace hpl {

	enum eImGuiLayout { eImGuiLayout_XY, eImGuiLayout_X, eImGuiLayout_X_Tabbed, eImGuiLayout_Y, eImGuiLayout_LastEnum };

	class cImGuiLayoutState
	{
	public:
		// Retail hpl::eImGuiOffset.
		enum eOffset { eOffset_None, eOffset_Group, eOffset_Layout };
		// Retail hpl::cImGuiGroup.
		struct cGroup
		{
			cVector3f mvPos = 0;
			cVector2f mvSize = 0;
			bool mbClip = false;
		};
		struct cLayout
		{
			cVector3f mvStart = 0;
			cVector3f mvCursor = 0;
			cVector2f mvSize = 0;
			float mfTotal = 0;	// height used so far
			float mfRowMax = 0; // height of the current row
			eImGuiLayout mType = eImGuiLayout_LastEnum;
			cVector2f mvSpacing = 0;
		};

		/** Start of a frame: only the root group, covering the set. */
		void Reset(const cVector2f& avRootSize)
		{
			mGroup = cGroup();
			mGroup.mvSize = avRootSize;
			mGroup.mbClip = true;
			mClipGroup = mGroup;
			mLayout = cLayout();
			mOffset = eOffset_None;
			mvGroups.clear();
			mvClipGroups.clear();
			mvLayouts.clear();
			mvOffsets.clear();
		}

		/** Drops whatever was left open (a script exception), back to the root group. */
		void CloseAll()
		{
			if(mvGroups.empty() == false) mGroup = mvGroups.front();
			if(mvClipGroups.empty() == false) mClipGroup = mvClipGroups.front();
			mLayout = cLayout();
			mOffset = eOffset_None;
			mvGroups.clear();
			mvClipGroups.clear();
			mvLayouts.clear();
			mvOffsets.clear();
		}

		bool IsRoot() const { return mvGroups.empty(); }
		bool InLayout() const { return mOffset == eOffset_Layout; }

		/**
		 * A widget-local position to an absolute one. Outside a layout that is
		 * the group position plus avPos; in a layout the widget takes the
		 * cursor and moves it on.
		 */
		cVector3f GetFinalPosition(const cVector3f& avPos, const cVector2f& avSize)
		{
			if(mOffset != eOffset_Layout) return mGroup.mvPos + avPos;

			cLayout& l = mLayout;
			const float fHeight = std::max(0.0f, avPos.y + avSize.y);
			cVector3f vBase = l.mvStart;
			switch(l.mType)
			{
			case eImGuiLayout_XY:
			{
				float fX = l.mvCursor.x;
				// Wraps to a new row, unless the row is still empty.
				if(fX + avSize.x + avPos.x > l.mvSize.x + l.mvStart.x && fX != l.mvStart.x)
				{
					const float fAdvance = l.mfRowMax + l.mvSpacing.y;
					l.mvCursor.y += fAdvance;
					l.mfTotal += fAdvance;
					l.mfRowMax = 0;
					fX = l.mvStart.x;
				}
				vBase = cVector3f(fX, l.mvCursor.y, l.mvCursor.z);
				l.mvCursor.x = avSize.x + l.mvSpacing.x + fX;
				if(fHeight > l.mfRowMax) l.mfRowMax = fHeight;
				break;
			}
			case eImGuiLayout_X:
				vBase = l.mvCursor;
				l.mvCursor.x += avSize.x + l.mvSpacing.x;
				if(fHeight > l.mfRowMax) l.mfRowMax = fHeight;
				l.mfTotal = l.mfRowMax;
				break;
			case eImGuiLayout_X_Tabbed:
				// The spacing is a tab width: on to the next multiple of it.
				vBase = l.mvCursor;
				if(l.mvSpacing.x > 0.1f)
					l.mvCursor.x = float(double(l.mvCursor.x) + double(l.mvSpacing.x) * double(std::ceil(avSize.x / l.mvSpacing.x)));
				if(fHeight > l.mfRowMax) l.mfRowMax = fHeight;
				l.mfTotal = l.mfRowMax;
				break;
			case eImGuiLayout_Y:
			{
				vBase = l.mvCursor;
				const float fAdvance = std::max(l.mfRowMax, fHeight) + l.mvSpacing.y;
				l.mvCursor.y += fAdvance;
				l.mfTotal += fAdvance;
				l.mfRowMax = 0;
				const float fLimit = std::min(mClipGroup.mvPos.y - l.mvStart.y, 0.0f) + mClipGroup.mvSize.y;
				if(l.mfTotal > fLimit) l.mfTotal = fLimit;
				break;
			}
			default: break;
			}
			return vBase + avPos;
		}

		/** The size is taken as given (no fallback); in a layout the group takes a slot. */
		void GroupBegin(const cVector3f& avPos, const cVector2f& avSize, bool abClip)
		{
			mvGroups.push_back(mGroup);
			mGroup.mvPos = GetFinalPosition(avPos, avSize);
			mGroup.mvSize = avSize;
			mGroup.mbClip = abClip;
			mvOffsets.push_back(mOffset);
			mOffset = eOffset_Group;
			if(abClip)
			{
				mvClipGroups.push_back(mClipGroup);
				mClipGroup = mGroup;
			}
		}

		/** Returns whether the group that ended was a clipping one. */
		bool GroupEnd()
		{
			if(mvGroups.empty()) return false;
			const bool bClip = mGroup.mbClip;
			mGroup = mvGroups.back();
			mvGroups.pop_back();
			PopOffset();
			if(bClip && mvClipGroups.empty() == false)
			{
				mClipGroup = mvClipGroups.back();
				mvClipGroups.pop_back();
			}
			return bClip;
		}

		/**
		 * A negative size is what is left of the group, measured (as retail
		 * does) from the layout's absolute start.
		 */
		void LayoutBegin(eImGuiLayout aType, const cVector3f& avPos, const cVector2f& avSize, const cVector2f& avSpacing)
		{
			const cVector2f vSlot(avSize.x >= 0 ? avSize.x : mGroup.mvSize.x, 0);
			const cVector3f vStart = GetFinalPosition(avPos, vSlot);
			cLayout layout;
			layout.mType = aType;
			layout.mvStart = vStart;
			layout.mvCursor = vStart;
			layout.mvSize = cVector2f(avSize.x >= 0 ? avSize.x : mGroup.mvSize.x - vStart.x,
									  avSize.y >= 0 ? avSize.y : mGroup.mvSize.y - vStart.y);
			layout.mvSpacing = avSpacing;
			mvOffsets.push_back(mOffset);
			mOffset = eOffset_Layout;
			mvLayouts.push_back(mLayout);
			mLayout = layout;
		}

		/** The layout's height becomes the row height of the enclosing layout. */
		void LayoutEnd()
		{
			if(mvLayouts.empty()) return;
			const float fTotal = mLayout.mfTotal;
			mLayout = mvLayouts.back();
			mvLayouts.pop_back();
			PopOffset();
			if(fTotal > mLayout.mfRowMax) mLayout.mfRowMax = fTotal;
		}

		void AddHorizontalSpace(float afWidth, float afHeight)
		{
			if(mOffset != eOffset_Layout) return;
			GetFinalPosition(cVector3f(0), cVector2f(afWidth, afHeight));
		}

		/** Ends the row and leaves afHeight under it. */
		void AddVerticalSpace(float afHeight)
		{
			if(mOffset != eOffset_Layout) return;
			mLayout.mvCursor.y += mLayout.mfRowMax + afHeight;
			mLayout.mvCursor.x = mLayout.mvStart.x;
			mLayout.mfTotal += afHeight;
			mLayout.mfRowMax = 0;
		}

		cGroup mGroup;
		cGroup mClipGroup;
		cLayout mLayout;
		eOffset mOffset = eOffset_None;

	private:
		void PopOffset()
		{
			if(mvOffsets.empty()) return;
			mOffset = mvOffsets.back();
			mvOffsets.pop_back();
		}

		std::vector<cGroup> mvGroups;
		std::vector<cGroup> mvClipGroups;
		std::vector<cLayout> mvLayouts;
		std::vector<eOffset> mvOffsets;
	};

}
