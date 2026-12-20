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

#include "scene/GuiSetEntity.h"

#include "gui/Gui.h"
#include "gui/GuiSet.h"
#include "impl/ReflectContext.h"
#include "impl/ScriptMathTypes.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cGuiSetEntity::cGuiSetEntity(const tString asName,cGuiSet *apSet) :
								iRenderable(asName)
	{
		mpGuiSet = apSet;
		
		mBoundingVolume.SetSize(apSet->Get3DSize());
	}

	//-----------------------------------------------------------------------

	cGuiSetEntity::~cGuiSetEntity()
	{
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	void cGuiSetEntity::SetGuiSet(cGuiSet *apSet)
	{
		mpGuiSet = apSet;
		mBoundingVolume.SetSize(apSet->Get3DSize());
	}
	
	//-----------------------------------------------------------------------

	cMatrixf*  cGuiSetEntity::GetModelMatrix(cFrustum *apFrustum)
	{
		m_mtxTemp = GetWorldMatrix();
		return &m_mtxTemp;
	}

	//-----------------------------------------------------------------------

	int cGuiSetEntity::GetMatrixUpdateCount()
	{
		return GetTransformUpdateCount();
	}

	//-----------------------------------------------------------------------


}

//-----------------------------------------------------------------------
// Script reflection

namespace hpl {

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

} // namespace hpl
