// Emission profile baker core: traces light from an emitter through a lamp's
// cover geometry and accumulates what leaves into a cube map, a spot gobo or a
// cylinder light's capsule map. No engine dependencies, so it links into the
// headless tests. C++ port of scripts/bake_fixture_profile.py; see
// scripts/fixture_profiles.md for the optical model and its limits.
#ifndef EMISSION_BAKE_CORE_H
#define EMISSION_BAKE_CORE_H

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace emission {

struct Vec3
{
	double x = 0, y = 0, z = 0;
	Vec3() {}
	Vec3(double ax, double ay, double az) : x(ax), y(ay), z(az) {}
	double operator[](int i) const { return i == 0 ? x : i == 1 ? y : z; }
	double& operator[](int i) { return i == 0 ? x : i == 1 ? y : z; }
};

inline Vec3 operator+(const Vec3& a, const Vec3& b) { return Vec3(a.x + b.x, a.y + b.y, a.z + b.z); }
inline Vec3 operator-(const Vec3& a, const Vec3& b) { return Vec3(a.x - b.x, a.y - b.y, a.z - b.z); }
inline Vec3 operator*(const Vec3& a, double s) { return Vec3(a.x * s, a.y * s, a.z * s); }
inline Vec3 operator*(const Vec3& a, const Vec3& b) { return Vec3(a.x * b.x, a.y * b.y, a.z * b.z); }
inline double Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 Cross(const Vec3& a, const Vec3& b)
{
	return Vec3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
inline Vec3 Unit(const Vec3& a)
{
	double l = std::sqrt(Dot(a, a));
	return a * (1.0 / (l > 1e-12 ? l : 1e-12));
}

// What a triangle does to a ray.
enum class Role : uint8_t
{
	Occluder,  // blocks
	Glass,     // refracts and transmits
	Ignore,    // not part of the trace
	Emissive, // explicitly painted diffuse emitter
	IllumMask, // glass where the illumination texture is above the threshold, occluder elsewhere
};

// Linear RGB, row 0 at the top. Sampled nearest with wrap, V up (as the meshes' UVs).
struct Texture
{
	int w = 0, h = 0;
	std::vector<float> rgb;
	bool Valid() const { return w > 0 && h > 0 && rgb.size() == (size_t)w * h * 3; }
	Vec3 Sample(double u, double v) const;
};

struct Material
{
	const Texture* illum = nullptr;        // IllumMask role
	const Texture* normal = nullptr;       // tangent-space RG on the outer interface
	const Texture* transmission = nullptr; // RGB absorption
	const Texture* alpha = nullptr;        // cutout mask in R: no surface below 0.5

	// True where the renderer's alpha test drops the surface (MaterialRaster.slang
	// materialAlphaTest).
	bool CutOut(double u, double v) const { return alpha && alpha->Sample(u, v).x < 0.5; }
};

struct Triangle
{
	Vec3 p[3];
	double uv[3][2] = {};
	Role role = Role::Occluder;
	float threshold = 0.3f;
	float strength = 1;
	Vec3 outward; // authored vertex normals, used to orient a painted face
	int material = -1; // index into Scene::materials
	// Where the triangle came from; the baker does not use these.
	int subMesh = 0, index = 0;
};

class Scene
{
public:
	std::vector<Material> materials;

	// Triangles with Role::Ignore are dropped.
	void Build(const std::vector<Triangle>& avTriangles);
	const std::vector<Triangle>& Triangles() const { return mvTris; }

	// Nearest hit on either side; returns the triangle index or -1. Passes the
	// parts a material cuts out.
	int NearestHit(const Vec3& o, const Vec3& d, double& t, double& u, double& v) const;

private:
	struct Node
	{
		Vec3 lo, hi;
		int left = -1, right = -1; // children, or
		int first = 0, count = 0;  // a leaf's triangle range
	};
	int BuildNode(int first, int count);

	std::vector<Triangle> mvTris;
	std::vector<Node> mvNodes;
};

enum class ProfileKind { Cube, Spot, Tube };
// What the rays of a Cube or Spot bake start on. A Tube bake always starts on the tube.
enum class EmitterShape { Disk, Sphere, Rect, Ellipse, Box };

struct BakeParams
{
	ProfileKind kind = ProfileKind::Cube;

	// Emitter, centred on origin (model space). A tube along light X for Tube;
	// for Cube and Spot the shape:
	//  Disk    radius, facing axis (model space)
	//  Sphere  radius
	//  Rect    in the light's Y-Z plane, emitterSize.y wide (light Y) and .z high (light Z)
	//  Ellipse the ellipse inscribed in that rectangle
	//  Box     emitterSize along the light's X, Y, Z
	EmitterShape shape = EmitterShape::Disk;
	Vec3 emitterSize;
	Vec3 origin;
	Vec3 axis = Vec3(1, 0, 0);
	double radius = 0;
	// Rows are the light's X, Y, Z axes in model space: model = light * map.
	double map[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	// A ray that meets no geometry at all: blocked (a hole in the model) or lit.
	bool passOnMiss = false;

	double ior = 1.5;
	double roughness = 0;
	double normalStrength = 1;
	Vec3 tint = Vec3(1, 1, 1);

	int size = 32;   // texels per cube face / spot side / capsule map width
	int samples = 2; // per texel axis

	double spotFov = 60; // vertical, degrees
	double aspect = 1;
	bool circular = false;

	double tubeLength = 0;
	bool emitEnds = false;
	double receiverDistance = 0.5;
	int layers = 2;

	// Cube and glass bakes: keep only the light whose last crossing is glass of
	// this submesh (Triangle::subMesh). The whole fixture is still traced, with
	// the same rays, so the parts add up to the whole. -1: all of them.
	int subMesh = -1;

	// In a bake of several emitters together: this one's intensity per channel,
	// relative to the light the result is put on.
	Vec3 power = Vec3(1, 1, 1);
};

struct Image
{
	int w = 0, h = 0;
	std::vector<float> rgb;
};

struct BakeResult
{
	std::vector<std::vector<Image>> faces; // [face][mip]; 6 faces for a cube, else 1
	std::vector<double> faceMean;          // mean transmission of each face's top mip
};

// The unfiltered cube of a Cube bake: 6 faces of size*size RGB texels, what
// leaves the fixture per direction. For tests; Bake checks the parameters.
std::vector<double> BakeCubeTexels(const Scene& aScene, const BakeParams& aParams);
// Several emitters in one cube, in the axes of the first: the sum of each
// one's cube times its power, so texels may exceed 1. Size and samples are the
// first one's.
std::vector<double> BakeCubeTexels(const Scene& aScene, const std::vector<BakeParams>& avEmitters);

// Returns false with asError set when the parameters are invalid or no light gets out.
bool Bake(const Scene& aScene, const BakeParams& aParams, BakeResult& aResult, std::string& asError);
// The cube of several emitters, as BakeCubeTexels sums them.
bool BakeCubeProfile(const Scene& aScene, const std::vector<BakeParams>& avEmitters, BakeResult& aResult, std::string& asError);

////////////////////////////////////////////////////////////////////////////
// Glass emission: the fixture's glass as the emitter, in the mesh's own UVs.
// See scripts/fixture_profiles.md.

struct Image4
{
	int w = 0, h = 0;
	std::vector<float> rgba;
};

// Number of lobe sharpness codes; DecodeSharpness(0..kSharpnessCodes-1).
const int kSharpnessCodes = 256;

// A connected, nearly planar group. Face IDs refer to the source submesh,
 // independent of the BVH's triangle order and of material UVs.
struct EmissivePatch
{
	int subMesh = -1;
	std::vector<int> faces;
	Vec3 center, size, x, y, normal;
	double weightedArea = 0;
};
std::vector<EmissivePatch> BuildEmissivePatches(const std::vector<Triangle>& triangles);
Image4 FaceStrengthMap(const EmissivePatch& patch, const Triangle* submesh);

struct GlassResult
{
	// RGB: flux leaving per unit glass area, for a light of intensity 1
	// (4 pi of flux in all). A: 1 on glass, 0 elsewhere (RGB dilated there).
	Image4 glow;
	// RG: mean exit direction, octahedral, in the face's frame (TriangleFrame,
	// Z on the side the light leaves). B: sharpness code / 255. A: share of the
	// energy in the lobe; the rest leaves as a cosine lobe about the normal.
	Image4 lobe;
	// Flux deposited over all glass, RGB mean; 4 pi when nothing is lost.
	double totalFlux = 0;
	// Texels covered by glass and by occluder faces at once (of the baked submesh).
	int mixedTexels = 0;
};

// Uses the emitter, optics, size (map side), samples and layers of the
// parameters. A Spot bakes the light inside its cone only. Returns false with
// asError set when the parameters are invalid or no light reaches glass.
bool BakeGlassEmission(const Scene& aScene, const BakeParams& aParams, GlassResult& aResult, std::string& asError);
// Several emitters behind the same glass, each times its power, in one pair of
// maps. Size, samples and submesh are the first one's.
bool BakeGlassEmission(const Scene& aScene, const std::vector<BakeParams>& avEmitters, GlassResult& aResult, std::string& asError);

// Where the run-time rays of a glass bake are aimed: the bounds of the glass
// (as BakeGlassEmission tells glass from housing; aSize is its map side) and
// of the emitter, both as coordinates along three unit axes about aOrigin.
// GlassBounds is false when no face is glass; aSubMesh as BakeParams::subMesh.
bool GlassBounds(const Scene& aScene, int aSize, const Vec3 aAxes[3], const Vec3& aOrigin, Vec3& aMin, Vec3& aMax,
				 int aSubMesh = -1);
void EmitterBounds(const BakeParams& aParams, const Vec3 aAxes[3], const Vec3& aOrigin, Vec3& aMin, Vec3& aMax);

// Tangent (along +U) and bitangent (along +V, made perpendicular) of a
// triangle from its UVs, and its geometric normal (p1-p0)x(p2-p0). False with
// degenerate UVs: the frame is then a fixed one around the normal. The shader
// builds the same frame (RcTriangles.h rcFixtureLight).
bool TriangleFrame(const Triangle& aTri, Vec3& aNormal, Vec3& aTangent, Vec3& aBitangent);
// Texel (row * size + col) of a UV as Triangle stores it (V up), wrapped.
int GlassTexel(double u, double v, int alSize);
// Unit vector <-> [0,1]^2.
void OctEncode(const Vec3& d, double& u, double& v);
Vec3 OctDecode(double u, double v);
double DecodeSharpness(int alCode);
// Mean cosine of a von Mises-Fisher lobe.
double LobeMeanCosine(double afKappa);
// Lobe share and sharpness code of a set of exit directions from its first
// moment afM1 (length of the mean direction), second moment about that mean
// direction afM2, and the mean direction's Z.
void FitLobe(double afM1, double afM2, double afAxisZ, int& alCode, double& afShare);
// Radiance toward aDir per unit exitance: what the shader evaluates. Both in
// the face's frame, Z on the receiver's side.
double GlassLobeRadiance(const Vec3& aAxis, int alCode, double afShare, const Vec3& aDir);

// "x,-z,y" -> rows of BakeParams::map. False unless each model axis is used once.
bool ParseAxisMap(const std::string& asText, double aMap[3][3]);

////////////////////////////////////////////////////////////////////////////
// Pieces of the bake, exposed for the tests.

// Unit direction through texel (col, row) of an n x n cube face, D3D/Vulkan layout;
// afX, afY in [0,1] is the point of the texel.
Vec3 FaceDir(int alFace, int alCol, int alRow, int alN, double afX = 0.5, double afY = 0.5);
// Texel index (face*size + row)*size + col that a direction falls in.
int CubeIndex(const Vec3& d, int alSize);
// Refract a ray through an interface whose normal points along travel.
// Returns the unpolarized Fresnel transmission; 0 on total internal reflection.
double Refract(const Vec3& aRay, const Vec3& aNormal, double afEta, Vec3& aOut);
// Capsule-map coordinates of a light-local point (X along the tube). Mirrors
// TubeProfileUV (LightParameters.h) and tubeProfileUV (ILight.slang).
void TubeProfileUV(const Vec3& aLocal, double afLength, double& u, double& v);
// Where a ray leaves a capsule around the X axis; false if it never does.
bool CapsuleExit(const Vec3& p, const Vec3& d, double afLength, double afRadius, Vec3& aOut);
Image Downsample(const Image& aImage);

} // namespace emission

#endif
