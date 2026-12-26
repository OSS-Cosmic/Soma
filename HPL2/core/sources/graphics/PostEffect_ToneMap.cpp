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
#include "engine/Interface.h"
#include "engine/Settings.h"
#include "system/Trace.h"

#include "graphics/Graphics.h"
#include "graphics/PostEffectHelpers.h"
#include "graphics/RIProgramHelpers.h"
#include "system/Hasher.h"

#include "ToneMapCurve.h"

#include "graphics/Bitmap.h"
#include "resources/Resources.h"
#include "resources/TextureManager.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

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
  float bloomEnabled;
  float bloomTint[4];
  float sizeWeight[4]; // xyz: level weights, w: kRetailSceneBufferScale
  float noiseTransform0[4]; // film grain UV: xy offset, zw scale
  float noiseTransform1[4];
  float noiseBlend;
  float noiseStrength;
  float invScreenSize[2]; // 0 = film grain off
};

// Mirrors BloomBrightPassPC in posteffect_bloomhdr_brightpass.frag.slang.
struct BloomBrightPassPushConstants {
  float invSourceSize[2];
  float brightPass;
  float retailScale;
};

// Mirrors BloomBlurHdrPC in posteffect_bloomhdr_blur.frag.slang.
constexpr int kBloomBlurMaxSamples = 16;
struct BloomBlurPushConstants {
  float direction[2];
  float sampleCount;
  float pad;
  float weights[kBloomBlurMaxSamples];
  float offsets[kBloomBlurMaxSamples];
};

constexpr int kGradingLutSize = 16;
constexpr const char *kFilmGrainTexture = "core_noise2D.dds";
} // namespace

cPostEffectType_ToneMap::cPostEffectType_ToneMap(cGraphics *apGraphics,
                                                 cResources *apResources)
    : iPostEffectType("ToneMap", apGraphics, apResources) {
  LoadSlangGraphics(&mpGraphics->device, m_program, apResources,
                    "posteffect_fullscreen.vert", "posteffect_tonemap.frag");
  LoadSlangGraphics(&mpGraphics->device, m_brightPassProgram, apResources,
                    "posteffect_fullscreen.vert", "posteffect_bloomhdr_brightpass.frag");
  LoadSlangGraphics(&mpGraphics->device, m_blurProgram, apResources,
                    "posteffect_fullscreen.vert", "posteffect_bloomhdr_blur.frag");

  m_noiseImage = mpResources->GetTextureManager()->Create2DImage(kFilmGrainTexture, false);
  if (!m_noiseImage.Get() || !m_noiseImage.Get()->GetTexture())
    HPL_Warning("Graphics", false, "ToneMap: '%s' not found, film grain off", kFilmGrainTexture);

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
    HPL_Error("Graphics", false, "ToneMap: could not create the identity grading LUT");
    m_identityLut.reset();
  } else {
    m_identityLut->setDebugName("ToneMap identity grading LUT");
  }
}

cPostEffectType_ToneMap::~cPostEffectType_ToneMap() {
  // Runs in DestroyRenderObjects, before cGraphics::Dispose — device is alive.
  m_program.dispose(&mpGraphics->device);
  m_brightPassProgram.dispose(&mpGraphics->device);
  m_blurProgram.dispose(&mpGraphics->device);
  m_identityLut.reset();
  m_noiseImage = SharedResourceHandle<Image>();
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

cPostEffect_ToneMap::~cPostEffect_ToneMap() { DestroyBloomTargets(); }

void cPostEffect_ToneMap::DestroyBloomTargets() {
  DestroyPostEffectColorTarget(m_bloomBright);
  for (int i = 0; i < kBloomLevels; ++i) {
    DestroyPostEffectColorTarget(m_bloomLevels[i]);
    DestroyPostEffectColorTarget(m_bloomScratch[i]);
  }
  m_bloomW = m_bloomH = 0;
}

bool cPostEffect_ToneMap::RenderBloom(const PostEffectRenderCtx &ctx) {
  if (ctx.width < 16 || ctx.height < 16)
    return false;

  // ----- (Re)build the targets on first use / resize. Rest state of every
  // target between passes and frames: SHADER_RESOURCE.
  auto levelW = [&](int i) { return std::max(ctx.width >> (2 + i), 1u); };
  auto levelH = [&](int i) { return std::max(ctx.height >> (2 + i), 1u); };
  if (m_bloomW != ctx.width || m_bloomH != ctx.height) {
    DestroyBloomTargets();
    auto create = [&](PostEffectColorTarget &t, uint32_t w, uint32_t h, const char *name) {
      CreatePostEffectColorTarget(t, w, h, cGraphics::PogoColorFormat, 0u, name);
      RITextureBarrier init(&t.texture, RI_RESOURCE_STATE_UNDEFINED,
                            RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_NONE,
                            RI_STAGE_FRAGMENT);
      ctx.cmd->vk_d3d12_textureBarrier(init);
    };
    create(m_bloomBright, levelW(0), levelH(0), "ToneMap.bloomBright");
    for (int i = 0; i < kBloomLevels; ++i) {
      char name[48];
      snprintf(name, sizeof(name), "ToneMap.bloomLevel%d", i);
      create(m_bloomLevels[i], levelW(i), levelH(i), name);
      snprintf(name, sizeof(name), "ToneMap.bloomScratch%d", i);
      create(m_bloomScratch[i], levelW(i), levelH(i), name);
    }
    m_bloomW = ctx.width;
    m_bloomH = ctx.height;
  }
  if (!m_bloomBright.valid)
    return false;
  for (int i = 0; i < kBloomLevels; ++i)
    if (!m_bloomLevels[i].valid || !m_bloomScratch[i].valid)
      return false;

  auto samplerDesc = mpGraphics->resolve_filter_descriptor(
      eTextureWrap_ClampToEdge, eTextureWrap_ClampToEdge,
      eTextureWrap_ClampToEdge, eTextureFilter_Bilinear);
  const RIGraphicsPipelineDesc pipeDesc =
      MakePostEffectPipelineDesc(cGraphics::PogoColorFormat, false);
  const hash_t kHash = hash_u32(HASH_INITIAL_VALUE, /*variant=*/0u);

  // Fullscreen pass into `dest`, sampling `input`; dest goes
  // SHADER_RESOURCE -> RENDER_TARGET -> SHADER_RESOURCE around it.
  auto pass = [&](RIProgram &prog, const char *dbgName, PostEffectColorTarget &dest,
                  const RIDescriptor &input, const void *pc, uint32_t pcSize) {
    RITextureBarrier toTarget(&dest.texture, RI_RESOURCE_STATE_SHADER_RESOURCE,
                              RI_RESOURCE_STATE_RENDER_TARGET, RI_STAGE_FRAGMENT,
                              RI_STAGE_NONE);
    ctx.cmd->vk_d3d12_textureBarrier(toTarget);

    RIRenderingAttachment color = {};
    color.view = dest.attachmentView;
    color.loadOp = RI_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.storeOp = RI_ATTACHMENT_STORE_OP_STORE;
    RIBeginRenderingDesc beginDesc = {};
    beginDesc.renderArea.width = dest.width;
    beginDesc.renderArea.height = dest.height;
    beginDesc.colorCount = 1;
    beginDesc.colors = &color;
    ctx.cmd->vk_d3d12_beginRendering(&mpGraphics->device, beginDesc);
    ctx.cmd->mtl_beginRecording(&mpGraphics->device, beginDesc);

    RIViewport viewport = {};
    viewport.y = (float)dest.height;
    viewport.width = (float)dest.width;
    viewport.height = -(float)dest.height;
    viewport.depthMax = 1.0f;
    ctx.cmd->setViewport(&mpGraphics->device, viewport);
    RIRect scissor = {};
    scissor.width = dest.width;
    scissor.height = dest.height;
    ctx.cmd->setScissor(&mpGraphics->device, scissor);

    prog.bindPipeline(&mpGraphics->device, ctx.cmd, kHash, dbgName, pipeDesc);
    RIProgram::DescriptorBinding bindings[2] = {};
    bindings[0].descriptor = *samplerDesc;
    bindings[0].handle = DescriptorBindingID::Create("inputSampler");
    bindings[1].descriptor = input;
    bindings[1].handle = DescriptorBindingID::Create("sourceInput");
    prog.bindDescriptors(&mpGraphics->device, ctx.cmd, ctx.frameIndex, bindings, 2);
    ctx.cmd->vk_d3d12_setPushConstants(&mpGraphics->device, prog, 0, pcSize, pc);
    ctx.cmd->draw(&mpGraphics->device, 3, 1, 0, 0);
    ctx.cmd->vk_d3d12_endRendering(&mpGraphics->device);
    ctx.cmd->mtl_endRecording(&mpGraphics->device);

    RITextureBarrier toShader(&dest.texture, RI_RESOURCE_STATE_RENDER_TARGET,
                              RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_NONE,
                              RI_STAGE_FRAGMENT);
    ctx.cmd->vk_d3d12_textureBarrier(toShader);
  };

  // ----- 1. Bright pass: full-res HDR -> quarter res, retail units.
  // Retail (cPostEffect_ToneMapping::RenderBrightPass) sets the threshold to
  // WhiteCut * 8 * BrightPass: relative to the white cut, not absolute.
  {
    BloomBrightPassPushConstants pc{};
    pc.invSourceSize[0] = 1.0f / (float)ctx.width;
    pc.invSourceSize[1] = 1.0f / (float)ctx.height;
    pc.brightPass = mfWhiteCut * 8.0f * std::max(mScriptParams.mfBrightPass, 0.0f);
    pc.retailScale = kRetailSceneBufferScale;
    pass(mpToneMapType->m_brightPassProgram, "PostEffect_ToneMap.bloomBright",
         m_bloomBright, ctx.inputSrv, &pc, sizeof(pc));
  }

  // ----- 2. Per level, as retail cPostEffect_ToneMapping::RenderBlur:
  // level 0 blurs the bright pass; level L > 0 first bilinear-copies the
  // previous level down into its own target. Then a vertical pass into the
  // scratch and a horizontal pass back into the level. Kernel:
  //   N = max(8, width * 8 / 1280), D = min(4N, width/1280 * BloomWidth / {4,8,16}[L])
  //   w[0] = 1, off[0] = 0; i >= 1: a = 2i-1, b = 2i,
  //   w[i] = e^(-a^2/D) + e^(-b^2/D), off[i] = a + e^(-b^2/D) / w[i]  (texels)
  // (pairs of texels folded into one bilinear tap; the shader normalises).
  const int sampleCount =
      std::clamp((int)(ctx.width * 8u / 1280u), 8, kBloomBlurMaxSamples);
  const float widthScale = (float)ctx.width / 1280.0f;
  static const float kLevelDiv[kBloomLevels] = {4.0f, 8.0f, 16.0f};
  for (int level = 0; level < kBloomLevels; ++level) {
    PostEffectColorTarget &scratch = m_bloomScratch[level];
    PostEffectColorTarget &dest = m_bloomLevels[level];
    PostEffectColorTarget *source = &m_bloomBright;
    if (level > 0) {
      BloomBlurPushConstants copy{};
      copy.direction[0] = 1.0f / (float)dest.width;
      copy.sampleCount = 1.0f;
      copy.weights[0] = 1.0f;
      pass(mpToneMapType->m_blurProgram, "PostEffect_ToneMap.bloomDownsample", dest,
           m_bloomLevels[level - 1].descriptor(), &copy, sizeof(copy));
      source = &dest;
    }

    BloomBlurPushConstants blur{};
    blur.sampleCount = (float)sampleCount;
    const float D = std::max(
        std::min(sampleCount * 4.0f,
                 widthScale * std::max(mScriptParams.mfBloomWidth, 0.0f) / kLevelDiv[level]),
        1e-3f);
    blur.weights[0] = 1.0f;
    blur.offsets[0] = 0.0f;
    for (int i = 1; i < sampleCount; ++i) {
      const float a = 2.0f * i - 1.0f, b = 2.0f * i;
      const float e1 = std::exp(-a * a / D), e2 = std::exp(-b * b / D);
      blur.weights[i] = e1 + e2;
      blur.offsets[i] = e1 + e2 > 0.0f ? a + e2 / (e1 + e2) : a;
    }

    blur.direction[0] = 0.0f;
    blur.direction[1] = 1.0f / (float)dest.height;
    pass(mpToneMapType->m_blurProgram, "PostEffect_ToneMap.bloomBlurV", scratch,
         source->descriptor(), &blur, sizeof(blur));
    blur.direction[0] = 1.0f / (float)dest.width;
    blur.direction[1] = 0.0f;
    pass(mpToneMapType->m_blurProgram, "PostEffect_ToneMap.bloomBlurH", dest,
         scratch.descriptor(), &blur, sizeof(blur));
  }
  return true;
}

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
      HPL_Warning("Graphics", false, "ToneMap: '%s' is not a 3D colour grading table, grading off",
              asFile.c_str());
      image = SharedResourceHandle<Image>();
    }
    it = m_gradingImages.emplace(asFile, std::move(image)).first;
  }
  return it->second.Get() ? it->second.Get()->GetTexture() : nullptr;
}

// Retail cPostEffect_ToneMapping::RandomizeCoords: the next noise placement is
// a jump away from the last one, mirrored at random.
void cPostEffect_ToneMap::RandomizeGrainTransform() {
  auto random = [&](float lo, float hi) {
    return std::uniform_real_distribution<float>(lo, hi)(mGrainRandom);
  };
  float *current = m_grainTransform[0];
  float *next = m_grainTransform[1];
  const float x = current[0], y = current[1];
  std::copy(next, next + 4, current);
  const float angle = random(0.0f, 6.2831853f);
  const float radius = std::sqrt(random(0.25f * 0.25f, 0.75f * 0.75f));
  next[0] = x + radius * std::cos(angle);
  next[1] = y + radius * std::sin(angle);
  next[0] -= std::floor(next[0]);
  next[1] -= std::floor(next[1]);
  next[2] = random(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f;
  next[3] = random(0.0f, 1.0f) < 0.5f ? -1.0f : 1.0f;
}

void cPostEffect_ToneMap::UpdateFilmGrain(float afFrameTime) {
  if (mfGrainT < 0.0f) {
    RandomizeGrainTransform();
    RandomizeGrainTransform();
    mfGrainT = 0.0f;
  }
  // About 15.6 noise patterns a second.
  const float t = mfGrainT + std::max(afFrameTime, 0.0f) * 49.0f / 3.14159265f;
  if ((int)t != (int)mfGrainT)
    RandomizeGrainTransform();
  mfGrainT = std::fmod(t, 128.0f);
}

void cPostEffect_ToneMap::RenderEffect(const PostEffectRenderCtx &ctx) {
  // Bloom levels first (own targets), then one fullscreen pass: sample the
  // HDR pogo input, add the bloom, apply the HPL3 tone curve, sRGB, gamma and
  // grading, write the pogo output. The composite handles the pogo toggle /
  // barriers around this call.
  const bool bBloom = mbBloomActive && RenderBloom(ctx);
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
  mpToneMapType->m_program.bindPipeline(&mpGraphics->device, ctx.cmd, kHash,
                                        "PostEffect_ToneMap", pipelineDesc);

  auto samplerDesc = mpGraphics->resolve_filter_descriptor(
      eTextureWrap_ClampToEdge, eTextureWrap_ClampToEdge,
      eTextureWrap_ClampToEdge, eTextureFilter_Bilinear);
  auto noiseSamplerDesc = mpGraphics->resolve_filter_descriptor(
      eTextureWrap_Repeat, eTextureWrap_Repeat, eTextureWrap_Repeat,
      eTextureFilter_Bilinear);
  Image *pNoiseImage = mpToneMapType->m_noiseImage.Get();
  cTexture *pNoise = pNoiseImage ? pNoiseImage->GetTexture() : nullptr;
  const bool bGrain = mbFilmGrainActive && pNoise;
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
    RIProgram::DescriptorBinding bindings[9] = {};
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
    // Bloom levels; the scene stands in when bloom is off (not sampled).
    for (int i = 0; i < kBloomLevels; ++i) {
      static const char *kNames[kBloomLevels] = {"blurMap0", "blurMap1", "blurMap2"};
      bindings[bindingCount].descriptor =
          bBloom ? m_bloomLevels[i].descriptor() : ctx.inputSrv;
      bindings[bindingCount].handle = DescriptorBindingID::Create(kNames[i]);
      ++bindingCount;
    }
    bindings[bindingCount].descriptor = *noiseSamplerDesc;
    bindings[bindingCount++].handle = DescriptorBindingID::Create("noiseSampler");
    // Without the texture the scene stands in (not sampled).
    bindings[bindingCount].descriptor = pNoise ? pNoise->descriptor() : ctx.inputSrv;
    bindings[bindingCount++].handle = DescriptorBindingID::Create("noiseMap");
    mpToneMapType->m_program.bindDescriptors(&mpGraphics->device, ctx.cmd,
                                             ctx.frameIndex, bindings,
                                             bindingCount);
  }

  ToneMapPushConstants pc{};
  pc.inputScale = toneMapInputScale(mfExposure, mfKey);
  pc.whiteNorm = toneMapWhiteNorm(mfWhiteCut, mfKey);
  pc.gamma = (mParams.mfGamma > 0.0f ? mParams.mfGamma : 1.0f) *
             Interface<cSettings>::Get()->display.gamma;
  pc.gradingWeight = bGrading ? 1.0f : 0.0f;
  pc.gradingBlend = bGrading ? mfGradingBlend : 0.0f;
  pc.useSRGB = mbSRGB ? 1.0f : 0.0f;
  pc.gammaCorrection = mScriptParams.mfGammaCorrection > 0.0f ? mScriptParams.mfGammaCorrection : 2.2f;
  pc.bloomEnabled = bBloom ? 1.0f : 0.0f;
  // Retail squares the tint colour (tint * cColor(r, g, b, 1)).
  pc.bloomTint[0] = mScriptParams.mBloomTint.r * mScriptParams.mBloomTint.r;
  pc.bloomTint[1] = mScriptParams.mBloomTint.g * mScriptParams.mBloomTint.g;
  pc.bloomTint[2] = mScriptParams.mBloomTint.b * mScriptParams.mBloomTint.b;
  pc.bloomTint[3] = mScriptParams.mBloomTint.a;
  // Level weights from BloomWidth, as retail: narrow widths fade out the
  // coarse levels; (1,1,1) at the default 128. BloomFalloff is unused.
  auto sizeWeight = [&](float lo) {
    const float t = std::clamp((mScriptParams.mfBloomWidth - lo) / lo, 0.0f, 1.0f);
    return t * t;
  };
  pc.sizeWeight[0] = sizeWeight(4.0f);
  pc.sizeWeight[1] = sizeWeight(8.0f);
  pc.sizeWeight[2] = sizeWeight(16.0f);
  pc.sizeWeight[3] = kRetailSceneBufferScale;
  if (bGrain) {
    UpdateFilmGrain(ctx.frameTime);
    // Retail uses the width for both axes.
    const float scale = (float)ctx.width / (float)std::max<uint32_t>(pNoise->width, 1u);
    float *transforms[2] = {pc.noiseTransform0, pc.noiseTransform1};
    for (int i = 0; i < 2; ++i) {
      transforms[i][0] = m_grainTransform[i][0];
      transforms[i][1] = m_grainTransform[i][1];
      transforms[i][2] = m_grainTransform[i][2] * scale;
      transforms[i][3] = m_grainTransform[i][3] * scale;
    }
    pc.noiseBlend = mfGrainT - std::floor(mfGrainT);
    // Less grain at a higher exposure.
    const float s = std::sqrt(0.375f + 0.125f * std::exp2(mfExposure));
    pc.noiseStrength = std::max(
        mScriptParams.mfFilmGrainIntensity * (3.51f + (1.13f - 3.51f) * s), -1.0f);
    pc.invScreenSize[0] = 1.0f / (float)ctx.width;
    pc.invScreenSize[1] = 1.0f / (float)ctx.height;
  }
  ctx.cmd->vk_d3d12_setPushConstants(
      &mpGraphics->device, mpToneMapType->m_program, 0, sizeof(pc), &pc);

  ctx.cmd->draw(&mpGraphics->device, 3, 1, 0, 0);
  ctx.cmd->vk_d3d12_endRendering(&mpGraphics->device);
  ctx.cmd->mtl_endRecording(&mpGraphics->device);
}

} // namespace hpl
