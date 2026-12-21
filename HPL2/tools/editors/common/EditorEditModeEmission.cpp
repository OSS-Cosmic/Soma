#include "EditorEditModeEmission.h"

#include "EditorBaseClasses.h"
#include "EditorSelection.h"
#include "EditorAction.h"
#include "EditorWindowEmission.h"
#include "EditorWindowViewport.h"
#include "EntityWrapperLight.h"
#include "ModelEditorWorld.h"

#include "graphics/DebugDraw.h"

#include <cmath>
#include <limits>

using namespace hpl;

namespace {

// Keep a paint stroke (including a grown patch) as one undo step. Resolve
// by ID so undo also works after deleting and restoring the source light.
class cEmissionSettingsAction : public iEditorActionWorldModifier
{
public:
	cEmissionSettingsAction(iEntityWrapperLight* light, const emission::LightConfig* config)
		: iEditorActionWorldModifier("Edit emission settings", light->GetEditorWorld()),
		  id(light->GetID()), had(light->GetEmissionBake()!=NULL), has(config!=NULL)
	{
		if (had) before = *light->GetEmissionBake();
		if (has) after = *config;
	}
	void DoModify() override { Apply(has ? &after : NULL); }
	void UndoModify() override { Apply(had ? &before : NULL); }
private:
	void Apply(const emission::LightConfig* config)
	{
		auto* entity = mpEditorWorld->GetEntity(id);
		if (entity && entity->GetTypeID() == eEditorEntityType_Light)
			static_cast<iEntityWrapperLight*>(entity)->LoadEmissionBake(config);
	}
	int id;
	bool had, has;
	emission::LightConfig before, after;
};

cVector3f ToVec(const emission::Vec3& v) { return cVector3f((float)v.x, (float)v.y, (float)v.z); }

cColor RoleColor(emission::Role aRole)
{
	switch (aRole)
	{
	case emission::Role::Glass: return cColor(0.2f, 0.9f, 1.0f, 0.45f);
	case emission::Role::Ignore: return cColor(1.0f, 0.2f, 0.9f, 0.25f);
	default: return cColor(0.9f, 0.3f, 0.1f, 0.2f);
	}
}

} // namespace

//////////////////////////////////////////////////////////////////////////

cEditorEditModeEmission::cEditorEditModeEmission(iEditorBase* apEditor, cModelEditorWorld* apWorld)
	: iEditorEditMode(apEditor, "Emission"), mpWorld(apWorld)
{
}

iEditorWindow* cEditorEditModeEmission::CreateSpecificWindow()
{
	return hplNew(cEditorWindowEmission, (this));
}

void cEditorEditModeEmission::OnSetCurrent(bool abX)
{
	iEditorEditMode::OnSetCurrent(abX);
	if (abX == false)
		return;
	mbSceneValid = false;
	// Start on the light that is selected, if one is.
	tEntityWrapperList& lstSelected = mpEditor->GetSelection()->GetEntities();
	for (tEntityWrapperListIt it = lstSelected.begin(); it != lstSelected.end(); ++it)
		if ((*it)->GetTypeID() == eEditorEntityType_Light)
		{
			msLight = (*it)->GetName();
			break;
		}
}

cEmissionBakeScene* cEditorEditModeEmission::GetScene()
{
	if (mbSceneValid == false || mlSeenModifications != mpWorld->GetNumModifications() || mlSeenEntities != mpWorld->GetEntities().size())
	{
		mbSceneValid = true;
		mlSeenModifications = mpWorld->GetNumModifications();
		mlSeenEntities = mpWorld->GetEntities().size();
		mScene.Refresh(mpWorld);
		if (mScene.FindLight(msLight) == NULL)
			msLight = mScene.GetLights().empty() ? "" : mScene.GetLights()[0].msName;
		LoadCurrent();
		++mlSceneVersion;
	}
	return &mScene;
}

void cEditorEditModeEmission::LoadCurrent()
{
	const cEmissionLight* pLight = mScene.FindLight(msLight);
	iEntityWrapperLight* pWrapper = pLight ? mScene.GetWrapper(*pLight) : NULL;
	if (pWrapper && pWrapper->GetEmissionBake())
		mCurrent = *pWrapper->GetEmissionBake();
	else if (pLight)
		mCurrent = mScene.DefaultConfig(*pLight);
	RefreshRoles();
}

void cEditorEditModeEmission::SetLightName(const tString& asName)
{
	GetScene();
	msLight = asName;
	LoadCurrent();
	++mlSceneVersion;
}

emission::LightConfig* cEditorEditModeEmission::GetLightConfig()
{
	return GetScene()->FindLight(msLight) ? &mCurrent : NULL;
}

bool cEditorEditModeEmission::LightHasSettings()
{
	const cEmissionLight* pLight = GetScene()->FindLight(msLight);
	iEntityWrapperLight* pWrapper = pLight ? mScene.GetWrapper(*pLight) : NULL;
	return pWrapper && pWrapper->GetEmissionBake();
}

void cEditorEditModeEmission::Commit()
{
	const cEmissionLight* pLight = GetScene()->FindLight(msLight);
	if (iEntityWrapperLight* pWrapper = pLight ? mScene.GetWrapper(*pLight) : NULL)
		mpEditor->AddAction(hplNew(cEmissionSettingsAction,(pWrapper,&mCurrent)));
	RefreshRoles();
}

void cEditorEditModeEmission::RemoveSettings()
{
	const cEmissionLight* pLight = GetScene()->FindLight(msLight);
	iEntityWrapperLight* pWrapper = pLight ? mScene.GetWrapper(*pLight) : NULL;
	if (pWrapper && pWrapper->GetEmissionBake())
		mpEditor->AddAction(hplNew(cEmissionSettingsAction,(pWrapper,NULL)));
}

void cEditorEditModeEmission::RefreshRoles()
{
	mvRoles.clear();
	if (mScene.FindLight(msLight) == NULL)
		return;
	std::vector<std::string> vWarnings;
	mScene.ResolveRoles(mCurrent, mvRoles, vWarnings, true);
}

//////////////////////////////////////////////////////////////////////////

tWString cEditorEditModeEmission::Bake(bool abAll)
{
	std::vector<tString> vLights;
	for (const cEmissionLight& light : GetScene()->GetLights())
	{
		iEntityWrapperLight* pWrapper = mScene.GetWrapper(light);
		if (abAll ? pWrapper && pWrapper->GetEmissionBake() && mScene.BakedWith(light.msName).empty() : light.msName == msLight)
			vLights.push_back(light.msName);
	}
	if (vLights.empty())
		return abAll ? _W("No light has emission settings yet") : _W("No light to bake");

	tWString sStatus;
	int lWarnings = 0;
	for (const tString& sLight : vLights)
	{
		// The action of the bake before changed the world.
		GetScene();
		cEmissionBakeOutput out;
		std::string sError;
		if (sStatus.empty() == false)
			sStatus += _W("\n");
		if (mScene.BakeLight(mpEditor, mpEditor->GetSaveFilename(), sLight, abAll == false, NULL, out, sError) == false)
		{
			HPL_Error("Editor", false, "Emission bake of '%s' failed: %s", sLight.c_str(), sError.c_str());
			sStatus += cString::To16Char(sLight + ": " + sError);
			continue;
		}
		for (const std::string& sWarning : out.mvWarnings)
			HPL_Warning("Editor", false, "Emission bake of '%s': %s", sLight.c_str(), sWarning.c_str());
		lWarnings += (int)out.mvWarnings.size();
		if (out.mbEmissive)
		{
			sStatus += cString::To16Char(sLight) + _W(": ") + cString::ToStringW((int)out.mvBaked.size()) + _W(" emissive patches");
			continue;
		}
		char sMean[32];
		snprintf(sMean, sizeof(sMean), "%.1f%%", out.MeanTransmission() * 100);
		sStatus += cString::To16Char(sLight) + (out.mbChanged ? _W(": baked, ") : _W(": unchanged, ")) + cString::To16Char(sMean) + _W(" gets out");
		if (out.mvBaked.empty() == false)
			sStatus += _W(", ") + cString::To16Char(std::to_string(out.mvBaked.size())) + (out.mvBaked.size() == 1 ? _W(" baked light") : _W(" baked lights"));
		if (out.mvTogether.empty() == false)
			sStatus += _W(", together with ") + cString::To16Char(std::to_string(out.mvTogether.size())) + _W(" other");
		if (out.mvStillOn.empty() == false)
			sStatus += _W(", ") + cString::To16Char(std::to_string(out.mvStillOn.size())) + _W(" other still on");
	}
	if (lWarnings > 0)
		sStatus += _W("\nWarnings in the log");
	return sStatus;
}

//////////////////////////////////////////////////////////////////////////

void cEditorEditModeEmission::OnViewportMouseDown(int alButtons)
{
	const bool inspect = (alButtons & eGuiMouseButton_Right) != 0;
	if (!inspect && (alButtons & eGuiMouseButton_Left) == 0)
		return;
	cEditorWindowViewport* pViewport = mpEditor->GetFocusedViewport();
	emission::LightConfig* pCfg = GetLightConfig();
	if (pViewport == NULL || pCfg == NULL || mScene.GetTriangles().empty())
		return;

	////////////////////////////////////////
	// The nearest triangle under the cursor; ignored faces can be picked too.
	const std::vector<emission::Triangle>& vTris = mScene.GetTriangles();
	cVector3f vStart = pViewport->GetUnprojectedStart(), vDir = pViewport->GetUnprojectedDir();
	emission::Vec3 o(vStart.x, vStart.y, vStart.z), d = emission::Unit(emission::Vec3(vDir.x, vDir.y, vDir.z));
	int lHit = -1;
	double fBest = std::numeric_limits<double>::infinity();
	for (size_t i = 0; i < vTris.size(); ++i)
	{
		const emission::Triangle& tri = vTris[i];
		emission::Vec3 e1 = tri.p[1] - tri.p[0], e2 = tri.p[2] - tri.p[0], p = emission::Cross(d, e2);
		double det = emission::Dot(p, e1);
		if (std::fabs(det) < 1e-14)
			continue;
		emission::Vec3 t0 = o - tri.p[0], q = emission::Cross(t0, e1);
		double u = emission::Dot(t0, p) / det, v = emission::Dot(d, q) / det, t = emission::Dot(q, e2) / det;
		if (u >= 0 && v >= 0 && u + v <= 1 && t > 0 && t < fBest)
		{
			fBest = t;
			lHit = (int)i;
		}
	}
	if (lHit < 0)
		return;

	////////////////////////////////////////
	if (inspect)
	{
		const auto& tri = vTris[lHit];
		if (tri.role == emission::Role::Emissive)
		{
			mfStrength = tri.strength;
			mlPaintRole = (int)tri.role;
			++mlSceneVersion;
		}
		return;
	}

	// Optionally the whole flat patch it is part of: neighbours of the same sub
	// mesh that face the same way. Painted emitters must share an edge.
	std::vector<int> vPicked(1, lHit);
	if (mbGrow)
	{
		auto normal = [&](int i) { return emission::Unit(emission::Cross(vTris[i].p[1] - vTris[i].p[0], vTris[i].p[2] - vTris[i].p[0])); };
		auto touches = [&](int a, int b) {
			int needed = pCfg->mode == "Emissive" ? 2 : 1;
			for (int i = 0; i < 3; ++i)
				for (int j = 0; j < 3; ++j)
				{
					emission::Vec3 v = vTris[a].p[i] - vTris[b].p[j];
					if (emission::Dot(v, v) < 1e-10)
					{
						if (--needed == 0) return true;
						break;
					}
				}
			return false;
		};
		const cEmissionSubMesh& sub = mScene.GetSubMeshes()[vTris[lHit].subMesh];
		const emission::Vec3 n = normal(lHit);
		std::vector<char> vSeen(sub.mlTriCount, 0);
		vSeen[lHit - sub.mlFirstTri] = 1;
		for (size_t k = 0; k < vPicked.size(); ++k)
			for (int i = sub.mlFirstTri; i < sub.mlFirstTri + sub.mlTriCount; ++i)
				if (vSeen[i - sub.mlFirstTri] == 0 && emission::Dot(normal(i), n) > 0.995 && touches(vPicked[k], i))
				{
					vSeen[i - sub.mlFirstTri] = 1;
					vPicked.push_back(i);
				}
	}

	emission::Role role = (emission::Role)mlPaintRole;
	for (int i : vPicked)
	{
		const cEmissionSubMesh& sub = mScene.GetSubMeshes()[vTris[i].subMesh];
		emission::SetOverride(*pCfg, sub.msName, sub.mlTriCount, vTris[i].index, mlPaintRole < 0 ? NULL : &role, mfStrength);
	}
	Commit();
}

//////////////////////////////////////////////////////////////////////////

void cEditorEditModeEmission::DrawPostGrid(cEditorWindowViewport* apViewport, DebugDraw* apFunctions, const cVector3f& avPos)
{
	iEditorEditMode::DrawPostGrid(apViewport, apFunctions, avPos);
	emission::LightConfig* pCfg = GetLightConfig();
	if (pCfg == NULL)
		return;

	////////////////////////////////////////
	// Faces, lifted a hair off the mesh so they do not fight it for depth.
	const std::vector<emission::Triangle>& vTris = mScene.GetTriangles();
	for (size_t i = 0; i < vTris.size() && i < mvRoles.size(); ++i)
	{
		const emission::Triangle& tri = vTris[i];
		cColor color = RoleColor(mvRoles[i]);
		if (pCfg->mode == "Emissive")
		{
			if (tri.role != emission::Role::Emissive) continue;
			float heat = tri.strength / (1.0f + tri.strength);
			color = cColor(heat, 4*heat*(1-heat), 1-heat, 0.68f);
		}
		emission::Vec3 n = emission::Unit(emission::Cross(tri.p[1] - tri.p[0], tri.p[2] - tri.p[0])) * 0.001;
		for (int side = -1; side <= 1; side += 2)
			apFunctions->DrawTri(ToVec(tri.p[0] + n * side), ToVec(tri.p[1] + n * side), ToVec(tri.p[2] + n * side), color);
	}

	////////////////////////////////////////
	if (pCfg->mode == "Emissive") return;
	// The emitter the bake traces from.
	const cEmissionLight* pLight = mScene.FindLight(msLight);
	const cColor col(1, 1, 0.2f, 1);
	DebugDraw::DebugDrawOptions onTop;
	onTop.m_depthTest = DebugDraw::DebugDepthTest::Always;
	cVector3f vOrigin = ToVec(pCfg->origin);
	if (pLight && pLight->mKind == emission::ProfileKind::Tube)
	{
		cVector3f vAxis = cMath::MatrixMul3x3(pLight->mMatrix, cVector3f(1, 0, 0));
		double map[3][3];
		if (pCfg->map != "auto" && emission::ParseAxisMap(pCfg->map, map))
			vAxis = cVector3f((float)map[0][0], (float)map[0][1], (float)map[0][2]);
		vAxis.Normalize();
		float fHalf = 0.5f * (float)(pCfg->tubeLength > 0 ? pCfg->tubeLength : pLight->mfSourceLength);
		apFunctions->DebugDrawLine(vOrigin - vAxis * fHalf, vOrigin + vAxis * fHalf, col, onTop);
		apFunctions->DebugDrawSphere(vOrigin - vAxis * fHalf, (float)pCfg->radius, col, onTop);
		apFunctions->DebugDrawSphere(vOrigin + vAxis * fHalf, (float)pCfg->radius, col, onTop);
	}
	else
	{
		emission::EmitterShape shape = emission::EmitterShape::Disk;
		emission::Vec3 vSize;
		if (pLight)
			cEmissionBakeScene::ResolveEmitter(*pLight, *pCfg, shape, vSize);
		// The light's axes in entity space, as the bake maps them.
		cVector3f vAxes[3];
		double map[3][3];
		const bool bMapped = pCfg->map != "auto" && emission::ParseAxisMap(pCfg->map, map);
		for (int i = 0; i < 3; ++i)
		{
			cVector3f vUnit(i == 0 ? 1.0f : 0.0f, i == 1 ? 1.0f : 0.0f, i == 2 ? 1.0f : 0.0f);
			vAxes[i] = bMapped ? cVector3f((float)map[i][0], (float)map[i][1], (float)map[i][2])
							   : (pLight ? cMath::MatrixMul3x3(pLight->mMatrix, vUnit) : vUnit);
			vAxes[i].Normalize();
		}
		auto corner = [&](float x, float y, float z) {
			return vOrigin + vAxes[0] * (x * 0.5f * (float)vSize.x) + vAxes[1] * (y * 0.5f * (float)vSize.y) + vAxes[2] * (z * 0.5f * (float)vSize.z);
		};
		if (shape == emission::EmitterShape::Rect || shape == emission::EmitterShape::Ellipse)
		{
			const float vSign[5][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 }, { -1, -1 } };
			for (int i = 0; i < 4; ++i)
				apFunctions->DebugDrawLine(corner(0, vSign[i][0], vSign[i][1]), corner(0, vSign[i + 1][0], vSign[i + 1][1]), col, onTop);
			apFunctions->DebugDrawLine(vOrigin, vOrigin + vAxes[0] * 0.1f, col, onTop);
		}
		else if (shape == emission::EmitterShape::Box)
		{
			for (int a = 0; a < 3; ++a)
				for (int s = -1; s <= 1; s += 2)
					for (int t = -1; t <= 1; t += 2)
					{
						float lo[3], hi[3];
						lo[a] = -1; hi[a] = 1;
						lo[(a + 1) % 3] = hi[(a + 1) % 3] = (float)s;
						lo[(a + 2) % 3] = hi[(a + 2) % 3] = (float)t;
						apFunctions->DebugDrawLine(corner(lo[0], lo[1], lo[2]), corner(hi[0], hi[1], hi[2]), col, onTop);
					}
		}
		else
		{
			apFunctions->DebugDrawSphere(vOrigin, std::max((float)pCfg->radius, 0.005f), col, onTop);
			if (shape == emission::EmitterShape::Disk)
				apFunctions->DebugDrawLine(vOrigin, vOrigin + ToVec(emission::Unit(pCfg->axis)) * 0.1f, col, onTop);
		}
	}
}
