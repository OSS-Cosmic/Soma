// Unit tests for the SOMA .hpm -> HPL2 map tree adapter (HpmMapAdapter.cpp).
#include "resources/HpmMapAdapter.h"

#include "utest.h"

#include <tinyxml2.h>

#include <cstdlib>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

// utest's string asserts keep the raw pointer past the full expression, so a
// temporary std::string's c_str() would dangle; compare std::strings instead.
#define EXPECT_STR(expected, actual)                                            \
  do {                                                                          \
    const std::string expectedStr_ = (expected);                                \
    const std::string actualStr_ = (actual);                                    \
    EXPECT_STREQ(expectedStr_.c_str(), actualStr_.c_str());                     \
  } while (0)

namespace {

using tinyxml2::XMLDocument;
using tinyxml2::XMLElement;

const char *kMain = R"(<HPLMap ID="X" Version="1.00">
  <GlobalSettings>
    <Fog Active="true" Culling="false" Color="0.5 0.5 0.5 1" FadeStart="2" FadeEnd="30" FalloffExp="2" />
    <SkyBox Active="true" Color="1 1 1 1" Texture="D:/work/svn_soma/redist/textures/sky/sky.dds" />
  </GlobalSettings>
</HPLMap>)";

// Two sections whose local file index 0 names different files.
const char *kStatic = R"(<HPLMapTrack_StaticObject ID="X" Version="1.00">
  <Section Name="a@pc">
    <FileIndex_StaticObjects NumOfFiles="1"><File Id="0" Path="static_objects/a.dae" /></FileIndex_StaticObjects>
    <Objects><StaticObject ID="1" Name="s1" FileIndex="0"><Pose Hash="1" /></StaticObject></Objects>
  </Section>
  <Section Name="b@pc">
    <FileIndex_StaticObjects NumOfFiles="2">
      <File Id="0" Path="static_objects/b.dae" />
      <File Id="1" Path="static_objects/a.dae" />
    </FileIndex_StaticObjects>
    <Objects>
      <StaticObject ID="2" Name="s2" FileIndex="0" />
      <StaticObject ID="3" Name="s3" FileIndex="1" />
      <StaticObject ID="4" Name="s4" FileIndex="7" />
    </Objects>
  </Section>
</HPLMapTrack_StaticObject>)";

const char *kMixed = R"(<HPLMapTrack_Light ID="X" Version="1.00">
  <Section Name="a@pc"><Objects>
    <PointLight ID="10" Name="l1" Gobo="D:/work/depth/redist/lights/gobo/g.dds" Radius="2" />
    <BoxLight ID="11" Name="l2"><Irradiance><Set /></Irradiance></BoxLight>
  </Objects></Section>
</HPLMapTrack_Light>)";

const char *kSound = R"(<HPLMapTrack_Sound ID="X" Version="1.00">
  <Section Name="a@pc"><Objects>
    <Sound ID="20" Name="fmod" SoundEntityFile="level_amb/amb/hum" />
    <Sound ID="21" Name="snt" SoundEntityFile="sounds/hum.snt" />
  </Objects></Section>
</HPLMapTrack_Sound>)";

const char *kLensFlare = R"(<HPLMapTrack_LensFlare ID="X" Version="1.00">
  <Section Name="a@pc"><Objects><LensFlare ID="30" Name="f" /></Objects></Section>
</HPLMapTrack_LensFlare>)";

const char *kTerrain = R"(<HPLMapTrack_Terrain ID="X" Version="1.00">
  <Terrain Active="true" HeightMapSize="64" BaseMaterialFile="D:/x/redist/terrain/base.mat" />
</HPLMapTrack_Terrain>)";

struct Fixture {
  XMLDocument main, staticDoc, light, sound, lensflare, terrain, out;
  hpl::cHpmConvertStats stats;
  bool ok = false;

  Fixture() {
    main.Parse(kMain);
    staticDoc.Parse(kStatic);
    light.Parse(kMixed);
    sound.Parse(kSound);
    lensflare.Parse(kLensFlare);
    terrain.Parse(kTerrain);
    std::vector<std::pair<std::string, const XMLDocument *>> tracks = {
        {"StaticObject", &staticDoc}, {"Light", &light}, {"Sound", &sound},
        {"LensFlare", &lensflare},    {"Terrain", &terrain}, {"Entity", nullptr},
    };
    ok = hpl::ConvertHpmToHplMap(&main, tracks, out, &stats);
  }

  XMLElement *Contents() {
    return out.FirstChildElement("Level")->FirstChildElement("MapData")->FirstChildElement("MapContents");
  }

  std::string FilePath(const char *index, int id) {
    for (XMLElement *f = Contents()->FirstChildElement(index)->FirstChildElement(); f; f = f->NextSiblingElement())
      if (f->IntAttribute("Id") == id) return f->Attribute("Path");
    return "";
  }

  XMLElement *Static(const char *name) {
    for (XMLElement *e = Contents()->FirstChildElement("StaticObjects")->FirstChildElement(); e; e = e->NextSiblingElement())
      if (std::strcmp(e->Attribute("Name"), name) == 0) return e;
    return nullptr;
  }
};

} // namespace

UTEST(HpmNormalizeResourcePath, StripsAuthorPrefixUpToRedist) {
  EXPECT_STR("billboards/halo/a.mat", hpl::HpmNormalizeResourcePath("D:/work/svn_soma/redist/billboards/halo/a.mat"));
  EXPECT_STR("particles/dust.ps", hpl::HpmNormalizeResourcePath("d:\\work\\Redist\\particles\\dust.ps"));
}

UTEST(HpmNormalizeResourcePath, KeepsRelativeAndReducesUnknownAbsolute) {
  EXPECT_STR("static_objects/a.dae", hpl::HpmNormalizeResourcePath("static_objects/a.dae"));
  EXPECT_STR("x.dds", hpl::HpmNormalizeResourcePath("C:/somewhere/else/x.dds"));
  EXPECT_STR("", hpl::HpmNormalizeResourcePath(""));
}

UTEST(HpmConvert, GlobalSettingsMapToMapDataAttributes) {
  Fixture f;
  ASSERT_TRUE(f.ok);
  XMLElement *mapData = f.out.FirstChildElement("Level")->FirstChildElement("MapData");
  EXPECT_STREQ("true", mapData->Attribute("FogActive"));
  EXPECT_STREQ("false", mapData->Attribute("FogCulling"));
  EXPECT_STREQ("2", mapData->Attribute("FogStart"));
  EXPECT_STREQ("30", mapData->Attribute("FogEnd"));
  EXPECT_STREQ("textures/sky/sky.dds", mapData->Attribute("SkyBoxTexture"));
}

UTEST(HpmConvert, FileIndicesAreRemappedPerSectionAndDeduplicated) {
  Fixture f;
  ASSERT_TRUE(f.ok);
  EXPECT_EQ(2, f.Contents()->FirstChildElement("FileIndex_StaticObjects")->IntAttribute("NumOfFiles"));

  XMLElement *s1 = f.Static("s1");
  XMLElement *s2 = f.Static("s2");
  XMLElement *s3 = f.Static("s3");
  ASSERT_TRUE(s1 && s2 && s3);
  EXPECT_STR("static_objects/a.dae", f.FilePath("FileIndex_StaticObjects", s1->IntAttribute("FileIndex")));
  EXPECT_STR("static_objects/b.dae", f.FilePath("FileIndex_StaticObjects", s2->IntAttribute("FileIndex")));
  EXPECT_EQ(s1->IntAttribute("FileIndex"), s3->IntAttribute("FileIndex"));
  EXPECT_TRUE(s1->FirstChildElement("Pose") != nullptr); // the world loader bakes it in
}

UTEST(HpmConvert, OutOfRangeIndexIsCountedAndInvalid) {
  Fixture f;
  ASSERT_TRUE(f.ok);
  EXPECT_EQ(1, f.stats.mlBadFileIndex);
  EXPECT_GT(f.Static("s4")->IntAttribute("FileIndex"), 1);
}

UTEST(HpmConvert, LightsAndSoundsGoToEntities) {
  Fixture f;
  ASSERT_TRUE(f.ok);
  XMLElement *entities = f.Contents()->FirstChildElement("Entities");
  XMLElement *point = entities->FirstChildElement("PointLight");
  ASSERT_TRUE(point != nullptr);
  EXPECT_STREQ("lights/gobo/g.dds", point->Attribute("Gobo"));
  XMLElement *box = entities->FirstChildElement("BoxLight");
  ASSERT_TRUE(box != nullptr);
  EXPECT_TRUE(box->FirstChildElement("Irradiance") == nullptr);

  int sounds = 0;
  for (XMLElement *s = entities->FirstChildElement("Sound"); s; s = s->NextSiblingElement("Sound"))
    ++sounds;
  EXPECT_EQ(2, sounds); // FMOD event and .snt
  EXPECT_EQ(4, f.stats.mlEntities);
}

namespace {
XMLElement *ConvertDirLight(XMLDocument &out, const char *dirLight, hpl::cHpmConvertStats &stats,
                            const hpl::cHpmConvertOptions *options = nullptr) {
  XMLDocument main;
  std::string xml = std::string("<HPLMap><GlobalSettings>") + dirLight + "</GlobalSettings></HPLMap>";
  main.Parse(xml.c_str());
  std::vector<std::pair<std::string, const XMLDocument *>> tracks;
  hpl::ConvertHpmToHplMap(&main, tracks, out, &stats, options);
  return out.FirstChildElement("Level")->FirstChildElement("MapData")->FirstChildElement("MapContents")
      ->FirstChildElement("Entities")->FirstChildElement("DirectionalLight");
}
} // namespace

UTEST(HpmConvert, ActiveDirLightBecomesADirectionalLight) {
  XMLDocument out;
  hpl::cHpmConvertStats stats;
  XMLElement *light = ConvertDirLight(out,
      R"(<DirLight Active="true" DiffuseColor="0.5 0.25 1 0.9" Brightness="0.3 0.3 0.3 1" Direction="0.309 -0.84 -0.446" CastShadows="true" />)",
      stats);
  ASSERT_TRUE(light != nullptr);
  EXPECT_TRUE(stats.mbDirLight);
  EXPECT_STREQ("0.309 -0.84 -0.446", light->Attribute("Direction"));
  EXPECT_STREQ("0.5 0.25 1 1", light->Attribute("DiffuseColor"));
  EXPECT_NEAR(0.3f, light->FloatAttribute("Intensity"), 1e-6f);
  EXPECT_TRUE(light->BoolAttribute("CastShadows"));
}

UTEST(HpmConvert, SunSizeComesFromMapDataOnly) {
  // The size travels in MapData, where a map delta can set it.
  auto convert = [](XMLDocument &out, const char *sunAttributes) {
    XMLDocument main;
    std::string xml = std::string(R"(<HPLMap><GlobalSettings><Fog Active="true" Underwater="true" /><DirLight Active="true" DiffuseColor="1 1 1 1" Brightness="1 1 1 1" )") +
                      sunAttributes + " /></GlobalSettings></HPLMap>";
    main.Parse(xml.c_str());
    std::vector<std::pair<std::string, const XMLDocument *>> tracks;
    hpl::ConvertHpmToHplMap(&main, tracks, out, nullptr, nullptr);
    return out.FirstChildElement("Level")->FirstChildElement("MapData");
  };
  auto sun = [](XMLElement *mapData) {
    return mapData->FirstChildElement("MapContents")->FirstChildElement("Entities")->FirstChildElement("DirectionalLight");
  };
  XMLDocument retail;
  XMLElement *mapData = convert(retail, "");
  hpl::ApplyMapSunSize(mapData, mapData->FirstChildElement("MapContents"));
  EXPECT_TRUE(mapData->Attribute("DirLightAngularRadius") == nullptr);
  EXPECT_TRUE(sun(mapData)->Attribute("AngularRadius") == nullptr);

  // As a delta would set it.
  mapData->SetAttribute("DirLightAngularRadius", "0.25");
  hpl::ApplyMapSunSize(mapData, mapData->FirstChildElement("MapContents"));
  EXPECT_STREQ("0.25", sun(mapData)->Attribute("AngularRadius"));

  XMLDocument sized;
  mapData = convert(sized, R"(AngularRadius="0.4")");
  hpl::ApplyMapSunSize(mapData, mapData->FirstChildElement("MapContents"));
  EXPECT_STREQ("0.4", sun(mapData)->Attribute("AngularRadius"));
}

UTEST(HpmConvert, InactiveOrBlackDirLightIsLeftOut) {
  const char *cases[] = {
      R"(<DirLight Active="false" DiffuseColor="1 1 1 1" Brightness="1 1 1 1" />)",
      R"(<DirLight Active="true" DiffuseColor="0 0 0 1" Brightness="1 1 1 1" />)",
      R"(<DirLight Active="true" DiffuseColor="1 1 1 1" Brightness="0 0 0 1" />)",
  };
  for (const char *dirLight : cases) {
    XMLDocument out;
    hpl::cHpmConvertStats stats;
    EXPECT_TRUE(ConvertDirLight(out, dirLight, stats) == nullptr);
    EXPECT_FALSE(stats.mbDirLight);
  }
}

UTEST(HpmConvert, EditorImportLeavesOutTheDirLight) {
  XMLDocument out;
  hpl::cHpmConvertStats stats;
  hpl::cHpmConvertOptions options;
  options.mbIncludeDirLight = false;
  EXPECT_TRUE(ConvertDirLight(out, R"(<DirLight Active="true" DiffuseColor="1 1 1 1" Brightness="1 1 1 1" />)",
                              stats, &options) == nullptr);
}

UTEST(HpmConvert, LightsCarryTheirConnectedLightMaskBox) {
  // The Light track comes before the LightMask track: masks are resolved first.
  XMLDocument lights;
  lights.Parse(R"(<HPLMapTrack_Light ID="L" Version="1.00"><Section Name="a@pc"><Objects>
    <PointLight ID="10" Name="masked" WorldPos="0 1 0" Radius="2" ConnectedLightMaskID="77" />
    <SpotLight ID="11" Name="free" WorldPos="0 1 0" Radius="2" ConnectedLightMaskID="4294967295" />
  </Objects></Section></HPLMapTrack_Light>)");
  XMLDocument masks;
  masks.Parse(R"(<HPLMapTrack_LightMask ID="M" Version="1.00"><Section Name="a@pc"><Objects>
    <LightMaskBox ID="77" Name="LightMaskBox_1" WorldPos="1 2 3" Rotation="0 0 0" Scale="1 1 1" Size="4 5 6" />
  </Objects></Section></HPLMapTrack_LightMask>)");
  std::vector<std::pair<std::string, const XMLDocument *>> tracks = {{"Light", &lights}, {"LightMask", &masks}};

  XMLDocument out;
  hpl::cHpmConvertStats stats;
  ASSERT_TRUE(hpl::ConvertHpmToHplMap(nullptr, tracks, out, &stats));
  XMLElement *entities = out.FirstChildElement("Level")->FirstChildElement("MapData")
                             ->FirstChildElement("MapContents")->FirstChildElement("Entities");
  ASSERT_TRUE(entities != nullptr);
  XMLElement *masked = nullptr, *free = nullptr;
  for (XMLElement *e = entities->FirstChildElement(); e; e = e->NextSiblingElement()) {
    const char *name = e->Attribute("Name");
    if (name && std::strcmp(name, "masked") == 0) masked = e;
    if (name && std::strcmp(name, "free") == 0) free = e;
  }
  ASSERT_TRUE(masked != nullptr);
  ASSERT_TRUE(free != nullptr);
  EXPECT_STREQ("1 2 3", masked->Attribute("LightMaskCenter"));
  EXPECT_STREQ("4 5 6", masked->Attribute("LightMaskSize"));
  EXPECT_TRUE(free->Attribute("LightMaskSize") == nullptr);
}

UTEST(HpmConvert, ExposureAreasGoToTheirOwnListWithoutGuids) {
  XMLDocument track;
  track.Parse(R"(<HPLMapTrack_ExposureArea ID="X" Version="1.00"><Section Name="a@pc"><Objects>
    <ExposureArea ID="1" Name="dark" WorldPos="1 2 3" Scale="4 5 6" Exposure="-1" WhiteCut="4" TransitionTime="2" />
  </Objects></Section></HPLMapTrack_ExposureArea>)");
  std::vector<std::pair<std::string, const XMLDocument *>> tracks = {{"ExposureArea", &track}};

  XMLDocument out;
  hpl::cHpmConvertStats stats;
  ASSERT_TRUE(hpl::ConvertHpmToHplMap(nullptr, tracks, out, &stats));
  XMLElement *contents = out.FirstChildElement("Level")->FirstChildElement("MapData")->FirstChildElement("MapContents");
  XMLElement *area = contents->FirstChildElement("ExposureAreas")->FirstChildElement("ExposureArea");
  ASSERT_TRUE(area != nullptr);
  EXPECT_STREQ("-1", area->Attribute("Exposure"));
  EXPECT_TRUE(area->Attribute("GUID") == nullptr);
  EXPECT_EQ(1, stats.mlExposureAreas);
  EXPECT_EQ(0, stats.mlSkipped);

  hpl::cHpmConvertOptions options;
  options.mbIncludeExposureAreas = false;
  XMLDocument editorOut;
  hpl::cHpmConvertStats editorStats;
  ASSERT_TRUE(hpl::ConvertHpmToHplMap(nullptr, tracks, editorOut, &editorStats, &options));
  EXPECT_TRUE(editorOut.FirstChildElement("Level")->FirstChildElement("MapData")->FirstChildElement("MapContents")
                  ->FirstChildElement("ExposureAreas") == nullptr);
  EXPECT_EQ(1, editorStats.mlSkipped);
}

UTEST(HpmConvert, UnsupportedTypesAreSkipped) {
  Fixture f;
  ASSERT_TRUE(f.ok);
  EXPECT_EQ(1, f.stats.mlSkipped); // lens flare
  EXPECT_EQ(1u, f.stats.mvSkippedTypes.size());
}

UTEST(HpmTerrain, BothTrianglesFaceUpForFullAndPartialPatches) {
  for (int stride : {33, 32, 2}) {
    const auto indices = hpl::HpmTerrainQuadIndices(stride, stride);
    for (int i : {0, 3}) {
      const int a = indices[i], b = indices[i + 1], c = indices[i + 2];
      const int dx1 = b % stride - a % stride, dz1 = b / stride - a / stride;
      const int dx2 = c % stride - a % stride, dz2 = c / stride - a / stride;
      EXPECT_EQ(1, dz2 * dx1 - dx2 * dz1);
    }
    EXPECT_EQ(4u, std::set<unsigned int>(indices.begin(), indices.end()).size());
  }
}

UTEST(HpmConvert, TerrainIsCopiedAfterLoaderSections) {
  Fixture f;
  ASSERT_TRUE(f.ok);
  XMLElement *terrain = f.Contents()->FirstChildElement("Terrain");
  ASSERT_TRUE(terrain != nullptr);
  EXPECT_STREQ("terrain/base.mat", terrain->Attribute("BaseMaterialFile"));

  // Loader order: file indices first, then object sections, extras last.
  const char *expected[] = {"FileIndex_StaticObjects", "FileIndex_Entities", "FileIndex_Decals", "StaticObjects",
                            "Primitives", "Decals", "StaticObjectCombos", "Entities", "Terrain"};
  XMLElement *e = f.Contents()->FirstChildElement();
  for (const char *name : expected) {
    ASSERT_TRUE(e != nullptr);
    EXPECT_STREQ(name, e->Name());
    e = e->NextSiblingElement();
  }
  EXPECT_TRUE(e == nullptr);
}

UTEST(HpmConvert, DetailMeshInstancesBecomeStaticObjects) {
  XMLDocument detail, out;
  detail.Parse(R"(<HPLMapTrack_DetailMeshes ID="X" Version="1.00"><DetailMeshes MaxRange="60"><Sections>
    <Section Name="a@pc"><DetailMesh File="detail_meshes/b.dae" NumOfInstances="2">
      <DetailMeshEntityIDs>1 2</DetailMeshEntityIDs>
      <DetailMeshEntityPositions>1 2 3 4 5 6</DetailMeshEntityPositions>
      <DetailMeshEntityRotations>1 0 0 0 0.5 0 0.5 0</DetailMeshEntityRotations>
      <DetailMeshEntityRadii>0.5 2</DetailMeshEntityRadii>
    </DetailMesh></Section></Sections></DetailMeshes></HPLMapTrack_DetailMeshes>)");
  std::vector<std::pair<std::string, const XMLDocument *>> tracks = {{"DetailMeshes", &detail}};
  hpl::cHpmConvertStats stats;
  ASSERT_TRUE(hpl::ConvertHpmToHplMap(nullptr, tracks, out, &stats));
  EXPECT_EQ(2, stats.mlDetailMeshes);

  XMLElement *contents = out.FirstChildElement("Level")->FirstChildElement("MapData")->FirstChildElement("MapContents");
  XMLElement *obj = contents->FirstChildElement("StaticObjects")->FirstChildElement("StaticObject");
  ASSERT_TRUE(obj != nullptr);
  EXPECT_STREQ("1 2 3", obj->Attribute("WorldPos"));
  EXPECT_STREQ("1 0 0 0", obj->Attribute("RotationQuat"));
  EXPECT_STREQ("0.5", obj->Attribute("DetailRadius")); // the loader makes it a scale
  EXPECT_FALSE(obj->BoolAttribute("Collides", true));
  obj = obj->NextSiblingElement();
  ASSERT_TRUE(obj != nullptr);
  EXPECT_STREQ("4 5 6", obj->Attribute("WorldPos"));
  EXPECT_STREQ("2", obj->Attribute("DetailRadius"));
  EXPECT_STREQ("detail_meshes/b.dae",
               contents->FirstChildElement("FileIndex_StaticObjects")->FirstChildElement("File")->Attribute("Path"));
}

namespace {
std::vector<unsigned char> MakeDds(unsigned int width, unsigned int height, unsigned int bitCount, unsigned int pfFlags,
                                   const std::vector<unsigned char> &pixels) {
  std::vector<unsigned char> data(128, 0);
  std::memcpy(data.data(), "DDS ", 4);
  auto put = [&](size_t offset, unsigned int v) {
    for (int i = 0; i < 4; ++i) data[offset + i] = (unsigned char)(v >> (8 * i));
  };
  put(4, 124);
  put(12, height);
  put(16, width);
  put(80, pfFlags);
  put(88, bitCount);
  data.insert(data.end(), pixels.begin(), pixels.end());
  return data;
}
} // namespace

UTEST(HpmMapAdapter, DecodesUncompressedDdsHeights) {
  // 2x1, 24 bit, B,G,R per pixel: full height then a mid value 0x804020.
  const std::vector<unsigned char> pixels = {0xFF, 0xFF, 0xFF, 0x20, 0x40, 0x80};
  const std::vector<unsigned char> dds = MakeDds(2, 1, 24, 0x40, pixels);
  hpl::cHpmDdsImage image;
  ASSERT_TRUE(hpl::HpmDecodeUncompressedDds(dds.data(), dds.size(), image));
  EXPECT_EQ(2, image.mlWidth);
  EXPECT_EQ(1, image.mlHeight);
  EXPECT_NEAR(1.0f, image.Height24(0, 0), 1e-6f);
  EXPECT_NEAR((float)0x804020 / (float)0xFFFFFF, image.Height24(1, 0), 1e-6f);
  EXPECT_NEAR(0x80 / 255.0f, image.Channel(1, 0, 0), 1e-6f); // R
  EXPECT_NEAR(0x20 / 255.0f, image.Channel(1, 0, 2), 1e-6f); // B
  EXPECT_NEAR(1.0f, image.Channel(1, 0, 3), 1e-6f);          // no alpha
  EXPECT_NEAR(image.Height24(1, 0), image.Height24(5, -3), 1e-6f); // clamped
}

UTEST(HpmMapAdapter, RejectsCompressedOrTruncatedDds) {
  hpl::cHpmDdsImage image;
  const std::vector<unsigned char> fourcc = MakeDds(4, 4, 0, 0x4, std::vector<unsigned char>(16, 0));
  EXPECT_FALSE(hpl::HpmDecodeUncompressedDds(fourcc.data(), fourcc.size(), image));
  const std::vector<unsigned char> truncated = MakeDds(4, 4, 32, 0x41, std::vector<unsigned char>(10, 0));
  EXPECT_FALSE(hpl::HpmDecodeUncompressedDds(truncated.data(), truncated.size(), image));
  EXPECT_FALSE(hpl::HpmDecodeUncompressedDds(nullptr, 0, image));
}

// ---------------------------------------------------------------------------
// Editor round trip: ConvertHpmToHplMap (editor options) -> edit -> Apply.
// ---------------------------------------------------------------------------
namespace {

const char *kEditStatic = R"(<HPLMapTrack_StaticObject ID="X" Version="1.00">
  <Section Name="a@pc">
    <FileIndex_StaticObjects NumOfFiles="1"><File Id="0" Path="D:/work/svn/redist/static_objects/a.dae" /></FileIndex_StaticObjects>
    <Objects>
      <StaticObject ID="1" Name="s1" CreStamp="5" WorldPos="1 2 3" Rotation="0 0 0" Scale="1 1 1" FileIndex="0" UID="9 9 9"><Pose Hash="1" /></StaticObject>
    </Objects>
  </Section>
  <Section Name="b@pc">
    <FileIndex_StaticObjects NumOfFiles="2">
      <File Id="0" Path="static_objects/b.dae" />
      <File Id="1" Path="static_objects/a.dae" />
    </FileIndex_StaticObjects>
    <Objects>
      <StaticObject ID="1" Name="s2" WorldPos="4 5 6" Rotation="0 0 0" Scale="1 1 1" FileIndex="0" />
      <Compound ID="7" Name="group" />
      <StaticObject ID="3" Name="s3" WorldPos="7 8 9" Rotation="0 0 0" Scale="1 1 1" FileIndex="1" />
    </Objects>
  </Section>
</HPLMapTrack_StaticObject>)";

std::string Print(const XMLDocument &doc) {
  tinyxml2::XMLPrinter printer;
  doc.Print(&printer);
  return printer.CStr();
}

struct RoundTrip {
  XMLDocument main, staticDoc, light, lensflare, terrain, editor;
  std::set<std::string> loaded;
  std::string staticBefore, lensflareBefore, mainBefore;

  RoundTrip() {
    main.Parse(kMain);
    staticDoc.Parse(kEditStatic);
    lensflare.Parse(kLensFlare);
    terrain.Parse(kTerrain);
    staticBefore = Print(staticDoc);
    lensflareBefore = Print(lensflare);
    mainBefore = Print(main);

    hpl::cHpmConvertOptions options;
    options.mbIncludeDetailMeshes = false;
    options.mbIncludeTerrain = false;
    std::vector<std::pair<std::string, const XMLDocument *>> tracks = {
        {"StaticObject", &staticDoc}, {"Light", &light}, {"LensFlare", &lensflare}, {"Terrain", &terrain}};
    hpl::ConvertHpmToHplMap(&main, tracks, editor, nullptr, &options);
    for (XMLElement *e = Contents()->FirstChildElement("StaticObjects")->FirstChildElement(); e; e = e->NextSiblingElement())
      loaded.insert(e->Attribute("GUID"));
  }

  XMLElement *Contents() {
    return editor.FirstChildElement("Level")->FirstChildElement("MapData")->FirstChildElement("MapContents");
  }

  XMLElement *Edited(const char *name) {
    for (XMLElement *e = Contents()->FirstChildElement("StaticObjects")->FirstChildElement(); e; e = e->NextSiblingElement())
      if (std::strcmp(e->Attribute("Name"), name) == 0) return e;
    return nullptr;
  }

  int EditorFileId(const char *path) {
    XMLElement *index = Contents()->FirstChildElement("FileIndex_StaticObjects");
    int maxId = -1;
    for (XMLElement *f = index->FirstChildElement(); f; f = f->NextSiblingElement()) {
      if (std::strcmp(f->Attribute("Path"), path) == 0) return f->IntAttribute("Id");
      maxId = std::max(maxId, f->IntAttribute("Id"));
    }
    XMLElement *f = editor.NewElement("File");
    f->SetAttribute("Id", maxId + 1);
    f->SetAttribute("Path", path);
    index->InsertEndChild(f);
    return maxId + 1;
  }

  bool Apply(hpl::cHpmApplyStats &stats) {
    std::vector<std::pair<std::string, XMLDocument *>> tracks = {
        {"StaticObject", &staticDoc}, {"Light", &light}, {"LensFlare", &lensflare}, {"Terrain", &terrain}};
    return hpl::ApplyHplMapToHpm(editor.RootElement(), &main, tracks, loaded, &stats);
  }

  XMLElement *Section(int n) {
    XMLElement *sec = staticDoc.RootElement()->FirstChildElement("Section");
    while (sec && n--) sec = sec->NextSiblingElement("Section");
    return sec;
  }

  XMLElement *Original(const char *name) {
    for (XMLElement *sec = staticDoc.RootElement()->FirstChildElement("Section"); sec; sec = sec->NextSiblingElement("Section"))
      for (XMLElement *e = sec->FirstChildElement("Objects")->FirstChildElement(); e; e = e->NextSiblingElement())
        if (e->Attribute("Name") && std::strcmp(e->Attribute("Name"), name) == 0) return e;
    return nullptr;
  }
};

} // namespace

UTEST(HpmEditor, GuidsAreDeterministicAndUniquePerSectionObject) {
  RoundTrip a, b;
  ASSERT_TRUE(a.Edited("s1") && a.Edited("s2") && a.Edited("s3"));
  EXPECT_STR(a.Edited("s2")->Attribute("GUID"), b.Edited("s2")->Attribute("GUID"));
  EXPECT_EQ(16u, std::string(a.Edited("s1")->Attribute("GUID")).size());
  // s1 and s2 share ID 1 in different Sections; their keys still differ.
  EXPECT_NE(std::string(a.Edited("s1")->Attribute("GUID")), std::string(a.Edited("s2")->Attribute("GUID")));
  EXPECT_STR(hpl::HpmObjectKey("StaticObject", 1, "b@pc", 2), a.Edited("s3")->Attribute("GUID"));
}

UTEST(HpmEditor, EditorImportLeavesOutTerrain) {
  RoundTrip rt;
  EXPECT_TRUE(rt.Contents()->FirstChildElement("Terrain") == nullptr);
}

UTEST(HpmEditor, UnchangedSaveWritesNothing) {
  RoundTrip rt;
  hpl::cHpmApplyStats stats;
  ASSERT_TRUE(rt.Apply(stats));
  EXPECT_EQ(0, stats.mlUpdated);
  EXPECT_EQ(0, stats.mlDeleted);
  EXPECT_EQ(0, stats.mlAdded);
  EXPECT_FALSE(stats.mbMainChanged);
  EXPECT_TRUE(stats.msChangedTracks.empty());
  EXPECT_STR(rt.staticBefore, Print(rt.staticDoc));
  EXPECT_STR(rt.mainBefore, Print(rt.main));
}

UTEST(HpmEditor, MovedObjectKeepsHpl3Data) {
  RoundTrip rt;
  rt.Edited("s1")->SetAttribute("WorldPos", "10 20 30");
  rt.Edited("s1")->SetAttribute("EditorOnlyThing", "x"); // not on the original: dropped
  hpl::cHpmApplyStats stats;
  ASSERT_TRUE(rt.Apply(stats));
  EXPECT_EQ(1, stats.mlUpdated);
  EXPECT_EQ(1u, stats.msChangedTracks.count("StaticObject"));
  XMLElement *s1 = rt.Original("s1");
  ASSERT_TRUE(s1 != nullptr);
  EXPECT_STREQ("10 20 30", s1->Attribute("WorldPos"));
  EXPECT_STREQ("9 9 9", s1->Attribute("UID"));
  EXPECT_STREQ("5", s1->Attribute("CreStamp"));
  EXPECT_EQ(0, s1->IntAttribute("FileIndex", -1)); // absolute author path still matches
  EXPECT_TRUE(s1->FirstChildElement("Pose") != nullptr);
  EXPECT_TRUE(s1->Attribute("EditorOnlyThing") == nullptr);
}

UTEST(HpmEditor, FileChangeResolvesIntoThatSectionsTable) {
  RoundTrip rt;
  rt.Edited("s2")->SetAttribute("FileIndex", rt.EditorFileId("static_objects/a.dae"));
  rt.Edited("s3")->SetAttribute("FileIndex", rt.EditorFileId("static_objects/new.dae"));
  hpl::cHpmApplyStats stats;
  ASSERT_TRUE(rt.Apply(stats));
  EXPECT_EQ(2, stats.mlUpdated);
  EXPECT_EQ(1, rt.Original("s2")->IntAttribute("FileIndex")); // existing entry reused
  EXPECT_EQ(2, rt.Original("s3")->IntAttribute("FileIndex")); // appended
  XMLElement *index = rt.Section(1)->FirstChildElement("FileIndex_StaticObjects");
  EXPECT_EQ(3, index->IntAttribute("NumOfFiles"));
  EXPECT_STREQ("static_objects/new.dae", index->LastChildElement("File")->Attribute("Path"));
  // Section a's table is untouched.
  EXPECT_EQ(1, rt.Section(0)->FirstChildElement("FileIndex_StaticObjects")->IntAttribute("NumOfFiles"));
}

UTEST(HpmEditor, DeleteRemovesOnlyObjectsTheEditorLoaded) {
  RoundTrip rt;
  std::string s2Guid = rt.Edited("s2")->Attribute("GUID");
  rt.loaded.erase(s2Guid); // pretend the editor failed to load s2
  XMLElement *list = rt.Contents()->FirstChildElement("StaticObjects");
  list->DeleteChild(rt.Edited("s1"));
  list->DeleteChild(rt.Edited("s2"));
  hpl::cHpmApplyStats stats;
  ASSERT_TRUE(rt.Apply(stats));
  EXPECT_EQ(1, stats.mlDeleted);
  EXPECT_TRUE(rt.Original("s1") == nullptr);
  EXPECT_TRUE(rt.Original("s2") != nullptr);
  EXPECT_TRUE(rt.Original("group") != nullptr); // never imported: untouched
  EXPECT_TRUE(rt.Original("s3") != nullptr);
}

UTEST(HpmEditor, NewObjectsGoToAnEditorSection) {
  RoundTrip rt;
  XMLElement *obj = rt.editor.NewElement("StaticObject");
  obj->SetAttribute("ID", 99);
  obj->SetAttribute("Name", "fresh");
  obj->SetAttribute("GUID", "00000000000000ab");
  obj->SetAttribute("FileIndex", rt.EditorFileId("static_objects/c.dae"));
  rt.Contents()->FirstChildElement("StaticObjects")->InsertEndChild(obj);
  XMLElement *light = rt.editor.NewElement("PointLight");
  light->SetAttribute("Name", "lamp");
  rt.Contents()->FirstChildElement("Entities")->InsertEndChild(light);
  XMLElement *bogus = rt.editor.NewElement("Mystery");
  rt.Contents()->FirstChildElement("Entities")->InsertEndChild(bogus);

  hpl::cHpmApplyStats stats;
  ASSERT_TRUE(rt.Apply(stats));
  EXPECT_EQ(2, stats.mlAdded);
  EXPECT_EQ(1, stats.mlUnroutable);

  XMLElement *sec = rt.staticDoc.RootElement()->LastChildElement("Section");
  EXPECT_STREQ(hpl::kHpmEditorSectionName, sec->Attribute("Name"));
  XMLElement *fresh = sec->FirstChildElement("Objects")->FirstChildElement("StaticObject");
  ASSERT_TRUE(fresh != nullptr);
  EXPECT_TRUE(fresh->Attribute("GUID") == nullptr);
  EXPECT_EQ(0, fresh->IntAttribute("FileIndex", -1));
  EXPECT_STREQ("static_objects/c.dae", sec->FirstChildElement("FileIndex_StaticObjects")->FirstChildElement("File")->Attribute("Path"));

  // The Light track had no file: a root and Section are created.
  ASSERT_TRUE(rt.light.RootElement() != nullptr);
  EXPECT_STREQ("HPLMapTrack_Light", rt.light.RootElement()->Name());
  EXPECT_TRUE(rt.light.RootElement()->FirstChildElement("Section")->FirstChildElement("Objects")->FirstChildElement("PointLight") != nullptr);
}

UTEST(HpmEditor, GlobalSettingsWriteBackAndOtherTracksStayIntact) {
  RoundTrip rt;
  XMLElement *mapData = rt.editor.FirstChildElement("Level")->FirstChildElement("MapData");
  mapData->SetAttribute("FogEnd", "50");
  hpl::cHpmApplyStats stats;
  ASSERT_TRUE(rt.Apply(stats));
  EXPECT_TRUE(stats.mbMainChanged);
  XMLElement *fog = rt.main.RootElement()->FirstChildElement("GlobalSettings")->FirstChildElement("Fog");
  EXPECT_STREQ("50", fog->Attribute("FadeEnd"));
  EXPECT_STREQ("2", fog->Attribute("FadeStart"));
  // Sky texture kept its authored absolute path (same resource).
  EXPECT_STREQ("D:/work/svn_soma/redist/textures/sky/sky.dds",
               rt.main.RootElement()->FirstChildElement("GlobalSettings")->FirstChildElement("SkyBox")->Attribute("Texture"));
  EXPECT_STR(rt.lensflareBefore, Print(rt.lensflare));
}

UTEST(HpmEditor, SkyLightRoundTripsAndRetailMapsHaveNone) {
  RoundTrip rt;
  XMLElement *mapData = rt.editor.FirstChildElement("Level")->FirstChildElement("MapData");
  EXPECT_TRUE(mapData->Attribute("SkyBoxLightBrightness") == nullptr);
  EXPECT_TRUE(mapData->Attribute("SkyBoxLightColor") == nullptr);
  mapData->SetAttribute("SkyBoxLightBrightness", "2.5");
  mapData->SetAttribute("SkyBoxLightColor", "1 0.5 0.25 1");
  hpl::cHpmApplyStats stats;
  ASSERT_TRUE(rt.Apply(stats));
  EXPECT_TRUE(stats.mbMainChanged);

  XMLDocument again;
  std::vector<std::pair<std::string, const XMLDocument *>> tracks;
  hpl::ConvertHpmToHplMap(&rt.main, tracks, again, nullptr, nullptr);
  mapData = again.FirstChildElement("Level")->FirstChildElement("MapData");
  EXPECT_STREQ("2.5", mapData->Attribute("SkyBoxLightBrightness"));
  EXPECT_STREQ("1 0.5 0.25 1", mapData->Attribute("SkyBoxLightColor"));
}

UTEST(HpmEditor, RemapRetagsShiftedAndNewObjects) {
  RoundTrip rt;
  std::string s1 = rt.Edited("s1")->Attribute("GUID");
  std::string s3 = rt.Edited("s3")->Attribute("GUID");
  rt.Contents()->FirstChildElement("StaticObjects")->DeleteChild(rt.Edited("s2"));
  XMLElement *obj = rt.editor.NewElement("StaticObject");
  obj->SetAttribute("Name", "fresh");
  obj->SetAttribute("GUID", "00000000000000AB");
  rt.Contents()->FirstChildElement("StaticObjects")->InsertEndChild(obj);

  hpl::cHpmApplyStats stats;
  ASSERT_TRUE(rt.Apply(stats));
  EXPECT_EQ(3u, stats.mmapGuidRemap.size());
  EXPECT_STR(s1, stats.mmapGuidRemap[s1]); // untouched Section: same key
  // s2 (ordinal 0 of b) is gone, the Compound moves to 0 and s3 to 1.
  EXPECT_STR(hpl::HpmObjectKey("StaticObject", 1, "b@pc", 1), stats.mmapGuidRemap[s3]);
  EXPECT_STR(hpl::HpmObjectKey("StaticObject", 2, hpl::kHpmEditorSectionName, 0), stats.mmapGuidRemap["00000000000000ab"]);

  // A second import keys every object exactly as the remap says.
  hpl::cHpmConvertOptions options;
  XMLDocument again;
  std::vector<std::pair<std::string, const XMLDocument *>> tracks = {{"StaticObject", &rt.staticDoc}};
  hpl::ConvertHpmToHplMap(&rt.main, tracks, again, nullptr, &options);
  std::set<std::string> keys;
  for (XMLElement *e = again.RootElement()->FirstChildElement("MapData")->FirstChildElement("MapContents")
                           ->FirstChildElement("StaticObjects")->FirstChildElement();
       e; e = e->NextSiblingElement())
    keys.insert(e->Attribute("GUID"));
  std::set<std::string> remapped;
  for (auto &kv : stats.mmapGuidRemap) remapped.insert(kv.second);
  EXPECT_TRUE(keys == remapped);
}

// Opt-in: HPM_ROUNDTRIP_MAP=/path/to/map.hpm runs import + unchanged
// write-back on real SOMA files and checks nothing would be rewritten.
UTEST(HpmEditor, RealMapUnchangedRoundTrip) {
  const char *path = std::getenv("HPM_ROUNDTRIP_MAP");
  if (path == nullptr) return;
  XMLDocument main;
  ASSERT_EQ(tinyxml2::XML_SUCCESS, main.LoadFile(path));
  std::vector<std::unique_ptr<XMLDocument>> owned;
  std::vector<std::pair<std::string, const XMLDocument *>> tracks;
  std::vector<std::pair<std::string, XMLDocument *>> mutableTracks;
  std::vector<std::string> before;
  for (const std::string &name : hpl::HpmTrackNames()) {
    owned.emplace_back(new XMLDocument());
    std::string file = std::string(path) + "_" + name;
    if (owned.back()->LoadFile(file.c_str()) != tinyxml2::XML_SUCCESS) owned.back()->Clear();
    if (owned.back()->RootElement()) tracks.push_back({name, owned.back().get()});
    mutableTracks.push_back({name, owned.back().get()});
    before.push_back(Print(*owned.back()));
  }
  hpl::cHpmConvertOptions options;
  options.mbIncludeDetailMeshes = false;
  options.mbIncludeTerrain = false;
  XMLDocument editor;
  hpl::cHpmConvertStats convertStats;
  ASSERT_TRUE(hpl::ConvertHpmToHplMap(&main, tracks, editor, &convertStats, &options));
  std::set<std::string> loaded;
  XMLElement *contents = editor.RootElement()->FirstChildElement("MapData")->FirstChildElement("MapContents");
  for (const char *cat : {"StaticObjects", "Primitives", "Decals", "Entities"})
    for (XMLElement *e = contents->FirstChildElement(cat)->FirstChildElement(); e; e = e->NextSiblingElement())
      loaded.insert(e->Attribute("GUID"));
  EXPECT_EQ((size_t)(convertStats.mlStaticObjects + convertStats.mlPrimitives + convertStats.mlDecals + convertStats.mlEntities),
            loaded.size()); // every key unique

  std::string mainBefore = Print(main);
  hpl::cHpmApplyStats stats;
  ASSERT_TRUE(hpl::ApplyHplMapToHpm(editor.RootElement(), &main, mutableTracks, loaded, &stats));
  EXPECT_EQ(0, stats.mlUpdated);
  EXPECT_EQ(0, stats.mlDeleted);
  EXPECT_EQ(0, stats.mlAdded);
  EXPECT_FALSE(stats.mbMainChanged);
  EXPECT_TRUE(stats.msChangedTracks.empty());
  for (const std::string &t : stats.msChangedTracks) std::printf("changed track: %s\n", t.c_str());
  for (size_t i = 0; i < owned.size(); ++i) EXPECT_STR(before[i], Print(*owned[i]));
  EXPECT_STR(mainBefore, Print(main));
  std::printf("round trip %s: %zu objects\n", path, loaded.size());
}

namespace {
const char *kLightTrack = R"(<HPLMapTrack_Light>
  <Section Name="a@pc">
    <Objects>
      <DirectionalLight ID="5" Name="sun" WorldPos="0 0 0" Rotation="0 0 0" Scale="1 1 1" AngularRadius="0.01" />
      <BoxEmitterLight ID="6" Name="panel" WorldPos="1 2 3" Rotation="0 0 0" Scale="1 1 1" SourceSize="0.5 0.5 0.05" />
    </Objects>
  </Section>
</HPLMapTrack_Light>)";

struct LightRoundTrip {
  XMLDocument main, light, editor;
  std::set<std::string> loaded;

  LightRoundTrip() {
    main.Parse(kMain);
    light.Parse(kLightTrack);
    hpl::cHpmConvertOptions options;
    options.mbIncludeDetailMeshes = false;
    options.mbIncludeTerrain = false;
    std::vector<std::pair<std::string, const XMLDocument *>> tracks = {{"Light", &light}};
    hpl::ConvertHpmToHplMap(&main, tracks, editor, nullptr, &options);
    for (XMLElement *e = Entities()->FirstChildElement(); e; e = e->NextSiblingElement())
      if (e->Attribute("GUID")) loaded.insert(e->Attribute("GUID"));
  }

  XMLElement *Entities() {
    return editor.FirstChildElement("Level")->FirstChildElement("MapData")->FirstChildElement("MapContents")
        ->FirstChildElement("Entities");
  }

  bool Apply(hpl::cHpmApplyStats &stats) {
    std::vector<std::pair<std::string, XMLDocument *>> tracks = {{"Light", &light}};
    return hpl::ApplyHplMapToHpm(editor.RootElement(), &main, tracks, loaded, &stats);
  }

  XMLElement *Objects() { return light.RootElement()->FirstChildElement("Section")->FirstChildElement("Objects"); }
};
} // namespace

UTEST(HpmEditor, DirectionalAndBoxEmitterLightsRoundTrip) {
  LightRoundTrip rt;
  XMLElement *sun = rt.Entities()->FirstChildElement("DirectionalLight");
  XMLElement *panel = rt.Entities()->FirstChildElement("BoxEmitterLight");
  ASSERT_TRUE(sun != nullptr);
  ASSERT_TRUE(panel != nullptr);
  EXPECT_TRUE(sun->Attribute("GUID") != nullptr);
  EXPECT_TRUE(panel->Attribute("GUID") != nullptr);
  EXPECT_EQ(2u, rt.loaded.size());

  // Edit the box, delete the sun: the original track follows.
  panel->SetAttribute("SourceSize", "1 1 0.1");
  rt.Entities()->DeleteChild(sun);
  hpl::cHpmApplyStats stats;
  ASSERT_TRUE(rt.Apply(stats));
  EXPECT_EQ(1, stats.mlUpdated);
  EXPECT_EQ(1, stats.mlDeleted);
  EXPECT_EQ(0, stats.mlUnroutable);
  EXPECT_TRUE(rt.Objects()->FirstChildElement("DirectionalLight") == nullptr);
  XMLElement *original = rt.Objects()->FirstChildElement("BoxEmitterLight");
  ASSERT_TRUE(original != nullptr);
  EXPECT_STREQ("1 1 0.1", original->Attribute("SourceSize"));
}

UTEST(HpmEditor, NewDirectionalAndBoxEmitterLightsGoToTheLightTrack) {
  LightRoundTrip rt;
  XMLElement *sun = rt.editor.NewElement("DirectionalLight");
  sun->SetAttribute("Name", "moon");
  sun->SetAttribute("AngularRadius", "0.02");
  rt.Entities()->InsertEndChild(sun);
  XMLElement *panel = rt.editor.NewElement("BoxEmitterLight");
  panel->SetAttribute("Name", "strip");
  panel->SetAttribute("SourceSize", "2 0.1 0.1");
  rt.Entities()->InsertEndChild(panel);

  hpl::cHpmApplyStats stats;
  ASSERT_TRUE(rt.Apply(stats));
  EXPECT_EQ(2, stats.mlAdded);
  EXPECT_EQ(0, stats.mlUnroutable);
  XMLElement *sec = rt.light.RootElement()->LastChildElement("Section");
  EXPECT_STREQ(hpl::kHpmEditorSectionName, sec->Attribute("Name"));
  XMLElement *objects = sec->FirstChildElement("Objects");
  XMLElement *moon = objects->FirstChildElement("DirectionalLight");
  XMLElement *strip = objects->FirstChildElement("BoxEmitterLight");
  ASSERT_TRUE(moon != nullptr);
  ASSERT_TRUE(strip != nullptr);
  EXPECT_STREQ("0.02", moon->Attribute("AngularRadius"));
  EXPECT_STREQ("2 0.1 0.1", strip->Attribute("SourceSize"));
}

UTEST(HpmEditor, LightExcludeBoxesLiveInTheAreaTrack) {
  // Saved by the editor: a new <LightExclude> is routed to the Area track.
  XMLDocument main, area, editor;
  main.Parse(kMain);
  area.Parse(R"(<HPLMapTrack_Area ID="A" Version="1.00"><Section Name="a@pc"><Objects>
  </Objects></Section></HPLMapTrack_Area>)");
  hpl::cHpmConvertOptions options;
  options.mbIncludeDetailMeshes = false;
  options.mbIncludeTerrain = false;
  std::vector<std::pair<std::string, const XMLDocument *>> in = {{"Area", &area}};
  hpl::ConvertHpmToHplMap(&main, in, editor, nullptr, &options);
  XMLElement *entities = editor.FirstChildElement("Level")->FirstChildElement("MapData")
      ->FirstChildElement("MapContents")->FirstChildElement("Entities");
  XMLElement *box = editor.NewElement("LightExclude");
  box->SetAttribute("Name", "shade");
  box->SetAttribute("Lights", "bedlight_*");
  box->SetAttribute("ExcludeShadow", "false");
  box->SetAttribute("ExcludeBounce", "true");
  entities->InsertEndChild(box);

  std::set<std::string> loaded;
  std::vector<std::pair<std::string, XMLDocument *>> out = {{"Area", &area}};
  hpl::cHpmApplyStats stats;
  ASSERT_TRUE(hpl::ApplyHplMapToHpm(editor.RootElement(), &main, out, loaded, &stats));
  EXPECT_EQ(1, stats.mlAdded);
  EXPECT_EQ(0, stats.mlUnroutable);
  XMLElement *saved = area.RootElement()->LastChildElement("Section")->FirstChildElement("Objects")
      ->FirstChildElement("LightExclude");
  ASSERT_TRUE(saved != nullptr);
  EXPECT_STREQ("bedlight_*", saved->Attribute("Lights"));

  // Loaded again: it comes back as an entity the world loader sees.
  XMLDocument again;
  in = {{"Area", &area}};
  hpl::ConvertHpmToHplMap(&main, in, again, nullptr, &options);
  XMLElement *loadedBox = again.FirstChildElement("Level")->FirstChildElement("MapData")
      ->FirstChildElement("MapContents")->FirstChildElement("Entities")->FirstChildElement("LightExclude");
  ASSERT_TRUE(loadedBox != nullptr);
  EXPECT_STREQ("true", loadedBox->Attribute("ExcludeBounce"));
  EXPECT_TRUE(loadedBox->Attribute("GUID") != nullptr);
}

UTEST_MAIN()
