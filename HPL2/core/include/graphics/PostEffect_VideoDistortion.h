/*
 * This file is part of the SOMA Redux port of HPL2.
 *
 * It is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 */

#ifndef HPL_POSTEFFECT_VIDEO_DISTORTION_H
#define HPL_POSTEFFECT_VIDEO_DISTORTION_H

#include "graphics/PostEffect.h"
#include "graphics/RIProgram.h"
#include "math/MathTypes.h"

namespace hpl {
  class ReflectContext;

// SOMA (HPL3) video distortion: glitching horizontal line offsets plus a
// screen bend. Script params (SetParams_Script): amount, random seed, line
// density, offset multiplier, screen offset (uv), bend amount. Active while
// amount > 0, like retail.
class cPostEffectParams_VideoDistortion : public iPostEffectParams {
public:
    cPostEffectParams_VideoDistortion()
        : iPostEffectParams("VideoDistortion"), mfAmount(1.0f), mfRandomSeed(0.0f),
          mfLineDensity(0.15f), mfOffsetMul(1.0f), mvScreenOffset(0.0f),
          mvScreenBendAmount(0.0f) {}

    kPostEffectParamsClassInit(cPostEffectParams_VideoDistortion)

    float mfAmount;
    float mfRandomSeed;
    float mfLineDensity;
    float mfOffsetMul;
    cVector2f mvScreenOffset;
    cVector2f mvScreenBendAmount;
};

class cPostEffectType_VideoDistortion : public iPostEffectType {
    friend class cPostEffect_VideoDistortion;

public:
    cPostEffectType_VideoDistortion(cGraphics *apGraphics, cResources *apResources);
    virtual ~cPostEffectType_VideoDistortion();

    iPostEffect *CreatePostEffect(iPostEffectParams *apParams) override;

private:
    RIProgram m_program; // posteffect_fullscreen.vert + posteffect_video_distortion.frag
};

class cPostEffect_VideoDistortion : public iPostEffect {
public:
  static void Reflect(hpl::ReflectContext& context);
    cPostEffect_VideoDistortion(cGraphics *apGraphics, cResources *apResources,
                                iPostEffectType *apType);
    ~cPostEffect_VideoDistortion();

    void Reset() override;
    void RenderEffect(const PostEffectRenderCtx &ctx) override;

    // HPL3 script API.
    void SetParams_Script(float afAmount, float afRandomSeed, float afLineDensity, float afOffsetMul,
                          const cVector2f &avScreenOffset, const cVector2f &avScreenBendAmount);
    void GetParams_Script(float &afAmount, float &afRandomSeed, float &afLineDensity, float &afOffsetMul,
                          cVector2f &avScreenOffset, cVector2f &avScreenBendAmount) const;

private:
    void OnSetParams() override {}
    iPostEffectParams *GetTypeSpecificParams() override { return &mParams; }

    cPostEffectType_VideoDistortion *mpVDType;
    cPostEffectParams_VideoDistortion mParams;
};

}; // namespace hpl

#endif // HPL_POSTEFFECT_VIDEO_DISTORTION_H
