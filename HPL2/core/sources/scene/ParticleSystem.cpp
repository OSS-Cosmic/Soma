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

#include "scene/ParticleSystem.h"
#include "system/Trace.h"

#include <tinyxml2.h>

#include "system/String.h"

#include "scene/ParticleEmitter_UserData.h"

#include "resources/Resources.h"
#include "resources/LowLevelResources.h"
#include "resources/XmlHelper.h"
#include "resources/ParticleManager.h"

#include "engine/Engine.h"

#include "scene/Scene.h"
#include "scene/World.h"
#include "scene/Light.h"
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CREATOR
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cParticleSystemData::cParticleSystemData(const tString &asName,
												cResources* apResources,cGraphics *apGraphics)
												: iResourceBase(asName, _W(""),0)
	{
		mpResources = apResources;
		mpGraphics = apGraphics;
	}
	
	//-----------------------------------------------------------------------

	cParticleSystemData::~cParticleSystemData()
	{
		STLDeleteAll(mvEmitterData);
	}

	//-----------------------------------------------------------------------

	void cParticleSystemData::AddEmitterData(iParticleEmitterData *apData)
	{
		mvEmitterData.push_back(apData);
	}

	//-----------------------------------------------------------------------

	cParticleSystem* cParticleSystemData::Create(tString asName, cVector3f avSize)
	{
		if(mvEmitterData.empty())
		{
			HPL_Warning("Scene", false, "Particle system '%s' has no emitters.",msName.c_str());
			return NULL;
		}

		cParticleSystem *pPS = hplNew( cParticleSystem, (asName,this,mpResources,mpGraphics) );
		
		for(size_t i=0; i<mvEmitterData.size(); ++i)
		{
			///////////////////////////
			// Create and add
			iParticleEmitter *pPE = static_cast<iParticleEmitter*>(mvEmitterData[i]->Create(asName, avSize));
			pPS->AddEmitter(pPE);
			pPE->SetSystem(pPS);
		}

		return pPS;
	}

	//-----------------------------------------------------------------------

	bool cParticleSystemData::LoadFromFile(const tWString &asFile)
	{
		SetFullPath(asFile);

		tinyxml2::XMLDocument xmlDoc;
		if(hpl::LoadXmlFile(xmlDoc, asFile)==false || xmlDoc.RootElement()==NULL)
		{
			return false;
		}

		bool bRet = LoadFromElement(xmlDoc.RootElement());

		return bRet;
	}

	//-----------------------------------------------------------------------

	bool cParticleSystemData::LoadFromElement(tinyxml2::XMLElement* apElement)
	{
		if(tString(apElement->Value())!="ParticleSystem")
			return false;

		// Files without a Version are the original (100) format.
		const int lVersion = apElement->IntAttribute("Version", 100);

		for(tinyxml2::XMLElement* pElem = apElement->FirstChildElement(); pElem != NULL; pElem = pElem->NextSiblingElement())
		{
			if(tString(pElem->Value())!="ParticleEmitter")
				continue;

			cParticleEmitterData_UserData *pPE = hplNew( cParticleEmitterData_UserData,("",	mpResources,mpGraphics) );
			pPE->LoadFromElement(pElem, lVersion);

			mvEmitterData.push_back(pPE);
		}

		return (mvEmitterData.empty()==false);
	}

	//-----------------------------------------------------------------------

	bool cParticleSystemData::HasRespawningEmitters() const
	{
		for(iParticleEmitterData *pData : mvEmitterData)
		{
			cParticleEmitterData_UserData *pUserData = dynamic_cast<cParticleEmitterData_UserData*>(pData);
			if(pUserData && pUserData->IsRespawning()) return true;
		}
		return false;
	}

	//-----------------------------------------------------------------------


	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cParticleSystem::cParticleSystem(const tString asName, 
										cParticleSystemData *apData,
										cResources *apResources, cGraphics *apGraphics)
		: iEntity3D(asName)
	{
		mpResources = apResources;
		mpGraphics = apGraphics;
		mpParticleManager = NULL;
		mpData = apData;

		mbRemoveWhenDead = true;

		mbIsVisible = true;

		mbFirstUpdate = true;

		mColor = cColor(1,1);
		mbFadeAtDistance = false;
		mfMinFadeDistanceStart = 2;
		mfMinFadeDistanceEnd = 1;
		mfMaxFadeDistanceStart = 100;
		mfMaxFadeDistanceEnd = 110;

		mfFlickerMultiplier = 1.0f;
		mfBrightness = 1.0f;
	}

	//-----------------------------------------------------------------------

	cParticleSystem::~cParticleSystem()
	{
		if(mpConnectedLight) mpConnectedLight->RemoveParticleSystem(this);
		for(size_t i=0; i< mvEmitters.size(); ++i)
		{
			hplDelete(mvEmitters[i]);
		}
		if(mpParticleManager) mpParticleManager->Destroy(mpData);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////
	
	//-----------------------------------------------------------------------

	void cParticleSystem::SetVisible(bool abVisible)
	{
		if(mbIsVisible == abVisible) return;

		mbIsVisible = abVisible;
		
		for(size_t i=0; i< mvEmitters.size(); ++i)
		{
			mvEmitters[i]->SetVisible(mbIsVisible);
		}
		
	}
	
	//-----------------------------------------------------------------------

	bool cParticleSystem::IsDead()
	{
		size_t lCount =0;

		for(size_t i=0; i< mvEmitters.size(); ++i)
		{
			iParticleEmitter *pPE = mvEmitters[i];

			if(pPE->IsDead()) lCount++;
		}

		if(lCount == mvEmitters.size()) return true;

		return false;
	}

	bool cParticleSystem::IsDying()
	{
		size_t lCount =0;

		for(size_t i=0; i< mvEmitters.size(); ++i)
		{
			iParticleEmitter *pPE = mvEmitters[i];

			if(pPE->IsDying()) lCount++;
		}

		if(lCount == mvEmitters.size()) return true;

		return false;
	}

	//-----------------------------------------------------------------------

	void cParticleSystem::Kill()
	{
		//SetIsSaved(false);
		for(size_t i=0; i< mvEmitters.size(); ++i)
		{
			iParticleEmitter *pPE = mvEmitters[i];

			pPE->Kill();
		}
	}
	
	//-----------------------------------------------------------------------

	void cParticleSystem::KillInstantly()
	{
		//SetIsSaved(false);
		for(size_t i=0; i< mvEmitters.size(); ++i)
		{
			iParticleEmitter *pPE = mvEmitters[i];

			pPE->KillInstantly();
		}
	}

	//-----------------------------------------------------------------------
	
	void cParticleSystem::UpdateLogic(float afTimeStep)
	{
		if(IsActive()==false) return;

		for(size_t i=0; i< mvEmitters.size(); ++i)
		{
			iParticleEmitter *pPE = mvEmitters[i];

			//////////////////////////
			//Warm Up
			if(mbFirstUpdate)
			{
				iParticleEmitterData *pData =  mpData->GetEmitterData((int)i);
				
				if(pData->GetWarmUpTime() >0)
				{
					float fTime = pData->GetWarmUpTime();
					float fStepSize = 1.0f /pData->GetWarmUpStepsPerSec();

					pPE->SetWarmingUp(true);
					while(fTime >0)
					{
						pPE->UpdateLogic(fStepSize);
						fTime -= fStepSize;
					}
					pPE->SetWarmingUp(false);
				}
			}
			
			//////////////////////////
			//Update
			pPE->UpdateLogic(afTimeStep);
			pPE->SpawnSubParticles();
		}

		//No loner first time!
		mbFirstUpdate = false;
	}

	//-----------------------------------------------------------------------

	void cParticleSystem::AddEmitter(iParticleEmitter* apEmitter)
	{
		mvEmitters.push_back(apEmitter);

		AddChild(apEmitter);
	}
	
	//-----------------------------------------------------------------------

	iParticleEmitter* cParticleSystem::GetEmitter(int alIdx)
	{
		return mvEmitters[alIdx];
	}
	
	//-----------------------------------------------------------------------

	int cParticleSystem::GetEmitterNum()
	{
		return (int)mvEmitters.size();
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

void cParticleSystem::Reflect(IReflection& context) {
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

} // namespace hpl
