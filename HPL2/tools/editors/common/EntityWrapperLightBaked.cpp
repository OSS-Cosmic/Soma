#include "EntityWrapperLightBaked.h"
#include "EditorWorld.h"

//---------------------------------------------------------------------------

cEntityWrapperTypeLightBaked::cEntityWrapperTypeLightBaked() : cEntityWrapperTypeLightBoxEmitter("BakedLight", eEditorEntityLightType_Baked)
{
	AddInt(eLightBakedInt_EmissivePatch, "EmissivePatch", -1);
	AddString(eLightBakedStr_FaceStrengthMap, "FaceStrengthMap");
	AddString(eLightBakedStr_SubMesh, "SubMesh");
	AddInt(eLightBakedInt_SubMeshIndex, "SubMeshIndex", -1);
}

iEntityWrapperData* cEntityWrapperTypeLightBaked::CreateSpecificData()
{
	return hplNew(cEntityWrapperDataLightBaked,(this));
}

//---------------------------------------------------------------------------

cEntityWrapperDataLightBaked::cEntityWrapperDataLightBaked(iEntityWrapperType* apType) : iEntityWrapperDataLight(apType)
{
	SetName("BakedLight");
}

iEntityWrapper* cEntityWrapperDataLightBaked::CreateSpecificEntity()
{
	return hplNew(cEntityWrapperLightBaked,(this));
}

//---------------------------------------------------------------------------

cEntityWrapperLightBaked::cEntityWrapperLightBaked(iEntityWrapperData* apData) : cEntityWrapperLightBoxEmitter(apData)
{
}

bool cEntityWrapperLightBaked::SetProperty(int alPropID, const int& alX)
{
	if(alPropID==eLightBakedInt_EmissivePatch)
	{
		mlPatch = alX;
		static_cast<iLight*>(mpEngineEntity->GetEntity())->SetEmissivePatch(alX);
		return true;
	}
	if(alPropID!=eLightBakedInt_SubMeshIndex)
		return cEntityWrapperLightBoxEmitter::SetProperty(alPropID, alX);
	mlSubMeshIndex = alX;
	auto* light = static_cast<iLight*>(mpEngineEntity->GetEntity());
	if(auto* mesh = GetEditorWorld()->GetWorld()->GetDynamicMeshEntity("ImportedMesh"))
		if(alX>=0 && alX<mesh->GetSubMeshEntityNum())
		{
			light->SetEmitterOwnerId(mesh->GetEmitterOwnerId());
			light->SetBakedSubMeshSlot(mesh->GetSubMeshEntity(alX)->GetEmitterSlot());
		}
	return true;
}

bool cEntityWrapperLightBaked::GetProperty(int alPropID, int& alX)
{
	if(alPropID==eLightBakedInt_EmissivePatch) { alX = mlPatch; return true; }
	if(alPropID!=eLightBakedInt_SubMeshIndex)
		return cEntityWrapperLightBoxEmitter::GetProperty(alPropID, alX);
	alX = mlSubMeshIndex;
	return true;
}

bool cEntityWrapperLightBaked::SetProperty(int alPropID, const tString& asX)
{
	if(alPropID==eLightBakedStr_FaceStrengthMap)
	{
		msFaceMap = asX;
		static_cast<iLight*>(mpEngineEntity->GetEntity())->SetFaceStrengthMap(asX);
		return true;
	}
	if(alPropID!=eLightBakedStr_SubMesh)
		return cEntityWrapperLightBoxEmitter::SetProperty(alPropID, asX);
	msSubMesh = asX;
	return true;
}

bool cEntityWrapperLightBaked::GetProperty(int alPropID, tString& asX)
{
	if(alPropID==eLightBakedStr_FaceStrengthMap) { asX = msFaceMap; return true; }
	if(alPropID!=eLightBakedStr_SubMesh)
		return cEntityWrapperLightBoxEmitter::GetProperty(alPropID, asX);
	asX = msSubMesh;
	return true;
}

//---------------------------------------------------------------------------
