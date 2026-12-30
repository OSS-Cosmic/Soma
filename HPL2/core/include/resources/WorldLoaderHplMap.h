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

#ifndef HPL_WORLD_LOADER_HPL_MAP_H
#define HPL_WORLD_LOADER_HPL_MAP_H

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>
#include "resources/WorldLoader.h"

#include "resources/ResourcesTypes.h"
#include "resources/ResourceBase.h"
#include "scene/SceneTypes.h"
#include "scene/Decal.h"
#include "graphics/GraphicsTypes.h"
#include "physics/PhysicsTypes.h"

namespace tinyxml2 { class XMLElement; class XMLDocument; }

namespace hpl {

	class iEntity3D;
	class iPhysicsWorld;
	class cRenderableContainer_BoxTree;
	class cSubMeshEntity;
	class iPhysicsMaterial;
	class cResourceVarsObject;
	class iPhysicsBody;
	class cWorld;
	class cMesh;
	class cQuaternion;
	class cMaterial;
	class cResources;
	class cGraphics;
	struct cHpmDdsImage;

	// One terrain geometry patch built by cWorldLoaderHplMap::BuildHpmTerrain:
	// a world-space mesh (one reference, owned by the caller) and the physics
	// material of its dominant terrain material ("" for none).
	struct cHpmTerrainPatch {
		cMesh* mpMesh = nullptr;
		tString msPhysicsMaterial;
	};

	// One terrain material as read from the Terrain track: slot = blend layer
	// * 4 + channel (-1 for the base material).
	struct cTerrainMaterialDesc {
		tString msFile;
		float mfTile = 1;
		float mfFadeStart = 0;
		cVector3f mvDetailAmount = cVector3f(0);
		int mlSlot = -1;
	};

	// SOMA per-map tone mapping: GlobalSettings/PostEffects (exposure, key,
	// white cut, colour grading) under apMapData, and the ExposureAreas list
	// under apContents (either may be NULL). Fills apWorld->GetToneMapping().
	// The game's map loader and the level editor both call this, so the editor
	// viewport is graded exactly as the game will be.
	void LoadMapToneMapping(tinyxml2::XMLElement* apMapData, tinyxml2::XMLElement* apContents, cWorld* apWorld);

	//----------------------------------------

#if (defined(__ppc__) || defined(__PPC__)) && !defined(__LP64__)
	// PPC here
	#define MAP_CACHE_FORMAT_MAGIC_NUMBER		0xF4414550
#else
	// Only need to specialize PPC as 64bit and 32bit newton data is the same
	#define MAP_CACHE_FORMAT_MAGIC_NUMBER		0xF441451F
#endif

	// buzer: set it to some arbitrary large number so it won't interfere with other source mods
	// Rebuild caches containing unnormalized, scaled normals/tangents whose
	// signed-byte encoding could overflow (notably the Transept floor emblem).
	// 219676932: per static mesh TwoSidedShadow bool after CastShadows.
	// 219676933: +per-mesh ColorMul/IllumColor.
	// 219676936: upward-facing terrain triangles.
	// 219676937: detail mesh RotationQuat/DetailRadius (older caches baked
	//            detail meshes unrotated and unscaled).
	// 219676938: terrain patches share one blended composite material with
	//            world-xz UVs.
	// 219676939: static objects take their bodies from the .ent beside the mesh.
	#define MAP_CACHE_FORMAT_VERSION			219676940
	
	//----------------------------------------
	
	class cHplMapStaticUserData
	{
	public:
		cVector3f mvScale;
		bool mbCollides;
		bool mbCharCollider;
		bool mbCombine;
		bool mbVisible;
		// eDecalReceiver bit of what this object is (static object, primitive
		// or terrain). Objects only combine with the same category.
		int mlDecalCategory = 0;
	};

	typedef std::vector<cHplMapStaticUserData*> tHplMapStaticUserDataList;
	typedef tHplMapStaticUserDataList::iterator tHplMapStaticUserDataListIt;

	
	//----------------------------------------
	
	class cHplMapPhysicsObject
	{
	public:
		cSubMeshEntity *mpObject;
		iPhysicsMaterial *mpPhysicsMaterial;
		cHplMapStaticUserData *mpUserData;
		bool mbCharCollider;
	};

	//----------------------------------------

	class cHplMapShape
	{
	public:
		eCollideShapeType mType;
		cVector3f mvSize;
		cMatrixf m_mtxOffset;
	};

	typedef std::vector<cHplMapShape*> tHplMapShapeVec;
	typedef tHplMapShapeVec::iterator tHplMapShapeVecIt;

	//----------------------------------------
	
	class cHplMapShapeBody
	{
	public:
		cHplMapShapeBody();
		~cHplMapShapeBody();

		tString msMaterial;
		bool mbCharCollider = false; // collides with characters only
		bool mbCollideCharacter = true;
		bool mbBlocksLight = true;
		bool mbBlocksSound = false;
		cMatrixf m_mtxTransform;
		
		tHplMapShapeVec mvColliders;
	};
	
	typedef std::vector<cHplMapShapeBody*> tHplMapShapeBodyList;
	typedef tHplMapShapeBodyList::iterator tHplMapShapeBodyListIt;

	//----------------------------------------

	
	//-------------------------------------------------------


	class cWorldLoaderHplMap : public iWorldLoader
	{
	public:
		cWorldLoaderHplMap();
		~cWorldLoaderHplMap();

			
		cWorld* LoadWorld(const tWString& asFile, tWorldLoadFlag aFlags);

		/**
		 * World matrix of a SOMA detail mesh instance: rotation from the stored
		 * quaternion, uniform scale = afRadius (instance world bounding radius)
		 * over the mesh's own radius (half-diagonal of its local bounds), then
		 * the position. afRadius <= 0 keeps scale 1.
		 */
		static cMatrixf DetailMeshMatrix(cMesh* apMesh, const cVector3f& avPos, const cQuaternion& aqRot, float afRadius);
		/** The uniform scale part of DetailMeshMatrix. */
		static float DetailMeshScale(cMesh* apMesh, float afRadius);

		/**
		 * Builds a SOMA terrain (the <Terrain> element of a .hpm_Terrain track)
		 * as world-space patch meshes, without a world or physics: the game
		 * loader adds collision, the editor only displays them. asMapFile is
		 * the .hpm path; the height and blend maps sit beside it. Returns false
		 * when the terrain is inactive, missing or has no patches.
		 */
		static bool BuildHpmTerrain(cResources* apResources, cGraphics* apGraphics,
									tinyxml2::XMLElement* apTerrain, const tWString& asMapFile,
									bool abFastLoad, std::vector<cHpmTerrainPatch>& avPatches,
									cHpmDdsImage* apHeightMap = nullptr);

		/**
		 * Scatters a SOMA terrain's plants and small stones and hands them to
		 * apWorld, replacing any it had. aHeightMap is BuildHpmTerrain's.
		 */
		static void CreateUndergrowth(cWorld* apWorld, cResources* apResources, cGraphics* apGraphics,
									  tinyxml2::XMLElement* apTerrain, const cHpmDdsImage& aHeightMap);

	private:
		bool LoadHpmAsHplMap(const tWString& asFile, tinyxml2::XMLDocument& aDoc);
		unsigned long long ApplyMapDeltas(const tWString& asFile, tinyxml2::XMLElement* apXmlMapData);

		void LoadCacheFile(const tWString& asFile);
		void SaveCacheFile(const tWString& asFile);

		void LoadFileIndicies(tinyxml2::XMLElement* apXmlContents);

		void LoadStaticObjects(tinyxml2::XMLElement* apXmlContents);
		void BuildCombinedStaticMeshes(cRenderableContainer_BoxTree *apContainer);
		void CreateStaticObjectEntity(	tinyxml2::XMLElement* apElement, tMeshEntityList& alstMeshEntities,
										cRenderableContainer_BoxTree *apContainer);
		void CreatePrimitive(tinyxml2::XMLElement* apElement, tMeshEntityList& alstMeshEntities,
							cRenderableContainer_BoxTree *apContainer);
		void CreateTerrain(	tinyxml2::XMLElement* apXmlContents, tMeshEntityList& alstMeshEntities,
							cRenderableContainer_BoxTree *apContainer);
		// TDecal elements of the terrain's Sections. afHeight takes world x, z.
		void CreateTerrainDecals(tinyxml2::XMLElement* apTerrain, const std::function<float(float, float)>& afHeight);
		// The per-pixel blended terrain material (null when the base material
		// is missing). Fills avPhysicsMaterials per input material.
		static SharedResourceHandle<cMaterial> CreateTerrainMaterial(cResources* apResources, cGraphics* apGraphics,
							const tWString& asMapFile, tinyxml2::XMLElement* apTerrain,
							const std::vector<cTerrainMaterialDesc>& avMaterials,
							const std::vector<cHpmDdsImage>& avBlendLayers, int alSize, int alSizeZ,
							float afUnitSize, std::vector<tString>& avPhysicsMaterials);
		void AddStaticMeshEntity(cMeshEntity* apMeshEntity, bool abCollides, tMeshEntityList& alstMeshEntities,
								cRenderableContainer_BoxTree *apContainer, int alDecalCategory=eDecalReceiver_Static);
		void CreateDecal(	tinyxml2::XMLElement* apElement, tMeshEntityList& alstMeshEntities,
							cRenderableContainer_BoxTree *apDecalContainer);
		void CreateStaticObjectCombo(tinyxml2::XMLElement* apElement, tMeshEntityList& alstMeshEntities,
									cRenderableContainer_BoxTree *apDecalContainer);

		void IterateLeafNodesAndBuildMeshes(iRenderableContainerNode *apNode);
		void CombineAndCreateMeshesAndPhysics(tRenderableList *apObjectList);
		void CombineObjectsAndCreateMeshEntity(tRenderableVec &avObjects, int alFirstIdx, int alLastIdx);
		void CombineObjectsAndCreatePhysics(std::vector<cHplMapPhysicsObject> &avObjects, int alFirstIdx, int alLastIdx);

		void LoadEntities(tinyxml2::XMLElement* apXmlContents);
		void CreateLoadedEntity(tinyxml2::XMLElement* apElement, tEFL_LightBillboardConnectionList *apLightBillboardList);
		void CreateSubMeshShapeBodies(cSubMeshEntity *apSubEnt, const cMatrixf &a_mtxTransform, const cVector3f& avScale);
		void CreateShapeBody(cHplMapShapeBody* apShapeBody);
		// The bodies of the .ent beside a static mesh, NULL without one.
		tinyxml2::XMLElement* GetStaticEntModelData(const tString& asMeshFile);
		// Returns true if one of them takes over from the mesh's own triangles.
		bool CreateStaticEntBodies(const tString& asMeshFile, const cMatrixf &a_mtxTransform, const cVector3f& avScale);

		void LoadEntity(const tString& asName, int alID, bool abActive,const cVector3f& avPos, const cVector3f& avRot, const cVector3f& avScale, tinyxml2::XMLElement* apElement);
		void LoadArea(const tString& asName, int alID, bool abActive,const cVector3f& avPos, const cVector3f& avRot,const cVector3f& avScale, tinyxml2::XMLElement* apElement);

		bool CheckTransformValidity(const tString& asName, const cVector3f& avPos, const cVector3f& avRot, const cVector3f& avScale);
		
		int mlCombinedMeshNameCount;
		int mlCombinedBodyNameCount;

		bool mbLoadedCache;

		tStringVec mvFileIndices_StaticObjects;
		tStringVec mvFileIndices_Entities;
		tStringVec mvFileIndices_Decals;

		int mlSortingTimeTotal;
		int mlCombineMeshTimeTotal;
		int mlCombineBodyTimeTotal;

		cWorld* mpCurrentWorld;
		iPhysicsWorld *mpCurrentPhysicsWorld;

		std::vector<iPhysicsBody*> mlstStaticMeshBodies;
		tHplMapShapeBodyList mlstStaticShapeBodies;
		std::map<tString, std::unique_ptr<tinyxml2::XMLDocument>> m_mapStaticEntDocs;
		tMeshEntityList mlstStaticMeshEntities;
		
		int mlStaticMeshBodiesCreated;
		int mlStaticMeshEntitiesCreated;

		float *mpShortNegPosFloatTable;
		float *mpByteNegPosFloatTable;
		float *mpBytePosFloatTable;

		tWString msCacheFileExt;

		// Non-zero once .map_delta files have patched the map being loaded; keys
		// the cache file and disables the "ship a prebuilt cache" shortcut, which
		// cannot hold for a patched map.
		unsigned long long mlDeltaHash;

		tWorldLoadFlag mlCurrentFlags;

		// Newest modification date of the files the map was built from; the
		// cache is stale when older than this.
		cDate mMapSourceDate;
		// The .hpm being loaded; terrain sidecar files are named after it.
		tWString msCurrentMapFile;
		tHplMapStaticUserDataList mlstTempStaticUserData;
	};

};
#endif // HPL_WORLD_LOADER_HPL_MAP_H
