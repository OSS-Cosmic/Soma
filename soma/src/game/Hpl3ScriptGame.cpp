// HPL3 script API: hand-written game bindings onto the Amnesia Lux game.
//
// SOMA's scripts reach the game in two ways: global functions (cLux_*,
// cScript_*, Entity_*, ...) and methods on engine objects (cLuxMap, cWorld,
// cSoundEntity, ...). Methods are bound in the owning class's Reflect. This
// file registers the cLux_, cInput_ and cSystem_ globals, logging and the
// '#include' resolver, and calls the other Register*Functions.

#include "Hpl3ScriptApi.h"
#include "engine/Engine.h"
#include "system/Trace.h"
#include "impl/ScriptBind.h"
#include "Hpl3ScriptApi_Structs.h"
#include "Hpl3ScriptHelpers.h"

#include <algorithm>
#include <scriptarray.h>

#include <map>
#include <string>
#include <vector>

#include "LuxBase.h"
#include "LuxConfigHandler.h"
#include "LuxDebugHandler.h"
#include "LuxEffectHandler.h"
#include "resources/ConfigFile.h"
#include "LuxHelpFuncs.h"
#include "LuxMusicHandler.h"
#include "LuxEntity.h"
#include "LuxEntityScript.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxPlayer.h"
#include "LuxProp_Script.h"
#include "LuxScriptHandler.h"
#include "LuxScriptInput.h"
#include "LuxScriptObject.h"
#include "LuxScriptPlayerState.h"
#include "LuxUserModule.h"

#include "impl/SqScript.h"
#include "graphics/GraphicsTypes.h"
#include "graphics/TemporalUpscaler.h"
#include "graphics/Window.h"
#include "resources/FontManager.h"
#include "resources/Resources.h"
#include "system/Platform.h"

using namespace hpl;

namespace hpl3script {

namespace {

// ------------------------------------------------------------------ cLux_

void AddDebugMessage(const std::string &s, bool abCheck) {
  HPL_Info("Game", "[script] %s", s.c_str());
  if (Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpDebugHandler) Interface<cLuxBase>::Get()->mpDebugHandler->AddMessage(cString::To16Char(s), abCheck);
}
void AddDebugMessage1(const std::string &s) { AddDebugMessage(s, false); }
void AddTodoMessage(const std::string &s, bool abCheck) { AddDebugMessage("TODO: " + s, abCheck); }
void AddTodoMessage1(const std::string &s) { AddTodoMessage(s, false); }
bool ScriptDebugOn() { return Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpDebugHandler && Interface<cLuxBase>::Get()->mpDebugHandler->GetScriptDebugOn(); }
bool GetGodModeActivated() { return Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpDebugHandler && Interface<cLuxBase>::Get()->mpDebugHandler->GetGodModeActivated(); }
cLuxMap *GetCurrentMap() {
  // Entities query the map while it is still loading, before SetCurrentMap.
  if (auto *map = CurrentMap()) return map;
  return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->mpCurrentMapLoading : nullptr;
}
// No background map streaming: Map_ChangeMap loads synchronously, so a "preload"
// is always complete. Returning false stalls retail scripts that poll it (the
// subway end waits 15s for 00_03_laboratory).
bool IsReadyToChangeMap() { return true; }
void SetMapPreloadPriority(int) {}
void PreloadMap(const std::string &asMap, int) { Interface<cLuxBase>::Get()->mpMapHandler->SetPreloadMapName(asMap); }
bool IsStreamingMap() { return Interface<cLuxBase>::Get()->mpMapHandler->GetPreloadMapName().empty() == false; }
// Scripts copy the fog and light settings of the preloaded map to the current one, and 02_03_delta
// changes map only once that worked. There is no preloaded map, so give the current one: the copy
// then changes nothing.
cLuxMap *GetPreloadMap() { return IsStreamingMap() ? GetCurrentMap() : nullptr; }
cLuxPlayer *GetPlayer() { return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->mpPlayer : nullptr; }
// Retail cGlobalScriptFuncs::GetMainMenuFile returns <MainMenu File> from
// main_init.cfg; StartMap is a scripted map change to it (MenuHandler's
// "exit to main menu").
const std::string &GetMainMenuFile() {
  static const std::string sEmpty;
  return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->GetMainMenuFile() : sEmpty;
}
// Script user modules (config/Modules.cfg). SetReturnObject AddRefs the handle.
asIScriptObject *GetUserModuleFromID(int alId) {
  cLuxUserModule *pModule = cLuxUserModule::GetFromID(alId);
  return pModule ? pModule->GetScriptInstance() : nullptr;
}
asIScriptObject *GetUserModuleFromName(const std::string &asName) {
  cLuxUserModule *pModule = cLuxUserModule::GetFromName(asName);
  return pModule ? pModule->GetScriptInstance() : nullptr;
}
void StartMap(const std::string &asFile) {
  cLuxBase *pBase = Interface<cLuxBase>::Get();
  if (!pBase || !pBase->mpMapHandler || asFile.empty()) return;
  if (pBase->IsMainMenuFile(asFile))
    pBase->RequestReturnToMainMenu(); // ends the running game
  else
    pBase->mpMapHandler->ChangeMap(asFile, "", "", "");
}
bool IsChangingMap() {
  return Interface<cLuxBase>::Get() && (Interface<cLuxBase>::Get()->IsStartNewGamePending() || (Interface<cLuxBase>::Get()->mpMapHandler && Interface<cLuxBase>::Get()->mpMapHandler->IsChangingMap()));
}
void StartNewGame() {
  if (Interface<cLuxBase>::Get()) Interface<cLuxBase>::Get()->RequestStartNewGame();
}
// Retail cGlobalScriptFuncs::GetSupportExplorationMode reads game.cfg.
bool GetSupportExplorationMode() {
  return Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpGameCfg && Interface<cLuxBase>::Get()->mpGameCfg->GetBool("General", "SupportExplorationMode", false);
}
// The choice lives on the player, as in retail, so that it is saved with the game.
cLuxPlayer *ExplorationModePlayer() { return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->mpPlayer : nullptr; }
bool GetExplorationMode() { return ExplorationModePlayer() && ExplorationModePlayer()->GetExplorationMode(); }
void SetExplorationMode(bool abX) {
  if (ExplorationModePlayer() && GetSupportExplorationMode()) ExplorationModePlayer()->SetExplorationMode(abX);
}

// Retail cGlobalScriptFuncs config getters return the Interface<cLuxBase>::Get() config files.
// Before a profile is chosen (menu start) there is no user config yet, but
// player and module scripts read it in Init: hand out the default settings,
// read only and never saved.
cConfigFile *GetUserConfig() {
  if (Interface<cLuxBase>::Get() == nullptr) return nullptr;
  if (Interface<cLuxBase>::Get()->mpUserConfig) return Interface<cLuxBase>::Get()->mpUserConfig;
  static cConfigFile *pDefault = nullptr;
  if (pDefault == nullptr) pDefault = Interface<cLuxBase>::Get()->LoadConfigFile(Interface<cLuxBase>::Get()->msDefaultUserConfigPath, _W(""), true);
  return pDefault;
}
cConfigFile *GetKeyConfig() { return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->mpUserKeyConfig : nullptr; }
cConfigFile *GetGameConfig() { return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->mpGameCfg : nullptr; }
// Retail cGlobalScriptFuncs::ApplyUserConfig: push the user config to the
// engine, then let every module (player FOV, input, script modules) reload
// it. Returns true when a restart is needed. Saving is the script's job
// (MenuHandler::ApplySettings saves when cLux_GetSaveConfigAtExit()).
bool ApplyUserConfig() {
  if (Interface<cLuxBase>::Get() == nullptr || Interface<cLuxBase>::Get()->mpUserConfig == nullptr || Interface<cLuxBase>::Get()->mpConfigHandler == nullptr) return false;
  const bool bRestart = Interface<cLuxBase>::Get()->mpConfigHandler->ApplyUserConfig();
  Interface<cLuxBase>::Get()->RunModuleMessage(eLuxUpdateableMessage_LoadUserConfig);
  return bRestart;
}
// Redux addition: lets the options menu list only the temporal upscalers this
// build and device can run. asProvider is a Graphics/SuperSamplingProvider
// value ("off", "fsr", "xess", "metalfx"); "off" is always available.
bool IsSuperSamplingProviderAvailable(const std::string &asProvider) {
  const hpl::TemporalUpscalerProvider provider = cLuxConfigHandler::SuperSamplingProviderFromString(asProvider);
  if (provider == hpl::TemporalUpscalerProvider::Off) return true;
  return hpl::TemporalUpscalerAvailable(provider);
}
// Redux additions: the options menu's overall quality level (eGraphicsPreset).
// Both work on the user config, so a level is applied, saved or discarded with
// the page's other settings. -1: the settings match no level.
int GetGraphicsPreset() {
  cConfigFile *pConfig = GetUserConfig();
  return pConfig ? hpl::GraphicsPresetFromQuality(cLuxConfigHandler::ReadQuality(pConfig)) : hpl::eGraphicsPreset_Custom;
}
void SetGraphicsPreset(int alPreset) {
  if (Interface<cLuxBase>::Get() == nullptr || Interface<cLuxBase>::Get()->mpUserConfig == nullptr) return;
  if (alPreset < 0 || alPreset >= hpl::eGraphicsPreset_LastEnum) return;
  cLuxConfigHandler::WriteQuality(Interface<cLuxBase>::Get()->mpUserConfig, hpl::GraphicsQualityFromPreset(alPreset));
}
// The level the menu's auto-detect picks for this GPU.
int DetectGraphicsPreset() {
  const RIPhysicalAdapter &adapter = hpl::Interface<hpl::cGraphics>::Get()->device.physicalAdapter;
  const int lPreset = hpl::GraphicsPresetForAdapter(adapter.name, adapter.type == RI_ADAPTER_TYPE_INTEGRATED_GPU);
  HPL_Info("Game", "Auto-detected graphics quality %d for '%s'", lPreset, adapter.name);
  return lPreset;
}
// Retail returns a cLuxBase flag that is set unless saving is disabled; the
// port always saves.
bool GetSaveConfigAtExit() { return true; }
// Config files that fail to load are replaced by defaults in LoadConfigFile.
bool HasConfigLoadError(std::string &asError) {
  asError.clear();
  return false;
}

// Pause: the game and its sounds stand still while the in-game menu is up.
void SetGamePaused(bool abX) {
  if (Interface<cLuxBase>::Get()) Interface<cLuxBase>::Get()->SetGamePaused(abX);
}
bool GetGamePaused() { return Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->GetGamePaused(); }

cLuxMusicHandler *GetMusicHandler() { return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->mpMusicHandler : nullptr; }
// HPL3 sound entry types (World=1, WorldClean=2, Gui=4, GuiWorld=8) match the engine enum.
hpl::eSoundEntryType ToHplSoundEntryType(int alType) { return hpl::eSoundEntryType(alType); }
bool PlayGuiSoundData(const std::string &asName, int alType, float afVolMul, bool abSkipPreviousRandom) {
  if (!Interface<cLuxBase>::Get() || !Interface<cLuxBase>::Get()->mpHelpFuncs) return false;
  return Interface<cLuxBase>::Get()->mpHelpFuncs->PlayGuiSoundData(asName, ToHplSoundEntryType(alType), afVolMul, eSoundEntityType_Main,
                                               abSkipPreviousRandom);
}
// Also hands out the entry, so scripts can set its parameters. False if nothing
// plays: they use the entry without checking it.
bool PlayGuiSoundDataEx(const std::string &asName, int alType, float afVolMul, bool abSkipPreviousRandom, S_cLuxSoundExtraData *apExtra) {
  if (!Interface<cLuxBase>::Get() || !Interface<cLuxBase>::Get()->mpHelpFuncs) return false;
  cLuxSoundExtraData data{};
  const bool bRet = Interface<cLuxBase>::Get()->mpHelpFuncs->PlayGuiSoundData(asName, ToHplSoundEntryType(alType), afVolMul,
                                                                              eSoundEntityType_Main, abSkipPreviousRandom, &data);
  if (apExtra) {
    apExtra->mfMinDistance = data.mfMinDistance;
    apExtra->mfMaxDistance = data.mfMaxDistance;
    apExtra->mfVolume = data.mfVolume;
    apExtra->mpSoundEntry = data.mpSoundEntry;
  }
  return bRet && data.mpSoundEntry;
}
void ExitGame() { if (Interface<cEngine>::Get()) Interface<cEngine>::Get()->Exit(); }
// cLux_ChangeMap: retail changes seamlessly to a preloaded map; here every
// change goes through the fade-out / load path.
void ChangeMap(const std::string &asMap, const std::string &asStartPos, const std::string &asTransferArea,
               const std::string &asStartSound, const std::string &asEndSound) {
  if (Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpMapHandler && asMap.empty() == false)
    Interface<cLuxBase>::Get()->mpMapHandler->ChangeMap(asMap, asStartPos, asStartSound, asEndSound, asTransferArea);
}
// cLux_IsPlayGoReady: retail reports the console's remaining download time; the
// whole game is always installed here.
bool IsPlayGoReady(int &alETA) {
  alETA = 0;
  return true;
}
bool MapChangeIsTransfer() { return Interface<cLuxBase>::Get()->mpMapHandler->MapChangeIsTransfer(); }

float GetStringDuration(const std::wstring &asText) { return Interface<cLuxBase>::Get()->mpHelpFuncs->GetStringDuration(asText); }
// "Category Entry", as in the TextData of a description area.
void GetTextCatAndEntryFromString(const std::string &asData, std::string &asCat, std::string &asEntry) {
  tStringVec vParts;
  cString::GetStringVec(asData, vParts);
  asCat = vParts.size() > 0 ? vParts[0] : "";
  asEntry = vParts.size() > 1 ? vParts[1] : "";
}
iFontData *GetDefaultFont() { return Interface<cLuxBase>::Get()->mpDefaultFont.Get(); }
float GetStepSize() { return Interface<cEngine>::Get()->GetStepSize(); }
// The script holds one reference until cResources_DestroyFontData.
iFontData *CreateScriptFont(const std::string &asName) {
  return Interface<cEngine>::Get()->GetResources()->GetFontManager()->CreateFontData(asName).Release();
}
void DestroyScriptFont(iFontData *apFont) {
  if (apFont) Interface<cEngine>::Get()->GetResources()->GetFontManager()->Destroy(apFont);
}
// Same for a material, until cResources_DestroyMaterial.
cMaterial *CreateScriptMaterial(const std::string &asName) {
  return Interface<cEngine>::Get()->GetResources()->GetMaterialManager()->CreateMaterial(asName).Release();
}
void DestroyScriptMaterial(cMaterial *apMaterial) {
  if (apMaterial) Interface<cEngine>::Get()->GetResources()->GetMaterialManager()->Destroy(apMaterial);
}
cLuxEffectHandler *GetEffectHandler() { return Interface<cLuxBase>::Get() ? Interface<cLuxBase>::Get()->mpEffectHandler : nullptr; }

void ScriptError(const std::string &s) { HPL_Error("Game", false, "[script] %s", s.c_str()); }
void ScriptWarning(const std::string &s) { HPL_Warning("Game", false, "[script] %s", s.c_str()); }
void ScriptLog(const std::string &s) { HPL_Info("Game", "[script] %s", s.c_str()); }

// ------------------------------------------------------------------ agents

iLuxEntity *ToAgent(iLuxEntity *entity) { return ScriptAgent(entity); }

// ------------------------------------------------------------------ cString_ helpers with arrays

void StringGetStringVec(asIScriptGeneric *g) {
  const std::string &s = **static_cast<std::string **>(g->GetAddressOfArg(0));
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(1));
  const std::string *sep = *static_cast<std::string **>(g->GetAddressOfArg(2));
  tStringVec v;
  // An empty separator means the engine defaults (space, tab, comma ...), as in retail.
  tString sSep = sep ? *sep : tString();
  cString::GetStringVec(s, v, sSep.empty() ? nullptr : &sSep);
  if (out)
    for (auto &x : v) out->InsertLast(&x);
}

// cString_GetNumericSuffix*: trailing digits of a name ("Knob_12" -> 12).
std::string StringGetNumericSuffix(const std::string &s) { return cString::GetNumericSuffix(s, nullptr); }
int StringGetNumericSuffixInt(const std::string &s, int alDefault) {
  tString sSuffix = cString::GetNumericSuffix(s, nullptr);
  return sSuffix.empty() ? alDefault : cString::ToInt(sSuffix.c_str(), alDefault);
}
float StringGetNumericSuffixFloat(const std::string &s, float afDefault) {
  tString sSuffix = cString::GetNumericSuffix(s, nullptr);
  return sSuffix.empty() ? afDefault : cString::ToFloat(sSuffix.c_str(), afDefault);
}

void StringGetFloatVec(asIScriptGeneric *g) {
  const std::string &s = **static_cast<std::string **>(g->GetAddressOfArg(0));
  auto *out = *static_cast<CScriptArray **>(g->GetAddressOfArg(1));
  const std::string *sep = *static_cast<std::string **>(g->GetAddressOfArg(2));
  tStringVec v;
  // An empty separator means the engine defaults (space, tab, comma ...), as in retail.
  tString sSep = sep ? *sep : tString();
  cString::GetStringVec(s, v, sSep.empty() ? nullptr : &sSep);
  if (out)
    for (auto &x : v) {
      float f = cString::ToFloat(x.c_str(), 0);
      out->InsertLast(&f);
    }
}

// "h:mm:ss.hh" style clock text (retail native; the E3 demo's helper_general.hps
// carries a script copy).
std::string SecondsToClockDisplay(float afSeconds, bool abHours, bool abMinutes, bool abSeconds, bool abHundredths) {
  if (afSeconds < 0) afSeconds = 0;
  int lTotal = (int)afSeconds;
  int lHours = lTotal / 3600, lMinutes = (lTotal / 60) % 60, lSecs = lTotal % 60;
  int lHundredths = (int)((afSeconds - (float)lTotal) * 100.0f);
  char buf[64];
  std::string s;
  auto add = [&](const char *sep, int v, bool pad) {
    snprintf(buf, sizeof(buf), pad ? "%s%02d" : "%s%d", s.empty() ? "" : sep, v);
    s += buf;
  };
  if (abHours) add(":", lHours, false);
  if (abMinutes) add(":", abHours ? lMinutes : lMinutes + lHours * 60, abHours);
  if (abSeconds) add(":", (abMinutes || abHours) ? lSecs : lTotal, abMinutes || abHours);
  if (abHundredths) add(".", lHundredths, true);
  return s;
}

// ------------------------------------------------------------------ script player

const std::string &PlayerStateGetName(cLuxScriptPlayerStateData *d) {
  static const std::string sEmpty;
  return IsNullObject(d) || !d->mpOwner ? sEmpty : d->mpOwner->GetName();
}
int PlayerStateGetId(cLuxScriptPlayerStateData *d) { return IsNullObject(d) ? -1 : d->mlId; }

const std::string &MoveStateGetName(cLuxScriptMoveStateData *d) {
  static const std::string sEmpty;
  return IsNullObject(d) || !d->mpOwner ? sEmpty : d->mpOwner->GetName();
}
int MoveStateGetId(cLuxScriptMoveStateData *d) { return IsNullObject(d) ? -1 : d->mlId; }
void MoveStateSetAutoUpdateSpeedSettings(cLuxScriptMoveStateData *d, bool b) {
  if (!IsNullObject(d) && d->mpOwner) d->mpOwner->SetAutoUpdateSpeedSettings(b);
}

// cInput_* by SOMA eAction id, mapped onto the Amnesia actions.
bool InputIsTriggered(int id) {
  int l = hpl3input::ScriptActionToLuxAction(id);
  return l >= 0 && Interface<cLuxBase>::Get() && Interface<cEngine>::Get()->GetInput()->IsTriggerd(l);
}
bool InputWasTriggered(int id) {
  int l = hpl3input::ScriptActionToLuxAction(id);
  return l >= 0 && Interface<cLuxBase>::Get() && Interface<cEngine>::Get()->GetInput()->WasTriggerd(l);
}
bool InputBecameTriggered(int id) {
  int l = hpl3input::ScriptActionToLuxAction(id);
  return l >= 0 && Interface<cLuxBase>::Get() && Interface<cEngine>::Get()->GetInput()->BecameTriggerd(l);
}

// ------------------------------------------------------------------ hud / language

const cVector2f &HudVirtualSize() { return Interface<cLuxBase>::Get()->mvHudVirtualSize; }
const cVector2f &HudVirtualCenterSize() { return Interface<cLuxBase>::Get()->mvHudVirtualCenterSize; }
const cVector2f &HudVirtualOffset() { return Interface<cLuxBase>::Get()->mvHudVirtualOffset; }
const cVector3f &HudVirtualStartPos() { return Interface<cLuxBase>::Get()->mvHudVirtualStartPos; }
// The visible screen in hud coordinates: the whole virtual size, starting at
// the (negative) letterbox offset.
const cVector2f &HudVirtualCenterScreenSize() { return Interface<cLuxBase>::Get()->mvHudVirtualSize; }
const cVector3f &HudVirtualCenterScreenStartPos() { return Interface<cLuxBase>::Get()->mvHudVirtualStartPos; }

const tWString &ResourcesTranslate(const tString &asCat, const tString &asName) {
  return Interface<cEngine>::Get()->GetResources()->Translate(asCat, asName);
}
const tString &GetCurrentLanguage() {
  static thread_local tString sLang;
  sLang = Interface<cLuxBase>::Get()->GetCurrentLanguage();
  return sLang;
}
tString GetDefaultGameLanguage() { return Interface<cLuxBase>::Get()->msDefaultGameLanguage; }

// void cSystem_GetAvailableVideoModes(array<cVector2l>&, array<int>&, array<int>&, int, int, bool)
void SystemGetAvailableVideoModes(asIScriptGeneric *g) {
  auto *sizes = *static_cast<CScriptArray **>(g->GetAddressOfArg(0));
  auto *bpps = *static_cast<CScriptArray **>(g->GetAddressOfArg(1));
  auto *rates = *static_cast<CScriptArray **>(g->GetAddressOfArg(2));
  int lMinBpp = *static_cast<int *>(g->GetAddressOfArg(3));
  int lMinRate = *static_cast<int *>(g->GetAddressOfArg(4));
  bool bRemoveDuplicates = *static_cast<bool *>(g->GetAddressOfArg(5));

  tVideoModeVec vModes;
  cPlatform::GetAvailableVideoModes(vModes, lMinBpp, lMinRate);
  std::vector<cVector2l> vSizes;
  std::vector<int> vBpps;
  // As retail: a separate list of the rates found, always starting with 30.
  std::vector<int> vRates = {30};
  auto addRate = [&](int alRate) {
    if (alRate > 0 && std::find(vRates.begin(), vRates.end(), alRate) == vRates.end()) vRates.push_back(alRate);
  };
  auto add = [&](const cVector2l &avSize, int alBpp) {
    if (avSize.x <= 0 || avSize.y <= 0) return;
    if (bRemoveDuplicates)
      for (const cVector2l &v : vSizes)
        if (v == avSize) return;
    vSizes.push_back(avSize);
    vBpps.push_back(alBpp);
  };
  for (const cVideoMode &mode : vModes) {
    add(mode.mvScreenSize, mode.mlBitsPerPixel);
    addRate(mode.mlRefreshRate);
  }
  // Never hand scripts an empty list: the options menu indexes into it.
  if (vSizes.empty()) {
    cVector2f vWin = Interface<cWindow>::Get()->GetSizeF();
    add(cVector2l((int)vWin.x, (int)vWin.y), 32);
  }
  if (vRates.size() == 1) addRate(60);
  for (size_t i = 0; i < vSizes.size(); ++i) {
    if (sizes) sizes->InsertLast(&vSizes[i]);
    if (bpps) bpps->InsertLast(&vBpps[i]);
  }
  if (rates)
    for (int &rate : vRates) rates->InsertLast(&rate);
}

// ------------------------------------------------------------------ includes

tString GameIncludeResolver(const tString &asInclude, const tString &) {
  if (!Interface<cLuxBase>::Get() || !Interface<cEngine>::Get()) return "";
  // HPL3 finds includes by file name anywhere in the resource directories.
  tWString sPath = Interface<cEngine>::Get()->GetResources()->GetFileSearcher()->GetFilePath(cString::GetFileName(asInclude));
  return cString::To8Char(sPath);
}

} // namespace

void InstallGameIncludeResolver() { cSqScript::SetIncludeResolver(GameIncludeResolver); }

void RegisterMathFunctions(hpl::IReflection &reflection) {
  RegisterMathExtraFunctions(reflection);
  reflection.RegFunc("void cString_GetStringVec(const tString&in asData, array<tString>&inout avVec, const tString&in asSeparator)",
          &StringGetStringVec);
  reflection.RegFunc("void cString_GetFloatVec(const tString&in asData, array<float> &inout avOutFloats, const tString&in asSepp)",
          &StringGetFloatVec);
  reflection.RegFunc("tString cString_GetNumericSuffix(const tString&in asStr)", &Gen<&StringGetNumericSuffix>);
  reflection.RegFunc("int cString_GetNumericSuffixInt(const tString&in aString, int alDefault=0)", &Gen<&StringGetNumericSuffixInt>);
  reflection.RegFunc("float cString_GetNumericSuffixFloat(const tString&in aString, float afDefault=0)",
          &Gen<&StringGetNumericSuffixFloat>);
}

void RegisterGameFunctions(hpl::IReflection &reflection) {
  RegisterImGuiFunctions(reflection);
  RegisterScreenTextFunctions(reflection);
  reflection.RegFunc("const cVector2f& cLux_GetHudVirtualSize()", &Gen<&HudVirtualSize>);
  reflection.RegFunc("const cVector2f& cLux_GetHudVirtualCenterSize()", &Gen<&HudVirtualCenterSize>);
  reflection.RegFunc("const cVector2f& cLux_GetHudVirtualOffset()", &Gen<&HudVirtualOffset>);
  reflection.RegFunc("const cVector3f& cLux_GetHudVirtualStartPos()", &Gen<&HudVirtualStartPos>);
  reflection.RegFunc("const cVector2f& cLux_GetHudVirtualCenterScreenSize()", &Gen<&HudVirtualCenterScreenSize>);
  reflection.RegFunc("const cVector3f& cLux_GetHudVirtualCenterScreenStartPos()", &Gen<&HudVirtualCenterScreenStartPos>);
  reflection.RegFunc("const tWString& cResources_Translate(const tString&in asCat, const tString&in asName)",
          &Gen<&ResourcesTranslate>);
  reflection.RegFunc("const tWString& cLux_Translate(const tString &in asCat, const tString &in asEntry)",
          &Gen<&ResourcesTranslate>);
  reflection.RegFunc("const tString& cLux_GetCurrentLanguage()", &Gen<&GetCurrentLanguage>);
  reflection.RegFunc("tString cLux_GetDefaultGameLanguage()", &Gen<&GetDefaultGameLanguage>);
  reflection.RegFunc("void cSystem_GetAvailableVideoModes(array<cVector2l> &inout avScreenSizes, array<int> &inout avBpps, "
          "array<int> &inout avMinRefreshRates, int alMinBpp, int alMinRefreshRate, bool abRemoveDuplicates)",
          &SystemGetAvailableVideoModes);
  reflection.RegFunc("bool cLux_IsPlayGoReady(int&out alETA)", &Gen<&IsPlayGoReady>);
  reflection.RegFunc("void cLux_AddDebugMessage(const tString&in asText, bool abCheckForDuplicates)", &Gen<&AddDebugMessage>);
  reflection.RegFunc("void cLux_AddDebugMessage(const tString&in asText)", &Gen<&AddDebugMessage1>);
  reflection.RegFunc("void cLux_AddTodoMessage(const tString&in asText, bool abCheckForDuplicates)", &Gen<&AddTodoMessage>);
  reflection.RegFunc("void cLux_AddTodoMessage(const tString&in asText)", &Gen<&AddTodoMessage1>);
  reflection.RegFunc("bool cLux_ScriptDebugOn()", &Gen<&ScriptDebugOn>);
  reflection.RegFunc("bool cLux_GetGodModeActivated()", &Gen<&GetGodModeActivated>);
  reflection.RegFunc("bool cLux_IsReadyToChangeMap()", &Gen<&IsReadyToChangeMap>);
  reflection.RegFunc("void cLux_SetMapPreloadPriority(eWorldStreamPriority aPrio)", &Gen<&SetMapPreloadPriority>);
  reflection.RegFunc("void cLux_PreloadMap(const tString&in asMapName, eWorldStreamPriority aPrio = eWorldStreamPriority_Normal)", &Gen<&PreloadMap>);
  reflection.RegFunc("bool cLux_IsStreamingMap()", &Gen<&IsStreamingMap>);
  reflection.RegFunc("cLuxMap@ cLux_GetPreloadMap()", &Gen<&GetPreloadMap>);
  reflection.RegFunc("cLuxMap@ cLux_GetCurrentMap()", &Gen<&GetCurrentMap>);
  reflection.RegFunc("cLuxPlayer@ cLux_GetPlayer()", &Gen<&GetPlayer>);
  reflection.RegFunc("bool cLux_IsChangingMap()", &Gen<&IsChangingMap>);
  reflection.RegFunc("void Error(const tString&in asText)", &Gen<&ScriptError>);
  reflection.RegFunc("void Warning(const tString&in asText)", &Gen<&ScriptWarning>);
  reflection.RegFunc("void Log(const tString&in asText)", &Gen<&ScriptLog>);
  reflection.RegFunc("tString String_SecondsToClockDisplay(float afSeconds, bool abShowHours, bool abShowMinutes, bool abShowSeconds, bool abShowHundredths)",
          &Gen<&SecondsToClockDisplay>);
  reflection.RegFunc("const tString& cLux_GetMainMenuFile()", &Gen<&GetMainMenuFile>);
  reflection.RegFunc("void cLux_StartMap(const tString&in asFile)", &Gen<&StartMap>);
  reflection.RegFunc("void cLux_StartNewGame()", &Gen<&StartNewGame>);
  reflection.RegFunc("bool cLux_GetSupportExplorationMode()", &Gen<&GetSupportExplorationMode>);
  reflection.RegFunc("bool cLux_GetExplorationModeActive()", &Gen<&GetExplorationMode>);
  reflection.RegFunc("void cLux_SetExplorationModeActive(bool abX)", &Gen<&SetExplorationMode>);
  reflection.RegFunc("cConfigFile@ cLux_GetUserConfig()", &Gen<&GetUserConfig>);
  reflection.RegFunc("cConfigFile@ cLux_GetKeyConfig()", &Gen<&GetKeyConfig>);
  reflection.RegFunc("cConfigFile@ cLux_GetGameConfig()", &Gen<&GetGameConfig>);
  reflection.RegFunc("bool cLux_ApplyUserConfig()", &Gen<&ApplyUserConfig>);
  reflection.RegFunc("bool cLux_IsSuperSamplingProviderAvailable(const tString &in asProvider)", &Gen<&IsSuperSamplingProviderAvailable>);
  reflection.RegFunc("int cLux_GetGraphicsPreset()", &Gen<&GetGraphicsPreset>);
  reflection.RegFunc("void cLux_SetGraphicsPreset(int alPreset)", &Gen<&SetGraphicsPreset>);
  reflection.RegFunc("int cLux_DetectGraphicsPreset()", &Gen<&DetectGraphicsPreset>);
  reflection.RegFunc("bool cLux_GetSaveConfigAtExit()", &Gen<&GetSaveConfigAtExit>);
  reflection.RegFunc("bool cLux_HasConfigLoadError(tString&out asError)", &Gen<&HasConfigLoadError>);
  reflection.RegFunc("void cLux_SetGamePaused(bool abX)", &Gen<&SetGamePaused>);
  reflection.RegFunc("bool cLux_GetGamePaused()", &Gen<&GetGamePaused>);
  reflection.RegFunc("cLuxMusicHandler@ cLux_GetMusicHandler()", &Gen<&GetMusicHandler>);
  reflection.RegFunc("bool cLux_PlayGuiSoundData( const tString&in asName, eSoundEntryType aDestType, float afVolMul, bool "
          "abSkipPreviousRandom)",
          &Gen<&PlayGuiSoundData>);
  reflection.RegFunc("bool cLux_PlayGuiSoundDataEx(const tString&in asName, eSoundEntryType aDestType, float afVolMul, bool "
          "abSkipPreviousRandom, cLuxSoundExtraData @apExtraData)",
          &Gen<&PlayGuiSoundDataEx>);
  reflection.RegFunc("void cLux_Exit()", &Gen<&ExitGame>);
  reflection.RegFunc("void cLux_ChangeMap(const tString&in asMapName, const tString&in asStartPos, const tString&in "
          "asTransferArea, const tString&in asStartSound, const tString&in asEndSound)",
          &Gen<&ChangeMap>);
  reflection.RegFunc("bool cLux_MapChangeIsTransfer()", &Gen<&MapChangeIsTransfer>);
  reflection.RegFunc("float cLux_GetStringDuration(const tWString&in asStr)", &Gen<&GetStringDuration>);
  reflection.RegFunc("void cLux_GetTextCatAndEntryFromString(const tString&in asData, tString &out asOutCat, tString &out asOutEntry)",
          &Gen<&GetTextCatAndEntryFromString>);
  reflection.RegFunc("iFontData@ cLux_GetDefaultFont()", &Gen<&GetDefaultFont>);
  reflection.RegFunc("float cEngine_GetStepSize()", &Gen<&GetStepSize>);
  reflection.RegFunc("iFontData@ cResources_CreateFontData(const tString&in asName)", &Gen<&CreateScriptFont>);
  reflection.RegFunc("void cResources_DestroyFontData(iFontData @apData)", &Gen<&DestroyScriptFont>);
  reflection.RegFunc("cMaterial@ cResources_CreateMaterial(const tString&in asName)", &Gen<&CreateScriptMaterial>);
  reflection.RegFunc("void cResources_DestroyMaterial(cMaterial @apMaterial)", &Gen<&DestroyScriptMaterial>);
  reflection.RegFunc("cLuxEffectHandler@ cLux_GetEffectHandler()", &Gen<&GetEffectHandler>);
  reflection.RegFunc("iScrUserModule_Interface@ cLux_GetUserModuleFromID(int alID)", &Gen<&GetUserModuleFromID>);
  reflection.RegFunc("iScrUserModule_Interface@ cLux_GetUserModuleFromName(const tString&in asName)", &Gen<&GetUserModuleFromName>);
  reflection.RegFunc("cLuxAgent@ cLux_ToAgent(iLuxEntity @apEntity)", &Gen<&ToAgent>);
  reflection.RegMethod("cLuxPlayerState", "const tString& GetName()", &GenObj<&PlayerStateGetName>);
  reflection.RegMethod("cLuxPlayerState", "int GetId()", &GenObj<&PlayerStateGetId>);
  reflection.RegMethod("cLuxMoveState", "const tString& GetName()", &GenObj<&MoveStateGetName>);
  reflection.RegMethod("cLuxMoveState", "int GetId()", &GenObj<&MoveStateGetId>);
  reflection.RegMethod("cLuxMoveState", "void SetAutoUpdateSpeedSettings(bool abX)", &GenObj<&MoveStateSetAutoUpdateSpeedSettings>);
  reflection.RegFunc("bool cInput_IsTriggered(int alId)", &Gen<&InputIsTriggered>);
  reflection.RegFunc("bool cInput_WasTriggered(int alId)", &Gen<&InputWasTriggered>);
  reflection.RegFunc("bool cInput_BecameTriggered(int alId)", &Gen<&InputBecameTriggered>);
  RegisterScriptArgFunctions(reflection);
  RegisterEntityFunctions(reflection);
  RegisterGameplayPhysicsFunctions(reflection);
  RegisterForceFieldFunctions(reflection);
  RegisterPostEffectFunctions(reflection);
  RegisterSoundFunctions(reflection);
  RegisterWorldFxFunctions(reflection);
  RegisterPropFunctions(reflection);
  RegisterTerminalFunctions(reflection);
}

} // namespace hpl3script
