/*
 * Copyright © 2009-2020 Frictional Games
 * 
 * This file is part of Amnesia: The Dark Descent.
 * 
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. 

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "scene/FogArea.h"

#include "math/Math.h"

#include "resources/Resources.h"
#include "impl/ReflectContext.h"
#include "impl/ScriptMathTypes.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cFogArea::cFogArea(tString asName, cResources *apResources) : iRenderable(asName)
	{
		mColor = cColor(1,1);
		mvSize = 1;

		mfStart = 0;
		mfEnd = 10;
		mfFalloffExp = 1.0f;

		mbShowBacksideWhenOutside = true;
		mbShowBacksideWhenInside = true;

		mbApplyTransformToBV = true;

		mBoundingVolume.SetSize(1);
	}

	//-----------------------------------------------------------------------

	cFogArea::~cFogArea()
	{
	}	

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////
	

	//-----------------------------------------------------------------------

	void cFogArea::SetSize(const cVector3f& avSize)
	{
		mvSize = avSize;

		mBoundingVolume.SetSize(mvSize);
		
		
		SetTransformUpdated();
	}
	
	//-----------------------------------------------------------------------

	cMatrixf* cFogArea::GetModelMatrix(cFrustum* apFrustum)
	{
		m_mtxModelOutput = cMath::MatrixMul(GetWorldMatrix(), cMath::MatrixScale(mvSize));

		return &m_mtxModelOutput;
	}
	//-----------------------------------------------------------------------
	
	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	//-----------------------------------------------------------------------

}

//-----------------------------------------------------------------------
// Script reflection

namespace hpl {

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

} // namespace hpl
