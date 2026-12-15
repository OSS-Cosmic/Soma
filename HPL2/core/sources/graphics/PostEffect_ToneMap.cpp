/*
 * Copyright © 2009-2020 Frictional Games
 * Copyright 2023 Michael Pollind
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see
 <https://www.gnu.org/licenses/>.
 */

#include "graphics/PostEffect_ToneMap.h"

#include "graphics/Graphics.h"
#include "graphics/PostEffectHelpers.h"
#include "graphics/RIProgramHelpers.h"
#include "system/Hasher.h"

#include "ToneMapCurve.h"

#include "graphics/Bitmap.h"
#include "resources/Resources.h"
#include "resources/TextureManager.h"

namespace hpl {

namespace {
// Mirrors ToneMapPC in posteffect_tonemap.frag.slang.
struct ToneMapPushConstants {
  float inputScale;
  float whiteNorm;
  float gamma;
  float gradingWeight;
  float gradingBlend;
  float useSRGB;         // 1 = sRGB curve, 0 = pow(1/gammaCorrection)
  float gammaCorrection; // HPL3 GammaCorrection (2.2), non-sRGB path only
  float pad;
};

constexpr int kGradingLutSize = 16;
} // namespace

cPostEffectType_ToneMap::cPostEffectType_ToneMap(cGraphics *apGraphics,
                                                 cResources *apResources)
    : iPostEffectType("ToneMap", apGraphics, apResources) {
  LoadSlangGraphics(&mpGraphics->device, m_program, apResources,
                    "posteffect_fullscreen.vert", "posteffect_tonemap.frag");

  // Identity grading table: texel (r,g,b) holds its own coordinate.
  cBitmap bitmap;
  bitmap.SetUpData(1, 1);
  bitmap.CreateData(cVector3l(kGradingLutSize, kGradingLutSize, kGradingLutSize),
                    ePixelFormat_RGBA, 0, 0);
  unsigned char *pData = bitmap.GetData(0, 0)->mpData;
  for (int b = 0; b < kGradingLutSize; ++b)
    for (int g = 0; g < kGradingLutSize; ++g)
      for (int r = 0; r < kGradingLutSize; ++r) {
        unsigned char *pPixel =
            pData + ((b * kGradingLutSize + g) * kGradingLutSize + r) * 4;
        pPixel[0] = (unsigned char)(r * 255 / (kGradingLutSize - 1));
        pPixel[1] = (unsigned char)(g * 255 / (kGradingLutSize - 1));
        pPixel[2] = (unsigned char)(b * 255 / (kGradingLutSize - 1));
        pPixel[3] = 255;
      }
  cTexture::BitmapLoadOptions opts = {};
  opts.use_mipmaps = false;
  m_identityLut.emplace();
  if (!m_identityLut->LoadBitmap(RI_RESOURCE_STATE_SHADER_RESOURCE,
                                 RI_STAGE_FRAGMENT, bitmap, opts)) {
    Error("ToneMap: could not create the identity grading LUT\n");
    m_identityLut.reset();
  } else {
    m_identityLut->setDebugName("ToneMap identity grading LUT");
  }
}

cPostEffectType_ToneMap::~cPostEffectType_ToneMap() {
  // Runs in DestroyRenderObjects, before cGraphics::Dispose — device is alive.
  m_program.dispose(&mpGraphics->device);
  m_identityLut.reset();
}

iPostEffect *
cPostEffectType_ToneMap::CreatePostEffect(iPostEffectParams *apParams) {
  // cGraphics::CreatePostEffect already calls SetParams on the returned effect.
  (void)apParams;
  return hplNew(cPostEffect_ToneMap, (mpGraphics, mpResources, this));
}

//-----------------------------------------------------------------------

cPostEffect_ToneMap::cPostEffect_ToneMap(cGraphics *apGraphics,
                                         cResources *apResources,
                                         iPostEffectType *apType)
    : iPostEffect(apGraphics, apResources, apType),
      mpToneMapType(static_cast<cPostEffectType_ToneMap *>(mpType)),
      mfKey(kDefaultToneMapKey), mfWhiteCut(kDefaultToneMapWhiteCut) {}

cPostEffect_ToneMap::~cPostEffect_ToneMap() {}

void cPostEffect_ToneMap::SetToneMapping(float afExposure, float afKey,
                                         float afWhiteCut) {
  mfExposure = afExposure;
  mfKey = afKey;
  mfWhiteCut = afWhiteCut;
}

void cPostEffect_ToneMap::SetColorGrading(const tString &asFile,
                                          const tString &asTargetFile,
                                          float afBlend) {
  msGradingFile = asFile;
  msTargetGradingFile = asTargetFile;
  mfGradingBlend = asTargetFile.empty() && asFile.empty() ? 0.0f : afBlend;
  // Drop tables no longer referenced. A failed load stays as an empty entry
  // so the warning is printed once.
  for (auto it = m_gradingImages.begin(); it != m_gradingImages.end();) {
    if (it->first != asFile && it->first != asTargetFile)
      it = m_gradingImages.erase(it);
    else
      ++it;
  }
}

cTexture *cPostEffect_ToneMap::GetGradingTexture(const tString &asFile) {
  if (asFile.empty())
    return nullptr;
  auto it = m_gradingImages.find(asFile);
  if (it == m_gradingImages.end()) {
    // Display-space table: sampled raw (no sRGB decode), no mips.
    SharedResourceHandle<Image> image =
        mpResources->GetTextureManager()->Create3DImage(
            asFile, false, eTextureUsage_Normal, 0, false);
    cTexture *pTexture = image.Get() ? image.Get()->GetTexture() : nullptr;
    if (pTexture == nullptr || pTexture->depth <= 1) {
      Warning("ToneMap: '%s' is not a 3D colour grading table, grading off\n",
              asFile.c_str());
      image = SharedResourceHandle<Image>();
    }
    it = m_gradingImages.emplace(asFile, std::move(image)).first;
  }
  return it->second.Get() ? it->second.Get()->GetTexture() : nullptr;
}

void cPostEffect_ToneMap::RenderEffect(const PostEffectRenderCtx &ctx) {
  // Single fullscreen pass: sample the (bloom-composited) HDR pogo input,
  // apply the HPL3 tone curve, sRGB, gamma and grading, write the pogo
  // output. The composite handles the pogo toggle / barriers around this call.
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
  mpToneMapType->m_program.bindPipeline(&mpGraphics->device, ctx.cmd, kHash,
                                        "PostEffect_ToneMap", pipelineDesc);

  auto samplerDesc = mpGraphics->resolve_filter_descriptor(
      eTextureWrap_ClampToEdge, eTextureWrap_ClampToEdge,
      eTextureWrap_ClampToEdge, eTextureFilter_Bilinear);
  // A slot without a table samples the identity LUT, so fading to or from
  // "no grading" is a plain blend.
  cTexture *pIdentity =
      mpToneMapType->m_identityLut ? &*mpToneMapType->m_identityLut : nullptr;
  cTexture *pGrading = GetGradingTexture(msGradingFile);
  cTexture *pTarget = mfGradingBlend > 0.0f
                          ? GetGradingTexture(msTargetGradingFile)
                          : nullptr;
  const bool bGrading = mbColorGradingActive && pIdentity && (pGrading || pTarget);
  if (!pGrading) pGrading = pIdentity;
  if (!pTarget) pTarget = pIdentity;
  {
    RIProgram::DescriptorBinding bindings[4] = {};
    bindings[0].descriptor = *samplerDesc;
    bindings[0].handle = DescriptorBindingID::Create("inputSampler");
    bindings[1].descriptor = ctx.inputSrv;
    bindings[1].handle = DescriptorBindingID::Create("sourceInput");
    uint32_t bindingCount = 2;
    if (pIdentity) {
      bindings[2].descriptor = pGrading->descriptor();
      bindings[2].handle = DescriptorBindingID::Create("gradingLut");
      bindings[3].descriptor = pTarget->descriptor();
      bindings[3].handle = DescriptorBindingID::Create("targetGradingLut");
      bindingCount = 4;
    }
    mpToneMapType->m_program.bindDescriptors(&mpGraphics->device, ctx.cmd,
                                             ctx.frameIndex, bindings,
                                             bindingCount);
  }

  ToneMapPushConstants pc{};
  pc.inputScale = toneMapInputScale(mfExposure, mfKey);
  pc.whiteNorm = toneMapWhiteNorm(mfWhiteCut, mfKey);
  pc.gamma = mParams.mfGamma > 0.0f ? mParams.mfGamma : 1.0f;
  pc.gradingWeight = bGrading ? 1.0f : 0.0f;
  pc.gradingBlend = bGrading ? mfGradingBlend : 0.0f;
  pc.useSRGB = mbSRGB ? 1.0f : 0.0f;
  pc.gammaCorrection = mScriptParams.mfGammaCorrection > 0.0f ? mScriptParams.mfGammaCorrection : 2.2f;
  ctx.cmd->vk_d3d12_setPushConstants(
      &mpGraphics->device, mpToneMapType->m_program, 0, sizeof(pc), &pc);

  ctx.cmd->draw(&mpGraphics->device, 3, 1, 0, 0);
  ctx.cmd->vk_d3d12_endRendering(&mpGraphics->device);
}

} // namespace hpl
