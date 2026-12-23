// Apple MetalFX temporal upscaler (macOS, Metal backend).
//
// Objective-C++ against <MetalFX/MetalFX.h> directly rather than through
// metal-c: the MetalFX surface is small, and metal-c handles are plain
// { void *obj } wrappers around the same objects, so `.obj` casts to the id
// types used here. Compiled with manual retain/release like the rest of the
// engine's Objective-C (PlatformMacOSX.mm).

#if __has_feature(objc_arc)
#error "MetalFxUpscaler.mm uses manual retain/release; build it without -fobjc-arc"
#endif

#include "graphics/MetalFxUpscaler.h"

#include "engine/Interface.h"
#include "graphics/Graphics.h"
#include "graphics/RIDevice.h"
#include "system/LowLevelSystem.h"

#include <cmath>
#include <functional>
#include <limits>

#if defined(HPL2_METALFX_AVAILABLE) && HPL2_METALFX_AVAILABLE && (DEVICE_IMPL_MTL)
#define HPL_METALFX_ENABLED 1
#include "graphics/RICommand.h"
#include "graphics/RIMTL.h"
#include "graphics/RITexture.h"
#include "graphics/RITextureView.h"

#import <Metal/Metal.h>
#import <MetalFX/MetalFX.h>
#else
#define HPL_METALFX_ENABLED 0
#endif

namespace hpl {
namespace {

constexpr const char *kNotCompiled = "MetalFX support is not compiled in";

bool SameExtent(TemporalUpscalerExtent a, TemporalUpscalerExtent b) {
  return a.width == b.width && a.height == b.height;
}

bool IsNonZeroExtent(TemporalUpscalerExtent e) {
  return e.width != 0 && e.height != 0;
}

// Upscale ratios per quality, matching FSR 3.1's table so switching provider
// keeps the same render cost.
bool QualityRatio(TemporalUpscalerQuality quality, float *out) {
  switch (quality) {
  case TemporalUpscalerQuality::NativeAA:
    *out = 1.0f;
    return true;
  case TemporalUpscalerQuality::Quality:
    *out = 1.5f;
    return true;
  case TemporalUpscalerQuality::Balanced:
    *out = 1.7f;
    return true;
  case TemporalUpscalerQuality::Performance:
    *out = 2.0f;
    return true;
  case TemporalUpscalerQuality::UltraPerformance:
    *out = 3.0f;
    return true;
  }
  return false;
}

#if HPL_METALFX_ENABLED

id<MTLDevice> MetalDevice(cGraphics *graphics) {
  if (!graphics || !RIIsTargetSelected(RI_DEVICE_API_MTL))
    return nil;
  return (id<MTLDevice>)graphics->device.mtl.device.obj;
}

// The device's supported upscale range. macOS 13 has no query; Apple
// documents 1x-2x there.
void ScaleRange(id<MTLDevice> device, float *outMin, float *outMax) {
  *outMin = 1.0f;
  *outMax = 2.0f;
  if (@available(macOS 14.0, *)) {
    *outMin = [MTLFXTemporalScalerDescriptor supportedInputContentMinScaleForDevice:device];
    *outMax = [MTLFXTemporalScalerDescriptor supportedInputContentMaxScaleForDevice:device];
  }
}

// The MTLTexture a binding names: the view when there is one (it carries the
// bound subresource and format), else the backing texture.
id<MTLTexture> BindingTexture(const TemporalUpscalerTextureBinding &binding) {
  if (binding.view && binding.view->mtl.texture.obj)
    return (id<MTLTexture>)binding.view->mtl.texture.obj;
  if (binding.texture && binding.texture->mtl.texture.obj)
    return (id<MTLTexture>)binding.texture->mtl.texture.obj;
  return nil;
}

bool HasUsage(id<MTLTexture> texture, MTLTextureUsage required) {
  return ([texture usage] & required) == required;
}

bool ReactiveMaskSupported() {
  if (@available(macOS 14.4, *))
    return true;
  return false;
}

#endif // HPL_METALFX_ENABLED

} // namespace

bool cMetalFxUpscaler::ScalerKey::operator==(const ScalerKey &o) const {
  return colorFormat == o.colorFormat && depthFormat == o.depthFormat &&
         motionFormat == o.motionFormat && outputFormat == o.outputFormat &&
         reactiveFormat == o.reactiveFormat && SameExtent(render, o.render) &&
         SameExtent(output, o.output);
}

cMetalFxUpscaler::cMetalFxUpscaler(cGraphics *graphics) : mpGraphics(graphics) {}

cMetalFxUpscaler::~cMetalFxUpscaler() { RetireScaler(); }

cGraphics *cMetalFxUpscaler::Graphics() const {
  return mpGraphics ? mpGraphics : Interface<cGraphics>::Get();
}

const char *cMetalFxUpscaler::UnsupportedReason(cGraphics *graphics) {
#if HPL_METALFX_ENABLED
  if (@available(macOS 13.0, *)) {
  } else {
    return "MetalFX requires macOS 13 or newer";
  }
  if (!graphics)
    return "MetalFX graphics device is unavailable";
  if (!RIIsTargetSelected(RI_DEVICE_API_MTL))
    return "MetalFX requires the Metal renderer";
  id<MTLDevice> device = MetalDevice(graphics);
  if (!device)
    return "Metal device is unavailable";
  if (![MTLFXTemporalScalerDescriptor supportsDevice:device])
    return "MetalFX temporal scaling is not supported on this GPU";
  return nullptr;
#else
  (void)graphics;
  return kNotCompiled;
#endif
}

bool cMetalFxUpscaler::Supports(TemporalUpscalerProvider provider,
                                TemporalUpscalerQuality quality) const {
  if (provider != TemporalUpscalerProvider::MetalFX)
    return false;
#if HPL_METALFX_ENABLED
  float ratio = 1.0f;
  if (!QualityRatio(quality, &ratio))
    return false;
  cGraphics *graphics = Graphics();
  if (UnsupportedReason(graphics))
    return false;
  float minScale = 1.0f, maxScale = 1.0f;
  ScaleRange(MetalDevice(graphics), &minScale, &maxScale);
  constexpr float kEpsilon = 1.0e-3f;
  return ratio >= minScale - kEpsilon && ratio <= maxScale + kEpsilon;
#else
  (void)quality;
  return false;
#endif
}

TemporalUpscalerExtent
cMetalFxUpscaler::GetRecommendedRenderExtent(TemporalUpscalerExtent output,
                                             TemporalUpscalerQuality quality) const {
  if (!IsNonZeroExtent(output))
    return {};
  float ratio = 1.0f;
  if (!QualityRatio(quality, &ratio) || ratio <= 1.0f)
    return output;
  TemporalUpscalerExtent render;
  render.width = static_cast<uint32_t>(static_cast<float>(output.width) / ratio);
  render.height = static_cast<uint32_t>(static_cast<float>(output.height) / ratio);
  if (render.width == 0)
    render.width = 1;
  if (render.height == 0)
    render.height = 1;
  return render;
}

uint32_t cMetalFxUpscaler::GetJitterPhaseCount(TemporalUpscalerExtent render,
                                               TemporalUpscalerExtent output) const {
  if (!IsNonZeroExtent(render) || !IsNonZeroExtent(output))
    return 8;
  // Same rule as FSR/XeSS: eight Halton samples scaled by the square of the
  // upscale factor, never fewer than eight.
  const double upscale =
      static_cast<double>(output.width) / static_cast<double>(render.width);
  const double requested = std::ceil(8.0 * upscale * upscale);
  if (requested <= 8.0)
    return 8;
  if (requested >= static_cast<double>(std::numeric_limits<uint32_t>::max()))
    return std::numeric_limits<uint32_t>::max();
  return static_cast<uint32_t>(requested);
}

bool cMetalFxUpscaler::PrepareContext(const TemporalUpscalerSettings &settings,
                                      TemporalUpscalerExtent render,
                                      TemporalUpscalerExtent output,
                                      cGraphics::FrameContext *frame) {
  if (!frame) {
    HPL_Info("Graphics", "MetalFX: PrepareContext failed: frame context is null");
    return false;
  }
  if (!IsNonZeroExtent(render) || !IsNonZeroExtent(output)) {
    HPL_Info("Graphics", "MetalFX: PrepareContext failed: render/output extent is zero");
    return false;
  }
#if HPL_METALFX_ENABLED
  if (!Supports(settings.provider, settings.quality)) {
    const char *reason = UnsupportedReason(Graphics());
    HPL_Info("Graphics", "MetalFX: PrepareContext failed: %s",
             reason ? reason : "quality level is outside the device's scale range");
    RetireScaler();
    m_prepared = false;
    return false;
  }

  if (m_prepared && m_scaler && SameExtent(m_preparedRender, render) &&
      SameExtent(m_preparedOutput, output) && m_preparedQuality == settings.quality)
    return true;

  // Build the scaler now from the formats the presentation owner binds, so an
  // unsupported configuration fails here (where the caller can fall back to
  // native) rather than on the first resolve. RecordResolve rebuilds it if
  // the real bindings differ.
  ScalerKey key;
  key.colorFormat = RIFormatToMTL(cGraphics::PogoColorFormat);
  key.depthFormat = RIFormatToMTL(cGraphics::DepthFormat);
  key.motionFormat = RIFormatToMTL(cGraphics::VelocityFormat);
  key.outputFormat = RIFormatToMTL(cGraphics::PogoColorFormat);
  key.reactiveFormat = ReactiveMaskSupported() ? (uint32_t)MTLPixelFormatR8Unorm : 0u;
  key.render = render;
  key.output = output;
  if (!CreateScaler(key)) {
    m_prepared = false;
    return false;
  }

  m_prepared = true;
  m_preparedRender = render;
  m_preparedOutput = output;
  m_preparedQuality = settings.quality;
  return true;
#else
  (void)settings;
  HPL_Info("Graphics", "MetalFX: PrepareContext failed: %s", kNotCompiled);
  return false;
#endif
}

TemporalUpscalerOutput
cMetalFxUpscaler::RecordResolve(TemporalUpscalerExtent render,
                                TemporalUpscalerExtent output,
                                const TemporalUpscalerFrameInput &input) {
  TemporalUpscalerOutput failure = {};
#if HPL_METALFX_ENABLED
  const auto fail = [&](const char *why) {
    HPL_Info("Graphics", "MetalFX: RecordResolve failed: %s", why);
    return failure;
  };

  if (!m_prepared || !SameExtent(render, m_preparedRender) ||
      !SameExtent(output, m_preparedOutput))
    return fail("PrepareContext has not succeeded for this extent pair");
  if (!input.cmd)
    return fail("command buffer is null");
  if (!input.color.IsValid() || !input.depth.IsValid() ||
      !input.motionVectors.IsValid() || !input.output.IsValid())
    return fail("a required binding is invalid");
  if (!SameExtent(input.color.extent, render) || !SameExtent(input.depth.extent, render) ||
      !SameExtent(input.motionVectors.extent, render) ||
      !SameExtent(input.output.extent, output))
    return fail("binding extents do not match the prepared extents");
  if (input.jitterPixels[0] < -0.5f || input.jitterPixels[0] > 0.5f ||
      input.jitterPixels[1] < -0.5f || input.jitterPixels[1] > 0.5f)
    return fail("jitter is outside the contract's [-0.5, 0.5] range");
  if (!std::isfinite(input.preExposure) || input.preExposure <= 0.0f)
    return fail("pre-exposure is not a positive finite value");

  RICmd &cmd = *input.cmd;
  if (!mtlc_render_command_encoder_is_nil(cmd.mtl.render))
    return fail("called inside a rendering scope");

  id<MTLTexture> color = BindingTexture(input.color);
  id<MTLTexture> depth = BindingTexture(input.depth);
  id<MTLTexture> motion = BindingTexture(input.motionVectors);
  id<MTLTexture> outTex = BindingTexture(input.output);
  if (!color || !depth || !motion || !outTex)
    return fail("a required binding has no Metal texture");

  id<MTLTexture> reactive = nil;
  if (ReactiveMaskSupported() && input.reactiveMaskJittered.IsValid() &&
      SameExtent(input.reactiveMaskJittered.extent, render))
    reactive = BindingTexture(input.reactiveMaskJittered);

  ScalerKey key;
  key.colorFormat = (uint32_t)[color pixelFormat];
  key.depthFormat = (uint32_t)[depth pixelFormat];
  key.motionFormat = (uint32_t)[motion pixelFormat];
  key.outputFormat = (uint32_t)[outTex pixelFormat];
  key.reactiveFormat = reactive ? (uint32_t)[reactive pixelFormat] : 0u;
  key.render = render;
  key.output = output;
  if (!m_scaler || !(key == m_scalerKey)) {
    if (!CreateScaler(key))
      return fail("could not create a scaler for the bound formats");
  }

  id<MTLFXTemporalScaler> scaler = (id<MTLFXTemporalScaler>)m_scaler;
  if (!HasUsage(color, [scaler colorTextureUsage]) ||
      !HasUsage(depth, [scaler depthTextureUsage]) ||
      !HasUsage(motion, [scaler motionTextureUsage]) ||
      !HasUsage(outTex, [scaler outputTextureUsage]) ||
      (reactive && !HasUsage(reactive, [scaler reactiveTextureUsage])))
    return fail("a binding lacks the texture usage MetalFX requires");

  // MetalFX encodes its own passes into the command buffer, so no RI encoder
  // may be open around it.
  RIMTL_CloseTransientEncoder(cmd);

  @autoreleasepool {
    scaler.colorTexture = color;
    scaler.depthTexture = depth;
    scaler.motionTexture = motion;
    scaler.outputTexture = outTex;
    scaler.reactiveMaskTexture = reactive;
    scaler.inputContentWidth = render.width;
    scaler.inputContentHeight = render.height;

    // Same conversions as FsrBuildDispatchParams: jitter is negated into the
    // SDK's projection-offset convention, and current-minus-previous UV
    // motion becomes previous-minus-current render pixels.
    scaler.jitterOffsetX = -input.jitterPixels[0];
    scaler.jitterOffsetY = -input.jitterPixels[1];
    scaler.motionVectorScaleX = -static_cast<float>(render.width);
    scaler.motionVectorScaleY = -static_cast<float>(render.height);
    // The engine's depth is finite and non-reversed (see FsrUpscaler.cpp).
    scaler.depthReversed = NO;
    scaler.preExposure = input.preExposure;
    scaler.reset = (input.resetHistory || m_needsReset) ? YES : NO;

    [scaler encodeToCommandBuffer:(id<MTLCommandBuffer>)cmd.mtl.cmdBuffer.obj];

    // The bindings are borrowed; do not keep them alive past this frame.
    scaler.colorTexture = nil;
    scaler.depthTexture = nil;
    scaler.motionTexture = nil;
    scaler.outputTexture = nil;
    scaler.reactiveMaskTexture = nil;
  }
  m_needsReset = false;

  // Metal's automatic hazard tracking orders this against surrounding work,
  // so the declared entry/exit states need no explicit transitions.
  TemporalUpscalerOutput result = {};
  result.success = true;
  result.result = input.output;
  result.resultState = input.output.exitState;
  result.resultStage = input.output.exitStage;
  return result;
#else
  (void)render;
  (void)output;
  (void)input;
  HPL_Info("Graphics", "MetalFX: RecordResolve failed: %s", kNotCompiled);
  return failure;
#endif
}

bool cMetalFxUpscaler::CreateScaler(const ScalerKey &key) {
#if HPL_METALFX_ENABLED
  RetireScaler();
  id<MTLDevice> device = MetalDevice(Graphics());
  if (!device) {
    HPL_Info("Graphics", "MetalFX: scaler creation failed: Metal device is unavailable");
    return false;
  }

  id<MTLFXTemporalScaler> scaler = nil;
  @autoreleasepool {
    MTLFXTemporalScalerDescriptor *desc = [[MTLFXTemporalScalerDescriptor alloc] init];
    desc.colorTextureFormat = (MTLPixelFormat)key.colorFormat;
    desc.depthTextureFormat = (MTLPixelFormat)key.depthFormat;
    desc.motionTextureFormat = (MTLPixelFormat)key.motionFormat;
    desc.outputTextureFormat = (MTLPixelFormat)key.outputFormat;
    desc.inputWidth = key.render.width;
    desc.inputHeight = key.render.height;
    desc.outputWidth = key.output.width;
    desc.outputHeight = key.output.height;
    desc.autoExposureEnabled = NO; // the engine supplies preExposure
    desc.inputContentPropertiesEnabled = NO;
    if (key.reactiveFormat != 0) {
      if (@available(macOS 14.4, *)) {
        desc.reactiveMaskTextureEnabled = YES;
        desc.reactiveMaskTextureFormat = (MTLPixelFormat)key.reactiveFormat;
      }
    }
    scaler = [desc newTemporalScalerWithDevice:device]; // +1
    [desc release];
  }
  if (!scaler) {
    HPL_Info("Graphics",
             "MetalFX: newTemporalScalerWithDevice failed (color %u, depth %u, motion %u, "
             "output %u, reactive %u, %ux%u -> %ux%u)",
             key.colorFormat, key.depthFormat, key.motionFormat, key.outputFormat,
             key.reactiveFormat, key.render.width, key.render.height, key.output.width,
             key.output.height);
    return false;
  }

  m_scaler = scaler;
  m_scalerKey = key;
  m_needsReset = true;
  return true;
#else
  (void)key;
  return false;
#endif
}

void cMetalFxUpscaler::RetireScaler() {
  void *scaler = m_scaler;
  if (!scaler)
    return;
  m_scaler = nullptr;
  m_scalerKey = {};
  m_needsReset = true;
#if HPL_METALFX_ENABLED
  // A command buffer still in flight may reference the scaler's internal
  // resources; release it only once the graphics timeline has passed them.
  cGraphics *graphics = Graphics();
  if (graphics) {
    graphics->graphicsDefer.push(
        std::function<void()>([scaler]() { [(id)scaler release]; }));
  } else {
    [(id)scaler release];
  }
#endif
}

} // namespace hpl
