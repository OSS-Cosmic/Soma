// SOMA screen text: cLux_ParseString, cLux_ParseStringIntoScreenText, cLux_DrawScreenText,
// cLux_DrawHint and cLux_HasTranslation, used by the hint handler (script/modules/HintHandler.hps)
// and other HUD text.
//
// Lang strings carry markup: $Input{Action} (the keys bound to a script eAction), $GAInput{..} and
// $GLayout{..} (gamepad variants) and [br] (line break). $Input names the controller's button
// instead while the player uses one. Keys are written out as text in brackets;
// the retail key/button icons (cLuxScreenTextIcon) are not produced, so the icon arrays stay empty.

#include "Hpl3ScriptApi.h"
#include "Hpl3ScriptApi_Structs.h"
#include "impl/ScriptBind.h"

#include <angelscript.h>
#include <scriptarray.h>

#include "LuxBase.h"
#include "LuxGamepadMapping.h"
#include "LuxHelpFuncs.h"
#include "LuxInputHandler.h"
#include "engine/Engine.h"
#include "gui/ImGui.h"
#include "input/Action.h"
#include "input/Input.h"
#include "resources/Resources.h"
#include "system/String.h"

#include <algorithm>
#include <cstring>

using namespace hpl;

namespace hpl3script {

namespace {

// SOMA script action (eAction_<Name>) -> Amnesia input action that carries its keys,
// where the names differ
// (see the pairs in LuxScriptInput.cpp).
struct ActionAlias { const char *mpScript; const char *mpLux; };
const ActionAlias gvActionAliases[] = {
    {"Examine", "Journal"},         {"AnalogLean", "Lean"},
    {"OpenMenu", "Exit"},           {"MenuCancel", "Exit"},
    {"MenuConfirm", "UIPrimary"},   {"MenuLeftMouse", "LeftClick"}, {"MenuUp", "UIArrowUp"},
    {"MenuDown", "UIArrowDown"},    {"MenuLeft", "UIArrowLeft"},    {"MenuRight", "UIArrowRight"},
};

bool IsGamepadInput(const tString &asType) { return asType.rfind("Gamepad", 0) == 0; }

bool UsesGamepad() {
  cLuxBase *pBase = Interface<cLuxBase>::Get();
  return pBase && pBase->mpInputHandler && pBase->mpInputHandler->GetGamepadWasLastDeviceUsed();
}

// Empty for an action no controller button does.
tWString ButtonNameForAction(const tString &asScriptAction) {
  cLuxBase *pBase = Interface<cLuxBase>::Get();
  const bool bLeftHanded = pBase && pBase->mpInputHandler && pBase->mpInputHandler->IsGamepadLeftHanded();
  const char *sControl = luxpad::GetControl(bLeftHanded ? "Left" : "Right", asScriptAction);
  if (sControl == nullptr) return tWString();
  return _W("[") + cString::To16Char(luxpad::GetControlName(sControl)) + _W("]");
}

tWString KeyNamesForAction(const tString &asScriptAction) {
  tString sLux = asScriptAction;
  for (const ActionAlias &a : gvActionAliases)
    if (asScriptAction == a.mpScript) { sLux = a.mpLux; break; }

  cAction *pAction = Interface<cLuxBase>::Get() && Interface<cEngine>::Get() ? Interface<cEngine>::Get()->GetInput()->GetAction(sLux) : nullptr;
  if (pAction == nullptr) return cString::To16Char(asScriptAction);

  cResources *pResources = Interface<cEngine>::Get()->GetResources();
  tWString sOut;
  for (int i = 0; i < pAction->GetSubActionNum(); ++i) {
    iSubAction *pSub = pAction->GetSubAction(i);
    if (IsGamepadInput(pSub->GetInputType())) continue;
    const tString sInput = pSub->GetInputName();
    if (!sOut.empty()) sOut += _W(" / ");
    sOut += pResources->TranslateOr("ButtonNames", sInput, cString::To16Char(sInput));
  }
  if (sOut.empty()) return cString::To16Char(asScriptAction);
  return _W("[") + sOut + _W("]");
}

tWString ExpandCommand(const tWString &asCommand, const tWString &asArg, bool abGamepad) {
  const tString sArg = cString::To8Char(asArg);
  if (asCommand == _W("Input") || asCommand == _W("GAInput")) {
    // $GAInput{..} names a stick, whatever the player is using.
    const tWString sButton = abGamepad || asCommand == _W("GAInput") ? ButtonNameForAction(sArg) : tWString();
    return sButton.empty() ? KeyNamesForAction(sArg) : sButton;
  }
  if (asCommand == _W("GLayout")) return asArg == _W("DPAD") ? tWString(_W("D-Pad")) : asArg;
  return asArg;
}

bool IsAlpha(wchar_t c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

tWString ParseString(const tWString &asInput, bool abGamepad) {
  tWString sOut;
  sOut.reserve(asInput.size());
  for (size_t i = 0; i < asInput.size(); ++i) {
    const wchar_t c = asInput[i];
    if (c == '$') {
      size_t j = i + 1;
      while (j < asInput.size() && IsAlpha(asInput[j])) ++j;
      if (j > i + 1 && j < asInput.size() && asInput[j] == '{') {
        const size_t lEnd = asInput.find('}', j + 1);
        if (lEnd != tWString::npos) {
          sOut += ExpandCommand(asInput.substr(i + 1, j - i - 1), asInput.substr(j + 1, lEnd - j - 1), abGamepad);
          i = lEnd;
          continue;
        }
      }
    } else if (c == '[' && asInput.compare(i, 4, _W("[br]")) == 0) {
      sOut += '\n';
      i += 3;
      continue;
    }
    sOut += c;
  }
  return sOut;
}

tWString ParseStringForActiveDevice(const tWString &asInput) { return ParseString(asInput, UsesGamepad()); }

bool HasTranslation(const tString &asCat, const tString &asEntry) {
  return Interface<cLuxBase>::Get() && Interface<cEngine>::Get() && Interface<cEngine>::Get()->GetResources()->HasTranslation(asCat, asEntry);
}

// Wraps text to lines of at most afWidth; explicit newlines always break.
void WrapLines(cImGui *apImGui, const cImGuiFont &aFont, const tWString &asText, float afWidth,
               std::vector<tWString> &avOut) {
  size_t lStart = 0;
  while (lStart <= asText.size()) {
    size_t lEnd = asText.find('\n', lStart);
    if (lEnd == tWString::npos) lEnd = asText.size();
    const tWString sPara = asText.substr(lStart, lEnd - lStart);
    if (sPara.empty() || apImGui == nullptr || afWidth <= 0) {
      avOut.push_back(sPara);
    } else {
      std::vector<tWString> vRows;
      std::vector<bool> vNewLine;
      apImGui->GetFontWordWrapRows(aFont, 1.0f, sPara, afWidth, vRows, vNewLine);
      if (vRows.empty()) avOut.push_back(sPara);
      else avOut.insert(avOut.end(), vRows.begin(), vRows.end());
    }
    lStart = lEnd + 1;
  }
}

// void cLux_ParseStringIntoScreenText(const tWString &in, cImGui@, const cLuxScreenTextFormatParameters &,
//   array<tWString> &out, array<cLuxScreenTextIcon@> &out, array<array<int>> &out, float &out, float &out, bool)
void ParseStringIntoScreenText(asIScriptGeneric *g) {
  const tWString &sIn = *static_cast<const tWString *>(g->GetArgAddress(0));
  auto *pImGui = static_cast<cImGui *>(g->GetArgObject(1));
  const auto &params = *static_cast<const S_cLuxScreenTextFormatParameters *>(g->GetArgAddress(2));
  auto *pOutLines = static_cast<CScriptArray *>(g->GetArgAddress(3));
  auto *pOutIconsPerLine = static_cast<CScriptArray *>(g->GetArgAddress(5));
  auto *pMaxLineHeight = static_cast<float *>(g->GetArgAddress(6));
  auto *pDisplayTime = static_cast<float *>(g->GetArgAddress(7));

  const tWString sText = ParseString(sIn, g->GetArgByte(8) != 0);
  std::vector<tWString> vLines;
  WrapLines(pImGui, params.mLabelText.mFont, sText, params.mfOutputLineWidth, vLines);

  if (pOutLines) {
    pOutLines->Resize(0);
    for (tWString &l : vLines) pOutLines->InsertLast(&l);
  }
  if (pOutIconsPerLine) {
    pOutIconsPerLine->Resize(0);
    asITypeInfo *pLineType = pOutIconsPerLine->GetArrayObjectType()->GetSubType();
    for (size_t i = 0; i < vLines.size() && pLineType; ++i) {
      CScriptArray *pLine = CScriptArray::Create(pLineType, asUINT(0));
      pOutIconsPerLine->InsertLast(pLine);
      pLine->Release();
    }
  }
  if (pMaxLineHeight) *pMaxLineHeight = params.mLabelText.mFont.mvSize.y;
  if (pDisplayTime)
    *pDisplayTime = Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpHelpFuncs ? Interface<cLuxBase>::Get()->mpHelpFuncs->GetStringDuration(sText) : 3.0f;
}

// cLux_DrawScreenText / cLux_DrawHint(cImGui@, float, const cImGuiLabelData &in, const cVector3f &in, float afLineWidth,
//   float afLineSpacing, const array<tWString> &in, const array<cLuxScreenTextIcon@> &in, const array<array<int>> &in)
void DrawLines(asIScriptGeneric *g, bool abCenter) {
  auto *pImGui = static_cast<cImGui *>(g->GetArgObject(0));
  const auto &label = *static_cast<const cImGuiLabelData *>(g->GetArgAddress(2));
  const cVector3f &vPos = *static_cast<const cVector3f *>(g->GetArgAddress(3));
  const float fLineWidth = g->GetArgFloat(4);
  const float fLineSpacing = g->GetArgFloat(5);
  auto *pLines = static_cast<const CScriptArray *>(g->GetArgAddress(6));
  if (pImGui == nullptr || pLines == nullptr) return;

  cImGuiLabelData lineLabel = label;
  if (abCenter) lineLabel.mFontAlign = eFontAlign_Center;
  const float fFontH = label.mFont.mvSize.y;
  const float fStep = std::max(fFontH, fLineSpacing);
  for (asUINT i = 0; i < pLines->GetSize(); ++i) {
    const tWString &sLine = *static_cast<const tWString *>(pLines->At(i));
    if (sLine.empty()) continue;
    pImGui->DoLabel(sLine, lineLabel, vPos + cVector3f(0, fStep * float(i), 0), cVector2f(fLineWidth, fFontH));
  }
}
void DrawScreenText(asIScriptGeneric *g) { DrawLines(g, false); }
void DrawHint(asIScriptGeneric *g) { DrawLines(g, true); }

} // namespace

void RegisterScreenTextFunctions(hpl::IReflection &reflection) {
  reflection.RegFunc("tWString cLux_ParseString(const tWString&in asInput)", &hpl::script::Gen<&ParseStringForActiveDevice>);
  reflection.RegFunc("bool cLux_HasTranslation(const tString &in asCat, const tString &in asEntry)",
          &hpl::script::Gen<&HasTranslation>);
  reflection.RegFunc("void cLux_ParseStringIntoScreenText(const tWString &in asInput, cImGui @apImGui, "
          "const cLuxScreenTextFormatParameters &aFormatParams, array<tWString> &out aOutLines, "
          "array<cLuxScreenTextIcon@> &out aIconArray, array<array<int>> &out aOutIconsPerLine, "
          "float &out afMaxLineHeight, float &out afDisplayTime, bool abTriggeredByGamepad)",
          &ParseStringIntoScreenText);
  reflection.RegFunc("void cLux_DrawScreenText(cImGui @apImGui, float afTimeStep, const cImGuiLabelData &in aLabel, "
          "const cVector3f &in avPosition, float afLineWidth, float afLineSpacing, const array<tWString> &in avTextLines, "
          "const array<cLuxScreenTextIcon@> &in avIcons, const array<array<int>> &in avIconsPerLine)",
          &DrawScreenText);
  reflection.RegFunc("void cLux_DrawHint(cImGui @apImGui, float afTimeStep, const cImGuiLabelData &in aLabel, "
          "const cVector3f &in avPosition, float afLineWidth, float afLineSpacing, const array<tWString> &in avTextLines, "
          "const array<cLuxScreenTextIcon@> &in avIcons, const array<array<int>> &in avIconsPerLine)",
          &DrawHint);
}

} // namespace hpl3script
