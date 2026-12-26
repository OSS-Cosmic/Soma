#pragma once

#include "impl/Reflection.h"

namespace hpl {

// Script methods shared by iLight and the concrete light types.
template<class T>
inline void BindLightMethods(cReflectClass<T> binding) {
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
  binding.template Method<&T::SetGoboAnimStartTime>("void SetGoboAnimStartTime(float afX)");
  binding.template Method<&T::GetGoboAnimStartTime>("float GetGoboAnimStartTime()");
  binding.template Method<&T::SetBrightness>("void SetBrightness(float afX)");
  binding.template Method<&T::GetBrightness>("float GetBrightness()");
}

} // namespace hpl
