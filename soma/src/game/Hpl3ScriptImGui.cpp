// HPL3 ImGui script API: the hand-written part. Most cImGui methods are
// auto-bound to hpl::cImGui by the generator (Hpl3ScriptApi_Generated.cpp);
// this file covers constructors, array out-parameters and the cLux_ globals
// that reach the game's ImGui instances (cLuxGuiHandler).

#include "Hpl3ScriptApi.h"
#include "Hpl3ScriptApi_Structs.h"
#include "impl/ScriptBind.h"

#include <angelscript.h>
#include <scriptarray.h>

#include "LuxGuiHandler.h"
#include "gui/ImGui.h"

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

  RegMethod("cLuxGuiHandler", "void SetGameHudInputFocus(bool abX)", &GenObj<&HandlerSetGameHudInputFocus>);
  RegMethod("cLuxGuiHandler", "bool GetGameHudInputFocus()", &GenObj<&HandlerGetGameHudInputFocus>);

  RegBehave("cImGuiGfx", asBEHAVE_CONSTRUCT, "void f(const tString &in)", &GfxCtor1);
  RegBehave("cImGuiGfx", asBEHAVE_CONSTRUCT, "void f(const tString &in, eImGuiGfx)", &GfxCtor2);
  RegBehave("cImGuiGfx", asBEHAVE_CONSTRUCT, "void f(const tString &in, eGuiMaterial)", &GfxCtor3);
  RegBehave("cImGuiFont", asBEHAVE_CONSTRUCT, "void f(const tString &in, const cVector2f &in)", &FontCtor);

  RegMethod("cImGui",
            "void GetFontWordWrapRows(const cImGuiFont&in aFont, float afSizeMul, const tWString&in asText, float afLineWidth, "
            "array<tWString> &out avLines, array<bool> &out avRowEndedWithNewLine=array<bool>())",
            &GetFontWordWrapRows);
}

} // namespace hpl3script
