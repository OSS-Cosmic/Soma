/*
 * Copyright © 2009-2020 Frictional Games
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see
 <https://www.gnu.org/licenses/>.
 */

#ifndef HPL_ENGINE_H
#define HPL_ENGINE_H

#include "engine/EngineTypes.h"
#include "system/Event.h"
#include "system/SystemTypes.h"

#include <map>
#include <set>
#include <string>
#include <vector>

// SDL's event union, forward-declared so the raw-event bus can be a cEngine
// member without pulling SDL into this widely-included header (Engine.cpp
// includes the full SDL). SDL_Event lives at global scope.
union SDL_Event;

// AngelScript types, forward-declared for the same reason.
class asIScriptEngine;
class asIScriptGeneric;

namespace hpl {

class cUpdater;
class iLowLevelEngineSetup;
class iLowLevelSystem;
class cLogicTimer;

class cSystem;
class cInput;
class cResources;
struct cSettings;
class cGraphics;
class cScene;
class cSound;
class cPhysics;
class cAI;
class cHaptic;
class cGui;
class cEngine;
class cEngineInitVars;
class iTimer;
class iMutex;

//------------------------------------------------------

class cFPSCounter {
public:
  cFPSCounter(iLowLevelSystem *apLowLevelSystem);

  void AddFrame();

  float mfFPS;
  float mfUpdateRate;

private:
  iLowLevelSystem *mpLowLevelSystem;
  int mlFramecounter;
  float mfFrametimestart;
  float mfFrametime;
};

//---------------------------------------------------

class cSetupVarContainer {
public:
  cSetupVarContainer();

  void AddString(const tString &asName, const tString &asValue);

  void AddInt(const tString &asName, int alValue);
  void AddFloat(const tString &asName, float afValue);
  void AddBool(const tString &asName, bool abValue);

  const tString &GetString(const tString &asName);

  float GetFloat(const tString &asName, float afDefault);
  int GetInt(const tString &asName, int alDefault);
  bool GetBool(const tString &asName, bool abDefault);

private:
  std::map<tString, tString> m_mapVars;
  tString msBlank;
};

//---------------------------------------------------

// Script binding wrapper; the same type as AngelScript's asGENFUNC_t.
using tReflectFunc = void (*)(asIScriptGeneric *);

template <class T> class cReflectClass; // impl/Reflection.h
class cReflectEnum;                     // impl/Reflection.h

/**
 * Registers native types and functions with the script engine. Handed to each
 * system's Reflect / Register function. Include impl/Reflection.h to use the
 * typed builder (Class / Existing / Function / Enum).
 */
class IReflection {
public:
  // Types and enums are declared in one pass and their members bound in a later
  // one, so declarations may refer to any type. Only the typed builder looks at
  // the pass; the Reg* calls always register.
  enum class Pass { Declare, Bind };

  virtual ~IReflection() = default;

  // Each returns true when the declaration is registered (or already was).
  virtual bool RegType(const char *name, int size, unsigned int flags) = 0;
  virtual bool RegInterface(const char *name) = 0;
  virtual bool RegInterfaceMethod(const char *type, const char *decl) = 0;
  virtual bool RegEnum(const char *name) = 0;
  // Not RegEnumValue: <windows.h> defines that name as a macro.
  virtual bool RegEnumEntry(const char *type, const char *name, int value) = 0;
  virtual bool RegFunc(const char *decl, tReflectFunc f) = 0;
  virtual bool RegMethod(const char *type, const char *decl,
                         tReflectFunc f) = 0;
  /** \param behaviour an asEBehaviours value */
  virtual bool RegBehave(const char *type, int behaviour, const char *decl,
                         tReflectFunc f) = 0;
  virtual bool RegProp(const char *type, const char *decl, int offset) = 0;
  virtual bool RegGlobalProp(const char *decl, void *p) = 0;

  virtual asIScriptEngine *GetScriptEngine() = 0;

  /**
   * Runs `registerAll` against a throwaway probe engine (array + tString
   * add-ons, same language properties), then against the real engine, skipping
   * every registration that failed on the probe and global functions that would
   * only differ by return type from one already there. AngelScript marks an
   * engine unusable after any failed registration, hence the probe. Use the
   * reflection passed to `registerAll`, not this one. Logs counts and skips
   * under `tag`. Returns the number of registrations that still failed.
   */
  virtual int Register(void (*registerAll)(IReflection &), const char *tag) = 0;

  void SetPass(Pass pass) { mPass = pass; }
  Pass GetPass() const { return mPass; }

  template <class T> cReflectClass<T> Class(const char *name);
  template <class T>
  cReflectClass<T> Class(const char *name, unsigned int flags);
  // Types whose construction and lifetime are registered elsewhere.
  template <class T> cReflectClass<T> Existing(const char *name);
  template <auto F> void Function(const char *decl);
  cReflectEnum Enum(const char *name);

private:
  Pass mPass = Pass::Declare;
};

class cReflection : public IReflection {
public:
  explicit cReflection(asIScriptEngine *apScriptEngine)
      : mpScriptEngine(apScriptEngine) {}

  bool RegType(const char *name, int size, unsigned int flags) override;
  bool RegInterface(const char *name) override;
  bool RegInterfaceMethod(const char *type, const char *decl) override;
  bool RegEnum(const char *name) override;
  bool RegEnumEntry(const char *type, const char *name, int value) override;
  bool RegFunc(const char *decl, tReflectFunc f) override;
  bool RegMethod(const char *type, const char *decl, tReflectFunc f) override;
  bool RegBehave(const char *type, int behaviour, const char *decl,
                 tReflectFunc f) override;
  bool RegProp(const char *type, const char *decl, int offset) override;
  bool RegGlobalProp(const char *decl, void *p) override;
  asIScriptEngine *GetScriptEngine() override { return mpScriptEngine; }
  int Register(void (*registerAll)(IReflection &), const char *tag) override;

private:
  template <class F> bool Do(const char *type, const char *decl, F &&call);
  bool HasMethodNamed(const char *type, const char *decl);

  asIScriptEngine *mpScriptEngine;

  // State of one Register() run.
  bool mbProbe = false;
  int mlRegistered = 0;
  std::set<std::string> m_setSkip;
  std::vector<std::string> mvFailed;
  // Global function signatures without return type ("Foo(int, float)"):
  // recorded by the probe for each decl, and the set already present in the
  // real engine (AngelScript rejects overloads differing only in return type).
  std::map<std::string, std::string> m_mapCanon;
  std::set<std::string> m_setExisting;
};

//---------------------------------------------------

extern cEngine *CreateHPLEngine(eHplAPI aApi, tFlag alHplModuleFlags,
                                cEngineInitVars *apVars);
extern void DestroyHPLEngine(cEngine *apGame);

//---------------------------------------------------

class cEngine {
public:
  cEngine(iLowLevelEngineSetup *apGameSetup, tFlag alHplSetupFlags,
          cEngineInitVars *apVars);
  ~cEngine();

private:
  void GameInit(iLowLevelEngineSetup *apGameSetup, tFlag alHplSetupFlags,
                cEngineInitVars *apVars);

public:
  /**
   * Starts the game loop. To make stuff run they must be added as updatables..
   */
  void Run();
  /**
   * Exists the game.
   * \todo is this a good way to do it? Should game be global. If so, make a
   * singleton.
   */
  void Exit();
  bool GetGameIsDone();

  cScene *GetScene() { return mpScene; }
  cResources *GetResources() { return mpResources; }
  cUpdater *GetUpdater() { return mpUpdater; }
  cSystem *GetSystem() { return mpSystem; }
  cInput *GetInput() { return mpInput; }
  cGraphics *GetGraphics() { return mpGraphics; }
  cSound *GetSound() { return mpSound; }
  cPhysics *GetPhysics() { return mpPhysics; }
  cAI *GetAI() { return mpAI; }
  cGui *GetGui() { return mpGui; }
  cHaptic *GetHaptic() { return mpHaptic; }
  IReflection *GetReflection() { return mpReflection; }

  void ResetLogicTimer();
  void SetUpdatesPerSec(int alUpdatesPerSec);
  int GetUpdatesPerSec();
  float GetStepSize();

  cLogicTimer *GetLogicTimer() { return mpLogicTimer; }

  void SetSpeedMul(float afX);

  float GetFPS();
  float GetAvgFrameTimeInMS();

  void SetFPSUpdateRate(float afSec);
  float GetFPSUpdateRate();

  void SetRenderOnce(bool abX) { mbRenderOnce = abX; }

  float GetFrameTime() { return mfFrameTime; }

  double GetGameTime() { return mfGameTime; }

  void SetLimitFPS(bool abX) { mbLimitFPS = abX; }
  bool GetLimitFPS() { return mbLimitFPS; }

  void SetWaitIfAppOutOfFocus(bool abX) { mbWaitIfAppOutOfFocus = abX; }
  bool GetWaitIfAppOutOfFocus() { return mbWaitIfAppOutOfFocus; }

  void SetPaused(bool abPaused);
  bool GetPaused();

  static void SetDeviceWasPlugged() { mbDevicePlugged = true; }
  static void SetDeviceWasRemoved() { mbDeviceRemoved = true; }

  // Raw OS-event bus. cEngine::Run pumps SDL first thing each frame and
  // Signals every event here; consumers subscribe (the low-level input
  // classifies device events; each cWindow filters for its own window and
  // re-broadcasts a typed resize). This is the single OS-event source, so
  // it extends cleanly to multiple windows.
  Event<const SDL_Event &> &OnSDLEvent() { return mOnSDLEvent; }

  ///// SCRIPT VAR METHODS ////////////////////

  cScriptVar *CreateLocalVar(const tString &asName);
  cScriptVar *GetLocalVar(const tString &asName);
  tScriptVarMap *GetLocalVarMap();
  cScriptVar *CreateGlobalVar(const tString &asName);
  cScriptVar *GetGlobalVar(const tString &asName);
  tScriptVarMap *GetGlobalVarMap();

  void ClearAllVariables();

  ////// ENGINE VARIABLES /////////////////////

  eVariableType GetEngineTypeFromString(const tString &asType);
  eVariableType GetEngineTypeFromStringW(const tWString &asType);
  const tString &GetEngineTypeString(eVariableType aType) {
    return mvEngineTypeStrings[aType];
  }

private:
  void UpdateFrameTimer();

  void CheckAndBroadcastFocusChange();
  void CheckAndBroadcastDeviceChange();

  // Drains the SDL event queue and Signals mOnSDLEvent for each event.
  // Called first thing every frame in Run() (and in the out-of-focus wait
  // loop) so the OS queue is serviced once per rendered frame.
  void PumpEvents();

  Event<const SDL_Event &> mOnSDLEvent;

  bool mbGameIsDone = false;

  bool mbRenderOnce = false;

  bool mbPaused = false;

  float mfFrameTime = 0;

  double mfGameTime = 0;

  iLowLevelEngineSetup *mpGameSetup = nullptr;
  cUpdater *mpUpdater = nullptr;
  cLogicTimer *mpLogicTimer = nullptr;

  iMutex *mpMutex = nullptr;

  cFPSCounter *mpFPSCounter = nullptr;

  iTimer *mpFrameTimer = nullptr;

  bool mbLimitFPS = true;

  tScriptVarMap m_mapLocalVars;
  tScriptVarMap m_mapGlobalVars;

  bool mbApplicationHasInputFocus = false;
  bool mbApplicationHasMouseFocus = false;
  bool mbApplicationIsVisible = false;

  bool mbWaitIfAppOutOfFocus = false;

  static bool mbDevicePlugged;
  static bool mbDeviceRemoved;

  tStringVec mvEngineTypeStrings;

  // Modules that Game connnect to:
  cResources *mpResources = nullptr;
  cSystem *mpSystem = nullptr;
  cInput *mpInput = nullptr;
  // Set when the application registered no settings of its own.
  cSettings *mpDefaultSettings = nullptr;
  cGraphics *mpGraphics = nullptr;
  cScene *mpScene = nullptr;
  cSound *mpSound = nullptr;
  cPhysics *mpPhysics = nullptr;
  cAI *mpAI = nullptr;
  cHaptic *mpHaptic = nullptr;
  cGui *mpGui = nullptr;
  cReflection *mpReflection = nullptr;
};

}; // namespace hpl
#endif // HPL_ENGINE_H
