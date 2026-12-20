// Round-trip png/tga/bmp/jpg through stb_image_write and cBitmapLoaderStb,
// including SaveBitmap's BGR(A) swizzle. run_test.py runs it in a temp dir.
#include "graphics/Bitmap.h"
#include "impl/BitmapLoaderStb.h"
#include "impl/ImageCodecs.h"
#include <cstdio>
#include <cstdlib>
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

static const int kW = 8, kH = 4;

static std::vector<unsigned char> pattern(int channels) {
  std::vector<unsigned char> out(kW * kH * channels);
  for (int y = 0; y < kH; ++y)
    for (int x = 0; x < kW; ++x)
      for (int c = 0; c < channels; ++c)
        out[(y * kW + x) * channels + c] = (unsigned char)(x * 30 + y * 60 + c * 7);
  return out;
}

static bool write(const char *path, eImageFileType type, const std::vector<unsigned char> &pixels, int channels) {
  std::vector<unsigned char> encoded;
  if (!EncodeImage(type, pixels.data(), kW, kH, channels, encoded)) return false;
  FILE *f = std::fopen(path, "wb");
  if (!f) return false;
  const bool ok = std::fwrite(encoded.data(), 1, encoded.size(), f) == encoded.size();
  std::fclose(f);
  return ok;
}

static void check_pixels(cBitmap &bmp, const std::vector<unsigned char> &expected, int tolerance) {
  const cBitmapData *data = bmp.GetData(0, 0);
  CHECK(data && data->mlSize == (int)expected.size());
  if (!data || data->mlSize != (int)expected.size()) return;
  int worst = 0;
  for (size_t i = 0; i < expected.size(); ++i)
    worst = std::max(worst, std::abs((int)data->mpData[i] - (int)expected[i]));
  CHECK(worst <= tolerance);
}

int main() {
  cBitmapLoaderStb loader;
  struct Case { const char *file; const wchar_t *wfile; eImageFileType type; int channels; ePixelFormat format; int tolerance; };
  const Case cases[] = {
      {"rgba.png", L"rgba.png", eImageFileType_Png, 4, ePixelFormat_RGBA, 0},
      {"rgb.png", L"rgb.png", eImageFileType_Png, 3, ePixelFormat_RGB, 0},
      {"grey.png", L"grey.png", eImageFileType_Png, 1, ePixelFormat_Alpha, 0},
      {"ga.png", L"ga.png", eImageFileType_Png, 2, ePixelFormat_LuminanceAlpha, 0},
      {"rgba.tga", L"rgba.tga", eImageFileType_Tga, 4, ePixelFormat_RGBA, 0},
      {"rgb.tga", L"rgb.tga", eImageFileType_Tga, 3, ePixelFormat_RGB, 0},
      {"rgb.bmp", L"rgb.bmp", eImageFileType_Bmp, 3, ePixelFormat_RGB, 0},
      {"rgb.jpg", L"rgb.jpg", eImageFileType_Jpg, 3, ePixelFormat_RGB, 24},
  };
  for (const Case &c : cases) {
    const auto pixels = pattern(c.channels);
    CHECK(write(c.file, c.type, pixels, c.channels));
    std::unique_ptr<cBitmap> bmp(loader.LoadBitmap(c.wfile, 0));
    CHECK(bmp && bmp->GetWidth() == kW && bmp->GetHeight() == kH && bmp->GetDepth() == 1 &&
          bmp->GetPixelFormat() == c.format && bmp->GetBytesPerPixel() == c.channels && !bmp->IsCompressed());
    if (bmp) check_pixels(*bmp, pixels, c.tolerance);
    else std::printf("  while loading %s\n", c.file);
  }

  // SaveBitmap writes BGRA as RGBA so the file reloads with swapped channels.
  cBitmap bgra;
  bgra.SetSize(cVector3l(kW, kH, 1));
  bgra.SetPixelFormat(ePixelFormat_BGRA);
  bgra.SetBytesPerPixel(4);
  const auto source = pattern(4);
  bgra.GetData(0, 0)->SetData(source.data(), (int)source.size());
  CHECK(loader.SaveBitmap(&bgra, L"saved.png", 0));
  std::unique_ptr<cBitmap> saved(loader.LoadBitmap(L"saved.png", 0));
  CHECK(saved && saved->GetPixelFormat() == ePixelFormat_RGBA);
  if (saved) {
    auto swapped = source;
    for (size_t i = 0; i < swapped.size(); i += 4) std::swap(swapped[i], swapped[i + 2]);
    check_pixels(*saved, swapped, 0);
  }
  CHECK(!loader.SaveBitmap(&bgra, L"saved.tif", 0));
  CHECK(!loader.LoadBitmap(L"missing.png", 0));

  if (failures) {
    std::printf("%d stb check(s) failed\n", failures);
    return 1;
  }
  std::puts("stb image loading passed");
}
