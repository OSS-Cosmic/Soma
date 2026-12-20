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

#include "scene/Camera.h"

#include "system/LowLevelSystem.h"


#include "math/Math.h"

#include "scene/Entity3D.h"
#include "impl/ReflectContext.h"
#include "impl/ScriptMathTypes.h"


namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cCamera::cCamera()
	{
		mvPosition = cVector3f(0);

		mfFOV = cMath::ToRad(70.0f);
		mfAspect = 4.0f/3.0f;
		mfFarClipPlane = 1000.0f;
		mfNearClipPlane = 0.05f;

		mvViewSize = cVector2f(2 * mfAspect, 2);

		mProjectionType = eProjectionType_Perspective;

		mfExtendedPitch = 0;
		mfExtendedYaw = 0;
		mfPitch = 0;
		mfYaw = 0;
		mfRoll = 0;

		m_mtxMatrixRotation = cMatrixf::Identity;

		mRotateMode = eCameraRotateMode_EulerAngles;
		mMoveMode = eCameraMoveMode_Fly;

		m_mtxView = cMatrixf::Identity;
		m_mtxProjection = cMatrixf::Identity;
		m_mtxMove = cMatrixf::Identity;

		mbViewUpdated = true;
		mbProjectionUpdated = true;
		mbMoveUpdated = true;
		mbFrustumUpdated = true;

		mbInfFarPlane = false;

		mfPitchLimitMin = -kPi2f;
		mfPitchLimitMax = kPi2f;

		mfYawLimitMin =0;
		mfYawLimitMax =0;
		
	}

	//-----------------------------------------------------------------------

	cCamera::~cCamera()
	{
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////
	
	//-----------------------------------------------------------------------

	void cCamera::SetPosition(const cVector3f &avPos)
	{
		mvPosition = avPos;
		mbViewUpdated = true;
		mbFrustumUpdated = true;

		mNode.SetPosition(mvPosition);
	}

	//-----------------------------------------------------------------------

	void cCamera::SetExtendedPitch(float afAngle)
	{
		mfExtendedPitch = afAngle;
	}

	void cCamera::SetExtendedYaw(float afAngle)
	{
		mfExtendedYaw = afAngle;
	}

	cFrustum* cCamera::GetExtendedFrustum()
	{
		if(mfExtendedPitch == 0 && mfExtendedYaw == 0) return GetFrustum();

		cMatrixf view = cMath::MatrixTranslate(mvPosition * -1);
		if(mRotateMode == eCameraRotateMode_Matrix)
			view = cMath::MatrixMul(m_mtxMatrixRotation, view);
		const float yaw = mfExtendedYaw + (mRotateMode == eCameraRotateMode_EulerAngles ? mfYaw : 0);
		const float pitch = mfExtendedPitch + (mRotateMode == eCameraRotateMode_EulerAngles ? mfPitch : 0);
		view = cMath::MatrixMul(cMath::MatrixRotateY(-yaw), view);
		view = cMath::MatrixMul(cMath::MatrixRotateX(-pitch), view);
		if(mRotateMode == eCameraRotateMode_EulerAngles)
			view = cMath::MatrixMul(cMath::MatrixRotateZ(-mfRoll), view);

		const bool infinite = mbInfFarPlane;
		if(infinite) SetInifintiveFarPlane(false);
		if(mProjectionType == eProjectionType_Perspective)
			mExtendedFrustum.SetupPerspectiveProj(GetProjectionMatrix(), view,
				mfFarClipPlane, mfNearClipPlane, mfFOV, mfAspect, mvPosition, false);
		else
			mExtendedFrustum.SetupOrthoProj(GetProjectionMatrix(), view,
				mfFarClipPlane, mfNearClipPlane, mvViewSize, mvPosition, false);
		if(infinite) SetInifintiveFarPlane(true);
		return &mExtendedFrustum;
	}

	void cCamera::SetPitch(float afAngle)
	{ 
		mfPitch = afAngle;
		
		if(mfPitchLimitMin!=0 || mfPitchLimitMax!=0)
		{
			if(mfPitch> mfPitchLimitMax) mfPitch = mfPitchLimitMax;
			if(mfPitch< mfPitchLimitMin) mfPitch = mfPitchLimitMin;
		}

		mbViewUpdated = true; mbMoveUpdated = true;
		mbFrustumUpdated = true;
	}
	void cCamera::SetYaw(float afAngle)
	{ 
		mfYaw = afAngle;

		if(mfYawLimitMin!=0 || mfYawLimitMax!=0)
		{
			if(mfYaw> mfYawLimitMax) mfYaw = mfYawLimitMax;
			if(mfYaw< mfYawLimitMin) mfYaw = mfYawLimitMin;
		}
		
		mbViewUpdated = true; mbMoveUpdated = true;
		mbFrustumUpdated = true;
	}
	void cCamera::SetRoll(float afAngle)
	{ 
		mfRoll = afAngle;
		mbViewUpdated = true; mbMoveUpdated = true;
		mbFrustumUpdated = true;
	}
	
	//-----------------------------------------------------------------------

	void cCamera::AddPitch(float afAngle)
	{
		mfPitch += afAngle;
		
		SetPitch(mfPitch);
}	
	void cCamera::AddYaw(float afAngle)
	{ 
		mfYaw += afAngle;
		
		SetYaw(mfYaw);
	}
	void cCamera::AddRoll(float afAngle)
	{ 
		mfRoll += afAngle;
		mbViewUpdated = true; mbMoveUpdated = true;
		mbFrustumUpdated = true;
	}

	//-----------------------------------------------------------------------

	void cCamera::MoveForward(float afDist)
	{
		UpdateMoveMatrix();
		
		mvPosition += m_mtxMove.GetForward()*-afDist;

		mbViewUpdated = true;
		mbFrustumUpdated = true;

		mNode.SetPosition(mvPosition);
	}
	
	//-----------------------------------------------------------------------

	void cCamera::MoveRight(float afDist)
	{
		UpdateMoveMatrix();

		mvPosition += m_mtxMove.GetRight()*afDist;
		
		mbViewUpdated = true;
		mbFrustumUpdated = true;

		mNode.SetPosition(mvPosition);
	}
	
	//-----------------------------------------------------------------------

	void cCamera::MoveUp(float afDist)
	{
		UpdateMoveMatrix();

		mvPosition += m_mtxMove.GetUp()*afDist;

		mbViewUpdated = true;
		mbFrustumUpdated = true;

		mNode.SetPosition(mvPosition);
	}

	//-----------------------------------------------------------------------

	void cCamera::SetFOV(float afAngle)
	{
		if(mfFOV==afAngle)
			return;

		mfFOV = afAngle;

		mbProjectionUpdated = true;
		mbFrustumUpdated = true;
	}

	//-----------------------------------------------------------------------

	void cCamera::SetAspect(float afAspect)
	{
		if(mfAspect==afAspect)
			return;
		
		mfAspect = afAspect;

		mbProjectionUpdated = true;
		mbFrustumUpdated = true;
	}

	void cCamera::SetFarClipPlane(float afX)
	{
		if(mfFarClipPlane==afX)
			return;
		
		mfFarClipPlane = afX;

		mbProjectionUpdated = true;
		mbFrustumUpdated = true;
	}

	void cCamera::SetNearClipPlane(float afX)
	{
		if(mfNearClipPlane==afX)
			return;
		
		mfNearClipPlane = afX;

		mbProjectionUpdated = true;
		mbFrustumUpdated = true;
	}

	//-----------------------------------------------------------------------

	void cCamera::SetProjectionType(eProjectionType aType)
	{
		if(mProjectionType == aType) return;

		mProjectionType = aType;

		mbProjectionUpdated = true;
		mbFrustumUpdated = true;
	}
	
	void cCamera::SetOrthoViewSize(const cVector2f &avSize)
	{
		mvViewSize = avSize;

		if(mProjectionType == eProjectionType_Orthographic)
		{
			mbProjectionUpdated = true;
			mbFrustumUpdated = true;
		}
	}
	
	//-----------------------------------------------------------------------

	void cCamera::SetRotateMode(eCameraRotateMode aMode)
	{
		mRotateMode = aMode;
		mbViewUpdated = true; mbMoveUpdated = true;
		mbFrustumUpdated = true;
	}	
	
	//-----------------------------------------------------------------------

	void cCamera::SetMoveMode(eCameraMoveMode aMode)
	{
		mMoveMode = aMode;
		mbMoveUpdated = true;
	}

	//-----------------------------------------------------------------------

	void cCamera::ResetRotation()
	{
		mbViewUpdated = false;
		mbMoveUpdated = false;
		mbFrustumUpdated = true;
		m_mtxMove = cMatrixf::Identity;
		m_mtxView = cMatrixf::Identity;

		mfRoll =0;
		mfYaw =0;
		mfPitch =0;
		mfExtendedPitch = 0;
		mfExtendedYaw = 0;
	}

	//-----------------------------------------------------------------------

	cFrustum* cCamera::GetFrustum()
	{
		if(mbFrustumUpdated)
		{
			//If the far plane is infinite, still have to use a number on far plane
			//to calculate the near plane in the frustm.
			bool bWasInf=false;
			if(mbInfFarPlane){
				SetInifintiveFarPlane(false);
				bWasInf=true;
			}
			//////////////////////////////////////////////
			// Perspective projection
			if(mProjectionType == eProjectionType_Perspective)
			{
				mFrustum.SetupPerspectiveProj(	GetProjectionMatrix(),
												GetViewMatrix(),
												GetFarClipPlane(),GetNearClipPlane(),
												GetFOV(),GetAspect(),GetPosition(),mbInfFarPlane);
			}
			//////////////////////////////////////////////
			// Orthographic projection
			else
			{
				mFrustum.SetupOrthoProj(	GetProjectionMatrix(),
											GetViewMatrix(),
											GetFarClipPlane(),GetNearClipPlane(),
											mvViewSize,GetPosition(),mbInfFarPlane);
			}
			
			if(bWasInf){
				SetInifintiveFarPlane(true);
			}

			mbFrustumUpdated = false;
		}

		return &mFrustum;
	}

	//-----------------------------------------------------------------------
	
	const cMatrixf& cCamera::GetViewMatrix()
	{
		if(mbViewUpdated)
		{
			m_mtxView=  cMatrixf::Identity;

			if(mRotateMode == eCameraRotateMode_EulerAngles)
			{
				m_mtxView = cMath::MatrixMul(cMath::MatrixTranslate(mvPosition *-1), m_mtxView);
				m_mtxView = cMath::MatrixMul(cMath::MatrixRotateY(-mfYaw), m_mtxView);
				m_mtxView = cMath::MatrixMul(cMath::MatrixRotateX(-mfPitch), m_mtxView);
				m_mtxView = cMath::MatrixMul(cMath::MatrixRotateZ(-mfRoll), m_mtxView);
			}
			else if(mRotateMode == eCameraRotateMode_Matrix)
			{
				m_mtxView = cMath::MatrixMul(m_mtxMatrixRotation, cMath::MatrixTranslate(mvPosition*-1));
			}

			mbViewUpdated = false;
		}
		return m_mtxView;
	}
	
	//-----------------------------------------------------------------------

	const cMatrixf& cCamera::GetProjectionMatrix()
	{
		if(mbProjectionUpdated)
		{
			//////////////////////////////////////////////
			// Perspective projection
			if(mProjectionType == eProjectionType_Perspective)
			{
				m_mtxProjection = cMath::MatrixPerspectiveProjection(mfNearClipPlane, mfFarClipPlane, mfFOV, mfAspect, mbInfFarPlane);
			}
			//////////////////////////////////////////////
			// Orthographic projection
			else
			{
				m_mtxProjection = cMath::MatrixOrthographicProjection(mfNearClipPlane, mfFarClipPlane, mvViewSize);
			}

			mbProjectionUpdated = false;
		}
		
		return m_mtxProjection;
	}
	
	//-----------------------------------------------------------------------

	const cMatrixf& cCamera::GetMoveMatrix()
	{
		UpdateMoveMatrix();

		return m_mtxMove;
	}


	//-----------------------------------------------------------------------

	cVector3f cCamera::GetEyePosition()
	{
		return mvPosition;
	}

	//-----------------------------------------------------------------------

	void cCamera::UnProject(cVector3f *apPosition, cVector3f *apDirection, const cVector2f& avScreenPos, const cVector2f& avVirtualScreenSize)
	{
		UnProjectHelper(apPosition, apDirection, avScreenPos, avVirtualScreenSize, 
						GetViewMatrix().GetRotation(),
						GetPosition(), GetForward(), GetUp(), GetRight());
	}

	void cCamera::UnProjectHelper(cVector3f *apPosition, cVector3f *apDirection, const cVector2f& avScreenPos, const cVector2f& avVirtualScreenSize,
								  const cMatrixf& amtxCameraRotation,
								  const cVector3f& avCameraPos, const cVector3f& avCameraFwd, const cVector3f& avCameraUp, const cVector3f& avCameraRgt)
	{
		cVector2f vNormalizedScreen((avScreenPos.x / avVirtualScreenSize.x) - 0.5f,
									0.5f - (avScreenPos.y / avVirtualScreenSize.y));
		
		//////////////////////////////////////////////
		// Perspective projection
		if(mProjectionType == eProjectionType_Perspective)
		{
			float afNormalizedSlope = tan(mfFOV*0.5f);

			cVector2f avViewportToWorld;
			avViewportToWorld.y = afNormalizedSlope * mfNearClipPlane * 2.0f;
			avViewportToWorld.x = avViewportToWorld.y * mfAspect;
	        
			cVector3f vDir(	vNormalizedScreen.x * avViewportToWorld.x,
							vNormalizedScreen.y * avViewportToWorld.y,
							-mfNearClipPlane);

			cMatrixf mtxRot = cMath::MatrixInverse(amtxCameraRotation);

			vDir = cMath::MatrixMul(mtxRot,vDir);
			vDir.Normalize();

			if(apDirection) *apDirection = vDir;
			if(apPosition) *apPosition = avCameraPos;
		}
		//////////////////////////////////////////////
		// Orthographic projection
		else if(mProjectionType == eProjectionType_Orthographic)
		{
			cVector3f vPos = avCameraPos;
			cVector3f vForward = avCameraFwd;
			cVector3f vUp =		avCameraUp;
			cVector3f vRight = avCameraRgt;
            
			//Near plane position
			vPos += vForward * mfNearClipPlane;

			//Get position on near plane
			vPos += vRight * vNormalizedScreen.x * mvViewSize.x;
			vPos += vUp * vNormalizedScreen.y * mvViewSize.y;

			if(apDirection) *apDirection = vForward;
			if(apPosition) *apPosition = vPos;
		}
	}

	//-----------------------------------------------------------------------

	void cCamera::AttachEntity(iEntity3D *apEntity)
	{
		mNode.AddEntity(apEntity);
	}

	void cCamera::RemoveEntity(iEntity3D *apEntity)
	{
		mNode.RemoveEntity(apEntity);
	}

	void cCamera::ClearAttachedEntities()
	{
		mNode.ClearEntities();
	}

	//-----------------------------------------------------------------------

	void cCamera::SetForward(const cVector3f& avX)
	{
		m_mtxMatrixRotation.SetForward(avX);

		mbViewUpdated = true;
		mbFrustumUpdated = true;
	}
	void cCamera::SetRight(const cVector3f& avX)
	{
		m_mtxMatrixRotation.SetRight(avX);

		mbViewUpdated = true;
		mbFrustumUpdated = true;
	}
	void cCamera::SetUp(const cVector3f& avX)
	{
		m_mtxMatrixRotation.SetUp(avX);

		mbViewUpdated = true;
		mbFrustumUpdated = true;
	}

	void cCamera::SetRotationMatrix(const cMatrixf& a_mtxRot)
	{
		m_mtxMatrixRotation = a_mtxRot;

		mbViewUpdated = true;
		mbFrustumUpdated = true;
	}

	//-----------------------------------------------------------------------

	
	cVector3f cCamera::GetForward()
	{
		return GetViewMatrix().GetForward()*-1.0f;
	}
	cVector3f cCamera::GetRight()
	{
		return GetViewMatrix().GetRight();
	}
	cVector3f cCamera::GetUp()
	{
		return GetViewMatrix().GetUp();
	}

	//-----------------------------------------------------------------------
	
	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	void cCamera::UpdateMoveMatrix()
	{
		if(mbMoveUpdated)
		{
			if(mRotateMode == eCameraRotateMode_EulerAngles)
			{
				m_mtxMove = cMath::MatrixRotateY(-mfYaw);
				if(mMoveMode==eCameraMoveMode_Fly)
				{
					m_mtxMove = cMath::MatrixMul(cMath::MatrixRotateX(-mfPitch),m_mtxMove);
				}
			}

			mbMoveUpdated = false;
		}
	}

	//-----------------------------------------------------------------------

}

//-----------------------------------------------------------------------
// Script reflection

namespace hpl {

void cCamera::Reflect(ReflectContext& context) {
  auto binding = context.Class<cCamera>("cCamera");
  // HPL3 cCamera::GetMatrix is the camera's world transform (inverse view).
  binding.Adapter<[](cCamera* c) { return script::ScriptMatrix(cMath::MatrixInverse(c->GetViewMatrix())); }>("cMatrixf GetMatrix()");
  binding.Adapter<[](cCamera* c) { return script::ScriptMatrix(c->GetRotationMatrix()); }>("cMatrixf GetRotationMatrix()");
  binding.Adapter<[](cCamera*, const cVector3f&) {}>("void SetVelocity(const cVector3f&in avVel)"); // motion blur input; unused
  binding.Adapter<[](cCamera* c, int m) { c->SetRotateMode((eCameraRotateMode)m); }>("void SetRotateMode(eCameraRotateMode aMode)");
  binding.Adapter<[](cCamera* c) { return (int)c->GetRotateMode(); }>("eCameraRotateMode GetRotateMode()");
  binding.Adapter<[](cCamera* c, const script::ScriptMatrix& m) { c->SetRotationMatrix(cMatrixf(m)); }>("void SetRotationMatrix(const cMatrixf&in a_mtxRot)");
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
  binding.Adapter<[](cCamera* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetViewMatrix())); return m; }>("const cMatrixf& GetViewMatrix()");
  binding.Adapter<[](cCamera* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetProjectionMatrix())); return m; }>("const cMatrixf& GetProjectionMatrix()");
  binding.Adapter<[](cCamera* self) -> script::ScriptMatrix& { thread_local script::ScriptMatrix m; m = script::ScriptMatrix(static_cast<const cMatrixf&>(self->GetMoveMatrix())); return m; }>("const cMatrixf& GetMoveMatrix()");
}

} // namespace hpl
