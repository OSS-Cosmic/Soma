#include "LuxStateMachine.h"
#include "LuxEntityScript.h"

#include "LuxEntity.h"
#include "LuxArea.h"
#include "LuxMap.h"
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"

#include <cstdio>
#include <string_view>

namespace hpl3script {
void *NewEntityMessageData(const cLuxEntityMessage &aMessage);
void ReleaseEntityMessageData(void *apData);
}

//-----------------------------------------------------------------------

cLuxEntityScript::cLuxEntityScript(iLuxEntity *apEntity) : mpEntity(apEntity)
{
	mbHasUpdate = mbHasPostUpdate = mbHasVariableUpdate = mbHasAutoSleepCheck = mbHasAttachmentUpdate = false;
	mbAutoSleep = false;
	mbSleeping = false;
	mfVariableUpdateRate = 0;
	mfVariableUpdateCount = 0;
	mbCheckCollision = false;
	mbCheckCenterInside = false;
	mbCheckDynamic = true;
	mbCheckStatic = false;
	mbCheckCharacters = true;
	mfTimeSinceCheck = 0;
	mbInteractedWith = false;
}

cLuxEntityScript::~cLuxEntityScript()
{
	mObject.Unload();
}

//-----------------------------------------------------------------------

bool cLuxEntityScript::Load(const tString& asFile, const tString& asClass, const tString& asBaseType)
{
	mpQueryLifetime = std::make_shared<int>(0);
	if(mObject.Load(mpEntity->GetName(), asFile, asClass, asBaseType, mpEntity, true)==false)
		return false;

	mbHasUpdate = mObject.HasMethod("void OnUpdate(float)");
	mbHasPostUpdate = mObject.HasMethod("void OnPostUpdate(float)");
	mbHasVariableUpdate = mObject.HasMethod("void OnVariableUpdate(float)");
	mbHasAutoSleepCheck = mObject.HasMethod("bool OnUpdateAutoSleep()");
	mbHasAttachmentUpdate = mObject.HasMethod("void OnAttachmentUpdate(const cMatrixf&in)");
	return true;
}

//-----------------------------------------------------------------------

void cLuxEntityScript::SetupAfterLoad(cWorld *apWorld, cResourceVarsObject *apVars, cResourceVarsObject *apInstanceVars, bool abInstanceVarsArg)
{
	if(abInstanceVarsArg)
	{
		cLuxScriptObject::cArg vArgs[3] = { cLuxScriptObject::cArg::O(apWorld), cLuxScriptObject::cArg::O(apVars), cLuxScriptObject::cArg::O(apInstanceVars) };
		mObject.CallArgs("void SetupAfterLoad(cWorld@, cResourceVarsObject@, cResourceVarsObject@)", vArgs, 3);
	}
	else
	{
		cLuxScriptObject::cArg vArgs[2] = { cLuxScriptObject::cArg::O(apWorld), cLuxScriptObject::cArg::O(apVars) };
		mObject.CallArgs("void SetupAfterLoad(cWorld@, cResourceVarsObject@)", vArgs, 2);
	}
}

void cLuxEntityScript::AfterWorldLoad()			{ mObject.CallVoid("void OnAfterWorldLoad()"); }
void cLuxEntityScript::BeforeEntityDestruction()	{ mObject.CallVoid("void BeforeEntityDestruction()"); }
void cLuxEntityScript::ResetProperties()			{ mObject.CallVoid("void ResetProperties()"); }

//-----------------------------------------------------------------------

void cLuxEntityScript::Update(float afTimeStep)
{
	UpdateTimers(afTimeStep);

	if(mbCheckCollision) UpdateCheckCollision(afTimeStep);

	if(mbHasVariableUpdate)
	{
		mfVariableUpdateCount += afTimeStep;
		if(mfVariableUpdateCount >= mfVariableUpdateRate)
		{
			cLuxScriptObject::cArg vArg[1] = { cLuxScriptObject::cArg::F(mfVariableUpdateCount) };
			mObject.CallArgs("void OnVariableUpdate(float)", vArg, 1);
			mfVariableUpdateCount = 0;
		}
	}

	if(mbHasUpdate==false) return;
	if(mbAutoSleep && mbSleeping) return;

	cLuxScriptObject::cArg vArg[1] = { cLuxScriptObject::cArg::F(afTimeStep) };
	mObject.CallArgs("void OnUpdate(float)", vArg, 1);

	// Script decides when it may sleep; WakeUp() resumes updates.
	if(mbAutoSleep && mbHasAutoSleepCheck)
	{
		bool bSleep = false;
		if(mObject.CallArgs("bool OnUpdateAutoSleep()", NULL, 0, &bSleep) && bSleep)
			mbSleeping = true;
	}
}

void cLuxEntityScript::PostUpdate(float afTimeStep)
{
	if(mbHasPostUpdate==false) return;
	if(mbAutoSleep && mbSleeping) return;
	cLuxScriptObject::cArg vArg[1] = { cLuxScriptObject::cArg::F(afTimeStep) };
	mObject.CallArgs("void OnPostUpdate(float)", vArg, 1);
}

//-----------------------------------------------------------------------

void cLuxEntityScript::OnSetActive(bool abX)
{
	cLuxScriptObject::cArg vArg[1] = { cLuxScriptObject::cArg::B(abX) };
	mObject.CallArgs("void OnSetActive(bool)", vArg, 1);
}

void cLuxEntityScript::OnConnectionStateChange(iLuxEntity *apEntity, int alState)
{
	cLuxScriptObject::cArg vArgs[2] = { cLuxScriptObject::cArg::O(apEntity), cLuxScriptObject::cArg::I(alState) };
	mObject.CallArgs("void OnConnectionStateChange(iLuxEntity@, int)", vArgs, 2);
}

void cLuxEntityScript::OnAttachmentUpdate(const cMatrixf& a_mtxTransformAdd)
{
	if(mbHasAttachmentUpdate==false) return;
	// Script matrices have their own layout.
	const hpl::script::ScriptMatrix mtxArg(a_mtxTransformAdd);
	cLuxScriptObject::cArg vArg[1] = { cLuxScriptObject::cArg::O(&mtxArg) };
	mObject.CallArgs("void OnAttachmentUpdate(const cMatrixf&in)", vArg, 1);
}

bool cLuxEntityScript::CanInteract(int alType, iPhysicsBody *apBody, bool abDefault)
{
	bool bRet = abDefault;
	cLuxScriptObject::cArg vArgs[2] = { cLuxScriptObject::cArg::I(alType), cLuxScriptObject::cArg::O(apBody) };
	bool bCalled = mObject.CallArgs("bool CanInteract(int, iPhysicsBody@)", vArgs, 2, &bRet); // KEYPAD_DEBUG
	// if(apBody && apBody->GetName().find("keypad")!=tString::npos) Log("KEYPAD CanInteract body '%s' called=%d ret=%d\n", apBody->GetName().c_str(), bCalled, bRet); // KEYPAD_DEBUG
	if(bCalled==false) return abDefault;
	return bRet;
}

bool cLuxEntityScript::OnInteract(int alType, iPhysicsBody *apBody, const cVector3f& avPos, const tString& asData, bool abDefault)
{
	bool bRet = abDefault;
	cLuxScriptObject::cArg vArgs[4] = { cLuxScriptObject::cArg::I(alType), cLuxScriptObject::cArg::O(apBody),
										cLuxScriptObject::cArg::O(&avPos), cLuxScriptObject::cArg::O(&asData) };
	bool bCalled = mObject.CallArgs("bool OnInteract(int, iPhysicsBody@, const cVector3f&in, const tString&in)", vArgs, 4, &bRet); // KEYPAD_DEBUG
	// if(apBody && apBody->GetName().find("keypad")!=tString::npos) Log("KEYPAD OnInteract body '%s' called=%d ret=%d\n", apBody->GetName().c_str(), bCalled, bRet); // KEYPAD_DEBUG
	if(bCalled==false)
		return abDefault;
	return bRet;
}

int cLuxEntityScript::GetInteractIconId(int alType, iPhysicsBody *apBody, int alDefault)
{
	int lRet = alDefault;
	cLuxScriptObject::cArg vArgs[2] = { cLuxScriptObject::cArg::I(alType), cLuxScriptObject::cArg::O(apBody) };
	if(mObject.CallArgs("int GetInteractIconId(int, iPhysicsBody@)", vArgs, 2, NULL, &lRet)==false) return alDefault;
	return lRet;
}

//-----------------------------------------------------------------------

void cLuxEntityScript::OnRecieveMessage(const cLuxEntityMessage& aMessage)
{
	// The handle argument takes its own reference; ours is dropped after the call.
	void *pData = hpl3script::NewEntityMessageData(aMessage);
	cLuxScriptObject::cArg vArgs[2] = { cLuxScriptObject::cArg::I(aMessage.mlId), cLuxScriptObject::cArg::O(pData) };
	mObject.CallArgs("void OnRecieveMessage(int, cLuxEntityMessageData@)", vArgs, 2);
	for (auto *c : mpEntity->GetComponents())
		if (auto *machine = dynamic_cast<cLuxStateMachine*>(c)) machine->Message(aMessage.mlId, pData);
	hpl3script::ReleaseEntityMessageData(pData);
}

//-----------------------------------------------------------------------

void cLuxEntityScript::SetupCheckCollision(bool abCenterInside, bool abDynamic, bool abStatic, bool abCharacters)
{
	mbCheckCenterInside = abCenterInside;
	mbCheckDynamic = abDynamic;
	mbCheckStatic = abStatic;
	mbCheckCharacters = abCharacters;
}

void cLuxEntityScript::UpdateCheckCollision(float afTimeStep)
{
	mfTimeSinceCheck += afTimeStep;
	if(mpEntity->GetEntityType() != eLuxEntityType_Area) return;
	iLuxArea *pArea = static_cast<iLuxArea*>(mpEntity);
	iPhysicsBody *pAreaBody = pArea->GetBody();
	if(pAreaBody==NULL) return;

	bool bCheck = true;
	cLuxScriptObject::cArg vStart[2] = { cLuxScriptObject::cArg::F(afTimeStep), cLuxScriptObject::cArg::F(mfTimeSinceCheck) };
	if(mObject.CallArgs("bool OnStartCheckCollision(float, float)", vStart, 2, &bCheck) && bCheck==false)
		return;
	mfTimeSinceCheck = 0;

	std::vector<iPhysicsBody*> vBodies;
	mpEntity->GetMap()->GetPhysicsWorld()->GetBodiesInBV(pAreaBody->GetBoundingVolume(), &vBodies);

	cMatrixf mtxInvArea = cMath::MatrixInverse(pAreaBody->GetWorldMatrix());
	cVector3f vHalfSize = pAreaBody->GetShape() ? pAreaBody->GetShape()->GetSize()*0.5f : cVector3f(0);

	for(size_t i=0; i<vBodies.size(); ++i)
	{
		iPhysicsBody *pBody = vBodies[i];
		if(pBody==pAreaBody || pBody->IsActive()==false) continue;

		const bool bChar = pBody->IsCharacter();
		const bool bStatic = pBody->GetMass()==0 && !bChar;
		if(bChar && !mbCheckCharacters) continue;
		if(bStatic && !mbCheckStatic) continue;
		if(!bChar && !bStatic && !mbCheckDynamic) continue;

		if(mbCheckCenterInside)
		{
			cVector3f vLocal = cMath::MatrixMul(mtxInvArea, pBody->GetWorldPosition());
			if(cMath::Abs(vLocal.x)>vHalfSize.x || cMath::Abs(vLocal.y)>vHalfSize.y || cMath::Abs(vLocal.z)>vHalfSize.z)
				continue;
		}

		iLuxEntity *pEntity = static_cast<iLuxEntity*>(pBody->GetUserData());
		cLuxScriptObject::cArg vArgs[2] = { cLuxScriptObject::cArg::O(pBody), cLuxScriptObject::cArg::O(pEntity) };
		bool bContinue = true;
		if(mObject.CallArgs("bool OnCheckCollision(iPhysicsBody@, iLuxEntity@)", vArgs, 2, &bContinue) && bContinue==false)
			break;
	}

	cLuxScriptObject::cArg vEnd[1] = { cLuxScriptObject::cArg::F(afTimeStep) };
	mObject.CallArgs("void OnEndCheckCollision(float)", vEnd, 1);
}

//-----------------------------------------------------------------------

tString cLuxEntityScript::NumericTimerId(uint64_t alId)
{
	char sBuf[32];
	snprintf(sBuf, sizeof(sBuf), "#%llu", (unsigned long long)alId);
	return sBuf;
}

void cLuxEntityScript::TimerAdd(const tString& asId, bool abNumeric, uint64_t alId, float afTime, const tString& asFunc, bool abCreateIfExist, bool abRepeat)
{
	std::map<tString, cTimer>::iterator it = m_mapTimers.find(asId);
	if(it != m_mapTimers.end() && abCreateIfExist==false) return;
	cTimer& timer = m_mapTimers[asId];
	timer.mfTime = afTime;
	timer.mfLength = afTime;
	timer.msId = asId;
	timer.msFunc = asFunc;
	timer.mbRepeat = abRepeat;
	timer.mbPaused = false;
	timer.mbNumeric = abNumeric;
	timer.mlId = alId;
	mbSleeping = false;
}

void cLuxEntityScript::TimerRemove(const tString& asId)	{ m_mapTimers.erase(asId); }
bool cLuxEntityScript::TimerExists(const tString& asId)
{
	std::map<tString, cTimer>::iterator it = m_mapTimers.find(asId);
	if(it == m_mapTimers.end()) return false;
	// Plain timers are kept after they expire (for TimeHasPassed / GetValue),
	// but scripts see them as gone, as in retail.
	return it->second.mbPaused || it->second.mfTime > 0;
}

float cLuxEntityScript::TimerGetTimeLeft(const tString& asId)
{
	std::map<tString, cTimer>::iterator it = m_mapTimers.find(asId);
	return it != m_mapTimers.end() ? cMath::Max(it->second.mfTime, 0.0f) : 0.0f;
}

void cLuxEntityScript::TimerSetPaused(const tString& asId, bool abX)
{
	std::map<tString, cTimer>::iterator it = m_mapTimers.find(asId);
	if(it != m_mapTimers.end()) it->second.mbPaused = abX;
}

bool cLuxEntityScript::TimerTimeHasPassed(const tString& asId, bool abNumeric, uint64_t alId, float afLength)
{
	std::map<tString, cTimer>::iterator it = m_mapTimers.find(asId);
	if(it != m_mapTimers.end() && it->second.mfTime > 0) return false;
	TimerAdd(asId, abNumeric, alId, afLength, "", true, false);
	return true;
}

float cLuxEntityScript::TimerGetValue(const tString& asId, float afMin, float afMax)
{
	std::map<tString, cTimer>::iterator it = m_mapTimers.find(asId);
	if(it == m_mapTimers.end() || it->second.mfLength <= 0) return afMax;
	float fT = 1.0f - cMath::Clamp(it->second.mfTime / it->second.mfLength, 0.0f, 1.0f);
	return afMin + (afMax-afMin)*fT;
}

void cLuxEntityScript::UpdateTimers(float afTimeStep)
{
	if(m_mapTimers.empty()) return;

	std::vector<cTimer> vFired;
	for(std::map<tString, cTimer>::iterator it = m_mapTimers.begin(); it != m_mapTimers.end(); )
	{
		cTimer& timer = it->second;
		if(timer.mbPaused || timer.mfTime <= 0){ ++it; continue; }
		timer.mfTime -= afTimeStep;
		if(timer.mfTime > 0){ ++it; continue; }

		if(timer.msFunc != "") vFired.push_back(timer);
		if(timer.mbRepeat)
		{
			timer.mfTime += timer.mfLength;
			++it;
		}
		else if(timer.msFunc != "")
		{
			// Callback timers end; plain ones stay (expired) for TimeHasPassed / GetValue.
			m_mapTimers.erase(it++);
		}
		else ++it;
	}

	// Callbacks after the walk: they may add or remove timers.
	for(size_t i=0; i<vFired.size(); ++i)
	{
		const cTimer& timer = vFired[i];
		if(timer.mbNumeric)
		{
			cLuxScriptObject::cArg vArg[1] = { cLuxScriptObject::cArg::Q(timer.mlId) };
			tString sDecl = "void " + timer.msFunc + "(uint64)";
			mObject.CallArgs(sDecl.c_str(), vArg, 1);
		}
		else
		{
			tString sId = timer.msId; // string timers: callback gets the timer id
			tString sDecl = "void " + timer.msFunc + "(const tString&in)";
			cLuxScriptObject::cArg vArg[1] = { cLuxScriptObject::cArg::O(&sId) };
			mObject.CallArgs(sDecl.c_str(), vArg, 1);
		}
	}
}

//-----------------------------------------------------------------------

const tString& cLuxEntityScript::GetEntityClassName(iLuxEntity *apEntity)
{
	static const tString sEmpty;
	if(apEntity==NULL || apEntity->GetScriptComponent()==NULL) return sEmpty;
	return apEntity->GetScriptComponent()->GetClassName();
}

//-----------------------------------------------------------------------

bool cLuxEntityScript::EntityOnInteract(iLuxEntity *apEntity, int alType, iPhysicsBody *apBody, const cVector3f& avPos, const tString& asData)
{
	if (cLuxEntityScript *pScript = apEntity->GetScriptComponent()) {
		const bool bHadCallback = apEntity->HasPlayerInteractCallback();
		apEntity->RunInteractCallbackFunc();
		return pScript->OnInteract(alType, apBody, avPos, asData, bHadCallback);
	}
	return apEntity->OnInteract(apBody, avPos);
}

// Entity script types expose their script component's state and timers as
// entity methods. Entities without a script class get the inert defaults.
void cLuxEntityScript::Reflect(hpl::IReflection &context)
{
	using S = cLuxEntityScript;
	using E = iLuxEntity;
	for (const char *type : {"iLuxEntity", "cLuxArea", "cLuxProp", "cLuxCritter", "cLuxAgent"}) {
		auto b = context.Existing<E>(type);
		b.Adapter<[](E *e, bool x) { if (S *s = e->GetScriptComponent()) s->SetIsInteractedWith(x); }>("void SetIsInteractedWith(bool abX)");
		b.Adapter<[](E *e) { S *s = e->GetScriptComponent(); return s && s->IsInteractedWith(); }>("bool IsInteractedWith()");
		// Retail iLuxEntity::CanInteract/OnInteract/GetInteractIconId (0xb4da30/0xb4db70/0xb4dfb0).
		b.Adapter<[](E *e, int type, iPhysicsBody *body) {
			if (S *s = e->GetScriptComponent()) return s->CanInteract(type, body, e->HasPlayerInteractCallback());
			return e->CanInteract(body);
		}>("bool CanInteract(int alType, iPhysicsBody@ apBody)");
		b.Adapter<&S::EntityOnInteract>("bool OnInteract(int alType, iPhysicsBody@ apBody, const cVector3f &in avFocusPos, const tString&in asData)");
		b.Adapter<[](E *e, int type, iPhysicsBody *body) {
			S *s = e->GetScriptComponent();
			return s ? s->GetInteractIconId(type, body, -1) : -1;
		}>("int GetInteractIconId(int alType, iPhysicsBody@ apBody)");

		b.Adapter<[](E *e) { if (S *s = e->GetScriptComponent()) s->WakeUp(); }>("void WakeUp()");
		b.Adapter<[](E *e, bool x) { if (S *s = e->GetScriptComponent()) s->SetAutoSleep(x); }>("void SetAutoSleep(bool abX)");
		b.Adapter<[](E *e) { S *s = e->GetScriptComponent(); return s && s->GetAutoSleep(); }>("bool GetAutoSleep()");
		b.Adapter<[](E *e) { S *s = e->GetScriptComponent(); return s && s->IsSleeping(); }>("bool IsSleeping()");
		b.Adapter<[](E *e, float x) { if (S *s = e->GetScriptComponent()) s->SetVariableUpdateRate(x); }>("void SetVariableUpdateRate(float afX)");

		b.Adapter<[](E *e) { if (S *s = e->GetScriptComponent()) s->TimerClearAll(); }>("void Timer_ClearAll()");
		b.Adapter<[](E *e, uint64_t id, float t, const tString &f, bool create, bool repeat) {
			if (S *s = e->GetScriptComponent()) s->TimerAdd(NumericTimerId(id), true, id, t, f, create, repeat);
		}>("void Timer_Add(uint64 alID, float afTime, const tString&in asFunc=\"\", bool abCreateIfExist=true, bool abRepeat=false)");
		b.Adapter<[](E *e, uint64_t id) { if (S *s = e->GetScriptComponent()) s->TimerRemove(NumericTimerId(id)); }>("void Timer_Remove(uint64 alID)");
		b.Adapter<[](E *e, uint64_t id) { S *s = e->GetScriptComponent(); return s && s->TimerExists(NumericTimerId(id)); }>("bool Timer_Exists(uint64 alID)");
		b.Adapter<[](E *e, uint64_t id) { S *s = e->GetScriptComponent(); return s ? s->TimerGetTimeLeft(NumericTimerId(id)) : 0.0f; }>("float Timer_GetTimeLeft(uint64 alID)");
		b.Adapter<[](E *e, uint64_t id, bool x) { if (S *s = e->GetScriptComponent()) s->TimerSetPaused(NumericTimerId(id), x); }>("void Timer_SetPaused(uint64 alID, bool abX)");
		b.Adapter<[](E *e, uint64_t id, float l) {
			S *s = e->GetScriptComponent();
			return !s || s->TimerTimeHasPassed(NumericTimerId(id), true, id, l);
		}>("bool Timer_TimeHasPassed(uint64 alID, float afLength)");
		b.Adapter<[](E *e, uint64_t id, float a, float c, int, bool) {
			S *s = e->GetScriptComponent();
			return s ? s->TimerGetValue(NumericTimerId(id), a, c) : c;
		}>("float Timer_GetValue(uint64 alID, float afMin=0, float afMax=1, eEasing aEasing=eEasing_Linear, bool abAbsValue=false)");
		b.Adapter<[](E *e, const tString &id, float t, const tString &f, bool create, bool repeat) {
			if (S *s = e->GetScriptComponent()) s->TimerAdd(id, false, 0, t, f, create, repeat);
		}>("void Timer_Add(const tString&in asID, float afTime, const tString&in asFunc=\"\", bool abCreateIfExist=true, bool abRepeat=false)");
		b.Adapter<[](E *e, const tString &id) { if (S *s = e->GetScriptComponent()) s->TimerRemove(id); }>("void Timer_Remove(const tString&in asID)");
		b.Adapter<[](E *e, const tString &id) { S *s = e->GetScriptComponent(); return s && s->TimerExists(id); }>("bool Timer_Exists(const tString&in asID)");
		b.Adapter<[](E *e, const tString &id) { S *s = e->GetScriptComponent(); return s ? s->TimerGetTimeLeft(id) : 0.0f; }>("float Timer_GetTimeLeft(const tString&in asID)");
		b.Adapter<[](E *e, const tString &id, bool x) { if (S *s = e->GetScriptComponent()) s->TimerSetPaused(id, x); }>("void Timer_SetPaused(const tString&in asID, bool abX)");
		b.Adapter<[](E *e, const tString &id, float l) {
			S *s = e->GetScriptComponent();
			return !s || s->TimerTimeHasPassed(id, false, 0, l);
		}>("bool Timer_TimeHasPassed(const tString&in asID, float afLength)");
		b.Adapter<[](E *e, const tString &id, float a, float c, int, bool) {
			S *s = e->GetScriptComponent();
			return s ? s->TimerGetValue(id, a, c) : c;
		}>("float Timer_GetValue(const tString&in asID, float afMin=0, float afMax=1, eEasing aEasing=eEasing_Linear, bool abAbsValue=false)");

		if (std::string_view(type) == "cLuxArea") {
			b.Adapter<[](E *e, bool x) { if (S *s = e->GetScriptComponent()) s->SetCheckCollision(x); }>("void SetCheckCollision(bool abX)");
			b.Adapter<[](E *e) { S *s = e->GetScriptComponent(); return s && s->GetCheckCollision(); }>("bool GetCheckCollision()");
			b.Adapter<[](E *e, bool center, bool dyn, bool stat, bool chars) {
				if (S *s = e->GetScriptComponent()) s->SetupCheckCollision(center, dyn, stat, chars);
			}>("void SetupCheckCollision(bool abCheckIfCenterInSide, bool abCheckDynamic, bool abCheckStatic, bool abCheckCharacters)");
		}
	}
}
