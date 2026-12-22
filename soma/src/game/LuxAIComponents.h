#ifndef LUX_AI_COMPONENTS_H
#define LUX_AI_COMPONENTS_H

#include "LuxEntityComponent.h"
#include "scene/SoundEntity.h"
#include <map>
#include <vector>

namespace hpl { class cForceField; }

//----------------------------------------------

// Hears sounds broadcast on the map (cLuxMap::BroadcastSoundHeardEvent). The entity
// gets eLuxEntityMessage_SoundHeard with the position, priority and sound name.
class cLuxSoundListener : public iLuxEntityComponent {
public:
  static void Reflect(hpl::IReflection &context);
  explicit cLuxSoundListener(iLuxEntity *e) : iLuxEntityComponent(e, 3) {}

  void Update(float dt) override;
  void SerializeState(cLuxStateArchive &ar) override;
  void LoadFromInstanceVariables(cResourceVarsObject *apVars);

  void SetActive(bool abX) { mbActive = abX; }
  bool IsActive() const { return mbActive; }
  bool IsListening() const;

  /** Reacts to a sound if it is close and important enough. */
  void OnSound(const tString &asName, const cVector3f &avPos, float afRadius, int alPrio, bool abPhysicsObject);

  // Plain settings, all exposed to scripts.
  float mfHearRadius = 0.5f, mfIgnoreSoundRadius = 2.0f;
  float mfSoundRadiusMul = 1, mfSoundMinRadius = 0, mfSoundMaxRadius = -1;
  float mfMaxPlayerPhysicsInteractTime = 3;
  int mlMinHearPrio = 0;

private:
  bool IsIgnored(const cVector3f &avPos, bool abPhysicsObject) const;

  bool mbActive = true;
  float mfStartDelay = 0.3f; // objects settling at map start make no noise
};

//----------------------------------------------

class cLuxLightSensor : public iLuxEntityComponent {
public:
  static void Reflect(hpl::IReflection &context);
  explicit cLuxLightSensor(iLuxEntity *e) : iLuxEntityComponent(e, 9) {}

  bool IsSensoring() const;
  void SerializeState(cLuxStateArchive &ar) override { ar.Var("Sensitivity", mfSensitivity); }
  void LoadFromInstanceVariables(cResourceVarsObject *) {}
  void SetSensitivityLevel(float afX) { mfSensitivity = afX; }
  float GetSensitivityLevel() const { return mfSensitivity; }

private:
  float mfSensitivity = 1;
};

//----------------------------------------------

// Water disturbance around a moving entity; strength follows its speed.
class cLuxForceEmitter : public iLuxEntityComponent {
public:
  static void Reflect(hpl::IReflection &context);
  explicit cLuxForceEmitter(iLuxEntity *e);
  ~cLuxForceEmitter() override;

  void Update(float dt) override;
  void SerializeState(cLuxStateArchive &ar) override;
  void SetActive(bool abX);
  bool IsActive() const { return mbActive; }
  void SetCharacterBody(iCharacterBody *apBody, const cVector3f &avOffset, bool abAtFoot);
  cForceField *GetForceField() const { return mpForceField; }

  float mfMinForceSpeed = 0, mfMaxForceSpeed = 0;

private:
  cWorld *mpWorld = nullptr;
  cForceField *mpForceField = nullptr;
  iCharacterBody *mpCharBody = nullptr; // borrowed from the entity, dies after it
  cVector3f mvOffset = 0;
  bool mbAtFoot = false, mbActive = true;
};

//----------------------------------------------

// Plays random idle sounds and voice lines depending on the current bark state.
class cLuxBarkMachine : public iLuxEntityComponent {
public:
  static void Reflect(hpl::IReflection &context);
  explicit cLuxBarkMachine(iLuxEntity *e) : iLuxEntityComponent(e, 7) {}

  void Update(float dt) override;
  void SerializeState(cLuxStateArchive &ar) override;
  void SetActive(bool abX) { mbActive = abX; }
  bool IsActive() const { return mbActive; }

  void SetupVoice(const tString &asCharacter, bool abUse3D, float afMinDist, float afMaxDist, float afListenRange);
  void AddState(int alId);
  void SetState_SoundBark(const tString &asSound, float afMin, float afMax, bool abWaitForDone);
  void SetState_VoiceBark(const tString &asSubject, float afMin, float afMax, bool abWaitForDone, int alPrio,
                          float afMinDist, float afMaxDist, float afListenRange);
  void ChangeState(int alId);
  void PlayVoice(const tString &asSubject, int alPrio, float afMinDist, float afMaxDist, float afListenRange);

private:
  struct cBark {
    tString msName;
    float mfMin = 0, mfMax = 0;
    bool mbWaitForDone = false;
  };
  struct cState {
    cBark mSound, mVoice;
    int mlPrio = 0;
    float mfMinDist = -1, mfMaxDist = -1, mfListenRange = -1;
  };
  bool CanPlay(const cState &aState, const cBark &aBark);
  bool SoundIsPlaying();

  std::map<int, cState> m_mapStates;
  int mlSetupState = -1, mlState = -1;
  bool mbActive = true;

  tString msCharacter;
  bool mbVoice3D = false;
  float mfVoiceMinDist = 0, mfVoiceMaxDist = 0, mfVoiceListenRange = 0;

  float mfSoundWait = 0, mfVoiceWait = 0, mfNextCheck = 0;
  cSoundEntity *mpSound = nullptr; // only valid together with mlSoundID
  int mlSoundID = -1;
};

//----------------------------------------------

// Decides which started sounds the AI can hear (sounds/ai_reaction_sounds.dat).
class cLuxSoundReactions : public iSoundEntityGlobalCallback {
public:
  cLuxSoundReactions();
  ~cLuxSoundReactions();
  bool Load(const tString &asFile);
  void OnStart(cSoundEntity *apSound) override;

private:
  struct cParam {
    tString msName;
    int mlIdx;
    float mfMin;
  };
  struct cReaction {
    tStringVec mvSubStrings;
    float mfRadius;
    int mlPrio;
    bool mbPhysicsObject;
    std::vector<cParam> mvParams;
  };
  std::vector<cReaction> mvReactions;
};

// Lights up the silhouette of its entity in the dark. Drawn by cLuxEffectRenderer.
class cLuxEdgeGlow : public iLuxEntityComponent {
public:
  static void Reflect(hpl::IReflection &context);
  explicit cLuxEdgeGlow(iLuxEntity *e) : iLuxEntityComponent(e, 10) {}

  void Update(float dt) override;
  void SerializeState(cLuxStateArchive &ar) override;
  void LoadFromInstanceVariables(cResourceVarsObject *) {}

  cColor mColor = cColor(0, 0, 1, 1);
  float mfAlpha = 1, mfEdgeThickness = 1;
  float mfLightLimit = 0; // no glow where the light is brighter
  bool mbActive = true;
};

//----------------------------------------------

// Player and position queries shared by agents and critters (LuxAIReflect.cpp).
void ReflectLuxAI(hpl::IReflection &context);

#endif // LUX_AI_COMPONENTS_H
