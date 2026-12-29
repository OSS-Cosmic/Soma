// Emission profile baker: the engine-free core, the settings element and the DDS
// writer, on synthetic geometry (no game data required). The optics cases
// mirror tests/graphics/test_fixture_profiles.py.
#include "utest.h"

#include "EmissionBakeCore.h"
#include "EmissionDdsWriter.h"
#include "EmissionProfileConfig.h"

#include <tinyxml2.h>

#include <cmath>
#include <cstdio>

using namespace emission;

static void AddQuad(std::vector<Triangle>& avTris, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Role aRole, int alMaterial = -1)
{
	Triangle t;
	t.role = aRole;
	t.material = alMaterial;
	t.p[0] = a; t.p[1] = b; t.p[2] = c;
	avTris.push_back(t);
	t.p[0] = a; t.p[1] = c; t.p[2] = d;
	avTris.push_back(t);
}

static void AddPlateZ(std::vector<Triangle>& avTris, double z, Role aRole, int alMaterial = -1)
{
	AddQuad(avTris, Vec3(-9, -9, z), Vec3(9, -9, z), Vec3(9, 9, z), Vec3(-9, 9, z), aRole, alMaterial);
}

static Texture Flat(float r, float g, float b)
{
	Texture t;
	t.w = t.h = 1;
	t.rgb = { r, g, b };
	return t;
}

UTEST(EmissionBake, CubeOrientation)
{
	for (int face = 0; face < 6; ++face)
		for (int row = 0; row < 8; ++row)
			for (int col = 0; col < 8; ++col)
				ASSERT_EQ((face * 8 + row) * 8 + col, CubeIndex(FaceDir(face, col, row, 8), 8));
}

UTEST(EmissionBake, TwoInterfaces)
{
	Vec3 n(0, 0, 1), inside, out;
	double t1 = Refract(Vec3(0.6, 0, 0.8), n, 1 / 1.5, inside);
	ASSERT_NEAR(0.4, inside.x, 1e-9);
	Refract(inside, n, 1.5, out);
	ASSERT_NEAR(0.6, out.x, 1e-9);
	ASSERT_NEAR(0.8, out.z, 1e-9);
	ASSERT_GT(t1, 0.9);

	t1 = Refract(Vec3(0, 0, 1), n, 1 / 1.5, inside);
	ASSERT_NEAR(0.96, t1, 1e-9);
	// Total internal reflection.
	ASSERT_EQ(0.0, Refract(Vec3(0.8, 0, 0.6), n, 1.5, out));
}

UTEST(EmissionBake, LensRolesAndCage)
{
	Texture white = Flat(1, 1, 1), black = Flat(0, 0, 0), tint = Flat(0.5f, 0.5f, 1);
	BakeParams params;
	params.size = 8;
	params.tint = Vec3(1, 0.5, 1);
	BakeResult result;
	std::string sError;

	// Flagged glass with a transmission texture: straight through loses
	// Fresnel at both interfaces, the tint and the texture.
	{
		Scene scene;
		scene.materials.push_back(Material());
		scene.materials[0].transmission = &tint;
		std::vector<Triangle> vTris;
		AddPlateZ(vTris, 1, Role::Glass, 0);
		scene.Build(vTris);
		ASSERT_TRUE(Bake(scene, params, result, sError));
		ASSERT_EQ(6u, result.faces.size());
		ASSERT_EQ(4u, result.faces[4].size()); // 8, 4, 2, 1
		const float* p = &result.faces[4][0].rgb[(4 * 8 + 4) * 3];
		ASSERT_NEAR(0.5 * 0.96 * 0.96, p[0], 0.02);
		ASSERT_NEAR(0.25 * 0.96 * 0.96, p[1], 0.02);
		ASSERT_NEAR(0.96 * 0.96, p[2], 0.03);
		// Nothing leaves where there is no lens.
		ASSERT_EQ(0.0, result.faceMean[5]);
	}
	// The illumination map decides for IllumMask faces.
	for (int lit = 0; lit < 2; ++lit)
	{
		Scene scene;
		scene.materials.push_back(Material());
		scene.materials[0].illum = lit ? &white : &black;
		std::vector<Triangle> vTris;
		AddPlateZ(vTris, 1, Role::IllumMask, 0);
		scene.Build(vTris);
		ASSERT_EQ(lit == 1, Bake(scene, params, result, sError));
	}
	// A cage outside the lens blocks; ignored, it does not.
	for (Role cage : { Role::Occluder, Role::Ignore })
	{
		Scene scene;
		std::vector<Triangle> vTris;
		AddPlateZ(vTris, 1, Role::Glass);
		AddQuad(vTris, Vec3(-90, -90, 2), Vec3(90, -90, 2), Vec3(90, 90, 2), Vec3(-90, 90, 2), cage);
		scene.Build(vTris);
		ASSERT_EQ(cage == Role::Ignore, Bake(scene, params, result, sError));
	}
	// An open fixture only lights when asked to.
	{
		Scene scene;
		scene.Build({});
		ASSERT_FALSE(Bake(scene, params, result, sError));
		params.passOnMiss = true;
		ASSERT_TRUE(Bake(scene, params, result, sError));
		ASSERT_NEAR(1.0, result.faceMean[0], 1e-6);
	}
}

UTEST(EmissionBake, AlphaCutouts)
{
	// Cut out where x < 0, solid where x > 0.
	Texture mask;
	mask.w = 2;
	mask.h = 1;
	mask.rgb = { 0.49f, 0, 0, 0.5f, 0, 0 };
	auto uvs = [](std::vector<Triangle>& avTris) {
		for (Triangle& t : avTris)
			for (int k = 0; k < 3; ++k)
				if (t.material == 0)
					t.uv[k][0] = t.p[k].x / 200 + 0.5;
	};
	BakeParams params;
	params.size = 8;
	BakeResult result;
	std::string sError;
	auto front = [&](int col) { return result.faces[4][0].rgb[(4 * 8 + col) * 3]; };

	// A cage painted on a sheet outside the glass: light leaves its gaps only.
	{
		Scene scene;
		scene.materials.push_back(Material());
		scene.materials[0].alpha = &mask;
		std::vector<Triangle> vTris;
		AddPlateZ(vTris, 1, Role::Glass);
		AddQuad(vTris, Vec3(-90, -90, 2), Vec3(90, -90, 2), Vec3(90, 90, 2), Vec3(-90, 90, 2), Role::Occluder, 0);
		uvs(vTris);
		scene.Build(vTris);
		ASSERT_TRUE(Bake(scene, params, result, sError));
		ASSERT_GT(front(2), 0.8f);
		ASSERT_EQ(0.0f, front(5));
	}
	// Glass that is cut out is not there: no light is carried through it.
	{
		Scene scene;
		scene.materials.push_back(Material());
		scene.materials[0].alpha = &mask;
		std::vector<Triangle> vTris;
		AddPlateZ(vTris, 1, Role::Glass, 0);
		uvs(vTris);
		scene.Build(vTris);
		ASSERT_TRUE(Bake(scene, params, result, sError));
		ASSERT_EQ(0.0f, front(2));
		ASSERT_GT(front(5), 0.8f);
	}
}

UTEST(EmissionBake, NormalMapBendsTheRay)
{
	// A normal map leaning toward +U moves light from the centre of +Z.
	Texture lean = Flat(0.9f, 0.5f, 1);
	BakeParams params;
	params.size = 8;
	BakeResult flat, bent;
	std::string sError;
	for (int pass = 0; pass < 2; ++pass)
	{
		Scene scene;
		scene.materials.push_back(Material());
		if (pass)
			scene.materials[0].normal = &lean;
		std::vector<Triangle> vTris;
		AddPlateZ(vTris, 1, Role::Glass, 0);
		for (Triangle& t : vTris)
			for (int k = 0; k < 3; ++k)
			{
				t.uv[k][0] = t.p[k].x;
				t.uv[k][1] = t.p[k].y;
			}
		scene.Build(vTris);
		ASSERT_TRUE(Bake(scene, params, pass ? bent : flat, sError));
	}
	ASSERT_GT(flat.faceMean[4], 0.8);
	ASSERT_LT(bent.faceMean[4], flat.faceMean[4] - 0.05);
}

UTEST(EmissionBake, SpotGobo)
{
	// Glass under the light only on the +X half: the gobo is lit on one side.
	Scene scene;
	std::vector<Triangle> vTris;
	AddQuad(vTris, Vec3(0, -9, -1), Vec3(9, -9, -1), Vec3(9, 9, -1), Vec3(0, 9, -1), Role::Glass);
	AddQuad(vTris, Vec3(-9, -9, -1), Vec3(0, -9, -1), Vec3(0, 9, -1), Vec3(-9, 9, -1), Role::Occluder);
	scene.Build(vTris);
	BakeParams params;
	params.kind = ProfileKind::Spot;
	params.size = 16;
	params.spotFov = 60;
	params.circular = true;
	BakeResult result;
	std::string sError;
	ASSERT_TRUE(Bake(scene, params, result, sError));
	ASSERT_EQ(1u, result.faces.size());
	const Image& img = result.faces[0][0];
	ASSERT_EQ(0.0f, img.rgb[(8 * 16 + 2) * 3]);
	ASSERT_GT(img.rgb[(8 * 16 + 13) * 3], 0.8f);
	ASSERT_EQ(0.0f, img.rgb[(0 * 16 + 15) * 3]); // corner cut by the circle
}

UTEST(EmissionBake, TubeCoordinates)
{
	// Shared with tests/scene/light_parameters.cpp (TubeProfileUV).
	const double pts[7][3] = { { 0, 1, 0 }, { .3, 0, 1 }, { -.6, -1, 0 }, { .6, 0, -1 }, { 1.6, 1, 0 }, { -5, 0, 0 }, { 5, 0, 0 } };
	const double us[7] = { .5, .6875, .125, .875, .9375, 0, 1 };
	const double vs[5] = { .5, .75, 1, .25, .5 };
	for (int i = 0; i < 7; ++i)
	{
		double u, v;
		TubeProfileUV(Vec3(pts[i][0], pts[i][1], pts[i][2]), 1.2, u, v);
		ASSERT_NEAR(us[i], u, 1e-6);
		if (i < 5)
			ASSERT_NEAR(vs[i], v, 1e-6);
	}
}

UTEST(EmissionBake, CapsuleExit)
{
	Vec3 out;
	ASSERT_TRUE(CapsuleExit(Vec3(), Vec3(0, 1, 0), 2, .5, out));
	ASSERT_NEAR(.5, out.y, 1e-9);
	ASSERT_TRUE(CapsuleExit(Vec3(), Vec3(1, 0, 0), 2, .5, out));
	ASSERT_NEAR(1.5, out.x, 1e-9);
	ASSERT_TRUE(CapsuleExit(Vec3(), Vec3(.6, .8, 0), 2, .5, out));
	ASSERT_NEAR(.375, out.x, 1e-9);
	ASSERT_NEAR(.5, out.y, 1e-9);
}

static BakeParams TubeParams()
{
	BakeParams params;
	params.kind = ProfileKind::Tube;
	params.size = 8;
	params.samples = 4;
	params.tubeLength = 1.2;
	params.radius = .02;
	return params;
}

UTEST(EmissionBake, TubeWithoutFixture)
{
	Scene scene;
	scene.Build({});
	BakeResult result;
	std::string sError;
	ASSERT_TRUE(Bake(scene, TubeParams(), result, sError));
	const Image& img = result.faces[0][0];
	ASSERT_EQ(8, img.w);
	ASSERT_EQ(32, img.h);
	for (float f : img.rgb)
		ASSERT_NEAR(1.0f, f, 1e-6f);
	ASSERT_EQ(6u, result.faces[0].size()); // 8x32 down to 1x1
}

UTEST(EmissionBake, TubeHousing)
{
	// A plate above the tube: +Y is v = 0.5, -Y the wrap at v = 0 and 1.
	Scene scene;
	std::vector<Triangle> vTris;
	AddQuad(vTris, Vec3(-2, .1, -2), Vec3(2, .1, -2), Vec3(2, .1, 2), Vec3(-2, .1, 2), Role::Occluder);
	scene.Build(vTris);
	BakeResult result;
	std::string sError;
	ASSERT_TRUE(Bake(scene, TubeParams(), result, sError));
	const Image& img = result.faces[0][0];
	for (int col = 2; col < 6; ++col)
	{
		for (int row = img.h / 2 - 2; row < img.h / 2 + 2; ++row)
			ASSERT_LT(img.rgb[(row * img.w + col) * 3], 0.05f);
		for (int row : { 0, 1, img.h - 2, img.h - 1 })
			ASSERT_GT(img.rgb[(row * img.w + col) * 3], 0.95f);
	}
}

UTEST(EmissionBake, Deterministic)
{
	Scene scene;
	std::vector<Triangle> vTris;
	AddPlateZ(vTris, 1, Role::Glass);
	scene.Build(vTris);
	BakeParams params;
	params.size = 8;
	params.radius = 0.1;
	params.roughness = 0.1;
	BakeResult a, b;
	std::string sError;
	ASSERT_TRUE(Bake(scene, params, a, sError));
	ASSERT_TRUE(Bake(scene, params, b, sError));
	ASSERT_TRUE(Hash32(EncodeDds(a.faces)) == Hash32(EncodeDds(b.faces)));
}

UTEST(EmissionBake, AxisMap)
{
	double m[3][3];
	ASSERT_TRUE(ParseAxisMap("x,-z,y", m));
	ASSERT_EQ(1.0, m[0][0]);
	ASSERT_EQ(-1.0, m[1][2]);
	ASSERT_EQ(1.0, m[2][1]);
	ASSERT_FALSE(ParseAxisMap("x,x,y", m));
	ASSERT_FALSE(ParseAxisMap("x,y", m));
	ASSERT_FALSE(ParseAxisMap("x,y,z,x", m));
}

// A wall at x = 0.2 with a slit along z, 4 cm wide in y.
static void AddSlitWallX(std::vector<Triangle>& avTris)
{
	AddQuad(avTris, Vec3(0.2, -9, -9), Vec3(0.2, -0.02, -9), Vec3(0.2, -0.02, 9), Vec3(0.2, -9, 9), Role::Occluder);
	AddQuad(avTris, Vec3(0.2, 0.02, -9), Vec3(0.2, 9, -9), Vec3(0.2, 9, 9), Vec3(0.2, 0.02, 9), Role::Occluder);
}

UTEST(EmissionBake, EmitterShapes)
{
	std::vector<Triangle> vTris;
	AddSlitWallX(vTris);
	Scene scene;
	scene.Build(vTris);
	BakeParams a;
	a.size = 32;
	a.samples = 3;
	a.passOnMiss = true;

	// A sphere of no size is the point the disk of no size is.
	std::vector<double> vPoint = BakeCubeTexels(scene, a);
	a.shape = EmitterShape::Sphere;
	ASSERT_TRUE(vPoint == BakeCubeTexels(scene, a));

	// A panel 40 cm wide behind the slit: light leaves over a wider angle, with soft edges.
	a.shape = EmitterShape::Rect;
	a.emitterSize = Vec3(0, 0.4, 0.05);
	std::vector<double> vRect = BakeCubeTexels(scene, a);
	auto count = [&](const std::vector<double>& v, double afMin, double afMax) {
		int l = 0;
		for (int i = 0; i < a.size * a.size; ++i) // the +X face
			l += v[i * 3] > afMin && v[i * 3] < afMax;
		return l;
	};
	ASSERT_GT(count(vRect, 0.01, 2), count(vPoint, 0.01, 2) * 3);
	ASSERT_GT(count(vRect, 0.05, 0.95), count(vPoint, 0.05, 0.95));
	ASSERT_LT(vRect[(16 * 32 + 16) * 3], 0.5); // straight ahead most of the panel is behind the wall
	ASSERT_GT(vPoint[(16 * 32 + 16) * 3], 0.99);

	a.shape = EmitterShape::Ellipse;
	std::vector<double> vEllipse = BakeCubeTexels(scene, a);
	ASSERT_GT(count(vEllipse, 0.01, 2), count(vPoint, 0.01, 2) * 2);
}

UTEST(EmissionBake, BoxEmitter)
{
	// A wall through the box: only the part of the box past it is seen from there.
	std::vector<Triangle> vTris;
	AddQuad(vTris, Vec3(0.05, -9, -9), Vec3(0.05, 9, -9), Vec3(0.05, 9, 9), Vec3(0.05, -9, 9), Role::Occluder);
	Scene scene;
	scene.Build(vTris);
	BakeParams a;
	a.size = 16;
	a.passOnMiss = true;
	const size_t lFace = (size_t)16 * 16 * 3;
	auto faceMean = [&](const std::vector<double>& v, int alFace) {
		double f = 0;
		for (size_t i = 0; i < lFace; ++i)
			f += v[alFace * lFace + i];
		return f / lFace;
	};
	std::vector<double> vPoint = BakeCubeTexels(scene, a);
	ASSERT_LT(faceMean(vPoint, 0), 0.001);
	a.shape = EmitterShape::Box;
	a.emitterSize = Vec3(0.2, 0.2, 0.2);
	std::vector<double> vBox = BakeCubeTexels(scene, a);
	ASSERT_GT(faceMean(vBox, 0), 0.4);   // rays toward +X leave the +X face, past the wall
	// Toward -X the side faces count too, and a quarter of each is past the wall.
	ASSERT_GT(faceMean(vBox, 1), 0.8);
	ASSERT_LT(faceMean(vBox, 1), 0.95);
	ASSERT_NEAR(faceMean(vBox, 2), faceMean(vBox, 3), 0.06);
	ASSERT_NEAR(faceMean(vBox, 4), faceMean(vBox, 5), 0.06);

	BakeResult result;
	std::string sError;
	a.emitterSize = Vec3(0.2, -1, 0.2);
	ASSERT_FALSE(Bake(scene, a, result, sError));
}

UTEST(EmissionConfig, ShapeAndQuality)
{
	LightConfig light;
	std::string sError;
	ASSERT_TRUE(PresetOf(light) != nullptr);
	ASSERT_STREQ("Draft", PresetOf(light)->name);
	ASSERT_TRUE(FindPreset("High") != nullptr);
	ASSERT_EQ(128, FindPreset("High")->size);
	ASSERT_TRUE(FindPreset("Nope") == nullptr);
	light.size = 48;
	ASSERT_TRUE(PresetOf(light) == nullptr);

	ASSERT_TRUE(SetField(light, "Emitter.Shape", "Box", sError));
	ASSERT_TRUE(SetField(light, "Emitter.Size", "0.3 0.1 0.2", sError));
	tinyxml2::XMLDocument doc;
	tinyxml2::XMLElement* pLight = doc.NewElement("PointLight");
	doc.InsertEndChild(pLight);
	SaveLightConfig(pLight, light);
	LightConfig loaded;
	ASSERT_TRUE(LoadLightConfig(pLight->FirstChildElement("EmissionBake"), loaded, sError));
	ASSERT_STREQ("Box", loaded.shape.c_str());
	ASSERT_NEAR(0.1, loaded.emitterSize.y, 1e-12);
	EmitterShape shape;
	ASSERT_TRUE(ParseShape(loaded.shape, shape));
	ASSERT_TRUE(shape == EmitterShape::Box);

	// Settings written before the shape existed, and a shape that does not.
	pLight->FirstChildElement("EmissionBake")->FirstChildElement("Emitter")->DeleteAttribute("Shape");
	ASSERT_TRUE(LoadLightConfig(pLight->FirstChildElement("EmissionBake"), loaded, sError));
	ASSERT_STREQ("auto", loaded.shape.c_str());
	pLight->FirstChildElement("EmissionBake")->FirstChildElement("Emitter")->SetAttribute("Shape", "Blob");
	ASSERT_FALSE(LoadLightConfig(pLight->FirstChildElement("EmissionBake"), loaded, sError));
}

UTEST(EmissionConfig, Ranges)
{
	std::vector<int> v;
	ASSERT_TRUE(ParseRanges("57 12-14  3", v));
	ASSERT_EQ(5u, v.size());
	const std::string sRanges = FormatRanges(v);
	ASSERT_STREQ("3 12-14 57", sRanges.c_str());
	ASSERT_FALSE(ParseRanges("4-2", v));
	ASSERT_FALSE(ParseRanges("a", v));
}

UTEST(EmissionConfig, RulesAndOverrides)
{
	LightConfig light;
	std::vector<SubMeshInfo> vSubs = { { "Lens", 4 }, { "CageA", 2 }, { "CageB", 2 } };
	std::vector<std::vector<TriRole>> vRoles;
	std::vector<std::string> vWarnings;

	ResolveRoles(light, vSubs, vRoles, vWarnings);
	ASSERT_TRUE(vRoles[0][0].role == Role::IllumMask);

	light.rules.push_back({ "*", Role::IllumMask, 0.5 });
	light.rules.push_back({ "Cage*", Role::Occluder, 0 });
	Role glass = Role::Glass, ignore = Role::Ignore;
	SetOverride(light, "Lens", 4, 2, &glass);
	SetOverride(light, "Lens", 4, 1, &glass);
	SetOverride(light, "Lens", 4, 3, &ignore);
	SetOverride(light, "Lens", 4, 1, &ignore); // moves from glass
	ResolveRoles(light, vSubs, vRoles, vWarnings);
	ASSERT_TRUE(vWarnings.empty());
	ASSERT_TRUE(vRoles[0][0].role == Role::IllumMask);
	ASSERT_NEAR(0.5f, vRoles[0][0].threshold, 1e-6f);
	ASSERT_TRUE(vRoles[0][1].role == Role::Ignore);
	ASSERT_TRUE(vRoles[0][2].role == Role::Glass);
	ASSERT_TRUE(vRoles[0][3].role == Role::Ignore);
	ASSERT_TRUE(vRoles[2][1].role == Role::Occluder);

	SetOverride(light, "Lens", 4, 2, nullptr);
	ResolveRoles(light, vSubs, vRoles, vWarnings);
	ASSERT_TRUE(vRoles[0][2].role == Role::IllumMask);

	// A re-exported mesh is reported.
	vSubs[0].triCount = 6;
	ResolveRoles(light, vSubs, vRoles, vWarnings);
	ASSERT_EQ(1u, vWarnings.size());
}

UTEST(EmissionConfig, ElementRoundTrip)
{
	LightConfig light;
	std::string sError;
	ASSERT_TRUE(SetField(light, "Emitter.Origin", "0 -0.1 0", sError));
	ASSERT_TRUE(SetField(light, "Optics.Roughness", "0.035", sError));
	ASSERT_TRUE(SetField(light, "Bake.Size", "64", sError));
	ASSERT_TRUE(SetField(light, "Bake.Circular", "true", sError));
	ASSERT_FALSE(SetField(light, "Bake.Size", "big", sError));
	ASSERT_FALSE(SetField(light, "Bake.Nope", "1", sError));
	light.rules.push_back({ "*", Role::IllumMask, 0.25 });
	Role glass = Role::Glass;
	for (int tri : { 5, 6, 7, 20 })
		SetOverride(light, "Mesh", 584, tri, &glass);

	// Through text, as the .ent stores it. Saving twice leaves one element.
	tinyxml2::XMLDocument doc;
	tinyxml2::XMLElement* pLight = doc.NewElement("PointLight");
	doc.InsertEndChild(pLight);
	SaveLightConfig(pLight, LightConfig());
	SaveLightConfig(pLight, light);
	tinyxml2::XMLPrinter printer;
	doc.Print(&printer);
	tinyxml2::XMLDocument parsed;
	ASSERT_TRUE(parsed.Parse(printer.CStr()) == tinyxml2::XML_SUCCESS);
	const tinyxml2::XMLElement* pBake = parsed.RootElement()->FirstChildElement("EmissionBake");
	ASSERT_TRUE(pBake != nullptr);
	ASSERT_TRUE(pBake->NextSiblingElement("EmissionBake") == nullptr);

	LightConfig loaded;
	ASSERT_TRUE(LoadLightConfig(pBake, loaded, sError));
	ASSERT_NEAR(-0.1, loaded.origin.y, 1e-12);
	ASSERT_NEAR(0.035, loaded.roughness, 1e-12);
	ASSERT_EQ(64, loaded.size);
	ASSERT_TRUE(loaded.circular);
	ASSERT_EQ(1u, loaded.rules.size());
	ASSERT_NEAR(0.25, loaded.rules[0].threshold, 1e-12);
	ASSERT_EQ(1u, loaded.overrides.size());
	ASSERT_EQ(584, loaded.overrides[0].triCount);
	const std::string sRanges = FormatRanges(loaded.overrides[0].triangles);
	ASSERT_STREQ("5-7 20", sRanges.c_str());
	ASSERT_TRUE(ListFields(loaded) == ListFields(light));

	// A bad value leaves the target as it was.
	parsed.RootElement()->FirstChildElement("EmissionBake")->FirstChildElement("Bake")->SetAttribute("Size", "big");
	LightConfig kept = loaded;
	ASSERT_FALSE(LoadLightConfig(pBake, kept, sError));
	ASSERT_EQ(64, kept.size);
}

UTEST(EmissionConfig, BakeMode)
{
	// New settings bake the glass; settings saved before the mode existed baked a profile.
	const LightConfig fresh;
	ASSERT_STREQ("Glass", fresh.mode.c_str());
	tinyxml2::XMLDocument doc;
	ASSERT_EQ(tinyxml2::XML_SUCCESS, doc.Parse("<PointLight><EmissionBake><Bake Size=\"64\"/></EmissionBake></PointLight>"));
	LightConfig light;
	std::string sError;
	ASSERT_TRUE(LoadLightConfig(doc.RootElement()->FirstChildElement("EmissionBake"), light, sError));
	ASSERT_STREQ("Profile", light.mode.c_str());
	ASSERT_EQ(64, light.size);

	light.mode = "Glass";
	SaveLightConfig(doc.RootElement(), light);
	LightConfig back;
	ASSERT_TRUE(LoadLightConfig(doc.RootElement()->FirstChildElement("EmissionBake"), back, sError));
	ASSERT_STREQ("Glass", back.mode.c_str());

	ASSERT_TRUE(SetField(light, "Bake.Mode", "Profile", sError));
	doc.RootElement()->FirstChildElement("EmissionBake")->FirstChildElement("Bake")->SetAttribute("Mode", "Cube");
	ASSERT_FALSE(LoadLightConfig(doc.RootElement()->FirstChildElement("EmissionBake"), back, sError));
}

UTEST(EmissionDds, Layout)
{
	Image top;
	top.w = 2;
	top.h = 4;
	for (int i = 0; i < 8; ++i)
		top.rgb.insert(top.rgb.end(), { 1.0f, 0.5f, 0.0f });
	std::vector<Image> chain = { top, Downsample(top) };
	chain.push_back(Downsample(chain[1]));
	ASSERT_EQ(1, chain[1].w);
	ASSERT_EQ(2, chain[1].h);
	ASSERT_EQ(1, chain[2].h);

	std::vector<uint8_t> v = EncodeDds({ chain });
	ASSERT_EQ(128u + (8 + 2 + 1) * 4, v.size());
	ASSERT_EQ(4, (int)v[12]);  // height
	ASSERT_EQ(2, (int)v[16]);  // width
	ASSERT_EQ(3, (int)v[28]);  // mips
	ASSERT_EQ(0, (int)v[113]); // not a cube
	// B, G, R, A
	ASSERT_EQ(0, (int)v[128]);
	ASSERT_EQ(128, (int)v[129]);
	ASSERT_EQ(255, (int)v[130]);
	ASSERT_EQ(255, (int)v[131]);

	Image face;
	face.w = face.h = 1;
	face.rgb = { 0, 0, 0 };
	std::vector<std::vector<Image>> vCube(6, std::vector<Image>(1, face));
	v = EncodeDds(vCube);
	ASSERT_EQ(128u + 6 * 4, v.size());
	ASSERT_EQ(0xFE, (int)v[113]); // cube map, all six faces
	ASSERT_TRUE(EncodeDds(std::vector<std::vector<Image>>(2, std::vector<Image>(1, face))).empty());
}

//////////////////////////////////////////////////////////////////////////
// Glass emission

static const double kTestPi = 3.14159265358979323846;

// A pane at z = 1 over [-1,1]^2 with UVs over [0,1]^2 (U mirrored on request).
static void AddPane(std::vector<Triangle>& avTris, double x0, double x1, Role aRole, bool abMirror = false)
{
	const Vec3 p[4] = { Vec3(x0, -1, 1), Vec3(x1, -1, 1), Vec3(x1, 1, 1), Vec3(x0, 1, 1) };
	const int idx[6] = { 0, 1, 2, 0, 2, 3 };
	for (int t = 0; t < 2; ++t)
	{
		Triangle tri;
		tri.role = aRole;
		for (int k = 0; k < 3; ++k)
		{
			tri.p[k] = p[idx[t * 3 + k]];
			double u = (tri.p[k].x + 1) / 2;
			tri.uv[k][0] = abMirror ? 1 - u : u;
			tri.uv[k][1] = (tri.p[k].y + 1) / 2;
		}
		avTris.push_back(tri);
	}
}

static BakeParams GlassParams()
{
	BakeParams params;
	params.shape = EmitterShape::Sphere;
	params.size = 32;
	params.samples = 8;
	params.ior = 1; // no Fresnel loss: what reaches the pane leaves it
	return params;
}

// Bilinear with wrap, as the shader's sampler reads the map.
static void Bilinear(const Image4& aImage, double u, double v, double aOut[4])
{
	double x = u * aImage.w - 0.5, y = -v * aImage.h - 0.5;
	long long x0 = (long long)std::floor(x), y0 = (long long)std::floor(y);
	double fx = x - x0, fy = y - y0;
	for (int k = 0; k < 4; ++k)
		aOut[k] = 0;
	for (int dy = 0; dy < 2; ++dy)
		for (int dx = 0; dx < 2; ++dx)
		{
			long long xi = (((x0 + dx) % aImage.w) + aImage.w) % aImage.w, yi = (((y0 + dy) % aImage.h) + aImage.h) % aImage.h;
			double w = (dx ? fx : 1 - fx) * (dy ? fy : 1 - fy);
			for (int k = 0; k < 4; ++k)
				aOut[k] += w * aImage.rgba[((size_t)yi * aImage.w + xi) * 4 + k];
		}
}

UTEST(EmissionGlass, Encoding)
{
	for (int i = 0; i < 200; ++i)
	{
		Vec3 d = Unit(Vec3(std::sin(i * 1.7), std::cos(i * 0.61), std::sin(i * 0.37 + 1)));
		double u, v;
		OctEncode(d, u, v);
		ASSERT_TRUE(u >= 0 && u <= 1 && v >= 0 && v <= 1);
		Vec3 back = OctDecode(u, v);
		ASSERT_NEAR(d.x, back.x, 1e-9);
		ASSERT_NEAR(d.y, back.y, 1e-9);
		ASSERT_NEAR(d.z, back.z, 1e-9);
	}
	ASSERT_NEAR(0.5, DecodeSharpness(0), 1e-12);
	ASSERT_NEAR(4096.0, DecodeSharpness(255), 1e-6);
	ASSERT_NEAR(1 - 1.0 / 50, LobeMeanCosine(50), 1e-9);
	ASSERT_EQ(0, GlassTexel(0.01, -0.01, 8));
	ASSERT_EQ(7 * 8 + 1, GlassTexel(1.13, 0.01, 8)); // V up: the bottom row, wrapped in U
}

UTEST(EmissionGlass, FitLobe)
{
	// Mixtures of a lobe about the normal and a cosine lobe, from their exact moments.
	const int codes[3] = { 60, 120, 200 };
	const double shares[3] = { 1.0, 0.6, 0.25 };
	for (int code : codes)
		for (double share : shares)
		{
			double k = DecodeSharpness(code), mean = LobeMeanCosine(k);
			double m1 = share * mean + (1 - share) * 2.0 / 3;
			double m2 = share * (1 - 2 * mean / k) + (1 - share) * 0.5;
			int lCode;
			double fShare;
			FitLobe(m1, m2, 1, lCode, fShare);
			ASSERT_TRUE(std::abs(lCode - code) <= 2);
			ASSERT_NEAR(share, fShare, 0.03);
		}
	int lCode;
	double fShare;
	FitLobe(2.0 / 3, 0.5, 1, lCode, fShare); // a cosine lobe
	ASSERT_EQ(0.0, fShare);
	FitLobe(1, 1, 1, lCode, fShare); // a single direction
	ASSERT_EQ(255, lCode);
	ASSERT_EQ(1.0, fShare);
}

UTEST(EmissionGlass, LobeKeepsTheEnergy)
{
	// Radiance times cosine over the hemisphere is the exitance.
	const Vec3 axes[2] = { Vec3(0, 0, 1), Unit(Vec3(0.5, 0.2, 0.8)) };
	const int codes[2] = { 90, 180 };
	const double shares[3] = { 0, 0.5, 1 };
	for (const Vec3& axis : axes)
		for (int code : codes)
			for (double share : shares)
			{
				double sum = 0;
				const int n = 600;
				for (int i = 0; i < n; ++i)
					for (int j = 0; j < n; ++j)
					{
						double z = (i + 0.5) / n, phi = (j + 0.5) / n * 2 * kTestPi, r = std::sqrt(1 - z * z);
						sum += GlassLobeRadiance(axis, code, share, Vec3(r * std::cos(phi), r * std::sin(phi), z)) * z;
					}
				ASSERT_NEAR(1.0, sum * 2 * kTestPi / ((double)n * n), 0.03);
			}
	ASSERT_EQ(0.0, GlassLobeRadiance(axes[0], 90, 1, Vec3(0, 0, -1)));
}

// UVs that do not sit on the texel grid: the glass area of a texel must not
// depend on where the texel falls in the triangle.
UTEST(EmissionGlass, NoStripes)
{
	std::vector<Triangle> vTris;
	AddPane(vTris, -1, 1, Role::Glass);
	for (Triangle& tri : vTris)
		for (int k = 0; k < 3; ++k)
		{
			tri.uv[k][0] = 0.113 + tri.uv[k][0] * 0.631;
			tri.uv[k][1] = 0.087 + tri.uv[k][1] * 0.631;
		}
	Scene scene;
	scene.Build(vTris);
	BakeParams params = GlassParams();
	params.size = 128;
	GlassResult result;
	std::string sError;
	ASSERT_TRUE(BakeGlassEmission(scene, params, result, sError));
	ASSERT_NEAR(4 * kTestPi / 6, result.totalFlux, 0.01);

	// Glow over the exitance it should have, averaged down each column and
	// along each row of the inner texels.
	const int lFirst = 20, lLast = 90, lCount = lLast - lFirst;
	std::vector<double> vCol(lCount, 0), vRow(lCount, 0);
	for (int row = 0; row < lCount; ++row)
		for (int col = 0; col < lCount; ++col)
		{
			double u = (lFirst + col + 0.5) / 128, v = -(128 - lLast + row + 0.5) / 128 + 1;
			size_t i = (size_t)GlassTexel(u, v, 128) * 4;
			ASSERT_EQ(1.0f, result.glow.rgba[i + 3]);
			double x = (u - 0.113) / 0.631 * 2 - 1, y = (v - 0.087) / 0.631 * 2 - 1;
			double r = std::sqrt(x * x + y * y + 1);
			double f = result.glow.rgba[i] * (r * r * r);
			vCol[col] += f / lCount;
			vRow[row] += f / lCount;
		}
	for (int k = 0; k < lCount; ++k)
	{
		ASSERT_NEAR(1.0, vCol[k], 0.05);
		ASSERT_NEAR(1.0, vRow[k], 0.05);
	}
}

UTEST(EmissionGlass, ClearPane)
{
	Scene scene;
	std::vector<Triangle> vTris;
	AddPane(vTris, -1, 1, Role::Glass);
	scene.Build(vTris);
	BakeParams params = GlassParams();
	GlassResult result;
	std::string sError;
	ASSERT_TRUE(BakeGlassEmission(scene, params, result, sError));
	ASSERT_EQ(32, result.glow.w);
	ASSERT_EQ(0, result.mixedTexels);
	// The pane is one face of a cube around the emitter.
	ASSERT_NEAR(4 * kTestPi / 6, result.totalFlux, 0.01);

	const double points[3][2] = { { 0.02, 0.02 }, { 0.6, 0.02 }, { -0.7, 0.7 } };
	for (const double* p : points)
	{
		double r = std::sqrt(p[0] * p[0] + p[1] * p[1] + 1);
		size_t i = (size_t)GlassTexel((p[0] + 1) / 2, (p[1] + 1) / 2, 32) * 4;
		// Exitance: intensity * cos / r^2.
		ASSERT_NEAR(1 / (r * r * r), result.glow.rgba[i], 0.1 / (r * r * r));
		ASSERT_EQ(1.0f, result.glow.rgba[i + 3]);
		// The light leaves away from the emitter, in a narrow lobe.
		Vec3 axis = OctDecode(result.lobe.rgba[i], result.lobe.rgba[i + 1]);
		ASSERT_NEAR(p[0] / r, axis.x, 0.05);
		ASSERT_NEAR(p[1] / r, axis.y, 0.05);
		ASSERT_GT(axis.z, 0.5);
		ASSERT_GT(result.lobe.rgba[i + 2], 0.6f);
		ASSERT_GT(result.lobe.rgba[i + 3], 0.9f);
	}

	// Mirrored UVs: the same light at the same place, the frame turned with them.
	Scene mirrored;
	vTris.clear();
	AddPane(vTris, -1, 1, Role::Glass, true);
	mirrored.Build(vTris);
	GlassResult other;
	ASSERT_TRUE(BakeGlassEmission(mirrored, params, other, sError));
	size_t a = (size_t)GlassTexel(0.8, 0.5, 32) * 4, b = (size_t)GlassTexel(0.2, 0.5, 32) * 4;
	ASSERT_NEAR(result.glow.rgba[a], other.glow.rgba[b], 0.1 * result.glow.rgba[a]);
	Vec3 n, t, bt;
	TriangleFrame(mirrored.Triangles()[0], n, t, bt);
	ASSERT_NEAR(-1.0, t.x, 1e-9);
	Vec3 axis = OctDecode(other.lobe.rgba[b], other.lobe.rgba[b + 1]);
	Vec3 world = t * axis.x + bt * axis.y + n * axis.z;
	ASSERT_GT(world.x, 0.3); // away from the emitter, at x = 0.6

	// Deterministic.
	GlassResult again;
	ASSERT_TRUE(BakeGlassEmission(scene, params, again, sError));
	ASSERT_TRUE(result.glow.rgba == again.glow.rgba && result.lobe.rgba == again.lobe.rgba);
}

UTEST(EmissionGlass, HousingAndFrost)
{
	Scene scene;
	std::vector<Triangle> vTris;
	AddPane(vTris, -1, 0, Role::Glass);
	AddPane(vTris, 0, 1, Role::Occluder);
	scene.Build(vTris);
	BakeParams params = GlassParams();
	GlassResult result;
	std::string sError;
	ASSERT_TRUE(BakeGlassEmission(scene, params, result, sError));
	ASSERT_NEAR(4 * kTestPi / 12, result.totalFlux, 0.01);
	ASSERT_EQ(0, result.mixedTexels);
	ASSERT_EQ(1.0f, result.glow.rgba[(size_t)GlassTexel(0.25, 0.5, 32) * 4 + 3]);
	ASSERT_EQ(0.0f, result.glow.rgba[(size_t)GlassTexel(0.75, 0.5, 32) * 4 + 3]);
	// Beside the glass the colour is carried over, the coverage is not.
	size_t edge = (size_t)GlassTexel(0.51, 0.5, 32) * 4;
	ASSERT_GT(result.glow.rgba[edge], 0.0f);
	ASSERT_EQ(0.0f, result.glow.rgba[edge + 3]);

	// Frosted glass spreads what leaves (it needs a refracting pane to do so).
	size_t i = (size_t)GlassTexel(0.25, 0.5, 32) * 4;
	params.ior = 1.5;
	GlassResult clear, frosted;
	ASSERT_TRUE(BakeGlassEmission(scene, params, clear, sError));
	params.roughness = 0.3;
	ASSERT_TRUE(BakeGlassEmission(scene, params, frosted, sError));
	ASSERT_LT(frosted.lobe.rgba[i + 2], clear.lobe.rgba[i + 2] - 0.1f);
	ASSERT_LT(frosted.totalFlux, clear.totalFlux + 0.01);

	// All housing: nothing to bake.
	Scene closed;
	vTris.clear();
	AddPane(vTris, -1, 1, Role::Occluder);
	closed.Build(vTris);
	ASSERT_FALSE(BakeGlassEmission(closed, GlassParams(), result, sError));
}

// Two sub meshes that use the same UVs: each bake keeps its own glass, and the
// parts add up to the whole.
UTEST(EmissionGlass, SeveralEmitters)
{
	Scene scene;
	std::vector<Triangle> vTris;
	AddPane(vTris, -1, 1, Role::Glass);
	scene.Build(vTris);
	BakeParams a = GlassParams(), b = a;
	a.origin = Vec3(-0.5, 0, 0);
	b.origin = Vec3(0.5, 0, 0);
	GlassResult one, listed, other, both;
	std::string sError;
	ASSERT_TRUE(BakeGlassEmission(scene, a, one, sError));
	ASSERT_TRUE(BakeGlassEmission(scene, std::vector<BakeParams>{ a }, listed, sError));
	ASSERT_TRUE(one.glow.rgba == listed.glow.rgba && one.lobe.rgba == listed.lobe.rgba);
	ASSERT_TRUE(BakeCubeTexels(scene, a) == BakeCubeTexels(scene, std::vector<BakeParams>{ a }));

	// Two are the sum of each alone, channel by channel.
	ASSERT_TRUE(BakeGlassEmission(scene, b, other, sError));
	b.power = Vec3(1, 2, 0.5);
	ASSERT_TRUE(BakeGlassEmission(scene, { a, b }, both, sError));
	for (size_t i = 0; i < both.glow.rgba.size(); i += 4)
		for (int k = 0; k < 3; ++k)
			ASSERT_NEAR(one.glow.rgba[i + k] + b.power[k] * other.glow.rgba[i + k], both.glow.rgba[i + k], 1e-4);
	ASSERT_NEAR(one.totalFlux + other.totalFlux * 3.5 / 3, both.totalFlux, 1e-9);
	const std::vector<double> vOne = BakeCubeTexels(scene, a), vBoth = BakeCubeTexels(scene, { a, b });
	b.power = Vec3(1, 1, 1);
	const std::vector<double> vOther = BakeCubeTexels(scene, b);
	const double vPower[3] = { 1, 2, 0.5 };
	for (size_t i = 0; i < vBoth.size(); ++i)
		ASSERT_NEAR(vOne[i] + vPower[i % 3] * vOther[i], vBoth[i], 1e-9);

	// Between two mirrored bulbs the light leaves straight out, and wider than one's.
	ASSERT_TRUE(BakeGlassEmission(scene, { a, b }, both, sError));
	const size_t i = (size_t)GlassTexel(0.51, 0.51, 32) * 4;
	const Vec3 axis = OctDecode(both.lobe.rgba[i], both.lobe.rgba[i + 1]);
	ASSERT_NEAR(0.0, axis.x, 0.08);
	ASSERT_GT(axis.z, 0.98);
	ASSERT_LT(both.lobe.rgba[i + 2], one.lobe.rgba[i + 2]);

	ASSERT_FALSE(BakeGlassEmission(scene, std::vector<BakeParams>(), both, sError));
	b.power.x = -1;
	ASSERT_FALSE(BakeGlassEmission(scene, { a, b }, both, sError));
}

UTEST(EmissionConfig, With)
{
	const std::vector<std::string> v = SplitNames(" a, b c ,,a ,d");
	ASSERT_EQ(3u, v.size());
	ASSERT_STREQ("a", v[0].c_str());
	ASSERT_STREQ("b c", v[1].c_str());
	ASSERT_STREQ("d", v[2].c_str());
	ASSERT_TRUE(SplitNames(" , ").empty());

	LightConfig light, loaded;
	std::string sError;
	ASSERT_TRUE(SetField(light, "Bake.With", "PointLight_2,PointLight_3", sError));
	tinyxml2::XMLDocument doc;
	tinyxml2::XMLElement* pLight = doc.NewElement("PointLight");
	doc.InsertEndChild(pLight);
	SaveLightConfig(pLight, light);
	ASSERT_TRUE(LoadLightConfig(pLight->FirstChildElement("EmissionBake"), loaded, sError));
	ASSERT_STREQ("PointLight_2,PointLight_3", loaded.with.c_str());
}

UTEST(EmissionGlass, SubMeshes)
{
	std::vector<Triangle> vTris;
	AddPane(vTris, -1, 0, Role::Glass);
	const size_t lFirst = vTris.size();
	AddPane(vTris, 0, 1, Role::Glass);
	for (size_t i = lFirst; i < vTris.size(); ++i)
	{
		vTris[i].subMesh = 1;
		for (int k = 0; k < 3; ++k)
			vTris[i].uv[k][0] -= 0.5;
	}
	// Housing of the other sub mesh on the same texels.
	Triangle housing = vTris[lFirst];
	housing.role = Role::Occluder;
	for (int k = 0; k < 3; ++k)
		housing.p[k].z = -1;
	vTris.push_back(housing);
	Scene scene;
	scene.Build(vTris);

	BakeParams params = GlassParams();
	GlassResult whole, part[2];
	std::string sError;
	ASSERT_TRUE(BakeGlassEmission(scene, params, whole, sError));
	ASSERT_GT(whole.mixedTexels, 0);
	for (int i = 0; i < 2; ++i)
	{
		params.subMesh = i;
		ASSERT_TRUE(BakeGlassEmission(scene, params, part[i], sError));
		ASSERT_NEAR(4 * kTestPi / 12, part[i].totalFlux, 0.01);
	}
	ASSERT_NEAR(whole.totalFlux, part[0].totalFlux + part[1].totalFlux, 1e-9);
	ASSERT_EQ(0, part[0].mixedTexels);
	ASSERT_GT(part[1].mixedTexels, 0);

	const Vec3 axes[3] = { Vec3(1, 0, 0), Vec3(0, 1, 0), Vec3(0, 0, 1) };
	Vec3 lo, hi;
	ASSERT_TRUE(GlassBounds(scene, 32, axes, Vec3(), lo, hi, 1));
	ASSERT_NEAR(0.0, lo.x, 1e-9);
	ASSERT_NEAR(1.0, hi.x, 1e-9);
	ASSERT_FALSE(GlassBounds(scene, 32, axes, Vec3(), lo, hi, 2));

	// The directional profile splits the same way.
	params.subMesh = -1;
	std::vector<double> vWhole = BakeCubeTexels(scene, params), vSum(vWhole.size(), 0);
	for (int i = 0; i < 2; ++i)
	{
		params.subMesh = i;
		std::vector<double> vPart = BakeCubeTexels(scene, params);
		for (size_t k = 0; k < vSum.size(); ++k)
			vSum[k] += vPart[k];
	}
	for (size_t k = 0; k < vSum.size(); ++k)
		ASSERT_NEAR(vWhole[k], vSum[k], 1e-9);

	params.subMesh = 2;
	ASSERT_FALSE(BakeGlassEmission(scene, params, part[0], sError));
}

// Bars in front of a small bulb: at the sampling a baked light's profile gets
// (EmissionBakeScene.cpp kEstimateSamples) the map no longer depends on the rays.
UTEST(EmissionGlass, ProfileBehindBarsIsSmooth)
{
	std::vector<Triangle> vTris;
	for (int i = 0; i < 8; ++i)
		AddPane(vTris, -1 + i * 0.25, -0.75 + i * 0.25, i % 2 ? Role::Occluder : Role::Glass);
	Scene scene;
	scene.Build(vTris);
	BakeParams params = GlassParams();
	params.size = 32;
	params.radius = 0.2;
	params.subMesh = 0;
	params.samples = 64;
	const std::vector<double> vFine = BakeCubeTexels(scene, params);
	auto worst = [&](int alSamples) {
		params.samples = alSamples;
		const std::vector<double> v = BakeCubeTexels(scene, params);
		double f = 0;
		for (size_t k = 0; k < v.size(); ++k)
			f = std::max(f, std::fabs(v[k] - vFine[k]));
		return f;
	};
	ASSERT_LT(worst(32), 0.1);
	ASSERT_GT(worst(2), 0.3);
}

// The run-time estimate, summed over the pane instead of sampled: the light a
// receiver gets from the maps is what the bulb sends it through clear glass.
UTEST(EmissionGlass, ReceiverGetsTheBulbsLight)
{
	Scene scene;
	std::vector<Triangle> vTris;
	AddPane(vTris, -1, 1, Role::Glass);
	scene.Build(vTris);
	BakeParams params = GlassParams();
	params.size = 64;
	GlassResult result;
	std::string sError;
	ASSERT_TRUE(BakeGlassEmission(scene, params, result, sError));

	const Vec3 receivers[3] = { Vec3(0, 0, 5), Vec3(1.5, 0, 4), Vec3(-1, 1, 3) };
	for (const Vec3& x : receivers)
	{
		double sum = 0;
		const int n = 512;
		for (int i = 0; i < n; ++i)
			for (int j = 0; j < n; ++j)
			{
				Vec3 y((i + 0.5) / n * 2 - 1, (j + 0.5) / n * 2 - 1, 1);
				Vec3 to = x - y;
				double d2 = Dot(to, to);
				Vec3 dir = to * (1 / std::sqrt(d2));
				double glow[4], lobe[4];
				Bilinear(result.glow, (y.x + 1) / 2, (y.y + 1) / 2, glow);
				Bilinear(result.lobe, (y.x + 1) / 2, (y.y + 1) / 2, lobe);
				int code = (int)std::lround(lobe[2] * 255);
				double radiance = glow[0] * GlassLobeRadiance(OctDecode(lobe[0], lobe[1]), code, lobe[3], dir);
				// Receiver facing -Z; the pane's frame is the world's.
				sum += radiance * dir.z * dir.z / d2 * (4.0 / ((double)n * n));
			}
		double r2 = Dot(x, x);
		double expect = x.z / std::sqrt(r2) / r2;
		ASSERT_NEAR(expect, sum, 0.2 * expect);
	}
}

UTEST(EmissionDds, GlassMaps)
{
	ASSERT_EQ(0x3C00, (int)ToHalf(1.0f));
	ASSERT_EQ(0xC000, (int)ToHalf(-2.0f));
	ASSERT_EQ(0x0000, (int)ToHalf(0.0f));
	ASSERT_EQ(0x3555, (int)ToHalf(1.0f / 3));
	ASSERT_EQ(0x7BFF, (int)ToHalf(1e9f));
	ASSERT_EQ(0x0001, (int)ToHalf(5.9604645e-8f));

	Image4 img;
	img.w = 2;
	img.h = 1;
	img.rgba = { 1.0f, 0.5f, 0.0f, 0.25f, 40.0f, 0, 0, 1 };
	std::vector<uint8_t> v = EncodeDdsFloat(img);
	ASSERT_EQ(128u + 2 * 8, v.size());
	ASSERT_EQ(113, (int)v[84]); // FourCC: A16B16G16R16F
	ASSERT_EQ(0x00, (int)v[128]);
	ASSERT_EQ(0x3C, (int)v[129]); // R = 1.0
	ASSERT_EQ(ToHalf(40.0f), (uint16_t)(v[136] | (v[137] << 8)));

	v = EncodeDdsRgba(img);
	ASSERT_EQ(128u + 2 * 4, v.size());
	ASSERT_EQ(1, (int)v[28]); // one level
	// B, G, R, A
	ASSERT_EQ(0, (int)v[128]);
	ASSERT_EQ(128, (int)v[129]);
	ASSERT_EQ(255, (int)v[130]);
	ASSERT_EQ(64, (int)v[131]);
	ASSERT_TRUE(EncodeDdsFloat(Image4()).empty());
}

UTEST(EmissiveFaces, RoundTripRepaintAndErase)
{
	LightConfig cfg, loaded;
	cfg.mode = "Emissive";
	Role role = Role::Emissive;
	SetOverride(cfg, "Illum", 8, 1, &role, 2);
	SetOverride(cfg, "Illum", 8, 2, &role, 2);
	ASSERT_EQ(1u, cfg.overrides.size());
	SetOverride(cfg, "Illum", 8, 1, &role, 0.25f);
	SetOverride(cfg, "Illum", 8, 3, &role, 0);
	tinyxml2::XMLDocument doc;
	auto* source = doc.NewElement("PointLight");
	doc.InsertEndChild(source);
	SaveLightConfig(source, cfg);
	std::string error;
	auto* bake = source->FirstChildElement("EmissionBake");
	ASSERT_TRUE(LoadLightConfig(bake, loaded, error));
	ASSERT_STREQ("Emissive", loaded.mode.c_str());
	std::vector<std::vector<TriRole>> roles;
	std::vector<std::string> warnings;
	ResolveRoles(loaded, {{"Illum",8}}, roles, warnings);
	ASSERT_TRUE(warnings.empty());
	ASSERT_EQ(0.25f, roles[0][1].strength);
	ASSERT_EQ(2.f, roles[0][2].strength);
	ASSERT_EQ(0.f, roles[0][3].strength);
	SetOverride(loaded, "Illum", 8, 2, nullptr);
	ResolveRoles(loaded, {{"Illum",8}}, roles, warnings);
	ASSERT_TRUE(roles[0][2].role == Role::IllumMask);
	auto* over = bake->FirstChildElement("Faces")->FirstChildElement("Override");
	for (auto bad : {"-1","nan","inf","70000","abc"})
	{
		over->SetAttribute("Strength",bad);
		ASSERT_FALSE(LoadLightConfig(bake, loaded, error));
	}
	over->DeleteAttribute("Strength");
	ASSERT_TRUE(LoadLightConfig(bake, loaded, error));
	ASSERT_EQ(1.f, loaded.overrides.front().strength);
}

UTEST(EmissiveFaces, PrimitiveStrengthAndPatchBounds)
{
	std::vector<Triangle> tris;
	AddQuad(tris,{0,0,0},{2,0,0},{2,1,0},{0,1,0},Role::Emissive);
	AddQuad(tris,{2,1,0},{3,1,0},{3,2,0},{2,2,0},Role::Emissive);
	std::swap(tris[1], tris[2]); // disjoint primitive IDs, all UVs identical
	for (int i = 0; i < 4; ++i) { tris[i].index = i; tris[i].outward = Vec3(0,0,1); }
	tris[2].strength = 5;
	auto patches = BuildEmissivePatches(tris);
	ASSERT_EQ(2u, patches.size());
	ASSERT_EQ(2u, patches[0].faces.size());
	ASSERT_NEAR(1.,patches[0].center.x,1e-6);
	ASSERT_NEAR(0.002,patches[0].size.z,1e-6);
	ASSERT_NEAR(1.,patches[0].normal.z,1e-6);
	ASSERT_NEAR(6.,patches[0].weightedArea,1e-6);
	auto map = FaceStrengthMap(patches[0],tris.data());
	ASSERT_EQ(1.f,map.rgba[0]);
	ASSERT_EQ(0.f,map.rgba[4]);
	ASSERT_EQ(5.f,map.rgba[8]);
	ASSERT_NEAR(6.f,map.rgba[1]*map.rgba[1],1e-5f);
	for (auto& t : tris) t.strength *= 2;
	patches = BuildEmissivePatches(tris);
	ASSERT_NEAR(12.,patches[0].weightedArea,1e-6);
	tris[2].subMesh = 1;
	ASSERT_EQ(3u, BuildEmissivePatches(tris).size());
	tris[2].p[1] = tris[2].p[0];
	ASSERT_EQ(2u, BuildEmissivePatches(tris).size());
}

UTEST_MAIN();
