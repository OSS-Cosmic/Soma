/*
 * This file is part of the SOMA Redux port of HPL2.
 *
 * It is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 */

#ifndef HPL_POSTEFFECT_CHROMATIC_ABERRATION_H
#define HPL_POSTEFFECT_CHROMATIC_ABERRATION_H

#include "graphics/PostEffect.h"
#include "graphics/RIProgram.h"
#include "math/MathTypes.h"

namespace hpl {
  class ReflectContext;

// SOMA (HPL3) chromatic aberration. Script params (SetParams_Script):
// amount (fraction of screen height), rotation (radians), hue, offset.
// The effect is active while amount > 0, like retail.
class cPostEffectParams_ChromaticAberration : public iPostEffectParams {
public:
    cPostEffectParams_ChromaticAberration()
        : iPostEffectParams("ChromaticAberration"), mfAmount(0.0f),
          mfRotation(0.0f), mfHue(0.0f), mvOffset(0.0f) {}

    kPostEffectParamsClassInit(cPostEffectParams_ChromaticAberration)

    float mfAmount;
    float mfRotation;
    float mfHue;
    cVector2f mvOffset;
};

class cPostEffectType_ChromaticAberration : public iPostEffectType {
    friend class cPostEffect_ChromaticAberration;

public:
    cPostEffectType_ChromaticAberration(cGraphics *apGraphics, cResources *apResources);
    virtual ~cPostEffectType_ChromaticAberration();

    iPostEffect *CreatePostEffect(iPostEffectParams *apParams) override;

private:
    RIProgram m_program; // posteffect_fullscreen.vert + posteffect_chromatic_aberration.frag
};

class cPostEffect_ChromaticAberration : public iPostEffect {
public:
  static void Reflect(hpl::ReflectContext& context);
    cPostEffect_ChromaticAberration(cGraphics *apGraphics, cResources *apResources,
                                    iPostEffectType *apType);
    ~cPostEffect_ChromaticAberration();

    void Reset() override;
    void RenderEffect(const PostEffectRenderCtx &ctx) override;

    // HPL3 script API.
    void SetParams_Script(float afAmount, float afRotation, float afHue, const cVector2f &avOffset);
    void GetParams_Script(float &afAmount, float &afRotation, float &afHue, cVector2f &avOffset) const;

private:
    void OnSetParams() override {}
    iPostEffectParams *GetTypeSpecificParams() override { return &mParams; }

    cPostEffectType_ChromaticAberration *mpCAType;
    cPostEffectParams_ChromaticAberration mParams;
};

}; // namespace hpl

#endif // HPL_POSTEFFECT_CHROMATIC_ABERRATION_H
