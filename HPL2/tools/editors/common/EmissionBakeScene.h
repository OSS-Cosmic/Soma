// What the emission bake needs from the entity open in the ModelEditor: its
// lights, the mesh as a triangle soup in entity space, and the cover textures.
// Runs the bake, writes the .dds and points the light at it.
#ifndef EMISSION_BAKE_SCENE_H
#define EMISSION_BAKE_SCENE_H

#include "hpl.h"

#include "EmissionBakeCore.h"
#include "EmissionProfileConfig.h"

#include <map>
#include <memory>

class iEditorBase;
class iEntityWrapperLight;
class cModelEditorWorld;

struct cEmissionLight
{
	hpl::tString msName;
	int mlID = -1; // of the light's entity wrapper
	emission::ProfileKind mKind = emission::ProfileKind::Cube;
	hpl::cMatrixf mMatrix = hpl::cMatrixf::Identity; // in entity space
	float mfFovDeg = 60, mfAspect = 1;               // spot
	float mfSourceLength = 1.2f, mfSourceRadius = 0; // cylinder
	bool mbCapEnds = false;
	// The emitter the light's own type and size give.
	emission::EmitterShape mShape = emission::EmitterShape::Sphere;
	emission::Vec3 mvShapeSize;
};

struct cEmissionSubMesh
{
	hpl::tString msName;
	int mlFirstTri = 0, mlTriCount = 0;
	int mlMaterial = -1;
};

// One light of a glass bake: the glass of one sub mesh.
struct cEmissionBakedLight
{
	hpl::tString msName;       // of the BakedLight
	hpl::tString msSubMesh;    // may be empty
	int mlPatch = -1;
	double mfWeightedArea = 0;
	int mlSubMesh = -1;        // index in the mesh
	hpl::tString msProfile, msGlow, msLobe;
	double mfGlassFlux = 0;    // share of the bulb's light that leaves through this glass
};

struct cEmissionBakeOutput
{
	hpl::tString msLight;
	hpl::tString msProfile;    // what the light's EmissionProfile is now; empty after a glass bake
	std::vector<cEmissionBakedLight> mvBaked;  // glass mode: one per sub mesh with glass
	std::vector<hpl::tString> mvStillOn;       // the entity's other lights, which a glass bake leaves on
	std::vector<hpl::tString> mvTogether;      // glass mode: the lights baked into the same maps (LightConfig::with)
	double mfGlassFlux = 0;    // share of the bulbs' light that leaves through glass, over all sub meshes
	bool mbChanged = false;    // false when the bake reproduced the profile the light already had
	std::vector<double> mvFaceMean;
	bool mbEmissive = false;
	int mvRoleCount[5] = {}; // triangles per emission::Role
	std::vector<std::string> mvWarnings;

	double MeanTransmission() const;
};

class cEmissionBakeScene
{
public:
	// Read the lights and the mesh as they are in the editor now.
	void Refresh(cModelEditorWorld* apWorld);

	const std::vector<cEmissionLight>& GetLights() const { return mvLights; }
	const cEmissionLight* FindLight(const hpl::tString& asName) const;
	iEntityWrapperLight* GetWrapper(const cEmissionLight& aLight) const;
	const std::vector<cEmissionSubMesh>& GetSubMeshes() const { return mvSubMeshes; }
	// Entity space; subMesh/index say where each came from. Roles are not set here.
	const std::vector<emission::Triangle>& GetTriangles() const { return mvTris; }

	// The settings a light starts with, taken from the light itself.
	emission::LightConfig DefaultConfig(const cEmissionLight& aLight) const;
	// The emitter shape and size the settings give for this light. False if the shape's name is unknown.
	static bool ResolveEmitter(const cEmissionLight& aLight, const emission::LightConfig& aConfig, emission::EmitterShape& aShape,
							   emission::Vec3& avSize);

	// One role per triangle of GetTriangles(). IllumMask faces are decided at
	// their centre when abDecideMasks is set (for display; the bake decides per ray).
	void ResolveRoles(const emission::LightConfig& aLight, std::vector<emission::Role>& avRoles,
					  std::vector<std::string>& avWarnings, bool abDecideMasks = false);

	// Bakes the light from its settings (the defaults when abInit is set and it
	// has none), writes the .dds beside asEntPath under a name carrying a hash of
	// its content, and sets the light's EmissionProfile through an editor action.
	// In Glass mode every sub mesh light leaves through gets a BakedLight with
	// its maps, created on the first bake, and the light itself is switched off
	// (BakeSource), all as one undo step. So are the lights its settings bake
	// together with it. The entity's other lights stay on.
	bool BakeLight(iEditorBase* apEditor, const hpl::tWString& asEntPath, const hpl::tString& asLight, bool abInit,
				   const emission::QualityPreset* apQuality,
				   cEmissionBakeOutput& aOut, std::string& asError);

	// The light whose glass bake holds this one too (LightConfig::with), or "".
	// Such a light is not baked by itself.
	hpl::tString BakedWith(const hpl::tString& asLight) const;

	// Delete the baked files of this entity's lights that no light names any
	// more. For after the entity is saved, when nothing on disk refers to them.
	static void RemoveStaleBakes(cModelEditorWorld* apWorld, const hpl::tWString& asEntPath);

private:
	const emission::Texture* LoadTexture(const hpl::tWString& asPath);
	// The cutout mask of an alpha texture, in R as the renderer reads it. NULL
	// when it has no alpha or cuts nothing out.
	const emission::Texture* LoadAlphaMask(const hpl::tWString& asPath);
	// The mesh's bounds in the space of aMatrix, with a little room. False without a mesh.
	bool FixtureBox(const hpl::cMatrixf& aMatrix, hpl::cVector3f& avCenter, hpl::cVector3f& avSize) const;
	bool BakeGlassLight(iEditorBase* apEditor, const hpl::tWString& asEntPath, const cEmissionLight& aLight, iEntityWrapperLight* apBulb,
						const emission::Scene& aScene, const std::vector<emission::BakeParams>& avEmitters,
						const std::vector<iEntityWrapperLight*>& avTogether, cEmissionBakeOutput& aOut, std::string& asError);
	// The emitter of one light: where and what shape it is, not the optics.
	static bool EmitterParams(const cEmissionLight& aLight, const emission::LightConfig& aConfig, emission::BakeParams& aParams, std::string& asError);

	cModelEditorWorld* mpWorld = NULL;
	std::vector<cEmissionLight> mvLights;
	std::vector<cEmissionSubMesh> mvSubMeshes;
	std::vector<emission::Triangle> mvTris;
	std::vector<emission::Material> mvMaterials; // illum, normal and alpha per submesh
	std::map<hpl::tWString, std::unique_ptr<emission::Texture>> mmapTextures;
	std::map<hpl::tWString, std::unique_ptr<emission::Texture>> mmapAlphaMasks;
};

#endif
