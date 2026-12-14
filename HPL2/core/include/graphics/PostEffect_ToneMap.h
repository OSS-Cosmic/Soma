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

#include "graphics/Image.h"
#include "graphics/PostEffect.h"
#include "graphics/PostEffectHelpers.h"
#include "graphics/RIProgram.h"
#include "graphics/Texture.h"
#include "resources/ResourceBase.h"

#include <map>

namespace hpl {

class cPostEffectParams_ToneMap : public iPostEffectParams {
public:
    cPostEffectParams_ToneMap()
        : iPostEffectParams("ToneMap"), mfGamma(1.0f) {}

    kPostEffectParamsClassInit(cPostEffectParams_ToneMap)

    // User display-gamma (1.0 = identity), applied after the sRGB encode;
    // authored game-side in cLuxConfigHandler. Scene brightness comes from the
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
    // 16^3 identity grading table, bound whenever no grading LUT is active.
    std::optional<cTexture> m_identityLut;
};

class cPostEffect_ToneMap : public iPostEffect {
public:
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

private:
    void OnSetParams() override {}
    iPostEffectParams *GetTypeSpecificParams() override { return &mParams; }

    cPostEffectType_ToneMap *mpToneMapType;
    cPostEffectParams_ToneMap mParams;
    cTexture *GetGradingTexture(const tString &asFile);

    float mfExposure = 0.0f;
    float mfKey;
    float mfWhiteCut;
    tString msGradingFile;
    tString msTargetGradingFile;
    float mfGradingBlend = 0.0f;
    // Loaded grading tables by file; trimmed to the current and target.
    std::map<tString, SharedResourceHandle<Image>> m_gradingImages;
};

}; // namespace hpl
#endif
