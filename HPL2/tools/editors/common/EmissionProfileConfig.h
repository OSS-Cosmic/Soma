// Bake settings of one light's emission profile, kept in the .ent as an
// <EmissionBake> element under the light so the profile can be re-baked at any
// time. No engine dependencies.
#ifndef EMISSION_PROFILE_CONFIG_H
#define EMISSION_PROFILE_CONFIG_H

#include "EmissionBakeCore.h"

#include <string>
#include <utility>
#include <vector>

namespace tinyxml2 {
class XMLElement;
}

namespace emission {

// Rules run in order, each replacing the role of every triangle of the
// submeshes it names ("*" for all, or a name with an optional trailing '*').
struct FaceRule
{
	std::string subMesh = "*";
	Role role = Role::IllumMask;
	double threshold = 0.3; // IllumMask only
};

// Applied after the rules, to single triangles (indices into the submesh).
struct FaceOverride
{
	std::string subMesh;
	int triCount = -1; // the submesh's triangle count when flagged; a mismatch means the mesh changed
	Role role = Role::Glass;
	std::vector<int> triangles; // sorted, unique
	float strength = 1;
};

struct LightConfig
{
	// Emitter (model space). The profile kind follows the light's type.
	Vec3 origin;
	Vec3 axis = Vec3(0, -1, 0);
	std::string shape = "auto"; // "auto": by the light's type; or Disk, Sphere, Rect, Ellipse, Box
	Vec3 emitterSize;           // of a Rect, Ellipse or Box; an axis left 0 takes the light's own size
	double radius = 0;
	std::string map = "auto"; // "auto": the light's own axes; or signed model axes for light X,Y,Z, e.g. "x,-z,y"
	bool passOnMiss = false;
	double tubeLength = 0; // 0: the cylinder light's own length
	bool emitEnds = false;
	double receiverDistance = 0.5;
	int layers = 2;

	// Optics
	double ior = 1.5;
	double roughness = 0;
	bool useNormalMap = false;
	double normalStrength = 1;
	Vec3 tint = Vec3(1, 1, 1);
	std::string transmission; // optional RGB texture, resource path

	// Bake
	// "Glass": the fixture's glass becomes the emitter (glow and lobe maps on a
	// proxy light). "Profile": a cube / gobo / capsule map on the light itself.
	std::string mode = "Glass";
	std::string with; // Glass only: names of lights baked into the same maps, comma separated
	int size = 32;
	int samples = 2;
	double spotFov = 0; // 0: the spot light's own FOV
	double aspect = 0;  // 0: the spot light's own aspect
	bool circular = false;

	std::vector<FaceRule> rules;
	std::vector<FaceOverride> overrides;
};

// apEmissionBake is the <EmissionBake> element.
bool LoadLightConfig(const tinyxml2::XMLElement* apEmissionBake, LightConfig& aLight, std::string& asError);
// Replaces the <EmissionBake> child of the light's element.
void SaveLightConfig(tinyxml2::XMLElement* apLightElement, const LightConfig& aLight);

// "Emitter.Radius" = "0.03". Lists every such field with its current value, or sets one.
std::vector<std::pair<std::string, std::string>> ListFields(const LightConfig& aLight);
bool SetField(LightConfig& aLight, const std::string& asKey, const std::string& asValue, std::string& asError);

// A named pair of bake size and samples.
struct QualityPreset
{
	const char* name;
	int size, samples;
};
const std::vector<QualityPreset>& QualityPresets();
const QualityPreset* FindPreset(const std::string& asName);
// The preset the settings match, or null for a custom pair.
const QualityPreset* PresetOf(const LightConfig& aLight);

// "a, b" -> its names, trimmed, without empty or repeated ones.
std::vector<std::string> SplitNames(const std::string& asText);

const char* ShapeName(EmitterShape aShape);
bool ParseShape(const std::string& asText, EmitterShape& aShape);

const char* RoleName(Role aRole);
bool ParseRole(const std::string& asText, Role& aRole);

// "12-40 57" <-> sorted unique indices.
std::string FormatRanges(const std::vector<int>& avIndices);
bool ParseRanges(const std::string& asText, std::vector<int>& avIndices);

struct SubMeshInfo
{
	std::string name;
	int triCount = 0;
};
struct TriRole
{
	Role role = Role::IllumMask;
	float threshold = 0.3f;
	float strength = 1;
};
// One role per triangle of each submesh. With no rules, everything is IllumMask at 0.3.
void ResolveRoles(const LightConfig& aLight, const std::vector<SubMeshInfo>& avSubMeshes,
				  std::vector<std::vector<TriRole>>& avRoles, std::vector<std::string>& avWarnings);

// Flag one triangle, or with apRole null drop its override so the rules decide again.
void SetOverride(LightConfig& aLight, const std::string& asSubMesh, int alTriCount, int alTriangle, const Role* apRole, float strength = 1);

} // namespace emission

#endif
