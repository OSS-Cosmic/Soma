// Exercise the DDS loader (bcdec for block decode) on the layouts SOMA ships plus
// DX10 / CPU-decoded block formats. run_test.py writes the fixtures.
#include "graphics/Bitmap.h"
#include "graphics/Texture.h"
#include "impl/BitmapLoaderDDS.h"
#include "resources/ResourcesTypes.h"
#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

using namespace hpl;

static int failures = 0;
#define CHECK(cond)                                                            \
  do {                                                                         \
    if (!(cond)) {                                                             \
      std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
      ++failures;                                                              \
    }                                                                          \
  } while (0)

static cBitmapLoaderDDS loader;
static std::unique_ptr<cBitmap> load(const wchar_t *path, tBitmapLoadFlag flags = 0) {
  return std::unique_ptr<cBitmap>(loader.LoadBitmap(path, flags));
}

static bool bytes(cBitmap &bmp, int image, int mip, std::vector<unsigned char> expected) {
  const cBitmapData *data = bmp.GetData(image, mip);
  return data && data->mlSize == (int)expected.size() &&
         std::memcmp(data->mpData, expected.data(), expected.size()) == 0;
}

static void half_float_cube() {
  auto cube = load(L"half.dds");
  CHECK(cube && cube->GetPixelFormat() == ePixelFormat_RGBA16F &&
        cube->GetNumOfImages() == 6 && cube->GetNumOfMipMaps() == 3 &&
        cube->GetBytesPerPixel() == 8 && cube->GetWidth() == 4 && cube->GetHeight() == 4 &&
        hpl_to_ri_format(cube->GetPixelFormat()) == RI_FORMAT_RGBA16_SFLOAT &&
        to_image_supported_format(cube->GetPixelFormat()) == RI_FORMAT_RGBA16_SFLOAT);
  if (!cube) return;
  for (int face = 0; face < 6; ++face) {
    for (int mip = 0; mip < 3; ++mip) {
      const auto *data = cube->GetData(face, mip);
      const int size = 8 * (4 >> mip) * (4 >> mip);
      CHECK(data && data->mlSize == size);
      if (!data || data->mlSize != size) continue;
      const unsigned char pixel[] = {static_cast<unsigned char>(face), 0x3c,
                                     static_cast<unsigned char>(mip), 0x40, 0, 0xbc, 0, 0x3c};
      for (int i = 0; i < size; i += 8) CHECK(std::memcmp(data->mpData + i, pixel, 8) == 0);
    }
  }
}

int main() {
  half_float_cube();
  // Malformed files are rejected rather than read past their end.
  CHECK(!load(L"short.dds"));
  CHECK(!load(L"partial.dds"));
  CHECK(!load(L"rect.dds"));
  CHECK(!load(L"mips.dds"));

  auto bc = load(L"bc.dds");
  CHECK(bc && bc->GetNumOfImages() == 6 && bc->GetPixelFormat() == ePixelFormat_DXT1 &&
        bc->IsCompressed() && bytes(*bc, 5, 0, {0, 0xf8, 0, 0, 0, 0, 0, 0}));

  // ForceNoCompression decodes the pure-red DXT1 block to RGBA8.
  auto red = load(L"bc.dds", eBitmapLoadFlag_ForceNoCompression);
  CHECK(red && red->GetPixelFormat() == ePixelFormat_RGBA && !red->IsCompressed() &&
        red->GetBytesPerPixel() == 4 && red->GetData(2, 0)->mlSize == 64);
  if (red) {
    for (int i = 0; i < 64; i += 4) {
      const unsigned char *p = red->GetData(2, 0)->mpData + i;
      CHECK(p[0] == 255 && p[1] == 0 && p[2] == 0 && p[3] == 255);
    }
  }

  // Legacy uncompressed layouts, 2x2 with pixel i holding bytes {i*16+c}.
  auto a8 = load(L"a8.dds");
  CHECK(a8 && a8->GetPixelFormat() == ePixelFormat_Alpha && a8->GetBytesPerPixel() == 1 &&
        bytes(*a8, 0, 0, {0x00, 0x10, 0x20, 0x30}));
  auto l8 = load(L"l8.dds");
  CHECK(l8 && l8->GetPixelFormat() == ePixelFormat_Alpha && bytes(*l8, 0, 0, {0x00, 0x10, 0x20, 0x30}));
  auto bgra = load(L"bgra.dds");
  CHECK(bgra && bgra->GetPixelFormat() == ePixelFormat_BGRA && bgra->GetBytesPerPixel() == 4 &&
        bytes(*bgra, 0, 0, {0, 1, 2, 3, 16, 17, 18, 19, 32, 33, 34, 35, 48, 49, 50, 51}));
  auto rgba = load(L"rgba.dds");
  CHECK(rgba && rgba->GetPixelFormat() == ePixelFormat_RGBA &&
        bytes(*rgba, 0, 0, {0, 1, 2, 3, 16, 17, 18, 19, 32, 33, 34, 35, 48, 49, 50, 51}));
  auto bgrx = load(L"bgrx.dds");
  CHECK(bgrx && bgrx->GetPixelFormat() == ePixelFormat_BGRA &&
        bytes(*bgrx, 0, 0, {0, 1, 2, 255, 16, 17, 18, 255, 32, 33, 34, 255, 48, 49, 50, 255}));
  auto bgr = load(L"bgr24.dds");
  CHECK(bgr && bgr->GetPixelFormat() == ePixelFormat_BGR && bgr->GetBytesPerPixel() == 3 &&
        bytes(*bgr, 0, 0, {0, 1, 2, 16, 17, 18, 32, 33, 34, 48, 49, 50}));
  auto rgb = load(L"rgb24.dds");
  CHECK(rgb && rgb->GetPixelFormat() == ePixelFormat_RGB);

  // BC5 under both FourCCs stays compressed.
  for (const wchar_t *name : {L"bc5u.dds", L"ati2.dds"}) {
    auto bc5 = load(name);
    CHECK(bc5 && bc5->GetPixelFormat() == ePixelFormat_BC5 && bc5->IsCompressed() &&
          bc5->GetWidth() == 8 && bc5->GetNumOfMipMaps() == 1 && bc5->GetData(0, 0)->mlSize == 64);
  }

  // Volume: each mip holds its own (halved) number of slices.
  auto vol = load(L"volume.dds");
  CHECK(vol && vol->GetPixelFormat() == ePixelFormat_BGRA && vol->GetDepth() == 4 &&
        vol->GetNumOfImages() == 1 && vol->GetNumOfMipMaps() == 3);
  if (vol) {
    CHECK(vol->GetData(0, 0)->mlSize == 4 * 4 * 4 * 4);
    CHECK(vol->GetData(0, 1)->mlSize == 2 * 2 * 2 * 4);
    CHECK(vol->GetData(0, 2)->mlSize == 4);
    CHECK(vol->GetData(0, 2)->mpData[0] == 2); // mip index byte from the fixture
  }

  // DX10 BC7 has no engine pixel format, so it is decoded on load.
  auto bc7 = load(L"bc7.dds");
  CHECK(bc7 && bc7->GetPixelFormat() == ePixelFormat_RGBA && !bc7->IsCompressed() &&
        bc7->GetData(0, 0)->mlSize == 64);
  if (bc7) {
    const unsigned char *p = bc7->GetData(0, 0)->mpData;
    CHECK(p[0] == 254 && p[1] == 0 && p[2] == 0 && p[3] == 254);
  }

  auto dxt3 = load(L"dxt3.dds");
  CHECK(dxt3 && dxt3->GetPixelFormat() == ePixelFormat_DXT3 && dxt3->GetData(0, 0)->mlSize == 16);

  auto dx10bgra = load(L"dx10_bgra.dds");
  CHECK(dx10bgra && dx10bgra->GetPixelFormat() == ePixelFormat_BGRA &&
        bytes(*dx10bgra, 0, 0, {0, 1, 2, 3, 16, 17, 18, 19, 32, 33, 34, 35, 48, 49, 50, 51}));

  // DX10 cube flagged only through miscFlag (caps2 left empty).
  auto dx10cube = load(L"dx10_cube.dds");
  CHECK(dx10cube && dx10cube->GetNumOfImages() == 6 && dx10cube->GetPixelFormat() == ePixelFormat_DXT1 &&
        bytes(*dx10cube, 5, 0, {0, 0xf8, 0, 0, 0, 0, 0, 0}));

  CHECK(!load(L"unknown_fourcc.dds"));
  CHECK(!load(L"unknown_dxgi.dds"));

  if (failures) {
    std::printf("%d DDS check(s) failed\n", failures);
    return 1;
  }
  std::puts("DDS loading passed");
}
