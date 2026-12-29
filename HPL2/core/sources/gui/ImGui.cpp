/*
 * HPL3-style immediate-mode GUI. See gui/ImGui.h.
 */
#include "gui/ImGui.h"
#include "gui/ImGuiUV.h"

#include "graphics/FontData.h"
#include "graphics/Image.h"
#include "gui/Gui.h"
#include "gui/GuiGfxElement.h"
#include "gui/GuiSet.h"
#include "math/Math.h"
#include "resources/FontManager.h"
#include "resources/Resources.h"
#include "system/LowLevelSystem.h"
#include "system/String.h"

#include <algorithm>
#include <cstdlib>
#include <cmath>

namespace hpl {

	namespace {
		constexpr float kPi = 3.14159265358979f;

		cColor LerpColor(const cColor& a, const cColor& b, float t)
		{
			return cColor(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t);
		}
		cColor Vec3ToColor(const cVector3f& v) { return cColor(v.x, v.y, v.z, 1); }
		cVector3f ColorToVec3(const cColor& c) { return cVector3f(c.r, c.g, c.b); }
	}

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	cImGui::cImGui(const tString& asName, cGui* apGui, cGuiSet* apSet, cResources* apResources)
		: msName(asName), mpGui(apGui), mpSet(apSet), mpResources(apResources)
	{
	}

	cImGui::~cImGui()
	{
		DestroyAssets();
	}

	//////////////////////////////////////////////////////////////////////////
	// FRAME
	//////////////////////////////////////////////////////////////////////////

	void cImGui::Begin(float afTimeStep)
	{
		mfTimeStep = afTimeStep;
		mfTimeCount += afTimeStep;
		mlDrawCount = 0;
		mbInFrame = true;

		// Timers count down; fades advance and write their state variables.
		mTimers.BeginFrame(afTimeStep);
		for(auto it = m_mapFades.begin(); it != m_mapFades.end(); ++it)
		{
			it->second.mfElapsed = std::min(it->second.mfElapsed + afTimeStep, it->second.mfTime);
			it->second.mbOver = it->second.mfElapsed >= it->second.mfTime;
			ApplyFade(it->first, it->second);
		}
		for(auto& osc : m_mapOscillate) osc.second += afTimeStep;

		// Root group covers the whole set.
		mUI.Reset(mpSet ? mpSet->GetVirtualSize() : cVector2f(800, 600));
		mvGroupPrevClips.clear();
		// A script exception can leave groups/clips open. The set frees its
		// child clip regions at buffer swap, so never keep drawing through one.
		// Draws are recorded from here to End() and replayed by DrawAll().
		ClearDrawInstances();
		mvItems.clear();
		mvClipStack.clear();
		mvWindowStack.clear();
		mMods = cModifiers();
		mvModStack.clear();
		mAlignment = eImGuiAlign_TopLeft;

		mlUIMoveGroupFlags = 1;
		mUIMoveWrap = eImGuiWrap_XY;
		mNavigation.BeginFrame();
		mbWidgetBecamePressed = false;

		if(ActionIsDown(eImGuiAction_MouseLeft) == false && ActionIsDown(eImGuiAction_Confirm) == false)
			mlPressedId = 0;
		mbMouseFocusLocked = false;
	}

	void cImGui::End()
	{
		mlCurrentClip = -1;
		mUI.CloseAll();
		mvGroupPrevClips.clear();
		mvClipStack.clear();
		mvWindowStack.clear();
		mvModStack.clear();
		if(mbShowMouseAuto) mbShowMouse = true;
		UpdateUIMovement();
		mbInFrame = false;
		mbFirstRun = false;
		mbMouseMoved = false;
		mvMouseRel = 0;
		for(auto& action : mvActions) action = cAction();

		mTimers.EndFrame();
		// Retail UpdateFadersEnd: the same for fades and FadeOver.
		for(auto it = m_mapFades.begin(); it != m_mapFades.end();)
		{
			if(it->second.mbOver) it = m_mapFades.erase(it);
			else ++it;
		}
		// Retail UpdateOscillFadersEnd: one that was not drawn starts over.
		for(auto it = m_mapOscillate.begin(); it != m_mapOscillate.end();)
		{
			if(m_setOscillateUsed.count(it->first) == 0) it = m_mapOscillate.erase(it);
			else ++it;
		}
		m_setOscillateUsed.clear();
	}

	// Retail cImGui::UpdateUIMovement. Runs after the script, so an action the
	// script or a widget already used (say, to change a value) moves nothing.
	void cImGui::UpdateUIMovement()
	{
		int lDirX = 0, lDirY = 0;
		if(ActionTriggered(eImGuiAction_Up, true)) lDirY = -1;
		else if(ActionTriggered(eImGuiAction_Down, true)) lDirY = 1;
		else if(ActionTriggered(eImGuiAction_Right, true)) lDirX = 1;
		else if(ActionTriggered(eImGuiAction_Left, true)) lDirX = -1;
		// Confirm with nothing focused only picks the first widget.
		else if(mlFocusId != 0 || ActionTriggered(eImGuiAction_Confirm, true) == false) return;

		mlFocusId = mNavigation.Move(mlFocusId, lDirX, lDirY);
	}

	void cImGui::ClearDrawInstances()
	{
		mvDrawInstances.clear();
		mvClipRects.clear();
		mlCurrentClip = -1;
	}

	void cImGui::DrawAll()
	{
		if(mpSet == nullptr) return;
		std::vector<cGuiClipRegion> vRegions(mvClipRects.size());
		auto region = [&](int alIdx) {
			return alIdx < 0 ? cGuiClipRegion() : vRegions[alIdx];
		};
		for(size_t i = 0; i < mvClipRects.size(); ++i)
			vRegions[i] = region(mvClipRects[i].mlParent).Intersect(mvClipRects[i].mvPos, mvClipRects[i].mvSize);

		for(const cDrawInstance& inst : mvDrawInstances)
		{
			mpSet->SetCurrentClipRegion(region(inst.mlClip));
			if(inst.mpFont)
				mpSet->DrawFont(inst.msText, inst.mpFont, inst.mvPos, inst.mvSize, inst.mColor, inst.mAlign, inst.mMaterial);
			else
				mpSet->DrawGfxPart(inst.mpGfx, inst.mvPos, inst.mvSize, inst.mvUVMin, inst.mvUVMax, inst.mColor, inst.mMaterial,
								   inst.mfAngle, inst.mbCustomPivot, inst.mvPivot);
		}
		mpSet->SetCurrentClipRegion(cGuiClipRegion());
	}

	void cImGui::DestroyAssets()
	{
		// Recorded draws point at the gfx elements destroyed here.
		ClearDrawInstances();
		if(mpGui)
		{
			for(auto& gfx : m_mapGfx)
				if(gfx.second) mpGui->DestroyGfx(gfx.second);
		}
		m_mapGfx.clear();
		if(mpGui)
		{
			for(auto& gfx : mvSpecialGfx) mpGui->DestroyGfx(gfx.mpGfx);
		}
		mvSpecialGfx.clear();
		m_mapFonts.clear();
	}

	void cImGui::ClearStates()
	{
		m_mapInt.clear();
		m_mapFloat.clear();
		m_mapVec.clear();
		m_mapColor.clear();
		m_mapFades.clear();
		m_mapOscillate.clear();
		mTimers.Clear();
		mlFocusId = 0;
		m_setWasInFocus.clear();
		mNavigation.ClearLastMove();
		mbFirstRun = true;
	}

	//////////////////////////////////////////////////////////////////////////
	// INPUT
	//////////////////////////////////////////////////////////////////////////

	void cImGui::SendMousePosition(const cVector2l& avPos, const cVector2l& avRel)
	{
		SendMouseVirtualPosition(cVector2f((float)avPos.x, (float)avPos.y), cVector2f((float)avRel.x, (float)avRel.y));
	}

	void cImGui::SendMouseVirtualPosition(const cVector2f& avPos, const cVector2f& avRel)
	{
		if(avRel.x != 0 || avRel.y != 0 || avPos != mvMousePos) mbMouseMoved = true;
		mvMousePos = avPos;
		mvMouseRel += avRel;
	}

	void cImGui::SendAction(eImGuiAction aAction, bool abDown, bool abTriggered)
	{
		if(aAction < 0 || aAction >= eImGuiAction_LastEnum) return;
		cAction& action = mvActions[aAction];
		action.mbDown = action.mbDown || abDown;
		action.mbTriggered = action.mbTriggered || abTriggered;
	}

	bool cImGui::ActionTriggered(eImGuiAction aAction, bool abCheckIfUsed)
	{
		if(aAction < 0 || aAction >= eImGuiAction_LastEnum) return false;
		cAction& action = mvActions[aAction];
		if(abCheckIfUsed && action.mbUsed) return false;
		action.mbUsed = true; // asking is using, as retail
		return action.mbTriggered;
	}

	bool cImGui::ActionIsDown(eImGuiAction aAction, bool abCheckIfUsed)
	{
		if(aAction < 0 || aAction >= eImGuiAction_LastEnum) return false;
		cAction& action = mvActions[aAction];
		if(abCheckIfUsed && action.mbUsed) return false;
		return action.mbDown;
	}

	void cImGui::SetFocus(const tString& asWidgetName)
	{
		mlFocusId = asWidgetName.empty() ? 0 : NameToId(asWidgetName);
		mNavigation.ClearLastMove();
	}

	//////////////////////////////////////////////////////////////////////////
	// STATES
	//////////////////////////////////////////////////////////////////////////

	uint64_t cImGui::NameToId(const tString& asName)
	{
		// FNV-1a; 0 is reserved for "no widget".
		uint64_t h = 1469598103934665603ull;
		for(unsigned char c : asName) { h ^= c; h *= 1099511628211ull; }
		return h ? h : 1;
	}

	int cImGui::GetStateInt(uint64_t alId, int alDefault)
	{
		auto it = m_mapInt.find(alId);
		return it != m_mapInt.end() ? it->second : alDefault;
	}
	float cImGui::GetStateFloat(uint64_t alId, float afDefault)
	{
		auto it = m_mapFloat.find(alId);
		return it != m_mapFloat.end() ? it->second : afDefault;
	}
	cVector3f cImGui::GetStateVector3f(uint64_t alId, const cVector3f& avDefault)
	{
		auto it = m_mapVec.find(alId);
		return it != m_mapVec.end() ? it->second : avDefault;
	}
	cColor cImGui::GetStateColor(uint64_t alId, const cColor& aDefault)
	{
		auto it = m_mapColor.find(alId);
		return it != m_mapColor.end() ? it->second : aDefault;
	}
	void cImGui::IncStateVector3f(uint64_t alId, const cVector3f& avVal)
	{
		m_mapVec[alId] = GetStateVector3f(alId) + avVal;
	}
	void cImGui::IncStateColor(uint64_t alId, const cColor& aVal)
	{
		cColor c = GetStateColor(alId, cColor(0, 0));
		m_mapColor[alId] = cColor(c.r + aVal.r, c.g + aVal.g, c.b + aVal.b, c.a + aVal.a);
	}

	//////////////////////////////////////////////////////////////////////////
	// FADES
	//////////////////////////////////////////////////////////////////////////

	float cImGui::Ease(eEasing aType, float t)
	{
		return cMath::Easing(aType, t);
	}

	//////////////////////////////////////////////////////////////////////////

	void cImGui::ApplyFade(uint64_t alId, cFade& aFade)
	{
		float t = aFade.mfTime > 0 ? Ease(aFade.mEasing, aFade.mfElapsed / aFade.mfTime) : 1.0f;
		cColor c = LerpColor(aFade.mStart, aFade.mGoal, t);
		switch(aFade.mlType)
		{
		case 0: m_mapFloat[alId] = c.r; break;
		case 1: m_mapVec[alId] = ColorToVec3(c); break;
		default: m_mapColor[alId] = c; break;
		}
	}

	void cImGui::StartFade(uint64_t alId, int alType, const cColor& aStart, const cColor& aGoal, float afTime, eEasing aType)
	{
		// Retail: taking over from a running fade takes the part of the time that one had done.
		auto it = m_mapFades.find(alId);
		if(it != m_mapFades.end() && it->second.mfTime > 0) afTime *= it->second.mfElapsed / it->second.mfTime;

		cFade fade;
		fade.mlType = alType;
		fade.mStart = aStart;
		fade.mGoal = aGoal;
		fade.mfTime = afTime;
		fade.mEasing = aType;
		m_mapFades[alId] = fade;
		if(afTime <= 0) ApplyFade(alId, m_mapFades[alId]);
	}

	void cImGui::FadeStateFloat(const tString& asName, float afGoal, float afTime, eEasing aType, bool abReplaceIfExist)
	{
		uint64_t lId = NameToId(asName);
		if(!abReplaceIfExist && IsFading(asName)) return;
		StartFade(lId, 0, cColor(GetStateFloat(lId), 0, 0, 0), cColor(afGoal, 0, 0, 0), afTime, aType);
	}

	void cImGui::FadeStateVector3f(const tString& asName, const cVector3f& avGoal, float afTime, eEasing aType, bool abReplaceIfExist)
	{
		uint64_t lId = NameToId(asName);
		if(!abReplaceIfExist && IsFading(asName)) return;
		StartFade(lId, 1, Vec3ToColor(GetStateVector3f(lId)), Vec3ToColor(avGoal), afTime, aType);
	}

	void cImGui::FadeStateColor(const tString& asName, const cColor& aGoal, float afTime, eEasing aType, bool abReplaceIfExist)
	{
		uint64_t lId = NameToId(asName);
		if(!abReplaceIfExist && IsFading(asName)) return;
		StartFade(lId, 2, GetStateColor(lId), aGoal, afTime, aType);
	}

	void cImGui::StopFade(const tString& asName) { m_mapFades.erase(NameToId(asName)); }

	// A fade exists up to and including the frame it reaches its goal; FadeOver is
	// true for that frame only.
	bool cImGui::IsFading(const tString& asName) { return m_mapFades.count(NameToId(asName)) > 0; }

	bool cImGui::FadeOver(const tString& asName)
	{
		auto it = m_mapFades.find(NameToId(asName));
		return it != m_mapFades.end() && it->second.mbOver;
	}

	float cImGui::FadeOscillateFloat(const tString& asName, float afStart, float afGoal, float afTime, eEasing aType)
	{
		const uint64_t lId = NameToId(asName);
		m_setOscillateUsed.insert(lId);
		float& fT = m_mapOscillate[lId];
		float fPhase = afTime > 0 ? std::fmod(fT / afTime, 2.0f) : 0;
		float t = Ease(aType, fPhase <= 1 ? fPhase : 2 - fPhase);
		return afStart + (afGoal - afStart) * t;
	}
	cVector3f cImGui::FadeOscillateVector3f(const tString& asName, const cVector3f& avStart, const cVector3f& avGoal, float afTime, eEasing aType)
	{
		float t = FadeOscillateFloat(asName, 0, 1, afTime, aType);
		return avStart + (avGoal - avStart) * t;
	}
	cColor cImGui::FadeOscillateColor(const tString& asName, const cColor& aStart, const cColor& aGoal, float afTime, eEasing aType)
	{
		return LerpColor(aStart, aGoal, FadeOscillateFloat(asName, 0, 1, afTime, aType));
	}

	//////////////////////////////////////////////////////////////////////////
	// TIMERS
	//////////////////////////////////////////////////////////////////////////

	void cImGui::AddTimer(const tString& asName, float afTime) { mTimers.Add(NameToId(asName), afTime); }
	void cImGui::StopTimer(const tString& asName) { mTimers.Stop(NameToId(asName)); }
	bool cImGui::TimerExists(const tString& asName) { return mTimers.Exists(NameToId(asName)); }

	bool cImGui::TimerOver(const tString& asName) { return mTimers.Over(NameToId(asName)); }
	bool cImGui::RepeatTimer(const tString& asName, float afTime) { return mTimers.Repeat(NameToId(asName), afTime); }

	void cImGui::PopModifiers()
	{
		if(mvModStack.empty()) return;
		mMods = mvModStack.back();
		mvModStack.pop_back();
	}

	//////////////////////////////////////////////////////////////////////////
	// GROUPS / LAYOUT
	//////////////////////////////////////////////////////////////////////////

	const cVector3f& cImGui::GetCurrentGroupPos()
	{
		return mUI.mGroup.mvPos;
	}

	const cVector2f& cImGui::GetCurrentGroupSize()
	{
		// Outside a frame the root group follows the set (scripts size things
		// before the first Begin).
		if(mbInFrame == false && mUI.IsRoot() && mpSet) mUI.mGroup.mvSize = mpSet->GetVirtualSize();
		return mUI.mGroup.mvSize;
	}

	cVector3f cImGui::GetFinalPosition(const cVector3f& avPos, const cVector2f& avSize)
	{
		return mUI.GetFinalPosition(avPos, avSize);
	}

	void cImGui::GroupBegin(const cVector3f& avPos, const cVector2f& avSize, bool abClip)
	{
		mUI.GroupBegin(avPos, avSize, abClip);
		if(abClip)
		{
			mvGroupPrevClips.push_back(mlCurrentClip);
			PushClip(mUI.mGroup.mvPos, mUI.mGroup.mvSize);
		}
	}

	void cImGui::GroupEnd()
	{
		if(mUI.GroupEnd() && mvGroupPrevClips.empty() == false)
		{
			mlCurrentClip = mvGroupPrevClips.back();
			mvGroupPrevClips.pop_back();
		}
	}

	void cImGui::ClipAreaBegin(const cVector3f& avPos, const cVector2f& avSize)
	{
		mvClipStack.push_back(mlCurrentClip);
		PushClip(GetCurrentGroupPos() + avPos, avSize);
	}

	void cImGui::PushClip(const cVector3f& avPos, const cVector2f& avSize)
	{
		mvClipRects.push_back({mlCurrentClip, avPos, avSize});
		mlCurrentClip = (int)mvClipRects.size() - 1;
	}

	void cImGui::ClipAreaEnd()
	{
		if(mvClipStack.empty()) return;
		mlCurrentClip = mvClipStack.back();
		mvClipStack.pop_back();
	}

	void cImGui::LayoutBegin(eImGuiLayout aType, const cVector3f& avPos, const cVector2f& avSize, const cVector2f& avSpacing)
	{
		mUI.LayoutBegin(aType, avPos, avSize, avSpacing);
	}

	void cImGui::LayoutEnd() { mUI.LayoutEnd(); }

	void cImGui::AddLayoutHorizontalSpace(float afWidth, float afHeight) { mUI.AddHorizontalSpace(afWidth, afHeight); }

	void cImGui::AddLayoutVerticalSpace(float afHeight) { mUI.AddVerticalSpace(afHeight); }

	void cImGui::SetUpAlignment(const cVector3f& avPos, const cVector2f& avSize, cVector3f& avAlignedPos, eImGuiAlign aAlign)
	{
		avAlignedPos = avPos;
		switch(aAlign)
		{
		case eImGuiAlign_BottomLeft:	avAlignedPos.y -= avSize.y; break;
		case eImGuiAlign_CenterLeft:	avAlignedPos.y -= avSize.y * 0.5f; break;
		case eImGuiAlign_TopRight:		avAlignedPos.x -= avSize.x; break;
		case eImGuiAlign_BottomRight:	avAlignedPos.x -= avSize.x; avAlignedPos.y -= avSize.y; break;
		case eImGuiAlign_CenterRight:	avAlignedPos.x -= avSize.x; avAlignedPos.y -= avSize.y * 0.5f; break;
		case eImGuiAlign_CenterCenter:	avAlignedPos.x -= avSize.x * 0.5f; avAlignedPos.y -= avSize.y * 0.5f; break;
		case eImGuiAlign_TopCenter:		avAlignedPos.x -= avSize.x * 0.5f; break;
		case eImGuiAlign_BottomCenter:	avAlignedPos.x -= avSize.x * 0.5f; avAlignedPos.y -= avSize.y; break;
		default: break;
		}
	}

	cVector2f cImGui::CalcWidgetSize(const cVector2f& avArgSize, const cVector2f& avDefaultSize)
	{
		return cVector2f(avArgSize.x >= 0 ? avArgSize.x : avDefaultSize.x, avArgSize.y >= 0 ? avArgSize.y : avDefaultSize.y);
	}

	// Retail 0xc5a1a0: the gfx gives the size only when neither the argument
	// nor the default has one (both components negative). Only the rectangle of
	// mPrev changes: a label or image drawn after a widget keeps its focus flags.
	void cImGui::SetupWidgetRect(const cVector3f& avInPos, const cVector2f& avInSize, cVector3f& avOutPos, cVector2f& avOutSize,
								 const cVector2f& avDefaultSize, const cImGuiGfx& aGfx)
	{
		avOutSize = CalcWidgetSize(avInSize, avDefaultSize);
		if(avOutSize.x < 0 && avOutSize.y < 0)
		{
			cGuiGfxElement* pGfx = aGfx.msFile.empty() ? nullptr : GetGfxElement(aGfx);
			avOutSize = pGfx ? pGfx->GetImageSize() : cVector2f(0, 0);
		}
		const cVector3f vPos = GetFinalPosition(avInPos, avOutSize);
		SetUpAlignment(vPos, avOutSize, avOutPos, mAlignment);
		mPrev.mvPos = avOutPos;
		mPrev.mvSize = avOutSize;
	}

	bool cImGui::CheckMouseOver(const cVector3f& avPos, const cVector2f& avSize)
	{
		return mvMousePos.x >= avPos.x && mvMousePos.y >= avPos.y && mvMousePos.x < avPos.x + avSize.x && mvMousePos.y < avPos.y + avSize.y;
	}

	//////////////////////////////////////////////////////////////////////////
	// WIDGET CORE
	//////////////////////////////////////////////////////////////////////////

	// Focus and press handling shared by every interactive widget. Fills mPrev.
	bool cImGui::UpdateWidget(const tString& asName, const cVector3f& avPos, const cVector2f& avSize, bool abFocusable)
	{
		uint64_t lId = NameToId(asName);
		cPrevData prev;
		prev.mvPos = avPos;
		prev.mvSize = avSize;

		bool bInput = mMods.mbUseInput;
		if(bInput && abFocusable)
		{
			prev.mbMouseOver = CheckMouseOver(avPos, avSize);
			if(prev.mbMouseOver && mbMouseMoved && mbMouseFocusLocked == false) mlFocusId = lId;
		}

		// Also with input off, as retail.
		if(mMods.mbUseUIPos && abFocusable)
			mNavigation.Add(lId, avPos, avSize, mMods.mvHoriExpansion, mMods.mvVertExpansion, mUIMoveWrap, mlUIMoveGroupFlags);

		// Became/was tell about a change since the widget was last declared.
		const bool bHadFocus = m_setWasInFocus.count(lId) != 0;
		prev.mbInFocus = bInput && mlFocusId == lId;
		prev.mbBecameInFocus = prev.mbInFocus && bHadFocus == false;
		prev.mbWasInFocus = prev.mbInFocus == false && bHadFocus;
		if(prev.mbInFocus) m_setWasInFocus.insert(lId);
		else m_setWasInFocus.erase(lId);

		if(prev.mbInFocus)
		{
			// A script may have asked for the action before, so do not check
			// if it is used; one press only ever presses one widget though.
			bool bMouse = prev.mbMouseOver && ActionTriggered(eImGuiAction_MouseLeft);
			bool bConfirm = ActionTriggered(eImGuiAction_Confirm);
			if((bMouse || bConfirm) && mbWidgetBecamePressed == false)
			{
				prev.mbBecamePressed = true;
				mbWidgetBecamePressed = true;
				mlPressedId = lId;
			}
			prev.mbPressed = mlPressedId == lId &&
							 ((prev.mbMouseOver && ActionIsDown(eImGuiAction_MouseLeft)) || ActionIsDown(eImGuiAction_Confirm));
		}
		mPrev = prev;
		return prev.mbBecamePressed;
	}

	bool cImGui::CheckCurrentWidgetBecamePressed(const tString& asName, bool abCheckConfirm, bool abCheckMouseLeft)
	{
		if(mlFocusId != NameToId(asName)) return false;
		return CheckBecamePressedAction(abCheckConfirm, abCheckMouseLeft);
	}

	bool cImGui::CheckCurrentWidgetIsPressed(const tString& asName, bool abCheckConfirm, bool abCheckMouseLeft)
	{
		if(mlFocusId != NameToId(asName)) return false;
		return CheckIsPressedAction(abCheckConfirm, abCheckMouseLeft);
	}

	bool cImGui::CheckIsPressedAction(bool abCheckConfirm, bool abCheckMouseLeft)
	{
		return (abCheckConfirm && ActionIsDown(eImGuiAction_Confirm)) || (abCheckMouseLeft && ActionIsDown(eImGuiAction_MouseLeft));
	}

	bool cImGui::CheckBecamePressedAction(bool abCheckConfirm, bool abCheckMouseLeft)
	{
		return (abCheckConfirm && ActionTriggered(eImGuiAction_Confirm)) || (abCheckMouseLeft && ActionTriggered(eImGuiAction_MouseLeft));
	}

	int cImGui::GetDefaultOrCurrentInt(uint64_t alDefaultVarId, uint64_t alCurrentVarId, int alDefault)
	{
		int lDef = GetStateInt(alDefaultVarId, alDefault);
		if(lDef != alDefault) { SetStateInt(alDefaultVarId, alDefault); SetStateInt(alCurrentVarId, alDefault); return alDefault; }
		auto it = m_mapInt.find(alCurrentVarId);
		if(it == m_mapInt.end()) { SetStateInt(alDefaultVarId, alDefault); return m_mapInt[alCurrentVarId] = alDefault; }
		return it->second;
	}

	float cImGui::GetDefaultOrCurrentFloat(uint64_t alDefaultVarId, uint64_t alCurrentVarId, float afDefault)
	{
		auto defIt = m_mapFloat.find(alDefaultVarId);
		if(defIt == m_mapFloat.end() || defIt->second != afDefault)
		{
			m_mapFloat[alDefaultVarId] = afDefault;
			return m_mapFloat[alCurrentVarId] = afDefault;
		}
		auto it = m_mapFloat.find(alCurrentVarId);
		return it != m_mapFloat.end() ? it->second : (m_mapFloat[alCurrentVarId] = afDefault);
	}

	uint64_t cImGui::GetIdFromNameAndCheckCollision(const tString& asName, int alTableIdx)
	{
		return NameToId(asName + "#" + cString::ToString(alTableIdx));
	}

	cColor cImGui::Mul(const cColor& a, const cColor& b) const
	{
		return cColor(a.r * b.r, a.g * b.g, a.b * b.b, a.a * b.a);
	}

	//////////////////////////////////////////////////////////////////////////
	// ASSETS
	//////////////////////////////////////////////////////////////////////////

	cGuiGfxElement* cImGui::GetGfxElement(const cImGuiGfx& aGfx)
	{
		if(mpGui == nullptr) return nullptr;
		const tString& sFile = aGfx.msFile;
		if(aGfx.mType == eImGuiGfx_Special && sFile.empty()==false)
		{
			Image* pImage = mpGui->UseSpecialTexture(sFile);
			if(pImage == nullptr) return nullptr;
			for(auto& gfx : mvSpecialGfx)
				if(gfx.mpImage.Get() == pImage && gfx.mMaterial == aGfx.mMaterial) return gfx.mpGfx;
			cGuiGfxElement* pSpecial = mpGui->CreateGfxTexture(pImage, false, aGfx.mMaterial);
			mvSpecialGfx.push_back({RetainResource(pImage), aGfx.mMaterial, pSpecial});
			return pSpecial;
		}
		tString sKey = sFile + "|" + cString::ToString((int)aGfx.mType) + "|" + cString::ToString((int)aGfx.mMaterial);
		auto it = m_mapGfx.find(sKey);
		if(it != m_mapGfx.end()) return it->second;

		cGuiGfxElement* pGfx = nullptr;
		if(sFile.empty())
		{
			pGfx = mpGui->CreateGfxFilledRect(cColor(1, 1), aGfx.mMaterial, false);
		}
		else
		{
			if(aGfx.mType == eImGuiGfx_Texture || aGfx.mType == eImGuiGfx_TextureAnimated)
			{
				pGfx = mpGui->CreateGfxTexture(sFile, aGfx.mMaterial, eTextureType_2D, cColor(1, 1), false, false);
			}
			else
			{
				pGfx = mpGui->CreateGfxImage(sFile, aGfx.mMaterial, cColor(1, 1), false);
				if(pGfx == nullptr) pGfx = mpGui->CreateGfxTexture(sFile, aGfx.mMaterial, eTextureType_2D, cColor(1, 1), false, false);
			}
		}
		if(pGfx == nullptr)
		{
			HPL_Warning("Gui", false, "ImGui '%s': could not load gfx '%s'", msName.c_str(), sFile.c_str());
			// Retail cImGui::GetGfx falls back to the filled rect.
			pGfx = mpGui->CreateGfxFilledRect(cColor(1, 1), aGfx.mMaterial, false);
		}
		m_mapGfx[sKey] = pGfx;
		return pGfx;
	}

	iFontData* cImGui::GetFont(const cImGuiFont& aFont)
	{
		const tString& sFile = aFont.msFile.empty() ? mDefFont.msFile : aFont.msFile;
		if(sFile.empty() || mpResources == nullptr) return nullptr;
		auto it = m_mapFonts.find(sFile);
		if(it != m_mapFonts.end()) return it->second.Get();
		SharedResourceHandle<iFontData> font = mpResources->GetFontManager()->CreateFontData(sFile);
		if(font.Get() == nullptr) HPL_Warning("Gui", false, "ImGui '%s': could not load font '%s'", msName.c_str(), sFile.c_str());
		iFontData* pFont = font.Get();
		m_mapFonts[sFile] = std::move(font);
		return pFont;
	}

	cVector2f cImGui::FontSize(const cImGuiFont& aFont) const
	{
		return aFont.msFile.empty() ? mDefFont.mvSize : aFont.mvSize;
	}

	const cVector2f& cImGui::GetUsedFontSize(const cImGuiFont& aFont)
	{
		mvTempSize = FontSize(aFont);
		return mvTempSize;
	}

	cVector2f cImGui::GetGfxSize(const cImGuiGfx& aGfx)
	{
		if(aGfx.msFile.empty()) return cVector2f(0, 0);
		cGuiGfxElement* pGfx = GetGfxElement(aGfx);
		if(pGfx == nullptr) return cVector2f(0, 0);
		cVector2f vSize = pGfx->GetImageSize();
		return cVector2f(vSize.x * std::fabs(aGfx.mvUVMax.x - aGfx.mvUVMin.x), vSize.y * std::fabs(aGfx.mvUVMax.y - aGfx.mvUVMin.y));
	}

	cVector2f cImGui::GetUsedGfxSize(const cImGuiGfx& aGfx, const cVector2f& avCustomSize)
	{
		cVector2f vGfx = GetGfxSize(aGfx);
		return cVector2f(avCustomSize.x >= 0 ? avCustomSize.x : vGfx.x, avCustomSize.y >= 0 ? avCustomSize.y : vGfx.y);
	}

	float cImGui::GetFontLength(const cImGuiFont& aFont, float afSizeMul, const tWString& asText)
	{
		iFontData* pFont = GetFont(aFont);
		if(pFont == nullptr) return 0;
		return pFont->GetLength(FontSize(aFont) * afSizeMul, asText.c_str());
	}

	void cImGui::GetFontWordWrapRows(const cImGuiFont& aFont, float afSizeMul, const tWString& asText, float afLineWidth,
									 std::vector<tWString>& avLines, std::vector<bool>& avRowEndedWithNewLine)
	{
		avLines.clear();
		avRowEndedWithNewLine.clear();
		iFontData* pFont = GetFont(aFont);
		if(pFont == nullptr) return;
		cVector2f vSize = FontSize(aFont) * afSizeMul;

		// Split on explicit new lines first so the flag can be reported.
		size_t lStart = 0;
		while(lStart <= asText.size())
		{
			size_t lEnd = asText.find(L'\n', lStart);
			bool bNewLine = lEnd != tWString::npos;
			tWString sPara = asText.substr(lStart, bNewLine ? lEnd - lStart : tWString::npos);
			tWStringVec vRows;
			pFont->GetWordWrapRows(afLineWidth, vSize.y, vSize, sPara, &vRows);
			if(vRows.empty()) vRows.push_back(_W(""));
			for(size_t i = 0; i < vRows.size(); ++i)
			{
				avLines.push_back(vRows[i]);
				avRowEndedWithNewLine.push_back(bNewLine && i + 1 == vRows.size());
			}
			if(!bNewLine) break;
			lStart = lEnd + 1;
		}
	}

	//////////////////////////////////////////////////////////////////////////
	// DRAWING
	//////////////////////////////////////////////////////////////////////////

	void cImGui::DrawRawGfx(cGuiGfxElement* apGfx, const cImGuiGfx& aGfx, const cVector3f& avPos, const cVector2f& avSize, const cColor& aCol)
	{
		if(apGfx == nullptr || mpSet == nullptr) return;
		cColor col = Mul(Mul(aGfx.mColor, aCol), mMods.mColorMul);
		if(col.a <= 0) return;
		cVector3f vPos = avPos + aGfx.mvOffset;
		// Retail 0xc53f36: scripts give the pivot in absolute coordinates, the set wants it
		// relative to the quad. Retail subtracts the position without the gfx offset.
		cVector3f vPivot = mMods.mbRotateCustomPivot ? cVector3f(mMods.mvRotatePivot.x - avPos.x, mMods.mvRotatePivot.y - avPos.y, 0) : cVector3f(0);
		++mlDrawCount;
		cDrawInstance inst;
		inst.mpGfx = apGfx; inst.mvPos = vPos; inst.mvSize = avSize; inst.mColor = col; inst.mMaterial = aGfx.mMaterial;
		// Already radians: the script helper ImGui_SetModRotateAngle converts from degrees.
		inst.mfAngle = mMods.mfRotateAngle; inst.mbCustomPivot = mMods.mbRotateCustomPivot; inst.mvPivot = vPivot;
		inst.mlClip = mlCurrentClip;
		if(aGfx.mvUVMin == cVector2f(0) && aGfx.mvUVMax == cVector2f(1) && aGfx.mbUVFlipH == false && aGfx.mbUVFlipV == false)
		{
			mvDrawInstances.push_back(std::move(inst));
			return;
		}

		// Part of the picture, or repeats of it. All quads turn around the same point.
		if(inst.mbCustomPivot == false) inst.mvPivot = cVector3f(avSize.x * 0.5f, avSize.y * 0.5f, 0);
		inst.mbCustomPivot = true;
		const cVector3f vWholePivot = inst.mvPivot;
		ForEachImGuiUVQuad(aGfx.mvUVMin.x, aGfx.mvUVMin.y, aGfx.mvUVMax.x, aGfx.mvUVMax.y, aGfx.mbUVFlipH, aGfx.mbUVFlipV,
			[&](const cImGuiUVQuad& quad) {
				const cVector3f vOffset(quad.mfX0 * avSize.x, quad.mfY0 * avSize.y, 0);
				inst.mvPos = vPos + vOffset;
				inst.mvSize = cVector2f(quad.mfX1 * avSize.x - vOffset.x, quad.mfY1 * avSize.y - vOffset.y);
				inst.mvPivot = vWholePivot - vOffset;
				inst.mvUVMin = cVector2f(quad.mfU0, quad.mfV0);
				inst.mvUVMax = cVector2f(quad.mfU1, quad.mfV1);
				mvDrawInstances.push_back(inst);
			});
	}

	void cImGui::DrawGfx(const cImGuiGfx& aGfx, const cVector3f& avPos, const cVector2f& avSize, const cColor& aCol)
	{
		cVector2f vSize = GetUsedGfxSize(aGfx, avSize);
		// Retail 0xc534d0: the position is absolute (scripts add the group themselves).
		DrawRawGfx(GetGfxElement(aGfx), aGfx, avPos, vSize, aCol);
	}

	void cImGui::DrawAlignedGfx(const cImGuiGfx& aGfx, const cVector3f& avPos, eImGuiAlign aAlign, const cVector2f& avSize, const cColor& aCol)
	{
		cVector2f vSize = GetUsedGfxSize(aGfx, avSize);
		cVector3f vAligned;
		SetUpAlignment(avPos, vSize, vAligned, aAlign);
		DrawGfx(aGfx, vAligned, vSize, aCol);
	}

	void cImGui::DrawText(const tWString& asText, const cImGuiFont& aFont, const cVector3f& avPos, const cVector2f& avSize,
						  eFontAlign aAlign, const cColor& aCol, float afSizeMul)
	{
		iFontData* pFont = GetFont(aFont);
		if(pFont == nullptr || mpSet == nullptr || asText.empty()) return;
		cVector2f vCharSize = FontSize(aFont) * afSizeMul;
		cColor col = Mul(Mul(Mul(aFont.mColor, aCol), mMods.mTextColorMul), mMods.mColorMul);
		if(col.a <= 0) return;
		cVector3f vPos = avPos;
		// Retail cImGui::DrawTextAlignedToRect: only a rect with a width aligns
		// the text in it (vertically centred). A zero size (e.g. labels drawn
		// at a point with eFontAlign_Center) draws at the position as is.
		if(avSize.x > 0)
		{
			if(aAlign == eFontAlign_Center) vPos.x += avSize.x * 0.5f;
			else if(aAlign == eFontAlign_Right) vPos.x += avSize.x;
			vPos.y += (avSize.y - vCharSize.y) * 0.5f;
			vPos.z += 0.2f;
		}
		++mlDrawCount;
		cDrawInstance inst;
		inst.mpFont = pFont; inst.msText = asText; inst.mvPos = vPos; inst.mvSize = vCharSize; inst.mColor = col;
		inst.mAlign = aAlign; inst.mMaterial = aFont.mMaterial; inst.mlClip = mlCurrentClip;
		mvDrawInstances.push_back(std::move(inst));
	}

	void cImGui::DrawFont(const tWString& asText, const cImGuiFont& aFont, const cVector3f& avPos, eFontAlign aAlign,
						  const cVector2f& avSizeMul, const cColor& aColMul)
	{
		iFontData* pFont = GetFont(aFont);
		if(pFont == nullptr || mpSet == nullptr) return;
		cVector2f vSize = FontSize(aFont);
		vSize = cVector2f(vSize.x * avSizeMul.x, vSize.y * avSizeMul.y);
		cColor col = Mul(Mul(Mul(aFont.mColor, aColMul), mMods.mTextColorMul), mMods.mColorMul);
		const cVector3f& vPos = avPos; // absolute, as retail 0xc60b20
		++mlDrawCount;
		cDrawInstance inst;
		inst.mpFont = pFont; inst.msText = asText; inst.mvPos = vPos; inst.mvSize = vSize; inst.mColor = col;
		inst.mAlign = aAlign; inst.mMaterial = aFont.mMaterial; inst.mlClip = mlCurrentClip;
		mvDrawInstances.push_back(std::move(inst));
	}

	void cImGui::DrawFrame(const cImGuiFrameGfx& aGfx, const cVector3f& avPos, const cVector2f& avSize, const cColor& aCol)
	{
		// Retail cImGui::DrawFrame: every piece sits inside the rect at the
		// rect's z, and the background fills only what the borders leave
		// (filler strips where a corner is thicker than its border, then the
		// interior), drawn last. A piece with no file is still drawn, as the
		// filled rect GetGfxElement makes for it (e.g. a colour-only window
		// background), and counts as 2 units thick.
		// Not ported: retail blends the frame's mColorCorner* per vertex; the
		// set takes one colour per quad (the corner colours default to white).
		const cVector3f& vPos = avPos; // absolute
		const float W = avSize.x, H = avSize.y;
		auto size = [&](const cImGuiGfx& g) {
			cVector2f v = g.msFile.empty() ? cVector2f(0, 0) : GetGfxSize(g);
			if(v.x == 0) v.x = 2;
			if(v.y == 0) v.y = 2;
			return v;
		};
		auto draw = [&](const cImGuiGfx& g, float x, float y, const cVector2f& s) {
			DrawRawGfx(GetGfxElement(g), g, cVector3f(x, y, vPos.z), s, aCol);
		};
		const cVector2f tl = size(aGfx.mGfxCornerTopLeft), tr = size(aGfx.mGfxCornerTopRight);
		const cVector2f bl = size(aGfx.mGfxCornerBottomLeft), br = size(aGfx.mGfxCornerBottomRight);
		const cVector2f top(W - tl.x - tr.x, size(aGfx.mGfxBorderTop).y);
		const cVector2f lft(size(aGfx.mGfxBorderLeft).x, H - tl.y - bl.y);
		const cVector2f rgt(size(aGfx.mGfxBorderRight).x, H - tr.y - br.y);
		const cVector2f bot(W - bl.x - br.x, size(aGfx.mGfxBorderBottom).y);
		const float x = vPos.x, y = vPos.y;

		draw(aGfx.mGfxCornerTopLeft, x, y, tl);
		draw(aGfx.mGfxBorderTop, x + tl.x, y, top);
		draw(aGfx.mGfxCornerTopRight, x + tl.x + top.x, y, tr);
		const float fTop = std::max(tl.y, tr.y) - top.y;
		if(fTop > 0) draw(aGfx.mGfxBackground, x + tl.x, y + top.y, cVector2f(top.x, fTop));

		draw(aGfx.mGfxBorderLeft, x, y + tl.y, lft);
		draw(aGfx.mGfxBorderRight, x + W - rgt.x, y + tr.y, rgt);
		const float fLeft = std::max(tl.x, bl.x) - lft.x;
		if(fLeft > 0) draw(aGfx.mGfxBackground, x + lft.x, y + tl.y, cVector2f(fLeft, lft.y));
		const float fRight = std::max(tr.x, br.x) - rgt.x;
		if(fRight > 0) draw(aGfx.mGfxBackground, x + W - rgt.x - fRight, y + tr.y, cVector2f(fRight, rgt.y));

		draw(aGfx.mGfxCornerBottomLeft, x, y + H - bl.y, bl);
		draw(aGfx.mGfxBorderBottom, x + bl.x, y + H - bot.y, bot);
		draw(aGfx.mGfxCornerBottomRight, x + W - br.x, y + H - br.y, br);
		const float fBottom = std::max(bl.y, br.y) - bot.y;
		if(fBottom > 0) draw(aGfx.mGfxBackground, x + bl.x, y + H - bot.y - fBottom, cVector2f(bot.x, fBottom));

		const float fInnerW = W - lft.x - std::max(fLeft, 0.0f) - std::max(fRight, 0.0f) - rgt.x;
		const float fInnerH = H - top.y - std::max(fTop, 0.0f) - std::max(fBottom, 0.0f) - bot.y;
		if(fInnerW > 0 && fInnerH > 0)
			draw(aGfx.mGfxBackground, x + lft.x + std::max(fLeft, 0.0f), y + top.y + std::max(fTop, 0.0f),
				 cVector2f(fInnerW, fInnerH));
	}

	void cImGui::DrawLine(const cVector2f& avStart, const cVector2f& avEnd, float afZ, float afThickness, const cColor& aCol, const cImGuiGfx& aGfx)
	{
		cGuiGfxElement* pGfx = GetGfxElement(aGfx);
		if(pGfx == nullptr || mpSet == nullptr) return;
		cVector3f vOrigin(0); // absolute
		cVector2f vDir = avEnd - avStart;
		float fLength = vDir.Length();
		if(fLength <= 0) return;
		float fAngle = std::atan2(vDir.y, vDir.x);
		cVector3f vStart(vOrigin.x + avStart.x, vOrigin.y + avStart.y - afThickness * 0.5f, vOrigin.z + afZ);
		cDrawInstance inst;
		inst.mpGfx = pGfx; inst.mvPos = vStart; inst.mvSize = cVector2f(fLength, afThickness);
		inst.mColor = Mul(Mul(aGfx.mColor, aCol), mMods.mColorMul); inst.mMaterial = aGfx.mMaterial;
		inst.mfAngle = fAngle; inst.mbCustomPivot = true; inst.mvPivot = cVector3f(0, afThickness * 0.5f, 0);
		inst.mlClip = mlCurrentClip;
		mvDrawInstances.push_back(std::move(inst));
	}

	void cImGui::DrawAndClearLineStrip(float afZ, float afThickness, const cColor& aCol, const cImGuiGfx& aGfx)
	{
		for(size_t i = 1; i < mvLineStrip.size(); ++i)
			DrawLine(mvLineStrip[i - 1], mvLineStrip[i], afZ, afThickness, aCol, aGfx);
		mvLineStrip.clear();
	}

	//////////////////////////////////////////////////////////////////////////
	// ITEMS
	//////////////////////////////////////////////////////////////////////////

	void cImGui::AddItemString(const tWString& asStr)
	{
		cItem item;
		item.msText = asStr;
		mvItems.push_back(item);
	}

	void cImGui::AddItemStringList(const tWString& asStrList)
	{
		tWStringVec vItems;
		tWString sSep = _W(";");
		cString::GetStringVecW(asStrList, vItems, &sSep);
		for(auto& s : vItems) AddItemString(s);
	}

	void cImGui::AddItemGfx(const cImGuiGfx& aGfx)
	{
		cItem item;
		item.mGfx = aGfx;
		item.mbGfx = true;
		mvItems.push_back(item);
	}

	void cImGui::ClearItems() { mvItems.clear(); }

	//////////////////////////////////////////////////////////////////////////
	// WIDGETS
	//////////////////////////////////////////////////////////////////////////

	void cImGui::DoMouse(const cImGuiGfx& aGfx, const cVector3f& avOffset, const cVector2f& avSize)
	{
		if(mbShowMouse == false) return;
		const cImGuiGfx& gfx = aGfx.msFile.empty() ? mDefMouse : aGfx;
		cVector2f vSize = GetUsedGfxSize(gfx, avSize);
		cVector3f vPos(mvMousePos.x + avOffset.x, mvMousePos.y + avOffset.y, avOffset.z > 0 ? avOffset.z : 100.0f);
		DrawRawGfx(GetGfxElement(gfx), gfx, vPos, vSize, cColor(1, 1));
	}

	void cImGui::DoLabel(const tWString& asText, const cImGuiLabelData& aData, const cVector3f& avPos, const cVector2f& avSize, float afFontSizeMul)
	{
		cVector2f vFont = FontSize(aData.mFont) * afFontSizeMul;
		cVector2f vContent(GetFontLength(aData.mFont, afFontSizeMul, asText), vFont.y);
		cVector3f vPos;
		cVector2f vSize;
		SetupWidgetRect(avPos, avSize, vPos, vSize, vContent, aData.mGfxBackground);

		if(aData.mbUseBackgroundGfx) DrawRawGfx(GetGfxElement(aData.mGfxBackground), aData.mGfxBackground, vPos, vSize, aData.mColorBase);
		DrawText(asText, aData.mFont, vPos, vSize, aData.mFontAlign, aData.mColorText, afFontSizeMul);
	}

	void cImGui::DoImage(const cImGuiGfx& aGfx, const cVector3f& avPos, const cVector2f& avSize)
	{
		const cImGuiGfx& gfx = mMods.mbUseGfx ? mMods.mGfx : aGfx;
		cVector3f vPos;
		cVector2f vSize;
		SetupWidgetRect(avPos, avSize, vPos, vSize, cVector2f(-1, -1), gfx);
		DrawRawGfx(GetGfxElement(gfx), gfx, vPos, vSize, cColor(1, 1));
	}

	bool cImGui::DoButton(const tString& asName, const tWString& asText, const cImGuiButtonData& aData, const cVector3f& avPos, const cVector2f& avSize)
	{
		cVector2f vFont = FontSize(aData.mFont);
		cVector3f vPos;
		cVector2f vSize;
		SetupWidgetRect(avPos, avSize, vPos, vSize, aData.mvDefaultSize, aData.mGfxBackground);
		bool bTriggered = UpdateWidget(asName, vPos, vSize);

		bool bFocus = mPrev.mbInFocus;
		bool bDown = mPrev.mbPressed || bTriggered;
		cColor colBase = aData.mColorBase;
		if(bDown && bFocus && aData.mbUseTriggeredAndInFocusColor) colBase = aData.mColorTriggeredAndInFocus;
		else if(bDown && aData.mbUseTriggeredColor) colBase = aData.mColorTriggered;
		else if(bFocus && aData.mbUseInFocusColor) colBase = aData.mColorInFocus;
		if(mMods.mbUseInput == false && aData.mbUseDisabledColor) colBase = aData.mColorDisabled;

		const cImGuiGfx* pBg = mMods.mbUseGfx ? &mMods.mGfx : &aData.mGfxBackground;
		if(bDown && aData.mbUseTriggeredGfx) pBg = &aData.mGfxTriggered;
		else if(bFocus && aData.mbUseInFocusGfx) pBg = &aData.mGfxInFocus;
		if(aData.mbUseBackgroundGfx || pBg != &aData.mGfxBackground)
			DrawRawGfx(GetGfxElement(*pBg), *pBg, vPos, vSize, colBase);
		if(aData.mbUseFrame) DrawFrame(aData.mGfxFrame, vPos, vSize, colBase);

		cColor colText = aData.mColorText;
		if(mMods.mbUseInput == false && aData.mbUseDisabledColor) colText = aData.mColorDisabled;
		DrawText(asText, aData.mFont, vPos, vSize, aData.mFontAlign, colText, 1);
		return bTriggered;
	}

	bool cImGui::DoRepeatButton(const tString& asName, const tWString& asText, const cImGuiButtonData& aData, const cVector3f& avPos, const cVector2f& avSize)
	{
		bool bTriggered = DoButton(asName, asText, aData, avPos, avSize);
		tString sTimer = asName + "#repeat";
		if(bTriggered) { StopTimer(sTimer); AddTimer(sTimer, 0.4f); return true; }
		if(mPrev.mbPressed && RepeatTimer(sTimer, 0.08f)) return true;
		if(mPrev.mbPressed == false) StopTimer(sTimer);
		return false;
	}

	bool cImGui::DoToggleButton(const tString& asName, const tWString& asText, bool abDefaultChecked, const cImGuiButtonData& aData, const cVector3f& avPos, const cVector2f& avSize)
	{
		uint64_t lDef = NameToId(asName + "#checkdef"), lCur = NameToId(asName + "#check");
		bool bChecked = GetDefaultOrCurrentInt(lDef, lCur, abDefaultChecked ? 1 : 0) != 0;
		cImGuiButtonData data = aData;
		if(bChecked && data.mbUseTriggeredGfx) { data.mGfxBackground = data.mGfxTriggered; data.mbUseBackgroundGfx = true; }
		if(bChecked && data.mbUseTriggeredColor) data.mColorBase = data.mColorTriggered;
		if(DoButton(asName, asText, data, avPos, avSize))
		{
			bChecked = !bChecked;
			SetStateInt(lCur, bChecked ? 1 : 0);
			mPrev.mbUpdated = true;
		}
		return bChecked;
	}

	bool cImGui::DoCheckBox(const tString& asName, const tWString& asText, bool abDefaultChecked, const cImGuiCheckBoxData& aData, const cVector3f& avPos, const cVector2f& avSize)
	{
		uint64_t lDef = NameToId(asName + "#checkdef"), lCur = NameToId(asName + "#check");
		bool bChecked = GetDefaultOrCurrentInt(lDef, lCur, abDefaultChecked ? 1 : 0) != 0;

		cVector2f vBox = aData.mvBoxSize.x > 0 ? aData.mvBoxSize : GetGfxSize(aData.mGfxBox);
		cVector2f vFont = FontSize(aData.mFont);
		cVector3f vPos;
		cVector2f vSize;
		SetupWidgetRect(avPos, avSize, vPos, vSize, aData.mvDefaultSize, aData.mGfxBackground);
		if(UpdateWidget(asName, vPos, vSize))
		{
			bChecked = !bChecked;
			SetStateInt(lCur, bChecked ? 1 : 0);
			mPrev.mbUpdated = true;
		}
		bool bFocus = mPrev.mbInFocus;
		const cImGuiGfx& bg = bFocus && aData.mbUseBackgroundInFocusGfx ? aData.mGfxBackgroundInFocus : aData.mGfxBackground;
		if(aData.mbUseBackgroundGfx) DrawRawGfx(GetGfxElement(bg), bg, vPos, vSize, aData.mColorBase);
		cVector3f vBoxPos(vPos.x, vPos.y + (vSize.y - vBox.y) * 0.5f, vPos.z + 0.01f);
		const cImGuiGfx& box = bFocus && aData.mbUseBoxInFocusGfx ? aData.mGfxBoxInFocus : aData.mGfxBox;
		DrawRawGfx(GetGfxElement(box), box, vBoxPos, vBox, aData.mColorBase);
		if(bChecked)
		{
			cVector2f vCheck = aData.mvCheckOverlaySize.x > 0 ? aData.mvCheckOverlaySize : vBox;
			cVector3f vCheckPos(vBoxPos.x + (vBox.x - vCheck.x) * 0.5f, vBoxPos.y + (vBox.y - vCheck.y) * 0.5f, vBoxPos.z + 0.01f);
			DrawRawGfx(GetGfxElement(aData.mGfxCheckOverlay), aData.mGfxCheckOverlay, vCheckPos, vCheck, aData.mColorBase);
		}
		cVector3f vTextPos(vPos.x + vBox.x + vFont.y * 0.5f, vPos.y, vPos.z);
		DrawText(asText, aData.mFont, vTextPos, cVector2f(vSize.x - vBox.x, vSize.y), eFontAlign_Left, aData.mColorText, 1);
		return bChecked;
	}

	float cImGui::DoSliderHorizontal(const tString& asName, float afDefault, float afMin, float afMax, float afStepSize,
									 const cImGuiSliderData& aData, const cVector3f& avPos, const cVector2f& avSize)
	{
		uint64_t lDef = NameToId(asName + "#valuedef"), lCur = NameToId(asName + "#value");
		float fValue = GetDefaultOrCurrentFloat(lDef, lCur, afDefault);
		const float fPrevValue = cMath::Clamp(fValue, std::min(afMin, afMax), std::max(afMin, afMax));
		cVector3f vPos;
		cVector2f vSize;
		SetupWidgetRect(avPos, avSize, vPos, vSize, aData.mvDefaultSize, aData.mGfxBackground);
		UpdateWidget(asName, vPos, vSize);
		float fStep = afStepSize > 0 ? afStepSize : (aData.mfDefaultStepSize > 0 ? aData.mfDefaultStepSize : (afMax - afMin) * 0.05f);
		if(mPrev.mbInFocus)
		{
			if(ActionTriggered(eImGuiAction_Right)) fValue += fStep;
			if(ActionTriggered(eImGuiAction_Left)) fValue -= fStep;
			if(mPrev.mbMouseOver && ActionIsDown(eImGuiAction_MouseLeft) && vSize.x > 0)
				fValue = afMin + (afMax - afMin) * cMath::Clamp((mvMousePos.x - vPos.x) / vSize.x, 0.0f, 1.0f);
		}
		fValue = cMath::Clamp(fValue, std::min(afMin, afMax), std::max(afMin, afMax));
		SetStateFloat(lCur, fValue);
		mPrev.mbUpdated = fValue != fPrevValue;

		const cImGuiGfx& base = mPrev.mbInFocus && aData.mbUseBaseInFocusGfx ? aData.mGfxBaseInFocus : aData.mGfxBackground;
		if(aData.mbUseBackgroundGfx) DrawRawGfx(GetGfxElement(base), base, vPos, vSize, aData.mColorBase);
		float t = afMax != afMin ? (fValue - afMin) / (afMax - afMin) : 0;
		cVector2f vButton = aData.mvButtonSize.x > 0 ? aData.mvButtonSize : cVector2f(vSize.y, vSize.y);
		cVector3f vButtonPos(vPos.x + (vSize.x - vButton.x) * t, vPos.y + (vSize.y - vButton.y) * 0.5f, vPos.z + 0.01f);
		const cImGuiGfx& button = mPrev.mbInFocus && aData.mbUseButtonInFocusGfx ? aData.mGfxButtonInFocus : aData.mGfxButton;
		if(aData.mbUseButtonGfx) DrawRawGfx(GetGfxElement(button), button, vButtonPos, vButton, aData.mColorBase);
		return fValue;
	}

	float cImGui::DoSliderVertical(const tString& asName, float afDefault, float afMin, float afMax, float afStepSize,
								   const cImGuiSliderData& aData, const cVector3f& avPos, const cVector2f& avSize)
	{
		uint64_t lDef = NameToId(asName + "#valuedef"), lCur = NameToId(asName + "#value");
		float fValue = GetDefaultOrCurrentFloat(lDef, lCur, afDefault);
		const float fPrevValue = cMath::Clamp(fValue, std::min(afMin, afMax), std::max(afMin, afMax));
		cVector3f vPos;
		cVector2f vSize;
		SetupWidgetRect(avPos, avSize, vPos, vSize, aData.mvDefaultSize, aData.mGfxBackground);
		UpdateWidget(asName, vPos, vSize);
		float fStep = afStepSize > 0 ? afStepSize : (aData.mfDefaultStepSize > 0 ? aData.mfDefaultStepSize : (afMax - afMin) * 0.05f);
		if(mPrev.mbInFocus || mPrev.mbMouseOver)
		{
			if(ActionTriggered(eImGuiAction_Down) || ActionTriggered(eImGuiAction_ScrollDown)) fValue += fStep;
			if(ActionTriggered(eImGuiAction_Up) || ActionTriggered(eImGuiAction_ScrollUp)) fValue -= fStep;
			if(mPrev.mbMouseOver && ActionIsDown(eImGuiAction_MouseLeft) && vSize.y > 0)
				fValue = afMin + (afMax - afMin) * cMath::Clamp((mvMousePos.y - vPos.y) / vSize.y, 0.0f, 1.0f);
		}
		fValue = cMath::Clamp(fValue, std::min(afMin, afMax), std::max(afMin, afMax));
		SetStateFloat(lCur, fValue);
		mPrev.mbUpdated = fValue != fPrevValue;

		if(aData.mbUseBackgroundGfx) DrawRawGfx(GetGfxElement(aData.mGfxBackground), aData.mGfxBackground, vPos, vSize, aData.mColorBase);
		float t = afMax != afMin ? (fValue - afMin) / (afMax - afMin) : 0;
		cVector2f vButton = aData.mvButtonSize.x > 0 ? aData.mvButtonSize : cVector2f(vSize.x, vSize.x);
		cVector3f vButtonPos(vPos.x + (vSize.x - vButton.x) * 0.5f, vPos.y + (vSize.y - vButton.y) * t, vPos.z + 0.01f);
		if(aData.mbUseButtonGfx) DrawRawGfx(GetGfxElement(aData.mGfxButton), aData.mGfxButton, vButtonPos, vButton, aData.mColorBase);
		return fValue;
	}

	int cImGui::DoMultiToggle(const tString& asName, int alDefaultSelected, unsigned int alColumnNum, const cVector2f& avSpacing,
							  const cImGuiButtonData& aData, const cVector3f& avPos, const cVector2f& avSize)
	{
		uint64_t lDef = NameToId(asName + "#seldef"), lCur = NameToId(asName + "#sel");
		int lSelected = GetDefaultOrCurrentInt(lDef, lCur, alDefaultSelected);
		const int lPrevSelected = lSelected;
		// Retail cImGui::DoMultiToggle: avSize is the whole grid; each item gets
		// its share of it. 0 columns = all items in one row. The items are
		// consumed (cleared) by the widget.
		std::vector<cItem> vItems;
		vItems.swap(mvItems);
		const unsigned int lCount = (unsigned int)vItems.size();
		unsigned int lCols = alColumnNum > 0 ? alColumnNum : lCount;
		if(lCols > lCount) lCols = lCount;
		if(lCols == 0) lCols = 1;
		const unsigned int lRows = lCount > 0 ? (lCount + lCols - 1) / lCols : 1;
		const cVector2f vItemSize((avSize.x - (lCols - 1) * avSpacing.x) / lCols, (avSize.y - (lRows - 1) * avSpacing.y) / lRows);
		cVector3f vBase;
		SetUpAlignment(GetFinalPosition(avPos, avSize), avSize, vBase, mAlignment);
		vBase = vBase - mUI.mGroup.mvPos;
		// The buttons are placed in the grid, not by an enclosing layout.
		const cImGuiLayoutState::eOffset offset = mUI.mOffset;
		mUI.mOffset = cImGuiLayoutState::eOffset_Group;
		eImGuiAlign align = mAlignment;
		mAlignment = eImGuiAlign_TopLeft;
		for(size_t i = 0; i < vItems.size(); ++i)
		{
			cVector3f vPos = vBase + cVector3f((vItemSize.x + avSpacing.x) * (i % lCols), (vItemSize.y + avSpacing.y) * (i / lCols), 0);
			cImGuiButtonData data = aData;
			if(int(i) == lSelected) { data.mbUseInFocusColor = true; data.mColorBase = aData.mColorTriggered; }
			if(vItems[i].mbGfx) { data.mGfxBackground = vItems[i].mGfx; data.mbUseBackgroundGfx = true; }
			if(DoButton(asName + "#" + cString::ToString((int)i), vItems[i].msText, data, vPos, vItemSize)) lSelected = int(i);
		}
		mAlignment = align;
		mUI.mOffset = offset;
		SetStateInt(lCur, lSelected);
		mPrev.mbUpdated = lSelected != lPrevSelected;
		return lSelected;
	}

	int cImGui::DoMultiSelect(const tString& asName, int alDefaultSelected, const cImGuiMultiSelectData& aData, const cVector3f& avPos, const cVector2f& avSize)
	{
		uint64_t lDef = NameToId(asName + "#seldef"), lCur = NameToId(asName + "#sel");
		int lSelected = GetDefaultOrCurrentInt(lDef, lCur, alDefaultSelected);
		const int lPrevSelected = lSelected;
		int lCount = int(mvItems.size());
		cVector2f vFont = FontSize(aData.mFont);
		cVector3f vPos;
		cVector2f vSize;
		SetupWidgetRect(avPos, avSize, vPos, vSize, aData.mvDefaultSize, aData.mGfxBackground);
		UpdateWidget(asName, vPos, vSize);
		cVector2f vArrow = aData.mvArrowSize.x > 0 ? aData.mvArrowSize : cVector2f(vSize.y, vSize.y);
		bool bFocus = mPrev.mbInFocus;
		if(lCount > 0)
		{
			int lStep = 0;
			if(bFocus && ActionTriggered(eImGuiAction_Right)) lStep = 1;
			if(bFocus && ActionTriggered(eImGuiAction_Left)) lStep = -1;
			if(mPrev.mbBecamePressed && ActionTriggered(eImGuiAction_MouseLeft))
				lStep = mvMousePos.x < vPos.x + vSize.x * 0.5f ? -1 : 1;
			else if(mPrev.mbBecamePressed) lStep = 1;
			lSelected = ((lSelected + lStep) % lCount + lCount) % lCount;
		}
		SetStateInt(lCur, lSelected);
		mPrev.mbUpdated = lSelected != lPrevSelected;

		const cImGuiGfx& bg = bFocus && aData.mbUseBackgroundInFocusGfx ? aData.mGfxBackgroundInFocus : aData.mGfxBackground;
		if(aData.mbUseBackgroundGfx) DrawRawGfx(GetGfxElement(bg), bg, vPos, vSize, aData.mColorBase);
		const cImGuiGfx& left = bFocus && aData.mbUseArrowInFocusGfx ? aData.mGfxArrowLeftInFocus : aData.mGfxArrowLeft;
		const cImGuiGfx& right = bFocus && aData.mbUseArrowInFocusGfx ? aData.mGfxArrowRightInFocus : aData.mGfxArrowRight;
		float z = vPos.z + 0.01f;
		if(left.msFile.empty() == false) DrawRawGfx(GetGfxElement(left), left, cVector3f(vPos.x, vPos.y + (vSize.y - vArrow.y) * 0.5f, z), vArrow, aData.mColorBase);
		if(right.msFile.empty() == false) DrawRawGfx(GetGfxElement(right), right, cVector3f(vPos.x + vSize.x - vArrow.x, vPos.y + (vSize.y - vArrow.y) * 0.5f, z), vArrow, aData.mColorBase);
		if(lSelected >= 0 && lSelected < lCount)
			DrawText(mvItems[lSelected].msText, aData.mFont, vPos, vSize, eFontAlign_Center, aData.mColorText, 1);
		mvItems.clear(); // consumed, as retail
		return lSelected;
	}

	// Retail 0xc65720: a clipped group holds the rows. Returns how many rows
	// do not fit (scripts scroll by it).
	float cImGui::DoTextFrame(const tWString& asText, const cVector2f& avEdgeSpacing, float afRowSpace, float afStartRowOffset,
							  const cImGuiTextFrameData& aData, const cVector3f& avPos, const cVector2f& avSize)
	{
		if(GetFont(aData.mFont) == nullptr) return 0;
		const cVector2f vFont = FontSize(aData.mFont);
		GroupBegin(avPos, avSize, true);
		const cVector3f vPos = mUI.mGroup.mvPos;
		if(aData.mbUseBackgroundGfx) DrawRawGfx(GetGfxElement(aData.mGfxBackground), aData.mGfxBackground, vPos, avSize, aData.mColorBase);

		std::vector<tWString> vLines;
		std::vector<bool> vNewLine;
		GetFontWordWrapRows(aData.mFont, 1, asText, avSize.x - avEdgeSpacing.x * 2, vLines, vNewLine);
		const float fRowHeight = vFont.y + afRowSpace;
		cVector3f vRow(vPos.x, vPos.y + avEdgeSpacing.y - afStartRowOffset * fRowHeight, vPos.z + 0.1f);
		if(aData.mFontAlign == eFontAlign_Left) vRow.x += avEdgeSpacing.x;
		else if(aData.mFontAlign == eFontAlign_Right) vRow.x += avSize.x - avEdgeSpacing.x;
		else if(aData.mFontAlign == eFontAlign_Center) vRow.x += avSize.x * 0.5f;
		for(const tWString& sLine : vLines)
		{
			// A zero rect: the row is drawn at the point, the group clips it.
			DrawText(sLine, aData.mFont, vRow, cVector2f(0, 0), aData.mFontAlign, aData.mColorText, 1);
			vRow.y += fRowHeight;
		}
		GroupEnd();
		mPrev = cPrevData();
		mPrev.mvPos = vPos;
		mPrev.mvSize = avSize;

		if(vLines.empty() || fRowHeight == 0) return 0;
		const float fRows = (float)vLines.size();
		const float fOverflow = (fRows * vFont.y + fRows * afRowSpace - (avSize.y - avEdgeSpacing.y)) / fRowHeight;
		return std::max(fOverflow, 0.0f);
	}

	void cImGui::DoFrame(const cImGuiFrameData& aData, const cVector3f& avPos, const cVector2f& avSize)
	{
		cVector3f vPos;
		cVector2f vSize;
		SetupWidgetRect(avPos, avSize, vPos, vSize, aData.mvDefaultSize, aData.mGfxBackground);
		if(aData.mbUseBackgroundGfx) DrawRawGfx(GetGfxElement(aData.mGfxBackground), aData.mGfxBackground, vPos, vSize, aData.mColorBase);
		DrawFrame(aData.mFrameGfx, vPos, vSize, aData.mColorBase);
	}

	void cImGui::DoWindowStart(const tWString& asCaption, const cImGuiWindowData& aData, const cVector3f& avPos, const cVector2f& avSize, bool abClip)
	{
		// Retail cImGui::DoWindowStart: the window frame, then (mbUseHeader)
		// the label frame and caption, then the content group below the
		// header. mGfxBackground only feeds the size fallback; it is never
		// drawn (the frame's own background fills the window).
		cVector3f vPos;
		cVector2f vSize;
		SetupWidgetRect(avPos, avSize, vPos, vSize, aData.mvDefaultSize, aData.mGfxBackground);
		DrawFrame(aData.mGfxWindowData, vPos, vSize, aData.mColorBase);

		float fHeaderH = 0;
		if(aData.mbUseHeader)
		{
			const float m = aData.mfCaptionSizeMul;
			const cVector2f vFont = FontSize(aData.mFont);
			const cVector2f lo(aData.mvLabelOffset.x, aData.mvLabelOffset.y);
			const float padT = aData.mfLabelPaddingTop, padR = aData.mfLabelPaddingRight;
			const float padB = aData.mfLabelPaddingBottom, padL = aData.mfLabelPaddingLeft;
			cVector3f vHeaderPos(vPos.x + lo.x, vPos.y + lo.y, vPos.z + 0.1f);
			cVector2f vHeaderSize(vFont.x * m, padT + padB + vFont.y * m);
			if(aData.mHeaderType == eImGuiWindowHeader_FitCaption)
				vHeaderSize.x = std::max(GetFontLength(aData.mFont, m, asCaption) + padR + padL, aData.mfLabelMinWidth);
			else
				vHeaderSize.x = vSize.x - 2 * lo.x;
			DrawFrame(aData.mGfxLabelData, vHeaderPos, vHeaderSize, aData.mColorBase);

			cVector3f vText(vHeaderPos.x + padL, vHeaderPos.y + padT, vHeaderPos.z);
			const float fAvail = vHeaderSize.x - (padL + padR + 2 * lo.x);
			if(fAvail > 0)
			{
				vText.y += (vHeaderSize.y - (padT + padB + lo.y) - vFont.y * m) * 0.5f;
				vText.z += 0.2f;
				if(aData.mFontAlign == eFontAlign_Right) vText.x += fAvail;
				else if(aData.mFontAlign == eFontAlign_Center) vText.x += fAvail * 0.5f;
			}
			if(asCaption.empty() == false)
			{
				DrawFont(asCaption, aData.mFont, vText, aData.mFontAlign, cVector2f(m, m), aData.mColorText);
			}
			fHeaderH = vHeaderSize.y;
		}

		// Retail passes the caller's position on, not the aligned rect.
		cVector3f vInner(avPos.x + aData.mfPaddingLeft, avPos.y + aData.mfPaddingTop + fHeaderH, avPos.z);
		cVector2f vInnerSize(vSize.x - aData.mfPaddingLeft - aData.mfPaddingRight,
							 vSize.y - aData.mfPaddingTop - aData.mfPaddingBottom - fHeaderH);
		mvWindowStack.push_back(std::make_pair(vPos, vSize));
		GroupBegin(vInner, vInnerSize, abClip);
	}

	void cImGui::DoWindowEnd()
	{
		GroupEnd();
		if(mvWindowStack.empty() == false) mvWindowStack.pop_back();
	}

	void cImGui::DoGauge(const cImGuiGaugeData& aData, float afFillAmount, const cVector3f& avPos, const cVector2f& avSize)
	{
		cVector3f vPos;
		cVector2f vSize;
		SetupWidgetRect(avPos, avSize, vPos, vSize, aData.mvDefaultSize, aData.mGfxBackground);
		if(aData.mbUseBackgroundGfx) DrawRawGfx(GetGfxElement(aData.mGfxBackground), aData.mGfxBackground, vPos, vSize, aData.mColorBase);
		float fFill = cMath::Clamp(afFillAmount, 0.0f, 1.0f);
		cVector3f vFillPos(vPos.x + aData.mvPadding.x, vPos.y + aData.mvPadding.y, vPos.z + 0.01f);
		cVector2f vFillSize(vSize.x - aData.mvPadding.x * 2, vSize.y - aData.mvPadding.y * 2);
		if(aData.mOrientation == eImGuiGaugeOrientation_Hori) vFillSize.x *= fFill;
		else { vFillPos.y += vFillSize.y * (1 - fFill); vFillSize.y *= fFill; }
		DrawRawGfx(GetGfxElement(aData.mGfxFill), aData.mGfxFill, vFillPos, vFillSize, aData.mColorBase);
		if(aData.mbUseFrame) DrawFrame(aData.mGfxFrame, vPos, vSize, aData.mColorBase);
	}

}
