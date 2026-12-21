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

#include "resources/MeshManager.h"
#include "system/String.h"
#include "system/System.h"
#include "resources/Resources.h"
#include "graphics/Mesh.h"
#include "system/LowLevelSystem.h"
#include "resources/MeshLoaderHandler.h"
#include "resources/FileSearcher.h"
#include "graphics/SubMesh.h"
#include "graphics/VertexBuffer.h"


namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cMeshManager::cMeshManager(cGraphics* apGraphic,cResources *apResources)
		: iResourceManager(apResources->GetFileSearcher(), apResources->GetLowLevel(),
							apResources->GetLowLevelSystem(), true)
	{
		mpGraphics = apGraphic;
		mpResources = apResources;

		msFastloadMaterial = "";
		mbUseFastloadMaterial = false;
	}

	cMeshManager::~cMeshManager()
	{
		DestroyAll();

		HPL_Info("Resources", " Done with meshes");
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cMesh* cMeshManager::CreateMesh(const tString& asName, tMeshLoadFlag aFlag)
	{
		tWString sPath;
		cMesh* pMesh;
		tString asNewName;

		BeginLoad(asName);

		asNewName = asName;

		//If the file is missing an extension, search for an existing file.
		if(cString::GetFileExt(asNewName) == "")
		{
			bool bFound = false;
			tStringVec *pTypes = mpResources->GetMeshLoaderHandler()->GetSupportedTypes();
			for(size_t i=0; i< pTypes->size(); i++)
			{
				asNewName = cString::SetFileExt(asNewName, (*pTypes)[i]);
				tWString sPath = mpResources->GetFileSearcher()->GetFilePath(asNewName);
				if(sPath != _W(""))
				{
					bFound = true;
					break;
				}
			}

			if(bFound == false){
				HPL_Error("Resources", false, "Couldn't find mesh file '%s' in any supported format!",asName.c_str());
				EndLoad();
				return NULL;
			}
		}

		pMesh = static_cast<cMesh*>(FindLoadedResource(asNewName,sPath));

		// SOMA ships some meshes only as their .msh cache (the .dae source was
		// not distributed). Resolve the .dae name to the .msh location and let
		// the Collada loader take its "source missing, use the cache" path.
		if(pMesh==NULL && sPath==_W("") && cString::ToLowerCase(cString::GetFileExt(asNewName))=="dae")
		{
			tWString sMshPath = mpResources->GetFileSearcher()->GetFilePath(cString::SetFileExt(asNewName, "msh"));
			if(sMshPath != _W(""))
			{
				sPath = cString::SetFileExtW(sMshPath, _W("dae"));
				pMesh = static_cast<cMesh*>(FindLoadedResource(asNewName,sPath));
			}
		}

		if(pMesh==NULL && sPath!=_W(""))
		{
			pMesh = mpResources->GetMeshLoaderHandler()->LoadMesh(sPath,aFlag);
			if(pMesh == NULL)
			{
				EndLoad();
				return NULL;
			}

			AddResource(pMesh);
		}

		if(pMesh)pMesh->AddReference();
		else HPL_Error("Resources", false, "Couldn't load mesh '%s'",asNewName.c_str());
		
		EndLoad();
		return pMesh;
	}

	//-----------------------------------------------------------------------

	cVertexBuffer* cMeshManager::CreateVertexBufferFromMesh(const tString& asName, tVertexElementFlag alVtxToCopy)
	{
		cMesh *pMesh = CreateMesh(asName);
		if(pMesh==NULL) return NULL;

		cVertexBuffer *pVtxBuffer = pMesh->GetSubMesh(0)->GetVertexBuffer()->CreateCopy(eVertexBufferType_Hardware,
																						eVertexBufferUsageType_Static,
																						alVtxToCopy);
		Destroy(pMesh);
		return pVtxBuffer;
	}

	//-----------------------------------------------------------------------

	void cMeshManager::Unload(iResourceBase* apResource)
	{

	}
	//-----------------------------------------------------------------------

	//-----------------------------------------------------------------------

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------


	//-----------------------------------------------------------------------
}
