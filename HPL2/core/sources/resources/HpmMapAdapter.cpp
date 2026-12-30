/*
 * This file is part of the SOMA Redux port of HPL2.
 *
 * It is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 */

#include "resources/HpmMapAdapter.h"

#include <tinyxml2.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

namespace hpl {

	// Element names the Light track holds. AreaLight, CylinderLight,
	// DirectionalLight and BoxEmitterLight are redux additions (no retail class).
	static bool IsHpmLightType(const std::string& asType)
	{
		return asType == "PointLight" || asType == "SpotLight" || asType == "BoxLight" ||
			   asType == "AreaLight" || asType == "CylinderLight" ||
			   asType == "DirectionalLight" || asType == "BoxEmitterLight";
	}

	namespace {

		using tinyxml2::XMLAttribute;
		using tinyxml2::XMLDocument;
		using tinyxml2::XMLElement;

		bool IsAbsolutePath(const std::string& asPath)
		{
			if(asPath.size() >= 3 && std::isalpha((unsigned char)asPath[0]) && asPath[1] == ':' &&
				(asPath[2] == '/' || asPath[2] == '\\'))
				return true;
			return !asPath.empty() && (asPath[0] == '/' || asPath[0] == '\\');
		}

		bool LooksLikeFilePath(const std::string& asValue)
		{
			if(asValue.empty()) return false;
			size_t lDot = asValue.find_last_of('.');
			size_t lSlash = asValue.find_last_of("/\\");
			return lDot != std::string::npos && (lSlash == std::string::npos || lDot > lSlash);
		}

		// Rewrite absolute paths in every attribute of the subtree.
		void NormalizePathsRecursive(XMLElement* apElem)
		{
			for(const XMLAttribute* pAttr = apElem->FirstAttribute(); pAttr; pAttr = pAttr->Next())
			{
				std::string sVal = pAttr->Value();
				if(IsAbsolutePath(sVal) && LooksLikeFilePath(sVal))
				{
					// SetAttribute keeps the attribute order and pointer valid.
					apElem->SetAttribute(pAttr->Name(), HpmNormalizeResourcePath(sVal).c_str());
				}
			}
			for(XMLElement* pChild = apElem->FirstChildElement(); pChild; pChild = pChild->NextSiblingElement())
				NormalizePathsRecursive(pChild);
		}

		// One global file table, deduplicated by path.
		class cFileTable {
		public:
			int Add(const std::string& asPath)
			{
				std::map<std::string, int>::iterator it = m_mapIndex.find(asPath);
				if(it != m_mapIndex.end()) return it->second;
				int lIdx = (int)mvPaths.size();
				mvPaths.push_back(asPath);
				m_mapIndex[asPath] = lIdx;
				return lIdx;
			}

			void Write(XMLDocument& aDoc, XMLElement* apParent, const char* apName) const
			{
				XMLElement* pIndex = aDoc.NewElement(apName);
				pIndex->SetAttribute("NumOfFiles", (int)mvPaths.size());
				for(size_t i = 0; i < mvPaths.size(); ++i)
				{
					XMLElement* pFile = aDoc.NewElement("File");
					pFile->SetAttribute("Id", (int)i);
					pFile->SetAttribute("Path", mvPaths[i].c_str());
					pIndex->InsertEndChild(pFile);
				}
				apParent->InsertEndChild(pIndex);
			}

		private:
			std::vector<std::string> mvPaths;
			std::map<std::string, int> m_mapIndex;
		};

		// Section-local index -> global index for one FileIndex_* table.
		std::vector<int> ReadSectionIndex(const XMLElement* apSection, const char* apIndexName, cFileTable& aTable)
		{
			std::vector<int> vMap;
			const XMLElement* pIndex = apSection->FirstChildElement(apIndexName);
			if(pIndex == NULL) return vMap;

			int lNum = pIndex->IntAttribute("NumOfFiles", 0);
			if(lNum > 0) vMap.resize((size_t)lNum, -1);
			for(const XMLElement* pFile = pIndex->FirstChildElement(); pFile; pFile = pFile->NextSiblingElement())
			{
				int lId = pFile->IntAttribute("Id", -1);
				const char* pPath = pFile->Attribute("Path");
				if(lId < 0 || pPath == NULL) continue;
				if((size_t)lId >= vMap.size()) vMap.resize((size_t)lId + 1, -1);
				vMap[(size_t)lId] = aTable.Add(HpmNormalizeResourcePath(pPath));
			}
			return vMap;
		}

		void RemapIndex(XMLElement* apElem, const char* apAttr, const std::vector<int>& avMap, cHpmConvertStats& aStats)
		{
			int lLocal = apElem->IntAttribute(apAttr, -1);
			if(lLocal < 0) return;
			if((size_t)lLocal < avMap.size() && avMap[(size_t)lLocal] >= 0)
			{
				apElem->SetAttribute(apAttr, avMap[(size_t)lLocal]);
			}
			else
			{
				// Out of range: let the loader report it as a bad index.
				apElem->SetAttribute(apAttr, 0x7fffffff);
				++aStats.mlBadFileIndex;
			}
		}

		void DeleteChildren(XMLElement* apElem, const char* apName)
		{
			XMLElement* pChild = apElem->FirstChildElement(apName);
			while(pChild)
			{
				XMLElement* pNext = pChild->NextSiblingElement(apName);
				apElem->DeleteChild(pChild);
				pChild = pNext;
			}
		}

		void NoteSkipped(cHpmConvertStats& aStats, const std::string& asType)
		{
			++aStats.mlSkipped;
			if(std::find(aStats.mvSkippedTypes.begin(), aStats.mvSkippedTypes.end(), asType) == aStats.mvSkippedTypes.end())
				aStats.mvSkippedTypes.push_back(asType);
		}

		const char* Attr(const XMLElement* apElem, const char* apName, const char* apDefault)
		{
			if(apElem == NULL) return apDefault;
			const char* pVal = apElem->Attribute(apName);
			return pVal ? pVal : apDefault;
		}

		void ConvertGlobalSettings(const XMLDocument* apMainDoc, XMLElement* apMapData)
		{
			const XMLElement* pRoot = apMainDoc ? apMainDoc->RootElement() : NULL;
			const XMLElement* pGlobal = pRoot ? pRoot->FirstChildElement("GlobalSettings") : NULL;
			const XMLElement* pFog = pGlobal ? pGlobal->FirstChildElement("Fog") : NULL;
			const XMLElement* pSky = pGlobal ? pGlobal->FirstChildElement("SkyBox") : NULL;

			apMapData->SetAttribute("FogActive", Attr(pFog, "Active", "false"));
			apMapData->SetAttribute("FogCulling", Attr(pFog, "Culling", "true"));
			apMapData->SetAttribute("FogColor", Attr(pFog, "Color", "1 1 1 1"));
			apMapData->SetAttribute("FogStart", Attr(pFog, "FadeStart", "0"));
			apMapData->SetAttribute("FogEnd", Attr(pFog, "FadeEnd", "20"));
			apMapData->SetAttribute("FogFalloffExp", Attr(pFog, "FalloffExp", "1"));

			apMapData->SetAttribute("SkyBoxActive", Attr(pSky, "Active", "false"));
			apMapData->SetAttribute("SkyBoxColor", Attr(pSky, "Color", "1 1 1 1"));
			apMapData->SetAttribute("SkyBoxTexture", HpmNormalizeResourcePath(Attr(pSky, "Texture", "")).c_str());
			// Redux additions, absent from retail maps: the light the sky casts.
			for(const char* pName : {"LightBrightness", "LightColor"})
				if(pSky && pSky->Attribute(pName))
					apMapData->SetAttribute((std::string("SkyBox") + pName).c_str(), pSky->Attribute(pName));

			// The sun's size (half-angle, radians), also a redux addition. It is
			// kept here because a map delta can change MapData but not the sun
			// itself, which has no ID; ApplyMapSunSize puts it on the light.
			const XMLElement* pSun = pGlobal ? pGlobal->FirstChildElement("DirLight") : NULL;
			if(pSun && pSun->Attribute("AngularRadius"))
				apMapData->SetAttribute("DirLightAngularRadius", pSun->Attribute("AngularRadius"));

			// Keep the raw HPL3 settings beside MapData for later consumers
			// (directional light, post effects). The HPL2 loader ignores it.
			if(pGlobal)
			{
				XMLElement* pCopy = pGlobal->DeepClone(apMapData->GetDocument())->ToElement();
				NormalizePathsRecursive(pCopy);
				apMapData->InsertEndChild(pCopy);
			}
		}

		struct cOutput {
			XMLDocument* mpDoc;
			XMLElement* mpStaticObjects;
			XMLElement* mpPrimitives;
			XMLElement* mpDecals;
			XMLElement* mpCombos;
			XMLElement* mpEntities;
			XMLElement* mpExposureAreas;	// NULL when left out
			bool mbLensFlares;
			XMLElement* mpContents;
			cFileTable mStaticFiles;
			cFileTable mEntityFiles;
			cFileTable mDecalFiles;
			// LightMaskBox ID -> (WorldPos, Size) from the LightMask track.
			std::map<std::string, std::pair<std::string, std::string> > mapLightMasks;
		};

		XMLElement* CloneInto(cOutput& aOut, const XMLElement* apSrc, XMLElement* apParent)
		{
			XMLElement* pCopy = apSrc->DeepClone(aOut.mpDoc)->ToElement();
			NormalizePathsRecursive(pCopy);
			apParent->InsertEndChild(pCopy);
			return pCopy;
		}

		// Returns the converted copy, or NULL if the object was skipped.
		XMLElement* ConvertObject(cOutput& aOut, const std::string& asTrack, const XMLElement* apObj,
								  const std::vector<int>& avStaticMap, const std::vector<int>& avEntityMap,
								  const std::vector<int>& avDecalMap, cHpmConvertStats& aStats)
		{
			std::string sType = apObj->Name();
			XMLElement* pCopy = NULL;

			if(asTrack == "StaticObject" && sType == "StaticObject")
			{
				pCopy = CloneInto(aOut, apObj, aOut.mpStaticObjects);
				// <Pose> is kept: the world loader bakes it into the static geometry.
				RemapIndex(pCopy, "FileIndex", avStaticMap, aStats);
				++aStats.mlStaticObjects;
			}
			else if(asTrack == "Primitive")
			{
				pCopy = CloneInto(aOut, apObj, aOut.mpPrimitives);
				++aStats.mlPrimitives;
			}
			else if(asTrack == "Decal" && sType == "Decal")
			{
				pCopy = CloneInto(aOut, apObj, aOut.mpDecals);
				// The renderer rebuilds decals from WorldPos/Rotation/Scale; the
				// baked mesh is dead weight.
				DeleteChildren(pCopy, "DecalMesh");
				RemapIndex(pCopy, "MaterialIndex", avDecalMap, aStats);
				++aStats.mlDecals;
			}
			else if(asTrack == "Entity" && sType == "Entity")
			{
				pCopy = CloneInto(aOut, apObj, aOut.mpEntities);
				// <Pose> (per-instance bone transforms) is kept: the world loader applies it.
				RemapIndex(pCopy, "FileIndex", avEntityMap, aStats);
				++aStats.mlEntities;
			}
			else if(asTrack == "ExposureArea" && sType == "ExposureArea" && aOut.mpExposureAreas)
			{
				// Tone mapping data, not an editor object: the caller adds no GUID.
				CloneInto(aOut, apObj, aOut.mpExposureAreas);
				++aStats.mlExposureAreas;
				return NULL;
			}
			else if(asTrack == "LensFlare" && sType == "LensFlare" && aOut.mbLensFlares)
			{
				CloneInto(aOut, apObj, aOut.mpEntities);
				++aStats.mlEntities;
				return NULL;
			}
			else if((asTrack == "Area" && (sType == "Area" || sType == "LightExclude")) ||
					(asTrack == "Light" && IsHpmLightType(sType)) ||
					(asTrack == "Billboard" && sType == "Billboard") ||
					(asTrack == "ParticleSystem" && sType == "ParticleSystem") ||
					(asTrack == "Sound" && sType == "Sound") ||
					(asTrack == "FogArea" && sType == "FogArea"))
			{
				pCopy = CloneInto(aOut, apObj, aOut.mpEntities);
				// BoxLight irradiance probe data has no HPL2 counterpart.
				DeleteChildren(pCopy, "Irradiance");
				// Light mask: copy the connected LightMaskBox onto the light.
				if(asTrack == "Light")
				{
					const char* pMaskID = apObj->Attribute("ConnectedLightMaskID");
					auto itMask = pMaskID ? aOut.mapLightMasks.find(pMaskID) : aOut.mapLightMasks.end();
					if(itMask != aOut.mapLightMasks.end())
					{
						pCopy->SetAttribute("LightMaskCenter", itMask->second.first.c_str());
						pCopy->SetAttribute("LightMaskSize", itMask->second.second.c_str());
					}
				}
				++aStats.mlEntities;
			}
			else
			{
				// Compound (editor grouping), LensFlare (in the editor), LightMaskBox,
				// StaticComboArea, editor-import ExposureArea, ...
				NoteSkipped(aStats, sType);
			}
			return pCopy;
		}

		std::vector<float> ParseFloats(const XMLElement* apElem)
		{
			std::vector<float> vOut;
			const char* pText = apElem ? apElem->GetText() : NULL;
			if(pText == NULL) return vOut;
			const char* p = pText;
			while(*p)
			{
				char* pEnd = NULL;
				float fVal = std::strtof(p, &pEnd);
				if(pEnd == p) { ++p; continue; }
				vOut.push_back(fVal);
				p = pEnd;
			}
			return vOut;
		}

		std::string FormatFloats(const float* apVals, int alNum)
		{
			std::string sOut;
			char vBuf[32];
			for(int i = 0; i < alNum; ++i)
			{
				std::snprintf(vBuf, sizeof(vBuf), i ? " %g" : "%g", apVals[i]);
				sOut += vBuf;
			}
			return sOut;
		}

		// Each detail mesh instance becomes one non-colliding, non-shadowing
		// StaticObject.
		void ConvertDetailMeshes(cOutput& aOut, const XMLElement* apDetailMeshes, cHpmConvertStats& aStats)
		{
			std::vector<cHpmDetailMeshInstance> vInstances;
			HpmReadDetailMeshInstances(apDetailMeshes, vInstances);
			int lCount = 0;
			for(const cHpmDetailMeshInstance& inst : vInstances)
			{
				int lFileIdx = aOut.mStaticFiles.Add(inst.msFile);
				XMLElement* pObj = aOut.mpDoc->NewElement("StaticObject");
				// Instances are never referenced by ID (combos only list
				// editor objects), so they share the "no ID" value.
				pObj->SetAttribute("ID", -1);
				std::string sName = "DetailMesh_" + std::to_string(lCount++);
				pObj->SetAttribute("Name", sName.c_str());
				pObj->SetAttribute("FileIndex", lFileIdx);
				pObj->SetAttribute("WorldPos", FormatFloats(inst.mvPos, 3).c_str());
				pObj->SetAttribute("RotationQuat", FormatFloats(inst.mvQuat, 4).c_str());
				// The loader turns the radius into a scale once the mesh is loaded.
				pObj->SetAttribute("Scale", "1 1 1");
				if(inst.mfRadius > 0)
					pObj->SetAttribute("DetailRadius", FormatFloats(&inst.mfRadius, 1).c_str());
				pObj->SetAttribute("Collides", false);
				pObj->SetAttribute("CastShadows", false);
				aOut.mpStaticObjects->InsertEndChild(pObj);
				++aStats.mlDetailMeshes;
			}
		}

		std::vector<float> ParseAttributeFloats(const XMLElement* apElem, const char* apName)
		{
			std::vector<float> vOut;
			const char* p = apElem ? apElem->Attribute(apName) : NULL;
			while(p && *p)
			{
				char* pEnd = NULL;
				float fVal = std::strtof(p, &pEnd);
				if(pEnd == p) { ++p; continue; }
				vOut.push_back(fVal);
				p = pEnd;
			}
			return vOut;
		}

		// GlobalSettings/DirLight (the sun or moon) becomes a DirectionalLight.
		// HPL3 keeps Brightness as an rgb colour, uniform in every shipped map;
		// its red channel is the intensity and DiffuseColor the tint (DiffuseColor
		// alpha is specular in HPL3 and is dropped). Sky/ground ambient and the
		// shadow slice settings have no counterpart yet.
		void ConvertDirLight(cOutput& aOut, const XMLDocument* apMainDoc, cHpmConvertStats& aStats)
		{
			const XMLElement* pRoot = apMainDoc ? apMainDoc->RootElement() : NULL;
			const XMLElement* pGlobal = pRoot ? pRoot->FirstChildElement("GlobalSettings") : NULL;
			const XMLElement* pDir = pGlobal ? pGlobal->FirstChildElement("DirLight") : NULL;
			if(pDir == NULL || pDir->BoolAttribute("Active", false) == false) return;

			std::vector<float> vColor = ParseAttributeFloats(pDir, "DiffuseColor");
			std::vector<float> vBrightness = ParseAttributeFloats(pDir, "Brightness");
			std::vector<float> vDirection = ParseAttributeFloats(pDir, "Direction");
			vColor.resize(3, 1.0f);
			float fIntensity = vBrightness.empty() ? 1.0f : vBrightness[0];
			if(vDirection.size() < 3) vDirection = {0.0f, -1.0f, 0.0f};
			if(!(fIntensity > 0.0f) || !(vColor[0] > 0.0f || vColor[1] > 0.0f || vColor[2] > 0.0f)) return;

			float vColorOut[4] = {vColor[0], vColor[1], vColor[2], 1.0f};
			XMLElement* pLight = aOut.mpDoc->NewElement("DirectionalLight");
			pLight->SetAttribute("ID", -1);
			pLight->SetAttribute("Name", "DirLight");
			pLight->SetAttribute("Direction", FormatFloats(vDirection.data(), 3).c_str());
			pLight->SetAttribute("DiffuseColor", FormatFloats(vColorOut, 4).c_str());
			pLight->SetAttribute("Intensity", fIntensity);
			pLight->SetAttribute("CastShadows", pDir->BoolAttribute("CastShadows", false));
			for(const char* pAmbient : {"SkyCol", "GroundCol"})
				if(pDir->Attribute(pAmbient)) pLight->SetAttribute(pAmbient, pDir->Attribute(pAmbient));
			aOut.mpEntities->InsertEndChild(pLight);
			aStats.mbDirLight = true;
		}

		void ConvertTrack(cOutput& aOut, const std::string& asTrack, const XMLDocument* apDoc, cHpmConvertStats& aStats,
						  const cHpmConvertOptions& aOptions)
		{
			const XMLElement* pRoot = apDoc->RootElement();
			if(pRoot == NULL) return;

			if(asTrack == "DetailMeshes")
			{
				if(aOptions.mbIncludeDetailMeshes == false) return;
				const XMLElement* pElem = pRoot->FirstChildElement("DetailMeshes");
				if(pElem) ConvertDetailMeshes(aOut, pElem, aStats);
				return;
			}

			// Terrain keeps its own layout; the loader reads it from MapContents.
			if(asTrack == "Terrain")
			{
				if(aOptions.mbIncludeTerrain == false) return;
				const XMLElement* pElem = pRoot->FirstChildElement(asTrack.c_str());
				if(pElem) CloneInto(aOut, pElem, aOut.mpContents);
				return;
			}

			// StaticObjectBatches: <StaticObjectBatches><Combo ID ObjIds/></...>
			// (may also appear inside sections).
			if(asTrack == "StaticObjectBatches")
			{
				for(const XMLElement* pCombo = pRoot->FirstChildElement(); pCombo; pCombo = pCombo->NextSiblingElement())
				{
					if(std::strcmp(pCombo->Name(), "Section") == 0)
					{
						for(const XMLElement* pInner = pCombo->FirstChildElement(); pInner; pInner = pInner->NextSiblingElement())
						{
							const XMLElement* pList = std::strcmp(pInner->Name(), "Combo") == 0 ? NULL : pInner;
							if(pList == NULL)
							{
								CloneInto(aOut, pInner, aOut.mpCombos); ++aStats.mlCombos;
								continue;
							}
							for(const XMLElement* p = pList->FirstChildElement("Combo"); p; p = p->NextSiblingElement("Combo"))
							{
								CloneInto(aOut, p, aOut.mpCombos); ++aStats.mlCombos;
							}
						}
					}
					else if(std::strcmp(pCombo->Name(), "Combo") == 0)
					{
						CloneInto(aOut, pCombo, aOut.mpCombos); ++aStats.mlCombos;
					}
					else
					{
						for(const XMLElement* p = pCombo->FirstChildElement("Combo"); p; p = p->NextSiblingElement("Combo"))
						{
							CloneInto(aOut, p, aOut.mpCombos); ++aStats.mlCombos;
						}
					}
				}
				return;
			}

			int lSection = 0;
			for(const XMLElement* pSection = pRoot->FirstChildElement("Section"); pSection;
				pSection = pSection->NextSiblingElement("Section"), ++lSection)
			{
				std::vector<int> vStaticMap = ReadSectionIndex(pSection, "FileIndex_StaticObjects", aOut.mStaticFiles);
				std::vector<int> vEntityMap = ReadSectionIndex(pSection, "FileIndex_Entities", aOut.mEntityFiles);
				std::vector<int> vDecalMap = ReadSectionIndex(pSection, "FileIndex_Decals", aOut.mDecalFiles);

				const XMLElement* pObjects = pSection->FirstChildElement("Objects");
				if(pObjects == NULL) continue;
				const char* pSectionName = Attr(pSection, "Name", "");
				int lOrdinal = 0;
				for(const XMLElement* pObj = pObjects->FirstChildElement(); pObj; pObj = pObj->NextSiblingElement(), ++lOrdinal)
				{
					XMLElement* pCopy = ConvertObject(aOut, asTrack, pObj, vStaticMap, vEntityMap, vDecalMap, aStats);
					if(pCopy && aOptions.mbEmitGuids)
						pCopy->SetAttribute("GUID", HpmObjectKey(asTrack, lSection, pSectionName, lOrdinal).c_str());
				}
			}
		}
	}

	//-----------------------------------------------------------------------

	// <DetailMeshes><Sections><Section><DetailMesh File NumOfInstances>
	//   <DetailMeshEntityIDs/Positions(3)/Rotations(4: w x y z)/Radii(1)>
	void HpmReadDetailMeshInstances(const XMLElement* apDetailMeshes, std::vector<cHpmDetailMeshInstance>& avOut)
	{
		const XMLElement* pSections = apDetailMeshes ? apDetailMeshes->FirstChildElement("Sections") : NULL;
		if(pSections == NULL) return;
		for(const XMLElement* pSection = pSections->FirstChildElement("Section"); pSection;
			pSection = pSection->NextSiblingElement("Section"))
		{
			for(const XMLElement* pMesh = pSection->FirstChildElement("DetailMesh"); pMesh;
				pMesh = pMesh->NextSiblingElement("DetailMesh"))
			{
				const char* pFile = pMesh->Attribute("File");
				if(pFile == NULL || pFile[0] == 0) continue;
				const std::string sFile = HpmNormalizeResourcePath(pFile);

				std::vector<float> vPos = ParseFloats(pMesh->FirstChildElement("DetailMeshEntityPositions"));
				std::vector<float> vRot = ParseFloats(pMesh->FirstChildElement("DetailMeshEntityRotations"));
				std::vector<float> vRad = ParseFloats(pMesh->FirstChildElement("DetailMeshEntityRadii"));
				const size_t lNum = vPos.size() / 3;
				for(size_t i = 0; i < lNum; ++i)
				{
					cHpmDetailMeshInstance inst;
					inst.msFile = sFile;
					for(int k = 0; k < 3; ++k) inst.mvPos[k] = vPos[i * 3 + k];
					if(vRot.size() >= (i + 1) * 4)
						for(int k = 0; k < 4; ++k) inst.mvQuat[k] = vRot[i * 4 + k];
					if(i < vRad.size()) inst.mfRadius = vRad[i];
					avOut.push_back(inst);
				}
			}
		}
	}

	//-----------------------------------------------------------------------

	std::string HpmObjectKey(const std::string& asTrack, int alSection, const std::string& asSectionName, int alOrdinal)
	{
		std::string sKey = asTrack + "|" + std::to_string(alSection) + "|" + asSectionName + "|" + std::to_string(alOrdinal);
		unsigned long long lHash = 0xcbf29ce484222325ULL; // FNV-1a 64
		for(unsigned char c : sKey)
		{
			lHash ^= c;
			lHash *= 0x100000001b3ULL;
		}
		if(lHash == 0) lHash = 1; // the editor treats 0 as "no GUID"
		char vBuf[17];
		std::snprintf(vBuf, sizeof(vBuf), "%016llx", lHash);
		return vBuf;
	}

	bool HpmIsConvertedObject(const std::string& asTrack, const tinyxml2::XMLElement* apObj)
	{
		if(apObj == NULL) return false;
		std::string sType = apObj->Name();
		if(asTrack == "Primitive") return true;
		if(asTrack == "Sound") return sType == "Sound";
		if(asTrack == "Light") return IsHpmLightType(sType);
		// Light exclusion boxes (port addition) share the Area track.
		if(asTrack == "Area" && sType == "LightExclude") return true;
		static const char* const vSame[] = {"StaticObject", "Decal", "Entity", "Area", "Billboard", "ParticleSystem", "FogArea"};
		for(const char* pName : vSame)
			if(asTrack == pName) return sType == pName;
		return false;
	}

	//-----------------------------------------------------------------------

	const std::vector<std::string>& HpmTrackNames()
	{
		static const std::vector<std::string> vNames = {
			"StaticObject", "Primitive", "Decal", "Entity", "Area", "Light",
			"Billboard", "ParticleSystem", "Sound", "FogArea", "StaticObjectBatches",
			"Compound", "LensFlare", "LightMask", "ExposureArea", "StaticComboArea",
			"Terrain", "DetailMeshes",
		};
		return vNames;
	}

	//-----------------------------------------------------------------------

	std::string HpmNormalizeResourcePath(const std::string& asPath)
	{
		std::string sPath = asPath;
		std::replace(sPath.begin(), sPath.end(), '\\', '/');
		if(!IsAbsolutePath(sPath)) return sPath;

		std::string sLower = sPath;
		std::transform(sLower.begin(), sLower.end(), sLower.begin(), [](unsigned char c) { return (char)std::tolower(c); });
		size_t lPos = sLower.rfind("/redist/");
		if(lPos != std::string::npos) return sPath.substr(lPos + 8);

		size_t lSlash = sPath.find_last_of('/');
		return lSlash == std::string::npos ? sPath : sPath.substr(lSlash + 1);
	}

	//-----------------------------------------------------------------------

	float cHpmDdsImage::Channel(int alX, int alY, int alChannel) const
	{
		if(mlWidth <= 0 || mlHeight <= 0) return 0;
		alX = std::max(0, std::min(alX, mlWidth - 1));
		alY = std::max(0, std::min(alY, mlHeight - 1));
		const unsigned char* pPixel = &mvPixels[((size_t)alY * mlWidth + alX) * mlBytesPerPixel];
		static const int vOffset[4] = {2, 1, 0, 3}; // R,G,B,A in a B,G,R,A pixel
		if(alChannel == 3 && mlBytesPerPixel < 4) return 1.0f;
		return pPixel[vOffset[alChannel & 3]] / 255.0f;
	}

	float cHpmDdsImage::Height24(int alX, int alY) const
	{
		if(mlWidth <= 0 || mlHeight <= 0) return 0;
		alX = std::max(0, std::min(alX, mlWidth - 1));
		alY = std::max(0, std::min(alY, mlHeight - 1));
		const unsigned char* pPixel = &mvPixels[((size_t)alY * mlWidth + alX) * mlBytesPerPixel];
		unsigned int lVal = pPixel[0] | (pPixel[1] << 8) | (pPixel[2] << 16);
		return (float)lVal / (float)0xFFFFFF;
	}

	bool HpmDecodeUncompressedDds(const unsigned char* apData, size_t alSize, cHpmDdsImage& aImage)
	{
		aImage = cHpmDdsImage();
		if(apData == NULL || alSize < 128 || std::memcmp(apData, "DDS ", 4) != 0) return false;
		auto ReadU32 = [&](size_t alOffset) {
			return (unsigned int)apData[alOffset] | ((unsigned int)apData[alOffset + 1] << 8) |
				   ((unsigned int)apData[alOffset + 2] << 16) | ((unsigned int)apData[alOffset + 3] << 24);
		};
		unsigned int lHeight = ReadU32(12);
		unsigned int lWidth = ReadU32(16);
		unsigned int lPfFlags = ReadU32(80);
		unsigned int lBitCount = ReadU32(88);
		const unsigned int kDDPF_FOURCC = 0x4;
		if((lPfFlags & kDDPF_FOURCC) || (lBitCount != 24 && lBitCount != 32)) return false;
		if(lWidth == 0 || lHeight == 0 || lWidth > 16384 || lHeight > 16384) return false;

		size_t lBpp = lBitCount / 8;
		size_t lBytes = (size_t)lWidth * lHeight * lBpp;
		if(alSize < 128 + lBytes) return false;

		aImage.mlWidth = (int)lWidth;
		aImage.mlHeight = (int)lHeight;
		aImage.mlBytesPerPixel = (int)lBpp;
		aImage.mvPixels.assign(apData + 128, apData + 128 + lBytes);
		return true;
	}

	//-----------------------------------------------------------------------

	void ApplyMapSunSize(const tinyxml2::XMLElement* apMapData, tinyxml2::XMLElement* apContents)
	{
		const char* pRadius = apMapData ? apMapData->Attribute("DirLightAngularRadius") : NULL;
		XMLElement* pEntities = apContents ? apContents->FirstChildElement("Entities") : NULL;
		if(pRadius == NULL || pEntities == NULL) return;

		for(XMLElement* pLight = pEntities->FirstChildElement("DirectionalLight"); pLight;
			pLight = pLight->NextSiblingElement("DirectionalLight"))
		{
			if(pLight->IntAttribute("ID", 0) == -1 && std::strcmp(Attr(pLight, "Name", ""), "DirLight") == 0)
				pLight->SetAttribute("AngularRadius", pRadius);
		}
	}

	//-----------------------------------------------------------------------

	bool ConvertHpmToHplMap(const tinyxml2::XMLDocument* apMainDoc,
							const std::vector<std::pair<std::string, const tinyxml2::XMLDocument*> >& avTracks,
							tinyxml2::XMLDocument& aOutDoc,
							cHpmConvertStats* apStats,
							const cHpmConvertOptions* apOptions)
	{
		const cHpmConvertOptions defaultOptions;
		const cHpmConvertOptions& options = apOptions ? *apOptions : defaultOptions;
		cHpmConvertStats localStats;
		cHpmConvertStats& stats = apStats ? *apStats : localStats;

		aOutDoc.Clear();
		XMLElement* pLevel = aOutDoc.NewElement("Level");
		aOutDoc.InsertEndChild(pLevel);
		XMLElement* pMapData = aOutDoc.NewElement("MapData");
		pLevel->InsertEndChild(pMapData);
		ConvertGlobalSettings(apMainDoc, pMapData);

		cOutput out;
		out.mpDoc = &aOutDoc;
		out.mpContents = aOutDoc.NewElement("MapContents");
		pMapData->InsertEndChild(out.mpContents);
		out.mpStaticObjects = aOutDoc.NewElement("StaticObjects");
		out.mpPrimitives = aOutDoc.NewElement("Primitives");
		out.mpDecals = aOutDoc.NewElement("Decals");
		out.mpCombos = aOutDoc.NewElement("StaticObjectCombos");
		out.mpEntities = aOutDoc.NewElement("Entities");
		out.mpExposureAreas = options.mbIncludeExposureAreas ? aOutDoc.NewElement("ExposureAreas") : NULL;
		out.mbLensFlares = options.mbIncludeLensFlares;

		if(options.mbIncludeDirLight) ConvertDirLight(out, apMainDoc, stats);

		// Light mask boxes first: lights in the Light track refer to them by ID.
		for(size_t i = 0; i < avTracks.size(); ++i)
		{
			if(avTracks[i].first != "LightMask" || avTracks[i].second == NULL) continue;
			const XMLElement* pRoot = avTracks[i].second->RootElement();
			for(const XMLElement* pSection = pRoot ? pRoot->FirstChildElement("Section") : NULL; pSection;
				pSection = pSection->NextSiblingElement("Section"))
			{
				const XMLElement* pObjects = pSection->FirstChildElement("Objects");
				for(const XMLElement* pBox = pObjects ? pObjects->FirstChildElement("LightMaskBox") : NULL; pBox;
					pBox = pBox->NextSiblingElement("LightMaskBox"))
				{
					const char* pID = pBox->Attribute("ID");
					if(pID == NULL) continue;
					out.mapLightMasks[pID] = std::make_pair(std::string(Attr(pBox, "WorldPos", "0 0 0")),
															std::string(Attr(pBox, "Size", "0 0 0")));
				}
			}
		}

		bool bAnyTrack = false;
		for(size_t i = 0; i < avTracks.size(); ++i)
		{
			if(avTracks[i].second == NULL) continue;
			bAnyTrack = true;
			ConvertTrack(out, avTracks[i].first, avTracks[i].second, stats, options);
		}

		// File indices must come before the objects that use them.
		XMLElement* pTables = aOutDoc.NewElement("Tmp");
		out.mStaticFiles.Write(aOutDoc, pTables, "FileIndex_StaticObjects");
		out.mEntityFiles.Write(aOutDoc, pTables, "FileIndex_Entities");
		out.mDecalFiles.Write(aOutDoc, pTables, "FileIndex_Decals");
		XMLElement* vOrdered[] = {
			pTables->FirstChildElement("FileIndex_StaticObjects"),
			pTables->FirstChildElement("FileIndex_Entities"),
			pTables->FirstChildElement("FileIndex_Decals"),
			out.mpStaticObjects, out.mpPrimitives, out.mpDecals, out.mpCombos, out.mpEntities,
		};
		// Rebuild the child list in loader order; InsertEndChild moves nodes.
		std::vector<XMLElement*> vExtra; // Terrain / DetailMeshes copied during the walk
		for(XMLElement* p = out.mpContents->FirstChildElement(); p; p = p->NextSiblingElement())
			if(std::find(std::begin(vOrdered), std::end(vOrdered), p) == std::end(vOrdered)) vExtra.push_back(p);
		for(XMLElement* pElem : vOrdered) out.mpContents->InsertEndChild(pElem);
		for(XMLElement* pElem : vExtra) out.mpContents->InsertEndChild(pElem);
		// Only maps that have exposure areas get the list.
		if(out.mpExposureAreas)
		{
			if(out.mpExposureAreas->FirstChildElement()) out.mpContents->InsertEndChild(out.mpExposureAreas);
			else aOutDoc.DeleteNode(out.mpExposureAreas);
		}
		aOutDoc.DeleteNode(pTables);

		return bAnyTrack || apMainDoc != NULL;
	}

	//-----------------------------------------------------------------------
	// WRITE BACK
	//-----------------------------------------------------------------------

	const char* const kHpmEditorSectionName = "redux@editor";

	namespace {

		bool ParseFloatList(const char* apText, std::vector<double>& avOut)
		{
			avOut.clear();
			const char* p = apText;
			while(*p)
			{
				while(*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
				if(*p == 0) break;
				char* pEnd = NULL;
				double fVal = std::strtod(p, &pEnd);
				if(pEnd == p) return false;
				avOut.push_back(fVal);
				p = pEnd;
			}
			return !avOut.empty();
		}

		// Same value, ignoring float formatting and author path prefixes, so an
		// unchanged object writes back byte-identical.
		bool ValuesEqual(const char* apOriginal, const char* apEdited)
		{
			if(std::strcmp(apOriginal, apEdited) == 0) return true;
			if(HpmNormalizeResourcePath(apOriginal) == apEdited) return true;
			std::vector<double> vA, vB;
			if(ParseFloatList(apOriginal, vA) && ParseFloatList(apEdited, vB) && vA.size() == vB.size())
			{
				for(size_t i = 0; i < vA.size(); ++i)
				{
					double fTol = 1e-4 + 1e-5 * std::max(std::fabs(vA[i]), std::fabs(vB[i]));
					if(std::fabs(vA[i] - vB[i]) > fTol) return false;
				}
				return true;
			}
			return false;
		}

		std::vector<std::string> ReadEditorTable(const XMLElement* apContents, const char* apName)
		{
			std::vector<std::string> vPaths;
			const XMLElement* pIndex = apContents->FirstChildElement(apName);
			if(pIndex == NULL) return vPaths;
			for(const XMLElement* pFile = pIndex->FirstChildElement("File"); pFile; pFile = pFile->NextSiblingElement("File"))
			{
				int lId = pFile->IntAttribute("Id", -1);
				const char* pPath = pFile->Attribute("Path");
				if(lId < 0 || pPath == NULL) continue;
				if((size_t)lId >= vPaths.size()) vPaths.resize((size_t)lId + 1);
				vPaths[(size_t)lId] = HpmNormalizeResourcePath(pPath);
			}
			return vPaths;
		}

		struct cIndexAttr {
			const char* mpAttr;
			const char* mpTable;
		};

		// The file index an object type refers to, if any.
		bool GetIndexAttr(const std::string& asType, cIndexAttr& aOut)
		{
			if(asType == "StaticObject") { aOut = {"FileIndex", "FileIndex_StaticObjects"}; return true; }
			if(asType == "Entity") { aOut = {"FileIndex", "FileIndex_Entities"}; return true; }
			if(asType == "Decal") { aOut = {"MaterialIndex", "FileIndex_Decals"}; return true; }
			return false;
		}

		std::string SectionPath(const XMLElement* apSection, const char* apTable, int alLocal)
		{
			const XMLElement* pIndex = apSection->FirstChildElement(apTable);
			for(const XMLElement* pFile = pIndex ? pIndex->FirstChildElement("File") : NULL; pFile; pFile = pFile->NextSiblingElement("File"))
			{
				if(pFile->IntAttribute("Id", -1) == alLocal)
					return HpmNormalizeResourcePath(Attr(pFile, "Path", ""));
			}
			return "";
		}

		int SectionFindOrAddPath(XMLElement* apSection, const char* apTable, const std::string& asPath)
		{
			XMLElement* pIndex = apSection->FirstChildElement(apTable);
			if(pIndex == NULL)
			{
				pIndex = apSection->GetDocument()->NewElement(apTable);
				pIndex->SetAttribute("NumOfFiles", 0);
				apSection->InsertFirstChild(pIndex);
			}
			int lMaxId = -1;
			for(XMLElement* pFile = pIndex->FirstChildElement("File"); pFile; pFile = pFile->NextSiblingElement("File"))
			{
				int lId = pFile->IntAttribute("Id", -1);
				lMaxId = std::max(lMaxId, lId);
				if(HpmNormalizeResourcePath(Attr(pFile, "Path", "")) == asPath) return lId;
			}
			XMLElement* pFile = apSection->GetDocument()->NewElement("File");
			pFile->SetAttribute("Id", lMaxId + 1);
			pFile->SetAttribute("Path", asPath.c_str());
			pIndex->InsertEndChild(pFile);
			pIndex->SetAttribute("NumOfFiles", lMaxId + 2);
			return lMaxId + 1;
		}

		struct cEditorTables {
			std::map<std::string, std::vector<std::string> > m_mapTables;

			const std::string* Path(const char* apTable, int alIdx) const
			{
				std::map<std::string, std::vector<std::string> >::const_iterator it = m_mapTables.find(apTable);
				if(it == m_mapTables.end() || alIdx < 0 || (size_t)alIdx >= it->second.size()) return NULL;
				return it->second[(size_t)alIdx].empty() ? NULL : &it->second[(size_t)alIdx];
			}
		};

		// Point the object's index attribute at the editor's file, resolved in
		// apSection's own table. Returns true if the attribute changed.
		bool ResolveIndex(XMLElement* apObj, const XMLElement* apEdited, XMLElement* apSection, const cEditorTables& aTables)
		{
			cIndexAttr index;
			if(GetIndexAttr(apObj->Name(), index) == false) return false;
			const std::string* pPath = aTables.Path(index.mpTable, apEdited->IntAttribute(index.mpAttr, -1));
			if(pPath == NULL) return false;
			int lLocal = apObj->IntAttribute(index.mpAttr, -1);
			if(apObj->Attribute(index.mpAttr) && SectionPath(apSection, index.mpTable, lLocal) == *pPath) return false;
			apObj->SetAttribute(index.mpAttr, SectionFindOrAddPath(apSection, index.mpTable, *pPath));
			return true;
		}

		bool UpdateObject(XMLElement* apOriginal, const XMLElement* apEdited, XMLElement* apSection, const cEditorTables& aTables)
		{
			bool bChanged = false;
			cIndexAttr index;
			bool bHasIndex = GetIndexAttr(apOriginal->Name(), index);
			for(const XMLAttribute* pAttr = apEdited->FirstAttribute(); pAttr; pAttr = pAttr->Next())
			{
				const char* pName = pAttr->Name();
				if(std::strcmp(pName, "ID") == 0 || std::strcmp(pName, "GUID") == 0) continue;
				if(bHasIndex && std::strcmp(pName, index.mpAttr) == 0) continue;
				const char* pOriginal = apOriginal->Attribute(pName);
				if(pOriginal == NULL || ValuesEqual(pOriginal, pAttr->Value())) continue;
				apOriginal->SetAttribute(pName, pAttr->Value());
				bChanged = true;
			}
			if(ResolveIndex(apOriginal, apEdited, apSection, aTables)) bChanged = true;

			// User variables: values by name, for variables the original has.
			const XMLElement* pEditedVars = apEdited->FirstChildElement("UserVariables");
			XMLElement* pOriginalVars = apOriginal->FirstChildElement("UserVariables");
			if(pEditedVars && pOriginalVars)
			{
				for(const XMLElement* pVar = pEditedVars->FirstChildElement("Var"); pVar; pVar = pVar->NextSiblingElement("Var"))
				{
					const char* pName = Attr(pVar, "Name", NULL);
					const char* pValue = Attr(pVar, "Value", NULL);
					if(pName == NULL || pValue == NULL) continue;
					for(XMLElement* pOrig = pOriginalVars->FirstChildElement("Var"); pOrig; pOrig = pOrig->NextSiblingElement("Var"))
					{
						if(std::strcmp(Attr(pOrig, "Name", ""), pName) != 0) continue;
						const char* pOrigValue = Attr(pOrig, "Value", NULL);
						if(pOrigValue == NULL || ValuesEqual(pOrigValue, pValue)) break;
						pOrig->SetAttribute("Value", pValue);
						bChanged = true;
						break;
					}
				}
			}
			return bChanged;
		}

		// Track an editor object created from scratch belongs to.
		const char* TrackForNewObject(const std::string& asCategory, const std::string& asType)
		{
			if(asCategory == "Primitives") return "Primitive";
			if(asType == "StaticObject") return "StaticObject";
			if(asType == "Decal") return "Decal";
			if(asType == "Entity") return "Entity";
			if(asType == "Area") return "Area";
			if(asType == "LightExclude") return "Area";
			if(IsHpmLightType(asType)) return "Light";
			if(asType == "Billboard") return "Billboard";
			if(asType == "ParticleSystem") return "ParticleSystem";
			if(asType == "Sound") return "Sound";
			if(asType == "FogArea") return "FogArea";
			return NULL;
		}

		XMLElement* GetEditorSection(XMLDocument* apDoc, const std::string& asTrack)
		{
			XMLElement* pRoot = apDoc->RootElement();
			if(pRoot == NULL)
			{
				pRoot = apDoc->NewElement(("HPLMapTrack_" + asTrack).c_str());
				apDoc->InsertEndChild(pRoot);
			}
			XMLElement* pSection = pRoot->FirstChildElement("Section");
			for(; pSection; pSection = pSection->NextSiblingElement("Section"))
				if(std::strcmp(Attr(pSection, "Name", ""), kHpmEditorSectionName) == 0) break;
			if(pSection == NULL)
			{
				pSection = apDoc->NewElement("Section");
				pSection->SetAttribute("Name", kHpmEditorSectionName);
				pRoot->InsertEndChild(pSection);
			}
			if(pSection->FirstChildElement("Objects") == NULL)
				pSection->InsertEndChild(apDoc->NewElement("Objects"));
			return pSection;
		}

		void ApplyGlobalSettings(const XMLElement* apMapData, XMLDocument* apMainDoc, cHpmApplyStats& aStats)
		{
			XMLElement* pRoot = apMainDoc ? apMainDoc->RootElement() : NULL;
			XMLElement* pGlobal = pRoot ? pRoot->FirstChildElement("GlobalSettings") : NULL;
			if(pGlobal == NULL) return;

			struct cMapping { const char* mpElement; const char* mpFrom; const char* mpTo; };
			static const cMapping vMappings[] = {
				{"Fog", "FogActive", "Active"}, {"Fog", "FogCulling", "Culling"}, {"Fog", "FogColor", "Color"},
				{"Fog", "FogStart", "FadeStart"}, {"Fog", "FogEnd", "FadeEnd"}, {"Fog", "FogFalloffExp", "FalloffExp"},
				{"SkyBox", "SkyBoxActive", "Active"}, {"SkyBox", "SkyBoxColor", "Color"}, {"SkyBox", "SkyBoxTexture", "Texture"},
				{"SkyBox", "SkyBoxLightBrightness", "LightBrightness"}, {"SkyBox", "SkyBoxLightColor", "LightColor"},
				{"DirLight", "DirLightAngularRadius", "AngularRadius"},
			};
			for(const cMapping& mapping : vMappings)
			{
				const char* pValue = apMapData->Attribute(mapping.mpFrom);
				if(pValue == NULL) continue;
				XMLElement* pElem = pGlobal->FirstChildElement(mapping.mpElement);
				if(pElem == NULL)
				{
					pElem = apMainDoc->NewElement(mapping.mpElement);
					pGlobal->InsertEndChild(pElem);
				}
				const char* pOriginal = pElem->Attribute(mapping.mpTo);
				if(pOriginal && ValuesEqual(pOriginal, pValue)) continue;
				pElem->SetAttribute(mapping.mpTo, pValue);
				aStats.mbMainChanged = true;
			}
		}
	}

	bool ApplyHplMapToHpm(const tinyxml2::XMLElement* apEditorLevel,
						  tinyxml2::XMLDocument* apMainDoc,
						  const std::vector<std::pair<std::string, tinyxml2::XMLDocument*> >& avTracks,
						  const std::set<std::string>& avLoadedGuids,
						  cHpmApplyStats* apStats)
	{
		cHpmApplyStats localStats;
		cHpmApplyStats& stats = apStats ? *apStats : localStats;

		const XMLElement* pMapData = apEditorLevel ? apEditorLevel->FirstChildElement("MapData") : NULL;
		const XMLElement* pContents = pMapData ? pMapData->FirstChildElement("MapContents") : NULL;
		if(pContents == NULL) return false;

		ApplyGlobalSettings(pMapData, apMainDoc, stats);

		cEditorTables tables;
		for(const char* pTable : {"FileIndex_StaticObjects", "FileIndex_Entities", "FileIndex_Decals"})
			tables.m_mapTables[pTable] = ReadEditorTable(pContents, pTable);

		//////////////////////////////
		// Editor objects by GUID
		struct cEdited { const XMLElement* mpElem; std::string msCategory; bool mbMatched; };
		std::vector<cEdited> vEdited;
		std::map<std::string, size_t> mapByGuid;
		for(const char* pCategory : {"StaticObjects", "Primitives", "Decals", "Entities"})
		{
			const XMLElement* pList = pContents->FirstChildElement(pCategory);
			for(const XMLElement* pObj = pList ? pList->FirstChildElement() : NULL; pObj; pObj = pObj->NextSiblingElement())
			{
				std::string sGuid = Attr(pObj, "GUID", "");
				std::transform(sGuid.begin(), sGuid.end(), sGuid.begin(), [](unsigned char c) { return (char)std::tolower(c); });
				if(sGuid.empty() == false && mapByGuid.count(sGuid) == 0) mapByGuid[sGuid] = vEdited.size();
				vEdited.push_back({pObj, pCategory, false});
			}
		}

		// Written element -> editor GUID, for the remap after all edits.
		std::map<const XMLElement*, std::string> mapOrigin;
		auto EditorGuid = [](const XMLElement* apElem) {
			std::string sGuid = Attr(apElem, "GUID", "");
			std::transform(sGuid.begin(), sGuid.end(), sGuid.begin(), [](unsigned char c) { return (char)std::tolower(c); });
			return sGuid;
		};

		//////////////////////////////
		// Update / delete the original objects
		for(const std::pair<std::string, XMLDocument*>& track : avTracks)
		{
			XMLElement* pRoot = track.second ? track.second->RootElement() : NULL;
			if(pRoot == NULL) continue;

			struct cOriginal { XMLElement* mpObj; XMLElement* mpSection; std::string msKey; };
			std::vector<cOriginal> vOriginals;
			int lSection = 0;
			for(XMLElement* pSection = pRoot->FirstChildElement("Section"); pSection;
				pSection = pSection->NextSiblingElement("Section"), ++lSection)
			{
				XMLElement* pObjects = pSection->FirstChildElement("Objects");
				if(pObjects == NULL) continue;
				const char* pSectionName = Attr(pSection, "Name", "");
				int lOrdinal = 0;
				for(XMLElement* pObj = pObjects->FirstChildElement(); pObj; pObj = pObj->NextSiblingElement(), ++lOrdinal)
				{
					if(HpmIsConvertedObject(track.first, pObj))
						vOriginals.push_back({pObj, pSection, HpmObjectKey(track.first, lSection, pSectionName, lOrdinal)});
				}
			}

			// Keys are taken before anything is removed: ordinals must match import.
			for(const cOriginal& original : vOriginals)
			{
				std::map<std::string, size_t>::iterator it = mapByGuid.find(original.msKey);
				if(it != mapByGuid.end())
				{
					vEdited[it->second].mbMatched = true;
					mapOrigin[original.mpObj] = it->first;
					if(UpdateObject(original.mpObj, vEdited[it->second].mpElem, original.mpSection, tables))
					{
						++stats.mlUpdated;
						stats.msChangedTracks.insert(track.first);
					}
				}
				else if(avLoadedGuids.count(original.msKey))
				{
					original.mpObj->Parent()->DeleteChild(original.mpObj);
					++stats.mlDeleted;
					stats.msChangedTracks.insert(track.first);
				}
			}
		}

		//////////////////////////////
		// New objects
		for(const cEdited& edited : vEdited)
		{
			if(edited.mbMatched) continue;
			const char* pTrack = TrackForNewObject(edited.msCategory, edited.mpElem->Name());
			XMLDocument* pDoc = NULL;
			for(const std::pair<std::string, XMLDocument*>& track : avTracks)
				if(pTrack && track.first == pTrack) pDoc = track.second;
			if(pDoc == NULL)
			{
				++stats.mlUnroutable;
				continue;
			}

			XMLElement* pSection = GetEditorSection(pDoc, pTrack);
			XMLElement* pCopy = edited.mpElem->DeepClone(pDoc)->ToElement();
			pCopy->DeleteAttribute("GUID");
			cIndexAttr index;
			if(GetIndexAttr(pCopy->Name(), index))
			{
				pCopy->DeleteAttribute(index.mpAttr);
				ResolveIndex(pCopy, edited.mpElem, pSection, tables);
			}
			pSection->FirstChildElement("Objects")->InsertEndChild(pCopy);
			std::string sGuid = EditorGuid(edited.mpElem);
			if(sGuid.empty() == false) mapOrigin[pCopy] = sGuid;
			++stats.mlAdded;
			stats.msChangedTracks.insert(pTrack);
		}

		//////////////////////////////
		// Keys after the write
		for(const std::pair<std::string, XMLDocument*>& track : avTracks)
		{
			XMLElement* pRoot = track.second ? track.second->RootElement() : NULL;
			if(pRoot == NULL) continue;
			int lSection = 0;
			for(XMLElement* pSection = pRoot->FirstChildElement("Section"); pSection;
				pSection = pSection->NextSiblingElement("Section"), ++lSection)
			{
				XMLElement* pObjects = pSection->FirstChildElement("Objects");
				if(pObjects == NULL) continue;
				const char* pSectionName = Attr(pSection, "Name", "");
				int lOrdinal = 0;
				for(XMLElement* pObj = pObjects->FirstChildElement(); pObj; pObj = pObj->NextSiblingElement(), ++lOrdinal)
				{
					std::map<const XMLElement*, std::string>::iterator it = mapOrigin.find(pObj);
					if(it != mapOrigin.end() && HpmIsConvertedObject(track.first, pObj))
						stats.mmapGuidRemap[it->second] = HpmObjectKey(track.first, lSection, pSectionName, lOrdinal);
				}
			}
		}

		return true;
	}
}
