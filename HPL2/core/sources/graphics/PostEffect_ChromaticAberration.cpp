/*
 * This file is part of the SOMA Redux port of HPL2.
 *
 * It is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 */

#include "graphics/PostEffect_ChromaticAberration.h"

#include "graphics/Graphics.h"
#include "graphics/PostEffectHelpers.h"
#include "graphics/RIProgramHelpers.h"
#include "math/Math.h"
#include "system/Hasher.h"

namespace hpl {

namespace {
// Mirrors ChromaticAberrationPC in posteffect_chromatic_aberration.frag.slang.
struct ChromaticAberrationPushConstants {
  float offsetAB[4];
  float offsetC[4];
  float colorA[4];
  float colorB[4];
  float colorC[4];
};

void StoreColor(float *apDest, const cColor &aColor) {
  apDest[0] = aColor.r;
  apDest[1] = aColor.g;
  apDest[2] = aColor.b;
  apDest[3] = aColor.a;
}
} // namespace

cPostEffectType_ChromaticAberration::cPostEffectType_ChromaticAberration(cGraphics *apGraphics,
                                                                         cResources *apResources)
    : iPostEffectType("ChromaticAberration", apGraphics, apResources) {
  LoadSlangGraphics(&mpGraphics->device, m_program, apResources,
                    "posteffect_fullscreen.vert", "posteffect_chromatic_aberration.frag");
}

cPostEffectType_ChromaticAberration::~cPostEffectType_ChromaticAberration() {
  m_program.dispose(&mpGraphics->device);
}

iPostEffect *cPostEffectType_ChromaticAberration::CreatePostEffect(iPostEffectParams *apParams) {
  (void)apParams; // cGraphics::CreatePostEffect calls SetParams afterwards
  return hplNew(cPostEffect_ChromaticAberration, (mpGraphics, mpResources, this));
}

//-----------------------------------------------------------------------

cPostEffect_ChromaticAberration::cPostEffect_ChromaticAberration(cGraphics *apGraphics,
                                                                 cResources *apResources,
                                                                 iPostEffectType *apType)
    : iPostEffect(apGraphics, apResources, apType),
      mpCAType(static_cast<cPostEffectType_ChromaticAberration *>(mpType)) {}

cPostEffect_ChromaticAberration::~cPostEffect_ChromaticAberration() {}

void cPostEffect_ChromaticAberration::Reset() {
  mParams = cPostEffectParams_ChromaticAberration();
  SetActive(false);
}

void cPostEffect_ChromaticAberration::SetParams_Script(float afAmount, float afRotation, float afHue,
                                                       const cVector2f &avOffset) {
  mParams.mfAmount = afAmount;
  mParams.mfRotation = afRotation;
  mParams.mfHue = afHue;
  mParams.mvOffset = avOffset;
  SetActive(afAmount > 0.0f);
}

void cPostEffect_ChromaticAberration::GetParams_Script(float &afAmount, float &afRotation, float &afHue,
                                                       cVector2f &avOffset) const {
  afAmount = mParams.mfAmount;
  afRotation = mParams.mfRotation;
  afHue = mParams.mfHue;
  avOffset = mParams.mvOffset;
}

void cPostEffect_ChromaticAberration::RenderEffect(const PostEffectRenderCtx &ctx) {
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
  mpCAType->m_program.bindPipeline(&mpGraphics->device, ctx.cmd, kHash,
                                   "PostEffect_ChromaticAberration", pipelineDesc);

  auto samplerDesc = mpGraphics->resolve_filter_descriptor(
      eTextureWrap_ClampToEdge, eTextureWrap_ClampToEdge,
      eTextureWrap_ClampToEdge, eTextureFilter_Bilinear);
  RIProgram::DescriptorBinding bindings[2] = {};
  bindings[0].descriptor = *samplerDesc;
  bindings[0].handle = DescriptorBindingID::Create("inputSampler");
  bindings[1].descriptor = ctx.inputSrv;
  bindings[1].handle = DescriptorBindingID::Create("sourceInput");
  mpCAType->m_program.bindDescriptors(&mpGraphics->device, ctx.cmd, ctx.frameIndex, bindings, 2);

  // Retail cPostEffect_ChromaticAberration::RenderEffect: three taps along the
  // rotation direction (lengths 1, 0, -1) plus the shared offset, scaled by
  // amount * screen height, then to uv. Colours are the hue rotated by 0, 120
  // and 240 degrees, normalised so they sum to white.
  const float fWidth = static_cast<float>(ctx.width);
  const float fHeight = static_cast<float>(ctx.height);
  const float fScale = mParams.mfAmount * fHeight;
  cVector2f vOffset[3];
  const float fLength[3] = {1.0f, 0.0f, -1.0f};
  for (int i = 0; i < 3; ++i) {
    const cVector2f vDir = cMath::GetVectorFromAngle2D(mParams.mfRotation, fLength[i]);
    vOffset[i] = cVector2f((vDir.x + mParams.mvOffset.x) * fScale / fWidth,
                           (vDir.y + mParams.mvOffset.y) * fScale / fHeight);
  }
  cColor vColor[3];
  for (int i = 0; i < 3; ++i)
    cMath::HSBToRGBHelper(cVector3f(cMath::Modulus(mParams.mfHue + 120.0f * i, 360.0f), 1.0f, 1.0f),
                          vColor[i]);
  const cColor vSum = vColor[0] + vColor[1] + vColor[2];
  for (int i = 0; i < 3; ++i)
    vColor[i] = vColor[i] / vSum;

  ChromaticAberrationPushConstants pc{};
  pc.offsetAB[0] = vOffset[0].x;
  pc.offsetAB[1] = vOffset[0].y;
  pc.offsetAB[2] = vOffset[1].x;
  pc.offsetAB[3] = vOffset[1].y;
  pc.offsetC[0] = vOffset[2].x;
  pc.offsetC[1] = vOffset[2].y;
  StoreColor(pc.colorA, vColor[0]);
  StoreColor(pc.colorB, vColor[1]);
  StoreColor(pc.colorC, vColor[2]);
  ctx.cmd->vk_d3d12_setPushConstants(&mpGraphics->device, mpCAType->m_program, 0, sizeof(pc), &pc);

  ctx.cmd->draw(&mpGraphics->device, 3, 1, 0, 0);
  ctx.cmd->vk_d3d12_endRendering(&mpGraphics->device);
  ctx.cmd->mtl_endRecording(&mpGraphics->device);
}

} // namespace hpl
