#include "LuxProp_Script.h"
#include "LuxMapHelper.h"
#include "LuxPlayer.h"
#include "impl/Reflection.h"
#include "impl/ScriptBind.h"
#include "scene/Camera.h"
#include "math/Frustum.h"
#include "LuxComponentMath.h"

#include "LuxEntityScript.h"
#include "LuxMap.h"
#include "Hpl3ScriptHelpers.h"

//////////////////////////////////////////////////////////////////////////
// LOADER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxPropLoader_Script::cLuxPropLoader_Script(const tString& asName, const tString& asScriptFile, const tString& asScriptClass,
											 const tString& asBaseType, bool abForceFullGameSave)
	: iLuxPropLoader(asName), msScriptFile(asScriptFile), msScriptClass(asScriptClass), msBaseType(asBaseType)
{
	mbForceFullGameSave = abForceFullGameSave;
}

//-----------------------------------------------------------------------

iLuxProp *cLuxPropLoader_Script::CreateProp(const tString& asName, int alID, cLuxMap *apMap)
{
	return hplNew(cLuxProp_Script, (asName, alID, apMap));
}

//-----------------------------------------------------------------------

void cLuxPropLoader_Script::LoadVariables(iLuxProp *apProp, tinyxml2::XMLElement *apRootElem)
{
	// Script class: the .ent's CustomScriptFile / CustomScriptClass, else the type's.
	tString sFile = GetVarString("CustomScriptFile", "");
	tString sClass = GetVarString("CustomScriptClass", "");
	if(sFile == "" || sClass == ""){ sFile = msScriptFile; sClass = msScriptClass; }
	if(sFile == "" || sClass == "") return;

	cLuxEntityScript *pScript = hplNew(cLuxEntityScript, (apProp));
	apProp->SetScriptComponent(pScript);
	if(pScript->Load(sFile, sClass, msBaseType)==false)
		apProp->SetScriptComponent(NULL);
}

//-----------------------------------------------------------------------

void cLuxPropLoader_Script::LoadInstanceVariables(iLuxProp *apProp, cResourceVarsObject *apInstanceVars)
{
}

//-----------------------------------------------------------------------

void cLuxPropLoader_Script::AfterLoad(tinyxml2::XMLElement *apRootElem, const cMatrixf &a_mtxTransform,cWorld *apWorld, cResourceVarsObject *apInstanceVars)
{
	cLuxMap *pMap = Interface<cLuxBase>::Get()->mpCurrentMapLoading;
	if(pMap) pMap->ResetLatestEntity();

	iLuxPropLoader::AfterLoad(apRootElem, a_mtxTransform, apWorld, apInstanceVars);

	iLuxEntity *pEntity = pMap ? pMap->GetLatestEntity() : NULL;
	cLuxProp_Script *pAgent = msBaseType == "cLuxAgent" ? dynamic_cast<cLuxProp_Script*>(pEntity) : NULL;
	if(pAgent && pAgent->mpMeshEntity)
	{
		// cLuxAgent: character body from the .ent vars, then the script's
		// SetupCharBody() configures it before SetupAfterLoad (retail order).
		cVector3f vSize = GetVarVector3f("CharBodySize", cVector3f(0.5f, 1.8f, 0.5f));
		iCharacterBody *pBody = apWorld->GetPhysicsWorld()->CreateCharacterBody(pAgent->GetName(), vSize);
		pBody->SetFeetPosition(a_mtxTransform.GetTranslation());
		// Retail: the body faces along the placed entity's +Z axis.
		pBody->SetYaw(cMath::GetAngleFromPoints3D(0,
			cMath::MatrixMul(a_mtxTransform.GetRotation(), cVector3f(0, 0, 1))).y);
		pBody->SetUserData(pAgent);
		pBody->SetCollideFlags(pMap->GetCollideFlag("+agent"));
		pBody->SetActive(false);
		pAgent->mpAgentCharBody = pBody;
		pAgent->mvMeshPositionOffset = GetVarVector3f("MeshPositionOffset", 0);
		pAgent->mvMeshRotationOffset = GetVarVector3f("MeshRotationOffset", 0);
		pAgent->mvMeshScaleOffset = GetVarVector3f("MeshScaleOffset", 1);
		pAgent->msCharBodyPosBone = GetVarString("CharBodyPosBone", "");
		pAgent->mbCharBodyBoneIsFeet = GetVarBool("CharBodyBoneIsFeet", false);
		pAgent->mfCharBodyBoneYOffset = GetVarFloat("CharBodyBoneYOffset", 0);
		if(apInstanceVars)
		{
			pAgent->mbStaticCollider = apInstanceVars->GetVarBool("StaticCollider", true);
			pAgent->SetSensesActive(apInstanceVars->GetVarBool("SensesActive", true));
		}
		if(pAgent->GetScriptComponent())
			pAgent->GetScriptComponent()->GetObject()->CallVoid("void SetupCharBody()");
	}

	// Script setup once the prop is in the map: entity vars are this loader's (.ent
	// UserDefinedVariables), instance vars the map's per-instance values.
	if(pEntity && pEntity->GetScriptComponent())
	{
		cResourceVarsObject emptyVars;
		pEntity->GetScriptComponent()->SetupAfterLoad(apWorld, this, apInstanceVars ? apInstanceVars : &emptyVars, true);
	}

	// Only the humanoid NPCs have the StaticCollider setting: most of them are posed
	// set pieces that must not move until told to. Every other agent is always driven
	// by its body.
	if(pAgent && (apInstanceVars==NULL || apInstanceVars->GetVarString("StaticCollider", "")==""))
		pAgent->EnableNavigation();
}

//////////////////////////////////////////////////////////////////////////
// PROP
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxProp_Script::cLuxProp_Script(const tString &asName, int alID, cLuxMap *apMap) : iLuxProp(asName, alID, apMap, eLuxPropType_Script)
{
}

cLuxProp_Script::~cLuxProp_Script()
{
}

//-----------------------------------------------------------------------

bool cLuxProp_Script::CanInteract(iPhysicsBody *apBody)
{
	bool bDefault = msInteractCallback != "";
	return mpScriptComponent ? mpScriptComponent->CanInteract(0, apBody, bDefault) : bDefault;
}

bool cLuxProp_Script::OnInteract(iPhysicsBody *apBody, const cVector3f &avPos)
{
	bool bDefault = msInteractCallback != "";
	return mpScriptComponent ? mpScriptComponent->OnInteract(0, apBody, avPos, "", bDefault) : bDefault;
}

eLuxFocusCrosshair cLuxProp_Script::GetFocusCrosshair(iPhysicsBody *apBody, const cVector3f &avPos)
{
	return CanInteract(apBody) ? eLuxFocusCrosshair_Grab : eLuxFocusCrosshair_Default;
}

//-----------------------------------------------------------------------

void cLuxProp_Script::OnSetupAfterLoad(cWorld *apWorld) {}
void cLuxProp_Script::OnConnectionStateChange(iLuxEntity *apEntity, int alState) {} // component gets it from iLuxEntity

void cLuxProp_Script::OnResetProperties()
{
	if(mpScriptComponent) mpScriptComponent->ResetProperties();
}

void cLuxProp_Script::BeforePropDestruction()
{
	if(mpAgentCharBody && mpMap && mpMap->GetWorld())
		mpMap->GetWorld()->GetPhysicsWorld()->DestroyCharacterBody(mpAgentCharBody);
	mpAgentCharBody = NULL;
}

void cLuxProp_Script::OnHealthChange()
{
	if(mpScriptComponent) mpScriptComponent->GetObject()->CallVoid("void OnHealthChange()");
}

void cLuxProp_Script::OnStartMove()
{
	if(mpScriptComponent) mpScriptComponent->GetObject()->CallVoid("void OnStartMove()");
}

//////////////////////////////////////////////////////////////////////////
// SAVE DATA STUFF
//////////////////////////////////////////////////////////////////////////

kBeginSerialize(cLuxProp_Script_SaveData, iLuxProp_SaveData)
kEndSerialize()

iLuxEntity_SaveData* cLuxProp_Script::CreateSaveData()
{
	return hplNew(cLuxProp_Script_SaveData, ());
}

void cLuxProp_Script::SaveToSaveData(iLuxEntity_SaveData* apSaveData)	{ super_class::SaveToSaveData(apSaveData); }
void cLuxProp_Script::LoadFromSaveData(iLuxEntity_SaveData* apSaveData)	{ super_class::LoadFromSaveData(apSaveData); }
void cLuxProp_Script::SetupSaveData(iLuxEntity_SaveData *apSaveData)		{ super_class::SetupSaveData(apSaveData); }

cVector3f cLuxProp_Script::EyePosition() {
  if (!mpAgentCharBody)
    return 0;
  return mpAgentCharBody->GetFeetPosition() +
         cVector3f(0, mfEye * mpAgentCharBody->GetSize().y, 0);
}

const cVector3f &cLuxProp_Script::PlayerPosition() {
  static const cVector3f zero(0);
  auto *body = Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody();
  return body ? body->GetPosition() : zero;
}

cVector3f cLuxProp_Script::PlayerFeet() {
  auto *body = Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody();
  return body ? body->GetFeetPosition() : cVector3f(0);
}

float cLuxProp_Script::PlayerDistance(bool planar) {
  if (!mpAgentCharBody || !Interface<cLuxBase>::Get()->mpPlayer->GetCharacterBody())
    return 1e6f;
  auto diff = PlayerPosition() - mpAgentCharBody->GetPosition();
  if (planar)
    diff.y = 0;
  return diff.Length();
}

static bool InCone(cVector3f dir, float angle, cVector3f forward) {
  if (dir.Length() < 1e-5f)
    return true;
  dir.Normalize();
  forward.Normalize();
  return cMath::Vector3Dot(dir, forward) >=
         std::cos(std::clamp(angle * .5f, 0.f, 3.14159265f));
}

bool cLuxProp_Script::InView(const cVector3f &point, float angle,
                             const cVector3f &forward) {
  return InCone(point - EyePosition(), angle, forward);
}

bool cLuxProp_Script::InPlayerView() {
  auto *camera = Interface<cLuxBase>::Get()->mpPlayer->GetCamera();
  return camera && camera->GetFrustum()->CollidePoint(EyePosition());
}

bool cLuxProp_Script::HasSight(float angle, const cVector3f &forward,
                               bool checkFov) {
  auto *camera = Interface<cLuxBase>::Get()->mpPlayer->GetCamera();
  if (!camera || !mpAgentCharBody)
    return false;
  const auto target = camera->GetPosition();
  return (!checkFov || InView(target, angle, forward)) &&
         Interface<cLuxBase>::Get()->mpMapHelper->CheckLineOfSight(EyePosition(), target, false);
}

bool cLuxProp_Script::HasPlayerSight() {
  if (!mpAgentCharBody)
    return false;
  // Static colliders never run the character body's movement matrix update.
  const auto rotation = cMath::MatrixRotate(
      cVector3f(mpAgentCharBody->GetPitch(), mpAgentCharBody->GetYaw(), 0),
      eEulerRotationOrder_XYZ);
  return HasSight(mfViewAngle * mfViewMul,
                  cMath::MatrixMul3x3(rotation, cVector3f(0, 0, -1)), true);
}

void cLuxProp_Script::EnableNavigation() {
  if (!mpAgentCharBody || mpAgentCharBody->GetEntity() || !mpMeshEntity) return;
  // Scripted appearances remain stationary until the first movement request.
  // Retail cLuxAgentLoader::AfterLoad: rotate * scale, then the translation.
  const cVector3f &load = GetOnLoadScale();
  float euler[3], position[3];
  luxcomponent::AgentMeshEuler(mvMeshRotationOffset.v, euler);
  luxcomponent::AgentMeshTranslation(mvMeshPositionOffset.v, load.v,
                                     mpAgentCharBody->GetSize().y, position);
  auto offset = cMath::MatrixMul(
      cMath::MatrixRotate(cVector3f(euler[0], euler[1], euler[2]), eEulerRotationOrder_XYZ),
      cMath::MatrixScale(mvMeshScaleOffset * load * GetMeshScaleMul()));
  offset.SetTranslation(cVector3f(position[0], position[1], position[2]));
  m_mtxBaseEntityOffset = offset;
  mpAgentCharBody->SetEntityOffset(offset);
  mpAgentCharBody->SetEntity(mpMeshEntity);
  mpAgentCharBody->SetActive(IsActive());
  mbStaticCollider = false;
}

// While a global space animation plays, the animation places the mesh: the body
// lets go of it and stays out of the physics. Retail re-attaches it afterwards in
// any case; here only an agent that was navigating had it attached.
void cLuxProp_Script::SetGlobalSpaceAnimationActive(bool active) {
  if (!mpAgentCharBody) return;
  if (active) {
    BroadcastMessage(cLuxEntityMessage(eLuxEntityMessage_StopTurning, 1));
    mpAgentCharBody->SetEntity(NULL);
    mpAgentCharBody->SetYaw(0);
    mpAgentCharBody->SetPitch(0);
    mpAgentCharBody->SetRoll(0);
    mpAgentCharBody->SetTestCollision(false);
    mpAgentCharBody->SetGravityActive(false);
  } else {
    if (!mbStaticCollider && mpMeshEntity) mpAgentCharBody->SetEntity(mpMeshEntity);
    mpAgentCharBody->SetTestCollision(!mbStaticCollider);
    mpAgentCharBody->SetGravityActive(!mbStaticCollider);
  }
}

// Retail cLuxAgent::OnUpdate: the body follows CharBodyPosBone during a global space animation.
void cLuxProp_Script::UpdateGlobalSpaceBody() {
  if (!GetGlobalSpaceAnimationActive() || !mpMeshEntity || msCharBodyPosBone.empty()) return;
  cBoneState *pBone = mpMeshEntity->GetBoneStateFromName(msCharBodyPosBone);
  if (!pBone) return;
  const float fScaleY = (GetOnLoadScale() * GetMeshScaleMul()).y;
  const cVector3f vPos = pBone->GetWorldPosition() + cVector3f(0, mfCharBodyBoneYOffset * fScaleY, 0);
  if (mbCharBodyBoneIsFeet) mpAgentCharBody->SetFeetPosition(vPos);
  else mpAgentCharBody->SetPosition(vPos);
}

void cLuxProp_Script::ImplementedOnSetActive(bool active) {
  if (mpAgentCharBody && mpAgentCharBody->GetEntity())
    mpAgentCharBody->SetActive(active);
}

void cLuxProp_Script::ResetDetection() {
  mbSeen = mbDetected = false;
  mfDetectionTime = 0;
}

void cLuxProp_Script::Detect(bool detected) {
  if (detected)
    mvLastSeen = PlayerFeet();
  if (detected == mbDetected)
    return;
  mbDetected = detected;
  if (mpScriptComponent)
    mpScriptComponent->OnRecieveMessage(
        detected ? eLuxEntityMessage_PlayerDetected
                 : eLuxEntityMessage_PlayerUndetected);
}

void cLuxProp_Script::UpdateCheckForDoors(float dt) {
  if (!mbCheckForDoors || (mfCheckForDoorsCount -= dt) > 0) return;
  mfCheckForDoorsCount = 0.1f;

  const cVector3f size = mpAgentCharBody->GetSize(), pos = mpAgentCharBody->GetPosition();
  const cVector3f forward = cMath::MatrixMul3x3(cMath::MatrixRotateY(mpAgentCharBody->GetYaw()), cVector3f(0, 0, -1));
  cBoundingVolume box;
  box.SetSize(cVector3f(mfMaxCheckDoorDistance * 1.2f, size.y, mfMaxCheckDoorDistance * 1.2f));
  box.SetPosition(pos + forward * (mfMaxCheckDoorDistance * 0.5f + size.x * 0.5f));
  std::vector<iPhysicsBody *> bodies;
  mpMap->GetPhysicsWorld()->GetBodiesInBV(&box, &bodies);

  float closest = mfMaxCheckDoorDistance;
  iLuxProp *door = nullptr;
  for (iPhysicsBody *body : bodies) {
    if (!body->IsActive() || !body->GetCollide() || body->IsCharacter()) continue;
    auto *prop = dynamic_cast<iLuxProp *>(static_cast<iLuxEntity *>(body->GetUserData()));
    if (!prop || prop == this || !prop->GetIsDoor() || !prop->GetIsClosedDoor()) continue;
    cVector3f delta = body->GetWorldPosition() - pos;
    delta.y = 0;
    const float distance = delta.Length() - size.x * 0.5f;
    if (distance < closest) {
      closest = distance;
      door = prop;
    }
  }
  if (!door) return;
  cLuxEntityMessage message(eLuxEntityMessage_NearDoor);
  message.mID = (uint64_t)door->GetID();
  BroadcastMessage(message);
}

void cLuxProp_Script::UpdateGroundAlign(float dt) {
  if (!mbAlignWithGround || !mpAgentCharBody->GetEntity() || !mpAgentCharBody->IsOnGround()) return;
  if ((mfAlignCount -= dt) > 0) return;
  mfAlignCount = 0.02f;

  const cVector3f forward = cMath::MatrixMul3x3(cMath::MatrixRotateY(mpAgentCharBody->GetYaw()), cVector3f(0, 0, -1));
  const cVector3f feet = mpAgentCharBody->GetFeetPosition() + forward * (mpAgentCharBody->GetSize().x * mfAlignRayStart);
  float distance = 0;
  cVector3f normal;
  iPhysicsBody *ground = nullptr;
  if (!Interface<cLuxBase>::Get()->mpMapHelper->GetClosestCharCollider(feet + cVector3f(0, 0.05f, 0), cVector3f(0, -1, 0),
                                                                        mfAlignMaxRayDistance, &distance, &normal, &ground))
    return;
  mvAlignGaps.push_back(distance - 0.05f);
  if (mvAlignGaps.size() > 3) mvAlignGaps.pop_front();
  float gap = 0;
  for (float x : mvAlignGaps) gap += x / mvAlignGaps.size();

  mvGroundAlignPosition = feet - cVector3f(0, gap, 0);
  cMatrixf offset = m_mtxBaseEntityOffset;
  offset.SetTranslation(offset.GetTranslation() - cVector3f(0, gap, 0));
  mpAgentCharBody->SetEntityOffset(offset);
}

void cLuxProp_Script::UpdateAutoDisable(float dt) {
  if (!mbAutoDisable || (mfAutoDisableCount -= dt) > 0) return;
  mfAutoDisableCount = 0.3f;
  if (PlayerDistance(false) < mfAutoDisableMinDistance) return;
  if (InPlayerView() && HasSight(0, 0, false)) {
    mfOutOfSightTime = 0;
    return;
  }
  mfOutOfSightTime += 0.3f;
  if (mfOutOfSightTime <= 3.0f) return;

  mbAutoDisable = false;
  mfOutOfSightTime = 0;
  if (msAutoDisableCallback != "") mpMap->RunTimer(msAutoDisableCallback, msName);
  SetActive(false);
}

void cLuxProp_Script::UpdatePropSpecific(float dt) {
  if (!mpAgentCharBody)
    return;
  UpdateGlobalSpaceBody();
  UpdateCheckForDoors(dt);
  UpdateGroundAlign(dt);
  UpdateAutoDisable(dt);
  if (!IsActive() || !mbUpdateDetection)
    return;
  if (!mbSensesActive || Interface<cLuxBase>::Get()->mpPlayer->IsDead()) {
    ResetDetection();
    return;
  }
  mbSeen = PlayerDistance(false) <= mfSight * mfSightMul && HasPlayerSight();
  mfDetectionTime = mbSeen ? mfDetectionTime + dt : 0.f;
  Detect(mbSeen && mfDetectionTime >= mfMinDetectionTime);
}

void cLuxProp_Script::ReflectAgent(hpl::IReflection &context) {
  using A = cLuxProp_Script;
  auto b = context.Class<A>("cLuxAgent");
  b.Method<&A::PlayerPosition>("const cVector3f& GetPlayerPos()");
  b.Adapter<[](A *a, const cVector3f &size, const cVector3f &offset, const cVector2f &damage, float force, float maxImpulse, int type,
               float hitSpeed, int strength, bool agents, bool player, bool props, bool) {
    cLuxShapeDamage data;
    data.mfMinDamage = damage.x;
    data.mfMaxDamage = damage.y;
    data.mfForce = force;
    data.mfMaxImpulse = maxImpulse;
    data.mlDamageType = type;
    data.mfHitSpeed = hitSpeed;
    data.mlStrength = strength;
    data.mbCheckAgents = agents;
    data.mbCheckPlayer = player;
    data.mbCheckProps = props;
    data.msSource = a->GetName();
    // Retail uses only the forward part of the offset, and never kills: abLethalForPlayer is ignored.
    Interface<cLuxBase>::Get()->mpMapHelper->BoxDamage(size, a->GetAgentCharBody()->GetPosition(), a->GetAgentCharBody()->GetForward(), offset.z, data);
  }>("void DoDamageBox(const cVector3f&in avSize, const cVector3f&in avLocalOffset, const cVector2f&in avMinMaxDamage, float afForce, float afMaxImpulse, int aDamageType, float afHitSpeed=2, int alStrength=0, bool abCheckAgents=false, bool abCheckPlayer=true, bool abCheckProps=true, bool abLethalForPlayer=true)");
  b.Adapter<[](A *a, const cVector3f &pos) {
    auto *body = a->GetAgentCharBody();
    return body ? (body->GetFeetPosition() - pos).Length() : 1e6f;
  }>("float GetDistanceToPos(const cVector3f&in avPos)");
  b.Method<&A::PlayerFeet>("cVector3f GetPlayerFeetPos()");
  b.Method<&A::EyePosition>("cVector3f GetEyePostion()");
  b.Method<&A::InView>("bool GetPointIsInFOV(const cVector3f&in avPoint, float "
                       "afFOV, const cVector3f &in avForward)");
  b.Method<&A::InPlayerView>("bool GetEntityIsInPlayerFOV()");
  b.Method<&A::HasPlayerSight>("bool GetPlayerIsInLineOfSight()");
  b.Method<&A::HasSight>("bool GetPlayerIsInLineOfSight(float afFOV, const "
                         "cVector3f &in avForward, bool abCheckFOV)");
  b.Method<&A::ResetDetection>("void ResetPlayerDetectionState()");
  b.Adapter<[](A *a) { return a->PlayerDistance(false); }>(
      "float GetDistanceToPlayer()");
  b.Adapter<[](A *a) {
    auto *body = a->GetAgentCharBody();
    if (!body)
      return 0.f;
    const auto d = a->PlayerPosition() - body->GetPosition();
    return std::abs(
        luxcomponent::AngleDistance(body->GetYaw(), std::atan2(-d.x, -d.z)));
  }>("float GetAngleToPlayer2D()");
  b.Adapter<[](A *a) { return a->PlayerDistance(true); }>(
      "float GetDistanceToPlayer2D()");
  b.Adapter<[](A *a, float f, const cVector3f &dir) {
    return a->InView(a->PlayerPosition(), f, dir);
  }>("bool GetPlayerIsInFOV(float afFOV, const cVector3f &in avForward)");
  b.Adapter<[](A *a, bool check) {
    return (!check || a->InPlayerView()) && a->HasSight(0, 0, false);
  }>("bool GetEntityIsInPlayerLineOfSight(bool abCheckFOV)");
  b.Adapter<[](A *a) { return a->mbDetected; }>("bool PlayerIsDetected()");
  b.Adapter<[](A *a) { return a->mbSeen; }>("bool PlayerIsSeen()");
  b.Adapter<[](A *a) { return a->mfDetectionTime; }>(
      "float GetPlayerDetectedCount()");
  b.Adapter<[](A *a, float value) { a->mfMinDetectionTime = value; }>(
      "void SetPlayerDetectedMinTime(float afX)");
  b.Adapter<[](A *a, bool value) { a->mbUpdateDetection = value; }>(
      "void SetUpdatePlayerDetection(bool abX)");
  b.Adapter<[](A *a) { return a->mbUpdateDetection; }>(
      "bool SetUpdatePlayerDetection()");
  b.Adapter<[](A *a) { return a->mfSight * a->mfSightMul; }>(
      "float GetCurrentPlayerSightDistance()");
  b.Adapter<[](A *a) { a->Detect(true); }>("void RevealPlayerPos()");
  b.Adapter<[](A *a) -> const cVector3f & { return a->mvLastSeen; }>(
      "const cVector3f& GetLastKnownPlayerPos()");
  b.Adapter<[](A *a) { return (a->PlayerFeet() - a->mvLastSeen).Length(); }>(
      "float GetDistFromLastKnownToActualPlayerPos()");
  b.Adapter<[](A *a, float value) { a->mfViewAngle = value; }>(
      "void SetFOV(float afX)");
  b.Adapter<[](A *a) { return a->mfViewAngle; }>("float GetFOV()");
  b.Adapter<[](A *a, float value) { a->mfViewMul = value; }>(
      "void SetFOVMul(float afX)");
  b.Adapter<[](A *a) { return a->mfViewMul; }>("float GetFOVMul()");
  b.Adapter<[](A *a, float value) { a->mfSight = value; }>(
      "void SetSightRange(float afX)");
  b.Adapter<[](A *a) { return a->mfSight; }>("float GetSightRange()");
  b.Adapter<[](A *a, float value) { a->mfSightMul = value; }>(
      "void SetSightRangeMul(float afX)");
  b.Adapter<[](A *a) { return a->mfSightMul; }>("float GetSightRangeMul()");
  b.Adapter<[](A *a, float value) { a->mfEye = value; }>(
      "void SetRelativeEyeHeight(float afX)");
  b.Adapter<[](A *a) { return a->mfEye; }>("float GetRelativeEyeHeight()");
  b.Method<&A::SetCheckForDoors>("void SetCheckForDoors(bool abX)");
  b.Adapter<[](A *a) { return a->mbCheckForDoors; }>("bool GetCheckForDoors()");
  b.Method<&A::SetCheckForDoorsCount>("void SetCheckForDoorsCount(float afX)");
  b.Method<&A::SetMaxCheckDoorDistance>("void SetMaxCheckDoorDistance(float afX)");
  b.Adapter<[](A *a) { return a->mfMaxCheckDoorDistance; }>("float GetMaxCheckDoorDistance()");
  b.Adapter<[](A *a, bool x) { a->mbAlignWithGround = x; }>("void SetAlignEntityWithGroundRay(bool abX)");
  b.Adapter<[](A *a) { return a->mbAlignWithGround; }>("bool GetAlignEntityWithGroundRay()");
  b.Adapter<[](A *a, float x) { a->mfAlignRayStart = x; }>("void SetAlignEntityWithGroundRelativeRayStart(float afX)");
  b.Adapter<[](A *a) { return a->mfAlignRayStart; }>("float GetAlignEntityWithGroundRelativeRayStart()");
  b.Adapter<[](A *a, float x) { a->mfAlignMaxRayDistance = x; }>("void SetAlignEntityWithGroundMaxRayDistance(float afX)");
  b.Adapter<[](A *a) { return a->mfAlignMaxRayDistance; }>("float GetAlignEntityWithGroundMaxRayDistance()");
  b.Adapter<[](A *a) -> const cVector3f & { return a->mvGroundAlignPosition; }>("const cVector3f& GetGroundAlignPosition()");
  b.Adapter<[](A *a, bool x, float minDistance) {
    a->mbAutoDisable = x;
    a->mfAutoDisableMinDistance = minDistance;
    a->mfAutoDisableCount = a->mfOutOfSightTime = 0;
  }>("void SetAutoDisableWhenOutOfSightActive(bool abX, float afMinDistance)");
  b.Adapter<[](A *a, const tString &x) { a->msAutoDisableCallback = x; }>("void SetAutoDisableCallback(const tString&in asFunc)");
  // Kept for scripts that read it back: nothing here shortens the sight range yet.
  b.Adapter<[](A *a, bool x) { a->mbSightRangeAffectedByModifiers = x; }>("void SetSightRangeAffectedByModifiers(bool abX)");
  b.Adapter<[](A *a) { return a->mbSightRangeAffectedByModifiers; }>("bool GetSightRangeAffectedByModifiers()");
  // cLuxAgent handles can hold any entity; only scripted agents have a body.
  auto agent = context.Existing<iLuxEntity>("cLuxAgent");
  agent.Adapter<[](iLuxEntity *e) -> iCharacterBody * {
    auto *a = dynamic_cast<A *>(e);
    iCharacterBody *body = a ? a->GetAgentCharBody() : nullptr;
    return body ? body : static_cast<iCharacterBody *>(hpl::script::NullObject());
  }>("iCharacterBody@ GetCharBody()");
  agent.Adapter<[](iLuxEntity *e) {
    auto *a = dynamic_cast<A *>(e);
    return a ? a->GetStaticCollider() : true;
  }>("bool GetStaticCollider()");
  agent.Adapter<[](iLuxEntity *e, bool x) {
    if (auto *a = dynamic_cast<A *>(e)) a->SetStaticCollider(x);
  }>("void SetStaticCollider(bool abX)");
  agent.Adapter<[](iLuxEntity *e, bool x) {
    if (auto *a = hpl3script::ScriptAgent(e)) a->SetSensesActive(x);
  }>("void SetSensesActive(bool abX)");
  agent.Adapter<[](iLuxEntity *e) {
    auto *a = hpl3script::ScriptAgent(e);
    return a && a->GetSensesActive();
  }>("bool GetSensesActive()");
}
