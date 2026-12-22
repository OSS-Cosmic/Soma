// HPL3 script API: post effects, viewport tone mapping and cWorld tone mapping.
//
// Retail (Soma.bin.x86_64) builds the chain like this, highest priority first:
//   ImageFadeFX 100, VideoDistortion 100, RadialBlur 50, ChromaticAberration 25
//   (all created by script effects), ToneMapping -100 (the viewport's,
//   cScene::CreateViewport), FXAA -105 (skipped here: the temporal upscaler
//   does AA), ImageTrail -100000 (script).
// Effect types the port does not have (LensDistortion, which retail's own
// API lacks too) keep returning the inert object from the create functions,
// so the effect scripts run without effect.

#include "Hpl3ScriptApi.h"
#include "system/Trace.h"
#include "impl/ScriptBind.h"

#include <map>
#include <memory>
#include <string>

#include "LuxBase.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "graphics/Graphics.h"
#include "graphics/PostEffect.h"
#include "graphics/PostEffectComposite.h"
#include "graphics/PostEffect_ToneMap.h"
#include "graphics/PostEffect_ChromaticAberration.h"
#include "graphics/PostEffect_ImageFadeFX.h"
#include "graphics/PostEffect_ImageTrail.h"
#include "graphics/PostEffect_RadialBlur.h"
#include "graphics/PostEffect_VideoDistortion.h"
#include "engine/Engine.h"
#include "scene/Viewport.h"
#include "graphics/Image.h"
#include "scene/World.h"

using namespace hpl;

namespace hpl3script {

namespace {

using hpl::script::IsNullObject;

// ------------------------------------------------------------------ textures
// Script iTexture@ handles. The engine loads textures by file name where they
// are used (grading tables, fade textures), so a handle is the name; handles
// live for the whole run and are shared per name.

struct ScriptTexture {
  tString msName;
  int mlDim;
};

ScriptTexture *GetScriptTexture(const tString &asName, int alDim) {
  static std::map<tString, std::unique_ptr<ScriptTexture>> gTextures;
  if (asName.empty()) return nullptr;
  auto &slot = gTextures[asName + "#" + std::to_string(alDim)];
  if (!slot) slot.reset(new ScriptTexture{asName, alDim});
  return slot.get();
}

ScriptTexture *ResCreateTexture2D(const tString &asName, bool) { return GetScriptTexture(asName, 2); }
ScriptTexture *ResCreateTexture3D(const tString &asName, bool) { return GetScriptTexture(asName, 3); }
ScriptTexture *ResCreateTextureCubeMap(const tString &name, bool) { return GetScriptTexture(name, 6); }
void ResDestroyTexture(ScriptTexture *) {}

const tString &TextureName(ScriptTexture *t) {
  static const tString kEmpty;
  return (t && !IsNullObject(t)) ? t->msName : kEmpty;
}

// ------------------------------------------------------------------ composite

// Retail cGlobalScriptFuncs::GetViewport: the map handler's viewport.
cViewport *LuxGetViewport() { return Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpMapHandler ? Interface<cLuxBase>::Get()->mpMapHandler->GetViewport() : nullptr; }

// ------------------------------------------------------------------ tone mapping

float TMGetTransitionTime(cPostEffect_ToneMap *) {
  cLuxMap *m = Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpMapHandler ? Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap() : nullptr;
  return m ? m->GetWorld()->GetToneMapping().GetFadeTime() : 0.0f;
}

// Effect-level fades (retail drives these from cWorld); route to the map state.
cToneMappingState *CurrentToneMapping() {
  cLuxMap *m = Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpMapHandler ? Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap() : nullptr;
  return m ? &m->GetWorld()->GetToneMapping() : nullptr;
}
void TMFadeExposure(cPostEffect_ToneMap *, float exposure, float whiteCut, float time) {
  HPL_Info("Game", "TEMP_BLACK_TRACE: ToneMap FadeExposure(%g, whitecut %g, %g) from %s", exposure, whiteCut, time, ScriptCallerInfo().c_str());
  if (cToneMappingState *s = CurrentToneMapping()) { s->FadeExposure(exposure, time); s->FadeWhiteCut(whiteCut, time); }
}
void TMFadeWindowExposure(cPostEffect_ToneMap *t, float exposure, float whiteCut) { TMFadeExposure(t, exposure, whiteCut, 0.0f); }
void TMFadeGradingTexture(cPostEffect_ToneMap *, ScriptTexture *tex, float time) {
  if (cToneMappingState *s = CurrentToneMapping()) s->FadeGrading(TextureName(tex), time);
}

// ------------------------------------------------------------------ script-created effects
// cGraphics_CreatePostEffect_X: a new effect of the type, owned by the script
// effect that adds it to the viewport composite (as in retail).

template <class TParams> iPostEffect *CreateEffect() {
  if (!Interface<cLuxBase>::Get() || !Interface<cEngine>::Get()) return nullptr;
  TParams params;
  return Interface<cEngine>::Get()->GetGraphics()->CreatePostEffect(&params);
}
iPostEffect *CreateChromaticAberration() { return CreateEffect<cPostEffectParams_ChromaticAberration>(); }
iPostEffect *CreateRadialBlur() { return CreateEffect<cPostEffectParams_RadialBlur>(); }
iPostEffect *CreateImageTrail() { return CreateEffect<cPostEffectParams_ImageTrail>(); }
iPostEffect *CreateVideoDistortion() { return CreateEffect<cPostEffectParams_VideoDistortion>(); }
iPostEffect *CreateImageFadeFX() { return CreateEffect<cPostEffectParams_ImageFadeFX>(); }

void IFSetParams(cPostEffect_ImageFadeFX *e, float amount, ScriptTexture *fade, ScriptTexture *color, ScriptTexture *offset) {
  e->SetParams_Script(amount, TextureName(fade), TextureName(color), TextureName(offset));
}

// ------------------------------------------------------------------ cWorld tone mapping

cToneMappingState *WTM(cWorld *w) { return (IsNullObject(w) || !w) ? nullptr : &w->GetToneMapping(); }

void WorldFadeExposure(cWorld *w, float x, float t) {
  HPL_Info("Game", "TEMP_BLACK_TRACE: World FadeToneMappingExposure(%g, %g) from %s", x, t, ScriptCallerInfo().c_str());
  if (auto *s = WTM(w)) s->FadeExposure(x, t);
}
void WorldSetFogSkybox(cWorld *world, ScriptTexture *texture) {
  if (world && !IsNullObject(world)) world->SetFogSkyboxTexture(TextureName(texture));
}
ScriptTexture *WorldGetFogSkybox(cWorld *world) {
  auto *image = world && !IsNullObject(world) ? world->GetFogSkyboxTexture() : nullptr;
  return image ? GetScriptTexture(image->GetName(), 6) : nullptr;
}
void WorldSetDefaultGrading(cWorld *w, ScriptTexture *tex) { if (auto *s = WTM(w)) s->SetDefaultGrading(TextureName(tex)); }
ScriptTexture *WorldGetDefaultGrading(cWorld *w) {
  auto *s = WTM(w);
  return s ? GetScriptTexture(s->GetDefaultGrading(), 3) : nullptr;
}
void SceneFadeGrading(cWorld *w, ScriptTexture *tex, float t) { if (auto *s = WTM(w)) s->FadeGrading(TextureName(tex), t); }

} // namespace

void RegisterPostEffectFunctions(hpl::IReflection &reflection) {
  using hpl::script::Gen;
  using hpl::script::GenObj;

  reflection.RegFunc("iTexture@ cResources_CreateTexture2D(const tString&in asName, bool abUseMipMaps)", &Gen<&ResCreateTexture2D>);
  reflection.RegFunc("iTexture@ cResources_CreateTexture3D(const tString&in asName, bool abUseMipMaps)", &Gen<&ResCreateTexture3D>);
  reflection.RegFunc("iTexture@ cResources_CreateTextureCubeMap(const tString&in asName, bool abUseMipMaps)", &Gen<&ResCreateTextureCubeMap>);
  reflection.RegMethod("cWorld", "void SetFogSkyboxTexture(iTexture@ apTexture)", &GenObj<&WorldSetFogSkybox>);
  reflection.RegMethod("cWorld", "iTexture@ GetFogSkyboxTexture()", &GenObj<&WorldGetFogSkybox>);
  reflection.RegFunc("void cResources_DestroyTexture(iTexture@ apTexture)", &Gen<&ResDestroyTexture>);

  reflection.RegFunc("cViewport@ cLux_GetViewport()", &Gen<&LuxGetViewport>);


  reflection.RegFunc("cPostEffect_ChromaticAberration@ cGraphics_CreatePostEffect_ChromaticAberration()", &Gen<&CreateChromaticAberration>);
  reflection.RegFunc("cPostEffect_RadialBlur@ cGraphics_CreatePostEffect_RadialBlur()", &Gen<&CreateRadialBlur>);
  reflection.RegFunc("cPostEffect_ImageTrail@ cGraphics_CreatePostEffect_ImageTrail()", &Gen<&CreateImageTrail>);
  reflection.RegFunc("cPostEffect_VideoDistortion@ cGraphics_CreatePostEffect_VideoDistortion()", &Gen<&CreateVideoDistortion>);
  reflection.RegFunc("cPostEffect_ImageFadeFX@ cGraphics_CreatePostEffect_ImageFadeFX()", &Gen<&CreateImageFadeFX>);
  reflection.RegMethod("cPostEffect_ImageFadeFX", "void SetParams(float afAmount, iTexture@ apFadeTexture, iTexture@ apColorTexture, iTexture@ apOffsetTexture)", &GenObj<&IFSetParams>);

  const char *kTM = "cPostEffect_ToneMapping";
  reflection.RegMethod(kTM, "float GetTransitionTime()", &GenObj<&TMGetTransitionTime>);
  reflection.RegMethod(kTM, "void FadeExposure(float afExposure, float afWhiteCut, float afTime)", &GenObj<&TMFadeExposure>);
  reflection.RegMethod(kTM, "void FadeWindowExposure(float afExposure, float afWhiteCut)", &GenObj<&TMFadeWindowExposure>);
  reflection.RegMethod(kTM, "void FadeGradingTexture(iTexture @apGrading, float afTime)", &GenObj<&TMFadeGradingTexture>);

  reflection.RegMethod("cWorld", "void FadeToneMappingExposure(float afX, float afTime)", &GenObj<&WorldFadeExposure>);
  reflection.RegMethod("cWorld", "void SetDefaultGradingTexture(iTexture@ apGrading)", &GenObj<&WorldSetDefaultGrading>);
  reflection.RegMethod("cWorld", "iTexture@ GetDefaultGradingTexture()", &GenObj<&WorldGetDefaultGrading>);
  reflection.RegFunc("void cScene_FadeGradingTexture(cWorld@ apWorld, iTexture@ apGrading, float afTime)", &Gen<&SceneFadeGrading>);
}

} // namespace hpl3script
