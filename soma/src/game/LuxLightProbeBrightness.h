// SPDX-License-Identifier: GPL-3.0
#ifndef LUX_LIGHT_PROBE_BRIGHTNESS_H
#define LUX_LIGHT_PROBE_BRIGHTNESS_H

#include <algorithm>
#include <cmath>

#include "Constants.h" // kLightProbeBaseGammaBias, kLightProbeGammaBias

// The player's brightness from the asynchronous physical probes. Keep the
// environment separate so the lantern bonus never feeds back.
//
// The physical probe level goes through the display-gamma lift the ray-traced
// tonemap used to apply on screen (kLightProbeBaseGammaBias), so the darkness thresholds
// stay as tuned, plus kLightProbeGammaBias to make darkness a little more
// forgiving. The player's own gamma slider is deliberately
// excluded: a display preference must not change gameplay.
class cLuxLightProbeBrightness {
public:
    void Reset() { mfLuminance = 0.0f; mfEnvironment = 1.0f; mbLantern = false; }

    void Update(const float (*samples)[3], int count, float gain) {
        if (!samples || count <= 0) return;
        if (!std::isfinite(gain) || gain <= 0.0f) gain = 1.0f;
        double brightest = 0.0;
        for (int i = 0; i < count; ++i) {
            const double luminance = 0.2126 * Component(samples[i][0])
                                   + 0.7152 * Component(samples[i][1])
                                   + 0.0722 * Component(samples[i][2]);
            brightest = std::max(brightest, luminance);
        }
        mfLuminance = static_cast<float>(brightest);
        const double level = std::min(brightest * gain, 1.0);
        mfEnvironment = static_cast<float>(
            std::pow(level, 1.0 / (1.0 + hpl::kLightProbeBaseGammaBias +
                                  hpl::kLightProbeGammaBias)));
    }

    void SetLantern(bool active) { mbLantern = active; }
    float GetLevel() const { return mfEnvironment + (mbLantern ? 1.0f : 0.0f); }
    float GetLuminance() const { return mfLuminance; }

private:
    static double Component(float value) {
        return std::isfinite(value) && value > 0.0f ? value : 0.0;
    }
    float mfLuminance = 0.0f;
    float mfEnvironment = 1.0f;
    bool mbLantern = false;
};

// Physical probe irradiance as the base game's light level, for the callers
// whose thresholds were authored against it (photocells, enemy glow, scripts):
// display-space and max-channel, capped at one. The same re-encode the
// translucent shader applies to its probe (Standard.translucent.3d.slang).
inline float LuxLightLevelFromIrradiance(float r, float g, float b) {
    float peak = 0.0f;
    for (float c : {r, g, b})
        if (std::isfinite(c) && c > peak) peak = c;
    if (peak >= 1.0f) return 1.0f;
    return peak <= 0.0031308f ? peak * 12.92f
                              : 1.055f * std::pow(peak, 1.0f / 2.4f) - 0.055f;
}

#endif
