// HPL3 ImGui script API: the hand-written part. Most cImGui methods are
// registered in cImGui::Reflect. The remaining adapters cover constructors,
// array out-parameters and the cLux_ globals
// that reach the game's ImGui instances (cLuxGuiHandler).

#include "Hpl3ScriptApi.h"
#include "engine/Interface.h"
#include "engine/Settings.h"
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
  if (Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpConfigHandler) Interface<cSettings>::Get()->display.gamma = g->GetArgFloat(0);
}

} // namespace

void RegisterImGuiFunctions(hpl::IReflection &reflection) {
  reflection.RegFunc("cImGui@ cLux_GetCurrentImGui()", &Gen<&CurrentImGui>);
  reflection.RegFunc("cImGui@ cLux_GetGameHudImGui()", &Gen<&GameHudImGui>);
  reflection.RegFunc("cImGui@ cLux_GetInputFocusImGui()", &Gen<&InputFocusImGui>);
  reflection.RegFunc("cImGui@ cLux_GetPrevInputFocusImGui()", &Gen<&PrevInputFocusImGui>);
  reflection.RegFunc("void cLux_SetImGuiInputFocus(cImGui@ apImGui, bool abShowMouse)", &Gen<&SetImGuiInputFocus>);
  reflection.RegFunc("cLuxGuiHandler@ cLux_GetGuiHandler()", &Gen<&GuiHandler>);
  reflection.RegFunc("cLuxScriptImGui@ cLux_CreateScriptImGui(const tString &in asName, bool abRegisterForDrawing, bool abSkipResetOnRegistration=true)",
          &CreateScriptImGui);

  reflection.RegFunc("cGuiSet@ cLux_GetGameHudSet()", &Gen<&GameHudSet>);
  reflection.RegFunc("cGuiGfxElement@ cGui_CreateGfxImage(const tString &in asFile, eGuiMaterial aMaterial)", &Gen<&GuiCreateGfxImage>);
  reflection.RegFunc("cGuiGfxElement@ cGui_CreateGfxImage(const tString &in asFile, eGuiMaterial aMaterial, const cColor&in aColor)",
          &Gen<&GuiCreateGfxImageColor>);
  reflection.RegFunc("cGuiGfxElement@ cGui_CreateGfxFilledRect(const cColor&in aColor, eGuiMaterial aMaterial)",
          &Gen<&GuiCreateGfxFilledRect>);
  reflection.RegMethod("iLowLevelGraphics", "cVector2f GetScreenSizeFloat()", &LowLevelGraphicsGetScreenSizeFloat);
  reflection.RegMethod("iLowLevelGraphics", "void SetBrightness(float afX)", &LowLevelGraphicsSetBrightness);

  reflection.RegBehave("cImGuiGfx", asBEHAVE_CONSTRUCT, "void f(const tString &in)", &GfxCtor1);
  reflection.RegBehave("cImGuiGfx", asBEHAVE_CONSTRUCT, "void f(const tString &in, eImGuiGfx)", &GfxCtor2);
  reflection.RegBehave("cImGuiGfx", asBEHAVE_CONSTRUCT, "void f(const tString &in, eGuiMaterial)", &GfxCtor3);
  reflection.RegMethod("cImGuiGfx", "void SetFile(const tString&in asFile)", &GenObj<&GfxSetFile>);
  reflection.RegMethod("cImGuiFont", "void SetFile(const tString&in asFile)", &GenObj<&FontSetFile>);
  reflection.RegMethod("cImGuiGfx", "const tString& GetFile() const", &GenObj<&GfxGetFile>);
  reflection.RegMethod("cImGuiFont", "const tString& GetFile() const", &GenObj<&FontGetFile>);
  reflection.RegMethod("cImGuiWindowData", "void SetPadding(float afTop, float afRight, float afBottom, float afLeft)",
            &GenObj<&WindowSetPadding>);
  reflection.RegMethod("cImGuiWindowData", "void SetLabelPadding(float afTop, float afRight, float afBottom, float afLeft)",
            &GenObj<&WindowSetLabelPadding>);
  reflection.RegBehave("cImGuiFont", asBEHAVE_CONSTRUCT, "void f(const tString &in, const cVector2f &in)", &FontCtor);

}

} // namespace hpl3script
