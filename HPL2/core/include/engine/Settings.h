#ifndef HPL_SETTINGS_H
#define HPL_SETTINGS_H

#include "graphics/GraphicsQuality.h"
#include "graphics/GraphicsTypes.h"
#include "graphics/TemporalUpscalerTypes.h"
#include "math/MathTypes.h"
#include "system/Event.h"

#include <cstdint>

namespace hpl {

// One bit per setting: what a publish changed, or what a subscriber refused.
enum eSetting : uint64_t {
  eSetting_DisplaySize = 1ull << 0,
  eSetting_DisplayIndex = 1ull << 1,
  eSetting_Fullscreen = 1ull << 2,
  eSetting_VSync = 1ull << 3,
  eSetting_AdaptiveVSync = 1ull << 4,
  eSetting_Gamma = 1ull << 5,

  eSetting_TracedShadows = 1ull << 16,
  eSetting_GlobalIllumination = 1ull << 17,
  eSetting_AmbientOcclusion = 1ull << 18,
  eSetting_AmbientOcclusionStrength = 1ull << 19,
  eSetting_WaterReflections = 1ull << 20,
  eSetting_Upscaler = 1ull << 21,
  eSetting_RenderScale = 1ull << 22,
  eSetting_RendererBackend = 1ull << 23,
  eSetting_TextureQuality = 1ull << 24,
  eSetting_TextureFilter = 1ull << 25,
  eSetting_TextureAnisotropy = 1ull << 26,

  eSetting_SoundDevice = 1ull << 40,
  eSetting_SoundChannels = 1ull << 41,
  eSetting_SoundStreaming = 1ull << 42,
  eSetting_Hrtf = 1ull << 43,
  eSetting_Volume = 1ull << 44,
};
using tSettingMask = uint64_t;

// The values alone, copyable. Defaults are what an application without a
// config gets.
struct cSettingsValues {
  struct cDisplay {
    cVector2l size = cVector2l(800, 600); // applied by cWindow
    int index = 0;                        // read at startup
    bool fullscreen = false;              // applied by cWindow
    bool vsync = false;
    bool adaptiveVsync = false;
    float gamma = 1.0f; // 1 = no change
  } display;

  struct cGraphicsSettings {
    cGraphicsQuality quality;
    int ambientOcclusionStrength = 1; // 0 low .. 2 high
    TemporalUpscalerSettings upscaler; // what was asked for; viewports fall back
    // Fraction of the display size to render at. An upscaler that runs picks
    // the extent itself and this is ignored.
    float renderScale = 1.0f;
    eRendererBackend backend = eRendererBackend_Standard; // applied by cGraphics
    int textureQuality = 0; // mips to drop, read when a texture loads
    eTextureFilter textureFilter = eTextureFilter_Bilinear; // applied by cMaterialManager
    float textureAnisotropy = 1.0f;
  } graphics;

  struct cSoundSettings { // all but volume are read at startup
    int device = -1;
    int maxChannels = 32;
    int streamBuffers = 4;
    int streamBufferSize = 262144;
    bool hrtf = false;
    float volume = 1.0f; // applied by cSound
  } sound;
};

// What a subscriber of cSettings::OnChanged is handed.
class cSettingsChange {
public:
  explicit cSettingsChange(tSettingMask alChanged) : mlChanged(alChanged) {}

  bool Has(tSettingMask alSettings) const { return (mlChanged & alSettings) != 0; }
  // The new value cannot be used here. The setting returns to its previous
  // value once every subscriber has been called, and Publish reports it.
  void Reject(tSettingMask alSettings) { mlRejected |= alSettings & mlChanged; }

  tSettingMask GetChanged() const { return mlChanged; }
  tSettingMask GetRejected() const { return mlRejected; }

private:
  tSettingMask mlChanged;
  tSettingMask mlRejected = 0;
};

// The user's current settings. One instance, reached from anywhere through
// Interface<cSettings>::Get(). Main thread only.
//
// Most systems just read the value where they need it. The few that must do
// something when a value changes (resize the window, switch renderer) connect
// to OnChanged. So: write the values, then call Publish().
//
// A system that finds out later that a value does not work writes back the one
// in effect and publishes that.
//
// The game's config handler owns and fills the instance before the engine is
// created. An application that registers none (the editors) gets cEngine's.
//
// Only what the user chose belongs here. What a single view needs (reflections
// without AO, an editor viewport without upscaling) stays in cRenderSettings.
struct cSettings : cSettingsValues {
  struct cResult {
    tSettingMask applied = 0;
    tSettingMask rejected = 0; // back at their previous values
  };

  Event<cSettingsChange &> &OnChanged() { return mOnChanged; }

  // Compares with the last publish and tells the subscribers what differs.
  // Not to be called from a subscriber: use cSettingsChange::Reject there.
  cResult Publish() {
    HPL_Assert(!mbPublishing, "cSettings::Publish called from a subscriber");
    if (mbPublishing)
      return {};

    cSettingsValues &current = *this;
    const cSettingsValues previous = mPublished;
    tSettingMask lChanged = 0;
    ForEach(current, previous, [&](tSettingMask alBit, auto &aNow, const auto &aOld) {
      if (!(aNow == aOld))
        lChanged |= alBit;
    });
    if (lChanged == 0)
      return {};

    mbPublishing = true;
    cSettingsChange change(lChanged);
    mOnChanged.Signal(change);

    const tSettingMask lRejected = change.GetRejected();
    if (lRejected != 0) {
      ForEach(current, previous, [&](tSettingMask alBit, auto &aNow, const auto &aOld) {
        if (alBit & lRejected)
          aNow = aOld;
      });
      // Others may already have acted on the refused values. The restored ones
      // were in use before, so a second refusal is not considered.
      cSettingsChange restored(lRejected);
      mOnChanged.Signal(restored);
    }
    mPublished = current;
    mbPublishing = false;
    return {lChanged & ~lRejected, lRejected};
  }

private:
  // The one list of settings and their bits; comparing and restoring use it.
  template <typename F>
  static void ForEach(cSettingsValues &a, const cSettingsValues &b, F f) {
    f(eSetting_DisplaySize, a.display.size, b.display.size);
    f(eSetting_DisplayIndex, a.display.index, b.display.index);
    f(eSetting_Fullscreen, a.display.fullscreen, b.display.fullscreen);
    f(eSetting_VSync, a.display.vsync, b.display.vsync);
    f(eSetting_AdaptiveVSync, a.display.adaptiveVsync, b.display.adaptiveVsync);
    f(eSetting_Gamma, a.display.gamma, b.display.gamma);

    auto &ga = a.graphics;
    const auto &gb = b.graphics;
    f(eSetting_TracedShadows, ga.quality.tracedShadows, gb.quality.tracedShadows);
    f(eSetting_GlobalIllumination, ga.quality.globalIllumination, gb.quality.globalIllumination);
    f(eSetting_AmbientOcclusion, ga.quality.ambientOcclusion, gb.quality.ambientOcclusion);
    f(eSetting_AmbientOcclusionStrength, ga.ambientOcclusionStrength, gb.ambientOcclusionStrength);
    f(eSetting_WaterReflections, ga.quality.waterReflections, gb.quality.waterReflections);
    f(eSetting_Upscaler, ga.upscaler, gb.upscaler);
    f(eSetting_RenderScale, ga.renderScale, gb.renderScale);
    f(eSetting_RendererBackend, ga.backend, gb.backend);
    f(eSetting_TextureQuality, ga.textureQuality, gb.textureQuality);
    f(eSetting_TextureFilter, ga.textureFilter, gb.textureFilter);
    f(eSetting_TextureAnisotropy, ga.textureAnisotropy, gb.textureAnisotropy);

    f(eSetting_SoundDevice, a.sound.device, b.sound.device);
    f(eSetting_SoundChannels, a.sound.maxChannels, b.sound.maxChannels);
    f(eSetting_SoundStreaming, a.sound.streamBuffers, b.sound.streamBuffers);
    f(eSetting_SoundStreaming, a.sound.streamBufferSize, b.sound.streamBufferSize);
    f(eSetting_Hrtf, a.sound.hrtf, b.sound.hrtf);
    f(eSetting_Volume, a.sound.volume, b.sound.volume);
  }

  Event<cSettingsChange &> mOnChanged;
  cSettingsValues mPublished;
  bool mbPublishing = false;
};

} // namespace hpl

#endif // HPL_SETTINGS_H
