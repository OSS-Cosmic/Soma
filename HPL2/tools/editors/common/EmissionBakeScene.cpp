#include "EmissionBakeScene.h"

#include "EmissionDdsWriter.h"

#include "EditorActionEntity.h"
#include "EditorBaseClasses.h"
#include "EntityWrapperLight.h"
#include "EntityWrapperLightArea.h"
#include "EntityWrapperLightBaked.h"
#include "EntityWrapperLightBoxEmitter.h"
#include "EntityWrapperLightCylinder.h"
#include "EntityWrapperLightSpot.h"
#include "ModelEditorWorld.h"

#include "graphics/Bitmap.h"
#include "graphics/Image.h"
#include "graphics/Material.h"
#include "graphics/SubMesh.h"
#include "graphics/VertexBuffer.h"
#include "resources/BitmapLoaderHandler.h"
#include "resources/FileSearcher.h"
#include "resources/Resources.h"
#include "scene/MeshEntity.h"
#include "scene/SubMeshEntity.h"
#include "system/Trace.h"

#include <tinyxml2.h>

#include <algorithm>
#include <filesystem>
#include <set>

using namespace hpl;

namespace {

struct cRetailValues
{
	float mfRadius;
	float mfBrightness;
	float mfFlickerOffRadius;
};

// Radius and Brightness that give a light's own intensity at this reach.
cRetailValues RetailValuesOf(iEntityWrapperLight* apLight, float afReach)
{
	cRetailValues values;
	values.mfRadius = afReach;
	values.mfBrightness = afReach > 0 ? apLight->GetEffectiveIntensity() / afReach : 0;
	values.mfFlickerOffRadius = values.mfBrightness > 0 ? apLight->GetFlickerOffValue() / values.mfBrightness : 0;
	return values;
}

void SetRetailValues(tinyxml2::XMLElement* apElement, const cRetailValues& aValues)
{
	apElement->SetAttribute("Radius", aValues.mfRadius);
	apElement->SetAttribute("Brightness", aValues.mfBrightness);
	apElement->SetAttribute("FlickerOffRadius", aValues.mfFlickerOffRadius);
}

std::string U8(const tWString& s) { return cString::To8Char(s); }

// The cube profile of a baked light. The renderer scales what it traces at the
// glass by an estimate that holds this map, so its noise shows as blotches
// where bars cover the bulb: few texels are enough, but many rays for each.
const int kEstimateSize = 32;
const int kEstimateSamples = 32;

cResources* Resources() { return Interface<cEngine>::Get()->GetResources(); }

// "<ent>_<light>_": what every baked file of this light starts with.
tString BakePrefix(const tWString& asEntPath, const tString& asLight)
{
	tString sClean = asLight;
	for (char& c : sClean)
		if (isalnum((unsigned char)c) == 0 && c != '_' && c != '-')
			c = '_';
	return cString::To8Char(cString::SetFileExtW(cString::GetFileNameW(asEntPath), _W(""))) + "_" + sClean + "_";
}

// The same for the glass of one sub mesh. By index: names may be empty or shared.
tString SubMeshPrefix(const tWString& asEntPath, const tString& asLight, int alSubMesh)
{
	return BakePrefix(asEntPath, asLight + "_sm" + std::to_string(alSubMesh));
}

// True for "<prefix><8 hex digits>.dds".
bool IsBakeOf(const tString& asFile, const tString& asPrefix)
{
	if (asFile.size() != asPrefix.size() + 12 || asFile.compare(0, asPrefix.size(), asPrefix) != 0 ||
		asFile.compare(asFile.size() - 4, 4, ".dds") != 0)
		return false;
	for (size_t i = asPrefix.size(); i < asPrefix.size() + 8; ++i)
		if (isxdigit((unsigned char)asFile[i]) == 0)
			return false;
	return true;
}

// Writes a bake beside the entity as "<prefix><content hash>.dds" and gives
// its path relative to the working directory. A changed bake is a new file,
// which the editors load instead of showing the image cached under the old name.
bool WriteBake(iEditorBase* apEditor, const tWString& asEntPath, const tString& asPrefix, const std::vector<uint8_t>& avDds,
			   tString& asFile, std::string& asError)
{
	char sHash[16];
	snprintf(sHash, sizeof(sHash), "%08x", emission::Hash32(avDds));
	const tWString sDir = cString::AddSlashAtEndW(cString::GetFilePathW(asEntPath));
	const tWString sPath = sDir + cString::To16Char(asPrefix + sHash + ".dds");
	if (cPlatform::FileExists(sPath) == false && emission::WriteFile(U8(sPath), avDds) == false)
		return asError = "could not write '" + U8(sPath) + "'", false;
	// The file is new to the resource index.
	Resources()->AddResourceDir(sDir, false);
	asFile = cString::To8Char(apEditor->GetPathRelToWD(sPath));
	return true;
}

// Delete the files "<prefix><8 hex digits>.dds" in the folder other than asCurrent.
void SweepBakes(const std::filesystem::path& aDir, const tString& asPrefix, const tString& asCurrent)
{
	std::error_code ec;
	for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(aDir, ec))
	{
		const tString sName = entry.path().filename().string();
		if (sName != asCurrent && IsBakeOf(sName, asPrefix))
			std::filesystem::remove(entry.path(), ec);
	}
}

} // namespace

//////////////////////////////////////////////////////////////////////////

double cEmissionBakeOutput::MeanTransmission() const
{
	double fMean = 0;
	for (double f : mvFaceMean)
		fMean += f / mvFaceMean.size();
	return fMean;
}

const cEmissionLight* cEmissionBakeScene::FindLight(const tString& asName) const
{
	for (const cEmissionLight& l : mvLights)
		if (l.msName == asName)
			return &l;
	return NULL;
}

iEntityWrapperLight* cEmissionBakeScene::GetWrapper(const cEmissionLight& aLight) const
{
	iEntityWrapper* pEnt = mpWorld ? mpWorld->GetEntity(aLight.mlID) : NULL;
	return pEnt && pEnt->GetTypeID() == eEditorEntityType_Light ? (iEntityWrapperLight*)pEnt : NULL;
}

const emission::Texture* cEmissionBakeScene::LoadTexture(const tWString& asPath)
{
	if (asPath.empty())
		return NULL;
	auto it = mmapTextures.find(asPath);
	if (it != mmapTextures.end())
		return it->second.get();
	std::unique_ptr<emission::Texture>& pOut = mmapTextures[asPath];
	const tString asFile = cString::To8Char(asPath);

	cBitmap* pBmp = Resources()->GetBitmapLoaderHandler()->LoadBitmap(asPath, eBitmapLoadFlag_ForceNoCompression);
	if (pBmp == NULL)
	{
		HPL_Warning("EmissionBaker", false, "Could not load texture '%s'", asFile.c_str());
		return NULL;
	}

	// Channel offsets of R, G, B in each layout this reads.
	int r = 0, g = 0, b = 0;
	bool bKnown = true;
	switch (pBmp->GetPixelFormat())
	{
	case ePixelFormat_RGB:
	case ePixelFormat_RGBA: g = 1; b = 2; break;
	case ePixelFormat_BGR:
	case ePixelFormat_BGRA: r = 2; g = 1; break;
	case ePixelFormat_Luminance:
	case ePixelFormat_LuminanceAlpha:
	case ePixelFormat_Alpha: break;
	default: bKnown = false;
	}
	cBitmapData* pData = pBmp->GetData(0, 0);
	const int w = pBmp->GetWidth(), h = pBmp->GetHeight(), bpp = pBmp->GetBytesPerPixel();
	if (bKnown && pBmp->IsCompressed() == false && pData && pData->mpData && pData->mlSize >= w * h * bpp && bpp > std::max(r, b))
	{
		pOut.reset(new emission::Texture());
		pOut->w = w;
		pOut->h = h;
		pOut->rgb.resize((size_t)w * h * 3);
		for (size_t i = 0; i < (size_t)w * h; ++i)
		{
			const unsigned char* p = pData->mpData + i * bpp;
			pOut->rgb[i * 3] = p[r] / 255.0f;
			pOut->rgb[i * 3 + 1] = p[g] / 255.0f;
			pOut->rgb[i * 3 + 2] = p[b] / 255.0f;
		}
	}
	else
		HPL_Warning("EmissionBaker", false, "Texture '%s' has a pixel format the baker cannot read", asFile.c_str());
	hplDelete(pBmp);
	return pOut.get();
}

const emission::Texture* cEmissionBakeScene::LoadAlphaMask(const tWString& asPath)
{
	if (asPath.empty())
		return NULL;
	auto it = mmapAlphaMasks.find(asPath);
	if (it != mmapAlphaMasks.end())
		return it->second.get();
	std::unique_ptr<emission::Texture>& pOut = mmapAlphaMasks[asPath];
	const tString asFile = cString::To8Char(asPath);

	cBitmap* pBmp = Resources()->GetBitmapLoaderHandler()->LoadBitmap(asPath, eBitmapLoadFlag_ForceNoCompression);
	if (pBmp == NULL)
	{
		HPL_Warning("EmissionBaker", false, "Could not load alpha texture '%s'", asFile.c_str());
		return NULL;
	}

	// A one channel image is the mask itself; otherwise it is the alpha channel,
	// and an image without one cuts nothing out.
	int a = -1;
	bool bKnown = true;
	switch (pBmp->GetPixelFormat())
	{
	case ePixelFormat_Luminance:
	case ePixelFormat_Alpha: a = 0; break;
	case ePixelFormat_LuminanceAlpha: a = 1; break;
	case ePixelFormat_RGBA:
	case ePixelFormat_BGRA: a = 3; break;
	case ePixelFormat_RGB:
	case ePixelFormat_BGR: break;
	default: bKnown = false;
	}
	cBitmapData* pData = pBmp->GetData(0, 0);
	const int w = pBmp->GetWidth(), h = pBmp->GetHeight(), bpp = pBmp->GetBytesPerPixel();
	if (bKnown == false || pBmp->IsCompressed() || pData == NULL || pData->mpData == NULL || pData->mlSize < w * h * bpp || bpp <= a)
		HPL_Warning("EmissionBaker", false, "Alpha texture '%s' has a pixel format the baker cannot read: its cutouts block light", asFile.c_str());
	else if (a >= 0)
	{
		std::unique_ptr<emission::Texture> pMask(new emission::Texture());
		pMask->w = w;
		pMask->h = h;
		pMask->rgb.resize((size_t)w * h * 3);
		bool bCuts = false;
		for (size_t i = 0; i < (size_t)w * h; ++i)
		{
			const float f = pData->mpData[i * bpp + a] / 255.0f;
			bCuts = bCuts || f < 0.5f;
			pMask->rgb[i * 3] = pMask->rgb[i * 3 + 1] = pMask->rgb[i * 3 + 2] = f;
		}
		if (bCuts)
			pOut = std::move(pMask);
	}
	hplDelete(pBmp);
	return pOut.get();
}

//////////////////////////////////////////////////////////////////////////

void cEmissionBakeScene::Refresh(cModelEditorWorld* apWorld)
{
	mpWorld = apWorld;
	mvLights.clear();
	mvSubMeshes.clear();
	mvTris.clear();
	mvMaterials.clear();

	////////////////////////////////////////
	// Lights
	tEntityWrapperMap& mapEntities = apWorld->GetEntities();
	for (tEntityWrapperMapIt it = mapEntities.begin(); it != mapEntities.end(); ++it)
	{
		iEntityWrapper* pEnt = it->second;
		if (pEnt->GetTypeID() != eEditorEntityType_Light)
			continue;
		iEntityWrapperLight* pLight = (iEntityWrapperLight*)pEnt;
		// What a glass bake made is an output, not a bulb to bake.
		if (pLight->GetLightType() == eEditorEntityLightType_Baked || pLight->GetGlassSource().empty() == false)
			continue;
		cEmissionLight light;
		light.msName = pLight->GetName();
		light.mlID = pLight->GetID();
		light.mMatrix = pLight->GetWorldMatrix();
		light.mfSourceRadius = pLight->GetSourceRadius();
		switch (pLight->GetLightType())
		{
		case eEditorEntityLightType_Spot:
			light.mKind = emission::ProfileKind::Spot;
			light.mShape = emission::EmitterShape::Disk;
			light.mfFovDeg = cMath::ToDeg(((cEntityWrapperLightSpot*)pLight)->GetFOV());
			light.mfAspect = ((cEntityWrapperLightSpot*)pLight)->GetAspect();
			break;
		case eEditorEntityLightType_Cylinder:
			light.mKind = emission::ProfileKind::Tube;
			light.mfSourceLength = ((cEntityWrapperLightCylinder*)pLight)->GetSourceLength();
			light.mbCapEnds = ((cEntityWrapperLightCylinder*)pLight)->GetCapEnds();
			break;
		case eEditorEntityLightType_Area:
		{
			cEntityWrapperLightArea* pArea = (cEntityWrapperLightArea*)pLight;
			light.mShape = pArea->IsDisk() ? emission::EmitterShape::Ellipse : emission::EmitterShape::Rect;
			light.mvShapeSize = emission::Vec3(0, pArea->GetWidth(), pArea->GetHeight());
			break;
		}
		case eEditorEntityLightType_BoxEmitter:
		{
			const cVector3f& vSize = ((cEntityWrapperLightBoxEmitter*)pLight)->GetSourceSize();
			light.mShape = emission::EmitterShape::Box;
			light.mvShapeSize = emission::Vec3(vSize.x, vSize.y, vSize.z);
			break;
		}
		default:
			break;
		}
		mvLights.push_back(light);
	}
	std::sort(mvLights.begin(), mvLights.end(), [](const cEmissionLight& a, const cEmissionLight& b) { return a.mlID < b.mlID; });

	////////////////////////////////////////
	// Mesh, placed as the editor shows it
	cMeshEntity* pMesh = apWorld->GetMesh();
	for (int i = 0; pMesh && i < pMesh->GetSubMeshEntityNum(); ++i)
	{
		cSubMeshEntity* pSubEnt = pMesh->GetSubMeshEntity(i);
		cVertexBuffer* pVtx = pSubEnt->GetSubMesh()->GetVertexBuffer();
		const cMatrixf mtx = pSubEnt->GetWorldMatrix();
		cEmissionSubMesh sub;
		sub.msName = pSubEnt->GetSubMesh()->GetName();
		sub.mlFirstTri = (int)mvTris.size();
		sub.mlMaterial = (int)mvMaterials.size();

		emission::Material mat;
		if (cMaterial* pMat = pSubEnt->GetMaterial())
		{
			if (Image* pImage = pMat->GetImage(eMaterialTexture_Illumination))
				mat.illum = LoadTexture(pImage->GetFullPath());
			if (Image* pImage = pMat->GetImage(eMaterialTexture_NMap))
				mat.normal = LoadTexture(pImage->GetFullPath());
			// Only alpha tested materials have holes.
			if (pMat->GetAlphaMode() == eMaterialAlphaMode_Trans)
				if (Image* pImage = pMat->GetImage(eMaterialTexture_Alpha))
					mat.alpha = LoadAlphaMask(pImage->GetFullPath());
		}
		mvMaterials.push_back(mat);

		const float* pPos = pVtx ? pVtx->GetFloatArray(eVertexBufferElement_Position) : NULL;
		const float* pNormals = pVtx ? pVtx->GetFloatArray(eVertexBufferElement_Normal) : NULL;
		const int normalStride = pNormals ? pVtx->GetElementNum(eVertexBufferElement_Normal) : 0;
		const float* pUv = pVtx ? pVtx->GetFloatArray(eVertexBufferElement_Texture0) : NULL;
		const unsigned int* pIdx = pVtx ? pVtx->GetIndices() : NULL;
		if (pPos && pIdx)
		{
			const int lPosNum = pVtx->GetElementNum(eVertexBufferElement_Position);
			const int lUvNum = pUv ? pVtx->GetElementNum(eVertexBufferElement_Texture0) : 0;
			for (int t = 0; t + 2 < pVtx->GetIndexNum(); t += 3)
			{
				emission::Triangle tri;
				tri.subMesh = i;
				tri.index = t / 3;
				tri.material = sub.mlMaterial;
				for (int k = 0; k < 3; ++k)
				{
					unsigned int v = pIdx[t + k];
					cVector3f p = cMath::MatrixMul(mtx, cVector3f(pPos[v * lPosNum], pPos[v * lPosNum + 1], pPos[v * lPosNum + 2]));
					tri.p[k] = emission::Vec3(p.x, p.y, p.z);
					if (normalStride >= 3)
					{
						const float* n = pNormals + v * normalStride;
						auto dir = cMath::MatrixMul3x3(mtx,cVector3f(n[0],n[1],n[2]));
						tri.outward = tri.outward + emission::Vec3(dir.x,dir.y,dir.z);
					}
					if (lUvNum >= 2)
					{
						tri.uv[k][0] = pUv[v * lUvNum];
						// The engine's V runs down the image; the baker samples with V up.
						tri.uv[k][1] = -pUv[v * lUvNum + 1];
					}
				}
				mvTris.push_back(tri);
			}
		}
		sub.mlTriCount = (int)mvTris.size() - sub.mlFirstTri;
		mvSubMeshes.push_back(sub);
	}
}

//////////////////////////////////////////////////////////////////////////

emission::LightConfig cEmissionBakeScene::DefaultConfig(const cEmissionLight& aLight) const
{
	emission::LightConfig cfg;
	cVector3f vPos = aLight.mMatrix.GetTranslation();
	cfg.origin = emission::Vec3(vPos.x, vPos.y, vPos.z);
	// The emitter disk faces where a spot points; other lights have no facing.
	if (aLight.mKind == emission::ProfileKind::Spot)
	{
		cVector3f vFwd = cMath::MatrixMul3x3(aLight.mMatrix, cVector3f(0, 0, -1));
		cfg.axis = emission::Vec3(vFwd.x, vFwd.y, vFwd.z);
	}
	if (aLight.mKind == emission::ProfileKind::Tube)
	{
		cfg.radius = aLight.mfSourceRadius > 0 ? aLight.mfSourceRadius : 0.02;
		cfg.emitEnds = aLight.mbCapEnds == false;
	}
	else if (aLight.mShape == emission::EmitterShape::Sphere)
		cfg.radius = aLight.mfSourceRadius;
	cfg.rules.push_back(emission::FaceRule());
	return cfg;
}

bool cEmissionBakeScene::ResolveEmitter(const cEmissionLight& aLight, const emission::LightConfig& aConfig,
										emission::EmitterShape& aShape, emission::Vec3& avSize)
{
	aShape = aLight.mShape;
	if (aConfig.shape != "auto" && emission::ParseShape(aConfig.shape, aShape) == false)
		return false;
	avSize = aConfig.emitterSize;
	for (int i = 0; i < 3; ++i)
		if (avSize[i] <= 0)
			avSize[i] = aLight.mvShapeSize[i];
	return true;
}

void cEmissionBakeScene::ResolveRoles(const emission::LightConfig& aLight, std::vector<emission::Role>& avRoles,
									  std::vector<std::string>& avWarnings, bool abDecideMasks)
{
	std::vector<emission::SubMeshInfo> vInfo;
	for (const cEmissionSubMesh& sub : mvSubMeshes)
		vInfo.push_back({ sub.msName, sub.mlTriCount });
	std::vector<std::vector<emission::TriRole>> vRoles;
	emission::ResolveRoles(aLight, vInfo, vRoles, avWarnings);

	avRoles.resize(mvTris.size());
	for (size_t i = 0; i < mvTris.size(); ++i)
	{
		emission::Triangle& tri = mvTris[i];
		const emission::TriRole& role = vRoles[tri.subMesh][tri.index];
		tri.role = role.role;
		tri.threshold = role.threshold;
		tri.strength = role.strength;
		avRoles[i] = role.role;
		if (abDecideMasks && role.role == emission::Role::IllumMask)
		{
			const emission::Texture* pIllum = mvMaterials[tri.material].illum;
			emission::Vec3 c;
			if (pIllum)
				c = pIllum->Sample((tri.uv[0][0] + tri.uv[1][0] + tri.uv[2][0]) / 3, (tri.uv[0][1] + tri.uv[1][1] + tri.uv[2][1]) / 3);
			avRoles[i] = std::max(c.x, std::max(c.y, c.z)) > role.threshold ? emission::Role::Glass : emission::Role::Occluder;
		}
	}
}

//////////////////////////////////////////////////////////////////////////

bool cEmissionBakeScene::EmitterParams(const cEmissionLight& aLight, const emission::LightConfig& cfg, emission::BakeParams& params, std::string& asError)
{
	params.kind = aLight.mKind;
	params.origin = cfg.origin;
	params.axis = cfg.axis;
	params.radius = cfg.radius;
	if (ResolveEmitter(aLight, cfg, params.shape, params.emitterSize) == false)
		return asError = "unknown emitter shape '" + cfg.shape + "'", false;
	params.spotFov = cfg.spotFov > 0 ? cfg.spotFov : aLight.mfFovDeg;
	params.aspect = cfg.aspect > 0 ? cfg.aspect : aLight.mfAspect;
	params.circular = cfg.circular;
	params.tubeLength = cfg.tubeLength > 0 ? cfg.tubeLength : aLight.mfSourceLength;
	params.emitEnds = cfg.emitEnds;
	if (cfg.map == "auto")
	{
		// The light's local axes in entity space.
		for (int i = 0; i < 3; ++i)
		{
			cVector3f v = cMath::MatrixMul3x3(aLight.mMatrix, cVector3f(i == 0, i == 1, i == 2));
			v.Normalize();
			params.map[i][0] = v.x;
			params.map[i][1] = v.y;
			params.map[i][2] = v.z;
		}
	}
	else if (emission::ParseAxisMap(cfg.map, params.map) == false)
		return asError = "Emitter.Map must be 'auto' or use each model axis once, e.g. 'x,-z,y'", false;
	return true;
}

tString cEmissionBakeScene::BakedWith(const tString& asLight) const
{
	for (const cEmissionLight& light : mvLights)
	{
		iEntityWrapperLight* pWrapper = light.msName == asLight ? NULL : GetWrapper(light);
		const emission::LightConfig* pConfig = pWrapper ? pWrapper->GetEmissionBake() : NULL;
		if (pConfig == NULL || pConfig->mode != "Glass")
			continue;
		const std::vector<std::string> vNames = emission::SplitNames(pConfig->with);
		if (std::find(vNames.begin(), vNames.end(), asLight) != vNames.end())
			return light.msName;
	}
	return "";
}

bool cEmissionBakeScene::BakeLight(iEditorBase* apEditor, const tWString& asEntPath, const tString& asLight, bool abInit,
								   const emission::QualityPreset* apQuality, cEmissionBakeOutput& aOut, std::string& asError)
{
	aOut.msLight = asLight;
	const cEmissionLight* pLight = FindLight(asLight);
	iEntityWrapperLight* pWrapper = pLight ? GetWrapper(*pLight) : NULL;
	if (pWrapper == NULL)
		return asError = "the entity has no light named '" + asLight + "'", false;
	if (asEntPath.empty())
		return asError = "the entity has no file yet: save it once, the profile is written beside it", false;
	const tString sBakedWith = BakedWith(asLight);
	if (sBakedWith.empty() == false)
		return asError = "it is baked together with '" + sBakedWith + "': bake that one, or take this one out of its list", false;
	if (pWrapper->GetEmissionBake() == NULL)
	{
		if (abInit == false)
			return asError = "light '" + asLight + "' has no emission bake settings", false;
		emission::LightConfig defaults = DefaultConfig(*pLight);
		pWrapper->SetEmissionBake(&defaults);
	}
	if (apQuality && (pWrapper->GetEmissionBake()->size != apQuality->size || pWrapper->GetEmissionBake()->samples != apQuality->samples))
	{
		emission::LightConfig changed = *pWrapper->GetEmissionBake();
		changed.size = apQuality->size;
		changed.samples = apQuality->samples;
		pWrapper->SetEmissionBake(&changed);
	}
	const emission::LightConfig cfg = *pWrapper->GetEmissionBake();

	std::vector<emission::Role> vRoles;
	ResolveRoles(cfg, vRoles, aOut.mvWarnings);
	for (emission::Role r : vRoles)
		aOut.mvRoleCount[(int)r]++;

	emission::Scene scene;
	if (cfg.mode == "Emissive")
	{
		if (!mpWorld->GetMesh() || mpWorld->GetMesh()->GetMesh()->GetSkeleton())
			return asError = "emissive faces require a rigid mesh", false;
		for (const auto& group : cfg.overrides)
		{
			if (group.role != emission::Role::Emissive) continue;
			const cEmissionSubMesh* target = NULL;
			for (const auto& sub : mvSubMeshes)
				if (sub.msName == group.subMesh)
				{
					if (target) return asError = "ambiguous emissive submesh: " + group.subMesh, false;
					target = &sub;
				}
			if (!target || (group.triCount >= 0 && target->mlTriCount != group.triCount) ||
				(!group.triangles.empty() && group.triangles.back() >= target->mlTriCount))
				return asError = "mesh changed, repaint emissive faces on " + group.subMesh, false;
		}
		aOut.mbEmissive = true;
		return BakeGlassLight(apEditor, asEntPath, *pLight, pWrapper, scene, { emission::BakeParams() }, {}, aOut, asError);
	}
	if (aOut.mvRoleCount[(int)emission::Role::Emissive])
		return asError = "choose Emissive mode or clear the emissive markings first", false;
	scene.materials = mvMaterials;
	const emission::Texture* pTransmission = LoadTexture(Resources()->GetFileSearcher()->GetFilePath(cfg.transmission));
	if (cfg.transmission.empty() == false && pTransmission == NULL)
		return asError = "could not load transmission texture '" + cfg.transmission + "'", false;
	bool bAnyIllum = false;
	for (emission::Material& mat : scene.materials)
	{
		bAnyIllum = bAnyIllum || mat.illum;
		if (cfg.useNormalMap == false)
			mat.normal = NULL;
		mat.transmission = pTransmission;
	}
	if (aOut.mvRoleCount[(int)emission::Role::IllumMask] > 0 && bAnyIllum == false)
		aOut.mvWarnings.push_back("faces are set to IllumMask but no material has an illumination texture: they all block");
	scene.Build(mvTris);

	emission::BakeParams params;
	if (EmitterParams(*pLight, cfg, params, asError) == false)
		return false;
	params.passOnMiss = cfg.passOnMiss;
	params.ior = cfg.ior;
	params.roughness = cfg.roughness;
	params.normalStrength = cfg.normalStrength;
	params.tint = cfg.tint;
	params.size = cfg.size;
	params.samples = cfg.samples;
	params.receiverDistance = cfg.receiverDistance;
	params.layers = cfg.layers;
	if (cfg.mode == "Glass")
	{
		////////////////////////////////////////
		// The lights baked into the same maps: each with its own emitter, all
		// through this light's optics and faces.
		std::vector<emission::BakeParams> vEmitters(1, params);
		std::vector<iEntityWrapperLight*> vTogether;
		const cColor mainColor = pWrapper->GetDiffuseColor();
		const double fMain = pWrapper->GetEffectiveIntensity();
		for (const std::string& sName : emission::SplitNames(cfg.with))
		{
			if (sName == asLight)
				continue;
			const cEmissionLight* pOther = FindLight(sName);
			iEntityWrapperLight* pOtherWrapper = pOther ? GetWrapper(*pOther) : NULL;
			if (pOtherWrapper == NULL)
				return asError = "cannot bake together with '" + sName + "': the entity has no such light, or it is a baked one", false;
			const emission::LightConfig* pOwn = pOtherWrapper->GetEmissionBake();
			if (pOwn && pOwn->mode == "Glass" && emission::SplitNames(pOwn->with).empty() == false)
				return asError = "cannot bake together with '" + sName + "': it has lights of its own to bake together with", false;

			emission::BakeParams other = params;
			if (EmitterParams(*pOther, pOwn ? *pOwn : DefaultConfig(*pOther), other, asError) == false)
				return asError = "'" + sName + "': " + asError, false;
			const cColor color = pOtherWrapper->GetDiffuseColor();
			const double fOther = pOtherWrapper->GetEffectiveIntensity();
			for (int k = 0; k < 3; ++k)
			{
				const double fFrom = fMain * mainColor.v[k], fPower = fOther * color.v[k];
				if (fPower > 0 && fFrom <= 0)
					return asError = "'" + sName + "' has a colour that '" + asLight + "' has none of: bake from the light with all the colours", false;
				other.power[k] = fPower > 0 ? fPower / fFrom : 0;
			}
			vEmitters.push_back(other);
			vTogether.push_back(pOtherWrapper);
			aOut.mvTogether.push_back(sName);
		}
		return BakeGlassLight(apEditor, asEntPath, *pLight, pWrapper, scene, vEmitters, vTogether, aOut, asError);
	}
	if (cfg.with.empty() == false)
		aOut.mvWarnings.push_back("only a Glass bake holds several lights: this one leaves out '" + cfg.with + "'");

	emission::BakeResult result;
	if (emission::Bake(scene, params, result, asError) == false)
		return false;
	aOut.mvFaceMean = result.faceMean;

	if (WriteBake(apEditor, asEntPath, BakePrefix(asEntPath, asLight), emission::EncodeDds(result.faces), aOut.msProfile, asError) == false)
		return false;
	aOut.mbChanged = pWrapper->GetEmissionProfile() != aOut.msProfile;
	if (aOut.mbChanged)
		apEditor->AddAction(pWrapper->CreateSetPropertyActionString(eLightStr_EmissionProfile, aOut.msProfile));
	// The light shines itself again; lights left from a glass bake would double it.
	if (pWrapper->IsBakeSource())
	{
		tEntityWrapperMap& mapEntities = mpWorld->GetEntities();
		for (tEntityWrapperMapIt it = mapEntities.begin(); it != mapEntities.end(); ++it)
			if (it->second->GetTypeID() == eEditorEntityType_Light && ((iEntityWrapperLight*)it->second)->GetGlassSource() == asLight)
				aOut.mvWarnings.push_back("light '" + it->second->GetName() + "' from the glass bake still exists: delete it");
		apEditor->AddAction(pWrapper->CreateSetPropertyActionBool(eLightBool_BakeSource, false));
		aOut.mbChanged = true;
	}

	////////////////////////////////////////
	// The profile stands for the fixture, so the fixture must not shadow the
	// light as well: its bounds in the light's space.
	cVector3f vCenter, vSize;
	if (FixtureBox(pLight->mMatrix, vCenter, vSize))
	{
		cVector3f vOldCenter, vOldSize;
		pWrapper->GetProperty(eLightVec3f_ShadowExcludeCenter, vOldCenter);
		pWrapper->GetProperty(eLightVec3f_ShadowExcludeSize, vOldSize);
		if ((vCenter - vOldCenter).Length() > 1e-4f || (vSize - vOldSize).Length() > 1e-4f)
		{
			apEditor->AddAction(pWrapper->CreateSetPropertyActionVector3f(eLightVec3f_ShadowExcludeCenter, vCenter));
			apEditor->AddAction(pWrapper->CreateSetPropertyActionVector3f(eLightVec3f_ShadowExcludeSize, vSize));
			aOut.mbChanged = true;
		}
	}
	return true;
}

bool cEmissionBakeScene::FixtureBox(const cMatrixf& aMatrix, cVector3f& avCenter, cVector3f& avSize) const
{
	if (mvTris.empty())
		return false;
	const cMatrixf mtxInv = cMath::MatrixInverse(aMatrix);
	cVector3f vMin(1e30f), vMax(-1e30f);
	for (const emission::Triangle& tri : mvTris)
		for (int k = 0; k < 3; ++k)
		{
			cVector3f p = cMath::MatrixMul(mtxInv, cVector3f((float)tri.p[k].x, (float)tri.p[k].y, (float)tri.p[k].z));
			for (int i = 0; i < 3; ++i)
			{
				vMin.v[i] = std::min(vMin.v[i], p.v[i]);
				vMax.v[i] = std::max(vMax.v[i], p.v[i]);
			}
		}
	avCenter = (vMin + vMax) * 0.5f;
	avSize = vMax - vMin + cVector3f(0.02f);
	return true;
}

//////////////////////////////////////////////////////////////////////////

bool cEmissionBakeScene::BakeGlassLight(iEditorBase* apEditor, const tWString& asEntPath, const cEmissionLight& aLight,
										iEntityWrapperLight* apBulb, const emission::Scene& aScene, const std::vector<emission::BakeParams>& avEmitters,
										const std::vector<iEntityWrapperLight*>& avTogether, cEmissionBakeOutput& aOut, std::string& asError)
{
	const emission::BakeParams& aParams = avEmitters[0];
	cVector3f vCenter, vSize;
	if (FixtureBox(aLight.mMatrix, vCenter, vSize) == false)
		return asError = "the entity has no mesh: there is no glass to bake", false;

	////////////////////////////////////////
	// What each sub mesh's glass sends out. The rays are the same every time,
	// so the parts add up to the light that leaves through all of the glass.
	struct cPart
	{
		int mlSubMesh;
		emission::GlassResult mGlass;
		emission::EmissivePatch patch;
	};
	std::vector<cPart> vParts;
	double fTotal = 0;
	int lMixed = 0;
	const bool painted = aOut.mbEmissive;
	if (painted)
	{
		for (auto& patch : emission::BuildEmissivePatches(mvTris))
		{
			cPart part;
			part.mlSubMesh = patch.subMesh;
			part.patch = std::move(patch);
			vParts.push_back(std::move(part));
		}
	}
	else for (int i = 0; i < (int)mvSubMeshes.size(); ++i)
	{
		bool bGlass = false;
		for (int t = 0; t < mvSubMeshes[i].mlTriCount && bGlass == false; ++t)
		{
			const emission::Role role = mvTris[mvSubMeshes[i].mlFirstTri + t].role;
			bGlass = role == emission::Role::Glass || role == emission::Role::IllumMask;
		}
		if (bGlass == false)
			continue;
		std::vector<emission::BakeParams> vEmitters = avEmitters;
		for (emission::BakeParams& emitter : vEmitters)
			emitter.subMesh = i;
		cPart part;
		part.mlSubMesh = i;
		// No light through this one is not an error; the parameters were the same
		// for all, so a real one shows below as no part at all.
		if (emission::BakeGlassEmission(aScene, vEmitters, part.mGlass, asError) == false)
			continue;
		fTotal += part.mGlass.totalFlux;
		vParts.push_back(std::move(part));
	}
	if (!painted && vParts.empty())
	{
		if (asError.empty())
			asError = "no face of the mesh is glass";
		return false;
	}
	asError.clear();
	// All the light the bulbs send out, as multiples of this one's.
	double fPower = 0;
	for (const emission::BakeParams& emitter : avEmitters)
		fPower += (emitter.power.x + emitter.power.y + emitter.power.z) / 3;
	const double fFull = 4 * 3.14159265358979323846 * fPower;

	// Stray bright texels of a housing are not worth a light.
	const double fMinShare = 0.01;
	for (size_t i = 0; !painted && i < vParts.size();)
	{
		if (vParts[i].mGlass.totalFlux >= fMinShare * fTotal)
		{
			lMixed += vParts[i].mGlass.mixedTexels;
			++i;
			continue;
		}
		char sShare[32];
		snprintf(sShare, sizeof(sShare), "%.2g%%", vParts[i].mGlass.totalFlux / fTotal * 100);
		aOut.mvWarnings.push_back("sub mesh '" + mvSubMeshes[vParts[i].mlSubMesh].msName + "' sends out only " + sShare + " of the light: it gets no baked light");
		vParts.erase(vParts.begin() + i);
	}
	if (lMixed > 0)
		aOut.mvWarnings.push_back(std::to_string(lMixed) + " texels of the glow maps are shared by glass and housing faces: "
								  "housing there reads as glass (flag the faces, or bake in Profile mode)");

	////////////////////////////////////////
	// The bulb's axes in entity space: the boxes below are in them.
	const cMatrixf& m = aLight.mMatrix;
	emission::Vec3 axes[3];
	for (int k = 0; k < 3; ++k)
	{
		cVector3f v(0);
		v.v[k] = 1;
		v = cMath::MatrixMul3x3(m, v);
		v.Normalize();
		axes[k] = emission::Vec3(v.x, v.y, v.z);
	}
	const cVector3f vOrigin = m.GetTranslation();
	const emission::Vec3 origin(vOrigin.x, vOrigin.y, vOrigin.z);
	auto middle = [](const emission::Vec3& lo, const emission::Vec3& hi) {
		return cVector3f((float)(lo.x + hi.x) * 0.5f, (float)(lo.y + hi.y) * 0.5f, (float)(lo.z + hi.z) * 0.5f);
	};
	auto extent = [](const emission::Vec3& lo, const emission::Vec3& hi) {
		return cVector3f((float)(hi.x - lo.x), (float)(hi.y - lo.y), (float)(hi.z - lo.z)) + cVector3f(0.02f);
	};
	emission::Vec3 bulbLo, bulbHi;
	emission::EmitterBounds(aParams, axes, origin, bulbLo, bulbHi);
	for (size_t i = 1; i < avEmitters.size(); ++i)
	{
		emission::Vec3 lo, hi;
		emission::EmitterBounds(avEmitters[i], axes, origin, lo, hi);
		for (int k = 0; k < 3; ++k)
		{
			bulbLo[k] = std::min(bulbLo[k], lo[k]);
			bulbHi[k] = std::max(bulbHi[k], hi[k]);
		}
	}
	cVector3f vRotation;
	apBulb->GetProperty(eObjVec3f_Rotation, vRotation);

	////////////////////////////////////////
	// The lights an earlier bake of this bulb left: its baked lights, and the
	// box emitter proxy bakes made before there were any.
	std::vector<cEntityWrapperLightBaked*> vOld;
	iEntityWrapperLight* pLegacy = NULL;
	std::vector<iEntityWrapperLight*> vOthers;
	tIntList lstDelete;
	std::set<tString> setSources; // lights with a baked light of their own
	tEntityWrapperMap& mapEntities = mpWorld->GetEntities();
	for (tEntityWrapperMapIt it = mapEntities.begin(); it != mapEntities.end(); ++it)
	{
		if (it->second->GetTypeID() != eEditorEntityType_Light)
			continue;
		iEntityWrapperLight* pLight = (iEntityWrapperLight*)it->second;
		const bool bOwn = pLight->GetGlassSource() == aLight.msName;
		// What a light now baked together with this one got when baked alone.
		if (bOwn == false && std::find(aOut.mvTogether.begin(), aOut.mvTogether.end(), pLight->GetGlassSource()) != aOut.mvTogether.end())
		{
			lstDelete.push_back(pLight->GetID());
			continue;
		}
		if (pLight->GetGlassSource().empty() == false)
			setSources.insert(pLight->GetGlassSource());
		if (pLight->GetLightType() == eEditorEntityLightType_Baked)
		{
			if (bOwn)
				vOld.push_back((cEntityWrapperLightBaked*)pLight);
		}
		else if (bOwn)
			pLegacy = pLight;
		else if (pLight->GetGlassSource().empty())
			vOthers.push_back(pLight);
	}

	if (painted && vParts.empty() && (aOut.mvRoleCount[(int)emission::Role::Emissive] ||
		std::none_of(vOld.begin(),vOld.end(),[](auto* l) { return l->GetEmissivePatch() >= 0; })))
		return asError = "mark at least one nondegenerate emissive face", false;

	std::unique_ptr<cEditorActionCompoundAction> pActions(hplNew(cEditorActionCompoundAction, ("Bake emission")));
	aOut.mvFaceMean.assign(6, 0);

	for (const cPart& part : vParts)
	{
		const cEmissionSubMesh& sub = mvSubMeshes[part.mlSubMesh];

		cEmissionBakedLight baked;
		baked.msSubMesh = sub.msName;
		baked.mlSubMesh = part.mlSubMesh;
		cVector3f vGlassSize, vBulbCenter(0), vBulbSize(0), vExcludeCenter(0), vPos;
		if (painted)
		{
			const auto& patch = part.patch;
			baked.mlPatch = patch.faces.front();
			baked.mfWeightedArea = patch.weightedArea;
			const auto map = emission::FaceStrengthMap(patch, &mvTris[sub.mlFirstTri]);
			const auto prefix = SubMeshPrefix(asEntPath,aLight.msName,part.mlSubMesh) +
				"faces_" + std::to_string(baked.mlPatch) + "_";
			if (!WriteBake(apEditor, asEntPath, prefix, emission::EncodeDdsFloat(map), baked.msGlow, asError))
				return false;
			auto vec = [](emission::Vec3 p) { return cVector3f((float)p.x,(float)p.y,(float)p.z); };
			vPos = vec(patch.center);
			vGlassSize = vec(patch.size);
			vSize = vGlassSize;
			cMatrixf frame = cMatrixf::Identity;
			frame.SetRight(vec(patch.x));
			frame.SetUp(vec(patch.y));
			frame.SetForward(vec(patch.normal));
			vRotation = cMath::MatrixToEulerAngles(frame.GetTranspose(), eEulerRotationOrder_XYZ);
		}
		else
		{
			// For every path that traces no ray at the fixture: what leaves per
			// direction, as a cube around the bulb.
			std::vector<emission::BakeParams> vEstimate = avEmitters;
			for (emission::BakeParams& estimate : vEstimate)
			{
				const bool bTube = estimate.kind == emission::ProfileKind::Tube;
				estimate.kind = emission::ProfileKind::Cube;
				estimate.size = kEstimateSize;
				estimate.samples = kEstimateSamples;
				estimate.subMesh = part.mlSubMesh;
				if (bTube)
				{
					// The cube has no tube of its own: a bar as long and as thick, not a
					// ball at the middle of it.
					estimate.shape = emission::EmitterShape::Box;
					estimate.emitterSize = emission::Vec3(estimate.tubeLength, 2 * estimate.radius, 2 * estimate.radius);
				}
			}
			emission::BakeResult profile;
			std::string sProfileError;
			if ((vEstimate.size() == 1 ? emission::Bake(aScene, vEstimate[0], profile, sProfileError)
									  : emission::BakeCubeProfile(aScene, vEstimate, profile, sProfileError)) == false)
			{
				// Where the profile is black the glass adds nothing either.
				aOut.mvWarnings.push_back("the light through sub mesh '" + sub.msName + "' does not get out of the fixture: it gets no baked light");
				continue;
			}

			emission::Vec3 lo, hi;
			if (emission::GlassBounds(aScene, aParams.size, axes, origin, lo, hi, part.mlSubMesh) == false)
				continue;
			for (size_t k = 0; k < aOut.mvFaceMean.size() && k < profile.faceMean.size(); ++k)
				aOut.mvFaceMean[k] += profile.faceMean[k] / fPower;
			// The profile holds up to 1, and the renderer lets the glass exceed it
			// by up to kRcVisibilityMax (RcTypes.h).
			float fPeak = 0;
			for (const auto& chain : profile.faces)
				for (float f : chain[0].rgb)
					fPeak = std::max(fPeak, f);
			if (fPeak > 6)
				aOut.mvWarnings.push_back("the lights together are over 6 times '" + aLight.msName + "' in some directions, and the brightest spots may be cut: bake from the strongest light, or make it stronger");

			baked.mfGlassFlux = part.mGlass.totalFlux / fFull;
			aOut.mfGlassFlux += baked.mfGlassFlux;
			const tString sPrefix = SubMeshPrefix(asEntPath, aLight.msName, part.mlSubMesh);
			if (WriteBake(apEditor, asEntPath, sPrefix + "glow_", emission::EncodeDdsFloat(part.mGlass.glow), baked.msGlow, asError) == false ||
				WriteBake(apEditor, asEntPath, sPrefix + "lobe_", emission::EncodeDdsRgba(part.mGlass.lobe), baked.msLobe, asError) == false ||
				WriteBake(apEditor, asEntPath, sPrefix, emission::EncodeDds(profile.faces), baked.msProfile, asError) == false)
				return false;

			// A box emitter around this glass, in the bulb's axes: the run-time rays
			// are aimed at it and at the bulb's own box. The fixture box around the
			// whole mesh is what its shadow rays pass.
			const cVector3f vGlassCenter = middle(lo, hi);
			vGlassSize = extent(lo, hi);
			vBulbCenter = middle(bulbLo, bulbHi) - vGlassCenter;
			vBulbSize = extent(bulbLo, bulbHi);
			vExcludeCenter = vCenter - vGlassCenter;
			vPos = cMath::MatrixMul(m, vGlassCenter);
		}

		// The light of this sub mesh from an earlier bake. By name first: the
		// order of the sub meshes may have changed since.
		cEntityWrapperLightBaked* pLight = NULL;
		int lSameName = 0;
		for (const cEmissionSubMesh& other : mvSubMeshes)
			lSameName += other.msName == sub.msName;
		const bool bByName = sub.msName.empty() == false && lSameName == 1;
		for (cEntityWrapperLightBaked* pOld : vOld)
			if (pLight == NULL && pOld->GetEmissivePatch() == baked.mlPatch && pOld->GetSubMeshName() == sub.msName && (bByName || pOld->GetSubMeshIndex() == part.mlSubMesh))
				pLight = pOld;

		if (pLight == NULL)
		{
			////////////////////////////////////////
			// Starts as the light it follows: colour, brightness, reach, flicker.
			// That is the old proxy if there is one, as it may
			// have been tuned since, then a baked light of this bulb, then the bulb.
			iEntityWrapperLight* pFrom = painted ? apBulb : pLegacy ? pLegacy : (vOld.empty() ? apBulb : vOld[0]);
			tinyxml2::XMLDocument doc;
			tinyxml2::XMLElement* pRoot = doc.NewElement("Lights");
			doc.InsertEndChild(pRoot);
			iEntityWrapperData* pFromData = pFrom->CreateCopyData();
			pFromData->Save(pRoot);
			hplDelete(pFromData);
			tinyxml2::XMLElement* pElem = pRoot->FirstChildElement();
			if (pElem == NULL)
				return asError = "could not read light '" + pFrom->GetName() + "'", false;
			pElem->DeleteChildren();
			pElem->SetName("BakedLight");
			if (painted)
			{
				// The bulb may be an area light, which has no Radius * Brightness.
				SetRetailValues(pElem, RetailValuesOf(apBulb, apBulb->GetEffectiveReach()));
			}
			else
			{
				// As far as the light among them that reaches furthest, at the
				// bulb's own intensity.
				float fReach = apBulb->GetEffectiveReach();
				for (iEntityWrapperLight* pOther : avTogether)
					fReach = std::max(fReach, pOther->GetEffectiveReach());
				if (pFrom == apBulb && fReach > apBulb->GetEffectiveReach() * 1.001f)
					SetRetailValues(pElem, RetailValuesOf(apBulb, fReach));
			}
			iEntityWrapperType* pType = mpWorld->GetEntityTypeByElement(pElem);
			iEntityWrapperData* pData = pType ? pType->CreateData() : NULL;
			if (pData == NULL)
				return asError = "this editor has no baked light type", false;
			pData->Load(pElem);

			baked.msName = aLight.msName + "_Baked_" + (bByName ? sub.msName : std::to_string(part.mlSubMesh));
			if (painted) baked.msName += "_Face_" + std::to_string(baked.mlPatch);
			if (mpWorld->IsNameAvailable(baked.msName) == false)
				baked.msName = mpWorld->GenerateName(baked.msName);
			pData->SetID(-1);
			pData->SetGUID(0);
			pData->SetName(baked.msName);
			pData->SetVec3f(eObjVec3f_Position, vPos);
			pData->SetVec3f(eObjVec3f_Rotation, vRotation);
			pData->SetVec3f(eObjVec3f_Scale, cVector3f(1));
			pData->SetVec3f(eLightBoxEmitterVec3f_SourceSize, vGlassSize);
			pData->SetVec3f(eLightVec3f_ShadowExcludeCenter, vExcludeCenter);
			pData->SetVec3f(eLightVec3f_ShadowExcludeSize, vSize);
			pData->SetVec3f(eLightVec3f_GlassBulbCenter, vBulbCenter);
			pData->SetVec3f(eLightVec3f_GlassBulbSize, vBulbSize);
			// The bulb's gobo stands for the fixture, which the bake has traced.
			pData->SetString(eLightStr_Gobo, "");
			pData->SetString(eLightStr_EmissionProfile, baked.msProfile);
			pData->SetString(eLightStr_GlassEmission, painted ? "" : baked.msGlow);
			pData->SetInt(eLightBakedInt_EmissivePatch, baked.mlPatch);
			pData->SetString(eLightBakedStr_FaceStrengthMap, painted ? baked.msGlow : "");
			if (painted) pData->SetBool(eLightBool_CastShadows, true);
			pData->SetString(eLightStr_GlassLobe, baked.msLobe);
			pData->SetString(eLightStr_GlassSource, aLight.msName);
			pData->SetString(eLightBakedStr_SubMesh, sub.msName);
			pData->SetInt(eLightBakedInt_SubMeshIndex, part.mlSubMesh);
			pData->SetBool(eLightBool_BakeSource, false);
			pActions->AddAction(hplNew(cEditorActionObjectCreate, (mpWorld, pData)));
		}
		else
		{
			////////////////////////////////////////
			// A later bake: the box and the maps only. Brightness, colour and
			// flicker set on the light since are kept.
			vOld.erase(std::find(vOld.begin(), vOld.end(), pLight));
			baked.msName = pLight->GetName();
			if (pLight->GetGoboFilename().empty() == false)
				aOut.mvWarnings.push_back("'" + baked.msName + "' has a gobo on top of its baked maps: clear it if it is a mask of the fixture, which the bake already holds");
			auto setString = [&](int alID, const tString& asValue) {
				tString sOld;
				pLight->GetProperty(alID, sOld);
				if (sOld != asValue)
					pActions->AddAction(pLight->CreateSetPropertyActionString(alID, asValue));
			};
			auto setVector = [&](int alID, const cVector3f& avValue) {
				cVector3f vOldValue;
				pLight->GetProperty(alID, vOldValue);
				if ((vOldValue - avValue).Length() > 1e-4f)
					pActions->AddAction(pLight->CreateSetPropertyActionVector3f(alID, avValue));
			};
			setVector(eObjVec3f_Position, vPos);
			setVector(eObjVec3f_Rotation, vRotation);
			setVector(eLightBoxEmitterVec3f_SourceSize, vGlassSize);
			setVector(eLightVec3f_ShadowExcludeCenter, vExcludeCenter);
			setVector(eLightVec3f_ShadowExcludeSize, vSize);
			setVector(eLightVec3f_GlassBulbCenter, vBulbCenter);
			setVector(eLightVec3f_GlassBulbSize, vBulbSize);
			setString(eLightStr_EmissionProfile, baked.msProfile);
			if (painted)
			{
				setString(eLightBakedStr_FaceStrengthMap, baked.msGlow);
				if (pLight->GetDiffuseColor() != apBulb->GetDiffuseColor())
					pActions->AddAction(pLight->CreateSetPropertyActionColor(eLightCol_Diffuse, apBulb->GetDiffuseColor()));
				// Editor XML stores six significant digits.
				auto differs = [](float a, float b) { return std::abs(a-b) > 5e-6f * std::max(1.f,std::abs(b)); };
				const cRetailValues retail = RetailValuesOf(apBulb, apBulb->GetEffectiveReach());
				const std::pair<int, float> vValues[] = {
					{eLightFloat_Radius, retail.mfRadius},
					{eLightFloat_Brightness, retail.mfBrightness},
					{eLightFloat_FlickerOffRadius, retail.mfFlickerOffRadius},
					{eLightFloat_FalloffPow, apBulb->GetFalloffPow()},
				};
				for (const auto& [id, value] : vValues)
				{
					float oldValue;
					if (pLight->GetProperty(id,oldValue) && differs(oldValue,value))
						pActions->AddAction(pLight->CreateSetPropertyActionFloat(id,value));
				}
			}
			else setString(eLightStr_GlassEmission, baked.msGlow);
			setString(eLightStr_GlassLobe, baked.msLobe);
			if (pLight->GetSubMeshIndex() != part.mlSubMesh)
				pActions->AddAction(pLight->CreateSetPropertyActionInt(eLightBakedInt_SubMeshIndex, part.mlSubMesh));
		}
		aOut.mvBaked.push_back(baked);
	}
	if (!painted && aOut.mvBaked.empty())
		return asError = "no light gets out through the glass: check face roles and layers", false;

	////////////////////////////////////////
	// Lights of glass that sends nothing any more, and the old proxy.
	for (cEntityWrapperLightBaked* pOld : vOld)
		lstDelete.push_back(pOld->GetID());
	if (pLegacy)
		lstDelete.push_back(pLegacy->GetID());
	if (lstDelete.empty() == false)
		pActions->AddAction(hplNew(cEditorActionEntityDelete, (mpWorld, apEditor->GetSelection(), lstDelete)));

	////////////////////////////////////////
	// The baked lights stand for the bulbs, so only those go dark. The
	// entity's other lights may be real ones (a lantern's beams), so they are
	// left as they are, and named so stand-ins for this bulb can be deleted.
	const bool replaceSource = !aOut.mvBaked.empty();
	if (apBulb->IsBakeSource() != replaceSource)
		pActions->AddAction(apBulb->CreateSetPropertyActionBool(eLightBool_BakeSource, replaceSource));
	if (!painted) for (iEntityWrapperLight* pOther : vOthers)
	{
		if (pOther == apBulb)
			continue;
		if (std::find(avTogether.begin(), avTogether.end(), pOther) != avTogether.end())
		{
			if (pOther->IsBakeSource() == false)
				pActions->AddAction(pOther->CreateSetPropertyActionBool(eLightBool_BakeSource, true));
		}
		else if (pOther->IsBakeSource() == false)
			aOut.mvStillOn.push_back(pOther->GetName());
		else if (setSources.count(pOther->GetName()) == 0 && BakedWith(pOther->GetName()).empty())
			aOut.mvWarnings.push_back("light '" + pOther->GetName() + "' is switched off (BakeSource) but no bake holds it: bake it, bake it together with another, or clear BakeSource");
	}

	aOut.mbChanged = pActions->IsEmpty() == false;
	if (aOut.mbChanged)
		apEditor->AddAction(pActions.release());
	return true;
}

void cEmissionBakeScene::RemoveStaleBakes(cModelEditorWorld* apWorld, const tWString& asEntPath)
{
	if (asEntPath.empty())
		return;
	const std::filesystem::path dir = std::filesystem::path(asEntPath).parent_path();
	std::set<tString> faceMaps;
	std::vector<tString> faceSources;
	tEntityWrapperMap& mapEntities = apWorld->GetEntities();
	for (tEntityWrapperMapIt it = mapEntities.begin(); it != mapEntities.end(); ++it)
	{
		if (it->second->GetTypeID() != eEditorEntityType_Light)
			continue;
		iEntityWrapperLight* pLight = (iEntityWrapperLight*)it->second;
		const tString sPrefix = BakePrefix(asEntPath, pLight->GetName());
		const tString sCurrent = cString::GetFileName(pLight->GetEmissionProfile());
		if (pLight->GetEmissionBake())
			faceSources.push_back(BakePrefix(asEntPath, pLight->GetName() + "_sm"));
		if (pLight->GetLightType() == eEditorEntityLightType_Baked)
		{
			auto* baked = static_cast<cEntityWrapperLightBaked*>(pLight);
			if (baked->GetEmissivePatch() >= 0)
			{
				faceMaps.insert(cString::GetFileName(baked->GetFaceStrengthMap()));
				continue;
			}
			const tString sBaked = SubMeshPrefix(asEntPath, pLight->GetGlassSource(), ((cEntityWrapperLightBaked*)pLight)->GetSubMeshIndex());
			tString sGlow, sLobe;
			pLight->GetProperty(eLightStr_GlassEmission, sGlow);
			pLight->GetProperty(eLightStr_GlassLobe, sLobe);
			const std::pair<tString, tString> vFiles[3] = { { sBaked, sCurrent },
															{ sBaked + "glow_", cString::GetFileName(sGlow) },
															{ sBaked + "lobe_", cString::GetFileName(sLobe) } };
			for (const std::pair<tString, tString>& file : vFiles)
				if (IsBakeOf(file.second, file.first))
					SweepBakes(dir, file.first, file.second);
			continue;
		}
		// The box emitter proxy of older bakes.
		const bool bProxy = pLight->GetGlassSource().empty() == false;
		// Only once the light uses a bake of its own: a hand-picked profile leaves old bakes alone.
		if ((pLight->GetEmissionBake() || bProxy) && IsBakeOf(sCurrent, sPrefix))
			SweepBakes(dir, sPrefix, sCurrent);
		if (bProxy)
		{
			const tString sSource = BakePrefix(asEntPath, pLight->GetGlassSource());
			tString sGlow, sLobe;
			pLight->GetProperty(eLightStr_GlassEmission, sGlow);
			pLight->GetProperty(eLightStr_GlassLobe, sLobe);
			sGlow = cString::GetFileName(sGlow);
			sLobe = cString::GetFileName(sLobe);
			if (IsBakeOf(sGlow, sSource + "glow_"))
				SweepBakes(dir, sSource + "glow_", sGlow);
			if (IsBakeOf(sLobe, sSource + "lobe_"))
				SweepBakes(dir, sSource + "lobe_", sLobe);
		}
	}
	// Only prune our exact generated filename pattern after a successful save.
	std::error_code ec;
	for (const auto& entry : std::filesystem::directory_iterator(dir, ec))
	{
		const tString file = entry.path().filename().string();
		if (faceMaps.count(file)) continue;
		for (const auto& source : faceSources)
		{
			const tString prefix = source.substr(0,source.size()-1);
			if (file.compare(0,prefix.size(),prefix) != 0) continue;
			const size_t mid = file.find_first_not_of("0123456789", prefix.size());
			if (mid == tString::npos || mid == prefix.size() || file.compare(mid,7,"_faces_") != 0) continue;
			const size_t end = file.find_first_not_of("0123456789",mid+7);
			if (end != tString::npos && end > mid+7 && file[end]=='_' && IsBakeOf(file,file.substr(0,end+1)))
				std::filesystem::remove(entry.path(),ec);
		}
	}
}
