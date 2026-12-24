/*
 * This file is part of the SOMA Redux port of HPL2.
 *
 * It is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 */

#include "graphics/PostEffect_ImageFadeFX.h"
#include "system/Trace.h"

#include "graphics/Graphics.h"
#include "graphics/PostEffectHelpers.h"
#include "graphics/RIProgramHelpers.h"
#include "graphics/Texture.h"
#include "resources/Resources.h"
#include "resources/TextureManager.h"
#include "system/Hasher.h"

namespace hpl {

namespace {
// Mirrors ImageFadeFXPC in posteffect_image_fade_fx.frag.slang.
struct ImageFadeFXPushConstants {
  float amount;
  float t;
  float hasFade;
  float pad;
};
} // namespace

cPostEffectType_ImageFadeFX::cPostEffectType_ImageFadeFX(cGraphics *apGraphics, cResources *apResources)
    : iPostEffectType("ImageFadeFX", apGraphics, apResources) {
  LoadSlangGraphics(&mpGraphics->device, m_program, apResources,
                    "posteffect_fullscreen.vert", "posteffect_image_fade_fx.frag");
}

cPostEffectType_ImageFadeFX::~cPostEffectType_ImageFadeFX() {
  m_program.dispose(&mpGraphics->device);
}

iPostEffect *cPostEffectType_ImageFadeFX::CreatePostEffect(iPostEffectParams *apParams) {
  (void)apParams; // cGraphics::CreatePostEffect calls SetParams afterwards
  return hplNew(cPostEffect_ImageFadeFX, (mpGraphics, mpResources, this));
}

//-----------------------------------------------------------------------

cPostEffect_ImageFadeFX::cPostEffect_ImageFadeFX(cGraphics *apGraphics, cResources *apResources,
                                                 iPostEffectType *apType)
    : iPostEffect(apGraphics, apResources, apType),
      mpFadeType(static_cast<cPostEffectType_ImageFadeFX *>(mpType)) {}

cPostEffect_ImageFadeFX::~cPostEffect_ImageFadeFX() {}

void cPostEffect_ImageFadeFX::Reset() {
  mParams = cPostEffectParams_ImageFadeFX();
  m_images.clear();
  SetActive(false);
}

// Retail cPostEffect_ImageFadeFX::SetParams_Script: store, active while amount > 0.
void cPostEffect_ImageFadeFX::SetParams_Script(float afAmount, const tString &asFadeTexture,
                                               const tString &asColorTexture, const tString &asOffsetTexture) {
  mParams.mfAmount = afAmount;
  mParams.msFadeTexture = asFadeTexture;
  mParams.msColorTexture = asColorTexture;
  mParams.msOffsetTexture = asOffsetTexture;
  // Drop images no longer named.
  for (auto it = m_images.begin(); it != m_images.end();) {
    if (it->first != asFadeTexture)
      it = m_images.erase(it);
    else
      ++it;
  }
  SetActive(afAmount > 0.0f);
}

void cPostEffect_ImageFadeFX::GetParams_Script(float &afAmount) const { afAmount = mParams.mfAmount; }

cTexture *cPostEffect_ImageFadeFX::GetFadeTexture() {
  const tString &sFile = mParams.msFadeTexture;
  if (sFile.empty())
    return nullptr;
  auto it = m_images.find(sFile);
  if (it == m_images.end()) {
    // A gradient, sampled raw (no sRGB decode), no mips.
    SharedResourceHandle<Image> image = mpResources->GetTextureManager()->Create2DImage(sFile, false);
    if (!image.Get())
      HPL_Warning("Graphics", false, "ImageFadeFX: could not load fade texture '%s'", sFile.c_str());
    it = m_images.emplace(sFile, std::move(image)).first;
  }
  return it->second.Get() ? it->second.Get()->GetTexture() : nullptr;
}

void cPostEffect_ImageFadeFX::RenderEffect(const PostEffectRenderCtx &ctx) {
  // Retail adds the renderer's frame time every render.
  mfT += ctx.frameTime;

  RIRenderingAttachment color = {};
  color.view = ctx.outputView;
  color.loadOp = RI_ATTACHMENT_LOAD_OP_DONT_CARE;
  color.storeOp = RI_ATTACHMENT_STORE_OP_STORE;

  RIBeginRenderingDesc beginDesc = {};
  beginDesc.renderArea.width = ctx.width;
  beginDesc.renderArea.height = ctx.height;
  beginDesc.colorCount = 1;
  beginDesc.colors = &color;
  ctx.cmd->vk_d3d12_beginRendering(&mpGraphics->device, beginDesc);
  ctx.cmd->mtl_beginRecording(&mpGraphics->device, beginDesc);

  RIViewport viewport = {};
  viewport.y = static_cast<float>(ctx.height);
  viewport.width = static_cast<float>(ctx.width);
  viewport.height = -static_cast<float>(ctx.height);
  viewport.depthMax = 1.0f;
  ctx.cmd->setViewport(&mpGraphics->device, viewport);

  RIRect scissor = {};
  scissor.width = ctx.width;
  scissor.height = ctx.height;
  ctx.cmd->setScissor(&mpGraphics->device, scissor);

  const RIGraphicsPipelineDesc pipelineDesc = MakePostEffectPipelineDesc(cGraphics::PogoColorFormat, false);
  const hash_t kHash = hash_u32(HASH_INITIAL_VALUE, /*variant=*/0u);
  mpFadeType->m_program.bindPipeline(&mpGraphics->device, ctx.cmd, kHash, "PostEffect_ImageFadeFX",
                                     pipelineDesc);

  cTexture *pFade = GetFadeTexture();
  auto samplerDesc = mpGraphics->resolve_filter_descriptor(eTextureWrap_ClampToEdge, eTextureWrap_ClampToEdge,
                                                           eTextureWrap_ClampToEdge, eTextureFilter_Bilinear);
  RIProgram::DescriptorBinding bindings[3] = {};
  bindings[0].descriptor = *samplerDesc;
  bindings[0].handle = DescriptorBindingID::Create("inputSampler");
  bindings[1].descriptor = ctx.inputSrv;
  bindings[1].handle = DescriptorBindingID::Create("sourceInput");
  // Without a fade texture the scene stands in (not sampled).
  bindings[2].descriptor = pFade ? pFade->descriptor() : ctx.inputSrv;
  bindings[2].handle = DescriptorBindingID::Create("fadeMap");
  mpFadeType->m_program.bindDescriptors(&mpGraphics->device, ctx.cmd, ctx.frameIndex, bindings, 3);

  ImageFadeFXPushConstants pc{};
  pc.amount = mParams.mfAmount;
  pc.t = mfT;
  pc.hasFade = pFade ? 1.0f : 0.0f;
  ctx.cmd->vk_d3d12_setPushConstants(&mpGraphics->device,
                                     mpFadeType->m_program, 0, sizeof(pc), &pc);

  ctx.cmd->draw(&mpGraphics->device, 3, 1, 0, 0);
  ctx.cmd->vk_d3d12_endRendering(&mpGraphics->device);
  ctx.cmd->mtl_endRecording(&mpGraphics->device);
}

} // namespace hpl
