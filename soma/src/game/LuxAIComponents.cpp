#include "LuxAIComponents.h"
#include "LuxEffectRenderer.h"
#include "LuxMapHelper.h"
#include "graphics/LightProbeQuery.h"

#include "LuxEntity.h"
#include "LuxEntityScript.h"
#include "LuxHelpFuncs.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxPlayer.h"
#include "LuxProp_Script.h"
#include "LuxVoiceHandler.h"
#include "impl/Reflection.h"
#include "physics/CharacterBody.h"
#include "physics/PhysicsBody.h"
#include "resources/XmlHelper.h"
#include "scene/ForceField.h"
#include "scene/World.h"
#include "sound/SoundEvent.h"
#include "system/Trace.h"
#include <tinyxml2.h>

namespace {
// An inactive entity, or an agent with its senses turned off, notices nothing.
bool SensesWork(iLuxEntity *e) {
  if (!e->IsActive()) return false;
  auto *agent = dynamic_cast<cLuxProp_Script *>(e);
  return !agent || !agent->GetAgentCharBody() || agent->GetSensesActive();
}

iCharacterBody *AgentBody(iLuxEntity *e) {
  auto *agent = dynamic_cast<cLuxProp_Script *>(e);
  return agent ? agent->GetAgentCharBody() : nullptr;
}

template <class T> T *CreateComponent(iLuxEntity *e) { return e ? e->GetOrCreateComponent<T>() : nullptr; }
} // namespace

//////////////////////////////////////////////////////////////////////////
// SOUND LISTENER
//////////////////////////////////////////////////////////////////////////

void cLuxSoundListener::Update(float dt) {
  if (mfStartDelay > 0) mfStartDelay -= dt;
}

void cLuxSoundListener::LoadFromInstanceVariables(cResourceVarsObject *apVars) {
  if (apVars) mbActive = apVars->GetVarBool("Listener_Active", true);
}

bool cLuxSoundListener::IsListening() const { return mbActive && mfStartDelay <= 0 && SensesWork(mpEntity); }

bool cLuxSoundListener::IsIgnored(const cVector3f &avPos, bool abPhysicsObject) const {
  cLuxPlayer *player = Interface<cLuxBase>::Get()->mpPlayer;
  iCharacterBody *playerBody = player ? player->GetCharacterBody() : nullptr;

  // Sounds the player is behind are never ignored.
  if (abPhysicsObject && player && player->GetTimeSincePhysicsObjectInteraction() < mfMaxPlayerPhysicsInteractTime)
    return false;
  if (playerBody && cMath::Vector3Dist(avPos, playerBody->GetPosition()) < playerBody->GetSize().y * 0.65f)
    return false;

  // Otherwise the area around (and mostly in front of) the entity is its own noise.
  iEntity3D *attach = mpEntity->GetAttachEntity();
  if (!attach) return false;
  cVector3f pos = attach->GetWorldPosition(), forward = attach->GetWorldMatrix().GetForward();
  if (iCharacterBody *body = AgentBody(mpEntity)) {
    pos = body->GetPosition();
    forward = cMath::MatrixMul3x3(cMath::MatrixRotateY(body->GetYaw()), cVector3f(0, 0, -1));
  }
  return cMath::Vector3DistSqr(avPos, pos + forward * (mfIgnoreSoundRadius * 0.5f)) <=
         mfIgnoreSoundRadius * mfIgnoreSoundRadius;
}

void cLuxSoundListener::OnSound(const tString &asName, const cVector3f &avPos, float afRadius, int alPrio,
                                bool abPhysicsObject) {
  if (alPrio < mlMinHearPrio || !IsListening()) return;

  float radius = std::max(afRadius * mfSoundRadiusMul, mfSoundMinRadius);
  if (mfSoundMaxRadius >= 0) radius = std::min(radius, mfSoundMaxRadius);
  if (radius <= 0) return;

  iCharacterBody *body = AgentBody(mpEntity);
  iEntity3D *attach = mpEntity->GetAttachEntity();
  if (!body && !attach) return;
  const cVector3f pos = body ? body->GetPosition() : attach->GetWorldPosition();
  radius += mfHearRadius;
  if (cMath::Vector3DistSqr(avPos, pos) > radius * radius || IsIgnored(avPos, abPhysicsObject)) return;

  cLuxEntityMessage message(eLuxEntityMessage_SoundHeard);
  message.mvX = avPos;
  message.mlX = alPrio;
  message.msX = asName;
  mpEntity->BroadcastMessage(message);
}

void cLuxSoundListener::Reflect(hpl::IReflection &context) {
  using L = cLuxSoundListener;
  auto b = context.Class<L>("cLuxSoundListener");
  b.Cast<iLuxEntityComponent>("iLuxEntityComponent");
  context.Function<&CreateComponent<L>>("cLuxSoundListener@ cLux_CreateEntityComponent_SoundListener(iLuxEntity @apEntity)");
  b.Method<&L::GetEntity>("iLuxEntity@ GetEntity()");
  b.Method<&L::GetType>("eLuxEntityComponentType GetType()");
  b.Method<&L::LoadFromInstanceVariables>("void LoadFromInstanceVariables(cResourceVarsObject@ apInstanceVars)");
  b.Method<&L::SetActive>("void SetActive(bool bX)");
  b.Method<&L::IsActive>("bool IsActive()");
  b.Method<&L::IsListening>("bool IsListening()");
  b.Adapter<[](L *l, float x) { l->mfHearRadius = x; }>("void SetHearRadius(float afX)");
  b.Adapter<[](L *l) { return l->mfHearRadius; }>("float GetHearRadius()");
  b.Adapter<[](L *l, int x) { l->mlMinHearPrio = x; }>("void SetMinHearPrio(int alX)");
  b.Adapter<[](L *l) { return l->mlMinHearPrio; }>("int GetMinHearPrio()");
  b.Adapter<[](L *l, float x) { l->mfIgnoreSoundRadius = x; }>("void SetIgnoreSoundRadius(float afX)");
  b.Adapter<[](L *l) { return l->mfIgnoreSoundRadius; }>("float GetIgnoreSoundRadius()");
  b.Adapter<[](L *l, float x) { l->mfSoundRadiusMul = x; }>("void SetSoundRadiusMul(float afX)");
  b.Adapter<[](L *l) { return l->mfSoundRadiusMul; }>("float GetSoundRadiusMul()");
  b.Adapter<[](L *l, float x) { l->mfSoundMinRadius = x; }>("void SetSoundMinRadius(float afX)");
  b.Adapter<[](L *l) { return l->mfSoundMinRadius; }>("float GetSoundMinRadius()");
  b.Adapter<[](L *l, float x) { l->mfSoundMaxRadius = x; }>("void SetSoundMaxRadius(float afX)");
  b.Adapter<[](L *l) { return l->mfSoundMaxRadius; }>("float GetSoundMaxRadius()");
  b.Adapter<[](L *l, float x) { l->mfMaxPlayerPhysicsInteractTime = x; }>("void SetMaxPlayerPhysicsInteractTime(float afX)");
  b.Adapter<[](L *l) { return l->mfMaxPlayerPhysicsInteractTime; }>("float GetMaxPlayerPhysicsInteractTime()");
}

//////////////////////////////////////////////////////////////////////////
// LIGHT SENSOR
//////////////////////////////////////////////////////////////////////////

bool cLuxLightSensor::IsSensoring() const { return SensesWork(mpEntity); }

void cLuxLightSensor::Reflect(hpl::IReflection &context) {
  using L = cLuxLightSensor;
  auto b = context.Class<L>("cLuxLightSensor");
  b.Cast<iLuxEntityComponent>("iLuxEntityComponent");
  context.Function<&CreateComponent<L>>("cLuxLightSensor@ cLux_CreateEntityComponent_LightSensor(iLuxEntity @apEntity)");
  b.Method<&L::GetEntity>("iLuxEntity@ GetEntity()");
  b.Method<&L::GetType>("eLuxEntityComponentType GetType()");
  b.Method<&L::IsSensoring>("bool IsSensoring()");
  b.Method<&L::LoadFromInstanceVariables>("void LoadFromInstanceVariables(cResourceVarsObject@ apInstanceVars)");
  b.Method<&L::SetSensitivityLevel>("void SetSensitivityLevel(float afX)");
  b.Method<&L::GetSensitivityLevel>("float GetSensitivityLevel()");
}

//////////////////////////////////////////////////////////////////////////
// FORCE EMITTER
//////////////////////////////////////////////////////////////////////////

cLuxForceEmitter::cLuxForceEmitter(iLuxEntity *e) : iLuxEntityComponent(e, 6) {
  // Scripts create it while the map is loading, before the map knows its world.
  mpWorld = e->GetMeshEntity() ? e->GetMeshEntity()->GetWorld() : e->GetMap()->GetWorld();
  mpForceField = mpWorld->CreateForceField(e->GetName() + "_ForceField", false, false);
  mpForceField->SetIsSaved(false);
  mpForceField->mForce = 3.0f;
  mpForceField->mFreq = 2.4f;
  mpForceField->SetRadius(1.1f);
  mpForceField->FadeOut(0.001f);
}

cLuxForceEmitter::~cLuxForceEmitter() {
  mpWorld->DestroyForceField(mpForceField);
}

void cLuxForceEmitter::SetActive(bool abX) {
  mbActive = abX;
  mpForceField->SetActive(abX && mpEntity->IsActive());
}

void cLuxForceEmitter::SetCharacterBody(iCharacterBody *apBody, const cVector3f &avOffset, bool abAtFoot) {
  mpCharBody = apBody;
  mvOffset = avOffset;
  mbAtFoot = abAtFoot;
}

void cLuxForceEmitter::Update(float dt) {
  if (!mbActive) return;
  mpForceField->SetActive(true);

  if (mfMaxForceSpeed > 0) {
    float speed = 0;
    if (mpCharBody) speed = mpCharBody->GetVelocity(dt).Length();
    else if (auto *prop = dynamic_cast<iLuxProp *>(mpEntity); prop && prop->GetMainBody())
      speed = prop->GetMainBody()->GetLinearVelocity().Length() + prop->GetMainBody()->GetAngularVelocity().Length();

    if (speed > mfMinForceSpeed)
      mpForceField->FadeTo(cMath::Clamp(speed / (mfMaxForceSpeed - mfMinForceSpeed), 0.0f, 1.0f), 0.25f);
    else if (speed < mfMinForceSpeed * 0.66f && !mpForceField->IsDead())
      mpForceField->FadeOut(1.0f);
  }
  if (mpForceField->IsDead()) return;

  if (mpCharBody) {
    const cVector3f pos = mbAtFoot ? mpCharBody->GetFeetPosition() : mpCharBody->GetPosition();
    const cMatrixf rot = cMath::MatrixRotate(cVector3f(mpCharBody->GetPitch(), mpCharBody->GetYaw(), mpCharBody->GetRoll()),
                                             eEulerRotationOrder_ZXY);
    mpForceField->SetPosition(pos + cMath::MatrixMul3x3(rot, mvOffset));
  } else if (iEntity3D *attach = mpEntity->GetAttachEntity()) {
    mpForceField->SetPosition(cMath::MatrixMul(attach->GetWorldMatrix(), mvOffset));
  }
}

void cLuxForceEmitter::Reflect(hpl::IReflection &context) {
  using F = cLuxForceEmitter;
  auto b = context.Class<F>("cLuxForceEmitter");
  b.Cast<iLuxEntityComponent>("iLuxEntityComponent");
  context.Function<&CreateComponent<F>>("cLuxForceEmitter@ cLux_CreateEntityComponent_ForceEmitter(iLuxEntity @apEntity)");
  b.Method<&F::GetEntity>("iLuxEntity@ GetEntity()");
  b.Method<&F::GetType>("eLuxEntityComponentType GetType()");
  b.Method<&F::SetActive>("void SetActive(bool abX)");
  b.Method<&F::IsActive>("bool IsActive()");
  b.Method<&F::SetCharacterBody>("void SetCharacterBody(iCharacterBody @apCharBody, const cVector3f &in avOffset, bool abAtFoot)");
  b.Adapter<[](F *f, float t) { f->GetForceField()->FadeIn(t); }>("void FadeIn(float afTime)");
  b.Adapter<[](F *f, float t) { f->GetForceField()->FadeOut(t); }>("void FadeOut(float afTime)");
  b.Adapter<[](F *f, float x) { f->GetForceField()->mForce = x; }>("void SetForce(float afX)");
  b.Adapter<[](F *f, float x) { f->GetForceField()->mFreq = x; }>("void SetFreq(float afX)");
  b.Adapter<[](F *f, float x) { f->GetForceField()->SetRadius(x); }>("void SetRadius(float afX)");
  b.Adapter<[](F *f, float x) { f->mfMinForceSpeed = x; }>("void SetMinForceSpeed(float afX)");
  b.Adapter<[](F *f, float x) { f->mfMaxForceSpeed = x; }>("void SetMaxForceSpeed(float afX)");
}

//////////////////////////////////////////////////////////////////////////
// BARK MACHINE
//////////////////////////////////////////////////////////////////////////

void cLuxBarkMachine::SetupVoice(const tString &asCharacter, bool abUse3D, float afMinDist, float afMaxDist,
                                 float afListenRange) {
  msCharacter = asCharacter;
  mbVoice3D = abUse3D;
  mfVoiceMinDist = afMinDist;
  mfVoiceMaxDist = afMaxDist;
  mfVoiceListenRange = afListenRange;
}

void cLuxBarkMachine::AddState(int alId) {
  mlSetupState = alId;
  m_mapStates[alId];
}

void cLuxBarkMachine::SetState_SoundBark(const tString &asSound, float afMin, float afMax, bool abWaitForDone) {
  auto it = m_mapStates.find(mlSetupState);
  if (it != m_mapStates.end()) it->second.mSound = {asSound, afMin, afMax, abWaitForDone};
}

void cLuxBarkMachine::SetState_VoiceBark(const tString &asSubject, float afMin, float afMax, bool abWaitForDone,
                                         int alPrio, float afMinDist, float afMaxDist, float afListenRange) {
  auto it = m_mapStates.find(mlSetupState);
  if (it == m_mapStates.end()) return;
  cState &state = it->second;
  state.mVoice = {asSubject, afMin, afMax, abWaitForDone};
  state.mlPrio = alPrio;
  state.mfMinDist = afMinDist;
  state.mfMaxDist = afMaxDist;
  state.mfListenRange = afListenRange;
}

void cLuxBarkMachine::ChangeState(int alId) {
  if (alId == mlState) return;
  auto it = m_mapStates.find(alId);
  if (it == m_mapStates.end()) {
    HPL_Error("Game", false, "Bark state %d does not exist in entity '%s'", alId, mpEntity->GetName().c_str());
    return;
  }
  mlState = alId;
  mfSoundWait = cMath::RandRectf(it->second.mSound.mfMin, it->second.mSound.mfMax);
  mfVoiceWait = cMath::RandRectf(it->second.mVoice.mfMin, it->second.mVoice.mfMax);
}

bool cLuxBarkMachine::SoundIsPlaying() {
  if (mpSound && !mpEntity->GetMap()->GetWorld()->SoundEntityExists(mpSound, mlSoundID)) mpSound = nullptr;
  return mpSound != nullptr;
}

bool cLuxBarkMachine::CanPlay(const cState &aState, const cBark &aBark) {
  if (aBark.msName == "") return false;
  if (!aBark.mbWaitForDone) return true;
  if (aState.mSound.msName != "" && SoundIsPlaying()) return false;
  return aState.mVoice.msName == "" || !Interface<cLuxBase>::Get()->mpVoiceHandler->CharacterIsSpeaking(msCharacter);
}

void cLuxBarkMachine::PlayVoice(const tString &asSubject, int alPrio, float afMinDist, float afMaxDist,
                                float afListenRange) {
  if (asSubject == "") return;
  cLuxVoiceHandler *voices = Interface<cLuxBase>::Get()->mpVoiceHandler;
  voices->SetVoiceSource(msCharacter, mpEntity->GetName(), afMinDist < 0 ? mfVoiceMinDist : afMinDist,
                         afMaxDist < 0 ? mfVoiceMaxDist : afMaxDist, mbVoice3D,
                         afListenRange <= 0 ? mfVoiceListenRange : afListenRange, 0, 0, 0);
  voices->Play(asSubject, -1, "", alPrio);
}

void cLuxBarkMachine::Update(float dt) {
  auto it = m_mapStates.find(mlState);
  if (!mbActive || it == m_mapStates.end()) return;

  mfNextCheck -= dt;
  if (mfNextCheck > 0) return;
  mfNextCheck = 0.1f;

  // As retail: each check counts ten logic steps, not the exact time since the last one.
  const float elapsed = dt * 10.0f;
  const cState &state = it->second;
  if (CanPlay(state, state.mSound) && (mfSoundWait -= elapsed) <= 0) {
    if (cSoundEntity *sound = mpEntity->PlaySound("Bark", state.mSound.msName, true, true)) {
      mpSound = sound;
      mlSoundID = sound->GetCreationID();
    }
    mfSoundWait = cMath::RandRectf(state.mSound.mfMin, state.mSound.mfMax);
  }
  if (CanPlay(state, state.mVoice) && (mfVoiceWait -= elapsed) <= 0) {
    PlayVoice(state.mVoice.msName, state.mlPrio, state.mfMinDist, state.mfMaxDist, state.mfListenRange);
    mfVoiceWait = cMath::RandRectf(state.mVoice.mfMin, state.mVoice.mfMax);
  }
}

void cLuxBarkMachine::Reflect(hpl::IReflection &context) {
  using B = cLuxBarkMachine;
  auto b = context.Class<B>("cLuxBarkMachine");
  b.Cast<iLuxEntityComponent>("iLuxEntityComponent");
  context.Function<&CreateComponent<B>>("cLuxBarkMachine@ cLux_CreateEntityComponent_BarkMachine(iLuxEntity @apEntity)");
  b.Method<&B::GetEntity>("iLuxEntity@ GetEntity()");
  b.Method<&B::GetType>("eLuxEntityComponentType GetType()");
  b.Method<&B::SetActive>("void SetActive(bool abX)");
  b.Method<&B::IsActive>("bool IsActive()");
  b.Method<&B::AddState>("void AddState(int alId)");
  b.Method<&B::ChangeState>("void ChangeState(int alId)");
  b.Method<&B::SetupVoice>("void SetupVoice(const tString&in asCharacter, bool abUse3D, float afDefaultMinDistance, float afDefaultMaxDistance , float afDefaultMaxPlayerListeningRange)");
  b.Method<&B::PlayVoice>("void PlayVoice(const tString&in asSubject, int alPrio, float afMinDistance=-1, float afMaxDistance=-1, float afMaxPlayerListeningRange=-1)");
  b.Method<&B::SetState_SoundBark>("void SetState_SoundBark(const tString&in asSound, float afMinBetweenTime, float afMaxBetweenTime, bool abWaitForSoundToBeDone)");
  b.Method<&B::SetState_VoiceBark>("void SetState_VoiceBark(const tString&in asSubject, float afMinBetweenTime, float afMaxBetweenTime, bool abWaitForSoundToBeDone, int alPrio=0, float afMinDistance=-1, float afMaxDistance=-1, float afMaxPlayerListeningRange=-1)");
}

//////////////////////////////////////////////////////////////////////////
// SOUND REACTIONS
//////////////////////////////////////////////////////////////////////////

cLuxSoundReactions::cLuxSoundReactions() { cSoundEntity::AddGlobalCallback(this); }
cLuxSoundReactions::~cLuxSoundReactions() { cSoundEntity::RemoveGlobalCallback(this); }

bool cLuxSoundReactions::Load(const tString &asFile) {
  mvReactions.clear();
  tinyxml2::XMLDocument doc;
  if (doc.LoadFile(asFile.c_str()) != tinyxml2::XML_SUCCESS || !doc.RootElement()) {
    HPL_Error("Game", false, "Could not load AI reaction sounds '%s'", asFile.c_str());
    return false;
  }
  for (auto *e = doc.RootElement()->FirstChildElement("Sound"); e; e = e->NextSiblingElement("Sound")) {
    cReaction reaction;
    const char *names = e->Attribute("SubStrings");
    cString::GetStringVec(cString::ToLowerCase(names ? names : ""), reaction.mvSubStrings);
    if (reaction.mvSubStrings.empty()) continue;
    reaction.mfRadius = e->FloatAttribute("Radius", 0);
    reaction.mlPrio = e->IntAttribute("Prio", 0);
    reaction.mbPhysicsObject = e->BoolAttribute("PhysicsObject", false);
    for (auto *p = e->FirstChildElement("Param"); p; p = p->NextSiblingElement("Param")) {
      const char *name = p->Attribute("Name");
      reaction.mvParams.push_back({name ? name : "", p->IntAttribute("Idx", 0), p->FloatAttribute("MinValue", 0)});
    }
    mvReactions.push_back(reaction);
  }
  return true;
}

void cLuxSoundReactions::OnStart(cSoundEntity *apSound) {
  cLuxMapHandler *maps = Interface<cLuxBase>::Get()->mpMapHandler;
  cLuxMap *map = maps ? maps->GetCurrentMap() : nullptr;
  if (!map || mvReactions.empty()) return;

  const tString name = apSound->GetEvent() ? apSound->GetEvent()->GetName()
                       : apSound->GetData() ? apSound->GetData()->GetName() : tString();
  const tString lower = cString::ToLowerCase(name);
  for (const cReaction &r : mvReactions) {
    bool match = true;
    for (const tString &part : r.mvSubStrings) match = match && lower.find(part) != tString::npos;
    for (const cParam &p : r.mvParams)
      match = match && (p.msName != "" ? apSound->GetParam(p.msName) : apSound->GetParam(p.mlIdx)) >= p.mfMin;
    if (!match) continue;
    map->BroadcastSoundHeardEvent(name, apSound->GetWorldPosition(), r.mfRadius, r.mlPrio, r.mbPhysicsObject);
    return;
  }
}

//////////////////////////////////////////////////////////////////////////
// EDGE GLOW
//////////////////////////////////////////////////////////////////////////

void cLuxEdgeGlow::Update(float) {
  auto *mesh = mpEntity->GetMeshEntity();
  if (!mesh || !mbActive || mfAlpha <= 0.001f || mfEdgeThickness <= 0.001f || mfLightLimit <= 0) return;
  float level = 1; // reads as lit until the first measurement is in
  Interface<cLuxBase>::Get()->mpMapHelper->SenseLightLevel(cLightProbeQuery::Key(mpEntity, 10),
                                                          mesh->GetBoundingVolume()->GetWorldCenter(), nullptr, level);
  const float strength = mfAlpha * (mfLightLimit - level) / mfLightLimit;
  if (strength <= 0) return;
  for (int i = 0; i < mesh->GetSubMeshEntityNum(); ++i)
    Interface<cLuxBase>::Get()->mpEffectRenderer->AddEdgeGlow(mesh->GetSubMeshEntity(i), mColor, strength, mfEdgeThickness);
}

void cLuxEdgeGlow::Reflect(hpl::IReflection &context) {
  using G = cLuxEdgeGlow;
  auto b = context.Class<G>("cLuxEdgeGlow");
  b.Cast<iLuxEntityComponent>("iLuxEntityComponent");
  context.Function<&CreateComponent<G>>("cLuxEdgeGlow@ cLux_CreateEntityComponent_EdgeGlow(iLuxEntity @apEntity)");
  b.Method<&G::GetEntity>("iLuxEntity@ GetEntity()");
  b.Method<&G::GetType>("eLuxEntityComponentType GetType()");
  b.Method<&G::LoadFromInstanceVariables>("void LoadFromInstanceVariables(cResourceVarsObject@ apInstanceVars)");
  b.Adapter<[](G *g, const cColor &x) { g->mColor = x; }>("void SetColor(const cColor&in aColor)");
  b.Adapter<[](G *g) { return g->mColor; }>("cColor GetColor()");
  b.Adapter<[](G *g, float x) { g->mfAlpha = x; }>("void SetAlpha(float afX)");
  b.Adapter<[](G *g) { return g->mfAlpha; }>("float GetAlpha()");
  b.Adapter<[](G *g, float x) { g->mfEdgeThickness = x; }>("void SetEdgeThickness(float afX)");
  b.Adapter<[](G *g) { return g->mfEdgeThickness; }>("float GetEdgeThickness()");
  b.Adapter<[](G *g, float x) { g->mfLightLimit = x; }>("void SetLightLimit(float afX)");
  b.Adapter<[](G *g) { return g->mfLightLimit; }>("float GetLightLimit()");
  b.Adapter<[](G *g, bool x) { g->mbActive = x; }>("void SetActive(bool abX)");
  b.Adapter<[](G *g) { return g->mbActive; }>("bool IsActive()");
}
