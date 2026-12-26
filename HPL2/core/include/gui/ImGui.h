/*
 * HPL3-style immediate-mode GUI (retail hpl::cImGui in Soma.bin.x86_64).
 *
 * Widgets are declared every frame between Begin() and End(); per-widget
 * state (focus, toggles, slider values, ...) lives in the cImGui keyed by the
 * widget name, and drawing goes straight to a cGuiSet, which sorts by z and
 * renders with the rest of the GUI. Positions are in the set's virtual
 * coordinates, relative to the current group/layout.
 */
#pragma once

#include "gui/ImGuiNavigation.h"
#include "gui/ImGuiTimers.h"
#include "gui/ImGuiTypes.h"
#include "gui/GuiTypes.h"
#include "graphics/Image.h"
#include "resources/ResourceBase.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace hpl {
  class IReflection;

	class cGui;
	class cGuiSet;
	class cGuiGfxElement;
	class cGuiClipRegion;
	class cResources;
	class iFontData;

	class cImGui
	{
	public:
		static void Reflect(hpl::IReflection& context);
		cImGui(const tString& asName, cGui* apGui, cGuiSet* apSet, cResources* apResources);
		~cImGui();

		////////////////////////////////
		// Frame
		void Begin(float afTimeStep);
		void End();
		void DestroyAssets();
		void ClearStates();

		////////////////////////////////
		// Input
		void SendMousePosition(const cVector2l& avPos, const cVector2l& avRel);
		void SendMouseVirtualPosition(const cVector2f& avPos, const cVector2f& avRel);
		void SendAction(eImGuiAction aAction, bool abDown, bool abTriggered);
		bool ActionTriggered(eImGuiAction aAction, bool abCheckIfUsed = false);
		bool ActionIsDown(eImGuiAction aAction, bool abCheckIfUsed = false);
		const cVector2f& GetMouseRel() { return mvMouseRel; }
		cVector3f GetMouseRel3D() { return cVector3f(mvMouseRel.x, mvMouseRel.y, 0); }
		const cVector2f& GetMousePosition() { return mvMousePos; }
		cVector3f GetMousePosition3D() { return cVector3f(mvMousePos.x, mvMousePos.y, 0); }
		bool CheckMouseHasMoved() { return mbMouseMoved; }

		void SetFocus(const tString& asWidgetName);
		void SetAlignment(eImGuiAlign aAlign) { mAlignment = aAlign; }
		void SetUIMoveGroupFlags(int alGroupFlags) { mlUIMoveGroupFlags = alGroupFlags; }
		void SetUIMoveWrapMode(eImGuiWrap aWrap) { mUIMoveWrap = aWrap; }

		////////////////////////////////
		// States
		int GetStateInt(uint64_t alId, int alDefault = 0);
		float GetStateFloat(uint64_t alId, float afDefault = 0);
		cVector3f GetStateVector3f(uint64_t alId, const cVector3f& avDefault = 0);
		cColor GetStateColor(uint64_t alId, const cColor& aDefault = cColor(1, 1));
		/** State variables, fades and timers, for save files: ar.Var(name, container). */
		template <class A> void SerializeState(A& ar)
		{
			ar.Var("Int", m_mapInt); ar.Var("Float", m_mapFloat); ar.Var("Vec", m_mapVec); ar.Var("Color", m_mapColor);
			ar.Var("Fades", m_mapFades); ar.Var("Oscillate", m_mapOscillate); ar.Var("TimerList", mTimers.GetList());
		}
		void SetStateInt(uint64_t alId, int alVal) { m_mapInt[alId] = alVal; }
		void SetStateFloat(uint64_t alId, float afVal) { m_mapFloat[alId] = afVal; }
		void SetStateVector3f(uint64_t alId, const cVector3f& avVal) { m_mapVec[alId] = avVal; }
		void SetStateColor(uint64_t alId, const cColor& aVal) { m_mapColor[alId] = aVal; }
		void IncStateInt(uint64_t alId, int alVal) { m_mapInt[alId] += alVal; }
		void IncStateFloat(uint64_t alId, float afVal) { m_mapFloat[alId] += afVal; }
		void IncStateVector3f(uint64_t alId, const cVector3f& avVal);
		void IncStateColor(uint64_t alId, const cColor& aVal);

		int GetStateInt(const tString& asName, int alDefault = 0) { return GetStateInt(NameToId(asName), alDefault); }
		float GetStateFloat(const tString& asName, float afDefault = 0) { return GetStateFloat(NameToId(asName), afDefault); }
		cVector3f GetStateVector3f(const tString& asName, const cVector3f& avDefault = 0) { return GetStateVector3f(NameToId(asName), avDefault); }
		cColor GetStateColor(const tString& asName, const cColor& aDefault = cColor(1, 1)) { return GetStateColor(NameToId(asName), aDefault); }
		void SetStateInt(const tString& asName, int alVal) { SetStateInt(NameToId(asName), alVal); }
		void SetStateFloat(const tString& asName, float afVal) { SetStateFloat(NameToId(asName), afVal); }
		void SetStateVector3f(const tString& asName, const cVector3f& avVal) { SetStateVector3f(NameToId(asName), avVal); }
		void SetStateColor(const tString& asName, const cColor& aVal) { SetStateColor(NameToId(asName), aVal); }
		void IncStateInt(const tString& asName, int alVal) { IncStateInt(NameToId(asName), alVal); }
		void IncStateFloat(const tString& asName, float afVal) { IncStateFloat(NameToId(asName), afVal); }
		void IncStateVector3f(const tString& asName, const cVector3f& avVal) { IncStateVector3f(NameToId(asName), avVal); }
		void IncStateColor(const tString& asName, const cColor& aVal) { IncStateColor(NameToId(asName), aVal); }

		////////////////////////////////
		// Fades (animate a state variable towards a goal)
		void FadeStateFloat(const tString& asName, float afGoal, float afTime, eEasing aType = eEasing_QuadInOut, bool abReplaceIfExist = true);
		void FadeStateVector3f(const tString& asName, const cVector3f& avGoal, float afTime, eEasing aType = eEasing_QuadInOut, bool abReplaceIfExist = true);
		void FadeStateColor(const tString& asName, const cColor& aGoal, float afTime, eEasing aType = eEasing_QuadInOut, bool abReplaceIfExist = true);
		void StopFade(const tString& asName);
		bool FadeOver(const tString& asName);
		bool IsFading(const tString& asName);
		float FadeOscillateFloat(const tString& asName, float afStart, float afGoal, float afTime, eEasing aType = eEasing_QuadInOut);
		cVector3f FadeOscillateVector3f(const tString& asName, const cVector3f& avStart, const cVector3f& avGoal, float afTime, eEasing aType = eEasing_QuadInOut);
		cColor FadeOscillateColor(const tString& asName, const cColor& aStart, const cColor& aGoal, float afTime, eEasing aType = eEasing_QuadInOut);

		////////////////////////////////
		// Timers
		void AddTimer(const tString& asName, float afTime);
		bool RepeatTimer(const tString& asName, float afTime);
		void StopTimer(const tString& asName);
		bool TimerOver(const tString& asName);
		bool TimerExists(const tString& asName);

		////////////////////////////////
		// Modifiers (apply to the widgets declared after them)
		void SetModColorMul(const cColor& aCol) { mMods.mColorMul = aCol; }
		void SetModTextColorMul(const cColor& aCol) { mMods.mTextColorMul = aCol; }
		void SetModUseUIPos(bool abX) { mMods.mbUseUIPos = abX; }
		void SetModUseInput(bool abX) { mMods.mbUseInput = abX; }
		void SetModUISizeHoriExpansion(float afNeg, float afPos) { mMods.mvHoriExpansion = cVector2f(afNeg, afPos); }
		void SetModUISizeVertExpansion(float afNeg, float afPos) { mMods.mvVertExpansion = cVector2f(afNeg, afPos); }
		void SetModRotateAngle(float afX) { mMods.mfRotateAngle = afX; }
		void SetModRotateCustomPivot(bool abX) { mMods.mbRotateCustomPivot = abX; }
		void SetModRotatePivot(const cVector2f& avPivot) { mMods.mvRotatePivot = avPivot; }
		void SetModGfx(const cImGuiGfx& aGfx) { mMods.mbUseGfx = true; mMods.mGfx = aGfx; }
		void ResetModifiers() { mMods = cModifiers(); }
		void PushModifiers() { mvModStack.push_back(mMods); }
		void PopModifiers();

		////////////////////////////////
		// Previous widget
		bool PrevPressed() { return mPrev.mbPressed; }
		bool PrevBecamePressed() { return mPrev.mbBecamePressed; }
		bool PrevInFocus() { return mPrev.mbInFocus; }
		const cVector3f& PrevPosition() { return mPrev.mvPos; }
		const cVector2f& PrevSize() { return mPrev.mvSize; }
		bool PrevBecameInFocus() { return mPrev.mbBecameInFocus; }
		bool PrevWasInFocus() { return mPrev.mbWasInFocus; }
		bool PrevMouseOver() { return mPrev.mbMouseOver; }
		/** The user just changed the value of the widget (not set for every frame it is drawn). */
		bool PrevUpdated() { return mPrev.mbUpdated; }
		void ClearPrevData() { mPrev = cPrevData(); }

		////////////////////////////////
		// Groups, clipping, layouts
		void GroupBegin(const cVector3f& avPos, const cVector2f& avSize = 0, bool abClip = false);
		void GroupEnd();
		const cVector3f& GetCurrentGroupPos();
		const cVector2f& GetCurrentGroupSize();
		void ClipAreaBegin(const cVector3f& avPos, const cVector2f& avSize);
		void ClipAreaEnd();
		void LayoutBegin(eImGuiLayout aType, const cVector3f& avPos = 0, const cVector2f& avSize = -1, const cVector2f& avSpacing = 0);
		void LayoutEnd();
		void AddLayoutHorizontalSpace(float afWidth, float afHeight = 0);
		void AddLayoutVerticalSpace(float afHeight);

		////////////////////////////////
		// Item lists (multi select / multi toggle)
		void AddItemString(const tWString& asStr);
		void AddItemStringList(const tWString& asStrList);
		void AddItemGfx(const cImGuiGfx& aGfx);
		void ClearItems();

		////////////////////////////////
		// Widgets
		void DoMouse(const cImGuiGfx& aGfx, const cVector3f& avOffset = 0, const cVector2f& avSize = -1);
		bool DoButton(const tString& asName, const tWString& asText, const cImGuiButtonData& aData, const cVector3f& avPos = 0, const cVector2f& avSize = -1);
		bool DoRepeatButton(const tString& asName, const tWString& asText, const cImGuiButtonData& aData, const cVector3f& avPos = 0, const cVector2f& avSize = -1);
		bool DoToggleButton(const tString& asName, const tWString& asText, bool abDefaultChecked, const cImGuiButtonData& aData, const cVector3f& avPos = 0, const cVector2f& avSize = -1);
		float DoSliderHorizontal(const tString& asName, float afDefault, float afMin, float afMax, float afStepSize, const cImGuiSliderData& aData, const cVector3f& avPos = 0, const cVector2f& avSize = -1);
		float DoSliderVertical(const tString& asName, float afDefault, float afMin, float afMax, float afStepSize, const cImGuiSliderData& aData, const cVector3f& avPos = 0, const cVector2f& avSize = -1);
		void DoLabel(const tWString& asText, const cImGuiLabelData& aData, const cVector3f& avPos = 0, const cVector2f& avSize = -1, float afFontSizeMul = 1);
		void DoImage(const cImGuiGfx& aGfx, const cVector3f& avPos = 0, const cVector2f& avSize = -1);
		int DoMultiToggle(const tString& asName, int alDefaultSelected, unsigned int alColumnNum, const cVector2f& avSpacing, const cImGuiButtonData& aData, const cVector3f& avPos, const cVector2f& avSize);
		bool DoCheckBox(const tString& asName, const tWString& asText, bool abDefaultChecked, const cImGuiCheckBoxData& aData, const cVector3f& avPos = 0, const cVector2f& avSize = -1);
		float DoTextFrame(const tWString& asText, const cVector2f& avEdgeSpacing, float afRowSpace, float afStartRowOffset, const cImGuiTextFrameData& aData, const cVector3f& avPos, const cVector2f& avSize);
		int DoMultiSelect(const tString& asName, int alDefaultSelected, const cImGuiMultiSelectData& aData, const cVector3f& avPos = 0, const cVector2f& avSize = -1);
		void DoFrame(const cImGuiFrameData& aData, const cVector3f& avPos = 0, const cVector2f& avSize = -1);
		void DoWindowStart(const tWString& asCaption, const cImGuiWindowData& aData, const cVector3f& avPos = 0, const cVector2f& avSize = -1, bool abClip = true);
		void DoWindowEnd();
		void DoGauge(const cImGuiGaugeData& aData, float afFillAmount, const cVector3f& avPos = 0, const cVector2f& avSize = -1);

		// Overloads that use the default widget data.
		bool DoButton(const tString& asName, const tWString& asText, const cVector3f& avPos = 0, const cVector2f& avSize = -1) { return DoButton(asName, asText, mDefButton, avPos, avSize); }
		bool DoRepeatButton(const tString& asName, const tWString& asText, const cVector3f& avPos = 0, const cVector2f& avSize = -1) { return DoRepeatButton(asName, asText, mDefButton, avPos, avSize); }
		bool DoToggleButton(const tString& asName, const tWString& asText, bool abDefaultChecked, const cVector3f& avPos = 0, const cVector2f& avSize = -1) { return DoToggleButton(asName, asText, abDefaultChecked, mDefButton, avPos, avSize); }
		float DoSliderHorizontal(const tString& asName, float afDefault, float afMin, float afMax, float afStepSize, const cVector3f& avPos = 0, const cVector2f& avSize = -1) { return DoSliderHorizontal(asName, afDefault, afMin, afMax, afStepSize, mDefSliderH, avPos, avSize); }
		float DoSliderVertical(const tString& asName, float afDefault, float afMin, float afMax, float afStepSize, const cVector3f& avPos = 0, const cVector2f& avSize = -1) { return DoSliderVertical(asName, afDefault, afMin, afMax, afStepSize, mDefSliderV, avPos, avSize); }
		void DoLabel(const tWString& asText, const cVector3f& avPos = 0, const cVector2f& avSize = -1, float afFontSizeMul = 1) { DoLabel(asText, mDefLabel, avPos, avSize, afFontSizeMul); }
		int DoMultiToggle(const tString& asName, int alDefaultSelected, unsigned int alColumnNum, const cVector2f& avSpacing, const cVector3f& avPos, const cVector2f& avSize) { return DoMultiToggle(asName, alDefaultSelected, alColumnNum, avSpacing, mDefButton, avPos, avSize); }
		bool DoCheckBox(const tString& asName, const tWString& asText, bool abDefaultChecked, const cVector3f& avPos = 0, const cVector2f& avSize = -1) { return DoCheckBox(asName, asText, abDefaultChecked, mDefCheckBox, avPos, avSize); }
		float DoTextFrame(const tWString& asText, const cVector2f& avEdgeSpacing, float afRowSpace, float afStartRowOffset, const cVector3f& avPos, const cVector2f& avSize) { return DoTextFrame(asText, avEdgeSpacing, afRowSpace, afStartRowOffset, mDefTextFrame, avPos, avSize); }
		int DoMultiSelect(const tString& asName, int alDefaultSelected, const cVector3f& avPos = 0, const cVector2f& avSize = -1) { return DoMultiSelect(asName, alDefaultSelected, mDefMultiSelect, avPos, avSize); }
		void DoFrame(const cVector3f& avPos = 0, const cVector2f& avSize = -1) { DoFrame(mDefFrame, avPos, avSize); }
		void DoWindowStart(const tWString& asCaption, const cVector3f& avPos = 0, const cVector2f& avSize = -1, bool abClip = true) { DoWindowStart(asCaption, mDefWindow, avPos, avSize, abClip); }
		void DoGauge(float afFillAmount, const cVector3f& avPos = 0, const cVector2f& avSize = -1) { DoGauge(mDefGauge, afFillAmount, avPos, avSize); }

		////////////////////////////////
		// Defaults (the overloads without a data argument use these)
		void SetDefaultButton(const cImGuiButtonData& aData) { mDefButton = aData; }
		const cImGuiButtonData& GetDefaultButton() { return mDefButton; }
		void SetDefaultSliderHorizontal(const cImGuiSliderData& aData) { mDefSliderH = aData; }
		const cImGuiSliderData& GetDefaultSliderHorizontal() { return mDefSliderH; }
		void SetDefaultSliderVertical(const cImGuiSliderData& aData) { mDefSliderV = aData; }
		const cImGuiSliderData& GetDefaultSliderVertical() { return mDefSliderV; }
		void SetDefaultLabel(const cImGuiLabelData& aData) { mDefLabel = aData; }
		const cImGuiLabelData& GetDefaultLabel() { return mDefLabel; }
		void SetDefaultCheckBox(const cImGuiCheckBoxData& aData) { mDefCheckBox = aData; }
		const cImGuiCheckBoxData& GetDefaultCheckBox() { return mDefCheckBox; }
		void SetDefaultTextFrame(const cImGuiTextFrameData& aData) { mDefTextFrame = aData; }
		const cImGuiTextFrameData& GetDefaultTextFrame() { return mDefTextFrame; }
		void SetDefaultMultiSelect(const cImGuiMultiSelectData& aData) { mDefMultiSelect = aData; }
		const cImGuiMultiSelectData& GetDefaultMultiSelect() { return mDefMultiSelect; }
		void SetDefaultFrame(const cImGuiFrameData& aData) { mDefFrame = aData; }
		const cImGuiFrameData& GetDefaultFrame() { return mDefFrame; }
		void SetDefaultWindow(const cImGuiWindowData& aData) { mDefWindow = aData; }
		const cImGuiWindowData& GetDefaultWindow() { return mDefWindow; }
		void SetDefaultGauge(const cImGuiGaugeData& aData) { mDefGauge = aData; }
		const cImGuiGaugeData& GetDefaultGauge() { return mDefGauge; }

		////////////////////////////////
		// Misc
		const tString& GetName() { return msName; }
		cGuiSet* GetSet() { return mpSet; }
		void SetShowMouseAutomatically(bool abX) { mbShowMouseAuto = abX; }
		bool GetShowMouseAutomatically() { return mbShowMouseAuto; }
		void SetShowMouse(bool abX) { mbShowMouse = abX; }
		bool GetShowMouse() { return mbShowMouse; }
		bool IsFirstRun() { return mbFirstRun; }
		void SetDefaultMouse(const cImGuiGfx& aGfx) { mDefMouse = aGfx; }
		void SetDefaultFont(const cImGuiFont& aFont) { mDefFont = aFont; }
		const cImGuiFont& GetDefaultFont() { return mDefFont; }
		float GetTimeStep() { return mfTimeStep; }
		float GetTimeCount() { return mfTimeCount; }
		void SetDrawUIDebugBoxes(bool abX) { mbDrawDebugBoxes = abX; }
		/** Gfx and text draws issued since Begin() (diagnostics). */
		int GetDrawCount() const { return mlDrawCount; }

		////////////////////////////////
		// Drawing
		void DrawLine(const cVector2f& avStart, const cVector2f& avEnd, float afZ, float afThickness = 1, const cColor& aCol = cColor(1, 1), const cImGuiGfx& aGfx = cImGuiGfx());
		void DrawGfx(const cImGuiGfx& aGfx, const cVector3f& avPos, const cVector2f& avSize = -1, const cColor& aCol = cColor(1, 1));
		void DrawAlignedGfx(const cImGuiGfx& aGfx, const cVector3f& avPos, eImGuiAlign aAlign, const cVector2f& avSize = -1, const cColor& aCol = cColor(1, 1));
		// Per-corner colours are not supported by cGuiSet yet; they are ignored.
		void DrawGfx(const cImGuiGfx& aGfx, const cVector3f& avPos, const cVector2f& avSize, const cColor& aCol, const cColor&, const cColor&, const cColor&, const cColor&) { DrawGfx(aGfx, avPos, avSize, aCol); }
		void DrawAlignedGfx(const cImGuiGfx& aGfx, const cVector3f& avPos, eImGuiAlign aAlign, const cVector2f& avSize, const cColor& aCol, const cColor&, const cColor&, const cColor&, const cColor&) { DrawAlignedGfx(aGfx, avPos, aAlign, avSize, aCol); }
		void DrawFont(const tWString& asText, const cImGuiFont& aFont, const cVector3f& avPos, eFontAlign aAlign, const cVector2f& avSizeMul = 1, const cColor& aColMul = cColor(1, 1));
		void DrawFrame(const cImGuiFrameGfx& aGfx, const cVector3f& avPos, const cVector2f& avSize = -1, const cColor& aCol = cColor(1, 1));
		void AddLineStripVertex(const cVector2f& avVertex) { mvLineStrip.push_back(avVertex); }
		void DrawAndClearLineStrip(float afZ, float afThickness, const cColor& aCol = cColor(1, 1), const cImGuiGfx& aGfx = cImGuiGfx());

		////////////////////////////////
		// Widget helpers (exposed to scripts for custom widgets)
		bool CheckCurrentWidgetBecamePressed(const tString& asName, bool abCheckConfirm, bool abCheckMouseLeft);
		bool CheckCurrentWidgetIsPressed(const tString& asName, bool abCheckConfirm, bool abCheckMouseLeft);
		bool CheckIsPressedAction(bool abCheckConfirm, bool abCheckMouseLeft);
		bool CheckBecamePressedAction(bool abCheckConfirm, bool abCheckMouseLeft);
		int GetDefaultOrCurrentInt(uint64_t alDefaultVarId, uint64_t alCurrentVarId, int alDefault);
		float GetDefaultOrCurrentFloat(uint64_t alDefaultVarId, uint64_t alCurrentVarId, float afDefault);
		void LockMouseFocus() { mbMouseFocusLocked = true; }
		bool MouseFocusIsLocked() { return mbMouseFocusLocked; }
		cVector2f CalcWidgetSize(const cVector2f& avArgSize, const cVector2f& avDefaultSize);
		void SetupWidgetRect(const cVector3f& avInPos, const cVector2f& avInSize, cVector3f& avOutPos, cVector2f& avOutSize, const cVector2f& avDefaultSize, const cImGuiGfx& aGfx);
		void SetUpAlignment(const cVector3f& avPos, const cVector2f& avSize, cVector3f& avAlignedPos, eImGuiAlign aAlign);
		bool CheckMouseOver(const cVector3f& avPos, const cVector2f& avSize);
		cVector2f GetUsedGfxSize(const cImGuiGfx& aGfx, const cVector2f& avCustomSize);
		cVector2f GetGfxSize(const cImGuiGfx& aGfx);
		float GetFontLength(const cImGuiFont& aFont, float afSizeMul, const tWString& asText);
		void GetFontWordWrapRows(const cImGuiFont& aFont, float afSizeMul, const tWString& asText, float afLineWidth, std::vector<tWString>& avLines, std::vector<bool>& avRowEndedWithNewLine);
		const cVector2f& GetUsedFontSize(const cImGuiFont& aFont);
		uint64_t GetIdFromNameAndCheckCollision(const tString& asName, int alTableIdx);
		/**
		 * Replays the draws recorded by the last Begin()/End() into the set
		 * (retail cImGui::DrawAll). Widgets run at the logic rate; this runs
		 * every rendered frame, since the set's render list is per frame.
		 */
		void DrawAll();
		/** Drops the recorded draws (retail cImGui::ClearDrawInstances). */
		void ClearDrawInstances();

		static uint64_t NameToId(const tString& asName);
		static float Ease(eEasing aType, float afT);

	private:
		struct cModifiers
		{
			cColor mColorMul = cColor(1, 1);
			cColor mTextColorMul = cColor(1, 1);
			bool mbUseUIPos = true;
			bool mbUseInput = true;
			cVector2f mvHoriExpansion = 0;
			cVector2f mvVertExpansion = 0;
			float mfRotateAngle = 0;
			bool mbRotateCustomPivot = false;
			cVector2f mvRotatePivot = 0;
			bool mbUseGfx = false;
			cImGuiGfx mGfx;
		};
		struct cPrevData
		{
			bool mbPressed = false, mbBecamePressed = false, mbInFocus = false, mbBecameInFocus = false;
			bool mbWasInFocus = false, mbMouseOver = false, mbUpdated = false;
			cVector3f mvPos = 0;
			cVector2f mvSize = 0;
		};
		struct cFade
		{
			int mlType = 0; // 0 float, 1 vector, 2 color
			cColor mStart, mGoal;
			float mfTime = 0, mfElapsed = 0;
			bool mbOver = false; // reached the goal this frame; End() removes it
			eEasing mEasing = eEasing_Linear;
			template <class A> void SerializeState(A& ar)
			{
				ar.Var("Type", mlType); ar.Var("Start", mStart); ar.Var("Goal", mGoal);
				ar.Var("Time", mfTime); ar.Var("Elapsed", mfElapsed); ar.Var("Easing", mEasing);
			}
		};
		struct cAction
		{
			bool mbDown = false, mbTriggered = false, mbUsed = false;
		};

		// Retail cImGui::GetFinalPosition: a widget-local position to an
		// absolute one (current group or layout cursor); advances the layout.
		cVector3f GetFinalPosition(const cVector3f& avPos, const cVector2f& avSize);
		bool UpdateWidget(const tString& asName, const cVector3f& avPos, const cVector2f& avSize, bool abFocusable = true);
		cColor Mul(const cColor& aA, const cColor& aB) const;

		cGuiGfxElement* GetGfxElement(const cImGuiGfx& aGfx);
		iFontData* GetFont(const cImGuiFont& aFont);
		cVector2f FontSize(const cImGuiFont& aFont) const;
		void DrawText(const tWString& asText, const cImGuiFont& aFont, const cVector3f& avPos, const cVector2f& avSize, eFontAlign aAlign, const cColor& aCol, float afSizeMul);
		void DrawRawGfx(cGuiGfxElement* apGfx, const cImGuiGfx& aGfx, const cVector3f& avPos, const cVector2f& avSize, const cColor& aCol);
		void ApplyFade(uint64_t alId, cFade& aFade);
		void StartFade(uint64_t alId, int alType, const cColor& aStart, const cColor& aGoal, float afTime, eEasing aType);

		tString msName;
		cGui* mpGui;
		cGuiSet* mpSet;
		cResources* mpResources;

		float mfTimeStep = 0;
		float mfTimeCount = 0;
		bool mbFirstRun = true;
		bool mbInFrame = false;

		// Input
		cVector2f mvMousePos = 0;
		cVector2f mvMouseRel = 0;
		bool mbMouseMoved = false;
		cAction mvActions[eImGuiAction_LastEnum];
		bool mbMouseFocusLocked = false;

		// Focus: the focused widget, the widgets that had the focus when they
		// were last declared, and where the widgets of this frame are.
		uint64_t mlFocusId = 0;
		std::set<uint64_t> m_setWasInFocus;
		cImGuiNavigation mNavigation;
		uint64_t mlPressedId = 0;
		bool mbWidgetBecamePressed = false; // this frame
		void UpdateUIMovement();

		eImGuiAlign mAlignment = eImGuiAlign_TopLeft;
		int mlUIMoveGroupFlags = 1;
		eImGuiWrap mUIMoveWrap = eImGuiWrap_XY;

		std::map<uint64_t, int> m_mapInt;
		std::map<uint64_t, float> m_mapFloat;
		std::map<uint64_t, cVector3f> m_mapVec;
		std::map<uint64_t, cColor> m_mapColor;
		std::map<uint64_t, cFade> m_mapFades;
		std::map<uint64_t, float> m_mapOscillate;
		std::set<uint64_t> m_setOscillateUsed; // asked for this frame
		cImGuiTimers mTimers;

		cModifiers mMods;
		std::vector<cModifiers> mvModStack;
		cPrevData mPrev;

		// Groups, layouts and the offset mode (retail positioning core).
		cImGuiLayoutState mUI;
		// Draw clip to go back to at the end of each open clipping group.
		std::vector<int> mvGroupPrevClips;
		std::vector<int> mvClipStack;

		// Recorded draws. A clip is a rectangle inside its parent clip (-1 = no
		// clipping).
		struct cClipRect { int mlParent; cVector3f mvPos; cVector2f mvSize; };
		struct cDrawInstance
		{
			cGuiGfxElement* mpGfx = nullptr;
			iFontData* mpFont = nullptr;
			tWString msText;
			cVector3f mvPos;
			cVector2f mvSize;
			cVector2f mvUVMin = 0;
			cVector2f mvUVMax = 1;
			cColor mColor;
			eGuiMaterial mMaterial;
			eFontAlign mAlign = eFontAlign_Left;
			float mfAngle = 0;
			bool mbCustomPivot = false;
			cVector3f mvPivot = 0;
			int mlClip = -1;
		};
		std::vector<cClipRect> mvClipRects;
		std::vector<cDrawInstance> mvDrawInstances;
		int mlCurrentClip = -1;
		void PushClip(const cVector3f& avPos, const cVector2f& avSize);

		struct cItem { tWString msText; cImGuiGfx mGfx; bool mbGfx = false; };
		std::vector<cItem> mvItems;
		std::vector<cVector2f> mvLineStrip;
		std::vector<std::pair<cVector3f, cVector2f>> mvWindowStack;

		bool mbShowMouseAuto = true;
		bool mbShowMouse = false;
		bool mbDrawDebugBoxes = false;

		cImGuiGfx mDefMouse;
		cImGuiFont mDefFont;
		cImGuiButtonData mDefButton;
		cImGuiSliderData mDefSliderH, mDefSliderV;
		cImGuiLabelData mDefLabel;
		cImGuiCheckBoxData mDefCheckBox;
		cImGuiTextFrameData mDefTextFrame;
		cImGuiMultiSelectData mDefMultiSelect;
		cImGuiFrameData mDefFrame;
		cImGuiWindowData mDefWindow;
		cImGuiGaugeData mDefGauge;

		std::map<tString, cGuiGfxElement*> m_mapGfx;
		// Special textures can be replaced under the same name. Recorded draws
		// may still point at the old element, so all of them are kept.
		struct cSpecialGfx { SharedResourceHandle<Image> mpImage; eGuiMaterial mMaterial; cGuiGfxElement* mpGfx; };
		std::vector<cSpecialGfx> mvSpecialGfx;
		std::map<tString, SharedResourceHandle<iFontData>> m_mapFonts;
		cVector2f mvTempSize = 0;
		int mlDrawCount = 0;
	};

}
