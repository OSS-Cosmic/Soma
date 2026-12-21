#ifndef HPLEDITOR_ENTITY_WRAPPER_LIGHT_BAKED_H
#define HPLEDITOR_ENTITY_WRAPPER_LIGHT_BAKED_H

#include "EntityWrapperLightBoxEmitter.h"

//---------------------------------------------------------------------------

// What a glass emission bake makes of a lamp (scripts/fixture_profiles.md):
// the glass of one sub mesh as a light, saved as <BakedLight>. It is a box
// emitter around that glass which also names the sub mesh and carries its maps.
// Only a bake creates one; the lights it replaces have BakeSource set.

#define LightBakedPropIdStart 120

enum eLightBakedStr
{
	eLightBakedStr_SubMesh = LightBakedPropIdStart, // name in the mesh; may be empty

	eLightBakedStr_FaceStrengthMap,
	eLightBakedStr_LastEnum,
};

enum eLightBakedInt
{
	eLightBakedInt_SubMeshIndex = LightBakedPropIdStart, // decides when the name does not

	eLightBakedInt_EmissivePatch,
	eLightBakedInt_LastEnum,
};

//---------------------------------------------------------------------------

class cEntityWrapperTypeLightBaked : public cEntityWrapperTypeLightBoxEmitter
{
public:
	cEntityWrapperTypeLightBaked();

protected:
	iEntityWrapperData* CreateSpecificData();
};

//---------------------------------------------------------------------------

class cEntityWrapperDataLightBaked : public iEntityWrapperDataLight
{
public:
	cEntityWrapperDataLightBaked(iEntityWrapperType*);

protected:
	iEntityWrapper* CreateSpecificEntity();
};

//---------------------------------------------------------------------------

class cEntityWrapperLightBaked : public cEntityWrapperLightBoxEmitter
{
public:
	cEntityWrapperLightBaked(iEntityWrapperData*);

	bool SetProperty(int, const int&);
	bool GetProperty(int, int&);
	bool SetProperty(int, const tString&);
	bool GetProperty(int, tString&);
	using cEntityWrapperLightBoxEmitter::SetProperty;
	using cEntityWrapperLightBoxEmitter::GetProperty;

	const tString& GetSubMeshName() const { return msSubMesh; }
	int GetEmissivePatch() const { return mlPatch; }
	const tString& GetFaceStrengthMap() const { return msFaceMap; }
	int GetSubMeshIndex() const { return mlSubMeshIndex; }

protected:
	//////////////////////
	// Data
	tString msSubMesh;
	int mlSubMeshIndex = -1;
	int mlPatch = -1;
	tString msFaceMap;
};

//---------------------------------------------------------------------------

#endif // HPLEDITOR_ENTITY_WRAPPER_LIGHT_BAKED_H
