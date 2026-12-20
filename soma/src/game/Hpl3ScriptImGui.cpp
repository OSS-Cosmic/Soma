// HPL3 ImGui script API: the hand-written part. Most cImGui methods are
// registered in cImGui::Reflect. The remaining adapters cover constructors,
// array out-parameters and the cLux_ globals
// that reach the game's ImGui instances (cLuxGuiHandler).

#include "Hpl3ScriptApi.h"
#include "Hpl3ScriptApi_Structs.h"
#include "impl/ScriptBind.h"

#include <angelscript.h>
#include <scriptarray.h>

#include "LuxGuiHandler.h"
#include "gui/ImGui.h"
#include "gui/GuiSet.h"
#include "gui/Gui.h"
#include "gui/GuiGfxElement.h"
#include "LuxBase.h"
#include "LuxConfigHandler.h"
#include "engine/Engine.h"
#include "graphics/Window.h"

using namespace hpl;

namespace hpl3script {

namespace {

cImGui *CurrentImGui() { return gpGuiHandler ? gpGuiHandler->GetCurrentImGui() : nullptr; }
cImGui *GameHudImGui() { return gpGuiHandler ? gpGuiHandler->GetGameHudImGui() : nullptr; }
cImGui *InputFocusImGui() { return gpGuiHandler ? gpGuiHandler->GetInputFocusImGui() : nullptr; }
cImGui *PrevInputFocusImGui() { return gpGuiHandler ? gpGuiHandler->GetPrevInputFocusImGui() : nullptr; }
cLuxGuiHandler *GuiHandler() { return gpGuiHandler; }
void SetImGuiInputFocus(cImGui *apImGui, bool abShowMouse) {
  if (gpGuiHandler) gpGuiHandler->SetImGuiInputFocus(apImGui, abShowMouse);
}

// Scripts get null-object stubs instead of null; ignore calls on those.
void HandlerSetGameHudInputFocus(cLuxGuiHandler *h, bool abX) {
  if (h && !IsNullObject(h)) h->SetGameHudInputFocus(abX);
}
bool HandlerGetGameHudInputFocus(cLuxGuiHandler *h) {
  return h && !IsNullObject(h) && h->GetGameHudInputFocus();
}

// cLuxScriptImGui@ cLux_CreateScriptImGui(name, registerForDrawing, skipReset)
void CreateScriptImGui(asIScriptGeneric *g) {
  const std::string &name = **static_cast<std::string **>(g->GetAddressOfArg(0));
  asIScriptEngine *engine = g->GetEngine();
  asITypeInfo *type = engine->GetTypeInfoByName("cLuxScriptImGui");
  if (gpGuiHandler == nullptr || type == nullptr) {
    g->SetReturnObject(nullptr);
    return;
  }
  void *obj = engine->CreateScriptObject(type);
  if (obj) static_cast<S_cLuxScriptImGui *>(obj)->mpImGui = gpGuiHandler->CreateScriptImGui(name);
  g->SetReturnObject(obj); // AddRefs
  if (obj) engine->ReleaseScriptObject(obj, type);
}

// cImGuiGfx / cImGuiFont constructors.
void GfxConstructFile(const std::string &asFile, void *mem) { new (mem) cImGuiGfx(asFile); }
void GfxConstructFileType(const std::string &asFile, eImGuiGfx aType, void *mem) { new (mem) cImGuiGfx(asFile, aType); }
void GfxConstructFileMaterial(const std::string &asFile, eGuiMaterial aMat, void *mem) { new (mem) cImGuiGfx(asFile, aMat); }
void FontConstruct(const std::string &asFile, const cVector2f &avSize, void *mem) { new (mem) cImGuiFont(asFile, avSize); }

void GfxCtor1(asIScriptGeneric *g) {
  GfxConstructFile(**static_cast<std::string **>(g->GetAddressOfArg(0)), g->GetObject());
}
void GfxCtor2(asIScriptGeneric *g) {
  GfxConstructFileType(**static_cast<std::string **>(g->GetAddressOfArg(0)),
                       *static_cast<eImGuiGfx *>(g->GetAddressOfArg(1)), g->GetObject());
}
void GfxCtor3(asIScriptGeneric *g) {
  GfxConstructFileMaterial(**static_cast<std::string **>(g->GetAddressOfArg(0)),
                           *static_cast<eGuiMaterial *>(g->GetAddressOfArg(1)), g->GetObject());
}
void FontCtor(asIScriptGeneric *g) {
  FontConstruct(**static_cast<std::string **>(g->GetAddressOfArg(0)),
                **static_cast<cVector2f **>(g->GetAddressOfArg(1)), g->GetObject());
}

// void GetFontWordWrapRows(const cImGuiFont&in, float, const tWString&in, float,
//                          array<tWString>&out, array<bool>&out)
void GetFontWordWrapRows(asIScriptGeneric *g) {
  auto *self = static_cast<cImGui *>(g->GetObject());
  const cImGuiFont &font = **static_cast<cImGuiFont **>(g->GetAddressOfArg(0));
  float sizeMul = g->GetArgFloat(1);
  const std::wstring &text = **static_cast<std::wstring **>(g->GetAddressOfArg(2));
  float lineWidth = g->GetArgFloat(3);
  auto *outLines = *static_cast<CScriptArray **>(g->GetAddressOfArg(4));
  auto *outNewLine = g->GetArgCount() > 5 ? *static_cast<CScriptArray **>(g->GetAddressOfArg(5)) : nullptr;
  if (self == nullptr || IsNullObject(self)) return;
  std::vector<tWString> lines;
  std::vector<bool> newLines;
  self->GetFontWordWrapRows(font, sizeMul, text, lineWidth, lines, newLines);
  if (outLines)
    for (auto &l : lines) outLines->InsertLast(&l);
  if (outNewLine)
    for (bool b : newLines) outNewLine->InsertLast(&b);
}

void GfxSetFile(cImGuiGfx *self, const std::string &asFile) { self->SetFile(asFile); }
const std::string &GfxGetFile(const cImGuiGfx *self) { return self->msFile; }
const std::string &FontGetFile(const cImGuiFont *self) { return self->msFile; }
void FontSetFile(cImGuiFont *self, const std::string &asFile) { self->SetFile(asFile); }
void WindowSetPadding(cImGuiWindowData *self, float afTop, float afRight, float afBottom, float afLeft) {
  self->mfPaddingTop = afTop; self->mfPaddingRight = afRight;
  self->mfPaddingBottom = afBottom; self->mfPaddingLeft = afLeft;
}
void WindowSetLabelPadding(cImGuiWindowData *self, float afTop, float afRight, float afBottom, float afLeft) {
  self->mfLabelPaddingTop = afTop; self->mfLabelPaddingRight = afRight;
  self->mfLabelPaddingBottom = afBottom; self->mfLabelPaddingLeft = afLeft;
}

// HPL2 returns the virtual size by value; scripts take a reference.
const cVector2f &GuiSetGetVirtualSize(cGuiSet *apSet) {
  static thread_local cVector2f vSize;
  vSize = apSet && !IsNullObject(apSet) ? apSet->GetVirtualSize() : cVector2f(0);
  return vSize;
}
// Legacy gui gfx (player crosshair etc. draw with cGuiSet::DrawGfx).
cGuiSet *GameHudSet() { return Interface<cLuxBase>::Get()->mpGameHudSet; }
cGuiGfxElement *GuiCreateGfxImage(const std::string &asFile, int aMaterial) {
  return Interface<cEngine>::Get()->GetGui()->CreateGfxImage(asFile, (eGuiMaterial)aMaterial);
}
cGuiGfxElement *GuiCreateGfxImageColor(const std::string &asFile, int aMaterial, const cColor &aColor) {
  return Interface<cEngine>::Get()->GetGui()->CreateGfxImage(asFile, (eGuiMaterial)aMaterial, aColor);
}
cGuiGfxElement *GuiCreateGfxFilledRect(const cColor &aColor, int aMaterial) {
  return Interface<cEngine>::Get()->GetGui()->CreateGfxFilledRect(aColor, (eGuiMaterial)aMaterial);
}
const cVector2f &GfxElementGetImageSize(cGuiGfxElement *apGfx) {
  static thread_local cVector2f vSize;
  vSize = apGfx && !IsNullObject(apGfx) ? apGfx->GetImageSize() : cVector2f(0);
  return vSize;
}
// iLowLevelGraphics is not bound (cGraphics_GetLowLevel gives the inert
// object); the screen size comes from the window. A raw generic, not GenObj:
// GenObj skips calls on the inert object and returns (0,0), which turns the
// menu's aspect ratio (size / size.y) into NaN and every position with it.
void LowLevelGraphicsGetScreenSizeFloat(asIScriptGeneric *g) {
  new (g->GetAddressOfReturnLocation()) cVector2f(Interface<cWindow>::Get()->GetSizeF());
}

// Same inert-object reason: the options brightness slider sets the gamma
// live through the config handler (saved as Graphics.Brightness).
void LowLevelGraphicsSetBrightness(asIScriptGeneric *g) {
  if (Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpConfigHandler) Interface<cLuxBase>::Get()->mpConfigHandler->SetGamma(g->GetArgFloat(0));
}

} // namespace

void RegisterImGuiFunctions(asIScriptEngine *) {
  RegFunc("cImGui@ cLux_GetCurrentImGui()", &Gen<&CurrentImGui>);
  RegFunc("cImGui@ cLux_GetGameHudImGui()", &Gen<&GameHudImGui>);
  RegFunc("cImGui@ cLux_GetInputFocusImGui()", &Gen<&InputFocusImGui>);
  RegFunc("cImGui@ cLux_GetPrevInputFocusImGui()", &Gen<&PrevInputFocusImGui>);
  RegFunc("void cLux_SetImGuiInputFocus(cImGui@ apImGui, bool abShowMouse)", &Gen<&SetImGuiInputFocus>);
  RegFunc("cLuxGuiHandler@ cLux_GetGuiHandler()", &Gen<&GuiHandler>);
  RegFunc("cLuxScriptImGui@ cLux_CreateScriptImGui(const tString &in asName, bool abRegisterForDrawing, bool abSkipResetOnRegistration=true)",
          &CreateScriptImGui);

  RegMethod("cGuiSet", "const cVector2f& GetVirtualSize()", &GenObj<&GuiSetGetVirtualSize>);
  RegFunc("cGuiSet@ cLux_GetGameHudSet()", &Gen<&GameHudSet>);
  RegFunc("cGuiGfxElement@ cGui_CreateGfxImage(const tString &in asFile, eGuiMaterial aMaterial)", &Gen<&GuiCreateGfxImage>);
  RegFunc("cGuiGfxElement@ cGui_CreateGfxImage(const tString &in asFile, eGuiMaterial aMaterial, const cColor&in aColor)",
          &Gen<&GuiCreateGfxImageColor>);
  RegFunc("cGuiGfxElement@ cGui_CreateGfxFilledRect(const cColor&in aColor, eGuiMaterial aMaterial)",
          &Gen<&GuiCreateGfxFilledRect>);
  RegMethod("cGuiGfxElement", "const cVector2f& GetImageSize()", &GenObj<&GfxElementGetImageSize>);
  RegMethod("iLowLevelGraphics", "cVector2f GetScreenSizeFloat()", &LowLevelGraphicsGetScreenSizeFloat);
  RegMethod("iLowLevelGraphics", "void SetBrightness(float afX)", &LowLevelGraphicsSetBrightness);
  RegMethod("cLuxGuiHandler", "void SetGameHudInputFocus(bool abX)", &GenObj<&HandlerSetGameHudInputFocus>);
  RegMethod("cLuxGuiHandler", "bool GetGameHudInputFocus()", &GenObj<&HandlerGetGameHudInputFocus>);

  RegBehave("cImGuiGfx", asBEHAVE_CONSTRUCT, "void f(const tString &in)", &GfxCtor1);
  RegBehave("cImGuiGfx", asBEHAVE_CONSTRUCT, "void f(const tString &in, eImGuiGfx)", &GfxCtor2);
  RegBehave("cImGuiGfx", asBEHAVE_CONSTRUCT, "void f(const tString &in, eGuiMaterial)", &GfxCtor3);
  RegMethod("cImGuiGfx", "void SetFile(const tString&in asFile)", &GenObj<&GfxSetFile>);
  RegMethod("cImGuiFont", "void SetFile(const tString&in asFile)", &GenObj<&FontSetFile>);
  RegMethod("cImGuiGfx", "const tString& GetFile() const", &GenObj<&GfxGetFile>);
  RegMethod("cImGuiFont", "const tString& GetFile() const", &GenObj<&FontGetFile>);
  RegMethod("cImGuiWindowData", "void SetPadding(float afTop, float afRight, float afBottom, float afLeft)",
            &GenObj<&WindowSetPadding>);
  RegMethod("cImGuiWindowData", "void SetLabelPadding(float afTop, float afRight, float afBottom, float afLeft)",
            &GenObj<&WindowSetLabelPadding>);
  RegBehave("cImGuiFont", asBEHAVE_CONSTRUCT, "void f(const tString &in, const cVector2f &in)", &FontCtor);

  RegMethod("cImGui",
            "void GetFontWordWrapRows(const cImGuiFont&in aFont, float afSizeMul, const tWString&in asText, float afLineWidth, "
            "array<tWString> &out avLines, array<bool> &out avRowEndedWithNewLine=array<bool>())",
            &GetFontWordWrapRows);
}

} // namespace hpl3script
