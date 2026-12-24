/*
 * This file is part of the SOMA Redux port of HPL2.
 *
 * It is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 */

#include "graphics/PostEffect_VideoDistortion.h"

#include "graphics/Graphics.h"
#include "graphics/PostEffectHelpers.h"
#include "graphics/RIProgramHelpers.h"
#include "system/Hasher.h"

namespace hpl {

namespace {
// Mirrors VideoDistortionPC in posteffect_video_distortion.frag.slang.
struct VideoDistortionPushConstants {
  float params[4]; // amount, seed, line density, offset mul
  float offsetBend[4]; // xy = screen offset, zw = bend amount
};
} // namespace

cPostEffectType_VideoDistortion::cPostEffectType_VideoDistortion(cGraphics *apGraphics,
                                                                 cResources *apResources)
    : iPostEffectType("VideoDistortion", apGraphics, apResources) {
  LoadSlangGraphics(&mpGraphics->device, m_program, apResources,
                    "posteffect_fullscreen.vert", "posteffect_video_distortion.frag");
}

cPostEffectType_VideoDistortion::~cPostEffectType_VideoDistortion() {
  m_program.dispose(&mpGraphics->device);
}

iPostEffect *cPostEffectType_VideoDistortion::CreatePostEffect(iPostEffectParams *apParams) {
  (void)apParams; // cGraphics::CreatePostEffect calls SetParams afterwards
  return hplNew(cPostEffect_VideoDistortion, (mpGraphics, mpResources, this));
}

//-----------------------------------------------------------------------

cPostEffect_VideoDistortion::cPostEffect_VideoDistortion(cGraphics *apGraphics,
                                                         cResources *apResources,
                                                         iPostEffectType *apType)
    : iPostEffect(apGraphics, apResources, apType),
      mpVDType(static_cast<cPostEffectType_VideoDistortion *>(mpType)) {}

cPostEffect_VideoDistortion::~cPostEffect_VideoDistortion() {}

void cPostEffect_VideoDistortion::Reset() {
  mParams = cPostEffectParams_VideoDistortion();
  SetActive(false);
}

// Retail cPostEffect_VideoDistortion::SetParams_Script: store, active while amount > 0.
void cPostEffect_VideoDistortion::SetParams_Script(float afAmount, float afRandomSeed, float afLineDensity,
                                                   float afOffsetMul, const cVector2f &avScreenOffset,
                                                   const cVector2f &avScreenBendAmount) {
  mParams.mfAmount = afAmount;
  mParams.mfRandomSeed = afRandomSeed;
  mParams.mfLineDensity = afLineDensity;
  mParams.mfOffsetMul = afOffsetMul;
  mParams.mvScreenOffset = avScreenOffset;
  mParams.mvScreenBendAmount = avScreenBendAmount;
  SetActive(afAmount > 0.0f);
}

void cPostEffect_VideoDistortion::GetParams_Script(float &afAmount, float &afRandomSeed, float &afLineDensity,
                                                   float &afOffsetMul, cVector2f &avScreenOffset,
                                                   cVector2f &avScreenBendAmount) const {
  afAmount = mParams.mfAmount;
  afRandomSeed = mParams.mfRandomSeed;
  afLineDensity = mParams.mfLineDensity;
  afOffsetMul = mParams.mfOffsetMul;
  avScreenOffset = mParams.mvScreenOffset;
  avScreenBendAmount = mParams.mvScreenBendAmount;
}

void cPostEffect_VideoDistortion::RenderEffect(const PostEffectRenderCtx &ctx) {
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

  const RIGraphicsPipelineDesc pipelineDesc =
      MakePostEffectPipelineDesc(cGraphics::PogoColorFormat, false);
  const hash_t kHash = hash_u32(HASH_INITIAL_VALUE, /*variant=*/0u);
  mpVDType->m_program.bindPipeline(&mpGraphics->device, ctx.cmd, kHash,
                                   "PostEffect_VideoDistortion", pipelineDesc);

  auto samplerDesc = mpGraphics->resolve_filter_descriptor(
      eTextureWrap_ClampToEdge, eTextureWrap_ClampToEdge,
      eTextureWrap_ClampToEdge, eTextureFilter_Bilinear);
  RIProgram::DescriptorBinding bindings[2] = {};
  bindings[0].descriptor = *samplerDesc;
  bindings[0].handle = DescriptorBindingID::Create("inputSampler");
  bindings[1].descriptor = ctx.inputSrv;
  bindings[1].handle = DescriptorBindingID::Create("sourceInput");
  mpVDType->m_program.bindDescriptors(&mpGraphics->device, ctx.cmd, ctx.frameIndex, bindings, 2);

  VideoDistortionPushConstants pc{};
  pc.params[0] = mParams.mfAmount;
  pc.params[1] = mParams.mfRandomSeed;
  pc.params[2] = mParams.mfLineDensity;
  pc.params[3] = mParams.mfOffsetMul;
  pc.offsetBend[0] = mParams.mvScreenOffset.x;
  pc.offsetBend[1] = mParams.mvScreenOffset.y;
  pc.offsetBend[2] = mParams.mvScreenBendAmount.x;
  pc.offsetBend[3] = mParams.mvScreenBendAmount.y;
  ctx.cmd->vk_d3d12_setPushConstants(&mpGraphics->device, mpVDType->m_program, 0, sizeof(pc), &pc);

  ctx.cmd->draw(&mpGraphics->device, 3, 1, 0, 0);
  ctx.cmd->vk_d3d12_endRendering(&mpGraphics->device);
  ctx.cmd->mtl_endRecording(&mpGraphics->device);
}

} // namespace hpl
