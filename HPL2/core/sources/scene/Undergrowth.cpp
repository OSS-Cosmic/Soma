#include "scene/Undergrowth.h"
#include "graphics/Material.h"
#include "graphics/Graphics.h"

#include "graphics/Image.h"
#include "graphics/Mesh.h"
#include "graphics/SubMesh.h"
#include "graphics/VertexBuffer.h"
#include "math/Frustum.h"
#include "math/Math.h"
#include "math/Quaternion.h"
#include "resources/FileSearcher.h"
#include "resources/HpmMapAdapter.h"
#include "resources/MaterialManager.h"
#include "resources/MeshManager.h"
#include "resources/Resources.h"
#include "resources/TextureManager.h"
#include "resources/XmlHelper.h"
#include "scene/World.h"
#include "system/LowLevelSystem.h"
#include "system/String.h"

#include <tinyxml2.h>

#include <algorithm>
#include <map>
#include <sstream>

namespace hpl {

	//-----------------------------------------------------------------------

	bool cUndergrowthMaterial::Load(const tString& asFile, cResources* apResources, cGraphics* apGraphics)
	{
		tinyxml2::XMLDocument doc;
		const tWString& sPath = apResources->GetFileSearcher()->GetFilePath(asFile);
		if(sPath==_W("") || LoadXmlFile(doc, sPath)==false || doc.RootElement()==NULL)
		{
			HPL_Error("Resources", false, "Could not load undergrowth material '%s'", asFile.c_str());
			return false;
		}
		tinyxml2::XMLElement* pRoot = doc.RootElement();

		mRules.mfMaxDensity = GetAttributeFloat(pRoot, "MaxDensity", 1);
		mfAlignToSlope = cMath::Clamp(GetAttributeFloat(pRoot, "AlignToSlopeAmount", 1), 0.0f, 1.0f);
		mvSubDivisions = GetAttributeVector2f(pRoot, "TextureSubDivisions", 1);
		mvSubDivisions.x = cMath::Max(mvSubDivisions.x, 1.0f);
		mvSubDivisions.y = cMath::Max(mvSubDivisions.y, 1.0f);
		mRules.mlSubDivisions = int(mvSubDivisions.x * mvSubDivisions.y);
		const cVector3f vBase = GetAttributeVector3f(pRoot, "BaseSize", 1);
		const cVector3f vMin = GetAttributeVector3f(pRoot, "MinSizeMul", 1), vMax = GetAttributeVector3f(pRoot, "MaxSizeMul", 1);
		const cColor minColor = GetAttributeColor(pRoot, "MinColor", cColor(1, 1)), maxColor = GetAttributeColor(pRoot, "MaxColor", cColor(1, 1));
		for(int i=0; i<3; ++i)
		{
			mRules.mvBaseSize[i] = vBase.v[i];
			mRules.mvMinSizeMul[i] = vMin.v[i];
			mRules.mvMaxSizeMul[i] = vMax.v[i];
			mRules.mvMinColor[i] = minColor.v[i];
			mRules.mvMaxColor[i] = maxColor.v[i];
		}

		//////////////////////////////
		// Material
		mpMaterial = apResources->GetMaterialManager()->CreateCustomMaterial("undergrowth_" + asFile, MaterialID::SolidDiffuse);
		if(!mpMaterial) return false;
		const tString sDiffuse = HpmNormalizeResourcePath(GetAttributeString(pRoot, "DiffuseTex", ""));
		if(MaterialDiffuseSolid* pSolid = std::get_if<MaterialDiffuseSolid>(&mpMaterial->Data()))
			pSolid->m_diffuse = apResources->GetTextureManager()->Create2DImage(sDiffuse, true, eTextureType_2D, eTextureUsage_Normal, 0, true);
		if(!mpMaterial->GetImage(eMaterialTexture_Diffuse))
		{
			HPL_Error("Resources", false, "Undergrowth material '%s' has no texture '%s'", asFile.c_str(), sDiffuse.c_str());
			return false;
		}
		cMaterial::cSway sway;
		sway.mbActive = GetAttributeBool(pRoot, "WindActive", false);
		sway.mfFreq = GetAttributeFloat(pRoot, "WindFreq", 1);
		sway.mfAmplitude = GetAttributeFloat(pRoot, "WindAmplitude", 0.1f);
		sway.mfSpeed = GetAttributeFloat(pRoot, "WindSpeed", 1);
		sway.mvOctaveMuls = GetAttributeVector3f(pRoot, "WindOctaveMuls", sway.mvOctaveMuls);
		mpMaterial->SetSway(sway);
		const float fForceMul = GetAttributeFloat(pRoot, "ForceFieldForceMul", 0);
		mpMaterial->SetForceFieldSway(fForceMul > 0, fForceMul, GetAttributeFloat(pRoot, "MaxForceFieldForce", 0));

		//////////////////////////////
		// Mesh: all parts in one buffer
		const tString sMesh = HpmNormalizeResourcePath(GetAttributeString(pRoot, "BaseMesh", ""));
		cMesh* pMesh = apResources->GetMeshManager()->CreateMesh(sMesh, eMeshLoadFlag_NoMaterial);
		if(pMesh==NULL)
		{
			HPL_Error("Resources", false, "Undergrowth material '%s' has no mesh '%s'", asFile.c_str(), sMesh.c_str());
			return false;
		}
		mpMesh = std::make_unique<cVertexBuffer>(eVertexBufferType_Hardware, eVertexBufferDrawType_Tri, eVertexBufferUsageType_Static);
		mpMesh->CreateElementArray(eVertexBufferElement_Position, eVertexBufferElementFormat_Float, 4);
		mpMesh->CreateElementArray(eVertexBufferElement_Normal, eVertexBufferElementFormat_Float, 3);
		mpMesh->CreateElementArray(eVertexBufferElement_Texture0, eVertexBufferElementFormat_Float, 3);
		mvMeshMin = cVector3f(1e9f);
		mvMeshMax = cVector3f(-1e9f);
		unsigned int lFirstVertex = 0;
		for(int i=0; i<pMesh->GetSubMeshNum(); ++i)
		{
			cSubMesh* pSub = pMesh->GetSubMesh(i);
			cVertexBuffer* pSrc = pSub->GetVertexBuffer();
			if(pSrc==NULL) continue;
			const float* pPos = pSrc->GetFloatArray(eVertexBufferElement_Position);
			const float* pUv = pSrc->GetFloatArray(eVertexBufferElement_Texture0);
			if(pPos==NULL || pUv==NULL) continue;
			const int lPosStride = pSrc->GetElementNum(eVertexBufferElement_Position), lUvStride = pSrc->GetElementNum(eVertexBufferElement_Texture0);
			for(int v=0; v<pSrc->GetVertexNum(); ++v)
			{
				const float *p = pPos + v * lPosStride, *uv = pUv + v * lUvStride;
				const cVector3f vPos = cMath::MatrixMul(pSub->GetLocalTransform(), cVector3f(p[0], p[1], p[2]));
				mpMesh->AddVertexVec3f(eVertexBufferElement_Position, vPos);
				mpMesh->AddVertexVec3f(eVertexBufferElement_Normal, cVector3f(0, 1, 0));
				// Height above the root is the wind weight.
				mpMesh->AddVertexVec3f(eVertexBufferElement_Texture0, cVector3f(uv[0], uv[1], vPos.y));
				mvMeshMin = cMath::Vector3Min(mvMeshMin, vPos);
				mvMeshMax = cMath::Vector3Max(mvMeshMax, vPos);
			}
			for(int n=0; n<pSrc->GetIndexNum(); ++n)
				mpMesh->AddIndex(lFirstVertex + pSrc->GetIndices()[n]);
			lFirstVertex += pSrc->GetVertexNum();
		}
		apResources->GetMeshManager()->Destroy(pMesh);
		if(lFirstVertex==0 || mpMesh->GetIndexNum()==0) return false;
		return mpMesh->Compile(0);
	}

	//-----------------------------------------------------------------------

	cUndergrowthCell::cUndergrowthCell(	cUndergrowth* apOwner, cUndergrowthMaterial* apMaterial, unsigned int alFirst,
										unsigned int alCount, const cVector3f& avMin, const cVector3f& avMax)
		: iRenderable("Undergrowth"), mpOwner(apOwner), mpUndergrowthMaterial(apMaterial), mlFirst(alFirst), mlCount(alCount)
	{
		mbApplyTransformToBV = false;
		mBoundingVolume.SetLocalMinMax(avMin, avMax);
		SetStatic(true);
		SetRenderFlagBit(eRenderableFlag_ShadowCaster, false);
	}

	bool cUndergrowthCell::UpdateGraphicsForViewport(cFrustum* apFrustum, float afFrameTime)
	{
		if(mpOwner->GetWorld()->GetTerrainActive()==false) return false;
		// Nothing past the fade end is visible.
		const cVector3f vPos = apFrustum->GetOrigin();
		float fSqr = 0;
		for(int i=0; i<3; ++i)
		{
			const float fOut = cMath::Max(mBoundingVolume.GetMin().v[i] - vPos.v[i], vPos.v[i] - mBoundingVolume.GetMax().v[i]);
			if(fOut > 0) fSqr += fOut * fOut;
		}
		return fSqr < mpOwner->GetFadeEnd() * mpOwner->GetFadeEnd();
	}

	bool cUndergrowthCell::GetInstanceDraw(cRenderableInstanceDraw& aDraw) const
	{
		RIBuffer* pBuffer = mpOwner->GetInstanceBuffer();
		if(pBuffer==NULL) return false;
		// Vulkan and Metal: an address. D3D12: the byte offset is the low word.
		aDraw.mlHandle = pBuffer->GetShaderResourceHandle(&Interface<cGraphics>::Get()->device) + uint64_t(mlFirst) * sizeof(cUndergrowthInstance);
		aDraw.mlCount = mlCount;
		aDraw.mfSubDivX = mpUndergrowthMaterial->mvSubDivisions.x;
		aDraw.mfSubDivY = mpUndergrowthMaterial->mvSubDivisions.y;
		aDraw.mfFadeStart = mpOwner->GetFadeStart();
		aDraw.mfFadeEnd = mpOwner->GetFadeEnd();
		return true;
	}

	//-----------------------------------------------------------------------

	cUndergrowth::cUndergrowth(cWorld* apWorld, cGraphics* apGraphics)
		: mpWorld(apWorld), mpGraphics(apGraphics) {}

	cUndergrowth::~cUndergrowth()
	{
		if(!mInstanceBuffer.isEmpty()) mpGraphics->graphicsDefer.push(mInstanceBuffer);
	}

	RIBuffer* cUndergrowth::GetInstanceBuffer()
	{
		if(mInstanceBuffer.isEmpty() && mvInstances.empty()==false)
		{
			const uint64_t lSize = mvInstances.size() * sizeof(cUndergrowthInstance);
			RIBuffer buffer = RIBuffer::create(&mpGraphics->device,
				{lSize, RI_BUFFER_USAGE_SHADER_RESOURCE_STORAGE | RI_BUFFER_USAGE_TRANSFER_DST | RI_BUFFER_USAGE_DEVICE_ADDRESS, RI_MEMORY_DEVICE, 0});
			if(buffer.isEmpty()) return NULL;
			buffer.setDebugObjectName(&mpGraphics->device, "Undergrowth instances");
			RIResourceBufferTransaction trans = {};
			trans.target = buffer;
			trans.size = lSize;
			trans.currentState = RI_RESOURCE_STATE_UNDEFINED;
			trans.currentStages = RI_STAGE_NONE;
			trans.postState = RI_RESOURCE_STATE_UNORDERED_ACCESS;
			trans.postStages = RI_STAGE_VERTEX;
			RI_ResourceBeginCopyBuffer(&mpGraphics->device, &mpGraphics->uploader, &trans);
			std::memcpy(trans.mapped.data, mvInstances.data(), lSize);
			RI_ResourceEndCopyBuffer(&mpGraphics->device, &mpGraphics->uploader, &trans);
			mInstanceBuffer = RISharedPointer<RIBuffer>(&mpGraphics->device, buffer);
		}
		return mInstanceBuffer.isEmpty() ? NULL : mInstanceBuffer.Get();
	}

	//-----------------------------------------------------------------------

	void cUndergrowth::Load(tinyxml2::XMLElement* apTerrain, cResources* apResources, float afMapSizeX, float afMapSizeZ,
							float afUnitSize, const std::function<float(float, float)>& afHeight)
	{
		const float fGrid = GetAttributeFloat(apTerrain, "UndergrowthGridSize", 10);
		mfFadeStart = GetAttributeFloat(apTerrain, "UndergrowthFadeStart", 40);
		mfFadeEnd = GetAttributeFloat(apTerrain, "UndergrowthFadeEnd", 50);
		tinyxml2::XMLElement* pSections = apTerrain->FirstChildElement("Sections");
		if(pSections==NULL || fGrid <= 0) return;

		//////////////////////////////
		// Areas. File indices belong to their Section.
		std::vector<cUndergrowthAreaShape> vAreas;
		std::map<tString, int> mapMaterials; // -1 = failed to load
		for(auto* pSection = pSections->FirstChildElement("Section"); pSection; pSection = pSection->NextSiblingElement("Section"))
		{
			std::map<int, tString> mapFiles;
			tinyxml2::XMLElement* pFiles = pSection->FirstChildElement("FileIndex_UndergrowthMaterials");
			for(auto* pFile = pFiles ? pFiles->FirstChildElement("File") : NULL; pFile; pFile = pFile->NextSiblingElement("File"))
				mapFiles[GetAttributeInt(pFile, "Id", -1)] = HpmNormalizeResourcePath(GetAttributeString(pFile, "Path", ""));

			tinyxml2::XMLElement* pList = pSection->FirstChildElement("Undergrowth");
			for(auto* pElem = pList ? pList->FirstChildElement() : NULL; pElem; pElem = pElem->NextSiblingElement())
			{
				auto fileIt = mapFiles.find(GetAttributeInt(pElem, "FileIndex", -1));
				if(fileIt == mapFiles.end()) continue;

				cUndergrowthAreaShape area;
				const tString sType = pElem->Name();
				if(sType=="Circle")
				{
					const cVector2f vCenter = GetAttributeVector2f(pElem, "Center", 0);
					area.mfCenterX = vCenter.x;
					area.mfCenterZ = vCenter.y;
					area.mfRadius = GetAttributeFloat(pElem, "Radius", 0);
				}
				else if(sType=="Polygon")
				{
					for(auto* pPoint = pElem->FirstChildElement("Point"); pPoint; pPoint = pPoint->NextSiblingElement("Point"))
					{
						const cVector2f vPoint = GetAttributeVector2f(pPoint, "Coords", 0);
						area.mvPoints.push_back(vPoint.x);
						area.mvPoints.push_back(vPoint.y);
					}
					if(area.mvPoints.size() < 6) continue;
				}
				else continue;

				auto matIt = mapMaterials.find(fileIt->second);
				if(matIt == mapMaterials.end())
				{
					auto material = std::make_unique<cUndergrowthMaterial>();
					int lIndex = -1;
					if(material->Load(fileIt->second, apResources, mpGraphics))
					{
						lIndex = (int)mvMaterials.size();
						mvMaterials.push_back(std::move(material));
					}
					matIt = mapMaterials.emplace(fileIt->second, lIndex).first;
				}
				if(matIt->second < 0) continue;

				area.mlMaterial = matIt->second;
				area.mbSubtract = cString::ToLowerCase(GetAttributeString(pElem, "BlendType", "Add")) == "sub";
				area.mfFadeBorder = GetAttributeFloat(pElem, "FadeBorder", 1);
				area.mfMaxInfluence = GetAttributeFloat(pElem, "MaxInfluence", 1);
				area.UpdateBounds();
				vAreas.push_back(std::move(area));
			}
		}

		//////////////////////////////
		// Sort the areas into (cell z, cell x, material)
		const float fHalfX = afMapSizeX * afUnitSize * 0.5f, fHalfZ = afMapSizeZ * afUnitSize * 0.5f;
		const int lCellsX = (int)std::ceil(afMapSizeX * afUnitSize / fGrid), lCellsZ = (int)std::ceil(afMapSizeZ * afUnitSize / fGrid);
		std::map<std::array<int, 3>, std::vector<const cUndergrowthAreaShape*>> mapCells;
		for(const cUndergrowthAreaShape& area : vAreas)
		{
			auto cell = [&](float afPos, float afHalf, int alNum) {
				return cMath::Clamp((int)std::floor((afPos + afHalf) / fGrid), 0, alNum - 1);
			};
			for(int z = cell(area.mfMinZ, fHalfZ, lCellsZ); z <= cell(area.mfMaxZ, fHalfZ, lCellsZ); ++z)
				for(int x = cell(area.mfMinX, fHalfX, lCellsX); x <= cell(area.mfMaxX, fHalfX, lCellsX); ++x)
					mapCells[{z, x, area.mlMaterial}].push_back(&area);
		}

		//////////////////////////////
		// Plants
		std::vector<cUndergrowthScatterPlant> vPlants;
		for(const auto& entry : mapCells)
		{
			const int z = entry.first[0], x = entry.first[1];
			cUndergrowthMaterial* pMaterial = mvMaterials[entry.first[2]].get();
			vPlants.clear();
			ScatterUndergrowthCell(x, z, x * fGrid - fHalfX, z * fGrid - fHalfZ, fGrid, pMaterial->mRules, entry.second, vPlants);

			const size_t lFirst = mvInstances.size();
			cVector3f vMin(1e9f), vMax(-1e9f);
			for(const cUndergrowthScatterPlant& plant : vPlants)
			{
				const float fMapX = (plant.mfX + fHalfX) / afUnitSize, fMapZ = (plant.mfZ + fHalfZ) / afUnitSize;
				if(fMapX < 0 || fMapZ < 0 || fMapX > afMapSizeX - 1 || fMapZ > afMapSizeZ - 1) continue;

				cVector3f vNormal(	afHeight(fMapX - 1, fMapZ) - afHeight(fMapX + 1, fMapZ), 2.0f * afUnitSize,
									afHeight(fMapX, fMapZ - 1) - afHeight(fMapX, fMapZ + 1));
				vNormal.Normalize();
				cVector3f vUp = vNormal * pMaterial->mfAlignToSlope + cVector3f(0, 1, 0) * (1.0f - pMaterial->mfAlignToSlope);
				vUp.Normalize();

				// Tilt(up) * yaw as a quaternion. up.y > 0, so the tilt is defined.
				const float fTiltW = std::sqrt((1.0f + vUp.y) * 0.5f), fInv = 0.5f / fTiltW;
				const float fTiltX = vUp.z * fInv, fTiltZ = -vUp.x * fInv;
				const float fYawY = std::sin(plant.mfYaw * 0.5f), fYawW = std::cos(plant.mfYaw * 0.5f);

				cUndergrowthInstance inst = {};
				inst.mvPosition[0] = plant.mfX;
				inst.mvPosition[1] = afHeight(fMapX, fMapZ);
				inst.mvPosition[2] = plant.mfZ;
				inst.mvRotation[0] = fTiltX * fYawW - fTiltZ * fYawY;
				inst.mvRotation[1] = fTiltW * fYawY;
				inst.mvRotation[2] = fTiltZ * fYawW + fTiltX * fYawY;
				inst.mvRotation[3] = fTiltW * fYawW;
				inst.mvUp[0] = vNormal.x;
				inst.mvUp[1] = vNormal.y;
				inst.mvUp[2] = vNormal.z;
				inst.mfSubDivision = (float)plant.mlSubDivision;
				inst.mfRandom = std::fabs(UndergrowthRandom((int)mvInstances.size() * 7 + 3));
				float fReach = 0;
				for(int c=0; c<3; ++c)
				{
					inst.mvSize[c] = plant.mvSize[c];
					// Retail multiplies the authored colour onto the decoded texture as is.
					inst.mvColor[c] = cMath::Max(plant.mvColor[c], 0.0f);
					fReach = cMath::Max(fReach, plant.mvSize[c]);
				}
				fReach *= cMath::Max(pMaterial->mvMeshMin.Length(), pMaterial->mvMeshMax.Length());
				const cVector3f vPos(inst.mvPosition[0], inst.mvPosition[1], inst.mvPosition[2]);
				vMin = cMath::Vector3Min(vMin, vPos - cVector3f(fReach));
				vMax = cMath::Vector3Max(vMax, vPos + cVector3f(fReach));
				mvInstances.push_back(inst);
			}
			const size_t lCount = mvInstances.size() - lFirst;
			if(lCount) mvCells.push_back(std::make_unique<cUndergrowthCell>(this, pMaterial, (unsigned int)lFirst, (unsigned int)lCount, vMin, vMax));
		}

		HPL_Info("Resources", "  Undergrowth: %d areas, %d materials, %d plants in %d cells", (int)vAreas.size(),
				 (int)mvMaterials.size(), (int)mvInstances.size(), (int)mvCells.size());
	}
}
