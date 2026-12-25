#include "graphics/BoneState.h"
#include "graphics/FontData.h"
#include "graphics/Material.h"
#include "graphics/Mesh.h"
#include "graphics/PostEffect.h"
#include "graphics/PostEffectComposite.h"
#include "graphics/PostEffect_ChromaticAberration.h"
#include "graphics/PostEffect_ImageFadeFX.h"
#include "graphics/PostEffect_ImageTrail.h"
#include "graphics/PostEffect_RadialBlur.h"
#include "graphics/PostEffect_ToneMap.h"
#include "graphics/PostEffect_VideoDistortion.h"
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"

#include <angelscript.h>
#include "scriptarray.h"

namespace hpl {

void cBoneState::Reflect(IReflection& context) {
  auto binding = context.Class<cBoneState>("cBoneState");
  binding.Method<&cBoneState::AddEntity>("bool AddEntity(iEntity3D@ apEntity)");
  binding.Method<&cBoneState::RemoveEntity>("bool RemoveEntity(iEntity3D@ apEntity)");
  binding.Method<&cBoneState::ClearEntities>("void ClearEntities()");
  binding.Method<&cBoneState::GetParent>("cNode3D@ GetParent()");
  binding.Method<&cBoneState::RemoveChild>("void RemoveChild(cNode3D@ apNode)");
  binding.Method<&cBoneState::SetParent>("void SetParent(cNode3D@ apNode)");
  binding.Method<&cBoneState::AddChild>("void AddChild(cNode3D@ apChild)");
  binding.Method<&cBoneState::GetName>("const tString& GetName()");
  binding.Method<&cBoneState::SetActive>("void SetActive(bool abX)");
  binding.Method<&cBoneState::IsActive>("bool IsActive()");
  binding.Method<&cBoneState::SetVisible>("int SetVisible(bool abX, bool abCascade)");
  binding.Method<&cBoneState::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cBoneState* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("const cMatrixf& GetLocalMatrix()");
  binding.Method<&cBoneState::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cBoneState* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("const cMatrixf& GetWorldMatrix()");
  binding.Method<&cBoneState::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cBoneState* self, const script::ScriptMatrix& a0, bool a1) -> void { self->SetMatrix(a0, a1); }>("void SetMatrix(const cMatrixf&in a_mtxTransform, bool abSetChildrenUpdated=true)");
  binding.Method<&cBoneState::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cBoneState* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cBoneState::AddScale>("void AddScale(const cVector3f&in avScale)");
  binding.Method<&cBoneState::AddTranslation>("void AddTranslation(const cVector3f&in avTrans)");
  binding.Method<&cBoneState::GetUsePreAnimTransform>("bool GetUsePreAnimTransform()");
  binding.Method<&cBoneState::GetUsePostAnimTransform>("bool GetUsePostAnimTransform()");
  binding.Adapter<[](cBoneState* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetPreAnimTransform())); return m; }>("const cMatrixf& GetPreAnimTransform()");
  binding.Adapter<[](cBoneState* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetPostAnimTransform())); return m; }>("const cMatrixf& GetPostAnimTransform()");
  binding.Method<&cBoneState::SetUsePreTransform>("void SetUsePreTransform(bool abX)");
  binding.Method<&cBoneState::SetUsePostTransform>("void SetUsePostTransform(bool abX)");
  binding.Adapter<[](cBoneState* self, const script::ScriptMatrix& a0) -> void { self->SetPreTransform(a0); }>("void SetPreTransform(const cMatrixf&in a_mtxTransform)");
  binding.Adapter<[](cBoneState* self, const script::ScriptMatrix& a0) -> void { self->SetPostTransform(a0); }>("void SetPostTransform(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cBoneState::ApplyPreAnimTransform>("void ApplyPreAnimTransform(bool abSetChildrenUpdated)");
  binding.Method<&cBoneState::ApplyPostAnimTransform>("void ApplyPostAnimTransform(bool abSetChildrenUpdated)");
  binding.Method<&cBoneState::SetCustomFlags>("void SetCustomFlags(int alX)");
  binding.Method<&cBoneState::GetCustomFlags>("int GetCustomFlags()");
  binding.Method<&cBoneState::UpdateMatrix>("void UpdateMatrix(bool abSetChildrenUpdated)");
  binding.Method<&cBoneState::UpdateEntityChildren>("void UpdateEntityChildren()");
  binding.Method<&cBoneState::SetBody>("void SetBody(iPhysicsBody @apBody)");
  binding.Method<&cBoneState::GetBody>("iPhysicsBody@ GetBody()");
  binding.Method<&cBoneState::SetColliderBody>("void SetColliderBody(iPhysicsBody @apBody)");
  binding.Method<&cBoneState::GetColliderBody>("iPhysicsBody@ GetColliderBody()");
}

void cMaterial::Reflect(IReflection& context) {
  auto binding = context.Class<cMaterial>("cMaterial");
  binding.Method<&cMaterial::GetName>("const tString& GetName()");
}

void cMesh::Reflect(IReflection& context) {
  auto binding = context.Class<cMesh>("cMesh");
  binding.Method<&cMesh::GetSubMeshIndex>("int GetSubMeshIndex(const tString &in asName)");
  binding.Adapter<[](cMesh* m, unsigned int alIdx) {
    return alIdx < (unsigned int)m->GetSubMeshNum() ? m->GetSubMesh(alIdx) : nullptr;
  }>("cSubMesh@ GetSubMesh(uint alIdx)");
  binding.Method<&cMesh::GetSubMeshNum>("int GetSubMeshNum()");
  binding.Method<&cMesh::GetTriangleCount>("int GetTriangleCount()");
  binding.Method<&cMesh::SetSkeleton>("void SetSkeleton(cSkeleton@ apSkeleton)");
  binding.Method<&cMesh::GetSkeleton>("cSkeleton@ GetSkeleton()");
  binding.Method<&cMesh::AddAnimation>("void AddAnimation(cAnimation @apAnimation)");
  binding.Method<&cMesh::GetAnimation>("cAnimation@ GetAnimation(int alIndex)");
  binding.Method<&cMesh::GetAnimationFromName>("cAnimation@ GetAnimationFromName(const tString&in asName)");
  binding.Method<&cMesh::GetAnimationIndex>("int GetAnimationIndex(const tString&in asName)");
  binding.Method<&cMesh::ClearAnimations>("void ClearAnimations(bool abDeleteAll)");
  binding.Method<&cMesh::GetAnimationNum>("int GetAnimationNum()");
  binding.Method<&cMesh::CompileBonesAndSubMeshes>("void CompileBonesAndSubMeshes()");
  binding.Method<&cMesh::GetBoneBoundingRadius>("float GetBoneBoundingRadius(int alIdx)");
  binding.Method<&cMesh::GetRootNode>("cNode3D@ GetRootNode()");
  binding.Method<&cMesh::AddNode>("void AddNode(cNode3D@ apNode)");
  binding.Method<&cMesh::GetNodeNum>("int GetNodeNum()");
  binding.Method<&cMesh::GetNode>("cNode3D@ GetNode(int alIdx)");
  binding.Method<&cMesh::GetNodeByName>("cNode3D@ GetNodeByName(const tString &in asName)");
}

void cPostEffectComposite::Reflect(IReflection& context) {
  auto binding = context.Class<cPostEffectComposite>("cPostEffectComposite");
  binding.Adapter<[](cPostEffectComposite* c, iPostEffect* p, int prio) { if (p) c->AddPostEffect(p, prio); }>(
      "void AddPostEffect(iPostEffect@ apPostEffect, int alPrio)");
  binding.Adapter<[](cPostEffectComposite* c, const tString& type) {
    // HPL3 names the tone map "ToneMapping"; ours is registered as "ToneMap".
    return c->GetPostEffectFromType(type == "ToneMapping" ? "ToneMap" : type.c_str());
  }>("iPostEffect@ GetPostEffectFromType(const tString&in asType)");
  binding.Adapter<[](cPostEffectComposite* c, iPostEffect* p) { if (p) c->RemovePostEffect(p); }>("void RemovePostEffect(iPostEffect@ apPostEffect)");
  binding.Method<&cPostEffectComposite::GetPostEffectNum>("int GetPostEffectNum()");
  binding.Method<&cPostEffectComposite::GetPostEffect>("iPostEffect@ GetPostEffect(int alIdx)");
  binding.Method<&cPostEffectComposite::HasActiveEffects>("bool HasActiveEffects()");
}

void cPostEffect_ChromaticAberration::Reflect(IReflection& context) {
  auto binding = context.Class<cPostEffect_ChromaticAberration>("cPostEffect_ChromaticAberration");
  binding.Cast<iPostEffect>("iPostEffect");
  binding.Method<&cPostEffect_ChromaticAberration::SetParams_Script>("void SetParams(float afAmount, float afRotation, float afHue, const cVector2f&in avOffset)");
  binding.Method<&cPostEffect_ChromaticAberration::GetParams_Script>("void GetParams(float &out afAmount, float &out afRotation, float &out afHue, cVector2f &out avOffset)");
}

void cPostEffect_ImageFadeFX::Reflect(IReflection& context) {
  auto binding = context.Class<cPostEffect_ImageFadeFX>("cPostEffect_ImageFadeFX");
  binding.Cast<iPostEffect>("iPostEffect");
  // SetParams takes script textures: Hpl3ScriptPostEffect.cpp.
  binding.Method<&cPostEffect_ImageFadeFX::GetParams_Script>("void GetParams(float &out afAmount)");
}

void cPostEffect_ImageTrail::Reflect(IReflection& context) {
  auto binding = context.Class<cPostEffect_ImageTrail>("cPostEffect_ImageTrail");
  binding.Cast<iPostEffect>("iPostEffect");
  binding.Method<&cPostEffect_ImageTrail::SetParams_Script>("void SetParams(float afAmount)");
  binding.Method<&cPostEffect_ImageTrail::GetParams_Script>("void GetParams(float &out afAmount)");
}

void cPostEffect_RadialBlur::Reflect(IReflection& context) {
  auto binding = context.Class<cPostEffect_RadialBlur>("cPostEffect_RadialBlur");
  binding.Cast<iPostEffect>("iPostEffect");
  binding.Method<&cPostEffect_RadialBlur::SetParams_Script>("void SetParams(float afSize, float afAlpha, float afBlurStartDist)");
  binding.Method<&cPostEffect_RadialBlur::GetParams_Script>("void GetParams(float &out afSize, float &out afAlpha, float &out afBlurStartDist)");
}

void cPostEffect_VideoDistortion::Reflect(IReflection& context) {
  auto binding = context.Class<cPostEffect_VideoDistortion>("cPostEffect_VideoDistortion");
  binding.Cast<iPostEffect>("iPostEffect");
  binding.Method<&cPostEffect_VideoDistortion::SetParams_Script>("void SetParams(float afAmount, float afRandomSeed, float afLineDensity, float afOffsetMul, const cVector2f&in avScreenOffset, const cVector2f&in avScreenBendAmount)");
  binding.Method<&cPostEffect_VideoDistortion::GetParams_Script>("void GetParams(float &out afAmount, float&out afRandomSeed, float&out afLineDensity, float&out afOffsetMul, cVector2f&out avScreenOffset, cVector2f&out avScreenBendAmount)");
}

void cPostEffect_ToneMap::Reflect(IReflection& context) {
  // The fades and GetTransitionTime act on the current map: Hpl3ScriptPostEffect.cpp.
  auto binding = context.Class<cPostEffect_ToneMap>("cPostEffect_ToneMapping");
  binding.Method<&cPostEffect_ToneMap::SetBloomActive>("void SetBloomActive(bool abX)");
  binding.Method<&cPostEffect_ToneMap::GetBloomActive>("bool GetBloomActive()");
  binding.Method<&cPostEffect_ToneMap::SetFilmGrainActive>("void SetFilmGrainActive(bool abX)");
  binding.Method<&cPostEffect_ToneMap::GetFilmGrainActive>("bool GetFilmGrainActive()");
  binding.Method<&cPostEffect_ToneMap::SetColorGradingActive>("void SetColorGradingActive(bool abX)");
  binding.Method<&cPostEffect_ToneMap::GetColorGradingActive>("bool GetColorGradingActive()");
  binding.Method<&cPostEffect_ToneMap::SetSRGBGamma>("void SetSRGBGamma(bool abX)");
  binding.Method<&cPostEffect_ToneMap::GetExposure>("float GetExposure()");
  binding.Adapter<[](cPostEffect_ToneMap* t, float& key, float& gamma, float& grain, float& bright, float& width, cColor& tint, float& falloff) {
    const ScriptParams& p = t->GetScriptParams();
    key = p.mfKey; gamma = p.mfGammaCorrection; grain = p.mfFilmGrainIntensity;
    bright = p.mfBrightPass; width = p.mfBloomWidth; tint = p.mBloomTint; falloff = p.mfBloomFalloff;
  }>("void GetParams(float &out afKey, float &out afGammaCorrection, float &out afFilmGrainIntensity, float &out afBrightPass, float &out afBloomWidth, cColor &out avBloomTint, float &out afBloomFalloff)");
  binding.Adapter<[](cPostEffect_ToneMap* t, float key, float gamma, float grain, float bright, float width, const cColor& tint, float falloff) {
    ScriptParams p;
    p.mfKey = key; p.mfGammaCorrection = gamma; p.mfFilmGrainIntensity = grain;
    p.mfBrightPass = bright; p.mfBloomWidth = width; p.mBloomTint = tint; p.mfBloomFalloff = falloff;
    t->SetScriptParams(p);
  }>("void SetParams(float afKey, float afGammaCorrection, float afFilmGrainIntensity, float afBrightPass, float afBloomWidth, const cColor&in avBloomTint, float afBloomFalloff)");
}

void iFontData::Reflect(IReflection& context) {
  auto binding = context.Class<iFontData>("iFontData");
  binding.Method<&iFontData::GetHeight>("float GetHeight()");
  binding.Adapter<[](iFontData* f, const cVector2f& size, const tWString& text) { return f->GetLength(size, text.c_str()); }>(
      "float GetLength(const cVector2f&in avSize, const tWString&in asString)");
  binding.Generic("void GetWordWrapRows(float afLength, const cVector2f&in avSize, const tWString&in asString, array<tWString> &inout avRows)",
                  +[](asIScriptGeneric* g) {
    auto* font = static_cast<iFontData*>(g->GetObject());
    auto* rows = *static_cast<CScriptArray**>(g->GetAddressOfArg(3));
    if (!font || !rows) return;
    const cVector2f size = **static_cast<cVector2f**>(g->GetAddressOfArg(1));
    tWStringVec found;
    font->GetWordWrapRows(g->GetArgFloat(0), size.y, size, **static_cast<tWString**>(g->GetAddressOfArg(2)), &found);
    rows->Resize(0);
    for (tWString& row : found) rows->InsertLast(&row);
  });
}

void iPostEffect::Reflect(IReflection& context) {
  context.Class<iPostEffect>("iPostEffect");
  // The script types derived from it, including the ones without a C++ class.
  for (const char* type : {"iPostEffect", "cPostEffect_ToneMapping", "cPostEffect_ImageTrail", "cPostEffect_RadialBlur",
                           "cPostEffect_ChromaticAberration", "cPostEffect_VideoDistortion", "cPostEffect_ImageFadeFX",
                           "cPostEffect_FXAA"}) {
    auto binding = context.Existing<iPostEffect>(type);
    binding.Method<&iPostEffect::SetActive>("void SetActive(bool abX)");
    binding.Method<&iPostEffect::IsActive>("bool IsActive()");
    binding.Method<&iPostEffect::SetDisabled>("void SetDisabled(bool abX)");
    binding.Method<&iPostEffect::IsDisabled>("bool IsDisabled()");
    binding.Method<&iPostEffect::Reset>("void Reset()");
  }
}

void ReflectGraphics(IReflection& context) {
  cBoneState::Reflect(context);
  cMaterial::Reflect(context);
  cMesh::Reflect(context);
  cPostEffectComposite::Reflect(context);
  cPostEffect_ChromaticAberration::Reflect(context);
  cPostEffect_ImageFadeFX::Reflect(context);
  cPostEffect_ImageTrail::Reflect(context);
  cPostEffect_RadialBlur::Reflect(context);
  cPostEffect_ToneMap::Reflect(context);
  cPostEffect_VideoDistortion::Reflect(context);
  iFontData::Reflect(context);
  iPostEffect::Reflect(context);
}

} // namespace hpl
