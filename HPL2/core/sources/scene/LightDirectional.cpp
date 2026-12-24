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

#include "scene/LightDirectional.h"

#include "resources/XmlHelper.h"
#include "math/Math.h"

#include "Constants.h"
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"
#include "scene/LightReflect.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	// The sun's angular radius, ~0.27 degrees.
	static constexpr float kDefaultSunAngularRadius = 0.00465f;

	cLightDirectional::cLightDirectional(tString asName, cResources *apResources) : iLight(asName,apResources)
	{
		mLightType = eLightType_Directional;

		mfAngularRadius = kDefaultSunAngularRadius;

		UpdateBoundingVolume();
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cVector3f cLightDirectional::GetDirection()
	{
		const cMatrixf &world = GetWorldMatrix();
		cVector3f vDir(-world.m[0][2], -world.m[1][2], -world.m[2][2]);
		const float fLength = vDir.Length();
		return fLength > 1e-6f ? vDir / fLength : cVector3f(0, -1, 0);
	}

	//-----------------------------------------------------------------------

	void cLightDirectional::SetDirection(const cVector3f& avDir)
	{
		if(avDir.SqrLength() <= 1e-12f) return;

		// It shines along -Z of its matrix, so -direction is the Z column.
		const cVector3f vZ = cMath::Vector3Normalize(avDir * -1.0f);
		const cVector3f vUpRef = std::fabs(vZ.y) > 0.99f ? cVector3f(1,0,0) : cVector3f(0,1,0);
		const cVector3f vX = cMath::Vector3Normalize(cMath::Vector3Cross(vUpRef, vZ));
		const cVector3f vY = cMath::Vector3Cross(vZ, vX);

		cMatrixf mtx = cMatrixf::Identity;
		mtx.m[0][0] = vX.x; mtx.m[0][1] = vY.x; mtx.m[0][2] = vZ.x;
		mtx.m[1][0] = vX.y; mtx.m[1][1] = vY.y; mtx.m[1][2] = vZ.y;
		mtx.m[2][0] = vX.z; mtx.m[2][1] = vY.z; mtx.m[2][2] = vZ.z;
		mtx.SetTranslation(GetWorldPosition());
		SetMatrix(mtx);
	}

	//-----------------------------------------------------------------------

	float cLightDirectional::GetReach()
	{
		return kDirectionalLightReach;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cLightDirectional::ExtraXMLProperties(tinyxml2::XMLElement *apMainElem)
	{
		mfAngularRadius = GetAttributeFloat(apMainElem, "AngularRadius", mfAngularRadius);
		mfGoboSize = GetAttributeFloat(apMainElem, "GoboSize", mfGoboSize);
	}

	//-----------------------------------------------------------------------

	void cLightDirectional::UpdateBoundingVolume()
	{
		// It lights everything, so its cull volume has to contain the map. The
		// reach constant is the same one the shadow rays use.
		mBoundingVolume.SetSize(kDirectionalLightReach*2.0f);
		mBoundingVolume.SetPosition(GetWorldPosition());
	}

	//-----------------------------------------------------------------------

}

//-----------------------------------------------------------------------
// Script reflection

namespace hpl {

void cLightDirectional::Reflect(IReflection& context) {
  auto binding = context.Class<cLightDirectional>("cLightDirectional");
  binding.Adapter<[](cLightDirectional* p) { return script::tID::FromAddress(p); }>("tID GetID()");
  binding.Cast<iEntity3D>("iEntity3D");
  binding.Cast<iLight>("iLight");
  BindLightMethods(binding);
  binding.Adapter<[](cLightDirectional* self) -> const cVector3f& { thread_local cVector3f v; v = self->GetDirection(); return v; }>("const cVector3f& GetDirection()");
  binding.Method<&cLightDirectional::SetDirection>("void SetDirection(const cVector3f&in avDir)");
  binding.Method<&cLightDirectional::GetAmbientColorSky>("const cColor& GetAmbientColorSky()");
  binding.Method<&cLightDirectional::SetAmbientColorSky>("void SetAmbientColorSky(const cColor &in aColor)");
  binding.Method<&cLightDirectional::GetAmbientColorGround>("const cColor& GetAmbientColorGround()");
  binding.Method<&cLightDirectional::SetAmbientColorGround>("void SetAmbientColorGround(const cColor &in aColor)");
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

} // namespace hpl
