#ifndef HPL_METALFX_UPSCALER_H
#define HPL_METALFX_UPSCALER_H

#include "graphics/TemporalUpscaler.h"

#include <cstdint>

namespace hpl {

class cGraphics;

// Apple MetalFX (MTLFXTemporalScaler) implementation of the engine-neutral
// temporal upscaler contract. macOS 13+ on the Metal backend only; the
// implementation lives in MetalFxUpscaler.mm and is compiled only when
// HPL2_METALFX_AVAILABLE is set. This header stays plain C++ so
// TemporalUpscaler.cpp can include it on every platform.
//
// MetalFX bakes texture formats and the input/output extents into the scaler
// object, so the scaler is created in PrepareContext from the formats the
// presentation owner is expected to bind, and recreated in RecordResolve if
// the bindings it actually receives differ. Every retired scaler is released
// through cGraphics::graphicsDefer, never mid-frame.
class cMetalFxUpscaler final : public iTemporalUpscaler {
public:
  explicit cMetalFxUpscaler(cGraphics *graphics = nullptr);
  ~cMetalFxUpscaler() override;

  cMetalFxUpscaler(const cMetalFxUpscaler &) = delete;
  cMetalFxUpscaler &operator=(const cMetalFxUpscaler &) = delete;
  cMetalFxUpscaler(cMetalFxUpscaler &&) = delete;
  cMetalFxUpscaler &operator=(cMetalFxUpscaler &&) = delete;

  bool Supports(TemporalUpscalerProvider provider,
                TemporalUpscalerQuality quality) const override;

  TemporalUpscalerExtent GetRecommendedRenderExtent(
      TemporalUpscalerExtent output,
      TemporalUpscalerQuality quality) const override;

  uint32_t GetJitterPhaseCount(TemporalUpscalerExtent render,
                               TemporalUpscalerExtent output) const override;

  bool PrepareContext(const TemporalUpscalerSettings &settings,
                      TemporalUpscalerExtent render,
                      TemporalUpscalerExtent output,
                      cGraphics::FrameContext *frame) override;

  TemporalUpscalerOutput RecordResolve(
      TemporalUpscalerExtent render, TemporalUpscalerExtent output,
      const TemporalUpscalerFrameInput &input) override;

  // Null when MetalFX can run on this graphics device; otherwise a static
  // string literal naming why not. Creates nothing.
  static const char *UnsupportedReason(cGraphics *graphics);

private:
  // The formats (MTLPixelFormat values) and extents a scaler was built for.
  struct ScalerKey {
    uint32_t colorFormat = 0;
    uint32_t depthFormat = 0;
    uint32_t motionFormat = 0;
    uint32_t outputFormat = 0;
    uint32_t reactiveFormat = 0; // 0 = no reactive mask
    TemporalUpscalerExtent render = {};
    TemporalUpscalerExtent output = {};

    bool operator==(const ScalerKey &o) const;
  };

  cGraphics *Graphics() const;
  bool CreateScaler(const ScalerKey &key);
  void RetireScaler();

  void *m_scaler = nullptr; // id<MTLFXTemporalScaler>, retained
  ScalerKey m_scalerKey = {};
  bool m_needsReset = true;

  bool m_prepared = false;
  TemporalUpscalerQuality m_preparedQuality = TemporalUpscalerQuality::NativeAA;
  TemporalUpscalerExtent m_preparedRender = {};
  TemporalUpscalerExtent m_preparedOutput = {};

  cGraphics *mpGraphics = nullptr;
};

} // namespace hpl

#endif // HPL_METALFX_UPSCALER_H
