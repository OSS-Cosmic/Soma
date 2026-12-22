// HPL3 script API: Terminal_ globals. The callback setters run the terminal
// prop's _Global_ handler; the rest work on the cLuxProp and its GUI directly,
// as retail does.

#include "Hpl3ScriptApi.h"
#include "Hpl3ScriptHelpers.h"
#include "engine/Engine.h"
#include "impl/ScriptBind.h"

#include <string>
#include <vector>

#include "LuxGuiHandler.h"
#include "LuxProp.h"
#include "gui/ImGui.h"

using namespace hpl;

namespace hpl3script {

namespace {

void TerminalSetAllowInteraction(const std::string &asName, bool abX) {
  SetGlobalFuncArgBool(0, abX);
  RunPropGlobalAll(asName, "cScrPropTerminal", "_Global_SetAllowInteraction", "Terminal_SetAllowInteraction");
}
void TerminalSetOnGuiFunction(const std::string &asName, const std::string &asX) {
  SetGlobalFuncArgString(0, asX);
  RunPropGlobalAll(asName, "cScrPropTerminal", "_Global_SetOnGuiFunction", "Terminal_SetOnGuiFunction");
}
void TerminalSetEnterCallback(const std::string &asName, const std::string &asX) {
  SetGlobalFuncArgString(0, asX);
  RunPropGlobalAll(asName, "cScrPropTerminal", "_Global_SetEnterCallback", "Terminal_SetEnterCallback");
}
void TerminalSetLeaveCallback(const std::string &asName, const std::string &asX) {
  SetGlobalFuncArgString(0, asX);
  RunPropGlobalAll(asName, "cScrPropTerminal", "_Global_SetLeaveCallback", "Terminal_SetLeaveCallback");
}

// Terminal natives (retail works on the cLuxProp and its GUI directly).
void TerminalSetGuiActive(const std::string &asName, bool abX, float afFadeTime) {
  if (gpGuiHandler) for (iLuxProp *p : Props(asName, "Terminal_SetGuiActive")) gpGuiHandler->SetPropGuiActive(p, abX, afFadeTime);
}
bool TerminalIsGuiActive(const std::string &asName) {
  std::vector<iLuxProp *> v = Props(asName, "Terminal_IsGuiActive");
  return gpGuiHandler && !v.empty() && gpGuiHandler->IsPropGuiActive(v[0]);
}
void TerminalSetUpdateWhenOutOfView(const std::string &asName, bool abX) {
  if (gpGuiHandler) for (iLuxProp *p : Props(asName, "Terminal_SetUpdateWhenOutOfView")) gpGuiHandler->SetPropGuiUpdateWhenOutOfView(p, abX);
}
void TerminalForceCacheUpdate(const std::string &asName) {
  if (gpGuiHandler) for (iLuxProp *p : Props(asName, "Terminal_ForceCacheUpdate")) gpGuiHandler->ForcePropGuiUpdate(p);
}
void TerminalSetFPSWhenIdle(const std::string &asName, float afFPS) {
  if (gpGuiHandler) for (iLuxProp *p : Props(asName, "Terminal_SetFPSWhenIdle")) gpGuiHandler->SetPropGuiVariableFPS(p, afFPS);
}

// The prop GUIs matching asName (props without a GUI are skipped).
std::vector<cImGui *> TerminalImGuis(const std::string &asName, const char *asCaller) {
  std::vector<cImGui *> out;
  if (!gpGuiHandler) return out;
  for (iLuxProp *p : Props(asName, asCaller))
    if (cImGui *g = gpGuiHandler->GetPropImGui(p)) out.push_back(g);
  return out;
}
cImGui *TerminalImGui(const std::string &asName, const char *asCaller) {
  std::vector<cImGui *> v = TerminalImGuis(asName, asCaller);
  return v.empty() ? nullptr : v[0];
}

void TerminalSetShowMouse(const std::string &asName, bool abX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_SetShowMouse")) g->SetShowMouse(abX);
}

int TerminalGetImGuiStateInt(const std::string &asName, const std::string &asVar, int alDef) {
  cImGui *g = TerminalImGui(asName, "Terminal_GetImGuiStateInt");
  return g ? g->GetStateInt(asVar, alDef) : alDef;
}
bool TerminalGetImGuiStateBool(const std::string &asName, const std::string &asVar, bool abDef) {
  cImGui *g = TerminalImGui(asName, "Terminal_GetImGuiStateBool");
  return g ? g->GetStateInt(asVar, abDef ? 1 : 0) != 0 : abDef;
}
float TerminalGetImGuiStateFloat(const std::string &asName, const std::string &asVar, float afDef) {
  cImGui *g = TerminalImGui(asName, "Terminal_GetImGuiStateFloat");
  return g ? g->GetStateFloat(asVar, afDef) : afDef;
}
cVector3f TerminalGetImGuiStateVector3f(const std::string &asName, const std::string &asVar, const cVector3f &avDef) {
  cImGui *g = TerminalImGui(asName, "Terminal_GetImGuiStateVector3f");
  return g ? g->GetStateVector3f(asVar, avDef) : avDef;
}
cColor TerminalGetImGuiStateColor(const std::string &asName, const std::string &asVar, const cColor &aDef) {
  cImGui *g = TerminalImGui(asName, "Terminal_GetImGuiStateColor");
  return g ? g->GetStateColor(asVar, aDef) : aDef;
}
void TerminalSetImGuiStateInt(const std::string &asName, const std::string &asVar, int alX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_SetImGuiStateInt")) g->SetStateInt(asVar, alX);
}
void TerminalSetImGuiStateBool(const std::string &asName, const std::string &asVar, bool abX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_SetImGuiStateBool")) g->SetStateInt(asVar, abX ? 1 : 0);
}
void TerminalSetImGuiStateFloat(const std::string &asName, const std::string &asVar, float afX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_SetImGuiStateFloat")) g->SetStateFloat(asVar, afX);
}
void TerminalSetImGuiStateVector3f(const std::string &asName, const std::string &asVar, const cVector3f &avX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_SetImGuiStateVector3f")) g->SetStateVector3f(asVar, avX);
}
void TerminalSetImGuiStateColor(const std::string &asName, const std::string &asVar, const cColor &aX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_SetImGuiStateColor")) g->SetStateColor(asVar, aX);
}
void TerminalIncImGuiStateInt(const std::string &asName, const std::string &asVar, int alX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_IncImGuiStateInt")) g->IncStateInt(asVar, alX);
}
void TerminalIncImGuiStateFloat(const std::string &asName, const std::string &asVar, float afX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_IncImGuiStateFloat")) g->IncStateFloat(asVar, afX);
}
void TerminalIncImGuiStateVector3f(const std::string &asName, const std::string &asVar, const cVector3f &avX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_IncImGuiStateVector3f")) g->IncStateVector3f(asVar, avX);
}
void TerminalIncImGuiStateColor(const std::string &asName, const std::string &asVar, const cColor &aX) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_IncImGuiStateColor")) g->IncStateColor(asVar, aX);
}
// The script declarations take the fade goal by value.
void TerminalFadeImGuiStateFloat(const std::string &asName, const std::string &asVar, float afGoal, float afTime,
                                 eEasing aType, bool abReplace) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_FadeImGuiStateFloat")) g->FadeStateFloat(asVar, afGoal, afTime, aType, abReplace);
}
void TerminalFadeImGuiStateVector3f(const std::string &asName, const std::string &asVar, cVector3f avGoal, float afTime,
                                    eEasing aType, bool abReplace) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_FadeImGuiStateVector3f")) g->FadeStateVector3f(asVar, avGoal, afTime, aType, abReplace);
}
void TerminalFadeImGuiStateColor(const std::string &asName, const std::string &asVar, cColor aGoal, float afTime,
                                 eEasing aType, bool abReplace) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_FadeImGuiStateColor")) g->FadeStateColor(asVar, aGoal, afTime, aType, abReplace);
}
void TerminalStopImGuiFade(const std::string &asName, const std::string &asVar) {
  for (cImGui *g : TerminalImGuis(asName, "Terminal_StopImGuiFade")) g->StopFade(asVar);
}

} // namespace

void RegisterTerminalFunctions(hpl::IReflection &reflection) {
  reflection.RegFunc("void Terminal_SetAllowInteraction(const tString& in asName, bool abX)", &Gen<&TerminalSetAllowInteraction>);
  reflection.RegFunc("void Terminal_SetOnGuiFunction(const tString& in asName, const tString& in asCallback)", &Gen<&TerminalSetOnGuiFunction>);
  reflection.RegFunc("void Terminal_SetEnterCallback(const tString& in asName, const tString& in asCallback)", &Gen<&TerminalSetEnterCallback>);
  reflection.RegFunc("void Terminal_SetLeaveCallback(const tString& in asName, const tString& in asCallback)", &Gen<&TerminalSetLeaveCallback>);
  reflection.RegFunc("void Terminal_SetGuiActive(const tString& in asName, bool abX, float afFadeTime=0.0f)", &Gen<&TerminalSetGuiActive>);
  reflection.RegFunc("bool Terminal_IsGuiActive(const tString& in asName)", &Gen<&TerminalIsGuiActive>);
  reflection.RegFunc("void Terminal_SetUpdateWhenOutOfView(const tString& in asName, bool abX)", &Gen<&TerminalSetUpdateWhenOutOfView>);
  reflection.RegFunc("void Terminal_ForceCacheUpdate(const tString& in asName)", &Gen<&TerminalForceCacheUpdate>);
  reflection.RegFunc("void Terminal_SetFPSWhenIdle(const tString& in asName, float afFPS)", &Gen<&TerminalSetFPSWhenIdle>);
  reflection.RegFunc("void Terminal_SetShowMouse(const tString& in asPropName, bool abShow)", &Gen<&TerminalSetShowMouse>);
  reflection.RegFunc("int Terminal_GetImGuiStateInt(const tString&in asPropName, const tString&in asVarName, int alDefault=0)", &Gen<&TerminalGetImGuiStateInt>);
  reflection.RegFunc("bool Terminal_GetImGuiStateBool(const tString&in asPropName, const tString&in asVarName, bool alDefault=false)", &Gen<&TerminalGetImGuiStateBool>);
  reflection.RegFunc("float Terminal_GetImGuiStateFloat(const tString&in asPropName, const tString&in asVarName, float afDefault=0.0f)", &Gen<&TerminalGetImGuiStateFloat>);
  reflection.RegFunc("cVector3f Terminal_GetImGuiStateVector3f(const tString&in asPropName, const tString&in asVarName, const cVector3f&in avDefault)", &Gen<&TerminalGetImGuiStateVector3f>);
  reflection.RegFunc("cColor Terminal_GetImGuiStateColor(const tString&in asPropName, const tString&in asVarName, const cColor&in aDefault)", &Gen<&TerminalGetImGuiStateColor>);
  reflection.RegFunc("void Terminal_SetImGuiStateInt(const tString&in asPropName, const tString&in asVarName, int alVal)", &Gen<&TerminalSetImGuiStateInt>);
  reflection.RegFunc("void Terminal_SetImGuiStateBool(const tString&in asPropName, const tString&in asVarName, bool abVal)", &Gen<&TerminalSetImGuiStateBool>);
  reflection.RegFunc("void Terminal_SetImGuiStateFloat(const tString&in asPropName, const tString&in asVarName, float afVal)", &Gen<&TerminalSetImGuiStateFloat>);
  reflection.RegFunc("void Terminal_SetImGuiStateVector3f(const tString&in asPropName, const tString&in asVarName, const cVector3f&in avVal)", &Gen<&TerminalSetImGuiStateVector3f>);
  reflection.RegFunc("void Terminal_SetImGuiStateColor(const tString&in asPropName, const tString&in asVarName, const cColor&in aVal)", &Gen<&TerminalSetImGuiStateColor>);
  reflection.RegFunc("void Terminal_IncImGuiStateInt(const tString&in asPropName, const tString&in asVarName, int alVal)", &Gen<&TerminalIncImGuiStateInt>);
  reflection.RegFunc("void Terminal_IncImGuiStateFloat(const tString&in asPropName, const tString&in asVarName, float afVal)", &Gen<&TerminalIncImGuiStateFloat>);
  reflection.RegFunc("void Terminal_IncImGuiStateVector3f(const tString&in asPropName, const tString&in asVarName, const cVector3f&in avVal)", &Gen<&TerminalIncImGuiStateVector3f>);
  reflection.RegFunc("void Terminal_IncImGuiStateColor(const tString&in asPropName, const tString&in asVarName, const cColor&in aVal)", &Gen<&TerminalIncImGuiStateColor>);
  reflection.RegFunc("void Terminal_FadeImGuiStateFloat(const tString&in asPropName, const tString&in asVarName, float afGoalVal, float afTime, eEasing aType=eEasing_QuadInOut, bool abReplaceIfExist=true)", &Gen<&TerminalFadeImGuiStateFloat>);
  reflection.RegFunc("void Terminal_FadeImGuiStateVector3f(const tString&in asPropName, const tString&in asVarName, cVector3f avGoalVal, float afTime, eEasing aType=eEasing_QuadInOut, bool abReplaceIfExist=true)", &Gen<&TerminalFadeImGuiStateVector3f>);
  reflection.RegFunc("void Terminal_FadeImGuiStateColor(const tString&in asPropName, const tString&in asVarName, cColor aGoalVal, float afTime, eEasing aType=eEasing_QuadInOut, bool abReplaceIfExist=true)", &Gen<&TerminalFadeImGuiStateColor>);
  reflection.RegFunc("void Terminal_StopImGuiFade(const tString&in asPropName, const tString&in asVarName)", &Gen<&TerminalStopImGuiFade>);
}

} // namespace hpl3script
