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

// Scripts call methods on the result without null checks; hand out the inert
// object when there is no tone map so they keep running.
void *ViewportGetToneMappingEffect(cViewport *v) {
  iPostEffect *p = (IsNullObject(v) || !v) ? nullptr : v->GetToneMappingEffect();
  return p ? (void *)p : hpl::script::NullObject();
}

iPostEffect *CompositeGetFromType(cPostEffectComposite *c, const tString &asType) {
  if (IsNullObject(c) || !c) return nullptr;
  // HPL3 names the tone map "ToneMapping"; ours is registered as "ToneMap".
  if (asType == "ToneMapping") return c->GetPostEffectFromType("ToneMap");
  return c->GetPostEffectFromType(asType.c_str());
}
void CompositeRemove(cPostEffectComposite *c, iPostEffect *p) {
  if (!IsNullObject(c) && c && p) c->RemovePostEffect(p);
}
int CompositeGetNum(cPostEffectComposite *c) { return IsNullObject(c) || !c ? 0 : c->GetPostEffectNum(); }
iPostEffect *CompositeGet(cPostEffectComposite *c, int i) { return IsNullObject(c) || !c ? nullptr : c->GetPostEffect(i); }
bool CompositeHasActive(cPostEffectComposite *c) { return !IsNullObject(c) && c && c->HasActiveEffects(); }

// ------------------------------------------------------------------ iPostEffect base

void EffectSetActive(iPostEffect *e, bool x) { if (!IsNullObject(e) && e) e->SetActive(x); }
bool EffectIsActive(iPostEffect *e) { return !IsNullObject(e) && e && e->IsActive(); }
void EffectSetDisabled(iPostEffect *e, bool x) { if (!IsNullObject(e) && e) e->SetDisabled(x); }
bool EffectIsDisabled(iPostEffect *e) { return !IsNullObject(e) && e && e->IsDisabled(); }
void EffectReset(iPostEffect *e) { if (!IsNullObject(e) && e) e->Reset(); }

// ------------------------------------------------------------------ tone mapping

cPostEffect_ToneMap *TM(cPostEffect_ToneMap *t) { return (IsNullObject(t) || !t) ? nullptr : t; }

void TMSetBloom(cPostEffect_ToneMap *t, bool x) { if (TM(t)) t->SetBloomActive(x); }
bool TMGetBloom(cPostEffect_ToneMap *t) { return TM(t) && t->GetBloomActive(); }
void TMSetFilmGrain(cPostEffect_ToneMap *t, bool x) { if (TM(t)) t->SetFilmGrainActive(x); }
bool TMGetFilmGrain(cPostEffect_ToneMap *t) { return TM(t) && t->GetFilmGrainActive(); }
void TMSetGrading(cPostEffect_ToneMap *t, bool x) { if (TM(t)) t->SetColorGradingActive(x); }
bool TMGetGrading(cPostEffect_ToneMap *t) { return TM(t) && t->GetColorGradingActive(); }
void TMSetSRGB(cPostEffect_ToneMap *t, bool x) { if (TM(t)) t->SetSRGBGamma(x); }
float TMGetExposure(cPostEffect_ToneMap *t) { return TM(t) ? t->GetExposure() : 0.0f; }
float TMGetTransitionTime(cPostEffect_ToneMap *) {
  cLuxMap *m = Interface<cLuxBase>::Get() && Interface<cLuxBase>::Get()->mpMapHandler ? Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap() : nullptr;
  return m ? m->GetWorld()->GetToneMapping().GetFadeTime() : 0.0f;
}

void TMGetParams(cPostEffect_ToneMap *t, float &key, float &gamma, float &grain, float &bright,
                 float &width, cColor &tint, float &falloff) {
  cPostEffect_ToneMap::ScriptParams p;
  if (TM(t)) p = t->GetScriptParams();
  key = p.mfKey; gamma = p.mfGammaCorrection; grain = p.mfFilmGrainIntensity;
  bright = p.mfBrightPass; width = p.mfBloomWidth; tint = p.mBloomTint; falloff = p.mfBloomFalloff;
}
void TMSetParams(cPostEffect_ToneMap *t, float key, float gamma, float grain, float bright,
                 float width, const cColor &tint, float falloff) {
  if (!TM(t)) return;
  cPostEffect_ToneMap::ScriptParams p;
  p.mfKey = key; p.mfGammaCorrection = gamma; p.mfFilmGrainIntensity = grain;
  p.mfBrightPass = bright; p.mfBloomWidth = width; p.mBloomTint = tint; p.mfBloomFalloff = falloff;
  t->SetScriptParams(p);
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

// The script casts from iPostEffect@ keep the pointer, so check the real type.
template <class T> T *As(iPostEffect *e, const char *asType) {
  return (e && !IsNullObject(e) && e->GetTypeName() == asType) ? static_cast<T *>(e) : nullptr;
}

void CASetParams(iPostEffect *e, float amount, float rotation, float hue, const cVector2f &offset) {
  if (auto *p = As<cPostEffect_ChromaticAberration>(e, "ChromaticAberration")) p->SetParams_Script(amount, rotation, hue, offset);
}
void CAGetParams(iPostEffect *e, float &amount, float &rotation, float &hue, cVector2f &offset) {
  amount = rotation = hue = 0.0f;
  offset = cVector2f(0.0f);
  if (auto *p = As<cPostEffect_ChromaticAberration>(e, "ChromaticAberration")) p->GetParams_Script(amount, rotation, hue, offset);
}
void RBSetParams(iPostEffect *e, float size, float alpha, float startDist) {
  if (auto *p = As<cPostEffect_RadialBlur>(e, "RadialBlur")) p->SetParams_Script(size, alpha, startDist);
}
void RBGetParams(iPostEffect *e, float &size, float &alpha, float &startDist) {
  size = alpha = startDist = 0.0f;
  if (auto *p = As<cPostEffect_RadialBlur>(e, "RadialBlur")) p->GetParams_Script(size, alpha, startDist);
}
void ITSetParams(iPostEffect *e, float amount) {
  if (auto *p = As<cPostEffect_ImageTrail>(e, "ImageTrail")) p->SetParams_Script(amount);
}
void ITGetParams(iPostEffect *e, float &amount) {
  amount = 0.0f;
  if (auto *p = As<cPostEffect_ImageTrail>(e, "ImageTrail")) p->GetParams_Script(amount);
}

void VDSetParams(iPostEffect *e, float amount, float seed, float lineDensity, float offsetMul,
                 const cVector2f &offset, const cVector2f &bend) {
  if (auto *p = As<cPostEffect_VideoDistortion>(e, "VideoDistortion"))
    p->SetParams_Script(amount, seed, lineDensity, offsetMul, offset, bend);
}
void VDGetParams(iPostEffect *e, float &amount, float &seed, float &lineDensity, float &offsetMul,
                 cVector2f &offset, cVector2f &bend) {
  amount = seed = lineDensity = offsetMul = 0.0f;
  offset = bend = cVector2f(0.0f);
  if (auto *p = As<cPostEffect_VideoDistortion>(e, "VideoDistortion"))
    p->GetParams_Script(amount, seed, lineDensity, offsetMul, offset, bend);
}
void IFSetParams(iPostEffect *e, float amount, ScriptTexture *fade, ScriptTexture *color, ScriptTexture *offset) {
  if (auto *p = As<cPostEffect_ImageFadeFX>(e, "ImageFadeFX"))
    p->SetParams_Script(amount, TextureName(fade), TextureName(color), TextureName(offset));
}
void IFGetParams(iPostEffect *e, float &amount) {
  amount = 0.0f;
  if (auto *p = As<cPostEffect_ImageFadeFX>(e, "ImageFadeFX")) p->GetParams_Script(amount);
}

// ------------------------------------------------------------------ cWorld tone mapping

cToneMappingState *WTM(cWorld *w) { return (IsNullObject(w) || !w) ? nullptr : &w->GetToneMapping(); }

void WorldFadeExposure(cWorld *w, float x, float t) {
  HPL_Info("Game", "TEMP_BLACK_TRACE: World FadeToneMappingExposure(%g, %g) from %s", x, t, ScriptCallerInfo().c_str());
  if (auto *s = WTM(w)) s->FadeExposure(x, t);
}
void WorldFadeWhiteCut(cWorld *w, float x, float t) { if (auto *s = WTM(w)) s->FadeWhiteCut(x, t); }
void WorldSetKey(cWorld *w, float x) { if (auto *s = WTM(w)) s->SetKey(x); }
float WorldGetExposure(cWorld *w) { auto *s = WTM(w); return s ? s->GetExposure() : 0.0f; }
float WorldGetKey(cWorld *w) { auto *s = WTM(w); return s ? s->GetKey() : 0.5f; }
float WorldGetWhiteCut(cWorld *w) { auto *s = WTM(w); return s ? s->GetWhiteCut() : 3.5f; }
float WorldGetFadeTime(cWorld *w) { auto *s = WTM(w); return s ? s->GetFadeTime() : 0.0f; }
void WorldFadeGrading(cWorld *w, const tString &asFile, float t) { if (auto *s = WTM(w)) s->FadeGrading(asFile, t); }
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

void RegisterPostEffectFunctions(asIScriptEngine *) {
  using hpl::script::RegFunc;
  using hpl::script::RegMethod;
  using hpl::script::Gen;
  using hpl::script::GenObj;

  RegFunc("iTexture@ cResources_CreateTexture2D(const tString&in asName, bool abUseMipMaps)", &Gen<&ResCreateTexture2D>);
  RegFunc("iTexture@ cResources_CreateTexture3D(const tString&in asName, bool abUseMipMaps)", &Gen<&ResCreateTexture3D>);
  RegFunc("iTexture@ cResources_CreateTextureCubeMap(const tString&in asName, bool abUseMipMaps)", &Gen<&ResCreateTextureCubeMap>);
  RegMethod("cWorld", "void SetFogSkyboxTexture(iTexture@ apTexture)", &GenObj<&WorldSetFogSkybox>);
  RegMethod("cWorld", "iTexture@ GetFogSkyboxTexture()", &GenObj<&WorldGetFogSkybox>);
  RegFunc("void cResources_DestroyTexture(iTexture@ apTexture)", &Gen<&ResDestroyTexture>);

  RegFunc("cViewport@ cLux_GetViewport()", &Gen<&LuxGetViewport>);
  RegMethod("cViewport", "cPostEffect_ToneMapping@ GetToneMappingEffect()", &GenObj<&ViewportGetToneMappingEffect>);

  RegMethod("cPostEffectComposite", "iPostEffect@ GetPostEffectFromType(const tString&in asType)", &GenObj<&CompositeGetFromType>);
  RegMethod("cPostEffectComposite", "void RemovePostEffect(iPostEffect@ apPostEffect)", &GenObj<&CompositeRemove>);
  RegMethod("cPostEffectComposite", "int GetPostEffectNum()", &GenObj<&CompositeGetNum>);
  RegMethod("cPostEffectComposite", "iPostEffect@ GetPostEffect(int alIdx)", &GenObj<&CompositeGet>);
  RegMethod("cPostEffectComposite", "bool HasActiveEffects()", &GenObj<&CompositeHasActive>);

  for (const char *t : {"iPostEffect", "cPostEffect_ToneMapping", "cPostEffect_ImageTrail", "cPostEffect_RadialBlur",
                        "cPostEffect_ChromaticAberration", "cPostEffect_VideoDistortion", "cPostEffect_ImageFadeFX",
                        "cPostEffect_FXAA"}) {
    RegMethod(t, "void SetActive(bool abX)", &GenObj<&EffectSetActive>);
    RegMethod(t, "bool IsActive()", &GenObj<&EffectIsActive>);
    RegMethod(t, "void SetDisabled(bool abX)", &GenObj<&EffectSetDisabled>);
    RegMethod(t, "bool IsDisabled()", &GenObj<&EffectIsDisabled>);
    RegMethod(t, "void Reset()", &GenObj<&EffectReset>);
  }

  RegFunc("cPostEffect_ChromaticAberration@ cGraphics_CreatePostEffect_ChromaticAberration()", &Gen<&CreateChromaticAberration>);
  RegFunc("cPostEffect_RadialBlur@ cGraphics_CreatePostEffect_RadialBlur()", &Gen<&CreateRadialBlur>);
  RegFunc("cPostEffect_ImageTrail@ cGraphics_CreatePostEffect_ImageTrail()", &Gen<&CreateImageTrail>);
  RegMethod("cPostEffect_ChromaticAberration", "void SetParams(float afAmount, float afRotation, float afHue, const cVector2f&in avOffset)", &GenObj<&CASetParams>);
  RegMethod("cPostEffect_ChromaticAberration", "void GetParams(float &out afAmount, float &out afRotation, float &out afHue, cVector2f &out avOffset)", &GenObj<&CAGetParams>);
  RegMethod("cPostEffect_RadialBlur", "void SetParams(float afSize, float afAlpha, float afBlurStartDist)", &GenObj<&RBSetParams>);
  RegMethod("cPostEffect_RadialBlur", "void GetParams(float &out afSize, float &out afAlpha, float &out afBlurStartDist)", &GenObj<&RBGetParams>);
  RegMethod("cPostEffect_ImageTrail", "void SetParams(float afAmount)", &GenObj<&ITSetParams>);
  RegMethod("cPostEffect_ImageTrail", "void GetParams(float &out afAmount)", &GenObj<&ITGetParams>);
  RegFunc("cPostEffect_VideoDistortion@ cGraphics_CreatePostEffect_VideoDistortion()", &Gen<&CreateVideoDistortion>);
  RegFunc("cPostEffect_ImageFadeFX@ cGraphics_CreatePostEffect_ImageFadeFX()", &Gen<&CreateImageFadeFX>);
  RegMethod("cPostEffect_VideoDistortion", "void SetParams(float afAmount, float afRandomSeed, float afLineDensity, float afOffsetMul, const cVector2f&in avScreenOffset, const cVector2f&in avScreenBendAmount)", &GenObj<&VDSetParams>);
  RegMethod("cPostEffect_VideoDistortion", "void GetParams(float &out afAmount, float&out afRandomSeed, float&out afLineDensity, float&out afOffsetMul, cVector2f&out avScreenOffset, cVector2f&out avScreenBendAmount)", &GenObj<&VDGetParams>);
  RegMethod("cPostEffect_ImageFadeFX", "void SetParams(float afAmount, iTexture@ apFadeTexture, iTexture@ apColorTexture, iTexture@ apOffsetTexture)", &GenObj<&IFSetParams>);
  RegMethod("cPostEffect_ImageFadeFX", "void GetParams(float &out afAmount)", &GenObj<&IFGetParams>);

  const char *kTM = "cPostEffect_ToneMapping";
  RegMethod(kTM, "void SetBloomActive(bool abX)", &GenObj<&TMSetBloom>);
  RegMethod(kTM, "bool GetBloomActive()", &GenObj<&TMGetBloom>);
  RegMethod(kTM, "void SetFilmGrainActive(bool abX)", &GenObj<&TMSetFilmGrain>);
  RegMethod(kTM, "bool GetFilmGrainActive()", &GenObj<&TMGetFilmGrain>);
  RegMethod(kTM, "void SetColorGradingActive(bool abX)", &GenObj<&TMSetGrading>);
  RegMethod(kTM, "bool GetColorGradingActive()", &GenObj<&TMGetGrading>);
  RegMethod(kTM, "void SetSRGBGamma(bool abX)", &GenObj<&TMSetSRGB>);
  RegMethod(kTM, "float GetExposure()", &GenObj<&TMGetExposure>);
  RegMethod(kTM, "float GetTransitionTime()", &GenObj<&TMGetTransitionTime>);
  RegMethod(kTM, "void GetParams(float &out afKey, float &out afGammaCorrection, float &out afFilmGrainIntensity, float &out afBrightPass, float &out afBloomWidth, cColor &out avBloomTint, float &out afBloomFalloff)", &GenObj<&TMGetParams>);
  RegMethod(kTM, "void SetParams(float afKey, float afGammaCorrection, float afFilmGrainIntensity, float afBrightPass, float afBloomWidth, const cColor&in avBloomTint, float afBloomFalloff)", &GenObj<&TMSetParams>);
  RegMethod(kTM, "void FadeExposure(float afExposure, float afWhiteCut, float afTime)", &GenObj<&TMFadeExposure>);
  RegMethod(kTM, "void FadeWindowExposure(float afExposure, float afWhiteCut)", &GenObj<&TMFadeWindowExposure>);
  RegMethod(kTM, "void FadeGradingTexture(iTexture @apGrading, float afTime)", &GenObj<&TMFadeGradingTexture>);

  RegMethod("cWorld", "void FadeToneMappingExposure(float afX, float afTime)", &GenObj<&WorldFadeExposure>);
  RegMethod("cWorld", "void FadeToneMappingWhiteCut(float afX, float afTime)", &GenObj<&WorldFadeWhiteCut>);
  RegMethod("cWorld", "void SetToneMappingKey(float afX)", &GenObj<&WorldSetKey>);
  RegMethod("cWorld", "float GetToneMappingExposure()", &GenObj<&WorldGetExposure>);
  RegMethod("cWorld", "float GetToneMappingKey()", &GenObj<&WorldGetKey>);
  RegMethod("cWorld", "float GetToneMappingWhiteCut()", &GenObj<&WorldGetWhiteCut>);
  RegMethod("cWorld", "float GetToneMappingFadeTime()", &GenObj<&WorldGetFadeTime>);
  RegMethod("cWorld", "void FadeGradingTexture(const tString&in asTexture, float afTime)", &GenObj<&WorldFadeGrading>);
  RegMethod("cWorld", "void SetDefaultGradingTexture(iTexture@ apGrading)", &GenObj<&WorldSetDefaultGrading>);
  RegMethod("cWorld", "iTexture@ GetDefaultGradingTexture()", &GenObj<&WorldGetDefaultGrading>);
  RegFunc("void cScene_FadeGradingTexture(cWorld@ apWorld, iTexture@ apGrading, float afTime)", &Gen<&SceneFadeGrading>);
}

} // namespace hpl3script
