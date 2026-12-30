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

#include "resources/WorldLoaderHplMap.h"

#include "system/String.h"
#include "system/LowLevelSystem.h"
#include "system/Platform.h"

#include "resources/Resources.h"
#include "resources/MeshManager.h"
#include "resources/MaterialManager.h"
#include "resources/TextureManager.h"
#include "resources/LowLevelResources.h"
#include "resources/EngineFileLoading.h"
#include "resources/BinaryBuffer.h"
#include "resources/XmlHelper.h"
#include "resources/EntityLoader_Object.h"
#include "resources/FileSearcher.h"
#include "resources/XmlDelta.h"
#include "resources/HpmMapAdapter.h"
#include "resources/HpmMapFiles.h"
#include "scene/LightParameters.h"

#include <tinyxml2.h>

#include "scene/Scene.h"
#include "scene/World.h"
#include "scene/Undergrowth.h"
#include "scene/MeshEntity.h"
#include "scene/Decal.h"
#include "scene/SubMeshEntity.h"
#include "scene/Light.h"
#include "scene/BillBoard.h"
#include "scene/SoundEntity.h"
#include "scene/ParticleSystem.h"
#include "scene/RenderableContainer_BoxTree.h"

#include "graphics/Graphics.h"
#include "graphics/Bitmap.h"
#include "graphics/Material.h"
#include "graphics/Texture.h"
#include "HostDefinitions.h"
#include "graphics/Image.h"
#include "graphics/Mesh.h"
#include "graphics/SubMesh.h"
#include "graphics/VertexBuffer.h"
#include "graphics/MeshCreator.h"

#include "physics/Physics.h"
#include "physics/PhysicsWorld.h"
#include "physics/CollideShape.h"
#include "physics/PhysicsBody.h"

#include "math/Math.h"

#include <algorithm>
#include <cstring>

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC DATA
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	bool gbLogCacheLoad = false;
	
	static bool gbLog = false;
	static bool gbLogTiming = true;

	// A vertex buffer is usable in the static-mesh combine only if it actually
	// advertises a position stream. CreateCopy() selects elements by the source's
	// flag bits, so a buffer whose position flag is unset (even if a stale
	// position element lingers) yields a copy with no position element and makes
	// GetVertexNum() assert. Mirror the guard already in
	// cVertexBuffer::CreateBoundingVolume().
	static inline bool HasPositionStream(cVertexBuffer *apVtxBuffer)
	{
		return apVtxBuffer && (apVtxBuffer->GetVertexElementFlags() & eVertexElementFlag_Position);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cHplMapShapeBody::cHplMapShapeBody()
	{

	}
	
	cHplMapShapeBody::~cHplMapShapeBody()
	{
		STLDeleteAll(mvColliders);
	}
	
	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	cWorldLoaderHplMap::cWorldLoaderHplMap()
	{
		AddSupportedExtension("hpm");

		mpCurrentWorld = NULL;
		mpCurrentPhysicsWorld = NULL; 
		mlDeltaHash = 0;

		///////////////////////////////////
		// Generate some tables used by map loading
		mpShortNegPosFloatTable = new float[0xFFFF + 2];
		mpByteNegPosFloatTable = new float[257];
		mpBytePosFloatTable = new float[257];

		///////////////////////////////////
		// Short to float conversion
		for(int i=0; i<=0xFFFF; ++i)
		{
			short lX = *((short*)&i);
			float fX = ((float)lX);
            mpShortNegPosFloatTable[i] = fX / 32767.0f;			
		}

		///////////////////////////////////
		// Signed char to float
		for(int i=0; i<=255; ++i)
		{
			char lX = *((char*)&i);
			float fX = ((float)lX);
			mpByteNegPosFloatTable[i] = fX / 127.0f;		
		}

		///////////////////////////////////
		// Unsigned char to float
		for(int i=0; i<=255; ++i)
		{
			float fX = (float)i;
			mpBytePosFloatTable[i] = fX / 255.0f;		
		}
	}
	
	//-----------------------------------------------------------------------

	cWorldLoaderHplMap::~cWorldLoaderHplMap()
	{
		delete[] mpShortNegPosFloatTable;
		delete[] mpByteNegPosFloatTable;
		delete[] mpBytePosFloatTable;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	cWorld* cWorldLoaderHplMap::LoadWorld(const tWString& asFile,tWorldLoadFlag aFlags)
	{
		unsigned long lLoadStartTime = cPlatform::GetApplicationTime();
		mlCurrentFlags = aFlags;

		///////////////////////
		// Load the map: a SOMA split map (X.hpm + X.hpm_<Track>), converted in
		// memory into the map tree the rest of this loader reads.
		tinyxml2::XMLDocument xmlDoc;
		mMapSourceDate = cPlatform::FileModifiedDate(asFile);
		msCurrentMapFile = asFile;
		if(LoadHpmAsHplMap(asFile, xmlDoc)==false)
		{
			return NULL;
		}

		////////////////////////////////////
		// Read map data (name for now). The map root (<Level> for editor-saved
		// maps) wraps the actual data — the legacy iXmlDocument wrapper exposed
		// the root element's children, so "MapData" was found one level down.
		tinyxml2::XMLElement* pXmlMapData =
			xmlDoc.RootElement() ? xmlDoc.RootElement()->FirstChildElement("MapData") : NULL;
		if(pXmlMapData==NULL)
		{
			HPL_Error("Resources", false, "File '%s' has no MapData element!", cString::To8Char(asFile).c_str());
			return NULL;
		}

		////////////////////////////////////
		// Apply any .map_delta overlays to the parsed tree.
		//
		// This happens before anything reads the tree, so every per-object
		// loader below stays delta-unaware. The file on disk
		// is untouched -- only this in-memory document is patched.
		mlDeltaHash = ApplyMapDeltas(asFile, pXmlMapData);

		////////////////////////////////
		// Init general vars
		mbLoadedCache= false;
		mlstStaticMeshBodies.clear();
		mlstStaticMeshEntities.clear();
		mlStaticMeshBodiesCreated = 0;
		mlStaticMeshEntitiesCreated =0;

		// SOMA ships its own (incompatible) X.map_cache next to every .hpm, so
		// our cache uses a separate extension and never reads or overwrites it.
		msCacheFileExt = _W("redux_map_cache");
		if( (mlCurrentFlags & eWorldLoadFlag_FastPhysicsLoad) || (mlCurrentFlags & eWorldLoadFlag_FastStaticLoad) )
		{
			msCacheFileExt += _W("_fastload");
		}

		//////////////////////////////////////////////
		// The cache holds baked combined static meshes and collision data, so a
		// delta that touches static geometry invalidates it. Key the cache on the
		// contents of the delta set: each combination of mods gets its own cache
		// file, and editing a delta changes the hash rather than going stale.
		if(mlDeltaHash!=0)
		{
			char vHashBuf[32];
			snprintf(vHashBuf, sizeof(vHashBuf), "_d%016llx", mlDeltaHash);
			msCacheFileExt += cString::To16Char(vHashBuf);
		}
		
		
		////////////////////////////////
		// Init some timing variables
		unsigned long lStartTime;
		unsigned long lDeltaTime;

		mlSortingTimeTotal =0;
		mlCombineMeshTimeTotal=0;
		mlCombineBodyTimeTotal=0;
		
		
		if(gbLogTiming) HPL_Info("Resources", " -------- Loading map '%s' ---------", cString::To8Char(cString::GetFileNameW(asFile)).c_str());

		///////////////////////
		//Create world and set up physics world with default values
		mpCurrentWorld = mpScene->CreateWorld(cString::To8Char(cString::GetFileNameW(asFile)));
		mpCurrentWorld->SetFilePath(asFile);

		mpCurrentPhysicsWorld = mpPhysics->CreateWorld(true);
        
		//Set up some default values.
		mpCurrentPhysicsWorld->SetAccuracyLevel(ePhysicsAccuracy_Medium);
		mpCurrentPhysicsWorld->SetWorldSize(-300,300);
		mpCurrentPhysicsWorld->SetMaxTimeStep(1.0f / 60.0f);

		mpCurrentWorld->SetPhysicsWorld(mpCurrentPhysicsWorld);

		////////////////////////////////////
		// Try loading cache
		LoadCacheFile(asFile);


		////////////////////////////////////
		// Load fog
		mpCurrentWorld->SetFogActive(GetAttributeBool(pXmlMapData, "FogActive", false));
		mpCurrentWorld->SetFogColor(GetAttributeColor(pXmlMapData, "FogColor", cColor(1,1) ));
		mpCurrentWorld->SetFogFalloffExp(GetAttributeFloat(pXmlMapData, "FogFalloffExp", 1.0f ));
		mpCurrentWorld->SetFogStart(GetAttributeFloat(pXmlMapData, "FogStart", 0.0f ) );
		mpCurrentWorld->SetFogEnd(GetAttributeFloat(pXmlMapData, "FogEnd", 0.0f ) );
		mpCurrentWorld->SetFogCulling(GetAttributeBool(pXmlMapData, "FogCulling", true ) );

		////////////////////////////////////
		// Load skybox
		mpCurrentWorld->SetSkyBoxActive(GetAttributeBool(pXmlMapData, "SkyBoxActive", false) );
		cColor skyColor = GetAttributeColor(pXmlMapData, "SkyBoxColor", cColor(1,1));
		if(auto* global = pXmlMapData->FirstChildElement("GlobalSettings"))
		{
			if(auto* particles = global->FirstChildElement("EnvParticles"))
				mpCurrentWorld->LoadEnvironmentParticles(particles);
			if(auto* fog = global->FirstChildElement("Fog"))
			{
				mpCurrentWorld->SetFogUnderwater(GetAttributeBool(fog, "Underwater", false));
				mpCurrentWorld->SetFogNoise(cEngineFileLoading::LoadFogNoise(fog));
				mpCurrentWorld->SetFogUseSkybox(GetAttributeBool(fog, "UseSkybox", false));
				mpCurrentWorld->SetFogApplyAfterFogAreas(GetAttributeBool(fog, "ApplyAfterFogAreas", false));
				mpCurrentWorld->SetFogBrightness(GetAttributeFloat(fog, "Brightness", 1));
				mpCurrentWorld->SetSecondaryFogActive(GetAttributeBool(fog, "SecondaryActive", false));
				mpCurrentWorld->SetSecondaryFogStart(GetAttributeFloat(fog, "SecondaryFadeStart", 0));
				mpCurrentWorld->SetSecondaryFogEnd(GetAttributeFloat(fog, "SecondaryFadeEnd", 0));
				mpCurrentWorld->SetSecondaryFogFalloffExp(GetAttributeFloat(fog, "SecondaryFalloffExp", 1));
				mpCurrentWorld->SetSecondaryFogColor(GetAttributeColor(fog, "SecondaryColor", cColor(0, 0)));
				mpCurrentWorld->SetSecondaryFogBrightness(GetAttributeFloat(fog, "SecondaryBrightness", 1));
			}
			if(auto* sky = global->FirstChildElement("SkyBox"))
			{
				mpCurrentWorld->SetSkyBoxBrightness(GetAttributeFloat(sky, "Brightness", 1.0f));
			}
		}
		mpCurrentWorld->SetSkyBoxColor(skyColor);
		mpCurrentWorld->SetSkyBoxLightBrightness(GetAttributeFloat(pXmlMapData, "SkyBoxLightBrightness", 0.0f));
		mpCurrentWorld->SetSkyBoxLightColor(GetAttributeColor(pXmlMapData, "SkyBoxLightColor", cColor(1, 1)));

		tString sSkyBoxTexture = GetAttributeString(pXmlMapData, "SkyBoxTexture","");
		if(sSkyBoxTexture!="")
		{
			Image *pSkyBoxImage = mpResources->GetTextureManager()->CreateCubeMapImage(sSkyBoxTexture,false).Release();
			if(pSkyBoxImage) mpCurrentWorld->SetSkyBox(pSkyBoxImage, true);
		}


		//////////////////////////////////////////////
		// Load map contents
		tinyxml2::XMLElement* pXmlContents = pXmlMapData->FirstChildElement("MapContents");
		if(pXmlContents==NULL)
		{
			return NULL;
		}

		////////////////////////////////////
		// SOMA tone mapping: GlobalSettings/PostEffects and exposure areas
		LoadMapToneMapping(pXmlMapData, pXmlContents, mpCurrentWorld);
		ApplyMapSunSize(pXmlMapData, pXmlContents);

		///////////////////////////////////
		// Load File Indices
		LoadFileIndicies(pXmlContents);

		///////////////////////////////////
		// Load Static objects
		if(mbLoadedCache==false)
		{
			lStartTime = cPlatform::GetApplicationTime();
			LoadStaticObjects(pXmlContents);
			lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
			if(gbLogTiming) HPL_Info("Resources", "  Static Objects: %d ms", lDeltaTime);
		}
		
		
		//////////////////////////////
		// Load rest of entities
		if( (mlCurrentFlags & eWorldLoadFlag_NoEntities)==0)
		{
			lStartTime = cPlatform::GetApplicationTime();
			LoadEntities(pXmlContents);
			lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
			if(gbLogTiming) HPL_Info("Resources", "  Entities: %d ms", lDeltaTime);
		}
			
		//////////////////////////////
		// Compile
		lStartTime = cPlatform::GetApplicationTime();
		mpCurrentWorld->Compile(true);
		lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
		if(gbLogTiming) HPL_Info("Resources", "  Compilation: %d ms", lDeltaTime);

		//////////////////////////////
		// Save cache
		SaveCacheFile(asFile);

		//////////////////////////////
		// Final clean up
		STLDeleteAll(mlstStaticShapeBodies);
		m_mapStaticEntDocs.clear();

		lDeltaTime = cPlatform::GetApplicationTime() - lLoadStartTime;
		if(gbLogTiming) HPL_Info("Resources", "  Total: %d ms", lDeltaTime);

		if(gbLogTiming) HPL_Info("Resources", "  Meshes created: %d", mlStaticMeshEntitiesCreated);
		if(gbLogTiming) HPL_Info("Resources", "  Bodies created: %d", mlStaticMeshBodiesCreated);
	
		if(gbLogTiming) HPL_Info("Resources", " -------- Loading complete ---------");

		return mpCurrentWorld;
	}

	//-----------------------------------------------------------------------
	
	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	static void* GetVertexBufferWithFormat(cVertexBuffer *apVtxBuffer, eVertexBufferElement aElement, eVertexBufferElementFormat aFormat)
	{
		switch(aFormat)
		{
		case eVertexBufferElementFormat_Int:		return (void*)apVtxBuffer->GetIntArray(aElement);
		case eVertexBufferElementFormat_Float:		return (void*)apVtxBuffer->GetFloatArray(aElement);
		case eVertexBufferElementFormat_Byte:		return (void*)apVtxBuffer->GetByteArray(aElement);
		}

		HPL_Error("Resources", false, "Vertex buffer has incorrect format when getting vertexbuffer data during loading of MSH file!");
		return NULL;
	}

	//-----------------------------------------------------------------------

	static void AddBinaryBufferDataWithFormat(cBinaryBuffer* apBuffer, void *apSrcData, size_t alSize, eVertexBufferElementFormat aFormat)
	{
		switch(aFormat)
		{
		case eVertexBufferElementFormat_Int:
			apBuffer->AddInt32Array((int*)apSrcData, alSize);
			break;
		case eVertexBufferElementFormat_Float:
			apBuffer->AddFloat32Array((float*)apSrcData, alSize);
			break;
		case eVertexBufferElementFormat_Byte:		
			apBuffer->AddCharArray((char*)apSrcData, alSize);
			break;
		default:
			HPL_Error("Resources", false, "Vertex buffer has incorrect format when adding binary data during loading of MSH file!");
			break;
		}
	}

	//-----------------------------------------------------------------------

	static void GetBinaryBufferDataWithFormat(cBinaryBuffer* apBuffer, void *apDestData, size_t alSize, eVertexBufferElementFormat aFormat)
	{
		switch(aFormat)
		{
		case eVertexBufferElementFormat_Int:
			apBuffer->GetInt32Array((int*)apDestData, alSize);
			break;
		case eVertexBufferElementFormat_Float:
			apBuffer->GetFloat32Array((float*)apDestData, alSize);
			break;
		case eVertexBufferElementFormat_Byte:		
			apBuffer->GetCharArray((char*)apDestData, alSize);
			break;
		default:
			HPL_Error("Resources", false, "Vertex buffer has incorrect format when getting binary data during loading of MSH file!");
			break;
		}
	}
	
	//-----------------------------------------------------------------------

	unsigned long long cWorldLoaderHplMap::ApplyMapDeltas(const tWString& asFile, tinyxml2::XMLElement* apXmlMapData)
	{
		tWStringVec vDeltaFiles;
		if(mpResources->FindDeltaFiles(asFile, "map_delta", vDeltaFiles)==false) return 0;

		int lNextAddID = HPL_XML_DELTA_FIRST_ADD_ID;
		cXmlDeltaStats totalStats;
		int lApplied =0;

		for(size_t i=0; i<vDeltaFiles.size(); ++i)
		{
			tinyxml2::XMLDocument deltaDoc;
			if(LoadXmlFile(deltaDoc, vDeltaFiles[i])==false)
			{
				HPL_Error("Resources", false, "Could not load map delta '%s'!", cString::To8Char(vDeltaFiles[i]).c_str());
				continue;
			}

			cXmlDeltaStats stats;
			if(ApplyXmlDelta(apXmlMapData, deltaDoc.RootElement(), lNextAddID, stats)==false)
			{
				HPL_Error("Resources", false, "Could not apply map delta '%s'!", cString::To8Char(vDeltaFiles[i]).c_str());
				continue;
			}

			HPL_Info("Resources", "  Map delta '%s': %d added, %d modified, %d removed, %d skipped",
				cString::To8Char(cString::GetFileNameW(vDeltaFiles[i])).c_str(),
				stats.mlAdded, stats.mlModified, stats.mlRemoved, stats.mlSkipped);

			totalStats.Add(stats);
			++lApplied;
		}

		if(lApplied==0) return 0;

		HPL_Info("Resources", " Applied %d map delta(s) to '%s': %d added, %d modified, %d removed, %d skipped",
			lApplied, cString::To8Char(cString::GetFileNameW(asFile)).c_str(),
			totalStats.mlAdded, totalStats.mlModified, totalStats.mlRemoved, totalStats.mlSkipped);

		return HashFileSet(vDeltaFiles);
	}

	//-----------------------------------------------------------------------

	// The converter keeps SOMA's GlobalSettings beside MapData and copies
	// ExposureArea objects to MapContents/ExposureAreas. HPL2 maps have
	// neither and keep the defaults (no exposure change, no grading).
	void LoadMapToneMapping(tinyxml2::XMLElement* apMapData, tinyxml2::XMLElement* apContents, cWorld* apWorld)
	{
		cMapToneMapping settings;
		tinyxml2::XMLElement* pGlobal = apMapData ? apMapData->FirstChildElement("GlobalSettings") : NULL;
		tinyxml2::XMLElement* pPost = pGlobal ? pGlobal->FirstChildElement("PostEffects") : NULL;
		if(pPost)
		{
			settings.mfExposure = GetAttributeFloat(pPost, "ToneMappingExposure", 0.0f);
			settings.mfKey = GetAttributeFloat(pPost, "ToneMappingKey", 0.5f);
			settings.mfWhiteCut = GetAttributeFloat(pPost, "ToneMappingWhiteCut", 3.5f);
			settings.msColorGradingTexture = GetAttributeString(pPost, "ColorGradingTexture", "");
		}

		cToneMappingState& toneMapping = apWorld->GetToneMapping();
		toneMapping.SetMapSettings(settings);
		toneMapping.ClearExposureAreas();

		tinyxml2::XMLElement* pAreas = apContents ? apContents->FirstChildElement("ExposureAreas") : NULL;
		for(tinyxml2::XMLElement* pArea = pAreas ? pAreas->FirstChildElement("ExposureArea") : NULL; pArea;
			pArea = pArea->NextSiblingElement("ExposureArea"))
		{
			cExposureAreaDesc area;
			area.msName = GetAttributeString(pArea, "Name", "");
			area.mvCenter = GetAttributeVector3f(pArea, "WorldPos", 0);
			// HPL3 areas are a unit box scaled by Scale and rotated by Rotation.
			const cVector3f vScale = GetAttributeVector3f(pArea, "Scale", 1);
			area.mvHalfSize = cVector3f(std::fabs(vScale.x), std::fabs(vScale.y), std::fabs(vScale.z)) * 0.5f;
			const cMatrixf mtxRot = cMath::MatrixRotate(GetAttributeVector3f(pArea, "Rotation", 0), eEulerRotationOrder_XYZ);
			for(int i=0; i<3; ++i)
				area.mvAxis[i] = cVector3f(mtxRot.m[0][i], mtxRot.m[1][i], mtxRot.m[2][i]);
			area.mfExposure = GetAttributeFloat(pArea, "Exposure", 0.0f);
			area.mfWhiteCut = GetAttributeFloat(pArea, "WhiteCut", settings.mfWhiteCut);
			area.mfTransitionTime = GetAttributeFloat(pArea, "TransitionTime", 1.0f);
			toneMapping.AddExposureArea(area);
		}
	}

	//-----------------------------------------------------------------------

	bool cWorldLoaderHplMap::LoadHpmAsHplMap(const tWString& asFile, tinyxml2::XMLDocument& aDoc)
	{
		cDate newestDate;
		cHpmConvertOptions options;
		options.mbIncludeLensFlares = true;
		if(LoadHpmAsHplMapDocument(asFile, aDoc, &options, &newestDate)==false) return false;
		if(mMapSourceDate < newestDate) mMapSourceDate = newestDate;
		return true;
	}

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::LoadCacheFile(const tWString& asFile)
	{
#if (defined(__PPC__) || defined(__ppc__))
		return;
#endif
		tWString sCacheFile = cString::SetFileExtW(asFile, msCacheFileExt);
		
		////////////////////////////////////////
		// Check if there is a cache file
		cDate currentDate = mMapSourceDate;
		cDate cacheDate = cPlatform::FileModifiedDate(sCacheFile);
		
		// ForceCacheLoadingAndSkipSaving promises a prebuilt cache shipped beside
		// the map. That promise cannot cover a delta-patched map -- its cache is
		// keyed on the delta set and has to be built on the player's machine --
		// so fall back to the normal existence/date check for those.
		if(cResources::GetForceCacheLoadingAndSkipSaving()==false || mlDeltaHash!=0)
		{
			if(cacheDate < currentDate || cPlatform::FileExists(sCacheFile)==false)
			{
				return;
			}
		}

		////////////////////////////////////////
		// Load file
		cBinaryBuffer binBuff(sCacheFile);
		if(binBuff.Load()==false)
		{
			HPL_Error("Resources", false, "Could not map cache file '%s'.", cString::To8Char(asFile).c_str());
			return;
		}

		/////////////////////////////////////////////////
		// Header
		int lMagicNum = binBuff.GetInt32();
		int lVersion = binBuff.GetInt32();

		//Check magic number
		if(lMagicNum != MAP_CACHE_FORMAT_MAGIC_NUMBER)
		{
			HPL_Error("Resources", false, "File '%s' does not have right MAP_CACHE magic number (%X instead of %X)! Invalid header!", cString::To8Char(asFile).c_str(),lMagicNum,MAP_CACHE_FORMAT_MAGIC_NUMBER);
			return;
		}

		//Check so file has he right version
		if(lVersion != MAP_CACHE_FORMAT_VERSION)
		{
			HPL_Error("Resources", false, "File '%s' does not have right MAP_CACHE version! Is %d, newest is %d", cString::To8Char(asFile).c_str(),lVersion,MAP_CACHE_FORMAT_VERSION);
			return;
		}
		
		////////////////////////////////////////
		// General Data
		unsigned long lStartTime = cPlatform::GetApplicationTime();
		mbLoadedCache = true; //Cache is now loaded!

		int lStaticMeshBodyNum = binBuff.GetInt32();
		int lStaticShapeBodyNum = binBuff.GetInt32();
		int lStaticMeshEntities = binBuff.GetInt32();
		mlStaticMeshBodiesCreated = lStaticMeshBodyNum;
		mlStaticMeshEntitiesCreated = lStaticMeshEntities;

		////////////////////////////////////////
		// Iterate Mesh Bodies
		for(int i=0; i<lStaticMeshBodyNum; ++i)
		{
			//////////////////////////////////////
			// General properties
			tString sName, sMaterial;
			binBuff.GetString(&sName);
			binBuff.GetString(&sMaterial);
			bool bBlocksLight = binBuff.GetBool();
			bool bColliderCharacer = binBuff.GetBool();

            //int iNewtonSize = binBuff.GetInt32();

			//////////////////////////////////////
			// Load Shape
            iCollideShape *pShape = mpCurrentPhysicsWorld->LoadMeshShapeFromBuffer(&binBuff);

			//////////////////////////////////////
			// Create Body
            iPhysicsBody *pBody = mpCurrentPhysicsWorld->CreateBody(sName, pShape);

			pBody->SetMaterial(mpCurrentPhysicsWorld->GetMaterialFromName(sMaterial));
			pBody->SetBlocksLight(bBlocksLight);
			pBody->SetCollide(!bColliderCharacer); //A character collider only collides with characters
		}

		////////////////////////////////////////
		// Iterate Shape Bodies
		for(int i=0; i<lStaticShapeBodyNum; ++i)
		{
			cHplMapShapeBody shapeBody;

			binBuff.GetString(&shapeBody.msMaterial);
			binBuff.GetMatrixf(&shapeBody.m_mtxTransform);
			shapeBody.mbCharCollider = binBuff.GetBool();
			shapeBody.mbCollideCharacter = binBuff.GetBool();
			shapeBody.mbBlocksLight = binBuff.GetBool();
			shapeBody.mbBlocksSound = binBuff.GetBool();

			int lColliderNum = binBuff.GetInt32();
			shapeBody.mvColliders.resize(lColliderNum);

			for(int i=0; i<shapeBody.mvColliders.size(); ++i)
			{
				cHplMapShape *pShape = new cHplMapShape();
				shapeBody.mvColliders[i] = pShape;

				pShape->mType = (eCollideShapeType)binBuff.GetInt32();
				binBuff.GetVector3f(&pShape->mvSize);
				binBuff.GetMatrixf(&pShape->m_mtxOffset);
			}

			CreateShapeBody(&shapeBody);
		}

		////////////////////////////////////////
		// Iterate Meshes
		for(int mesh=0; mesh<lStaticMeshEntities; ++mesh)
		{
			/////////////////////////
			// General Data
			tString sName, sMaterial;
			binBuff.GetString(&sName);
			binBuff.GetString(&sMaterial);
			bool bCastShadows = binBuff.GetBool();
			bool bTwoSidedShadow = binBuff.GetBool();
			cColor colorMul, illumColor;
			binBuff.GetColor(&colorMul);
			binBuff.GetColor(&illumColor);
			const int lDecalCategory = binBuff.GetInt32();

			if(gbLogCacheLoad) HPL_Info("Resources", "Mesh %d: '%s' '%s'", mesh, sName.c_str(), sMaterial.c_str());

			//////////////////////////////
			// Create mesh and submesh
			cMesh* pMesh = new cMesh(sName, asFile,mpResources->GetMaterialManager(),mpResources->GetAnimationManager());
			pMesh->AddReference(); // hand-built mesh: take the one owning reference the entity drops
			cSubMesh *pSubMesh = pMesh->CreateSubMesh("SubMesh");

			//////////////////
			//Set material
			pSubMesh->SetMaterialName(sMaterial);
			if(sMaterial != "")
			{
				if((mlCurrentFlags & eWorldLoadFlag_FastStaticLoad))
					sMaterial = mpResources->GetMeshManager()->GetFastloadMaterial();

				pSubMesh->SetMaterial(mpResources->GetMaterialManager()->CreateMaterial(sMaterial));
			}
			
			////////////////////
			// Vertex data
			cVertexBuffer* pVtxBuff = new cVertexBuffer(eVertexBufferType_Hardware, eVertexBufferDrawType_Tri,
																					eVertexBufferUsageType_Static, 0, 0);
			{
				int lVtxNum = binBuff.GetInt32();
				int lVtxTypeNum = binBuff.GetInt32();

				if(gbLogCacheLoad) HPL_Info("Resources", " VertexBuffers num: %d typenum: %d",lVtxNum, lVtxTypeNum);

				////////////////////
				// Get vertex arrays
				for(int i=0; i< lVtxTypeNum; ++i)
				{
					//Get the settings
					eVertexBufferElement arrayType = (eVertexBufferElement)binBuff.GetShort16();
					eVertexBufferElementFormat elementFormat = (eVertexBufferElementFormat)binBuff.GetShort16();
					int lProgramVarIndex = binBuff.GetInt32();
					int lElementNum = binBuff.GetInt32();
					int lCompressionType = binBuff.GetInt32();

					if(gbLogCacheLoad) HPL_Info("Resources", "   Vtx %d: %d %d %d", i, arrayType, lProgramVarIndex, lElementNum);

					//Create the array
					pVtxBuff->CreateElementArray(arrayType, elementFormat, lElementNum, lProgramVarIndex);
					pVtxBuff->ResizeArray(arrayType, lVtxNum * lElementNum);

					/////////////////////////
					//Uncompressed: Get and fill the array data
					if(lCompressionType ==0)
					{
						void *pData = GetVertexBufferWithFormat(pVtxBuff, arrayType, elementFormat);
						size_t lDataCount = (size_t)(lVtxNum * lElementNum);
						if(pData == NULL)
						{
							HPL_Error("Resources", false, "Vertex array for element %d is empty or invalid in '%s' - skipping data",
								arrayType, cString::To8Char(asFile).c_str());
							// Skip the bytes so the rest of the cache stays in sync
							size_t lElementSize = elementFormat == eVertexBufferElementFormat_Byte ? 1 : 4;
							binBuff.AddPos(lDataCount * lElementSize);
						}
						else
						{
							GetBinaryBufferDataWithFormat(&binBuff, pData, lDataCount, elementFormat);
						}
					}
					/////////////////////////
					// Compressed Get Data
					else
					{
						float *pDestData = pVtxBuff->GetFloatArray(arrayType);
						int lElemCount = lVtxNum * lElementNum;
						
						//////////////////////
						// Byte Array
						if(lCompressionType <= 2)
						{
							///////////////
							//0 - 255 -> 0-1
							if(lCompressionType == 1)
							{
								while(lElemCount > 0)
								{
									*pDestData = mpBytePosFloatTable[binBuff.GetUnsignedChar()];
									
									++pDestData; --lElemCount;
								}
							}
							///////////////
							//-127 - 127 -> -1 - 1
							else
							{
								while(lElemCount > 0)
								{
									*pDestData = mpByteNegPosFloatTable[binBuff.GetUnsignedChar()];
									
									++pDestData; --lElemCount;
								}
							}
						}
						//////////////////////
						// Short Array
						else
						{
							while(lElemCount > 0)
							{
								*pDestData = mpShortNegPosFloatTable[binBuff.GetUnsignedShort16()];

								++pDestData; --lElemCount;
							}
						}
					}
				}
			}

			////////////////////
			//Get Indices
			{
				int lIdxNum =  binBuff.GetInt32();

				if(gbLogCacheLoad) HPL_Info("Resources", "Indices: %d", lIdxNum);

				if(lIdxNum > 0)
				{
					pVtxBuff->ResizeIndices(lIdxNum);
					unsigned int *pIndices = pVtxBuff->GetIndices();
					if(pIndices)
						binBuff.GetInt32Array((int*)pIndices, lIdxNum);
					else
						binBuff.AddPos((size_t)lIdxNum * sizeof(int));
				}
			}
			
			///////////////////
			//Compile vertex buffer and set to sub mesh
			pVtxBuff->Compile(0);

			pSubMesh->SetVertexBuffer(pVtxBuff);
			pSubMesh->Compile();

			///////////////////
			//Create mesh entity
            cMeshEntity *pMeshEntity = mpCurrentWorld->CreateMeshEntity(sName, pMesh, true);	
			pMeshEntity->SetRenderFlagBit(eRenderableFlag_ShadowCaster, bCastShadows);
			pMeshEntity->SetRenderFlagBit(eRenderableFlag_TwoSidedShadow, bTwoSidedShadow);
			pMeshEntity->SetColorMul(colorMul);
			pMeshEntity->SetIllumColor(illumColor);
			for(int i=0; i<pMeshEntity->GetSubMeshEntityNum(); ++i)
				pMeshEntity->GetSubMeshEntity(i)->SetDecalReceiverCategory(lDecalCategory);
		}


		////////////////////////////////////////
		// Done loading
		HPL_Info("Resources", "    Cache Loading: %d ms", cPlatform::GetApplicationTime() - lStartTime);
	}
	
	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::SaveCacheFile(const tWString& asFile)
	{
#if (defined(__PPC__) || defined(__ppc__))
		return;
#endif
		if(mbLoadedCache) return; //No need to save if cache was loaded!
		if(cResources::GetForceCacheLoadingAndSkipSaving() && mlDeltaHash==0) return;

		HPL_Info("Resources", "Saving cache file for '%s'", cString::To8Char(asFile).c_str());

        size_t iNewtonTotal = 0;
		tWString sCacheFile = cString::SetFileExtW(asFile, msCacheFileExt);
		cBinaryBuffer binBuff(sCacheFile);

		////////////////////////////////////////
		// Header
		binBuff.AddInt32(MAP_CACHE_FORMAT_MAGIC_NUMBER);
		binBuff.AddInt32(MAP_CACHE_FORMAT_VERSION);

		////////////////////////////////////////
		// General Data
		binBuff.AddInt32((int)mlstStaticMeshBodies.size());
		binBuff.AddInt32((int)mlstStaticShapeBodies.size());
		binBuff.AddInt32((int)mlstStaticMeshEntities.size());

		////////////////////////////////////////
		// Iterate Mesh Bodies
		for(tPhysicsBodyListIt it = mlstStaticMeshBodies.begin(); it != mlstStaticMeshBodies.end(); ++it)
		{
            size_t iNewtonStart;
			iPhysicsBody *pBody = *it;

			binBuff.AddString(pBody->GetName());
			binBuff.AddString(pBody->GetMaterial() ? pBody->GetMaterial()->GetName() : "");
			binBuff.AddBool(pBody->GetBlocksLight());
			binBuff.AddBool(pBody->GetCollide()==false); //If it is a character collider

            // Marker for size of newton blob
            //binBuff.AddInt32(0);
			iNewtonStart = binBuff.GetPos();
			mpCurrentPhysicsWorld->SaveMeshShapeToBuffer(pBody->GetShape(), &binBuff);
            //binBuff.SetInt32(binBuff.GetPos()-iNewtonStart, iNewtonStart-4);
            iNewtonTotal += binBuff.GetPos()-iNewtonStart;
            if (gbLog) HPL_Info("Resources", "Newton: %d, %d", iNewtonStart, binBuff.GetPos()-iNewtonStart);
		}
        if (gbLog) HPL_Info("Resources", "Newton Total: %d",iNewtonTotal);

		////////////////////////////////////////
		// Iterate Mesh Bodies
		for(tHplMapShapeBodyListIt it = mlstStaticShapeBodies.begin(); it != mlstStaticShapeBodies.end(); ++it)
		{
			cHplMapShapeBody *pShapeBody = *it;

			binBuff.AddString(pShapeBody->msMaterial);
			binBuff.AddMatrixf(pShapeBody->m_mtxTransform);
			binBuff.AddBool(pShapeBody->mbCharCollider);
			binBuff.AddBool(pShapeBody->mbCollideCharacter);
			binBuff.AddBool(pShapeBody->mbBlocksLight);
			binBuff.AddBool(pShapeBody->mbBlocksSound);

			binBuff.AddInt32((int)pShapeBody->mvColliders.size());

			for(int i=0; i<pShapeBody->mvColliders.size(); ++i)
			{
				cHplMapShape *pShape = pShapeBody->mvColliders[i];

				binBuff.AddInt32(pShape->mType);
				binBuff.AddVector3f(pShape->mvSize);
				binBuff.AddMatrixf(pShape->m_mtxOffset);
			}
		}

		////////////////////////////////////////
		// Iterate Meshes
		for(tMeshEntityListIt it = mlstStaticMeshEntities.begin(); it != mlstStaticMeshEntities.end(); ++it)
		{
			//////////////////////////////
			// Get Data
			cMeshEntity *pEntity = *it;
			cSubMeshEntity *pSubEnt = pEntity->GetSubMeshEntity(0);
			cSubMesh *pSubMesh = pSubEnt->GetSubMesh();
			cVertexBuffer *pVtxBuff = pSubMesh->GetVertexBuffer();

			////////////////////////////
			//Add variables
			binBuff.AddString(pEntity->GetName());
			binBuff.AddString(pSubMesh->GetMaterialName());
			binBuff.AddBool(pSubEnt->GetRenderFlagBit(eRenderableFlag_ShadowCaster));
			binBuff.AddBool(pSubEnt->GetRenderFlagBit(eRenderableFlag_TwoSidedShadow));
			binBuff.AddColor(pSubEnt->GetColorMul());
			binBuff.AddColor(pSubEnt->GetIllumColor());
			binBuff.AddInt32(pSubEnt->GetDecalReceiverCategory());

			
			////////////////////////////
			//Add Vertices
			{
				int lVtxNum =  pVtxBuff->GetVertexNum();
				binBuff.AddInt32(lVtxNum);

				//////////////////////////////
				// Calculate the number of vertex buffer types
				int lVtxTypeNum =  0;
				for(int i=0; i < eVertexBufferElement_LastEnum;i++)
				{
					eVertexBufferElement arrayType = (eVertexBufferElement)i;
					
					if(pVtxBuff->GetElementNum((eVertexBufferElement)i) > 0) ++lVtxTypeNum;
				}
				binBuff.AddInt32(lVtxTypeNum);

				//////////////////////////////
				// Iterate the Vertices
				for(int i=0; i < eVertexBufferElement_LastEnum;i++)
				{
					eVertexBufferElement arrayType = (eVertexBufferElement)i;
					
					if(pVtxBuff->GetElementNum(arrayType) <= 0) continue;

					int lElementNum = pVtxBuff->GetElementNum(arrayType);
					eVertexBufferElementFormat elementFormat = pVtxBuff->GetElementFormat(arrayType);

					binBuff.AddShort16(arrayType);
					binBuff.AddShort16(elementFormat);
					binBuff.AddInt32(pVtxBuff->GetElementProgramVarIndex(arrayType));
					binBuff.AddInt32(lElementNum);

					////////////////////////////////////
					//Determine compression type
					 //0=none, 1= 0-1->byte, 2= -1-1->byte 3=-1-1->short
					int lCompressionType =0;
					if(arrayType == eVertexBufferElement_Color0) 
						lCompressionType = 1;
					if(arrayType == eVertexBufferElement_Normal || arrayType == eVertexBufferElement_Texture1Tangent) 
						lCompressionType = 2;

					binBuff.AddInt32(lCompressionType);

					////////////////////////////////////
					//Add Uncompressed data
					if(lCompressionType ==0)
					{
						void *pData = GetVertexBufferWithFormat(pVtxBuff, arrayType, elementFormat);
						size_t lDataCount = (size_t)(lVtxNum * lElementNum);
						if(pData == NULL)
						{
							HPL_Error("Resources", false, "Vertex array for element %d is empty or invalid in '%s' - writing zeros",
								arrayType, cString::To8Char(asFile).c_str());
							// Write placeholder bytes so the header written above still matches the data
							size_t lElementSize = elementFormat == eVertexBufferElementFormat_Byte ? 1 : 4;
							std::vector<char> vZeros(lDataCount * lElementSize, 0);
							if(!vZeros.empty())
								binBuff.AddCharArray(vZeros.data(), vZeros.size());
						}
						else
						{
							AddBinaryBufferDataWithFormat(&binBuff, pData, lDataCount, elementFormat);
						}
					}
					////////////////////////////////////
					//Add Compressed data
					else
					{
						float* pData = pVtxBuff->GetFloatArray(arrayType);
						int lElementCount = lElementNum * lVtxNum;

						while(lElementCount>0)
						{
							switch(lCompressionType)
							{
							case 1:
								{
									unsigned char lChar = (unsigned char)cMath::FastPositiveFloatToInt(*pData * 255.0f);
									binBuff.AddUnsignedChar(lChar);
									break;
								}
							case 2:
								{
									char lChar = (char)cMath::FastPosAndNegFloatToInt(*pData * 127.0f);
									binBuff.AddChar(lChar);
									break;
								}
							case 3:
								{
									short lX = (short)cMath::FastPosAndNegFloatToInt(*pData * 32767.0f);
									binBuff.AddShort16(lX);
									break;
								}
							}

							++pData;
							--lElementCount;
						}
					}
				}
			}

			////////////////////////////
			//Add Indices
			{
				int lIdxNum =  pVtxBuff->GetIndexNum();

				binBuff.AddInt32(lIdxNum);
				binBuff.AddInt32Array((int*)pVtxBuff->GetIndices(), lIdxNum);
			}
		}
		
		////////////////////////////////////////
		// Save
		bool bRet = binBuff.Save();
		if(bRet==false) 	HPL_Error("Resources", false, "Couldn't save map cache to '%s'", cString::To8Char(sCacheFile).c_str());
	}
	
	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::LoadFileIndicies(tinyxml2::XMLElement* apXmlContents)
	{

		/////////////////////////////
		// Decals
		tinyxml2::XMLElement* pXmlDecals = apXmlContents->FirstChildElement("FileIndex_Decals");
		if(pXmlDecals)
		{
			mvFileIndices_Decals.resize(GetAttributeInt(pXmlDecals, "NumOfFiles",0));

			for(tinyxml2::XMLElement* pXmlFileIdx = pXmlDecals->FirstChildElement(); pXmlFileIdx != NULL; pXmlFileIdx = pXmlFileIdx->NextSiblingElement())
			{
				int lIdx = GetAttributeInt(pXmlFileIdx, "Id", 0);

				mvFileIndices_Decals[lIdx] = GetAttributeString(pXmlFileIdx, "Path", "");
			}
		}

		/////////////////////////////
		// Entities
		tinyxml2::XMLElement* pXmlEntities = apXmlContents->FirstChildElement("FileIndex_Entities");
		if(pXmlEntities)
		{
			mvFileIndices_Entities.resize(GetAttributeInt(pXmlEntities, "NumOfFiles",0));

			for(tinyxml2::XMLElement* pXmlFileIdx = pXmlEntities->FirstChildElement(); pXmlFileIdx != NULL; pXmlFileIdx = pXmlFileIdx->NextSiblingElement())
			{
				int lIdx = GetAttributeInt(pXmlFileIdx, "Id", 0);

				mvFileIndices_Entities[lIdx] = GetAttributeString(pXmlFileIdx, "Path", "");
			}
		}

		/////////////////////////////
		// Static Objects
		tinyxml2::XMLElement* pXmlStaticObjects = apXmlContents->FirstChildElement("FileIndex_StaticObjects");
		if(pXmlStaticObjects)
		{
			mvFileIndices_StaticObjects.resize(GetAttributeInt(pXmlStaticObjects, "NumOfFiles",0));

			for(tinyxml2::XMLElement* pXmlFileIdx = pXmlStaticObjects->FirstChildElement(); pXmlFileIdx != NULL; pXmlFileIdx = pXmlFileIdx->NextSiblingElement())
			{
				int lIdx = GetAttributeInt(pXmlFileIdx, "Id", 0);

				mvFileIndices_StaticObjects[lIdx] = GetAttributeString(pXmlFileIdx, "Path", "");
			}
		}

		

	}
	
	//-----------------------------------------------------------------------
	
	void cWorldLoaderHplMap::LoadStaticObjects(tinyxml2::XMLElement* apXmlContents)
	{
		unsigned long lStartTime;
		unsigned long lDeltaTime;

		/////////////////////////////////
		//Create and setup mesh data
		cRenderableContainer_BoxTree* pTempContainer = new cRenderableContainer_BoxTree();

		//TODO: These vars need to be tweaked!
		pTempContainer->SetMinLeafObjects(200);//12);
		pTempContainer->SetMinSideLength(3);//3.0f);
		pTempContainer->SetMaxSideLength(30);//3.0f);
		pTempContainer->SetMaxIntersectionAmount(0.03f);
		pTempContainer->SetMaxVolumeCalcObjects(400);
		pTempContainer->SetMinForceIntersectionRelativeSize(0.8f);

		tMeshEntityList lstMeshEntities;

		mlCombinedMeshNameCount =0;
		mlCombinedBodyNameCount =0;

		/////////////////////////////////
		//Create and setup 

		if(mlCurrentFlags & eWorldLoadFlag_FastStaticLoad)
			mpResources->GetMeshManager()->SetUseFastloadMaterial(true);

		/////////////////////////////////
		//Iterate and load static objects to a container
		tinyxml2::XMLElement* pXmlStaticObjects = apXmlContents->FirstChildElement("StaticObjects");
		if(pXmlStaticObjects)
		{
			lStartTime = cPlatform::GetApplicationTime();
			for(tinyxml2::XMLElement* pXmlEntity = pXmlStaticObjects->FirstChildElement(); pXmlEntity != NULL; pXmlEntity = pXmlEntity->NextSiblingElement())
			{
				CreateStaticObjectEntity(pXmlEntity, lstMeshEntities, pTempContainer);
			}
			lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
			if(gbLogTiming) HPL_Info("Resources", "    MeshEntity Loading: %d ms", lDeltaTime);
		}

		///////////////////////////////////////
		//Iterate and load primitives
		tinyxml2::XMLElement* pXmlPrimitives = apXmlContents->FirstChildElement("Primitives");
		if(pXmlPrimitives)
		{
			lStartTime = cPlatform::GetApplicationTime();
			for(tinyxml2::XMLElement* pXmlEntity = pXmlPrimitives->FirstChildElement(); pXmlEntity != NULL; pXmlEntity = pXmlEntity->NextSiblingElement())
			{
				CreatePrimitive(pXmlEntity, lstMeshEntities, pTempContainer);
			}
			lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
			if(gbLogTiming) HPL_Info("Resources", "    Primitive Loading: %d ms", lDeltaTime);
		}

		///////////////////////////////////////
		//SOMA terrain (height map patches)
		CreateTerrain(apXmlContents, lstMeshEntities, pTempContainer);

		///////////////////////////////////////
		//Iterate and load decals (skip when fast loading!)
		tinyxml2::XMLElement* pXmlDecals = apXmlContents->FirstChildElement("Decals");
		if(pXmlDecals && !(mlCurrentFlags & eWorldLoadFlag_FastStaticLoad))
		{
			lStartTime = cPlatform::GetApplicationTime();
			for(tinyxml2::XMLElement* pXmlEntity = pXmlDecals->FirstChildElement(); pXmlEntity != NULL; pXmlEntity = pXmlEntity->NextSiblingElement())
			{
				CreateDecal(pXmlEntity, lstMeshEntities, pTempContainer);
			}
			lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
			if(gbLogTiming) HPL_Info("Resources", "    Decal Loading: %d ms", lDeltaTime);
		}
		

		if(mlCurrentFlags & eWorldLoadFlag_FastStaticLoad)
			mpResources->GetMeshManager()->SetUseFastloadMaterial(false);

		///////////////////////////////////////
		//Iterate and combine groups
		tinyxml2::XMLElement* pXmlObjectCombos = apXmlContents->FirstChildElement("StaticObjectCombos");
		if(pXmlObjectCombos)
		{
			lStartTime = cPlatform::GetApplicationTime();
			for(tinyxml2::XMLElement* pXmlCombo = pXmlObjectCombos->FirstChildElement(); pXmlCombo != NULL; pXmlCombo = pXmlCombo->NextSiblingElement())
			{
				CreateStaticObjectCombo(pXmlCombo, lstMeshEntities, pTempContainer);
			}
			lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
			if(gbLogTiming) HPL_Info("Resources", "    Object Combining: %d ms", lDeltaTime);
		}

		///////////////////////////////////////
		//Compile the container
		//Log(" ==================== COMPILING BEGIN ===========================\n");
		lStartTime = cPlatform::GetApplicationTime();
		pTempContainer->Compile();
		lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
		if(gbLogTiming) HPL_Info("Resources", "    Compilation: %d ms", lDeltaTime);
		//Log(" ==================== COMPILING END ===========================\n");

		/////////////////////////////////
		//Go through all leaves of the container, and combine objects found there.
		lStartTime = cPlatform::GetApplicationTime();
		IterateLeafNodesAndBuildMeshes(pTempContainer->GetRoot());
		lDeltaTime = cPlatform::GetApplicationTime() - lStartTime;
		if(gbLogTiming)
		{
			HPL_Info("Resources", "    Combining: %d ms", lDeltaTime);
			HPL_Info("Resources", "     Sorting: %d ms", mlSortingTimeTotal);
			HPL_Info("Resources", "     Meshes: %d ms", mlCombineMeshTimeTotal);
			HPL_Info("Resources", "     Bodies: %d ms", mlCombineBodyTimeTotal);
		}
		
		/////////////////////////////////
		//Clean up
        STLDeleteAll(lstMeshEntities);
		STLDeleteAll(mlstTempStaticUserData);
		delete pTempContainer;
	}

	//-----------------------------------------------------------------------

	// Objects combine into one mesh only with the same per-object tints: the
	// combined entity carries a single ColorMul / IllumColor.
	static int CompareColor(const cColor& aA, const cColor& aB)
	{
		const float vA[4] = {aA.r, aA.g, aA.b, aA.a};
		const float vB[4] = {aB.r, aB.g, aB.b, aB.a};
		for(int i=0; i<4; ++i)
		{
			if(vA[i] != vB[i]) return vA[i] < vB[i] ? -1 : 1;
		}
		return 0;
	}

	static int CompareTints(iRenderable* apA, iRenderable* apB)
	{
		int lCmp = CompareColor(apA->GetColorMul(), apB->GetColorMul());
		if(lCmp != 0) return lCmp;
		return CompareColor(apA->GetIllumColor(), apB->GetIllumColor());
	}

	static bool SortStaticSubMeshesForMeshes(iRenderable* apObjectDataA, iRenderable* apObjectDataB)
	{
		//Is shadow caster check
		if(	apObjectDataA->GetRenderFlagBit(eRenderableFlag_ShadowCaster) !=
			apObjectDataB->GetRenderFlagBit(eRenderableFlag_ShadowCaster))
		{
			return	apObjectDataA->GetRenderFlagBit(eRenderableFlag_ShadowCaster) <
					apObjectDataB->GetRenderFlagBit(eRenderableFlag_ShadowCaster);
		}
		//Two-sided shadow check
		if(	apObjectDataA->GetRenderFlagBit(eRenderableFlag_TwoSidedShadow) !=
			apObjectDataB->GetRenderFlagBit(eRenderableFlag_TwoSidedShadow))
		{
			return	apObjectDataA->GetRenderFlagBit(eRenderableFlag_TwoSidedShadow) <
					apObjectDataB->GetRenderFlagBit(eRenderableFlag_TwoSidedShadow);
		}
		//Material check
		if( apObjectDataA->GetMaterial() != apObjectDataB->GetMaterial())
		{
			return apObjectDataA->GetMaterial() < apObjectDataB->GetMaterial();
		}
		//Tint check
		const int lTintCmp = CompareTints(apObjectDataA, apObjectDataB);
		if(lTintCmp != 0) return lTintCmp < 0;

		return apObjectDataA->GetVertexBuffer() < apObjectDataB->GetVertexBuffer();
	}

	//-----------------------------------------------------------------------

	static bool SortStaticSubMeshesForBodies(const cHplMapPhysicsObject& aObjectDataA, const cHplMapPhysicsObject& aObjectDataB)
	{
		//Is shadow caster check
		if(	aObjectDataA.mpObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster) !=
			aObjectDataB.mpObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster))
		{
			return	aObjectDataA.mpObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster) <
					aObjectDataB.mpObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster);
		}
		//Material check
		//Check if next object is not part of sequence, if so combine current sequence.
		if( aObjectDataA.mpPhysicsMaterial != aObjectDataB.mpPhysicsMaterial)
		{
			return aObjectDataA.mpPhysicsMaterial < aObjectDataB.mpPhysicsMaterial;
		}

		//Char collider or not
		if( aObjectDataA.mbCharCollider  != aObjectDataB.mbCharCollider)
		{
			return aObjectDataA.mbCharCollider < aObjectDataB.mbCharCollider;
		}

		return aObjectDataA.mpObject->GetVertexBuffer() < aObjectDataA.mpObject->GetVertexBuffer();
	}

	//-----------------------------------------------------------------------
	
	void cWorldLoaderHplMap::IterateLeafNodesAndBuildMeshes(iRenderableContainerNode *apNode)
	{
		////////////////////////
		//Iterate children
		if(apNode->HasChildNodes())
		{
			tRenderableContainerNodeListIt childIt = apNode->GetChildNodeList()->begin();
			for(; childIt != apNode->GetChildNodeList()->end(); ++childIt)
			{
				iRenderableContainerNode *pChildNode = *childIt;
				IterateLeafNodesAndBuildMeshes(pChildNode);
			}
		}

		/////////////////////////////
		//Iterate objects
		if(apNode->HasObjects())
		{
			CombineAndCreateMeshesAndPhysics(apNode->GetObjectList());
		}	
	}
	
	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::CombineAndCreateMeshesAndPhysics(tRenderableList *apObjectList)
	{
		unsigned long lStartTime;
		lStartTime = cPlatform::GetApplicationTime();

		bool bCreateBodies = !mbLoadedCache;

		////////////////////
		//Set up vectors
		tRenderableVec vMeshObjects;
		std::vector<cHplMapPhysicsObject> vPhysicsObjects;

		vMeshObjects.resize(apObjectList->size());
		if(bCreateBodies)
			vPhysicsObjects.resize(apObjectList->size());

		if(gbLog) HPL_Info("Resources", "Trying to combine %d objects for list %d",vMeshObjects.size(),apObjectList);

		////////////////////
		//Iterate the objects and add to vector
		tRenderableListIt it = apObjectList->begin();
		for(int i=0; it != apObjectList->end(); ++it, ++i)
		{
			iRenderable *pObject = *it;

			if(gbLog) HPL_Info("Resources", "  Adding '%s'",pObject->GetName().c_str());

			/////////////////////
			//Preload and save physics material
			iPhysicsMaterial *pPhysicsMat = NULL;
			if(pObject->GetMaterial())
			{
				const tString& sMat = pObject->GetMaterial()->GetPhysicsMaterial();
				if(sMat != "")	pPhysicsMat = mpCurrentPhysicsWorld->GetMaterialFromName(sMat);
			}

			/////////////////////
			//Set object to arrays	
			vMeshObjects[i] = pObject;

			if(bCreateBodies)
			{
				cSubMeshEntity *pSubEnt =static_cast<cSubMeshEntity*>(pObject);
				cHplMapStaticUserData* pUserData = (cHplMapStaticUserData*)pSubEnt->GetUserData();

				vPhysicsObjects[i].mpObject = pSubEnt;
				vPhysicsObjects[i].mpPhysicsMaterial = pPhysicsMat;
				vPhysicsObjects[i].mpUserData = pUserData;
				vPhysicsObjects[i].mbCharCollider = pUserData->mbCharCollider;

				//Log("'%s': charcollider: %d\n", vPhysicsObjects[i].mpObject->GetName().c_str(), vPhysicsObjects[i].mbCharCollider);
			}
		}

		////////////////////
		//Sort the objects
		if(gbLog) HPL_Info("Resources", " Sorting objects!");
		std::sort(vMeshObjects.begin(), vMeshObjects.end(), SortStaticSubMeshesForMeshes);
		std::sort(vPhysicsObjects.begin(), vPhysicsObjects.end(), SortStaticSubMeshesForBodies);

		mlSortingTimeTotal += cPlatform::GetApplicationTime() - lStartTime;

		////////////////////
		// Create Meshes
		//  Iterate and combine when a found of combinable objects are found
		lStartTime = cPlatform::GetApplicationTime();
		if(gbLog) HPL_Info("Resources", " Check for mesh combination sequences!");

		int lFirstInSequence = 0; //Index of first object to be combined.
		for(size_t i=0; i< vMeshObjects.size(); ++i)
		{
			iRenderable *pMeshObject = vMeshObjects[i];


			if(gbLog) HPL_Info("Resources", "  %d Checking '%s', material: %d, cast shadows: %d",i,pMeshObject->GetName().c_str(),
				pMeshObject->GetMaterial(),
				pMeshObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster));

			////////////////////////
			//Check so this is not the last element in array
			if(i < vMeshObjects.size()-1)
			{
				////////////////////////////////////
				//Get the next object
				iRenderable *pNextObject = vMeshObjects[i+1];
				cSubMeshEntity *pNextSubEnt =static_cast<cSubMeshEntity*>(pNextObject);
				cHplMapStaticUserData *pNextObjectUserData = (cHplMapStaticUserData*)pNextSubEnt->GetUserData();

				////////////////////////////////////////
				//Check if next object is not part of sequence, if so combine current sequence.
				if(	pNextObject->GetMaterial() != pMeshObject->GetMaterial() ||
					pNextObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster) != pMeshObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster) ||
					pNextObject->GetRenderFlagBit(eRenderableFlag_TwoSidedShadow) != pMeshObject->GetRenderFlagBit(eRenderableFlag_TwoSidedShadow) ||
					CompareTints(pNextObject, pMeshObject) != 0 ||
					pNextObjectUserData->mbCombine == false ||
					pNextObjectUserData->mlDecalCategory !=
						((cHplMapStaticUserData*)static_cast<cSubMeshEntity*>(pMeshObject)->GetUserData())->mlDecalCategory)
				{
					CombineObjectsAndCreateMeshEntity(vMeshObjects, lFirstInSequence, (int) i);
					lFirstInSequence = (int)i+1;
				}
			}
			////////////////////////
			//If last just combine all left.
			else
			{
				CombineObjectsAndCreateMeshEntity(vMeshObjects, lFirstInSequence, (int)i);
			}
		}
		mlCombineMeshTimeTotal += cPlatform::GetApplicationTime() - lStartTime;

		////////////////////
		// Create Physics Bodies
		//  Iterate physics, combine and create!
		if(bCreateBodies==false) return;

		const int lIndexCountLimit = 50000;
		int lIndexCount =0;
		lStartTime = cPlatform::GetApplicationTime();
		if(gbLog) HPL_Info("Resources", " Check for body combination sequences!");
		lFirstInSequence = 0;
		for(size_t i=0; i< vPhysicsObjects.size(); ++i)
		{
			cHplMapPhysicsObject& physicsObject = vPhysicsObjects[i];

			if(physicsObject.mpUserData->mbCollides)
				lIndexCount += physicsObject.mpObject->GetVertexBuffer()->GetIndexNum();

			if(gbLog) HPL_Info("Resources", "  %d Checking '%s', physics material: %d",i,physicsObject.mpObject->GetName().c_str(),
				physicsObject.mpPhysicsMaterial);

			////////////////////////
			//Check so this is not the last element in array
			if(i + 1 < vPhysicsObjects.size())
			{
				cHplMapPhysicsObject& nextObject = vPhysicsObjects[i+1];

				///////////////////////////////
				//Check if next object is not part of sequence, if so combine current sequence.
				//Also check if max number of polys are now reached, if so compile too!
				if(	lIndexCount > lIndexCountLimit ||
					nextObject.mbCharCollider != physicsObject.mbCharCollider ||
					nextObject.mpPhysicsMaterial != physicsObject.mpPhysicsMaterial ||
					nextObject.mpObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster) != physicsObject.mpObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster))
				{
					CombineObjectsAndCreatePhysics(vPhysicsObjects, lFirstInSequence, (int) i);
					lFirstInSequence = (int)i+1;
					lIndexCount = 0;
				}
			}
			////////////////////////
			//If last just combine all left.
			else
			{
				CombineObjectsAndCreatePhysics(vPhysicsObjects, lFirstInSequence, (int)i);
			}
		}
		mlCombineBodyTimeTotal += cPlatform::GetApplicationTime() - lStartTime;
	}
	
	//-----------------------------------------------------------------------

	struct cVertexDataArray
	{
		eVertexBufferElement mType;
		int mlElementNum;
	};

	void cWorldLoaderHplMap::CombineObjectsAndCreateMeshEntity(tRenderableVec &avObjects, int alFirstIdx, int alLastIdx)
	{
		if(gbLog) HPL_Info("Resources", "  Combining objects %d -> %d", alFirstIdx, alLastIdx);

		///////////////////////////////////////////
		//Iterate objects to get the total amount of vertex data
		int lTotalVtxAmount =0;
		int lTotalIdxAmount =0;
		tString sName = "CombinedObjects"+cString::ToString(mlCombinedMeshNameCount);
		for(int i=alFirstIdx; i<=alLastIdx; ++i)
		{
			//Check if the sub mesh is visible, else skip
			cHplMapStaticUserData*pUserData = (cHplMapStaticUserData*)static_cast<cSubMeshEntity*>(avObjects[i])->GetUserData();
			if(pUserData->mbVisible==false) continue;

			//Check add the vertex num and index num from vertex buffer
			cVertexBuffer *pVtxBuffer = avObjects[i]->GetVertexBuffer();

			//Discard objects whose vertex buffer has no position stream — they
			//would produce a position-less CreateCopy() below and assert.
			if(HasPositionStream(pVtxBuffer)==false)
			{
				HPL_Warning("Resources", false, "Static object '%s' has no position vertex stream — discarding from combined mesh", avObjects[i]->GetName().c_str());
				continue;
			}

			lTotalVtxAmount += pVtxBuffer->GetVertexNum();
			lTotalIdxAmount += pVtxBuffer->GetIndexNum();

			if(gbLog) HPL_Info("Resources", "   '%s' has %d vtx and %d idx",avObjects[i]->GetName().c_str(),pVtxBuffer->GetVertexNum(),pVtxBuffer->GetIndexNum());
		}
		if(gbLog) HPL_Info("Resources", "   Total amount %d vtx and %d idx",lTotalVtxAmount, lTotalIdxAmount);

		///////////////////////////////////////////
		//If no vertices, return and skip creation
		if(lTotalVtxAmount<=0 || lTotalIdxAmount <=0)
		{
			return;
		}

		//Increase the name count
		mlCombinedMeshNameCount++; 

		///////////////////////////////////////////
		//Create the vertex buffer (skipping color!)
		cVertexBuffer *pVtxBuffer = new cVertexBuffer(eVertexBufferType_Hardware, eVertexBufferDrawType_Tri,
																					eVertexBufferUsageType_Static,lTotalVtxAmount, lTotalIdxAmount);

		//Set up what data arrays to use
		const int lDataArrayNum = 5;
		cVertexDataArray lDataArrayTypes[lDataArrayNum] = 
		{ 
			{eVertexBufferElement_Position, 4},
			{eVertexBufferElement_Normal, 3},
			{eVertexBufferElement_Color0, 4},
			{eVertexBufferElement_Texture0, 3},
			{eVertexBufferElement_Texture1Tangent, 4}
		};
		float *pDataArray[lDataArrayNum];

		//Set up the data arrays
		for(int i=0;i<lDataArrayNum; ++i)
		{
			pVtxBuffer->CreateElementArray(lDataArrayTypes[i].mType,eVertexBufferElementFormat_Float, lDataArrayTypes[i].mlElementNum);
			pVtxBuffer->ResizeArray(lDataArrayTypes[i].mType, lTotalVtxAmount * lDataArrayTypes[i].mlElementNum);
			pDataArray[i] = pVtxBuffer->GetFloatArray(lDataArrayTypes[i].mType);		
		}
				
		//Set up and get indices
		pVtxBuffer->ResizeIndices(lTotalIdxAmount);
		unsigned int* pIndexArray = pVtxBuffer->GetIndices();
		
		///////////////////////////////////////////
		//Fill vertex buffer with data
		int lIdxOffset =0;
		for(int vtxbuffer=alFirstIdx; vtxbuffer<=alLastIdx; ++vtxbuffer)
		{
			//Check if the sub mesh is visible, else skip
			cHplMapStaticUserData*pUserData = (cHplMapStaticUserData*)static_cast<cSubMeshEntity*>(avObjects[vtxbuffer])->GetUserData();
			if(pUserData->mbVisible==false) continue;

			iRenderable *pObject = avObjects[vtxbuffer];

			if(gbLog) HPL_Info("Resources", "   Copying data from '%s'", pObject->GetName().c_str());

			/////////////////////////////////////
			// Create a copy of the vertex buffer and transform it according to object
			cVertexBuffer *pSubVtxBuffer = pObject->GetVertexBuffer();

			//Skip the same objects discarded in the sizing loop (warned there) so
			//the buffer fill stays consistent with the allocated size.
			if(HasPositionStream(pSubVtxBuffer)==false) continue;

			cVertexBuffer *pTransformedVtxBuffer = pSubVtxBuffer->CreateCopy(	eVertexBufferType_Software, eVertexBufferUsageType_Static,
																				pSubVtxBuffer->GetVertexElementFlags());
			pTransformedVtxBuffer->Transform(pObject->GetWorldMatrix());
			
			//////////////////////////////////////////////////
			//Copy to each data array and increase the data pointer
            for(int i=0; i<lDataArrayNum;++i)
			{
				int lAmount = lDataArrayTypes[i].mlElementNum * pTransformedVtxBuffer->GetVertexNum();
				if(gbLog) HPL_Info("Resources", "    copy from data %d: %d elements", i, lAmount);
				
				memcpy(pDataArray[i], pTransformedVtxBuffer->GetFloatArray(lDataArrayTypes[i].mType), lAmount * sizeof(float));

				pDataArray[i] += lAmount;
			}

			//////////////////////////////////////////////
			//Copy to index array (using offset from previous max) and increase index pointer and offset
			unsigned int* pTransIdxArray = pTransformedVtxBuffer->GetIndices();
			for(int i=0; i<pTransformedVtxBuffer->GetIndexNum(); ++i)
			{
				pIndexArray[i] = pTransIdxArray[i] + lIdxOffset;
			}

			lIdxOffset += pTransformedVtxBuffer->GetVertexNum();
			pIndexArray += pTransformedVtxBuffer->GetIndexNum();

			delete pTransformedVtxBuffer;
		}

		///////////////////////
		// All meshes batched into one buffer, compile it.
		pVtxBuffer->Compile(0);

		///////////////////////////////////////////
		//Create the mesh
		iRenderable *pFirstObject = avObjects[alFirstIdx];
		cSubMeshEntity *pFirstSubEnt = static_cast<cSubMeshEntity*>(pFirstObject);
		cMesh *pMesh = new cMesh(sName, _W("") ,mpResources->GetMaterialManager(),mpResources->GetAnimationManager());
		pMesh->AddReference(); // hand-built mesh: take the one owning reference the entity drops

		cSubMesh *pSubMesh = pMesh->CreateSubMesh("SubMesh");
		
		//Set the vertex buffer
		pSubMesh->SetVertexBuffer(pVtxBuffer);

		//Set material
		cMaterial *pMaterial = pFirstObject->GetMaterial();
		if(pMaterial)
		{
			pSubMesh->SetMaterial(RetainResource<cMaterial>(mpResources->GetMaterialManager(), pMaterial));
		}
		pSubMesh->SetMaterialName(pFirstSubEnt->GetSubMesh()->GetMaterialName());
		
		//Compile
		pSubMesh->Compile();
		
		///////////////////////////////////////////
		//Create the mesh entity
		cMeshEntity *pMeshEntity = mpCurrentWorld->CreateMeshEntity(sName,pMesh, true);
		
		//Set up variables
		pMeshEntity->SetRenderFlagBit(eRenderableFlag_ShadowCaster, pFirstObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster));
		pMeshEntity->SetRenderFlagBit(eRenderableFlag_TwoSidedShadow, pFirstObject->GetRenderFlagBit(eRenderableFlag_TwoSidedShadow));
		pMeshEntity->SetColorMul(pFirstObject->GetColorMul());
		pMeshEntity->SetIllumColor(pFirstObject->GetIllumColor());
		const int lDecalCategory = ((cHplMapStaticUserData*)pFirstSubEnt->GetUserData())->mlDecalCategory;
		for(int i=0; i<pMeshEntity->GetSubMeshEntityNum(); ++i)
			pMeshEntity->GetSubMeshEntity(i)->SetDecalReceiverCategory(lDecalCategory);

		//Add to list
		mlstStaticMeshEntities.push_back(pMeshEntity);
		mlStaticMeshEntitiesCreated++;
	}

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::CombineObjectsAndCreatePhysics(std::vector<cHplMapPhysicsObject> &avObjects, int alFirstIdx, int alLastIdx)
	{
		if(gbLog) HPL_Info("Resources", "  Combining objects %d -> %d", alFirstIdx, alLastIdx);
		const int lMaxIndices= 30;

		///////////////////////////////////////////
		//Iterate objects to get the total amount of vertex data
		int lTotalVtxAmount =0;
		int lTotalIdxAmount =0;
		tString sName = "CombinedObjects"+cString::ToString(mlCombinedBodyNameCount);
		for(int i=alFirstIdx; i<=alLastIdx; ++i)
		{
			if(avObjects[i].mpUserData->mbCollides==false) continue;

			cVertexBuffer *pVtxBuffer = avObjects[i].mpObject->GetVertexBuffer();

			//Discard objects whose vertex buffer has no position stream (see
			//HasPositionStream) — a position-less CreateCopy() below would assert.
			if(HasPositionStream(pVtxBuffer)==false)
			{
				HPL_Warning("Resources", false, "Static physics object '%s' has no position vertex stream — discarding from combined body", avObjects[i].mpObject->GetName().c_str());
				continue;
			}

			//Do a special debug test and skip highpoly entities, loading the map faster.
            if((mlCurrentFlags & eWorldLoadFlag_FastPhysicsLoad) && pVtxBuffer->GetIndexNum() > lMaxIndices)	continue;
			

			lTotalVtxAmount += pVtxBuffer->GetVertexNum();
			lTotalIdxAmount += pVtxBuffer->GetIndexNum();

			if(gbLog) HPL_Info("Resources", "   '%s' has %d vtx and %d idx",avObjects[i].mpObject->GetName().c_str(),pVtxBuffer->GetVertexNum(),pVtxBuffer->GetIndexNum());
		}
		if(gbLog) HPL_Info("Resources", "   Total amount %d vtx and %d idx",lTotalVtxAmount, lTotalIdxAmount);

		///////////////////////////////////////////
		//If no vertex buffers, then just exit
		if(lTotalVtxAmount<=0 || lTotalIdxAmount<=0)
		{
			return;
		}
		mlCombinedBodyNameCount++;


		///////////////////////////////////////////
		//Create the vertex buffer (skipping color!)
		cVertexBuffer *pVtxBuffer = new cVertexBuffer(	eVertexBufferType_Software, eVertexBufferDrawType_Tri,
																					eVertexBufferUsageType_Dynamic,lTotalVtxAmount, lTotalIdxAmount);

		pVtxBuffer->CreateElementArray(eVertexBufferElement_Position,eVertexBufferElementFormat_Float, 4);
		pVtxBuffer->ResizeArray(eVertexBufferElement_Position, lTotalVtxAmount * 4);
		float *pDataArray = pVtxBuffer->GetFloatArray(eVertexBufferElement_Position);		
		
		//Set up and get indices
		pVtxBuffer->ResizeIndices(lTotalIdxAmount);
		unsigned int* pIndexArray = pVtxBuffer->GetIndices();

		///////////////////////////////////////////
		//Fill vertex buffer with data
		int lIdxOffset =0;
		for(int vtxbuffer=alFirstIdx; vtxbuffer<=alLastIdx; ++vtxbuffer)
		{
			if(avObjects[vtxbuffer].mpUserData->mbCollides==false) continue;

			cSubMeshEntity *pObject = avObjects[vtxbuffer].mpObject;

			////////////////////////////
			//Add colliders if any
			cSubMesh *pSubMesh =  avObjects[vtxbuffer].mpObject->GetSubMesh();
			
			//Do a special debug test and skip highpoly entities, loading the map faster.
			if((mlCurrentFlags & eWorldLoadFlag_FastPhysicsLoad) && pSubMesh->GetVertexBuffer()->GetIndexNum() > lMaxIndices) continue;
			
			if(gbLog) HPL_Info("Resources", "   Copying position data from '%s'", pObject->GetName().c_str());

			////////////////////////
			//Get vertex copy and transform
			cVertexBuffer *pSubVtxBuffer = pObject->GetVertexBuffer();

			//Skip the same objects discarded in the sizing loop (warned there).
			if(HasPositionStream(pSubVtxBuffer)==false) continue;

			cVertexBuffer *pTransformedVtxBuffer = pSubVtxBuffer->CreateCopy(	eVertexBufferType_Software, eVertexBufferUsageType_Static,
																				eVertexElementFlag_Position);
			pTransformedVtxBuffer->Transform(pObject->GetWorldMatrix());
			
			////////////////////////
			//Copy the data
			int lAmount = pTransformedVtxBuffer->GetVertexNum() * 4;

			if(gbLog) HPL_Info("Resources", "    Amount: %d", lAmount);

			memcpy(pDataArray, pTransformedVtxBuffer->GetFloatArray(eVertexBufferElement_Position), lAmount * sizeof(float));
			pDataArray += lAmount;

			//Copy to index array and increase index pointer
			unsigned int* pTransIdxArray = pTransformedVtxBuffer->GetIndices();
			for(int i=0; i<pTransformedVtxBuffer->GetIndexNum(); ++i)
			{
				pIndexArray[i] = pTransIdxArray[i] + lIdxOffset;
			}

			lIdxOffset += pTransformedVtxBuffer->GetVertexNum();
			pIndexArray += pTransformedVtxBuffer->GetIndexNum();

			delete pTransformedVtxBuffer;
		}

		pVtxBuffer->Compile(0);


		///////////////////////////////////////////
		//Create the mesh physics body
		iRenderable *pFirstObject = avObjects[alFirstIdx].mpObject;
		
		iCollideShape *pShape = mpCurrentPhysicsWorld->CreateMeshShape(pVtxBuffer);
		delete pVtxBuffer;
		
		iPhysicsBody *pBody = mpCurrentPhysicsWorld->CreateBody(sName,pShape);
		pBody->SetMass(0);

		bool bCastShadows = pFirstObject->GetRenderFlagBit(eRenderableFlag_ShadowCaster);
		pBody->SetBlocksLight(bCastShadows);

		pBody->SetCollide(!avObjects[alFirstIdx].mbCharCollider);

		mlstStaticMeshBodies.push_back(pBody);
		mlStaticMeshBodiesCreated++;

		if(avObjects[alFirstIdx].mpPhysicsMaterial) pBody->SetMaterial(avObjects[alFirstIdx].mpPhysicsMaterial);
	}


	//-----------------------------------------------------------------------

	float cWorldLoaderHplMap::DetailMeshScale(cMesh* apMesh, float afRadius)
	{
		if(apMesh==NULL || afRadius <= 0.0f) return 1.0f;
		// The mesh's own radius: half-diagonal of its local bounds, as
		// cBoundingVolume measures it.
		cVector3f vMin(1e30f), vMax(-1e30f);
		bool bHasBounds = false;
		for(int i = 0; i < apMesh->GetSubMeshNum(); ++i)
		{
			cVertexBuffer* pVtxBuffer = apMesh->GetSubMesh(i)->GetVertexBuffer();
			if(pVtxBuffer == NULL) continue;
			cBoundingVolume bv = pVtxBuffer->CreateBoundingVolume();
			vMin = cMath::Vector3Min(vMin, bv.GetMin());
			vMax = cMath::Vector3Max(vMax, bv.GetMax());
			bHasBounds = true;
		}
		const float fMeshRadius = bHasBounds ? (vMax - vMin).Length() * 0.5f : 0.0f;
		return fMeshRadius > 1e-6f ? afRadius / fMeshRadius : 1.0f;
	}

	cMatrixf cWorldLoaderHplMap::DetailMeshMatrix(cMesh* apMesh, const cVector3f& avPos, const cQuaternion& aqRot, float afRadius)
	{
		cQuaternion qRot = aqRot;
		qRot.Normalize();
		cMatrixf mtx = cMath::MatrixMul(cMath::MatrixQuaternion(qRot), cMath::MatrixScale(cVector3f(DetailMeshScale(apMesh, afRadius))));
		mtx.SetTranslation(avPos);
		return mtx;
	}

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::CreateStaticObjectEntity(tinyxml2::XMLElement* apElement, tMeshEntityList& alstMeshEntities,
														cRenderableContainer_BoxTree *apContainer)
	{
		////////////////////////////////
		//Load properties
		tString sName = GetAttributeString(apElement, "Name");
		tString sFileName;

		//File name
		int lFileNameIdx = GetAttributeInt(apElement, "FileIndex",-1);
		if(lFileNameIdx < 0)
		{
			sFileName = GetAttributeString(apElement, "MeshFilename");
			if(sFileName=="") sFileName = GetAttributeString(apElement, "Filename");
		}
		else
		{
			if(lFileNameIdx < (int)mvFileIndices_StaticObjects.size())
			{
				sFileName = mvFileIndices_StaticObjects[lFileNameIdx];
			}
			else
			{
				HPL_Error("Resources", false, "Could not load static object '%s', File index: %d does is out of bounds!", sName.c_str(), lFileNameIdx);
				return;
			}
		}
		
		cVector3f vPosition = GetAttributeVector3f(apElement, "WorldPos",0);
		cVector3f vScale = GetAttributeVector3f(apElement, "Scale",1);
		cVector3f vRotation = GetAttributeVector3f(apElement, "Rotation",0);
		// Optional quaternion rotation ("w x y z"), used by SOMA detail meshes.
		cMatrixf mtxRotation = cMath::MatrixRotate(vRotation, eEulerRotationOrder_XYZ);
		tString sRotationQuat = GetAttributeString(apElement, "RotationQuat", "");
		if(sRotationQuat != "")
		{
			tFloatVec vQuat;
			cString::GetFloatVec(sRotationQuat, vQuat);
			if(vQuat.size() == 4)
			{
				// The four-float constructor (w x y z); the (float, cVector3f)
				// one is angle-axis.
				cQuaternion qRot(vQuat[0], vQuat[1], vQuat[2], vQuat[3]);
				qRot.Normalize();
				mtxRotation = cMath::MatrixQuaternion(qRot);
			}
		}

		bool bCollides = GetAttributeBool(apElement, "Collides", true);
		bool bCastsShadows = GetAttributeBool(apElement, "CastShadows", true);
		bool bTwoSidedShadow = GetAttributeBool(apElement, "TwoSidedShadow", false);

		int lID = GetAttributeInt(apElement, "ID",-1);

		//Make sure the transform is valid
		if(CheckTransformValidity(sName, vPosition, vRotation, vScale)==false)
		{
			return;
		}

		////////////////////////////////
		//Create mesh entity
		cMesh* pMesh = mpResources->GetMeshManager()->CreateMesh(sFileName);
		if(pMesh == NULL){
			HPL_Error("Resources", false, "Could not load mesh '%s'", sFileName.c_str());
			return;
		}
		
		// SOMA detail meshes store the instance's world bounding radius, not a
		// scale (see DetailMeshMatrix).
		const float fDetailRadius = GetAttributeFloat(apElement, "DetailRadius", 0.0f);
		if(fDetailRadius > 0.0f)
			vScale = cVector3f(DetailMeshScale(pMesh, fDetailRadius));
		
		//////////////////////
		//RENDER_DEBUG
		/*cMeshEntity* pDebugMeshEntity = mpCurrentWorld->CreateMeshEntity(sName, pMesh);
		pDebugMeshEntity->SetWorldMatrix(cMath::MatrixMul(cMath::MatrixRotate(vRotation, eEulerRotationOrder_XYZ),cMath::MatrixScale(vScale)));
		pDebugMeshEntity->SetPosition(vPosition);
		return;*/
		
		
		cMeshEntity* pMeshEntity = new cMeshEntity(sName,pMesh,
														mpResources->GetMaterialManager(),
														mpResources->GetMeshManager(), 
														mpResources->GetAnimationManager());
		pMeshEntity->SetRenderFlagBit(eRenderableFlag_ShadowCaster, bCastsShadows);
		pMeshEntity->SetRenderFlagBit(eRenderableFlag_TwoSidedShadow, bTwoSidedShadow);
		pMeshEntity->SetUniqueID(lID);

		// SOMA per-object tints (display space). IllumBrightness scales the
		// illumination colour, so both travel as one colour.
		pMeshEntity->SetColorMul(GetAttributeColor(apElement, "ColorMul", cColor(1,1)));
		{
			cColor illumColor = GetAttributeColor(apElement, "IllumColor", cColor(1,1));
			const float fIllumBrightness = cMath::Max(GetAttributeFloat(apElement, "IllumBrightness", 1.0f), 0.0f);
			pMeshEntity->SetIllumColor(cColor(illumColor.r * fIllumBrightness, illumColor.g * fIllumBrightness,
											  illumColor.b * fIllumBrightness, 1.0f));
			// Lighting-only emission scale (GI / path tracer / probes).
			pMeshEntity->SetGiEmissionMul(cMath::Max(GetAttributeFloat(apElement, "IllumLightMul", 1.0f), 0.0f));
		}

		alstMeshEntities.push_back(pMeshEntity);

		// HPL3 poseable statics (pipes): the merged mesh and body need posed vertices.
		if(pMesh->GetSkeleton())
		{
			tinyxml2::XMLElement *pPoseElem = apElement->FirstChildElement("Pose");
			if(pPoseElem && pPoseElem->GetText())
				cEntityLoader_Object::ApplyPose(pMeshEntity, pPoseElem->GetText(), GetAttributeString(pPoseElem, "Hash"));
			pMeshEntity->BakePoseToVertices();
		}

		///////////////////////
		// Check if there is a collider (non character collider!)
		// NOTE: Even though cache is loaded, we still want to add all of these to keep the tree the same!
		cMatrixf mtxBodyTransform = mtxRotation;
		mtxBodyTransform.SetTranslation(vPosition);
		// As in retail, these exist whatever Collides says: it is only about the
		// mesh. Metal grating floors have it off and carry the player this way.
		// Detail meshes never collide.
		const bool bDetailMesh = lID == -1;
		bool bHasNormalColliderShapeMesh = bDetailMesh==false && CreateStaticEntBodies(sFileName, mtxBodyTransform, vScale);
		if(bCollides && bHasNormalColliderShapeMesh==false)
		{
			for(int i=0; i<pMeshEntity->GetSubMeshEntityNum(); ++i)
			{
				cSubMeshEntity *pSubEnt = pMeshEntity->GetSubMeshEntity(i);
				cSubMesh *pSubMesh = pSubEnt->GetSubMesh();
				if( cString::Sub(pSubMesh->GetName(),0,1)== "_")
				{
					if( cString::Sub(pSubMesh->GetName(),0,9)== "_collider")
					{
						bHasNormalColliderShapeMesh = true;
						break;
					}
				}
			}
		}

		///////////////////////
		// Add all sub meshes to a new vector
		for(int i=0; i<pMeshEntity->GetSubMeshEntityNum(); ++i)
		{
			cSubMeshEntity *pSubEnt = pMeshEntity->GetSubMeshEntity(i);
			cSubMesh *pSubMesh = pSubEnt->GetSubMesh();
			cMaterial *pMaterial = pSubEnt->GetMaterial();

            ////////////////////////////////
			//If there are (non-char) collide shapes, do not create body from mesh! 
			bool bCreateMeshCollider = bCollides; 
			if(bCreateMeshCollider)
			{
				for(int j=0; j<pSubMesh->GetColliderNum(); ++j)
				{
					if(pSubMesh->GetCollider(j)->mbCharCollider==false) 
						bCreateMeshCollider = false;
				}
			}

			////////////////////////////////
			//Is this a collider shape mesh?
			bool bIsColliderMeshShape = false;
			bool bIsCharCollider = false;
			{
				//All non mesh shapes shall skip creating a collider if there is a normal collider shape.
				if(bHasNormalColliderShapeMesh)	bCreateMeshCollider = false; 

				if( cString::Sub(pSubMesh->GetName(),0,1)== "_")
				{
					if(cString::Sub(pSubMesh->GetName(),0,9)== "_collider")
					{
						bCreateMeshCollider = true;
						bIsColliderMeshShape = true;
					}
					else if(cString::Sub(pSubMesh->GetName(),0,13)== "_charcollider")
					{
						bCreateMeshCollider = true;
						bIsColliderMeshShape = true;
						bIsCharCollider = true;
					}
				}
			}

			//No need to create mesh since it would be non-colliding and invisible!
			if(bCollides == false && bIsColliderMeshShape) continue;
			
			////////////////////////////////
			//Create user data
			cHplMapStaticUserData *pUserData = new cHplMapStaticUserData();
			pUserData->mvScale = vScale;
			pUserData->mbCollides = bCreateMeshCollider;
			pUserData->mbVisible = !bIsColliderMeshShape;
			pUserData->mbCharCollider = bIsCharCollider;
			pUserData->mlDecalCategory = eDecalReceiver_Static;

			//If one sided and world reflector, do not combine!
			if(pSubMesh->GetIsOneSided() && pMaterial && pMaterial->HasWorldReflection())
				pUserData->mbCombine = false;
			else
				pUserData->mbCombine = true;

			
			pSubEnt->SetUserData(pUserData);
			mlstTempStaticUserData.push_back(pUserData);

			apContainer->Add(pSubEnt);
		}
		
		////////////////////////////////
		//Create shape bodies
		if(bCollides)
		{
			for(int i=0; i<pMeshEntity->GetSubMeshEntityNum(); ++i)
			{
				cSubMeshEntity *pSubEnt = pMeshEntity->GetSubMeshEntity(i);
				CreateSubMeshShapeBodies(pSubEnt, mtxBodyTransform, vScale);
			}
		}

		
		////////////////////////////////
		//Setup mesh entity
		pMeshEntity->SetWorldMatrix(cMath::MatrixMul(mtxRotation,cMath::MatrixScale(vScale)));
		pMeshEntity->SetPosition(vPosition);
	}

	//-----------------------------------------------------------------------
	
	void cWorldLoaderHplMap::CreateSubMeshShapeBodies(cSubMeshEntity *apSubEnt, const cMatrixf &a_mtxTransform, const cVector3f& avScale)
	{
		cSubMesh *pSubMesh = apSubEnt->GetSubMesh();
		if(pSubMesh->GetColliderNum() <= 0) return;
		
		std::vector<cHplMapShape*> vCharColliders;
		std::vector<cHplMapShape*> vNormalColliders;

		vCharColliders.reserve(pSubMesh->GetColliderNum());
		vNormalColliders.reserve(pSubMesh->GetColliderNum());

		//////////////////////////////////
		//Iterate colliders and create shapes
		for(int i=0; i<pSubMesh->GetColliderNum(); ++i)
		{
			cMeshCollider *pMeshCollider = pSubMesh->GetCollider(i);

			cHplMapShape *pMapShape = new cHplMapShape();
			
			pMapShape->m_mtxOffset = pMeshCollider->m_mtxOffset;
			pMapShape->m_mtxOffset.SetTranslation(pMeshCollider->m_mtxOffset.GetTranslation() * avScale);
			pMapShape->mType = pMeshCollider->mType;
			pMapShape->mvSize = pMeshCollider->mvSize * avScale;

			if(pMeshCollider->mbCharCollider)
				vCharColliders.push_back(pMapShape);
			else
				vNormalColliders.push_back(pMapShape);
		}

		//////////////////////////////////
		//Iterate shapes and create bodies
		for(int i=0; i<2; ++i)
		{
			if(i==0 && vNormalColliders.empty()) continue;
			if(i==1 && vCharColliders.empty()) continue;

			std::vector<cHplMapShape*> *pColliderVec = i==0 ? &vNormalColliders : &vCharColliders;
			
			/////////////////////////////////////
			// Create the saved data (to save in cache(
			cHplMapShapeBody *pShapeBody = new cHplMapShapeBody();
            pShapeBody->mbCharCollider = (i==1);			
			pShapeBody->m_mtxTransform = a_mtxTransform;
			pShapeBody->mvColliders = *pColliderVec;
			pShapeBody->mbBlocksLight = apSubEnt->GetRenderFlagBit(eRenderableFlag_ShadowCaster);
			pShapeBody->msMaterial = apSubEnt->GetMaterial()->GetPhysicsMaterial();
			
			mlstStaticShapeBodies.push_back(pShapeBody);

			/////////////////////////////////////
			// Create Shapes Body
			CreateShapeBody(pShapeBody);	
		}
	}

	//-----------------------------------------------------------------------

	tinyxml2::XMLElement* cWorldLoaderHplMap::GetStaticEntModelData(const tString& asMeshFile)
	{
		auto it = m_mapStaticEntDocs.find(asMeshFile);
		if(it == m_mapStaticEntDocs.end())
		{
			std::unique_ptr<tinyxml2::XMLDocument> pDoc;
			const tWString sMeshPath = mpResources->GetFileSearcher()->GetFilePath(asMeshFile);
			const tWString sEntPath = cString::SetFileExtW(sMeshPath, _W("ent"));
			if(sMeshPath != _W("") && cPlatform::FileExists(sEntPath))
			{
				pDoc = std::make_unique<tinyxml2::XMLDocument>();
				if(LoadXmlFile(*pDoc, sEntPath)==false)
				{
					HPL_Error("Resources", false, "Could not load static object ent file %s", cString::To8Char(sEntPath).c_str());
					pDoc.reset();
				}
			}
			it = m_mapStaticEntDocs.emplace(asMeshFile, std::move(pDoc)).first;
		}
		if(it->second == nullptr || it->second->RootElement() == NULL) return NULL;
		return it->second->RootElement()->FirstChildElement("ModelData");
	}

	//-----------------------------------------------------------------------

	bool cWorldLoaderHplMap::CreateStaticEntBodies(const tString& asMeshFile, const cMatrixf &a_mtxTransform, const cVector3f& avScale)
	{
		tinyxml2::XMLElement *pModelData = GetStaticEntModelData(asMeshFile);
		tinyxml2::XMLElement *pShapes = pModelData ? pModelData->FirstChildElement("Shapes") : NULL;
		tinyxml2::XMLElement *pBodies = pModelData ? pModelData->FirstChildElement("Bodies") : NULL;
		if(pShapes==NULL || pBodies==NULL) return false;

		bool bReplacesMesh = false;
		for(tinyxml2::XMLElement *pBodyElem = pBodies->FirstChildElement(); pBodyElem; pBodyElem = pBodyElem->NextSiblingElement())
		{
			auto pShapeBody = std::make_unique<cHplMapShapeBody>();
			for(tinyxml2::XMLElement *pRef = pBodyElem->FirstChildElement("Shape"); pRef; pRef = pRef->NextSiblingElement("Shape"))
			{
				const int lShapeID = GetAttributeInt(pRef, "ID");
				for(tinyxml2::XMLElement *pElem = pShapes->FirstChildElement(); pElem; pElem = pElem->NextSiblingElement())
				{
					if(GetAttributeInt(pElem, "ID") != lShapeID) continue;
					auto pShape = std::make_unique<cHplMapShape>();
					if(LoadEntShape(pElem, avScale, pShape->mType, pShape->mvSize, pShape->m_mtxOffset))
						pShapeBody->mvColliders.push_back(pShape.release());
					break;
				}
			}
			if(pShapeBody->mvColliders.empty()) continue;

			cMatrixf mtxLocal = cMath::MatrixRotate(GetAttributeVector3f(pBodyElem, "Rotation", 0), eEulerRotationOrder_XYZ);
			mtxLocal.SetTranslation(GetAttributeVector3f(pBodyElem, "WorldPos", 0) * avScale);
			pShapeBody->m_mtxTransform = cMath::MatrixMul(a_mtxTransform, mtxLocal);
			pShapeBody->mbCharCollider = GetAttributeBool(pBodyElem, "CollideNonCharacter", true)==false;
			pShapeBody->mbCollideCharacter = GetAttributeBool(pBodyElem, "CollideCharacter", true);
			pShapeBody->mbBlocksLight = GetAttributeBool(pBodyElem, "BlocksLight", true);
			pShapeBody->mbBlocksSound = GetAttributeBool(pBodyElem, "BlocksSound", false);
			pShapeBody->msMaterial = GetAttributeString(pBodyElem, "Material", "Default");
			if(pShapeBody->mbCharCollider==false) bReplacesMesh = true;

			CreateShapeBody(pShapeBody.get());
			mlstStaticShapeBodies.push_back(pShapeBody.release());
		}
		return bReplacesMesh;
	}

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::CreateShapeBody(cHplMapShapeBody* apShapeBody)
	{
		////////////////////////////////////
		// Create sub shapes
		std::vector<iCollideShape*> vShapes;
		vShapes.resize(apShapeBody->mvColliders.size());
		
		for(size_t i=0; i<vShapes.size(); ++i)
		{
			cHplMapShape* pMapShape = apShapeBody->mvColliders[i];
			cMatrixf *pOffset = &pMapShape->m_mtxOffset;

			switch(pMapShape->mType)
			{
			case eCollideShapeType_Box: 
				vShapes[i] = mpCurrentPhysicsWorld->CreateBoxShape(pMapShape->mvSize,pOffset);
				break;
			case eCollideShapeType_Sphere: 
				vShapes[i] = mpCurrentPhysicsWorld->CreateSphereShape(pMapShape->mvSize,pOffset);
				break;
			case eCollideShapeType_Cylinder: 
				vShapes[i] = mpCurrentPhysicsWorld->CreateCylinderShape(pMapShape->mvSize.x,pMapShape->mvSize.y,pOffset);
				break;
			case eCollideShapeType_Capsule: 
				vShapes[i] = mpCurrentPhysicsWorld->CreateCapsuleShape(pMapShape->mvSize.x,pMapShape->mvSize.y,pOffset);
				break;
			}
		}

		/////////////////////////////////////
		// Create final shape
		iCollideShape *pShape = NULL;
		if(vShapes.size() > 1)	pShape = mpCurrentPhysicsWorld->CreateCompundShape(vShapes);
		else					pShape = vShapes[0];

		/////////////////////////////////////
		// Create Body
		iPhysicsBody *pBody = mpCurrentPhysicsWorld->CreateBody("ShapeBody",pShape);
		pBody->SetCollide(!apShapeBody->mbCharCollider);
		pBody->SetCollideCharacter(apShapeBody->mbCollideCharacter);

		pBody->SetBlocksLight(apShapeBody->mbBlocksLight);
		pBody->SetBlocksSound(apShapeBody->mbBlocksSound);

		iPhysicsMaterial *pPhysicsMat = mpCurrentPhysicsWorld->GetMaterialFromName(apShapeBody->msMaterial);
		pBody->SetMaterial(pPhysicsMat);
		pBody->SetMatrix(apShapeBody->m_mtxTransform);
	}

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::CreatePrimitive(	tinyxml2::XMLElement* apElement, tMeshEntityList& alstMeshEntities,
												cRenderableContainer_BoxTree *apContainer)
	{
		////////////////////////////////
		//Load Main Properties
		cMeshEntity *pMeshEntity = NULL;

		tString sType = apElement->Value();
		tString sName = GetAttributeString(apElement, "Name");
		tString sMaterial = GetAttributeString(apElement, "Material");
		tString sMaterialName = sMaterial;
		bool bCastsShadows = GetAttributeBool(apElement, "CastShadows", true);
		bool bTwoSidedShadow = GetAttributeBool(apElement, "TwoSidedShadow", false);
		bool bCollides = GetAttributeBool(apElement, "Collides", true);
		int lID = GetAttributeInt(apElement, "ID",-1);

		if((mlCurrentFlags & eWorldLoadFlag_FastStaticLoad))
			sMaterial = mpResources->GetMeshManager()->GetFastloadMaterial();

		cVector3f vPosition = GetAttributeVector3f(apElement, "WorldPos",0);
		cVector3f vScale = GetAttributeVector3f(apElement, "Scale",1);
		cVector3f vRotation = GetAttributeVector3f(apElement, "Rotation",0);

		//Make sure the transform is valid
		if(CheckTransformValidity(sName, vPosition, vRotation, vScale)==false)
		{
			return;
		}

		//////////////////////////////////
		// Plane
		if(sType == "Plane")
		{
			cVector3f vStartCorner = GetAttributeVector3f(apElement, "StartCorner",0);
			cVector3f vEndCorner = GetAttributeVector3f(apElement, "EndCorner",0);
			tVector2fVec vUVCorners;
			for(int i=0;i<4;++i)
				vUVCorners.push_back(GetAttributeVector2f(apElement, "Corner" + cString::ToString(i+1) + "UV"));

			//Create the mesh
			cMesh *pMesh = mpGraphics->GetMeshCreator()->CreatePlane(sName,vStartCorner,vEndCorner,
																	 vUVCorners[0],vUVCorners[1], vUVCorners[2], vUVCorners[3], 
																	 sMaterial);


			//////////////////////
			//RENDER_DEBUG
			/*cMeshEntity* pDebugMeshEntity = mpCurrentWorld->CreateMeshEntity(sName, pMesh);
			pDebugMeshEntity->SetWorldMatrix(cMath::MatrixMul(cMath::MatrixRotate(vRotation, eEulerRotationOrder_XYZ),cMath::MatrixScale(vScale)));
			pDebugMeshEntity->SetPosition(vPosition);
			return;*/

			//Create mesh entity
			pMeshEntity = new cMeshEntity(sName,pMesh,
												mpResources->GetMaterialManager(),
												mpResources->GetMeshManager(), 
												mpResources->GetAnimationManager());
			pMeshEntity->SetRenderFlagBit(eRenderableFlag_ShadowCaster, bCastsShadows);
			pMeshEntity->SetRenderFlagBit(eRenderableFlag_TwoSidedShadow, bTwoSidedShadow);
			pMeshEntity->GetSubMeshEntity(0)->GetSubMesh()->SetMaterialName(sMaterialName);
			// SOMA plane tint, the primitive's ColorMul.
			pMeshEntity->SetColorMul(GetAttributeColor(apElement, "DiffuseColorMul", cColor(1,1)));
		}

		//////////////////////////////////
		// General Final Stuff
		if(pMeshEntity)
		{
			//Set the transform
			pMeshEntity->SetWorldMatrix(cMath::MatrixMul(cMath::MatrixRotate(vRotation, eEulerRotationOrder_XYZ),cMath::MatrixScale(vScale)));
			pMeshEntity->SetPosition(vPosition);

			//Id
			pMeshEntity->SetUniqueID(lID);

			//Add the mesh entity.
			alstMeshEntities.push_back(pMeshEntity);

			// Add all sub meshes to a new vector
			for(int i=0; i<pMeshEntity->GetSubMeshEntityNum(); ++i)
			{
				cSubMeshEntity *pSubEnt = pMeshEntity->GetSubMeshEntity(i);
				cSubMesh *pSubMesh = pSubEnt->GetSubMesh();
				cMaterial *pMaterial = pSubEnt->GetMaterial();

				cHplMapStaticUserData *pUserData = new cHplMapStaticUserData();
				pUserData->mvScale = 1;
				pUserData->mbCollides = bCollides;
				pUserData->mbVisible = true;
				pUserData->mbCharCollider = false;
				pUserData->mlDecalCategory = eDecalReceiver_Primitive;
				
				//If one sided and world reflector, do not combine!
				if(pSubMesh->GetIsOneSided() && pMaterial->HasWorldReflection())
					pUserData->mbCombine = false;
				else
					pUserData->mbCombine = true;
				

				pSubEnt->SetUserData(pUserData);
				mlstTempStaticUserData.push_back(pUserData);
				
				apContainer->Add(pSubEnt);
			}
		}

	}

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::AddStaticMeshEntity(cMeshEntity* apMeshEntity, bool abCollides, tMeshEntityList& alstMeshEntities,
												cRenderableContainer_BoxTree *apContainer, int alDecalCategory)
	{
		alstMeshEntities.push_back(apMeshEntity);
		for(int i=0; i<apMeshEntity->GetSubMeshEntityNum(); ++i)
		{
			cSubMeshEntity *pSubEnt = apMeshEntity->GetSubMeshEntity(i);

			cHplMapStaticUserData *pUserData = new cHplMapStaticUserData();
			pUserData->mvScale = 1;
			pUserData->mbCollides = abCollides;
			pUserData->mbVisible = true;
			pUserData->mbCharCollider = false;
			pUserData->mbCombine = true;
			pUserData->mlDecalCategory = alDecalCategory;

			pSubEnt->SetUserData(pUserData);
			mlstTempStaticUserData.push_back(pUserData);

			apContainer->Add(pSubEnt);
		}
	}

	//-----------------------------------------------------------------------

	static bool LoadHpmDds(const tWString& asFile, cHpmDdsImage& aImage)
	{
		FILE *pFile = cPlatform::OpenFile(asFile, _W("rb"));
		if(pFile==NULL) return false;
		std::vector<unsigned char> vData;
		fseek(pFile, 0, SEEK_END);
		long lSize = ftell(pFile);
		fseek(pFile, 0, SEEK_SET);
		if(lSize > 0)
		{
			vData.resize((size_t)lSize);
			if(fread(vData.data(), 1, vData.size(), pFile) != vData.size()) vData.clear();
		}
		fclose(pFile);
		return HpmDecodeUncompressedDds(vData.data(), vData.size(), aImage);
	}

	// World height at height-map coordinates (1 per vertex).
	static float TerrainHeight(const cHpmDdsImage& aHeightMap, float afMaxHeight, float afX, float afZ)
	{
		const int x = (int)std::floor(afX), z = (int)std::floor(afZ);
		const float fx = afX - x, fz = afZ - z;
		const float fTop = aHeightMap.Height24(x, z) * (1 - fx) + aHeightMap.Height24(x + 1, z) * fx;
		const float fBottom = aHeightMap.Height24(x, z + 1) * (1 - fx) + aHeightMap.Height24(x + 1, z + 1) * fx;
		return (fTop * (1 - fz) + fBottom * fz) * afMaxHeight;
	}

	void cWorldLoaderHplMap::CreateUndergrowth(cWorld* apWorld, cResources* apResources, cGraphics* apGraphics,
											   tinyxml2::XMLElement* apTerrain, const cHpmDdsImage& aHeightMap)
	{
		const float fMaxHeight = GetAttributeFloat(apTerrain, "MaxHeight", 1);
		auto undergrowth = std::make_unique<cUndergrowth>(apWorld, apGraphics);
		undergrowth->Load(apTerrain, apResources, (float)aHeightMap.mlWidth, (float)aHeightMap.mlHeight,
						  GetAttributeFloat(apTerrain, "UnitSize", 1),
						  [&](float afX, float afZ) { return TerrainHeight(aHeightMap, fMaxHeight, afX, afZ); });
		apWorld->SetUndergrowth(std::move(undergrowth));
	}

	// SOMA terrain: a square height map centred on the world origin
	// (X.hpm_Terrain_heightmap.dds, 24 bit height in 0..MaxHeight) and up to N
	// blend layers (X.hpm_Terrain_blendlayer_N.dds), each weighting 4 materials
	// through its R,G,B,A channels. There is no terrain shader yet, so each
	// GeometryPatchSize patch is a static mesh that uses its dominant material.
	void cWorldLoaderHplMap::CreateTerrain(	tinyxml2::XMLElement* apXmlContents, tMeshEntityList& alstMeshEntities,
											cRenderableContainer_BoxTree *apContainer)
	{
		tinyxml2::XMLElement* pTerrain = apXmlContents->FirstChildElement("Terrain");
		const bool bFastLoad = (mlCurrentFlags & eWorldLoadFlag_FastStaticLoad) != 0;
		std::vector<cHpmTerrainPatch> vPatches;
		cHpmDdsImage heightMap;
		if(BuildHpmTerrain(mpResources, mpGraphics, pTerrain, msCurrentMapFile, bFastLoad, vPatches, &heightMap)==false) return;

		if(bFastLoad==false)
		{
			const float fMaxHeight = GetAttributeFloat(pTerrain, "MaxHeight", 1);
			CreateUndergrowth(mpCurrentWorld, mpResources, mpGraphics, pTerrain, heightMap);

			CreateTerrainDecals(pTerrain, [&](float afX, float afZ) {
				const float fUnit = GetAttributeFloat(pTerrain, "UnitSize", 1);
				return TerrainHeight(heightMap, fMaxHeight, afX / fUnit + heightMap.mlWidth * 0.5f, afZ / fUnit + heightMap.mlHeight * 0.5f);
			});
		}

		for(const cHpmTerrainPatch& patch : vPatches)
		{
			cMesh *pMesh = patch.mpMesh;
			const tString& sName = pMesh->GetName();
			cMeshEntity* pMeshEntity = new cMeshEntity(sName, pMesh,
															mpResources->GetMaterialManager(),
															mpResources->GetMeshManager(),
															mpResources->GetAnimationManager());
			pMeshEntity->SetRenderFlagBit(eRenderableFlag_ShadowCaster, true);

			// Collision: one static body per patch. Letting the static
			// combiner merge patches builds one Newton polygon soup per leaf,
			// and a large terrain overflows Newton's AABB tree builder.
			iCollideShape *pShape = mpCurrentPhysicsWorld->CreateMeshShape(pMesh->GetSubMesh(0)->GetVertexBuffer());
			iPhysicsBody *pBody = mpCurrentPhysicsWorld->CreateBody(sName, pShape);
			pBody->SetMass(0);
			pBody->SetBlocksLight(true);
			if(patch.msPhysicsMaterial!="")
			{
				iPhysicsMaterial *pPhysicsMat = mpCurrentPhysicsWorld->GetMaterialFromName(patch.msPhysicsMaterial);
				if(pPhysicsMat) pBody->SetMaterial(pPhysicsMat);
			}
			mlstStaticMeshBodies.push_back(pBody);
			mlStaticMeshBodiesCreated++;
			mpCurrentWorld->AddTerrainBody(pBody);
			mpCurrentWorld->SetTerrainMaterial(pMesh->GetSubMesh(0)->GetMaterial());

			AddStaticMeshEntity(pMeshEntity, false, alstMeshEntities, apContainer, eDecalReceiver_Static | eDecalReceiver_Terrain);
		}
	}

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::CreateTerrainDecals(tinyxml2::XMLElement* apTerrain, const std::function<float(float, float)>& afHeight)
	{
		tinyxml2::XMLElement* pSections = apTerrain->FirstChildElement("Sections");
		if(pSections==NULL) return;

		int lCount = 0;
		for(auto* pSection = pSections->FirstChildElement("Section"); pSection; pSection = pSection->NextSiblingElement("Section"))
		{
			std::map<int, tString> mapFiles; // indices belong to their Section
			tinyxml2::XMLElement* pFiles = pSection->FirstChildElement("FileIndex_TerrainDecals");
			for(auto* pFile = pFiles ? pFiles->FirstChildElement("File") : NULL; pFile; pFile = pFile->NextSiblingElement("File"))
				mapFiles[GetAttributeInt(pFile, "Id", -1)] = HpmNormalizeResourcePath(GetAttributeString(pFile, "Path", ""));

			tinyxml2::XMLElement* pDecals = pSection->FirstChildElement("Decals");
			for(auto* pElem = pDecals ? pDecals->FirstChildElement("TDecal") : NULL; pElem; pElem = pElem->NextSiblingElement("TDecal"))
			{
				auto fileIt = mapFiles.find(GetAttributeInt(pElem, "FileIndex", -1));
				if(fileIt == mapFiles.end()) continue;

				const cVector2f vPos = GetAttributeVector2f(pElem, "Position", 0), vSize = GetAttributeVector2f(pElem, "Size", 1);
				const float fAngle = GetAttributeFloat(pElem, "Angle", 0);
				const float fCos = std::cos(fAngle), fSin = std::sin(fAngle);

				// Retail paints the quad into the terrain texture; here a box
				// that spans the ground under it.
				float fMin = 1e9f, fMax = -1e9f;
				for(int i=0; i<25; ++i)
				{
					const float x = ((i % 5) * 0.25f - 0.5f) * vSize.x, z = ((i / 5) * 0.25f - 0.5f) * vSize.y;
					const float y = afHeight(vPos.x + fCos * x - fSin * z, vPos.y + fSin * x + fCos * z);
					fMin = cMath::Min(fMin, y);
					fMax = cMath::Max(fMax, y);
				}

				cDecal* pDecal = mpCurrentWorld->CreateDecal(GetAttributeString(pElem, "Name"), fileIt->second,
															 GetAttributeColor(pElem, "Color", cColor(1, 1)), cVector2l(1, 1));
				if(pDecal==NULL) continue;
				pDecal->SetCurrentSubDiv(GetAttributeInt(pElem, "CurrentUVSubDiv", 0));
				pDecal->SetReceiverMask(eDecalReceiver_Terrain);
				pDecal->SetUniqueID(GetAttributeInt(pElem, "ID", -1));
				// Decal boxes map u to -X and v to -Z, terrain decals to +X and +Z.
				const float fHeight = fMax - fMin + 1.0f;
				pDecal->SetWorldMatrix(cMatrixf(-fCos * vSize.x, 0,        fSin * vSize.y, 0,
												0,               fHeight,  0,              0,
												-fSin * vSize.x, 0,       -fCos * vSize.y, 0,
												0,               0,        0,              1));
				pDecal->SetPosition(cVector3f(vPos.x, (fMin + fMax) * 0.5f, vPos.y));
				++lCount;
			}
		}
		if(lCount) HPL_Info("Resources", "  Terrain decals: %d", lCount);
	}

	//-----------------------------------------------------------------------

	bool cWorldLoaderHplMap::BuildHpmTerrain(cResources* apResources, cGraphics* apGraphics,
											 tinyxml2::XMLElement* apTerrain, const tWString& asMapFile,
											 bool abFastLoad, std::vector<cHpmTerrainPatch>& avPatches,
											 cHpmDdsImage* apHeightMap)
	{
		tinyxml2::XMLElement* pTerrain = apTerrain;
		if(pTerrain==NULL || GetAttributeBool(pTerrain, "Active", false)==false) return false;

		const float fMaxHeight = GetAttributeFloat(pTerrain, "MaxHeight", 1);
		const float fUnitSize = GetAttributeFloat(pTerrain, "UnitSize", 1);
		const int lPatchQuads = cMath::Max(GetAttributeInt(pTerrain, "GeometryPatchSize", 32), 1);

		cHpmDdsImage heightMap;
		tWString sHeightFile = asMapFile + _W("_Terrain_heightmap.dds");
		if(LoadHpmDds(sHeightFile, heightMap)==false)
		{
			HPL_Error("Resources", false, "Could not load terrain height map '%s'", cString::To8Char(sHeightFile).c_str());
			return false;
		}

		//////////////////////////////
		// Materials: slot 0 is the base material, then 4 per blend layer.
		struct cTerrainMaterial { tString msFile; float mfTile; int mlLayer; int mlChannel;
								  float mfFadeStart; cVector3f mvDetailAmount; };
		std::vector<cTerrainMaterial> vMaterials;
		vMaterials.push_back({GetAttributeString(pTerrain, "BaseMaterialFile", ""),
							  GetAttributeFloat(pTerrain, "BaseMaterialTileAmount", 1), -1, -1,
							  GetAttributeFloat(pTerrain, "BaseMaterialStartFadeValue", 0),
							  GetAttributeVector3f(pTerrain, "BaseMaterialDetailTextureAmount", 0)});

		std::vector<cHpmDdsImage> vBlendLayers;
		tinyxml2::XMLElement* pLayers = pTerrain->FirstChildElement("BlendLayers");
		for(tinyxml2::XMLElement* pLayer = pLayers ? pLayers->FirstChildElement("BlendLayer") : NULL; pLayer;
			pLayer = pLayer->NextSiblingElement("BlendLayer"))
		{
			int lLayer = (int)vBlendLayers.size();
			vBlendLayers.push_back(cHpmDdsImage());
			tWString sLayerFile = asMapFile + _W("_Terrain_blendlayer_") + cString::To16Char(cString::ToString(lLayer)) + _W(".dds");
			if(LoadHpmDds(sLayerFile, vBlendLayers.back())==false) continue;

			int lChannel = 0;
			for(tinyxml2::XMLElement* pMat = pLayer->FirstChildElement("Material"); pMat && lChannel < 4;
				pMat = pMat->NextSiblingElement("Material"), ++lChannel)
			{
				tString sFile = GetAttributeString(pMat, "File", "");
				if(sFile=="") continue;
				vMaterials.push_back({sFile, GetAttributeFloat(pMat, "TileAmount", 1), lLayer, lChannel,
									  GetAttributeFloat(pMat, "StartFadeValue", 0),
									  GetAttributeVector3f(pMat, "DetailTextureAmount", 0)});
			}
		}

		const int lSize = heightMap.mlWidth;
		const int lSizeZ = heightMap.mlHeight;
		const float fHalfX = lSize * 0.5f, fHalfZ = lSizeZ * 0.5f;
		auto WorldHeight = [&](int x, int z) { return heightMap.Height24(x, z) * fMaxHeight; };
		auto LayerWeight = [&](const cTerrainMaterial& aMat, int x, int z) {
			const cHpmDdsImage& layer = vBlendLayers[aMat.mlLayer];
			if(layer.mlWidth == 0) return 0.0f;
			int lx = (int)((x + 0.5f) * layer.mlWidth / lSize);
			int lz = (int)((z + 0.5f) * layer.mlHeight / lSizeZ);
			return layer.Channel(lx, lz, aMat.mlChannel);
		};

		//////////////////////////////
		// Terrain composite material: the GPU blends the painted layers per
		// pixel (MaterialTerrain.slang). The individual materials are only
		// loaded for their textures and physics materials.
		const bool bFastLoad = abFastLoad;
		std::vector<tString> vPhysicsMaterials(vMaterials.size());
		SharedResourceHandle<cMaterial> terrainMaterial;
		if(bFastLoad==false)
		{
			std::vector<cTerrainMaterialDesc> vDescs(vMaterials.size());
			for(size_t m = 0; m < vMaterials.size(); ++m)
			{
				const cTerrainMaterial& mat = vMaterials[m];
				vDescs[m] = {mat.msFile, mat.mfTile, mat.mfFadeStart, mat.mvDetailAmount,
							 mat.mlLayer < 0 ? -1 : mat.mlLayer * 4 + mat.mlChannel};
			}
			terrainMaterial = CreateTerrainMaterial(apResources, apGraphics, asMapFile, pTerrain, vDescs,
													vBlendLayers, lSize, lSizeZ, fUnitSize, vPhysicsMaterials);
		}

		int lPatches = 0;
		for(int pz = 0; pz < lSizeZ - 1; pz += lPatchQuads)
		{
			for(int px = 0; px < lSize - 1; px += lPatchQuads)
			{
				int lQuadsX = cMath::Min(lPatchQuads, lSize - 1 - px);
				int lQuadsZ = cMath::Min(lPatchQuads, lSizeZ - 1 - pz);

				//////////////////////////////
				// Dominant material over the patch
				std::vector<float> vWeights(vMaterials.size(), 0.0f);
				for(int z = pz; z <= pz + lQuadsZ; z += 2)
				{
					for(int x = px; x <= px + lQuadsX; x += 2)
					{
						float fSum = 0;
						for(size_t m = 1; m < vMaterials.size(); ++m)
						{
							float fW = LayerWeight(vMaterials[m], x, z);
							vWeights[m] += fW;
							fSum += fW;
						}
						vWeights[0] += cMath::Max(0.0f, 1.0f - fSum);
					}
				}
				size_t lBest = 0;
				for(size_t m = 0; m < vMaterials.size(); ++m)
				{
					if(vMaterials[lBest].msFile=="" || (vMaterials[m].msFile!="" && vWeights[m] > vWeights[lBest])) lBest = m;
				}
				const cTerrainMaterial& material = vMaterials[lBest];
				if(material.msFile=="" && !terrainMaterial) continue;
				tString sMaterial = material.msFile;
				if(bFastLoad)
					sMaterial = apResources->GetMeshManager()->GetFastloadMaterial();
				// With the composite every patch shares it and the vertex UV is
				// world xz (each layer applies its own tile); the dominant
				// material only picks the patch's physics material.
				const float fUvMul = terrainMaterial ? 1.0f : material.mfTile;

				//////////////////////////////
				// Geometry (world space)
				int lVtxX = lQuadsX + 1, lVtxZ = lQuadsZ + 1;
				cVertexBuffer* pVtxBuffer = new cVertexBuffer(eVertexBufferType_Hardware, eVertexBufferDrawType_Tri,
															  eVertexBufferUsageType_Static, lVtxX * lVtxZ, lQuadsX * lQuadsZ * 6);
				pVtxBuffer->CreateElementArray(eVertexBufferElement_Position,eVertexBufferElementFormat_Float,4);
				pVtxBuffer->CreateElementArray(eVertexBufferElement_Normal,eVertexBufferElementFormat_Float,3);
				pVtxBuffer->CreateElementArray(eVertexBufferElement_Color0,eVertexBufferElementFormat_Float,4);
				pVtxBuffer->CreateElementArray(eVertexBufferElement_Texture0,eVertexBufferElementFormat_Float,3);

				for(int z = pz; z < pz + lVtxZ; ++z)
				{
					for(int x = px; x < px + lVtxX; ++x)
					{
						cVector3f vPos((x - fHalfX) * fUnitSize, WorldHeight(x, z), (z - fHalfZ) * fUnitSize);
						cVector3f vNormal(	WorldHeight(x-1, z) - WorldHeight(x+1, z), 2.0f * fUnitSize,
											WorldHeight(x, z-1) - WorldHeight(x, z+1));
						vNormal.Normalize();
						pVtxBuffer->AddVertexVec3f(eVertexBufferElement_Position, vPos);
						pVtxBuffer->AddVertexVec3f(eVertexBufferElement_Normal, vNormal);
						pVtxBuffer->AddVertexColor(eVertexBufferElement_Color0, cColor(1,1));
						pVtxBuffer->AddVertexVec3f(eVertexBufferElement_Texture0,
												   cVector3f(vPos.x * fUvMul, vPos.z * fUvMul, 0));
					}
				}
				for(int z = 0; z < lQuadsZ; ++z)
				{
					for(int x = 0; x < lQuadsX; ++x)
					{
						for(unsigned int index : HpmTerrainQuadIndices(z * lVtxX + x, lVtxX))
							pVtxBuffer->AddIndex(index);
					}
				}
				pVtxBuffer->Compile(eVertexCompileFlag_CreateTangents);

				tString sName = "Terrain_" + cString::ToString(px) + "_" + cString::ToString(pz);
				cMesh *pMesh = new cMesh(sName, _W(""), apResources->GetMaterialManager(), apResources->GetAnimationManager());
				pMesh->AddReference();
				cSubMesh *pSubMesh = pMesh->CreateSubMesh("Main");
				if(terrainMaterial)
				{
					pSubMesh->SetMaterial(terrainMaterial);
					pSubMesh->SetMaterialName(terrainMaterial->GetName());
				}
				else
				{
					pSubMesh->SetMaterial(apResources->GetMaterialManager()->CreateMaterial(sMaterial));
					pSubMesh->SetMaterialName(material.msFile);
				}
				pSubMesh->SetVertexBuffer(pVtxBuffer);

				tString sPhysicsMaterial = vPhysicsMaterials[lBest];
				cMaterial *pMaterial = pSubMesh->GetMaterial();
				if(sPhysicsMaterial=="" && pMaterial && !terrainMaterial)
					sPhysicsMaterial = pMaterial->GetPhysicsMaterial();
				avPatches.push_back({pMesh, sPhysicsMaterial});
				++lPatches;
			}
		}

		HPL_Info("Resources", "  Terrain: %dx%d height map, %d patches, %d materials, %s", lSize, lSizeZ, lPatches, (int)vMaterials.size(),
			terrainMaterial ? "blended" : "dominant material per patch");
		if(apHeightMap) *apHeightMap = std::move(heightMap);
		return avPatches.empty()==false;
	}

	//-----------------------------------------------------------------------

	// Blend-layer weights (B,G,R,A .dds pixels) as an RGBA texture.
	static SharedResourceHandle<Image> CreateTerrainBlendImage(cResources* apResources, const cHpmDdsImage& aLayer,
															   const tString& asName)
	{
		if(aLayer.mlWidth <= 0 || aLayer.mlHeight <= 0) return {};
		cBitmap bitmap;
		bitmap.CreateData(cVector3l(aLayer.mlWidth, aLayer.mlHeight, 1), ePixelFormat_RGBA, 0, 0);
		unsigned char* pDst = bitmap.GetData(0, 0)->mpData;
		for(int y = 0; y < aLayer.mlHeight; ++y)
		{
			for(int x = 0; x < aLayer.mlWidth; ++x)
			{
				unsigned char* pPixel = &pDst[((size_t)y * aLayer.mlWidth + x) * 4];
				for(int c = 0; c < 4; ++c)
					pPixel[c] = (unsigned char)std::lround(aLayer.Channel(x, y, c) * 255.0f);
			}
		}
		Image::SingleImage single = {};
		single.image.emplace();
		cTexture::BitmapLoadOptions opts = {};
		opts.use_mipmaps = false;
		opts.generate_mipmaps = false;
		opts.sRGB = false;
		if(!single.image->LoadBitmap(RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_FRAGMENT, bitmap, opts))
		{
			HPL_Error("Resources", false, "Couldn't create terrain blend texture '%s'", asName.c_str());
			return {};
		}
		single.image->setDebugName(asName.c_str());
		SharedResourceHandle<Image> image = AdoptStandaloneImage(new Image(std::move(single)));
		apResources->GetTextureManager()->RegisterRuntimeImage(image.Get());
		return image;
	}

	SharedResourceHandle<cMaterial> cWorldLoaderHplMap::CreateTerrainMaterial(
		cResources* apResources, cGraphics* apGraphics, const tWString& asMapFile,
		tinyxml2::XMLElement* apTerrain, const std::vector<cTerrainMaterialDesc>& avMaterials,
		const std::vector<cHpmDdsImage>& avBlendLayers, int alSize, int alSizeZ, float afUnitSize,
		std::vector<tString>& avPhysicsMaterials)
	{
		cMaterialManager* pMatMgr = apResources->GetMaterialManager();

		// Load each material for its textures and physics material. The layer
		// textures are kept by the composite's own image handles, so these
		// materials are released when this function returns.
		std::vector<SharedResourceHandle<cMaterial>> vLoaded(avMaterials.size());
		for(size_t m = 0; m < avMaterials.size(); ++m)
		{
			if(avMaterials[m].msFile=="") continue;
			vLoaded[m] = pMatMgr->CreateMaterial(avMaterials[m].msFile);
			if(vLoaded[m]) avPhysicsMaterials[m] = vLoaded[m]->GetPhysicsMaterial();
		}
		if(avMaterials.empty() || !vLoaded[0])
		{
			HPL_Warning("Resources", false, "Terrain has no base material; using the dominant material per patch");
			return {};
		}
		cMaterial* pBase = vLoaded[0].Get();

		tString sName = "terrain_composite_" + cString::To8Char(cString::GetFileNameW(asMapFile));
		SharedResourceHandle<cMaterial> composite = pMatMgr->CreateCustomMaterial(sName, MaterialID::SolidDiffuse);
		if(!composite) return {};
		MaterialDiffuseSolid* pSolid = std::get_if<MaterialDiffuseSolid>(&composite->Data());
		if(pSolid == NULL) return {};

		auto CopyImage = [](cMaterial* apMat, eMaterialTexture aType) -> SharedResourceHandle<Image> {
			SharedResourceHandle<Image>* pSlot = apMat ? apMat->SlotForTexture(aType) : NULL;
			return pSlot ? *pSlot : SharedResourceHandle<Image>();
		};
		// Base layer = the composite's own textures, which is what renderers
		// that do not know terrain draw.
		pSolid->m_diffuse = CopyImage(pBase, eMaterialTexture_Diffuse);
		pSolid->m_nmap = CopyImage(pBase, eMaterialTexture_NMap);
		pSolid->m_specular = CopyImage(pBase, eMaterialTexture_Specular);
		composite->SetPhysicsMaterial(pBase->GetPhysicsMaterial());

		auto terrain = std::make_shared<MaterialTerrainData>();
		terrain->m_baseTile = avMaterials[0].mfTile;
		terrain->m_baseDetailAmount = avMaterials[0].mvDetailAmount;
		const size_t lSlots = std::min<size_t>(avBlendLayers.size() * 4, kTerrainMaxLayers);
		terrain->m_layers.resize(lSlots);
		for(size_t m = 1; m < avMaterials.size(); ++m)
		{
			const cTerrainMaterialDesc& desc = avMaterials[m];
			if(!vLoaded[m] || desc.mlSlot < 0 || (size_t)desc.mlSlot >= lSlots) continue;
			MaterialTerrainLayer& layer = terrain->m_layers[desc.mlSlot];
			layer.m_diffuse = CopyImage(vLoaded[m].Get(), eMaterialTexture_Diffuse);
			layer.m_nmap = CopyImage(vLoaded[m].Get(), eMaterialTexture_NMap);
			layer.m_specular = CopyImage(vLoaded[m].Get(), eMaterialTexture_Specular);
			layer.m_tile = desc.mfTile;
			layer.m_fadeStart = desc.mfFadeStart;
			layer.m_detailAmount = desc.mvDetailAmount;
		}
		for(size_t l = 0; l < avBlendLayers.size() && l < 2; ++l)
			terrain->m_blend[l] = CreateTerrainBlendImage(apResources, avBlendLayers[l],
														  sName + "_blend" + cString::ToString((int)l));

		// The terrain is centred on the origin: height-map vertex x sits at
		// world (x - size/2) * unit, as in the CPU weight lookup above.
		terrain->m_blendUvScale[0] = 1.0f / (afUnitSize * alSize);
		terrain->m_blendUvScale[1] = 1.0f / (afUnitSize * alSizeZ);
		terrain->m_blendUvOffset[0] = (alSize * 0.5f + 0.5f) / alSize;
		terrain->m_blendUvOffset[1] = (alSizeZ * 0.5f + 0.5f) / alSizeZ;

		tinyxml2::XMLElement* pDetails = apTerrain->FirstChildElement("DetailTextures");
		if(pDetails)
		{
			terrain->m_detailFadeStart = GetAttributeFloat(pDetails, "DetailFadeStart", 10);
			terrain->m_detailFadeEnd = GetAttributeFloat(pDetails, "DetailFadeEnd", 20);
			for(tinyxml2::XMLElement* pDetail = pDetails->FirstChildElement("DetailTexture"); pDetail;
				pDetail = pDetail->NextSiblingElement("DetailTexture"))
			{
				int lId = GetAttributeInt(pDetail, "ID", -1);
				tString sFile = GetAttributeString(pDetail, "File", "");
				if(lId < 0 || lId > 2 || sFile=="") continue;
				terrain->m_detail[lId] = apResources->GetTextureManager()->Create2DImage(sFile, true,
										eTextureType_2D, eTextureUsage_Normal, 0, true);
				terrain->m_detailScale[lId] = GetAttributeFloat(pDetail, "Scale", 1);
				if(!terrain->m_detail[lId])
					HPL_Warning("Resources", false, "Couldn't load terrain detail texture '%s'", sFile.c_str());
			}
		}

		// Drawn on steep ground, where the layers' top-down UVs stretch.
		tString sCliffDiffuse = GetAttributeString(apTerrain, "CliffTextureDiffuse", "");
		if(sCliffDiffuse!="")
		{
			terrain->m_cliffScale = GetAttributeFloat(apTerrain, "CliffTextureSize", 1);
			terrain->m_cliffAngleMul = GetAttributeFloat(apTerrain, "CliffTextureFadeAngleMul", 1);
			terrain->m_cliffDiffuse = apResources->GetTextureManager()->Create2DImage(sCliffDiffuse, true,
										eTextureType_2D, eTextureUsage_Normal, 0, true);
			if(!terrain->m_cliffDiffuse)
				HPL_Warning("Resources", false, "Couldn't load terrain cliff texture '%s'", sCliffDiffuse.c_str());

			tString sCliffNMap = GetAttributeString(apTerrain, "CliffTextureNMap", "");
			if(sCliffNMap!="")
			{
				terrain->m_cliffNmap = apResources->GetTextureManager()->Create2DImage(sCliffNMap, true);
				if(!terrain->m_cliffNmap)
					HPL_Warning("Resources", false, "Couldn't load terrain cliff normal map '%s'", sCliffNMap.c_str());
			}
		}

		pSolid->m_terrain = terrain;
		composite->IncreaseGeneration();
		return composite;
	}

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::CreateDecal(	tinyxml2::XMLElement* apElement, tMeshEntityList& alstMeshEntities,
											cRenderableContainer_BoxTree *apDecalContainer)
	{
		////////////////////////////////
		//Load Main Properties

		///Properties
		tString sName = GetAttributeString(apElement, "Name");
		cColor decalColor = GetAttributeColor(apElement, "Color", cColor(1,1));
		int lID = GetAttributeInt(apElement, "ID",-1);

		///Material
		tString sMaterial="";
		int lFileNameIdx = GetAttributeInt(apElement, "MaterialIndex",-1);
		if(lFileNameIdx < 0)
		{
			sMaterial = GetAttributeString(apElement, "Material");
		}
		else
		{
			if(lFileNameIdx < (int)mvFileIndices_Decals.size())
			{
				sMaterial = mvFileIndices_Decals[lFileNameIdx];			
			}
			else
			{
				HPL_Error("Resources", false, "Could not load decal '%s'! File index %d is out of bounds!", sName.c_str(), lFileNameIdx);
				return;
			}
			
		}
		
		////////////////////////////////
		// Oriented-box decal. The baked <DecalMesh> is no longer used: the decal
		// volume is rebuilt from the editor's WorldPos/Rotation/Scale (Scale =
		// full box size; box centered on WorldPos). The world owns the cDecal and
		// its material; the renderer packs these into a GPU array + grid and
		// projects them in screen space (no geometry is rasterized here).
		cVector3f vPosition = GetAttributeVector3f(apElement, "WorldPos", 0);
		cVector3f vScale    = GetAttributeVector3f(apElement, "Scale", 1);
		cVector3f vRotation = GetAttributeVector3f(apElement, "Rotation", 0);
		cVector2f vSubDivF  = GetAttributeVector2f(apElement, "SubDiv", cVector2f(1,1));
		cVector2l vSubDiv((int)vSubDivF.x, (int)vSubDivF.y);
		// Selected atlas cell (editor's randomized/authored CurrentSubDiv). The
		// baked mesh carried this in its UVs; the OOB projection re-derives it.
		// The grid it indexes is the material's UVSubDivs when the material has
		// one (World BuildDecal); vSubDiv is only the fallback.
		int lCurrentSubDiv = GetAttributeInt(apElement, "CurrentSubDiv", 0);

		// Receiver filter (was edit-time IsAffectedByDecal clipping). The
		// projection shader tests the hit object's category against this mask.
		int lReceiverMask = 0;
		if(GetAttributeBool(apElement, "OnStatic", true))    lReceiverMask |= eDecalReceiver_Static;
		if(GetAttributeBool(apElement, "OnPrimitive", true)) lReceiverMask |= eDecalReceiver_Primitive;
		if(GetAttributeBool(apElement, "OnEntity", true))    lReceiverMask |= eDecalReceiver_Entity;

		cDecal* pDecal = mpCurrentWorld->CreateDecal(sName, sMaterial, decalColor, vSubDiv);
		if(pDecal == NULL)
			return;

		pDecal->SetCurrentSubDiv(lCurrentSubDiv);
		pDecal->SetReceiverMask(lReceiverMask);
		pDecal->SetUniqueID(lID);
		pDecal->SetWorldMatrix(cMath::MatrixMul(cMath::MatrixRotate(vRotation, eEulerRotationOrder_XYZ),
												cMath::MatrixScale(vScale)));
		pDecal->SetPosition(vPosition);
	}
	
	//-----------------------------------------------------------------------

	static cMeshEntity* GetAndRemoveMeshEntity(tMeshEntityList& alstMeshEntities, int alID)
	{
		for(tMeshEntityListIt it = alstMeshEntities.begin(); it != alstMeshEntities.end(); ++it)
		{
			cMeshEntity *pEntity = *it;
			if(pEntity->GetUniqueID() == alID)
			{
				alstMeshEntities.erase(it);
				return pEntity;
			}
		}
		return NULL;
	}

	void cWorldLoaderHplMap::CreateStaticObjectCombo(	tinyxml2::XMLElement* apElement, tMeshEntityList& alstMeshEntities,
														cRenderableContainer_BoxTree *apContainer)
	{
		tMeshEntityList lstCombineMeshes;
		tRenderableList lstCombineSubMeshes;

		////////////////////////////
		// Get the list of Ids
		int lGroupID =  GetAttributeInt(apElement, "ID", -1);
		tString sObjIds = GetAttributeString(apElement, "ObjIds","");
		tIntVec vObjIds;
		cString::GetIntVec(sObjIds, vObjIds);

		////////////////////////////
		// Iterate object ids
        for(size_t i=0; i<vObjIds.size(); ++i)
		{
			int lID = vObjIds[i];

			///////////////////////////
			//Get the mesh entity
			cMeshEntity *pMeshEnt = GetAndRemoveMeshEntity(alstMeshEntities, lID);
			if(pMeshEnt==NULL)
			{
				HPL_Warning("Resources", false, " Object id %d in group %d does not exist!", lID, lGroupID);
				continue;
			}
		
			lstCombineMeshes.push_back(pMeshEnt);
			for(int i=0; i<pMeshEnt->GetSubMeshEntityNum(); ++i)
			{
				lstCombineSubMeshes.push_back(pMeshEnt->GetSubMeshEntity(i));
			}
		}

		if(lstCombineMeshes.empty()) return;

		////////////////////////////
		// Combine the sub meshes and create meshes and bodies
		CombineAndCreateMeshesAndPhysics(&lstCombineSubMeshes);
		
		////////////////////////////
		// Destroy all the mesh entities
		for(tMeshEntityListIt it = lstCombineMeshes.begin(); it != lstCombineMeshes.end(); ++it)
		{
			cMeshEntity *pMeshEnt = *it;
            
			for(int i=0; i<pMeshEnt->GetSubMeshEntityNum(); ++i)
			{
				apContainer->Remove(pMeshEnt->GetSubMeshEntity(i));
			}
			delete pMeshEnt;
		}
	}
	
	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::LoadEntities(tinyxml2::XMLElement* apXmlContents)
	{
		if(mlCurrentFlags & eWorldLoadFlag_FastEntityLoad)
			mpResources->GetMeshManager()->SetUseFastloadMaterial(true);

		//List that contain light and billboard connections
		tEFL_LightBillboardConnectionList lstLightBillboardListConnections;

		/////////////////////////////////////
		//Iterate all entities in contents
		tinyxml2::XMLElement* pXmlEntities = apXmlContents->FirstChildElement("Entities");
		if(pXmlEntities)
		{
			for(tinyxml2::XMLElement* pXmlEntity = pXmlEntities->FirstChildElement(); pXmlEntity != NULL; pXmlEntity = pXmlEntity->NextSiblingElement())
			{
				CreateLoadedEntity(pXmlEntity, &lstLightBillboardListConnections);
			}
		}

		/////////////////////////////////////
		//Set up light and billboard connections
		for(tEFL_LightBillboardConnectionListIt connIt = lstLightBillboardListConnections.begin(); connIt != lstLightBillboardListConnections.end(); ++connIt)
		{
			cEFL_LightBillboardConnection& lightConnect = *connIt;

			cBillboard *pBB = mpCurrentWorld->GetBillboardFromUniqueID(lightConnect.msBillboardID);
			iLight *pLight = mpCurrentWorld->GetLight(lightConnect.msLightName);

			if(lightConnect.mpParticleSystem)
			{
				if(pLight) pLight->AttachParticleSystem(lightConnect.mpParticleSystem);
				else HPL_Warning("Resources", false, "Light '%s' connected to particle system '%s' does not exist!",
								lightConnect.msLightName.c_str(), lightConnect.mpParticleSystem->GetName().c_str());
				continue;
			}
			if(pBB==NULL) continue;

			// Every light is created regardless of its renderer mask, so a
			// missing one is a genuinely broken reference.
			if(pLight==NULL)
			{
				HPL_Warning("Resources", false, "Light '%s' connected to billboard with id '%d' does not exist!",
						lightConnect.msLightName.c_str(), lightConnect.msBillboardID);
				continue;
			}

			pLight->AttachBillboard(pBB, pBB->GetColor(), pBB->GetBrightness());
		}

		//Set fast entity load
		if(mlCurrentFlags & eWorldLoadFlag_FastEntityLoad)
			mpResources->GetMeshManager()->SetUseFastloadMaterial(false);
	}

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::CreateLoadedEntity(tinyxml2::XMLElement* apElement, tEFL_LightBillboardConnectionList *apLightBillboardList)
	{
		tString sObjectType = apElement->Value();

		//////////////////////////
		//Entity or Area
		if(sObjectType == "Entity" || sObjectType == "Area")
		{
			tString sName = GetAttributeString(apElement, "Name");
			int lID = GetAttributeInt(apElement, "ID");
			bool bActive = GetAttributeBool(apElement, "Active", true);
			cVector3f vPosition = GetAttributeVector3f(apElement, "WorldPos",0);
			cVector3f vScale = GetAttributeVector3f(apElement, "Scale",1);
			cVector3f vRotation = GetAttributeVector3f(apElement, "Rotation",0);

			//Make sure the transform is valid
			if(CheckTransformValidity(sName, vPosition, vRotation, vScale)==false)
			{
				return;
			}

			//////////////////////////
			//Entity or Area
			if(sObjectType == "Entity")
			{
				if(mlCurrentFlags & eWorldLoadFlag_NoGameEntities) return;
				
				LoadEntity(sName,lID,bActive, vPosition, vRotation, vScale,apElement);
			}
			//////////////////////////
			//Area
			else
			{
				if(mlCurrentFlags & eWorldLoadFlag_NoGameEntities) return;
				
				LoadArea(sName,lID,bActive, vPosition, vRotation, vScale,apElement);
			}
		}
		//////////////////////////
		//Fog Area
		else if(sObjectType == "FogArea")
		{
			cEngineFileLoading::LoadFogArea(apElement,"", mpCurrentWorld, true);
		}
		//////////////////////////
		//Light exclusion box
		else if(sObjectType == "LightExclude")
		{
			cEngineFileLoading::LoadLightExclude(apElement,"", mpCurrentWorld);
		}
		//////////////////////////
		//Particle System
		else if(sObjectType == "ParticleSystem")
		{
			cEngineFileLoading::LoadParticleSystem(apElement,"", mpCurrentWorld, apLightBillboardList);
		}
		//////////////////////////
		//Sound
		else if(sObjectType == "Sound")
		{
			cEngineFileLoading::LoadSound(apElement,"", mpCurrentWorld);
		}
		//////////////////////////
		//Billboard
		else if(sObjectType == "Billboard")
		{
			cEngineFileLoading::LoadBillboard(apElement,"", mpCurrentWorld, mpResources, true, apLightBillboardList);
		}
		//////////////////////////
		//Lens flare
		else if(sObjectType == "LensFlare")
		{
			cEngineFileLoading::LoadLensFlare(apElement,"", mpCurrentWorld, mpResources);
		}
		//////////////////////////
		//Light
		else if(cString::GetLastStringPos(sObjectType,"Light")>0)
		{
			if(mlCurrentFlags & eWorldLoadFlag_NoLights) return;

			cEngineFileLoading::LoadLight(apElement,"", mpCurrentWorld, mpResources, true);
		}
		//////////////////////////
		// Unknown
		else
		{
			HPL_Error("Resources", false, "Unknown entity type '%s'", sObjectType.c_str());
			return;
		}
	}

	//-----------------------------------------------------------------------

	
	void cWorldLoaderHplMap::LoadEntity(const tString& asName, int alID, bool abActive, const cVector3f& avPos, const cVector3f& avRot, const cVector3f& avScale, tinyxml2::XMLElement* apElement)
	{
		cMatrixf mtxTransform = cMath::MatrixRotate(avRot,eEulerRotationOrder_XYZ);
		mtxTransform.SetTranslation(avPos);

		//File name
		tString sFilename;
		int lFileNameIdx = GetAttributeInt(apElement, "FileIndex",-1);
		if(lFileNameIdx < 0)
		{
			sFilename = GetAttributeString(apElement, "Filename");
		}
		else
		{
			if(lFileNameIdx < (int)mvFileIndices_Entities.size())
			{
				sFilename = mvFileIndices_Entities[lFileNameIdx];			
			}
			else
			{
				HPL_Error("Resources", false, "Could not load entity '%s'!\n File index %d is out of bounds!", asName.c_str(), lFileNameIdx);
				return;
			}
			
		}

		//User variables
		cResourceVarsObject userVars;
		tinyxml2::XMLElement *pUserVarsElem = apElement->FirstChildElement("UserVariables");
		if(pUserVarsElem) userVars.LoadVariables(pUserVarsElem);

		//HPL3 per-instance skeleton pose: 7 floats per skeleton bone (quat w x y z, local pos).
		tinyxml2::XMLElement *pPoseElem = apElement->FirstChildElement("Pose");
		if(pPoseElem && pPoseElem->GetText())
		{
			userVars.SetUserVariable(kEntityPoseVarName, pPoseElem->GetText());
			userVars.SetUserVariable(kEntityPoseHashVarName, GetAttributeString(pPoseElem, "Hash"));
		}
		
        //Create in world
		bool bSkipNonStatic = (mlCurrentFlags & eWorldLoadFlag_NoDynamicGameEntities)!=0;
		mpCurrentWorld->CreateEntity(asName, mtxTransform, sFilename,alID, abActive, avScale, &userVars, bSkipNonStatic);
	}

	//-----------------------------------------------------------------------

	void cWorldLoaderHplMap::LoadArea(const tString& asName, int alID, bool abActive,const cVector3f& avPos, const cVector3f& avRot,const cVector3f& avScale, tinyxml2::XMLElement* apElement)
	{
		cMatrixf mtxTransform = cMath::MatrixRotate(avRot,eEulerRotationOrder_XYZ);
		mtxTransform.SetTranslation(avPos);

        tString sType = GetAttributeString(apElement, "AreaType","");

		iAreaLoader *pLoader  = mpResources->GetAreaLoader(sType);
		if(pLoader==NULL) return;

		//Skip any dynamic area if a flag is set.
		if( (mlCurrentFlags & eWorldLoadFlag_NoDynamicGameEntities)!=0 && pLoader->GetCreatesStaticArea()==false) return;

		//Load variables
		tinyxml2::XMLElement *pVarRootElem = apElement->FirstChildElement("UserVariables");
		if(pVarRootElem) pLoader->LoadVariables(pVarRootElem);

		//Create the area
		pLoader->Load(asName,alID, abActive,avScale,mtxTransform,mpCurrentWorld);
	}

	//-----------------------------------------------------------------------
	
	bool cWorldLoaderHplMap::CheckTransformValidity(const tString& asName, const cVector3f& avPos, const cVector3f& avRot, const cVector3f& avScale)
	{
		if(cMath::Abs(avPos.x)>10000.0f || cMath::Abs(avPos.y)>10000.0f || cMath::Abs(avPos.z)>10000.0f)
		{
			HPL_Warning("Resources", false, "The object %s has an invalid position: (%s)!", asName.c_str(), avPos.ToString().c_str());
			return false;
		}
		return true;
	}

	//-----------------------------------------------------------------------
}
