/*
 * Copyright © 2009-2020 Frictional Games
 * Copyright 2023 Michael Pollind
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef HPL_POSTEFFECT_TONEMAP_H
#define HPL_POSTEFFECT_TONEMAP_H

#include "graphics/Color.h"
#include "graphics/Image.h"
#include "graphics/PostEffect.h"
#include "graphics/PostEffectHelpers.h"
#include "graphics/RIProgram.h"
#include "graphics/Texture.h"
#include "resources/ResourceBase.h"

#include <map>
#include <random>

namespace hpl {
  class IReflection;

class cPostEffectParams_ToneMap : public iPostEffectParams {
public:
    cPostEffectParams_ToneMap()
        : iPostEffectParams("ToneMap"), mfGamma(1.0f) {}

    kPostEffectParamsClassInit(cPostEffectParams_ToneMap)

    // Gamma of this view (1.0 = identity), applied after the sRGB encode on top
    // of the user's cSettings::display.gamma. Scene brightness comes from the
    // per-map tone mapping (SetToneMapping), not from this.
    float mfGamma;
};

class cPostEffectType_ToneMap : public iPostEffectType {
    friend class cPostEffect_ToneMap;

public:
    cPostEffectType_ToneMap(cGraphics *apGraphics, cResources *apResources);
    virtual ~cPostEffectType_ToneMap();

    iPostEffect *CreatePostEffect(iPostEffectParams *apParams) override;

private:
    RIProgram m_program; // posteffect_fullscreen.vert + posteffect_tonemap.frag
    // HPL3 bloom: bright pass to quarter res, then a separable blur per level.
    RIProgram m_brightPassProgram; // posteffect_bloomhdr_brightpass.frag
    RIProgram m_blurProgram;       // posteffect_bloomhdr_blur.frag
    // 16^3 identity grading table, bound whenever no grading LUT is active.
    std::optional<cTexture> m_identityLut;
    // Film grain noise, tiling. Empty when the game data lacks it: no grain.
    SharedResourceHandle<Image> m_noiseImage;
};

class cPostEffect_ToneMap : public iPostEffect {
public:
  static void Reflect(hpl::IReflection& context);
    cPostEffect_ToneMap(cGraphics *apGraphics, cResources *apResources,
                        iPostEffectType *apType);
    ~cPostEffect_ToneMap();

    void RenderEffect(const PostEffectRenderCtx &ctx) override;

    // SOMA (HPL3) tone mapping, see ToneMapCurve.h. Exposure in stops.
    // Defaults (kDefaultToneMapKey / kDefaultToneMapWhiteCut, exposure 0)
    // stay in effect for menus, editors and maps without PostEffects.
    void SetToneMapping(float afExposure, float afKey, float afWhiteCut);
    // 16^3 colour grading LUTs ("" = none): the current one, and the one
    // being faded to with afBlend in [0,1]. Loaded once and kept while used.
    void SetColorGrading(const tString &asFile, const tString &asTargetFile = "",
                         float afBlend = 0.0f);

    ///////////////////////////////
    // HPL3 cPostEffect_ToneMapping script API (defaults from the retail
    // cPostEffectParams_ToneMapping constructor).
    struct ScriptParams {
        float mfKey = 0.5f;
        float mfGammaCorrection = 2.2f;
        float mfFilmGrainIntensity = 1.0f;
        float mfBrightPass = 0.75f;
        float mfBloomWidth = 128.0f;
        cColor mBloomTint = cColor(1.0f, 1.0f);
        float mfBloomFalloff = 0.5f;
        template <class A> void SerializeState(A &ar) {
            ar.Var("Key", mfKey);
            ar.Var("GammaCorrection", mfGammaCorrection);
            ar.Var("FilmGrain", mfFilmGrainIntensity);
            ar.Var("BrightPass", mfBrightPass);
            ar.Var("BloomWidth", mfBloomWidth);
            ar.Var("BloomTint", mBloomTint);
            ar.Var("BloomFalloff", mfBloomFalloff);
        }
    };
    const ScriptParams &GetScriptParams() const { return mScriptParams; }
    void SetScriptParams(const ScriptParams &aParams) { mScriptParams = aParams; }

    void SetBloomActive(bool abX) { mbBloomActive = abX; }
    bool GetBloomActive() const { return mbBloomActive; }
    void SetFilmGrainActive(bool abX) { mbFilmGrainActive = abX; }
    bool GetFilmGrainActive() const { return mbFilmGrainActive; }
    void SetColorGradingActive(bool abX) { mbColorGradingActive = abX; }
    bool GetColorGradingActive() const { return mbColorGradingActive; }
    // Retail's default is the plain pow(1/GammaCorrection) encode, which lifts
    // dark tones such as underwater haze. Only 05_03_space turns on the exact
    // sRGB curve (script Effect_ToneMapping_UseSRGB).
    void SetSRGBGamma(bool abX) { mbSRGB = abX; }
    bool GetSRGBGamma() const { return mbSRGB; }

    float GetExposure() const { return mfExposure; }
    float GetKey() const { return mfKey; }
    float GetWhiteCut() const { return mfWhiteCut; }

private:
    void OnSetParams() override {}
    iPostEffectParams *GetTypeSpecificParams() override { return &mParams; }

    cPostEffectType_ToneMap *mpToneMapType;
    cPostEffectParams_ToneMap mParams;
    cTexture *GetGradingTexture(const tString &asFile);
    // Renders the bloom levels from the HDR input; false if not available.
    bool RenderBloom(const PostEffectRenderCtx &ctx);
    void DestroyBloomTargets();
    void UpdateFilmGrain(float afFrameTime);
    void RandomizeGrainTransform();

    // HPL3 tone map bloom (posteffect_tonemapping_frag.hpsl UseBloom):
    // levels at 1/4, 1/8 and 1/16 of the viewport, each blurred through its
    // own scratch target. Rebuilt when the viewport size changes.
    static constexpr int kBloomLevels = 3;
    PostEffectColorTarget m_bloomBright;
    PostEffectColorTarget m_bloomLevels[kBloomLevels];
    PostEffectColorTarget m_bloomScratch[kBloomLevels];
    uint32_t m_bloomW = 0;
    uint32_t m_bloomH = 0;

    // Film grain: the noise blends from transform 0 to 1 as mfGrainT passes
    // from one integer to the next. xy: offset, zw: sign of the scale.
    float m_grainTransform[2][4] = {{1, 1, 1, 1}, {1, 1, 1, 1}};
    float mfGrainT = -1.0f; // < 0: not started
    std::minstd_rand mGrainRandom; // own stream: leaves the game's rand() alone

    float mfExposure = 0.0f;
    float mfKey;
    float mfWhiteCut;
    tString msGradingFile;
    tString msTargetGradingFile;
    float mfGradingBlend = 0.0f;
    ScriptParams mScriptParams;
    bool mbBloomActive = true;
    bool mbFilmGrainActive = true;
    bool mbColorGradingActive = true;
    bool mbSRGB = false;
    // Loaded grading tables by file; trimmed to the current and target.
    std::map<tString, SharedResourceHandle<Image>> m_gradingImages;
};

}; // namespace hpl
#endif
