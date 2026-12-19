/*
 * This file is part of the SOMA Redux port of HPL2.
 *
 * It is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 */

#ifndef HPL_POSTEFFECT_IMAGE_FADE_FX_H
#define HPL_POSTEFFECT_IMAGE_FADE_FX_H

#include "graphics/PostEffect.h"
#include "graphics/RIProgram.h"
#include "graphics/Image.h"
#include "resources/ResourceBase.h"

#include <map>

namespace hpl {
  class ReflectContext;

class cTexture;

// SOMA (HPL3) image fade: darkens the screen through a fade texture whose
// brightness says when each pixel goes black as the amount rises. Script
// params (SetParams_Script): amount and fade/colour/offset texture files
// (retail binds all three but samples only the fade texture). Active while
// amount > 0, like retail.
class cPostEffectParams_ImageFadeFX : public iPostEffectParams {
public:
    cPostEffectParams_ImageFadeFX() : iPostEffectParams("ImageFadeFX"), mfAmount(0.0f) {}

    kPostEffectParamsClassInit(cPostEffectParams_ImageFadeFX)

    float mfAmount;
    tString msFadeTexture;
    tString msColorTexture;
    tString msOffsetTexture;
};

class cPostEffectType_ImageFadeFX : public iPostEffectType {
    friend class cPostEffect_ImageFadeFX;

public:
    cPostEffectType_ImageFadeFX(cGraphics *apGraphics, cResources *apResources);
    virtual ~cPostEffectType_ImageFadeFX();

    iPostEffect *CreatePostEffect(iPostEffectParams *apParams) override;

private:
    RIProgram m_program; // posteffect_fullscreen.vert + posteffect_image_fade_fx.frag
};

class cPostEffect_ImageFadeFX : public iPostEffect {
public:
  static void Reflect(hpl::ReflectContext& context);
    cPostEffect_ImageFadeFX(cGraphics *apGraphics, cResources *apResources, iPostEffectType *apType);
    ~cPostEffect_ImageFadeFX();

    void Reset() override;
    void RenderEffect(const PostEffectRenderCtx &ctx) override;

    // HPL3 script API. Textures are file names; an empty name is no texture.
    void SetParams_Script(float afAmount, const tString &asFadeTexture, const tString &asColorTexture,
                          const tString &asOffsetTexture);
    void GetParams_Script(float &afAmount) const;

private:
    void OnSetParams() override {}
    iPostEffectParams *GetTypeSpecificParams() override { return &mParams; }
    cTexture *GetFadeTexture();

    cPostEffectType_ImageFadeFX *mpFadeType;
    cPostEffectParams_ImageFadeFX mParams;
    float mfT = 0.0f; // retail afT: accumulated frame time
    std::map<tString, SharedResourceHandle<Image>> m_images;
};

}; // namespace hpl

#endif // HPL_POSTEFFECT_IMAGE_FADE_FX_H
