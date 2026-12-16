/*
 * HPL3-style immediate-mode GUI. See gui/ImGui.h.
 */
#include "gui/ImGui.h"

#include "graphics/FontData.h"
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
		for(auto& timer : m_mapTimers) timer.second -= afTimeStep;
		for(auto it = m_mapFades.begin(); it != m_mapFades.end(); ++it)
		{
			it->second.mfElapsed = std::min(it->second.mfElapsed + afTimeStep, it->second.mfTime);
			ApplyFade(it->first, it->second);
		}
		for(auto& osc : m_mapOscillate) osc.second += afTimeStep;

		// Root group covers the whole set.
		mRootGroup.mvPos = 0;
		mRootGroup.mvSize = mpSet ? mpSet->GetVirtualSize() : cVector2f(800, 600);
		// A script exception can leave groups/clips open. The set frees its
		// child clip regions at buffer swap, so never keep drawing through one.
		// Draws are recorded from here to End() and replayed by DrawAll().
		ClearDrawInstances();
		mvItems.clear();
		mvGroups.clear();
		mvLayouts.clear();
		mvClipStack.clear();
		mvWindowStack.clear();
		mMods = cModifiers();
		mvModStack.clear();
		mAlignment = eImGuiAlign_TopLeft;

		// Focus bookkeeping: keyboard/gamepad navigation over last frame's order.
		mvPrevFocusOrder.swap(mvFocusOrder);
		mvFocusOrder.clear();
		mlPrevFocusId = mlFocusId;
		if(mlRequestedFocusId)
		{
			mlFocusId = mlRequestedFocusId;
			mlRequestedFocusId = 0;
		}
		else if(mvPrevFocusOrder.empty() == false)
		{
			int lDir = 0;
			if(ActionTriggered(eImGuiAction_Down) || ActionTriggered(eImGuiAction_Right)) lDir = 1;
			if(ActionTriggered(eImGuiAction_Up) || ActionTriggered(eImGuiAction_Left)) lDir = -1;
			if(lDir != 0)
			{
				auto it = std::find(mvPrevFocusOrder.begin(), mvPrevFocusOrder.end(), mlFocusId);
				int lIdx = it == mvPrevFocusOrder.end() ? (lDir > 0 ? -1 : 0) : int(it - mvPrevFocusOrder.begin());
				int lCount = int(mvPrevFocusOrder.size());
				lIdx += lDir;
				if(lIdx < 0) lIdx = lCount - 1;
				if(lIdx >= lCount) lIdx = 0;
				mlFocusId = mvPrevFocusOrder[lIdx];
			}
		}

		if(ActionIsDown(eImGuiAction_MouseLeft) == false && ActionIsDown(eImGuiAction_Confirm) == false)
			mlPressedId = 0;
		mbMouseFocusLocked = false;
	}

	void cImGui::End()
	{
		mlCurrentClip = -1;
		mvGroups.clear();
		mvLayouts.clear();
		mvClipStack.clear();
		mvWindowStack.clear();
		mvModStack.clear();
		if(mbShowMouseAuto) mbShowMouse = true;
		mbInFrame = false;
		mbFirstRun = false;
		mbMouseMoved = false;
		mvMouseRel = 0;
		for(auto& action : mvActions) action = cAction();

		// Retail cImGui::UpdateTimersEnd: expired timers are removed, so
		// TimerOver is true only for the frame in which a timer runs out.
		for(auto it = m_mapTimers.begin(); it != m_mapTimers.end();)
		{
			if(it->second <= 0) it = m_mapTimers.erase(it);
			else ++it;
		}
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
		// The set's child clip regions live until its next render, so they are
		// made again for every replay.
		std::vector<cGuiClipRegion*> vRegions(mvClipRects.size(), nullptr);
		auto region = [&](int alIdx) -> cGuiClipRegion* {
			return alIdx < 0 ? mpSet->GetBaseClipRegion() : vRegions[alIdx];
		};
		for(size_t i = 0; i < mvClipRects.size(); ++i)
			vRegions[i] = region(mvClipRects[i].mlParent)->CreateChild(mvClipRects[i].mvPos, mvClipRects[i].mvSize);

		for(const cDrawInstance& inst : mvDrawInstances)
		{
			mpSet->SetCurrentClipRegion(region(inst.mlClip));
			if(inst.mpFont)
				mpSet->DrawFont(inst.msText, inst.mpFont, inst.mvPos, inst.mvSize, inst.mColor, inst.mAlign, inst.mMaterial);
			else
				mpSet->DrawGfx(inst.mpGfx, inst.mvPos, inst.mvSize, inst.mColor, inst.mMaterial, inst.mfAngle, inst.mbCustomPivot,
							   inst.mvPivot);
		}
		mpSet->SetCurrentClipRegion(mpSet->GetBaseClipRegion());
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
		m_mapTimers.clear();
		mlFocusId = mlPrevFocusId = 0;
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
		mlRequestedFocusId = asWidgetName.empty() ? 0 : NameToId(asWidgetName);
		if(asWidgetName.empty()) mlFocusId = 0;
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
		t = cMath::Clamp(t, 0.0f, 1.0f);
		auto bounceOut = [](float x) {
			if(x < 1 / 2.75f) return 7.5625f * x * x;
			if(x < 2 / 2.75f) { x -= 1.5f / 2.75f; return 7.5625f * x * x + 0.75f; }
			if(x < 2.5f / 2.75f) { x -= 2.25f / 2.75f; return 7.5625f * x * x + 0.9375f; }
			x -= 2.625f / 2.75f; return 7.5625f * x * x + 0.984375f;
		};
		auto inOut = [t](auto in) { return t < 0.5f ? in(t * 2) * 0.5f : 1 - in((1 - t) * 2) * 0.5f; };
		auto pw = [](float p) { return [p](float x) { return std::pow(x, p); }; };
		auto sine = [](float x) { return 1 - std::cos(x * kPi * 0.5f); };
		auto expo = [](float x) { return x <= 0 ? 0.0f : std::pow(2.0f, 10 * (x - 1)); };
		auto circ = [](float x) { return 1 - std::sqrt(std::max(0.0f, 1 - x * x)); };
		auto back = [](float x) { const float s = 1.70158f; return x * x * ((s + 1) * x - s); };
		auto elastic = [](float x) { return x <= 0 || x >= 1 ? x : -std::pow(2.0f, 10 * (x - 1)) * std::sin((x - 1.075f) * 2 * kPi / 0.3f); };
		auto bounceIn = [bounceOut](float x) { return 1 - bounceOut(1 - x); };
		auto out = [t](auto in) { return 1 - in(1 - t); };
		switch(aType)
		{
		case eEasing_Linear: return t;
		case eEasing_SineIn: return sine(t);
		case eEasing_SineOut: return out(sine);
		case eEasing_SineInOut: return inOut(sine);
		case eEasing_QuadIn: return pw(2)(t);
		case eEasing_QuadOut: return out(pw(2));
		case eEasing_QuadInOut: return inOut(pw(2));
		case eEasing_CubicIn: return pw(3)(t);
		case eEasing_CubicOut: return out(pw(3));
		case eEasing_CubicInOut: return inOut(pw(3));
		case eEasing_QuartIn: return pw(4)(t);
		case eEasing_QuartOut: return out(pw(4));
		case eEasing_QuartInOut: return inOut(pw(4));
		case eEasing_QuintIn: return pw(5)(t);
		case eEasing_QuintOut: return out(pw(5));
		case eEasing_QuintInOut: return inOut(pw(5));
		case eEasing_ExpoIn: return expo(t);
		case eEasing_ExpoOut: return out(expo);
		case eEasing_ExpoInOut: return inOut(expo);
		case eEasing_CircIn: return circ(t);
		case eEasing_CircOut: return out(circ);
		case eEasing_CircInOut: return inOut(circ);
		case eEasing_BackIn: return back(t);
		case eEasing_BackOut: return out(back);
		case eEasing_BackInOut: return inOut(back);
		case eEasing_ElasticIn: return elastic(t);
		case eEasing_ElasticOut: return out(elastic);
		case eEasing_ElasticInOut: return inOut(elastic);
		case eEasing_BounceIn: return bounceIn(t);
		case eEasing_BounceOut: return bounceOut(t);
		case eEasing_BounceInOut: return inOut(bounceIn);
		default: return t;
		}
	}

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

	void cImGui::FadeStateFloat(const tString& asName, float afGoal, float afTime, eEasing aType, bool abReplaceIfExist)
	{
		uint64_t lId = NameToId(asName);
		if(!abReplaceIfExist && IsFading(asName)) return;
		cFade fade;
		fade.mlType = 0;
		fade.mStart = cColor(GetStateFloat(lId), 0, 0, 0);
		fade.mGoal = cColor(afGoal, 0, 0, 0);
		fade.mfTime = afTime;
		fade.mEasing = aType;
		m_mapFades[lId] = fade;
		if(afTime <= 0) ApplyFade(lId, m_mapFades[lId]);
	}

	void cImGui::FadeStateVector3f(const tString& asName, const cVector3f& avGoal, float afTime, eEasing aType, bool abReplaceIfExist)
	{
		uint64_t lId = NameToId(asName);
		if(!abReplaceIfExist && IsFading(asName)) return;
		cFade fade;
		fade.mlType = 1;
		fade.mStart = Vec3ToColor(GetStateVector3f(lId));
		fade.mGoal = Vec3ToColor(avGoal);
		fade.mfTime = afTime;
		fade.mEasing = aType;
		m_mapFades[lId] = fade;
		if(afTime <= 0) ApplyFade(lId, m_mapFades[lId]);
	}

	void cImGui::FadeStateColor(const tString& asName, const cColor& aGoal, float afTime, eEasing aType, bool abReplaceIfExist)
	{
		uint64_t lId = NameToId(asName);
		if(!abReplaceIfExist && IsFading(asName)) return;
		cFade fade;
		fade.mlType = 2;
		fade.mStart = GetStateColor(lId);
		fade.mGoal = aGoal;
		fade.mfTime = afTime;
		fade.mEasing = aType;
		m_mapFades[lId] = fade;
		if(afTime <= 0) ApplyFade(lId, m_mapFades[lId]);
	}

	void cImGui::StopFade(const tString& asName) { m_mapFades.erase(NameToId(asName)); }

	bool cImGui::IsFading(const tString& asName)
	{
		auto it = m_mapFades.find(NameToId(asName));
		return it != m_mapFades.end() && it->second.mfElapsed < it->second.mfTime;
	}

	bool cImGui::FadeOver(const tString& asName) { return IsFading(asName) == false; }

	float cImGui::FadeOscillateFloat(const tString& asName, float afStart, float afGoal, float afTime, eEasing aType)
	{
		float& fT = m_mapOscillate[NameToId(asName)];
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

	void cImGui::AddTimer(const tString& asName, float afTime) { m_mapTimers[NameToId(asName)] = afTime; }
	void cImGui::StopTimer(const tString& asName) { m_mapTimers.erase(NameToId(asName)); }
	bool cImGui::TimerExists(const tString& asName) { return m_mapTimers.count(NameToId(asName)) > 0; }

	bool cImGui::TimerOver(const tString& asName)
	{
		auto it = m_mapTimers.find(NameToId(asName));
		return it != m_mapTimers.end() && it->second <= 0;
	}

	bool cImGui::RepeatTimer(const tString& asName, float afTime)
	{
		auto it = m_mapTimers.find(NameToId(asName));
		if(it == m_mapTimers.end()) { AddTimer(asName, afTime); return false; }
		if(it->second > 0) return false;
		it->second += afTime;
		if(it->second <= 0) it->second = afTime;
		return true;
	}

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
		return mvGroups.empty() ? mRootGroup.mvPos : mvGroups.back().mvPos;
	}

	const cVector2f& cImGui::GetCurrentGroupSize()
	{
		if(mvGroups.empty())
		{
			if(mbInFrame == false && mpSet) mRootGroup.mvSize = mpSet->GetVirtualSize();
			return mRootGroup.mvSize;
		}
		return mvGroups.back().mvSize;
	}

	void cImGui::GroupBegin(const cVector3f& avPos, const cVector2f& avSize, bool abClip)
	{
		cVector2f vParentSize = GetCurrentGroupSize();
		cGroup group;
		group.mvPos = GetCurrentGroupPos() + avPos;
		group.mvSize = cVector2f(avSize.x > 0 ? avSize.x : vParentSize.x - avPos.x,
								 avSize.y > 0 ? avSize.y : vParentSize.y - avPos.y);
		if(abClip)
		{
			group.mbClip = true;
			group.mlPrevClip = mlCurrentClip;
			PushClip(group.mvPos, group.mvSize);
		}
		mvGroups.push_back(group);
	}

	void cImGui::GroupEnd()
	{
		if(mvGroups.empty()) return;
		if(mvGroups.back().mbClip) mlCurrentClip = mvGroups.back().mlPrevClip;
		mvGroups.pop_back();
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
		cLayout layout;
		layout.mType = aType;
		layout.mvStart = GetCurrentGroupPos() + avPos;
		cVector2f vGroup = GetCurrentGroupSize();
		layout.mvSize = cVector2f(avSize.x > 0 ? avSize.x : vGroup.x - avPos.x, avSize.y > 0 ? avSize.y : vGroup.y - avPos.y);
		layout.mvSpacing = avSpacing;
		layout.mvCursor = layout.mvStart;
		mvLayouts.push_back(layout);
	}

	void cImGui::LayoutEnd()
	{
		if(mvLayouts.empty() == false) mvLayouts.pop_back();
	}

	void cImGui::AddLayoutHorizontalSpace(float afWidth, float afHeight)
	{
		if(mvLayouts.empty()) return;
		cLayout& l = mvLayouts.back();
		l.mvCursor.x += afWidth;
		l.mfRowSize = std::max(l.mfRowSize, afHeight);
	}

	void cImGui::AddLayoutVerticalSpace(float afHeight)
	{
		if(mvLayouts.empty()) return;
		cLayout& l = mvLayouts.back();
		l.mvCursor.y += afHeight;
	}

	cVector3f cImGui::ToAbsolute(const cVector3f& avPos, const cVector2f& avSize)
	{
		cVector3f vPos;
		if(mvLayouts.empty())
		{
			vPos = GetCurrentGroupPos() + avPos;
		}
		else
		{
			cLayout& l = mvLayouts.back();
			if(l.mType == eImGuiLayout_XY && l.mvCursor.x + avSize.x > l.mvStart.x + l.mvSize.x && l.mvCursor.x > l.mvStart.x)
			{
				l.mvCursor.x = l.mvStart.x;
				l.mvCursor.y += l.mfRowSize + l.mvSpacing.y;
				l.mfRowSize = 0;
			}
			vPos = l.mvCursor + avPos;
			switch(l.mType)
			{
			case eImGuiLayout_Y:
				l.mvCursor.y += avSize.y + l.mvSpacing.y + avPos.y;
				break;
			default:
				l.mvCursor.x += avSize.x + l.mvSpacing.x + avPos.x;
				l.mfRowSize = std::max(l.mfRowSize, avSize.y);
				break;
			}
		}
		cVector3f vAligned;
		SetUpAlignment(vPos, avSize, vAligned, mAlignment);
		return vAligned;
	}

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

	cVector2f cImGui::ResolveSize(const cVector2f& avArgSize, const cVector2f& avDefaultSize, const cVector2f& avContentSize)
	{
		cVector2f vSize = CalcWidgetSize(avArgSize, avDefaultSize);
		if(vSize.x < 0) vSize.x = avContentSize.x;
		if(vSize.y < 0) vSize.y = avContentSize.y;
		vSize.x += mMods.mvHoriExpansion.x + mMods.mvHoriExpansion.y;
		vSize.y += mMods.mvVertExpansion.x + mMods.mvVertExpansion.y;
		return vSize;
	}

	cVector2f cImGui::CalcWidgetSize(const cVector2f& avArgSize, const cVector2f& avDefaultSize)
	{
		return cVector2f(avArgSize.x >= 0 ? avArgSize.x : avDefaultSize.x, avArgSize.y >= 0 ? avArgSize.y : avDefaultSize.y);
	}

	void cImGui::SetupWidgetRect(const cVector3f& avInPos, const cVector2f& avInSize, cVector3f& avOutPos, cVector2f& avOutSize,
								 const cVector2f& avDefaultSize, const cImGuiGfx& aGfx)
	{
		avOutSize = ResolveSize(avInSize, avDefaultSize, GetGfxSize(aGfx));
		avOutPos = ToAbsolute(avInPos, avOutSize);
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
		prev.mbUpdated = true;

		bool bInput = mMods.mbUseInput;
		if(bInput && abFocusable)
		{
			mvFocusOrder.push_back(lId);
			prev.mbMouseOver = CheckMouseOver(avPos, avSize);
			if(prev.mbMouseOver && mbMouseMoved && mbMouseFocusLocked == false) mlFocusId = lId;
		}

		prev.mbInFocus = bInput && mlFocusId == lId;
		prev.mbWasInFocus = mlPrevFocusId == lId;
		prev.mbBecameInFocus = prev.mbInFocus && prev.mbWasInFocus == false;

		if(prev.mbInFocus)
		{
			bool bMouse = prev.mbMouseOver && ActionTriggered(eImGuiAction_MouseLeft, true);
			bool bConfirm = ActionTriggered(eImGuiAction_Confirm, true);
			if(bMouse || bConfirm)
			{
				prev.mbBecamePressed = true;
				mlPressedId = lId;
				if(bMouse) mvActions[eImGuiAction_MouseLeft].mbUsed = true;
				if(bConfirm) mvActions[eImGuiAction_Confirm].mbUsed = true;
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
		tString sKey = sFile + "|" + cString::ToString((int)aGfx.mType) + "|" + cString::ToString((int)aGfx.mMaterial);
		auto it = m_mapGfx.find(sKey);
		if(it != m_mapGfx.end()) return it->second;

		cGuiGfxElement* pGfx = nullptr;
		if(sFile.empty())
		{
			pGfx = mpGui->CreateGfxFilledRect(cColor(1, 1), aGfx.mMaterial, false);
		}
		else if(aGfx.mType == eImGuiGfx_Special)
		{
			// Render-target textures registered by name; not supported yet.
			pGfx = nullptr;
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
		if(pGfx == nullptr && aGfx.mType != eImGuiGfx_Special)
		{
			Warning("ImGui '%s': could not load gfx '%s'\n", msName.c_str(), sFile.c_str());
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
		if(font.Get() == nullptr) Warning("ImGui '%s': could not load font '%s'\n", msName.c_str(), sFile.c_str());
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
		cVector3f vPivot = mMods.mbRotateCustomPivot ? cVector3f(mMods.mvRotatePivot.x, mMods.mvRotatePivot.y, 0) : cVector3f(0);
		++mlDrawCount;
		cDrawInstance inst;
		inst.mpGfx = apGfx; inst.mvPos = vPos; inst.mvSize = avSize; inst.mColor = col; inst.mMaterial = aGfx.mMaterial;
		// Scripts give the rotation in degrees (ImGui_SetModRotateAngle(180) flips); the set wants radians.
		inst.mfAngle = cMath::ToRad(mMods.mfRotateAngle); inst.mbCustomPivot = mMods.mbRotateCustomPivot; inst.mvPivot = vPivot;
		inst.mlClip = mlCurrentClip;
		mvDrawInstances.push_back(std::move(inst));
	}

	void cImGui::DrawGfx(const cImGuiGfx& aGfx, const cVector3f& avPos, const cVector2f& avSize, const cColor& aCol)
	{
		cVector2f vSize = GetUsedGfxSize(aGfx, avSize);
		cVector3f vPos = mMods.mbUseUIPos ? GetCurrentGroupPos() + avPos : avPos;
		DrawRawGfx(GetGfxElement(aGfx), aGfx, vPos, vSize, aCol);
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
			vPos.z += 0.01f;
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
		cVector3f vPos = mMods.mbUseUIPos ? GetCurrentGroupPos() + avPos : avPos;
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
		const cVector3f vPos = mMods.mbUseUIPos ? GetCurrentGroupPos() + avPos : avPos;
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
		cVector3f vOrigin = mMods.mbUseUIPos ? GetCurrentGroupPos() : cVector3f(0);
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
		cVector2f vSize = ResolveSize(avSize, aData.mvDefaultSize, vContent);
		cVector3f vPos = ToAbsolute(avPos, vSize);
		mPrev = cPrevData();
		mPrev.mvPos = vPos;
		mPrev.mvSize = vSize;
		mPrev.mbUpdated = true;

		if(aData.mbUseBackgroundGfx) DrawRawGfx(GetGfxElement(aData.mGfxBackground), aData.mGfxBackground, vPos, vSize, aData.mColorBase);
		DrawText(asText, aData.mFont, vPos, vSize, aData.mFontAlign, aData.mColorText, afFontSizeMul);
	}

	void cImGui::DoImage(const cImGuiGfx& aGfx, const cVector3f& avPos, const cVector2f& avSize)
	{
		const cImGuiGfx& gfx = mMods.mbUseGfx ? mMods.mGfx : aGfx;
		cVector2f vSize = ResolveSize(avSize, cVector2f(-1, -1), GetGfxSize(gfx));
		cVector3f vPos = ToAbsolute(avPos, vSize);
		mPrev = cPrevData();
		mPrev.mvPos = vPos;
		mPrev.mvSize = vSize;
		mPrev.mbUpdated = true;
		mPrev.mbMouseOver = CheckMouseOver(vPos, vSize);
		DrawRawGfx(GetGfxElement(gfx), gfx, vPos, vSize, cColor(1, 1));
	}

	bool cImGui::DoButton(const tString& asName, const tWString& asText, const cImGuiButtonData& aData, const cVector3f& avPos, const cVector2f& avSize)
	{
		cVector2f vFont = FontSize(aData.mFont);
		cVector2f vContent(GetFontLength(aData.mFont, 1, asText) + vFont.y, vFont.y * 1.5f);
		if(aData.mbUseBackgroundGfx) vContent = GetUsedGfxSize(aData.mGfxBackground, cVector2f(-1, -1));
		cVector2f vSize = ResolveSize(avSize, aData.mvDefaultSize, vContent);
		cVector3f vPos = ToAbsolute(avPos, vSize);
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
		if(aData.mbUseFrame) DrawFrame(aData.mGfxFrame, vPos - GetCurrentGroupPos(), vSize, colBase);

		cColor colText = aData.mColorText;
		if(mMods.mbUseInput == false && aData.mbUseDisabledColor) colText = aData.mColorDisabled;
		DrawText(asText, aData.mFont, vPos, vSize, aData.mFontAlign, colText, 1);
		return bTriggered;
	}

	bool cImGui::DoRepeatButton(const tString& asName, const tWString& asText, const cImGuiButtonData& aData, const cVector3f& avPos, const cVector2f& avSize)
	{
		bool bTriggered = DoButton(asName, asText, aData, avPos, avSize);
		tString sTimer = asName + "#repeat";
		if(bTriggered) { AddTimer(sTimer, 0.4f); return true; }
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
		}
		return bChecked;
	}

	bool cImGui::DoCheckBox(const tString& asName, const tWString& asText, bool abDefaultChecked, const cImGuiCheckBoxData& aData, const cVector3f& avPos, const cVector2f& avSize)
	{
		uint64_t lDef = NameToId(asName + "#checkdef"), lCur = NameToId(asName + "#check");
		bool bChecked = GetDefaultOrCurrentInt(lDef, lCur, abDefaultChecked ? 1 : 0) != 0;

		cVector2f vBox = aData.mvBoxSize.x > 0 ? aData.mvBoxSize : GetGfxSize(aData.mGfxBox);
		cVector2f vFont = FontSize(aData.mFont);
		cVector2f vContent(vBox.x + vFont.y * 0.5f + GetFontLength(aData.mFont, 1, asText), std::max(vBox.y, vFont.y));
		cVector2f vSize = ResolveSize(avSize, aData.mvDefaultSize, vContent);
		cVector3f vPos = ToAbsolute(avPos, vSize);
		if(UpdateWidget(asName, vPos, vSize))
		{
			bChecked = !bChecked;
			SetStateInt(lCur, bChecked ? 1 : 0);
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
		cVector2f vSize = ResolveSize(avSize, aData.mvDefaultSize, cVector2f(200, 20));
		cVector3f vPos = ToAbsolute(avPos, vSize);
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
		cVector2f vSize = ResolveSize(avSize, aData.mvDefaultSize, cVector2f(20, 200));
		cVector3f vPos = ToAbsolute(avPos, vSize);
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
		cVector3f vBase = ToAbsolute(avPos, avSize) - GetCurrentGroupPos();
		std::vector<cLayout> vLayouts;
		vLayouts.swap(mvLayouts);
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
		vLayouts.swap(mvLayouts);
		SetStateInt(lCur, lSelected);
		return lSelected;
	}

	int cImGui::DoMultiSelect(const tString& asName, int alDefaultSelected, const cImGuiMultiSelectData& aData, const cVector3f& avPos, const cVector2f& avSize)
	{
		uint64_t lDef = NameToId(asName + "#seldef"), lCur = NameToId(asName + "#sel");
		int lSelected = GetDefaultOrCurrentInt(lDef, lCur, alDefaultSelected);
		int lCount = int(mvItems.size());
		cVector2f vFont = FontSize(aData.mFont);
		cVector2f vSize = ResolveSize(avSize, aData.mvDefaultSize, cVector2f(200, vFont.y * 1.5f));
		cVector3f vPos = ToAbsolute(avPos, vSize);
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

	float cImGui::DoTextFrame(const tWString& asText, const cVector2f& avEdgeSpacing, float afRowSpace, float afStartRowOffset,
							  const cImGuiTextFrameData& aData, const cVector3f& avPos, const cVector2f& avSize)
	{
		cVector2f vFont = FontSize(aData.mFont);
		cVector2f vSize = ResolveSize(avSize, aData.mvDefaultSize, cVector2f(300, 100));
		cVector3f vPos = ToAbsolute(avPos, vSize);
		mPrev = cPrevData();
		mPrev.mvPos = vPos;
		mPrev.mvSize = vSize;
		mPrev.mbUpdated = true;
		if(aData.mbUseBackgroundGfx) DrawRawGfx(GetGfxElement(aData.mGfxBackground), aData.mGfxBackground, vPos, vSize, aData.mColorBase);

		std::vector<tWString> vLines;
		std::vector<bool> vNewLine;
		GetFontWordWrapRows(aData.mFont, 1, asText, vSize.x - avEdgeSpacing.x * 2, vLines, vNewLine);
		float fRowHeight = vFont.y + afRowSpace;
		cVector3f vRow(vPos.x + avEdgeSpacing.x, vPos.y + avEdgeSpacing.y - afStartRowOffset * fRowHeight, vPos.z + 0.01f);
		for(const tWString& sLine : vLines)
		{
			if(vRow.y + vFont.y > vPos.y && vRow.y < vPos.y + vSize.y)
				DrawText(sLine, aData.mFont, vRow, cVector2f(vSize.x - avEdgeSpacing.x * 2, vFont.y), aData.mFontAlign, aData.mColorText, 1);
			vRow.y += fRowHeight;
		}
		return vLines.size() * fRowHeight;
	}

	void cImGui::DoFrame(const cImGuiFrameData& aData, const cVector3f& avPos, const cVector2f& avSize)
	{
		cVector2f vSize = ResolveSize(avSize, aData.mvDefaultSize, GetGfxSize(aData.mGfxBackground));
		cVector3f vPos = ToAbsolute(avPos, vSize);
		mPrev = cPrevData();
		mPrev.mvPos = vPos;
		mPrev.mvSize = vSize;
		mPrev.mbUpdated = true;
		if(aData.mbUseBackgroundGfx) DrawRawGfx(GetGfxElement(aData.mGfxBackground), aData.mGfxBackground, vPos, vSize, aData.mColorBase);
		DrawFrame(aData.mFrameGfx, vPos - GetCurrentGroupPos(), vSize, aData.mColorBase);
	}

	void cImGui::DoWindowStart(const tWString& asCaption, const cImGuiWindowData& aData, const cVector3f& avPos, const cVector2f& avSize, bool abClip)
	{
		// Retail cImGui::DoWindowStart: the window frame, then (mbUseHeader)
		// the label frame and caption, then the content group below the
		// header. mGfxBackground only feeds the size fallback; it is never
		// drawn (the frame's own background fills the window).
		cVector2f vSize = ResolveSize(avSize, aData.mvDefaultSize, GetGfxSize(aData.mGfxBackground));
		cVector3f vPos = ToAbsolute(avPos, vSize);
		DrawFrame(aData.mGfxWindowData, vPos - GetCurrentGroupPos(), vSize, aData.mColorBase);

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
			DrawFrame(aData.mGfxLabelData, vHeaderPos - GetCurrentGroupPos(), vHeaderSize, aData.mColorBase);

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
				// DrawFont adds the group position under mbUseUIPos.
				cVector3f vTextPos = mMods.mbUseUIPos ? vText - GetCurrentGroupPos() : vText;
				DrawFont(asCaption, aData.mFont, vTextPos, aData.mFontAlign, cVector2f(m, m), aData.mColorText);
			}
			fHeaderH = vHeaderSize.y;
		}

		cVector3f vInner(vPos.x + aData.mfPaddingLeft, vPos.y + aData.mfPaddingTop + fHeaderH, vPos.z);
		cVector2f vInnerSize(vSize.x - aData.mfPaddingLeft - aData.mfPaddingRight,
							 vSize.y - aData.mfPaddingTop - aData.mfPaddingBottom - fHeaderH);
		mvWindowStack.push_back(std::make_pair(vPos, vSize));
		GroupBegin(vInner - GetCurrentGroupPos(), vInnerSize, abClip);
	}

	void cImGui::DoWindowEnd()
	{
		GroupEnd();
		if(mvWindowStack.empty() == false) mvWindowStack.pop_back();
	}

	void cImGui::DoGauge(const cImGuiGaugeData& aData, float afFillAmount, const cVector3f& avPos, const cVector2f& avSize)
	{
		cVector2f vSize = ResolveSize(avSize, aData.mvDefaultSize, GetGfxSize(aData.mGfxBackground));
		cVector3f vPos = ToAbsolute(avPos, vSize);
		if(aData.mbUseBackgroundGfx) DrawRawGfx(GetGfxElement(aData.mGfxBackground), aData.mGfxBackground, vPos, vSize, aData.mColorBase);
		float fFill = cMath::Clamp(afFillAmount, 0.0f, 1.0f);
		cVector3f vFillPos(vPos.x + aData.mvPadding.x, vPos.y + aData.mvPadding.y, vPos.z + 0.01f);
		cVector2f vFillSize(vSize.x - aData.mvPadding.x * 2, vSize.y - aData.mvPadding.y * 2);
		if(aData.mOrientation == eImGuiGaugeOrientation_Hori) vFillSize.x *= fFill;
		else { vFillPos.y += vFillSize.y * (1 - fFill); vFillSize.y *= fFill; }
		DrawRawGfx(GetGfxElement(aData.mGfxFill), aData.mGfxFill, vFillPos, vFillSize, aData.mColorBase);
		if(aData.mbUseFrame) DrawFrame(aData.mGfxFrame, vPos - GetCurrentGroupPos(), vSize, aData.mColorBase);
	}

}
