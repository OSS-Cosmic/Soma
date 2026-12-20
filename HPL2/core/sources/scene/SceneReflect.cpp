#include "impl/ReflectContext.h"
#include "impl/ScriptMathTypes.h"
#include "scene/AnimationState.h"
#include "scene/Beam.h"
#include "scene/BillBoard.h"
#include "scene/Camera.h"
#include "scene/Entity3D.h"
#include "scene/FogArea.h"
#include "scene/ForceField.h"
#include "scene/GuiSetEntity.h"
#include "scene/Light.h"
#include "scene/LightDirectional.h"
#include "scene/LightPoint.h"
#include "scene/LightSpot.h"
#include "scene/MeshEntity.h"
#include "scene/Node3D.h"
#include "scene/ParticleSystem.h"
#include "scene/EnvironmentParticles.h"
#include "scene/LightSpot.h"
#include "scene/SoundEntity.h"
#include "scene/SubMeshEntity.h"
#include "scene/Viewport.h"
#include "scene/World.h"

namespace hpl {

template<class T>
static void BindLightMethods(ReflectContext::ClassBinding<T> binding) {
  binding.template Method<&T::GetUniqueID>("int GetUniqueID()");
  binding.template Method<&T::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.template Method<&T::SetName>("void SetName(const tString&in asName)");
  binding.template Method<&T::HasParent>("bool HasParent()");
  binding.template Method<&T::IsActive>("bool IsActive() const");
  binding.template Method<&T::SetActive>("void SetActive(bool abActive)");
  binding.template Method<&T::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.template Method<&T::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.template Method<&T::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.template Method<&T::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.template Method<&T::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.template Method<&T::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.template Method<&T::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.template Method<&T::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.template Method<&T::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.template Method<&T::GetEntityParent>("iEntity3D@ GetEntityParent()");
  binding.template Method<&T::GetMaterial>("cMaterial@ GetMaterial()");
  binding.template Method<&T::CollidesWithBV>("bool CollidesWithBV(cBoundingVolume@ apBV)");
  binding.template Method<&T::CollidesWithFrustum>("bool CollidesWithFrustum(cFrustum @apFrustum)");
  binding.template Method<&T::IsStatic>("bool IsStatic()");
  binding.template Method<&T::IsVisible>("bool IsVisible()");
  binding.template Method<&T::SetVisible>("void SetVisible(bool abVisible)");
  binding.template Method<&T::GetVisibleVar>("bool GetVisibleVar()");
  binding.template Method<&T::SetCoverageAmount>("void SetCoverageAmount(float afX)");
  binding.template Method<&T::GetCoverageAmount>("float GetCoverageAmount() const");
  binding.template Method<&T::GetMatrixUpdateCount>("int GetMatrixUpdateCount()");
  binding.template Method<&T::GetRenderFrameCount>("int GetRenderFrameCount() const");
  binding.template Method<&T::SetRenderFrameCount>("void SetRenderFrameCount(int alCount)");
  binding.template Method<&T::AttachBillboard>("void AttachBillboard(cBillboard @apBillboard, const cColor &in aBaseColor, float afBaseBrightness)");
  binding.template Method<&T::RemoveBillboard>("void RemoveBillboard(cBillboard @apBillboard)");
  binding.template Method<&T::FadeTo>("void FadeTo(const cColor&in aCol, float afRadius, float afTime)");
  binding.template Method<&T::StopFading>("void StopFading()");
  binding.template Method<&T::IsFading>("bool IsFading()");
  binding.template Method<&T::SetFlickerActive>("void SetFlickerActive(bool abX)");
  binding.template Method<&T::GetFlickerActive>("bool GetFlickerActive()");
  binding.template Method<&T::SetFlicker>("void SetFlicker(const cColor&in aOffCol, float afOffRadius, float afOnMinLength, float afOnMaxLength, const tString &in asOnSound, const tString &in asOnPS, float afOffMinLength, float afOffMaxLength, const tString &in asOffSound, const tString &in asOffPS, bool abFade, float afOnFadeMinLength, float afOnFadeMaxLength, float afOffFadeMinLength, float afOffFadeMaxLength)");
  binding.template Method<&T::GetFlickerOnMinLength>("float GetFlickerOnMinLength()");
  binding.template Method<&T::GetFlickerOffMinLength>("float GetFlickerOffMinLength()");
  binding.template Method<&T::GetFlickerOnMaxLength>("float GetFlickerOnMaxLength()");
  binding.template Method<&T::GetFlickerOffMaxLength>("float GetFlickerOffMaxLength()");
  binding.template Method<&T::GetFlickerFade>("bool GetFlickerFade()");
  binding.template Method<&T::GetFlickerOnFadeMinLength>("float GetFlickerOnFadeMinLength()");
  binding.template Method<&T::GetFlickerOnFadeMaxLength>("float GetFlickerOnFadeMaxLength()");
  binding.template Method<&T::GetFlickerOffFadeMinLength>("float GetFlickerOffFadeMinLength()");
  binding.template Method<&T::GetFlickerOffFadeMaxLength>("float GetFlickerOffFadeMaxLength()");
  binding.template Method<&T::GetDiffuseColor>("const cColor& GetDiffuseColor()");
  binding.template Method<&T::GetDefaultDiffuseColor>("const cColor& GetDefaultDiffuseColor()");
  binding.template Method<&T::SetDefaultDiffuseColor>("void SetDefaultDiffuseColor(const cColor&in aColor)");
  binding.template Method<&T::GetSpecularColor>("const cColor& GetSpecularColor()");
  binding.template Method<&T::SetSpecularColor>("void SetSpecularColor(cColor aColor)");
  binding.template Method<&T::GetCastShadows>("bool GetCastShadows()");
  binding.template Method<&T::SetCastShadows>("void SetCastShadows(bool afX)");
  binding.template Method<&T::GetShadowMapBlurAmount>("float GetShadowMapBlurAmount() const");
  binding.template Method<&T::SetShadowMapBlurAmount>("void SetShadowMapBlurAmount(float afX)");
  binding.template Method<&T::GetOcclusionCullShadowCasters>("bool GetOcclusionCullShadowCasters() const");
  binding.template Method<&T::SetOcclusionCullShadowCasters>("void SetOcclusionCullShadowCasters(bool abX)");
  binding.template Method<&T::SetRadius>("void SetRadius(float afX)");
  binding.template Method<&T::GetRadius>("float GetRadius()");
  binding.template Method<&T::SetFalloffPow>("void SetFalloffPow(float afX)");
  binding.template Method<&T::GetFalloffPow>("float GetFalloffPow()");
  binding.template Method<&T::GetSourceRadius>("float GetSourceRadius()");
  binding.template Method<&T::SetSourceRadius>("void SetSourceRadius(float afX)");
  binding.template Method<&T::SetBrightness>("void SetBrightness(float afX)");
  binding.template Method<&T::GetBrightness>("float GetBrightness()");
}

void cAnimationState::Reflect(ReflectContext& context) {
  auto binding = context.Class<cAnimationState>("cAnimationState");
  binding.Method<&cAnimationState::GetName>("const tString& GetName()");
  binding.Method<&cAnimationState::Update>("void Update(float afTimeStep)");
  binding.Method<&cAnimationState::DataIsInMeshFile>("bool DataIsInMeshFile()");
  binding.Method<&cAnimationState::IsFading>("bool IsFading()");
  binding.Method<&cAnimationState::IsOver>("bool IsOver()");
  binding.Method<&cAnimationState::FadeIn>("void FadeIn(float afTime)");
  binding.Method<&cAnimationState::FadeOut>("void FadeOut(float afTime)");
  binding.Method<&cAnimationState::SetLength>("void SetLength(float afLength)");
  binding.Method<&cAnimationState::GetLength>("float GetLength()");
  binding.Method<&cAnimationState::SetWeight>("void SetWeight(float afWeight)");
  binding.Method<&cAnimationState::GetWeight>("float GetWeight()");
  binding.Method<&cAnimationState::SetSpeed>("void SetSpeed(float afSpeed)");
  binding.Method<&cAnimationState::GetSpeed>("float GetSpeed()");
  binding.Method<&cAnimationState::SetBaseSpeed>("void SetBaseSpeed(float afSpeed)");
  binding.Method<&cAnimationState::GetBaseSpeed>("float GetBaseSpeed()");
  binding.Method<&cAnimationState::SetTimePosition>("void SetTimePosition(float afPosition)");
  binding.Method<&cAnimationState::GetTimePosition>("float GetTimePosition()");
  binding.Method<&cAnimationState::GetPreviousTimePosition>("float GetPreviousTimePosition()");
  binding.Method<&cAnimationState::SetRelativeTimePosition>("void SetRelativeTimePosition(float afPosition)");
  binding.Method<&cAnimationState::GetRelativeTimePosition>("float GetRelativeTimePosition()");
  binding.Method<&cAnimationState::IsActive>("bool IsActive()");
  binding.Method<&cAnimationState::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cAnimationState::IsLooping>("bool IsLooping()");
  binding.Method<&cAnimationState::SetLoop>("void SetLoop(bool abLoop)");
  binding.Method<&cAnimationState::IsPaused>("bool IsPaused()");
  binding.Method<&cAnimationState::SetPaused>("void SetPaused(bool abPaused)");
  binding.Method<&cAnimationState::AddTimePosition>("void AddTimePosition(float afAdd)");
  binding.Method<&cAnimationState::GetAnimation>("cAnimation@ GetAnimation()");
  binding.Method<&cAnimationState::GetFadeStep>("float GetFadeStep()");
  binding.Method<&cAnimationState::SetFadeStep>("void SetFadeStep(float afX)");
}

void cBeam::Reflect(ReflectContext& context) {
  auto binding = context.Class<cBeam>("cBeam");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&cBeam::GetUniqueID>("int GetUniqueID()");
  binding.Method<&cBeam::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](cBeam* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&cBeam::SetName>("void SetName(const tString&in asName)");
  binding.Method<&cBeam::HasParent>("bool HasParent()");
  binding.Method<&cBeam::IsActive>("bool IsActive() const");
  binding.Method<&cBeam::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cBeam::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cBeam* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&cBeam::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cBeam* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&cBeam::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cBeam* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cBeam::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cBeam* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cBeam::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&cBeam::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&cBeam::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&cBeam::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&cBeam::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&cBeam::GetEntityParent>("iEntity3D@ GetEntityParent()");
  binding.Method<&cBeam::GetMaterial>("cMaterial@ GetMaterial()");
  binding.Method<&cBeam::CollidesWithBV>("bool CollidesWithBV(cBoundingVolume@ apBV)");
  binding.Method<&cBeam::CollidesWithFrustum>("bool CollidesWithFrustum(cFrustum @apFrustum)");
  binding.Adapter<[](cBeam* self, int a0, bool a1) -> void { self->SetRenderFlagBit(a0, a1); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Adapter<[](cBeam* self, int a0) -> bool { return self->GetRenderFlagBit(a0); }>("bool GetRenderFlagBit(int alFlagBit)");
  binding.Adapter<[](cBeam* self) -> int { return self->GetRenderFlags(); }>("int GetRenderFlags() const");
  binding.Method<&cBeam::IsStatic>("bool IsStatic()");
  binding.Method<&cBeam::IsVisible>("bool IsVisible()");
  binding.Method<&cBeam::SetVisible>("void SetVisible(bool abVisible)");
  binding.Method<&cBeam::GetVisibleVar>("bool GetVisibleVar()");
  binding.Method<&cBeam::SetCoverageAmount>("void SetCoverageAmount(float afX)");
  binding.Method<&cBeam::GetCoverageAmount>("float GetCoverageAmount() const");
  binding.Method<&cBeam::GetMatrixUpdateCount>("int GetMatrixUpdateCount()");
  binding.Method<&cBeam::GetRenderFrameCount>("int GetRenderFrameCount() const");
  binding.Method<&cBeam::SetRenderFrameCount>("void SetRenderFrameCount(int alCount)");
  binding.Method<&cBeam::SetSize>("void SetSize(const cVector2f&in avSize)");
  binding.Method<&cBeam::GetSize>("cVector2f GetSize()");
  binding.Method<&cBeam::SetColor>("void SetColor(const cColor &in aColor)");
  binding.Method<&cBeam::GetColor>("const cColor& GetColor()");
  binding.Method<&cBeam::SetTileHeight>("void SetTileHeight(bool abX)");
  binding.Method<&cBeam::GetTileHeight>("bool GetTileHeight()");
  binding.Method<&cBeam::SetMultiplyAlphaWithColor>("void SetMultiplyAlphaWithColor(bool abX)");
  binding.Method<&cBeam::GetMultiplyAlphaWithColor>("bool GetMultiplyAlphaWithColor()");
  binding.Method<&cBeam::GetEnd>("cBeamEnd@ GetEnd()");
  binding.Method<&cBeam::GetAxis>("cVector3f GetAxis()");
  binding.Method<&cBeam::GetMidPosition>("cVector3f GetMidPosition()");
}

void cBeamEnd::Reflect(ReflectContext& context) {
  auto binding = context.Class<cBeamEnd>("cBeamEnd");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&cBeamEnd::GetUniqueID>("int GetUniqueID()");
  binding.Method<&cBeamEnd::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](cBeamEnd* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&cBeamEnd::SetName>("void SetName(const tString&in asName)");
  binding.Method<&cBeamEnd::HasParent>("bool HasParent()");
  binding.Method<&cBeamEnd::IsActive>("bool IsActive() const");
  binding.Method<&cBeamEnd::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cBeamEnd::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cBeamEnd* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&cBeamEnd::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cBeamEnd* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&cBeamEnd::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cBeamEnd* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cBeamEnd::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cBeamEnd* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cBeamEnd::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&cBeamEnd::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&cBeamEnd::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&cBeamEnd::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&cBeamEnd::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&cBeamEnd::GetEntityParent>("iEntity3D@ GetEntityParent()");
  binding.Method<&cBeamEnd::SetColor>("void SetColor(const cColor &in aColor)");
  binding.Method<&cBeamEnd::GetColor>("const cColor& GetColor()");
}

void cBillboard::Reflect(ReflectContext& context) {
  auto binding = context.Class<cBillboard>("cBillboard");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&cBillboard::GetUniqueID>("int GetUniqueID()");
  binding.Method<&cBillboard::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](cBillboard* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&cBillboard::SetName>("void SetName(const tString&in asName)");
  binding.Method<&cBillboard::HasParent>("bool HasParent()");
  binding.Method<&cBillboard::IsActive>("bool IsActive() const");
  binding.Method<&cBillboard::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cBillboard::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cBillboard* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&cBillboard::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cBillboard* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&cBillboard::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cBillboard* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cBillboard::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cBillboard* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cBillboard::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&cBillboard::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&cBillboard::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&cBillboard::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&cBillboard::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&cBillboard::GetEntityParent>("iEntity3D@ GetEntityParent()");
  binding.Method<&cBillboard::GetMaterial>("cMaterial@ GetMaterial()");
  binding.Method<&cBillboard::CollidesWithBV>("bool CollidesWithBV(cBoundingVolume@ apBV)");
  binding.Method<&cBillboard::CollidesWithFrustum>("bool CollidesWithFrustum(cFrustum @apFrustum)");
  binding.Adapter<[](cBillboard* self, int a0, bool a1) -> void { self->SetRenderFlagBit(a0, a1); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Adapter<[](cBillboard* self, int a0) -> bool { return self->GetRenderFlagBit(a0); }>("bool GetRenderFlagBit(int alFlagBit)");
  binding.Adapter<[](cBillboard* self) -> int { return self->GetRenderFlags(); }>("int GetRenderFlags() const");
  binding.Method<&cBillboard::IsStatic>("bool IsStatic()");
  binding.Method<&cBillboard::IsVisible>("bool IsVisible()");
  binding.Method<&cBillboard::SetVisible>("void SetVisible(bool abVisible)");
  binding.Method<&cBillboard::GetVisibleVar>("bool GetVisibleVar()");
  binding.Method<&cBillboard::SetCoverageAmount>("void SetCoverageAmount(float afX)");
  binding.Method<&cBillboard::GetCoverageAmount>("float GetCoverageAmount() const");
  binding.Method<&cBillboard::GetMatrixUpdateCount>("int GetMatrixUpdateCount()");
  binding.Method<&cBillboard::GetRenderFrameCount>("int GetRenderFrameCount() const");
  binding.Method<&cBillboard::SetRenderFrameCount>("void SetRenderFrameCount(int alCount)");
  binding.Method<&cBillboard::SetAxis>("void SetAxis(const cVector3f&in avAxis)");
  binding.Method<&cBillboard::SetForwardOffset>("void SetForwardOffset(float afOffset)");
  binding.Method<&cBillboard::GetForwardOffset>("float GetForwardOffset()");
  binding.Method<&cBillboard::SetColor>("void SetColor(const cColor &in aColor)");
  binding.Method<&cBillboard::GetColor>("const cColor& GetColor()");
  binding.Method<&cBillboard::SetHaloAlpha>("void SetHaloAlpha(float afX)");
  binding.Method<&cBillboard::GetHaloAlpha>("float GetHaloAlpha()");
  binding.Method<&cBillboard::SetBrightness>("void SetBrightness(float afX)");
  binding.Method<&cBillboard::GetBrightness>("float GetBrightness()");
}

void cCamera::Reflect(ReflectContext& context) {
  auto binding = context.Class<cCamera>("cCamera");
  binding.Method<&cCamera::GetPosition>("const cVector3f& GetPosition() const");
  binding.Method<&cCamera::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Method<&cCamera::MoveForward>("void MoveForward(float afDist)");
  binding.Method<&cCamera::MoveRight>("void MoveRight(float afDist)");
  binding.Method<&cCamera::MoveUp>("void MoveUp(float afDist)");
  binding.Method<&cCamera::SetFOV>("void SetFOV(float afAngle)");
  binding.Method<&cCamera::GetFOV>("float GetFOV()");
  binding.Method<&cCamera::SetAspect>("void SetAspect(float afSpect)");
  binding.Method<&cCamera::GetAspect>("float GetAspect()");
  binding.Method<&cCamera::SetFarClipPlane>("void SetFarClipPlane(float afX)");
  binding.Method<&cCamera::GetFarClipPlane>("float GetFarClipPlane()");
  binding.Method<&cCamera::SetNearClipPlane>("void SetNearClipPlane(float afX)");
  binding.Method<&cCamera::GetNearClipPlane>("float GetNearClipPlane()");
  binding.Method<&cCamera::SetOrthoViewSize>("void SetOrthoViewSize(const cVector2f &in avSize)");
  binding.Method<&cCamera::GetOrthoViewSize>("const cVector2f& GetOrthoViewSize()");
  binding.Method<&cCamera::SetInifintiveFarPlane>("void SetInifintiveFarPlane(bool abX)");
  binding.Method<&cCamera::GetInifintiveFarPlane>("bool GetInifintiveFarPlane()");
  binding.Method<&cCamera::GetFrustum>("cFrustum@ GetFrustum()");
  binding.Method<&cCamera::GetExtendedFrustum>("cFrustum@ GetExtendedFrustum()");
  binding.Method<&cCamera::ResetRotation>("void ResetRotation()");
  binding.Method<&cCamera::AttachEntity>("void AttachEntity(iEntity3D@ aEntity)");
  binding.Method<&cCamera::RemoveEntity>("void RemoveEntity(iEntity3D@ aEntity)");
  binding.Method<&cCamera::GetAttachmentNode>("cNode3D@ GetAttachmentNode()");
  binding.Method<&cCamera::ClearAttachedEntities>("void ClearAttachedEntities()");
  binding.Method<&cCamera::SetPitch>("void SetPitch(float afAngle)");
  binding.Method<&cCamera::SetYaw>("void SetYaw(float afAngle)");
  binding.Method<&cCamera::SetRoll>("void SetRoll(float afAngle)");
  binding.Method<&cCamera::AddPitch>("void AddPitch(float afAngle)");
  binding.Method<&cCamera::AddYaw>("void AddYaw(float afAngle)");
  binding.Method<&cCamera::AddRoll>("void AddRoll(float afAngle)");
  binding.Method<&cCamera::GetPitch>("float GetPitch() const");
  binding.Method<&cCamera::GetYaw>("float GetYaw() const");
  binding.Method<&cCamera::GetRoll>("float GetRoll() const");
  binding.Method<&cCamera::SetPitchLimits>("void SetPitchLimits(float afMin, float afMax)");
  binding.Method<&cCamera::GetPitchMinLimit>("float GetPitchMinLimit()");
  binding.Method<&cCamera::GetPitchMaxLimit>("float GetPitchMaxLimit()");
  binding.Method<&cCamera::SetYawLimits>("void SetYawLimits(float afMin, float afMax)");
  binding.Method<&cCamera::GetYawMinLimit>("float GetYawMinLimit()");
  binding.Method<&cCamera::GetYawMaxLimit>("float GetYawMaxLimit()");
  binding.Method<&cCamera::SetExtendedPitch>("void SetExtendedPitch(float afAngle)");
  binding.Method<&cCamera::SetExtendedYaw>("void SetExtendedYaw(float afAngle)");
  binding.Method<&cCamera::GetExtendedPitch>("float GetExtendedPitch() const");
  binding.Method<&cCamera::GetExtendedYaw>("float GetExtendedYaw() const");
  binding.Method<&cCamera::SetForward>("void SetForward(const cVector3f&in avX)");
  binding.Method<&cCamera::SetRight>("void SetRight(const cVector3f&in avX)");
  binding.Method<&cCamera::SetUp>("void SetUp(const cVector3f&in avX)");
  binding.Method<&cCamera::GetForward>("cVector3f GetForward()");
  binding.Method<&cCamera::GetRight>("cVector3f GetRight()");
  binding.Method<&cCamera::GetUp>("cVector3f GetUp()");
  binding.Adapter<[](cCamera* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetRotationMatrix())); return m; }>("const cMatrixf& GetRotationMatrix()");
  binding.Adapter<[](cCamera* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetViewMatrix())); return m; }>("const cMatrixf& GetViewMatrix()");
  binding.Adapter<[](cCamera* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetProjectionMatrix())); return m; }>("const cMatrixf& GetProjectionMatrix()");
  binding.Adapter<[](cCamera* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetMoveMatrix())); return m; }>("const cMatrixf& GetMoveMatrix()");
}

void cFogArea::Reflect(ReflectContext& context) {
  auto binding = context.Class<cFogArea>("cFogArea");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&cFogArea::GetUniqueID>("int GetUniqueID()");
  binding.Method<&cFogArea::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](cFogArea* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&cFogArea::SetName>("void SetName(const tString&in asName)");
  binding.Method<&cFogArea::HasParent>("bool HasParent()");
  binding.Method<&cFogArea::IsActive>("bool IsActive() const");
  binding.Method<&cFogArea::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cFogArea::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cFogArea* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&cFogArea::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cFogArea* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&cFogArea::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cFogArea* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cFogArea::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cFogArea* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cFogArea::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&cFogArea::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&cFogArea::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&cFogArea::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&cFogArea::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&cFogArea::GetEntityParent>("iEntity3D@ GetEntityParent()");
  binding.Method<&cFogArea::GetMaterial>("cMaterial@ GetMaterial()");
  binding.Method<&cFogArea::CollidesWithBV>("bool CollidesWithBV(cBoundingVolume@ apBV)");
  binding.Method<&cFogArea::CollidesWithFrustum>("bool CollidesWithFrustum(cFrustum @apFrustum)");
  binding.Adapter<[](cFogArea* self, int a0, bool a1) -> void { self->SetRenderFlagBit(a0, a1); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Adapter<[](cFogArea* self, int a0) -> bool { return self->GetRenderFlagBit(a0); }>("bool GetRenderFlagBit(int alFlagBit)");
  binding.Adapter<[](cFogArea* self) -> int { return self->GetRenderFlags(); }>("int GetRenderFlags() const");
  binding.Method<&cFogArea::IsStatic>("bool IsStatic()");
  binding.Method<&cFogArea::IsVisible>("bool IsVisible()");
  binding.Method<&cFogArea::SetVisible>("void SetVisible(bool abVisible)");
  binding.Method<&cFogArea::GetVisibleVar>("bool GetVisibleVar()");
  binding.Method<&cFogArea::SetCoverageAmount>("void SetCoverageAmount(float afX)");
  binding.Method<&cFogArea::GetCoverageAmount>("float GetCoverageAmount() const");
  binding.Method<&cFogArea::GetMatrixUpdateCount>("int GetMatrixUpdateCount()");
  binding.Method<&cFogArea::GetRenderFrameCount>("int GetRenderFrameCount() const");
  binding.Method<&cFogArea::SetRenderFrameCount>("void SetRenderFrameCount(int alCount)");
  binding.Method<&cFogArea::GetColor>("const cColor& GetColor()");
  binding.Method<&cFogArea::SetColor>("void SetColor(const cColor&in aCol)");
  binding.Method<&cFogArea::GetSize>("const cVector3f& GetSize()");
  binding.Method<&cFogArea::SetSize>("void SetSize(const cVector3f&in avSize)");
  binding.Method<&cFogArea::SetStart>("void SetStart(float afX)");
  binding.Method<&cFogArea::SetEnd>("void SetEnd(float afX)");
  binding.Method<&cFogArea::GetStart>("float GetStart()");
  binding.Method<&cFogArea::GetEnd>("float GetEnd()");
  binding.Method<&cFogArea::SetFalloffExp>("void SetFalloffExp(float afX)");
  binding.Method<&cFogArea::GetFalloffExp>("float GetFalloffExp()");
  binding.Method<&cFogArea::SetShowBacksideWhenOutside>("void SetShowBacksideWhenOutside(bool abX)");
  binding.Method<&cFogArea::SetShowBacksideWhenInside>("void SetShowBacksideWhenInside(bool abX)");
  binding.Method<&cFogArea::GetShowBacksideWhenOutside>("bool GetShowBacksideWhenOutside()");
  binding.Method<&cFogArea::GetShowBacksideWhenInside>("bool GetShowBacksideWhenInside()");
}

void cForceField::Reflect(ReflectContext& context) {
  auto binding = context.Class<cForceField>("cForceField");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&cForceField::GetUniqueID>("int GetUniqueID()");
  binding.Method<&cForceField::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](cForceField* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&cForceField::SetName>("void SetName(const tString&in asName)");
  binding.Method<&cForceField::HasParent>("bool HasParent()");
  binding.Method<&cForceField::IsActive>("bool IsActive() const");
  binding.Method<&cForceField::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cForceField::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cForceField* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&cForceField::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cForceField* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&cForceField::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cForceField* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cForceField::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cForceField* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cForceField::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&cForceField::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&cForceField::GetScriptableIsSaved>("bool GetScriptableIsSaved()");
  binding.Method<&cForceField::SetScriptableIsSaved>("void SetScriptableIsSaved(bool abX)");
  binding.Method<&cForceField::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&cForceField::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&cForceField::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&cForceField::GetEntityParent>("iEntity3D@ GetEntityParent()");
  binding.Method<&cForceField::GetMaterial>("cMaterial@ GetMaterial()");
  binding.Method<&cForceField::CollidesWithBV>("bool CollidesWithBV(cBoundingVolume@ apBV)");
  binding.Method<&cForceField::CollidesWithFrustum>("bool CollidesWithFrustum(cFrustum @apFrustum)");
  binding.Adapter<[](cForceField* self, int a0, bool a1) -> void { self->SetRenderFlagBit(a0, a1); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Adapter<[](cForceField* self, int a0) -> bool { return self->GetRenderFlagBit(a0); }>("bool GetRenderFlagBit(int alFlagBit)");
  binding.Adapter<[](cForceField* self) -> int { return self->GetRenderFlags(); }>("int GetRenderFlags() const");
  binding.Method<&cForceField::IsStatic>("bool IsStatic()");
  binding.Method<&cForceField::IsVisible>("bool IsVisible()");
  binding.Method<&cForceField::SetVisible>("void SetVisible(bool abVisible)");
  binding.Method<&cForceField::GetVisibleVar>("bool GetVisibleVar()");
  binding.Method<&cForceField::SetCoverageAmount>("void SetCoverageAmount(float afX)");
  binding.Method<&cForceField::GetCoverageAmount>("float GetCoverageAmount() const");
  binding.Method<&cForceField::GetMatrixUpdateCount>("int GetMatrixUpdateCount()");
  binding.Method<&cForceField::GetRenderFrameCount>("int GetRenderFrameCount() const");
  binding.Method<&cForceField::SetRenderFrameCount>("void SetRenderFrameCount(int alCount)");
  binding.Method<&cForceField::FadeTo>("void FadeTo(float afAmount, float afTime)");
  binding.Method<&cForceField::FadeOut>("void FadeOut(float afTime)");
  binding.Method<&cForceField::SetRadius>("void SetRadius(float afX)");
  binding.Method<&cForceField::GetRadius>("float GetRadius()");
  binding.Method<&cForceField::GetFinalRadius>("float GetFinalRadius()");
  binding.Method<&cForceField::SetFalloffStartRadius>("void SetFalloffStartRadius(float afX)");
  binding.Method<&cForceField::GetFalloffStartRadius>("float GetFalloffStartRadius()");
  binding.Method<&cForceField::GetFinalFalloffStartRadius>("float GetFinalFalloffStartRadius()");
  binding.Method<&cForceField::SetForce>("void SetForce(float afX)");
  binding.Method<&cForceField::GetForce>("float GetForce()");
  binding.Method<&cForceField::GetFinalForce>("float GetFinalForce()");
  binding.Method<&cForceField::SetFreq>("void SetFreq(float afX)");
  binding.Method<&cForceField::GetFreq>("float GetFreq()");
  binding.Method<&cForceField::GetFinalFreq>("float GetFinalFreq()");
  binding.Method<&cForceField::SetAutoRemove>("void SetAutoRemove(bool abX)");
  binding.Method<&cForceField::GetAutoRemove>("bool GetAutoRemove()");
  binding.Method<&cForceField::GetT>("float GetT()");
  binding.Method<&cForceField::SetPulsateActive>("void SetPulsateActive(bool abX)");
  binding.Method<&cForceField::GetPulsateActive>("bool GetPulsateActive()");
  binding.Method<&cForceField::SetPulsateRadiusMulMin>("void SetPulsateRadiusMulMin(const cVector2f&in avVec)");
  binding.Method<&cForceField::SetPulsateRadiusMulMax>("void SetPulsateRadiusMulMax(const cVector2f&in avVec)");
  binding.Method<&cForceField::SetPulsateForceMulMin>("void SetPulsateForceMulMin(const cVector2f&in avVec)");
  binding.Method<&cForceField::SetPulsateForceMulMax>("void SetPulsateForceMulMax(const cVector2f&in avVec)");
  binding.Method<&cForceField::SetPulsateDecSpeed>("void SetPulsateDecSpeed(const cVector2f&in avVec)");
  binding.Method<&cForceField::SetPulsateIncSpeed>("void SetPulsateIncSpeed(const cVector2f&in avVec)");
  binding.Method<&cForceField::GetPulsateRadiusMulMin>("const cVector2f& GetPulsateRadiusMulMin()");
  binding.Method<&cForceField::GetPulsateRadiusMulMax>("const cVector2f& GetPulsateRadiusMulMax()");
  binding.Method<&cForceField::GetPulsateForceMulMin>("const cVector2f& GetPulsateForceMulMin()");
  binding.Method<&cForceField::GetPulsateForceMulMax>("const cVector2f& GetPulsateForceMulMax()");
  binding.Method<&cForceField::GetPulsateDecSpeed>("const cVector2f& GetPulsateDecSpeed()");
  binding.Method<&cForceField::GetPulsateIncSpeed>("const cVector2f& GetPulsateIncSpeed()");
}

void cForceFieldIterator::Reflect(ReflectContext& context) {
  auto binding = context.Class<cForceFieldIterator>("cForceFieldIterator", asOBJ_REF);
  binding.Method<&cForceFieldIterator::HasNext>("bool HasNext()");
  binding.Method<&cForceFieldIterator::Next>("cForceField@ Next()");
  binding.Method<&cForceFieldIterator::PeekNext>("cForceField@ PeekNext()");
}

void cGuiSetEntity::Reflect(ReflectContext& context) {
  auto binding = context.Class<cGuiSetEntity>("cGuiSetEntity");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&cGuiSetEntity::GetUniqueID>("int GetUniqueID()");
  binding.Method<&cGuiSetEntity::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](cGuiSetEntity* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&cGuiSetEntity::SetName>("void SetName(const tString&in asName)");
  binding.Method<&cGuiSetEntity::HasParent>("bool HasParent()");
  binding.Method<&cGuiSetEntity::IsActive>("bool IsActive() const");
  binding.Method<&cGuiSetEntity::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cGuiSetEntity::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cGuiSetEntity* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&cGuiSetEntity::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cGuiSetEntity* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&cGuiSetEntity::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cGuiSetEntity* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cGuiSetEntity::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cGuiSetEntity* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cGuiSetEntity::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&cGuiSetEntity::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&cGuiSetEntity::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&cGuiSetEntity::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&cGuiSetEntity::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&cGuiSetEntity::GetEntityParent>("iEntity3D@ GetEntityParent()");
}

void cLightDirectional::Reflect(ReflectContext& context) {
  auto binding = context.Class<cLightDirectional>("cLightDirectional");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Cast<iLight>("iLight");
  BindLightMethods(binding);
  binding.Adapter<[](cLightDirectional* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Adapter<[](cLightDirectional* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Adapter<[](cLightDirectional* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Adapter<[](cLightDirectional* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Adapter<[](cLightDirectional* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Adapter<[](cLightDirectional* self, int a0, bool a1) -> void { self->SetRenderFlagBit(a0, a1); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Adapter<[](cLightDirectional* self, int a0) -> bool { return self->GetRenderFlagBit(a0); }>("bool GetRenderFlagBit(int alFlagBit)");
  binding.Adapter<[](cLightDirectional* self) -> int { return self->GetRenderFlags(); }>("int GetRenderFlags() const");
  binding.Adapter<[](cLightDirectional* self, const cColor& a0) -> void { self->SetDiffuseColor(a0); }>("void SetDiffuseColor(const cColor&in aColor)");
  binding.Adapter<[](cLightDirectional* self) -> int { return self->GetShadowCastersAffected(); }>("int GetShadowCastersAffected()");
  binding.Adapter<[](cLightDirectional* self, int a0) -> void { self->SetShadowCastersAffected(a0); }>("void SetShadowCastersAffected(int alX)");
}

void cLightPoint::Reflect(ReflectContext& context) {
  auto binding = context.Class<cLightPoint>("cLightPoint");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Cast<iLight>("iLight");
  BindLightMethods(binding);
  binding.Adapter<[](cLightPoint* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Adapter<[](cLightPoint* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Adapter<[](cLightPoint* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Adapter<[](cLightPoint* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Adapter<[](cLightPoint* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Adapter<[](cLightPoint* self, int a0, bool a1) -> void { self->SetRenderFlagBit(a0, a1); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Adapter<[](cLightPoint* self, int a0) -> bool { return self->GetRenderFlagBit(a0); }>("bool GetRenderFlagBit(int alFlagBit)");
  binding.Adapter<[](cLightPoint* self) -> int { return self->GetRenderFlags(); }>("int GetRenderFlags() const");
  binding.Adapter<[](cLightPoint* self, const cColor& a0) -> void { self->SetDiffuseColor(a0); }>("void SetDiffuseColor(const cColor&in aColor)");
  binding.Adapter<[](cLightPoint* self) -> int { return self->GetShadowCastersAffected(); }>("int GetShadowCastersAffected()");
  binding.Adapter<[](cLightPoint* self, int a0) -> void { self->SetShadowCastersAffected(a0); }>("void SetShadowCastersAffected(int alX)");
}

void cLightSpot::Reflect(ReflectContext& context) {
  auto binding = context.Class<cLightSpot>("cLightSpot");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Cast<iLight>("iLight");
  BindLightMethods(binding);
  binding.Adapter<[](cLightSpot* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Adapter<[](cLightSpot* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Adapter<[](cLightSpot* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Adapter<[](cLightSpot* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Adapter<[](cLightSpot* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Adapter<[](cLightSpot* self, int a0, bool a1) -> void { self->SetRenderFlagBit(a0, a1); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Adapter<[](cLightSpot* self, int a0) -> bool { return self->GetRenderFlagBit(a0); }>("bool GetRenderFlagBit(int alFlagBit)");
  binding.Adapter<[](cLightSpot* self) -> int { return self->GetRenderFlags(); }>("int GetRenderFlags() const");
  binding.Adapter<[](cLightSpot* self, const cColor& a0) -> void { self->SetDiffuseColor(a0); }>("void SetDiffuseColor(const cColor&in aColor)");
  binding.Adapter<[](cLightSpot* self) -> int { return self->GetShadowCastersAffected(); }>("int GetShadowCastersAffected()");
  binding.Adapter<[](cLightSpot* self, int a0) -> void { self->SetShadowCastersAffected(a0); }>("void SetShadowCastersAffected(int alX)");
  binding.Adapter<[](cLightSpot* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetViewMatrix())); return m; }>("const cMatrixf& GetViewMatrix()");
  binding.Adapter<[](cLightSpot* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetProjectionMatrix())); return m; }>("const cMatrixf& GetProjectionMatrix()");
  binding.Adapter<[](cLightSpot* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetViewProjMatrix())); return m; }>("const cMatrixf& GetViewProjMatrix()");
  binding.Method<&cLightSpot::SetFOV>("void SetFOV(float afAngle)");
  binding.Method<&cLightSpot::GetFOV>("float GetFOV() const");
  binding.Method<&cLightSpot::GetTanHalfFOV>("float GetTanHalfFOV() const");
  binding.Method<&cLightSpot::GetCosHalfFOV>("float GetCosHalfFOV() const");
  binding.Method<&cLightSpot::SetAspect>("void SetAspect(float afAngle)");
  binding.Method<&cLightSpot::GetAspect>("float GetAspect()");
  binding.Method<&cLightSpot::SetNearClipPlane>("void SetNearClipPlane(float afX)");
  binding.Method<&cLightSpot::GetNearClipPlane>("float GetNearClipPlane()");
  binding.Method<&cLightSpot::GetFrustum>("cFrustum@ GetFrustum()");
  binding.Method<&cLightSpot::SetSpotFalloffPow>("void SetSpotFalloffPow(float afX)");
  binding.Method<&cLightSpot::GetSpotFalloffPow>("float GetSpotFalloffPow()");
}

void cMeshEntity::Reflect(ReflectContext& context) {
  auto binding = context.Class<cMeshEntity>("cMeshEntity");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&cMeshEntity::GetUniqueID>("int GetUniqueID()");
  binding.Method<&cMeshEntity::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](cMeshEntity* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&cMeshEntity::SetName>("void SetName(const tString&in asName)");
  binding.Method<&cMeshEntity::HasParent>("bool HasParent()");
  binding.Method<&cMeshEntity::IsActive>("bool IsActive() const");
  binding.Method<&cMeshEntity::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cMeshEntity::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cMeshEntity* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&cMeshEntity::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cMeshEntity* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&cMeshEntity::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cMeshEntity* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cMeshEntity::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cMeshEntity* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cMeshEntity::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&cMeshEntity::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&cMeshEntity::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&cMeshEntity::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&cMeshEntity::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&cMeshEntity::GetEntityParent>("iEntity3D@ GetEntityParent()");
  binding.Method<&cMeshEntity::GetMesh>("cMesh@ GetMesh()");
  binding.Method<&cMeshEntity::GetSubMeshEntity>("cSubMeshEntity@ GetSubMeshEntity(uint alIdx)");
  binding.Method<&cMeshEntity::GetSubMeshEntityName>("cSubMeshEntity@ GetSubMeshEntityName(const tString &in asName)");
  binding.Method<&cMeshEntity::GetSubMeshEntityNum>("int GetSubMeshEntityNum()");
  binding.Method<&cMeshEntity::GetAnimationState>("cAnimationState@ GetAnimationState(int alIndex)");
  binding.Method<&cMeshEntity::GetAnimationStateIndex>("int GetAnimationStateIndex(const tString &in asName)");
  binding.Method<&cMeshEntity::GetAnimationStateFromName>("cAnimationState@ GetAnimationStateFromName(const tString &in asName)");
  binding.Method<&cMeshEntity::GetAnimationStateNum>("int GetAnimationStateNum()");
  binding.Method<&cMeshEntity::Play>("void Play(int alIndex, bool abLoop, bool bStopPrev)");
  binding.Method<&cMeshEntity::PlayName>("void PlayName(const tString &in asName, bool abLoop, bool bStopPrev)");
  binding.Method<&cMeshEntity::Stop>("void Stop()");
  binding.Method<&cMeshEntity::PlayFadeTo>("void PlayFadeTo(int alIndex, bool abLoop, float afTime)");
  binding.Method<&cMeshEntity::PlayFadeToName>("void PlayFadeToName(const tString &in asName, bool abLoop, float afTime)");
  binding.Method<&cMeshEntity::AnimationIsOver>("bool AnimationIsOver(const tString &in asName)");
  binding.Method<&cMeshEntity::SetNormalizeAnimationWeights>("void SetNormalizeAnimationWeights(bool abX)");
  binding.Method<&cMeshEntity::GetNormalizeAnimationWeights>("bool GetNormalizeAnimationWeights()");
  binding.Method<&cMeshEntity::GetBoneStateRoot>("cNode3D@ GetBoneStateRoot()");
  binding.Method<&cMeshEntity::GetBoneState>("cBoneState@ GetBoneState(int alIndex)");
  binding.Method<&cMeshEntity::GetBoneStateIndex>("int GetBoneStateIndex(const tString &in asName)");
  binding.Method<&cMeshEntity::GetBoneStateIndexFromPtr>("int GetBoneStateIndexFromPtr(cBoneState@ apBoneState)");
  binding.Method<&cMeshEntity::GetBoneStateFromName>("cBoneState@ GetBoneStateFromName(const tString &in asName)");
  binding.Method<&cMeshEntity::GetBoneStateNum>("int GetBoneStateNum()");
  binding.Method<&cMeshEntity::SetSkeletonPhysicsActive>("void SetSkeletonPhysicsActive(bool abX)");
  binding.Method<&cMeshEntity::GetSkeletonPhysicsActive>("bool GetSkeletonPhysicsActive()");
  binding.Method<&cMeshEntity::SetSkeletonPhysicsCanSleep>("void SetSkeletonPhysicsCanSleep(bool abX)");
  binding.Method<&cMeshEntity::GetSkeletonPhysicsCanSleep>("bool GetSkeletonPhysicsCanSleep()");
  binding.Method<&cMeshEntity::GetSkeletonPhysicsWeight>("float GetSkeletonPhysicsWeight()");
  binding.Method<&cMeshEntity::SetSkeletonPhysicsWeight>("void SetSkeletonPhysicsWeight(float afX)");
  binding.Method<&cMeshEntity::FadeSkeletonPhysicsWeight>("void FadeSkeletonPhysicsWeight(float afTime)");
  binding.Method<&cMeshEntity::SetSkeletonCollidersActive>("void SetSkeletonCollidersActive(bool abX)");
  binding.Method<&cMeshEntity::GetSkeletonCollidersActive>("bool GetSkeletonCollidersActive()");
  binding.Method<&cMeshEntity::AlignBodiesToSkeleton>("void AlignBodiesToSkeleton(bool abCalculateSpeed)");
  binding.Method<&cMeshEntity::ResetGraphicsUpdated>("void ResetGraphicsUpdated()");
  binding.Method<&cMeshEntity::GetNodeState>("cNode3D@ GetNodeState(int alIndex)");
  binding.Method<&cMeshEntity::GetNodeStateIndex>("int GetNodeStateIndex(const tString &in asName)");
  binding.Method<&cMeshEntity::GetNodeStateFromName>("cNode3D@ GetNodeStateFromName(const tString &in asName)");
  binding.Method<&cMeshEntity::GetNodeStateNum>("int GetNodeStateNum()");
  binding.Method<&cMeshEntity::IsVisible>("bool IsVisible()");
  binding.Method<&cMeshEntity::SetVisible>("void SetVisible(bool abVisible)");
  binding.Method<&cMeshEntity::SetStatic>("void SetStatic(bool abX)");
  binding.Method<&cMeshEntity::IsStatic>("bool IsStatic()");
  binding.Adapter<[](cMeshEntity* self, int a0, bool a1) -> void { self->SetRenderFlagBit(a0, a1); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Method<&cMeshEntity::SetCoverageAmount>("void SetCoverageAmount(float afX)");
  binding.Method<&cMeshEntity::GetCoverageAmount>("float GetCoverageAmount()");
}

void cNode3D::Reflect(ReflectContext& context) {
  auto binding = context.Class<cNode3D>("cNode3D");
  binding.Method<&cNode3D::AddEntity>("bool AddEntity(iEntity3D@ apEntity)");
  binding.Method<&cNode3D::RemoveEntity>("bool RemoveEntity(iEntity3D@ apEntity)");
  binding.Method<&cNode3D::ClearEntities>("void ClearEntities()");
  binding.Method<&cNode3D::GetParent>("cNode3D@ GetParent()");
  binding.Method<&cNode3D::RemoveChild>("void RemoveChild(cNode3D@ apNode)");
  binding.Method<&cNode3D::SetParent>("void SetParent(cNode3D@ apNode)");
  binding.Method<&cNode3D::AddChild>("void AddChild(cNode3D@ apChild)");
  binding.Method<&cNode3D::GetName>("const tString& GetName()");
  binding.Method<&cNode3D::SetActive>("void SetActive(bool abX)");
  binding.Method<&cNode3D::IsActive>("bool IsActive()");
  binding.Method<&cNode3D::SetVisible>("int SetVisible(bool abX, bool abCascade)");
  binding.Method<&cNode3D::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cNode3D* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("const cMatrixf& GetLocalMatrix()");
  binding.Method<&cNode3D::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cNode3D* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("const cMatrixf& GetWorldMatrix()");
  binding.Method<&cNode3D::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cNode3D* self, const script::ScriptMatrix& a0, bool a1) -> void { self->SetMatrix(a0, a1); }>("void SetMatrix(const cMatrixf&in a_mtxTransform, bool abSetChildrenUpdated=true)");
  binding.Method<&cNode3D::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cNode3D* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cNode3D::AddScale>("void AddScale(const cVector3f&in avScale)");
  binding.Method<&cNode3D::AddTranslation>("void AddTranslation(const cVector3f&in avTrans)");
  binding.Method<&cNode3D::GetUsePreAnimTransform>("bool GetUsePreAnimTransform()");
  binding.Method<&cNode3D::GetUsePostAnimTransform>("bool GetUsePostAnimTransform()");
  binding.Adapter<[](cNode3D* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetPreAnimTransform())); return m; }>("const cMatrixf& GetPreAnimTransform()");
  binding.Adapter<[](cNode3D* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetPostAnimTransform())); return m; }>("const cMatrixf& GetPostAnimTransform()");
  binding.Method<&cNode3D::SetUsePreTransform>("void SetUsePreTransform(bool abX)");
  binding.Method<&cNode3D::SetUsePostTransform>("void SetUsePostTransform(bool abX)");
  binding.Adapter<[](cNode3D* self, const script::ScriptMatrix& a0) -> void { self->SetPreTransform(a0); }>("void SetPreTransform(const cMatrixf&in a_mtxTransform)");
  binding.Adapter<[](cNode3D* self, const script::ScriptMatrix& a0) -> void { self->SetPostTransform(a0); }>("void SetPostTransform(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cNode3D::ApplyPreAnimTransform>("void ApplyPreAnimTransform(bool abSetChildrenUpdated)");
  binding.Method<&cNode3D::ApplyPostAnimTransform>("void ApplyPostAnimTransform(bool abSetChildrenUpdated)");
  binding.Method<&cNode3D::SetCustomFlags>("void SetCustomFlags(int alX)");
  binding.Method<&cNode3D::GetCustomFlags>("int GetCustomFlags()");
  binding.Method<&cNode3D::UpdateMatrix>("void UpdateMatrix(bool abSetChildrenUpdated)");
  binding.Method<&cNode3D::UpdateEntityChildren>("void UpdateEntityChildren()");
}

void cParticleSystem::Reflect(ReflectContext& context) {
  auto binding = context.Class<cParticleSystem>("cParticleSystem");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&cParticleSystem::GetUniqueID>("int GetUniqueID()");
  binding.Method<&cParticleSystem::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](cParticleSystem* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&cParticleSystem::SetName>("void SetName(const tString&in asName)");
  binding.Method<&cParticleSystem::HasParent>("bool HasParent()");
  binding.Method<&cParticleSystem::IsActive>("bool IsActive() const");
  binding.Method<&cParticleSystem::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cParticleSystem::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cParticleSystem* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&cParticleSystem::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cParticleSystem* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&cParticleSystem::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cParticleSystem* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cParticleSystem::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cParticleSystem* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cParticleSystem::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&cParticleSystem::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&cParticleSystem::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&cParticleSystem::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&cParticleSystem::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&cParticleSystem::GetEntityParent>("iEntity3D@ GetEntityParent()");
  binding.Method<&cParticleSystem::IsVisible>("bool IsVisible()");
  binding.Method<&cParticleSystem::SetVisible>("void SetVisible(bool abVisible)");
  binding.Method<&cParticleSystem::GetRemoveWhenDead>("bool GetRemoveWhenDead()");
  binding.Method<&cParticleSystem::SetRemoveWhenDead>("void SetRemoveWhenDead(bool abX)");
  binding.Method<&cParticleSystem::Kill>("void Kill()");
  binding.Method<&cParticleSystem::KillInstantly>("void KillInstantly()");
  binding.Method<&cParticleSystem::SetColor>("void SetColor(const cColor&in aColor)");
  binding.Method<&cParticleSystem::SetFadeAtDistance>("void SetFadeAtDistance(bool abX)");
  binding.Method<&cParticleSystem::SetMinFadeDistanceStart>("void SetMinFadeDistanceStart(float afX)");
  binding.Method<&cParticleSystem::SetMinFadeDistanceEnd>("void SetMinFadeDistanceEnd(float afX)");
  binding.Method<&cParticleSystem::SetMaxFadeDistanceStart>("void SetMaxFadeDistanceStart(float afX)");
  binding.Method<&cParticleSystem::SetMaxFadeDistanceEnd>("void SetMaxFadeDistanceEnd(float afX)");
  binding.Method<&cParticleSystem::SetBrightness>("void SetBrightness(float afX)");
  binding.Method<&cParticleSystem::GetFadeAtDistance>("bool GetFadeAtDistance()");
  binding.Method<&cParticleSystem::GetMinFadeDistanceStart>("float GetMinFadeDistanceStart()");
  binding.Method<&cParticleSystem::GetMinFadeDistanceEnd>("float GetMinFadeDistanceEnd()");
  binding.Method<&cParticleSystem::GetMaxFadeDistanceStart>("float GetMaxFadeDistanceStart()");
  binding.Method<&cParticleSystem::GetMaxFadeDistanceEnd>("float GetMaxFadeDistanceEnd()");
  binding.Method<&cParticleSystem::GetBrightness>("float GetBrightness()");
}

void cSoundEntity::Reflect(ReflectContext& context) {
  auto binding = context.Class<cSoundEntity>("cSoundEntity");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&cSoundEntity::GetUniqueID>("int GetUniqueID()");
  binding.Method<&cSoundEntity::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](cSoundEntity* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&cSoundEntity::SetName>("void SetName(const tString&in asName)");
  binding.Method<&cSoundEntity::HasParent>("bool HasParent()");
  binding.Method<&cSoundEntity::IsActive>("bool IsActive() const");
  binding.Method<&cSoundEntity::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cSoundEntity::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cSoundEntity* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&cSoundEntity::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cSoundEntity* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&cSoundEntity::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cSoundEntity* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cSoundEntity::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cSoundEntity* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cSoundEntity::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&cSoundEntity::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&cSoundEntity::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&cSoundEntity::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&cSoundEntity::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&cSoundEntity::GetEntityParent>("iEntity3D@ GetEntityParent()");
  binding.Adapter<[](cSoundEntity* self) -> void { self->Play(); }>("void Play()");
  binding.Method<&cSoundEntity::Stop>("void Stop(bool abPlayEndSound)");
  binding.Method<&cSoundEntity::FadeIn>("void FadeIn(float afSpeed)");
  binding.Method<&cSoundEntity::FadeOut>("void FadeOut(float afSpeed)");
  binding.Method<&cSoundEntity::IsStopped>("bool IsStopped()");
  binding.Method<&cSoundEntity::IsFadingOut>("bool IsFadingOut()");
  binding.Method<&cSoundEntity::GetRemoveWhenOver>("bool GetRemoveWhenOver()");
  binding.Method<&cSoundEntity::SetVolume>("void SetVolume(float afX)");
  binding.Method<&cSoundEntity::GetVolume>("float GetVolume()");
  binding.Method<&cSoundEntity::GetMinDistance>("float GetMinDistance()");
  binding.Method<&cSoundEntity::GetMaxDistance>("float GetMaxDistance()");
  binding.Method<&cSoundEntity::GetCreationID>("int GetCreationID()");
}

void cSubMeshEntity::Reflect(ReflectContext& context) {
  auto binding = context.Class<cSubMeshEntity>("cSubMeshEntity");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Method<&cSubMeshEntity::GetUniqueID>("int GetUniqueID()");
  binding.Method<&cSubMeshEntity::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](cSubMeshEntity* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&cSubMeshEntity::SetName>("void SetName(const tString&in asName)");
  binding.Method<&cSubMeshEntity::HasParent>("bool HasParent()");
  binding.Method<&cSubMeshEntity::IsActive>("bool IsActive() const");
  binding.Method<&cSubMeshEntity::SetActive>("void SetActive(bool abActive)");
  binding.Method<&cSubMeshEntity::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](cSubMeshEntity* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&cSubMeshEntity::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](cSubMeshEntity* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&cSubMeshEntity::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](cSubMeshEntity* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&cSubMeshEntity::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](cSubMeshEntity* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&cSubMeshEntity::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&cSubMeshEntity::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&cSubMeshEntity::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&cSubMeshEntity::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&cSubMeshEntity::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&cSubMeshEntity::GetEntityParent>("iEntity3D@ GetEntityParent()");
  binding.Method<&cSubMeshEntity::GetMaterial>("cMaterial@ GetMaterial()");
  binding.Method<&cSubMeshEntity::CollidesWithBV>("bool CollidesWithBV(cBoundingVolume@ apBV)");
  binding.Method<&cSubMeshEntity::CollidesWithFrustum>("bool CollidesWithFrustum(cFrustum @apFrustum)");
  binding.Adapter<[](cSubMeshEntity* self, int a0, bool a1) -> void { self->SetRenderFlagBit(a0, a1); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Adapter<[](cSubMeshEntity* self, int a0) -> bool { return self->GetRenderFlagBit(a0); }>("bool GetRenderFlagBit(int alFlagBit)");
  binding.Adapter<[](cSubMeshEntity* self) -> int { return self->GetRenderFlags(); }>("int GetRenderFlags() const");
  binding.Method<&cSubMeshEntity::IsStatic>("bool IsStatic()");
  binding.Method<&cSubMeshEntity::IsVisible>("bool IsVisible()");
  binding.Method<&cSubMeshEntity::SetVisible>("void SetVisible(bool abVisible)");
  binding.Method<&cSubMeshEntity::GetVisibleVar>("bool GetVisibleVar()");
  binding.Method<&cSubMeshEntity::SetCoverageAmount>("void SetCoverageAmount(float afX)");
  binding.Method<&cSubMeshEntity::GetCoverageAmount>("float GetCoverageAmount() const");
  binding.Method<&cSubMeshEntity::GetMatrixUpdateCount>("int GetMatrixUpdateCount()");
  binding.Method<&cSubMeshEntity::GetRenderFrameCount>("int GetRenderFrameCount() const");
  binding.Method<&cSubMeshEntity::SetRenderFrameCount>("void SetRenderFrameCount(int alCount)");
  binding.Method<&cSubMeshEntity::SetLocalNode>("void SetLocalNode(cNode3D @apNode)");
  binding.Method<&cSubMeshEntity::GetLocalNode>("cNode3D@ GetLocalNode()");
  binding.Method<&cSubMeshEntity::GetCustomMaterial>("cMaterial@ GetCustomMaterial()");
}

void cViewport::Reflect(ReflectContext& context) {
  auto binding = context.Class<cViewport>("cViewport");
  binding.Method<&cViewport::SetActive>("void SetActive(bool abX)");
  binding.Method<&cViewport::SetVisible>("void SetVisible(bool abX)");
  binding.Method<&cViewport::IsActive>("bool IsActive()");
  binding.Method<&cViewport::IsVisible>("bool IsVisible()");
  binding.Method<&cViewport::SetIsListener>("void SetIsListener(bool abX)");
  binding.Method<&cViewport::IsListener>("bool IsListener()");
  binding.Method<&cViewport::SetCamera>("void SetCamera(cCamera @apCamera)");
  binding.Method<&cViewport::GetCamera>("cCamera@ GetCamera()");
  binding.Method<&cViewport::GetWorld>("cWorld@ GetWorld()");
  binding.Method<&cViewport::SetRenderer>("void SetRenderer(iRenderer @apRenderer)");
  binding.Method<&cViewport::GetRenderer>("iRenderer@ GetRenderer()");
  binding.Method<&cViewport::GetRenderSettings>("cRenderSettings@ GetRenderSettings()");
  binding.Method<&cViewport::SetPostEffectComposite>("void SetPostEffectComposite(cPostEffectComposite @apPostEffectComposite)");
  binding.Method<&cViewport::AddGuiSet>("void AddGuiSet(cGuiSet @apSet)");
  binding.Method<&cViewport::RemoveGuiSet>("void RemoveGuiSet(cGuiSet @apSet)");
}

void cEnvironmentParticles::Reflect(ReflectContext& context) {
  auto binding = context.Class<cEnvironmentParticles>("cEnvironmentParticles");
  binding.Adapter<[](cEnvironmentParticles* self) -> const std::string& { return self->GetName(); }>("const tString& GetName()");
  binding.Adapter<[](cEnvironmentParticles* self, bool visible) { self->SetVisible(visible); return self->IsVisible(); }>("bool SetVisible(bool abX)");
  binding.Method<&cEnvironmentParticles::GetColor>("cColor GetColor()");
  binding.Method<&cEnvironmentParticles::GetGravityVelocity>("cVector3f GetGravityVelocity()");
  binding.Method<&cEnvironmentParticles::GetRotateVelocity>("cVector3f GetRotateVelocity()");
  binding.Method<&cEnvironmentParticles::GetWindVelocity>("cVector3f GetWindVelocity()");
  binding.Method<&cEnvironmentParticles::GetBrightness>("float GetBrightness()");
  binding.Method<&cEnvironmentParticles::GetIterationNum>("float GetIterationNum()");
  binding.Method<&cEnvironmentParticles::GetIterationNumInt>("int GetIterationNumInt()");
  binding.Method<&cEnvironmentParticles::SetBoxDistance>("void SetBoxDistance(float afDistance)");
  binding.Method<&cEnvironmentParticles::SetBrightness>("void SetBrightness(float afX)");
  binding.Method<&cEnvironmentParticles::SetColor>("void SetColor(const cColor&in aCol)");
  binding.Method<&cEnvironmentParticles::SetFadeInEnd>("void SetFadeInEnd(float afX)");
  binding.Method<&cEnvironmentParticles::SetFadeInStart>("void SetFadeInStart(float afX)");
  binding.Method<&cEnvironmentParticles::SetFadeOutEnd>("void SetFadeOutEnd(float afX)");
  binding.Method<&cEnvironmentParticles::SetFadeOutStart>("void SetFadeOutStart(float afX)");
  binding.Method<&cEnvironmentParticles::SetGravityVelocity>("void SetGravityVelocity(const cVector3f&in avVel)");
  binding.Method<&cEnvironmentParticles::SetIterationNum>("void SetIterationNum(float afNum)");
  binding.Method<&cEnvironmentParticles::SetRotateVelocity>("void SetRotateVelocity(const cVector3f&in avVel)");
  binding.Method<&cEnvironmentParticles::SetSpotLight>("void SetSpotLight(cLightSpot@ apSpotLight, float afMul)");
  binding.Method<&cEnvironmentParticles::SetWindVelocity>("void SetWindVelocity(const cVector3f&in avVel)");
}

void cWorld::Reflect(ReflectContext& context) {
  auto binding = context.Class<cWorld>("cWorld");
  binding.Method<&cWorld::Update>("void Update(float afTimeStep)");
  binding.Method<&cWorld::SetActive>("void SetActive(bool abX)");
  binding.Method<&cWorld::IsActive>("bool IsActive() const");
  binding.Method<&cWorld::GetName>("tString GetName()");
  binding.Method<&cWorld::Compile>("void Compile(bool abCalcPhysicsWorldSize)");
  binding.Method<&cWorld::SetPhysicsWorld>("void SetPhysicsWorld(iPhysicsWorld@ apWorld, bool abAutoDelete)");
  binding.Method<&cWorld::GetPhysicsWorld>("iPhysicsWorld@ GetPhysicsWorld()");
  binding.Method<&cWorld::SetSkyBoxActive>("void SetSkyBoxActive(bool abX)");
  binding.Method<&cWorld::SetSkyBoxColor>("void SetSkyBoxColor(const cColor&in aColor)");
  binding.Method<&cWorld::GetSkyBoxActive>("bool GetSkyBoxActive()");
  binding.Method<&cWorld::SetFogUnderwater>("void SetFogUnderwater(bool abX)");
  binding.Method<&cWorld::GetFogUnderwater>("bool GetFogUnderwater()");
  binding.Method<&cWorld::SetFogUseSkybox>("void SetFogUseSkybox(bool abX)");
  binding.Method<&cWorld::GetFogUseSkybox>("bool GetFogUseSkybox()");
  binding.Method<&cWorld::SetFogApplyAfterFogAreas>("void SetFogApplyAfterFogAreas(bool abX)");
  binding.Method<&cWorld::GetFogApplyAfterFogAreas>("bool GetFogApplyAfterFogAreas()");
  binding.Method<&cWorld::SetFogBrightness>("void SetFogBrightness(float afX)");
  binding.Method<&cWorld::GetFogBrightness>("float GetFogBrightness()");
  binding.Method<&cWorld::SetSecondaryFogActive>("void SetSecondaryFogActive(bool abX)");
  binding.Method<&cWorld::GetSecondaryFogActive>("bool GetSecondaryFogActive()");
  binding.Method<&cWorld::SetSecondaryFogStart>("void SetSecondaryFogStart(float afX)");
  binding.Method<&cWorld::GetSecondaryFogStart>("float GetSecondaryFogStart()");
  binding.Method<&cWorld::SetSecondaryFogEnd>("void SetSecondaryFogEnd(float afX)");
  binding.Method<&cWorld::GetSecondaryFogEnd>("float GetSecondaryFogEnd()");
  binding.Method<&cWorld::SetSecondaryFogFalloffExp>("void SetSecondaryFogFalloffExp(float afX)");
  binding.Method<&cWorld::GetSecondaryFogFalloffExp>("float GetSecondaryFogFalloffExp()");
  binding.Method<&cWorld::SetSecondaryFogColor>("void SetSecondaryFogColor(const cColor&in aCol)");
  binding.Method<&cWorld::GetSecondaryFogColor>("const cColor& GetSecondaryFogColor()");
  binding.Method<&cWorld::SetSecondaryFogBrightness>("void SetSecondaryFogBrightness(float afX)");
  binding.Method<&cWorld::GetSecondaryFogBrightness>("float GetSecondaryFogBrightness()");
  binding.Method<&cWorld::SetFogActive>("void SetFogActive(bool abX)");
  binding.Method<&cWorld::SetFogStart>("void SetFogStart(float afX)");
  binding.Method<&cWorld::SetFogEnd>("void SetFogEnd(float afX)");
  binding.Method<&cWorld::SetFogFalloffExp>("void SetFogFalloffExp(float afX)");
  binding.Method<&cWorld::SetFogColor>("void SetFogColor(const cColor&in aCol)");
  binding.Method<&cWorld::SetFogCulling>("void SetFogCulling(bool abX)");
  binding.Method<&cWorld::GetFogActive>("bool GetFogActive()");
  binding.Method<&cWorld::GetFogStart>("float GetFogStart()");
  binding.Method<&cWorld::GetFogEnd>("float GetFogEnd()");
  binding.Method<&cWorld::GetFogFalloffExp>("float GetFogFalloffExp()");
  binding.Method<&cWorld::GetFogColor>("const cColor& GetFogColor()");
  binding.Method<&cWorld::GetFogCulling>("bool GetFogCulling()");
  binding.Method<&cWorld::CreateMeshEntity>("cMeshEntity@ CreateMeshEntity(const tString &in asName, cMesh@ apMesh, bool abStatic)");
  binding.Method<&cWorld::DestroyMeshEntity>("void DestroyMeshEntity(cMeshEntity@ apMesh)");
  binding.Method<&cWorld::GetDynamicMeshEntity>("cMeshEntity@ GetDynamicMeshEntity(const tString&in asName)");
  binding.Method<&cWorld::DestroyLight>("void DestroyLight(iLight@ apLight)");
  binding.Method<&cWorld::GetLight>("iLight@ GetLight(const tString&in asName)");
  binding.Method<&cWorld::DestroyBillboard>("void DestroyBillboard(cBillboard@ apObject)");
  binding.Method<&cWorld::GetBillboard>("cBillboard@ GetBillboard(const tString&in asName)");
  binding.Method<&cWorld::CreateFogArea>("cFogArea@ CreateFogArea(const tString&in asName, bool abStatic)");
  binding.Method<&cWorld::DestroyFogArea>("void DestroyFogArea(cFogArea@ apFogArea)");
  binding.Method<&cWorld::GetFogArea>("cFogArea@ GetFogArea(const tString&in asName)");
  binding.Method<&cWorld::DestroyParticleSystem>("void DestroyParticleSystem(cParticleSystem@ apPS)");
  binding.Method<&cWorld::GetEnvironmentParticlesActive>("bool GetEnvironmentParticlesActive()");
  binding.Method<&cWorld::GetEnvironmentParticles>("cEnvironmentParticles@ GetEnvironmentParticles(int i)");
  binding.Method<&cWorld::GetEnvironmentParticleNum>("int GetEnvironmentParticleNum()");
  binding.Method<&cWorld::SetEnvironmentParticlesActive>("void SetEnvironmentParticlesActive(bool abX)");
  binding.Method<&cWorld::GetParticleSystem>("cParticleSystem@ GetParticleSystem(const tString&in asName)");
  binding.Method<&cWorld::ParticleSystemExists>("bool ParticleSystemExists(cParticleSystem@ apPS)");
  binding.Method<&cWorld::DestroyAllParticleSystems>("void DestroyAllParticleSystems()");
  binding.Method<&cWorld::CreateBeam>("cBeam@ CreateBeam(const tString&in asName, bool abStatic)");
  binding.Method<&cWorld::DestroyBeam>("void DestroyBeam(cBeam@ apObject)");
  binding.Method<&cWorld::GetBeam>("cBeam@ GetBeam(const tString&in asName)");
  binding.Method<&cWorld::CreateGuiSetEntity>("cGuiSetEntity@ CreateGuiSetEntity(const tString&in asName, cGuiSet @apSet, bool abStatic)");
  binding.Method<&cWorld::DestroyGuiSetEntity>("void DestroyGuiSetEntity(cGuiSetEntity@ apObject)");
  binding.Method<&cWorld::GetGuiSetEntity>("cGuiSetEntity@ GetGuiSetEntity(const tString&in asName)");
  binding.Method<&cWorld::CreateSoundEntity>("cSoundEntity@ CreateSoundEntity(const tString &in asName, const tString &in asSoundDataFile, bool abRemoveWhenOver)");
  binding.Method<&cWorld::DestroySoundEntity>("void DestroySoundEntity(cSoundEntity@ apEntity)");
  binding.Method<&cWorld::GetSoundEntity>("cSoundEntity@ GetSoundEntity(const tString&in asName)");
  binding.Method<&cWorld::DestroyAllSoundEntities>("void DestroyAllSoundEntities()");
  binding.Method<&cWorld::SoundEntityExists>("bool SoundEntityExists(cSoundEntity@ apEntity, int alCreationID)");
  binding.Method<&cWorld::SetDepthOfFieldActive>("void SetDepthOfFieldActive(bool abX)");
  binding.Method<&cWorld::SetDepthOfFieldFocusStart>("void SetDepthOfFieldFocusStart(float afX)");
  binding.Method<&cWorld::SetDepthOfFieldFocusEnd>("void SetDepthOfFieldFocusEnd(float afX)");
  binding.Method<&cWorld::GetDepthOfFieldFocusStart>("float GetDepthOfFieldFocusStart()");
  binding.Method<&cWorld::GetDepthOfFieldFocusEnd>("float GetDepthOfFieldFocusEnd()");
  binding.Method<&cWorld::IsDepthOfFieldActive>("bool IsDepthOfFieldActive()");
  binding.Method<&cWorld::SetDepthOfFieldFalloff>("void SetDepthOfFieldFalloff(float afX)");
  binding.Method<&cWorld::GetDepthOfFieldFalloff>("float GetDepthOfFieldFalloff()");
}

void iEntity3D::Reflect(ReflectContext& context) {
  auto binding = context.Class<iEntity3D>("iEntity3D");
  binding.Method<&iEntity3D::GetUniqueID>("int GetUniqueID()");
  binding.Method<&iEntity3D::UpdateLogic>("void UpdateLogic(float afTimeStep)");
  binding.Adapter<[](iEntity3D* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Method<&iEntity3D::SetName>("void SetName(const tString&in asName)");
  binding.Method<&iEntity3D::HasParent>("bool HasParent()");
  binding.Method<&iEntity3D::IsActive>("bool IsActive() const");
  binding.Method<&iEntity3D::SetActive>("void SetActive(bool abActive)");
  binding.Method<&iEntity3D::GetLocalPosition>("cVector3f GetLocalPosition()");
  binding.Adapter<[](iEntity3D* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Method<&iEntity3D::GetWorldPosition>("cVector3f GetWorldPosition()");
  binding.Adapter<[](iEntity3D* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Method<&iEntity3D::SetPosition>("void SetPosition(const cVector3f&in avPos)");
  binding.Adapter<[](iEntity3D* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Method<&iEntity3D::SetWorldPosition>("void SetWorldPosition(const cVector3f&in avWorldPos)");
  binding.Adapter<[](iEntity3D* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Method<&iEntity3D::GetTransformUpdateCount>("int GetTransformUpdateCount()");
  binding.Method<&iEntity3D::GetBoundingVolume>("cBoundingVolume@ GetBoundingVolume()");
  binding.Method<&iEntity3D::AddChild>("void AddChild(iEntity3D @apEntity)");
  binding.Method<&iEntity3D::RemoveChild>("void RemoveChild(iEntity3D @apEntity)");
  binding.Method<&iEntity3D::IsChild>("bool IsChild(iEntity3D @apEntity)");
  binding.Method<&iEntity3D::GetEntityParent>("iEntity3D@ GetEntityParent()");
}

void iLight::Reflect(ReflectContext& context) {
  auto binding = context.Class<iLight>("iLight");
  binding.Cast<iEntity3D>("iEntity3D");
  BindLightMethods(binding);
  binding.Adapter<[](iLight* self) -> const std::string& { return self->GetName(); }>("const tString& GetName() const");
  binding.Adapter<[](iLight* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetLocalMatrix())); return m; }>("cMatrixf& GetLocalMatrix()");
  binding.Adapter<[](iLight* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetWorldMatrix())); return m; }>("cMatrixf& GetWorldMatrix()");
  binding.Adapter<[](iLight* self, const script::ScriptMatrix& a0) -> void { self->SetMatrix(a0); }>("void SetMatrix(const cMatrixf&in a_mtxTransform)");
  binding.Adapter<[](iLight* self, const script::ScriptMatrix& a0) -> void { self->SetWorldMatrix(a0); }>("void SetWorldMatrix(const cMatrixf&in a_mtxWorldTransform)");
  binding.Adapter<[](iLight* self, int a0, bool a1) -> void { self->SetRenderFlagBit(a0, a1); }>("void SetRenderFlagBit(int alFlagBit, bool abSet)");
  binding.Adapter<[](iLight* self, int a0) -> bool { return self->GetRenderFlagBit(a0); }>("bool GetRenderFlagBit(int alFlagBit)");
  binding.Adapter<[](iLight* self) -> int { return self->GetRenderFlags(); }>("int GetRenderFlags() const");
  binding.Adapter<[](iLight* self, const cColor& a0) -> void { self->SetDiffuseColor(a0); }>("void SetDiffuseColor(const cColor&in aColor)");
  binding.Adapter<[](iLight* self) -> int { return self->GetShadowCastersAffected(); }>("int GetShadowCastersAffected()");
  binding.Adapter<[](iLight* self, int a0) -> void { self->SetShadowCastersAffected(a0); }>("void SetShadowCastersAffected(int alX)");
}

void ReflectScene(ReflectContext& context) {
  cAnimationState::Reflect(context);
  cBeam::Reflect(context);
  cBeamEnd::Reflect(context);
  cBillboard::Reflect(context);
  cCamera::Reflect(context);
  cFogArea::Reflect(context);
  cForceField::Reflect(context);
  cForceFieldIterator::Reflect(context);
  cGuiSetEntity::Reflect(context);
  cLightDirectional::Reflect(context);
  cLightPoint::Reflect(context);
  cLightSpot::Reflect(context);
  cMeshEntity::Reflect(context);
  cNode3D::Reflect(context);
  cParticleSystem::Reflect(context);
  cSoundEntity::Reflect(context);
  cSubMeshEntity::Reflect(context);
  cViewport::Reflect(context);
  cEnvironmentParticles::Reflect(context);
  cWorld::Reflect(context);
  iEntity3D::Reflect(context);
  iLight::Reflect(context);
}

} // namespace hpl
