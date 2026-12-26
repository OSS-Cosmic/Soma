#include "LuxScreenLightPass.h"

#include "graphics/Graphics.h"
#include "graphics/PostEffectHelpers.h"
#include "graphics/RIBarrier.h"
#include "graphics/RIProgramHelpers.h"
#include "graphics/RIRenderer.h"
#include "graphics/Texture.h"
#include "resources/Resources.h"
#include "resources/TextureManager.h"
#include "system/Hasher.h"
#include "system/Trace.h"

namespace {
// Enough to tell one side of the screen from the other, too few for text.
const uint32_t kLongSide = 8;
const RI_Format_e kLightFormat = RI_FORMAT_RGBA16_SFLOAT;

// Mirrors ScreenLightDownsamplePC in gui_screen_light_downsample.frag.slang.
struct cPushConstants {
  float mvTargetTexel[2];
  float mvPad[2];
};
} // namespace

//-----------------------------------------------------------------------

bool cLuxScreenLightTarget::Create(uint32_t alSourceWidth,
                                   uint32_t alSourceHeight) {
  cGraphics *pGraphics = Interface<cGraphics>::Get();
  const float fScale =
      (float)kLongSide / (float)std::max({alSourceWidth, alSourceHeight, 1u});
  mlWidth = std::max(1u, (uint32_t)((float)alSourceWidth * fScale + 0.5f));
  mlHeight = std::max(1u, (uint32_t)((float)alSourceHeight * fScale + 0.5f));

  cTexture texture;
  RITextureDesc desc = {};
  desc.type = RI_TEXTURE_2D;
  desc.format = kLightFormat;
  desc.width = mlWidth;
  desc.height = mlHeight;
  desc.usage = RI_USAGE_SHADER_RESOURCE | RI_USAGE_COLOR_ATTACHMENT;
  texture.handle = RITexture::create(&pGraphics->device, desc);
  if (texture.handle.isEmpty())
    return false;

  RITextureViewDesc viewDesc = {};
  viewDesc.viewType = RI_VIEWTYPE_SHADER_RESOURCE_2D;
  viewDesc.format = kLightFormat;
  viewDesc.mipNum = 1;
  viewDesc.layerNum = 1;
  texture.view =
      RITextureView::create(&pGraphics->device, &texture.handle, viewDesc);
  viewDesc.viewType = RI_VIEWTYPE_COLOR_ATTACHMENT;
  RITextureView attachmentView =
      RITextureView::create(&pGraphics->device, &texture.handle, viewDesc);
  if (attachmentView.isEmpty())
    return false; // texture's destructor frees the rest
  mAttachmentView =
      RISharedPointer<RITextureView>(&pGraphics->device, attachmentView);
  if (texture.view.isEmpty())
    return false;

  texture.handle.setDebugObjectName(&pGraphics->device, "PropScreenLight");
  texture.width = (uint16_t)mlWidth;
  texture.height = (uint16_t)mlHeight;
  texture.depth = 1;
  texture.mipNum = 1;
  texture.format = kLightFormat;

  Image::SingleImage single = {};
  single.image = std::move(texture);
  mpImage = AdoptStandaloneImage(new Image(std::move(single)));
  Interface<cEngine>::Get()
      ->GetResources()
      ->GetTextureManager()
      ->RegisterRuntimeImage(mpImage.Get());
  mbWritten = false;
  return true;
}

void cLuxScreenLightTarget::Defer() {
  cGraphics *pGraphics = Interface<cGraphics>::Get();
  if (mpImage.Get())
    pGraphics->graphicsDefer.push(PinResource(mpImage.Get()));
  if (mAttachmentView.isEmpty() == false)
    pGraphics->graphicsDefer.push(mAttachmentView);
}

//-----------------------------------------------------------------------

cLuxScreenLightPass::cLuxScreenLightPass() {
  LoadSlangGraphics(&Interface<cGraphics>::Get()->device, mProgram,
                    Interface<cEngine>::Get()->GetResources(),
                    "posteffect_fullscreen.vert",
                    "gui_screen_light_downsample.frag");
}

cLuxScreenLightPass::~cLuxScreenLightPass() {
  mProgram.dispose(&Interface<cGraphics>::Get()->device);
}

//-----------------------------------------------------------------------

void cLuxScreenLightPass::Render(Image *apSource,
                                 cLuxScreenLightTarget &aTarget) {
  cTexture *pSource = apSource ? apSource->GetTexture() : NULL;
  cTexture *pTarget =
      aTarget.mpImage.Get() ? aTarget.mpImage->GetTexture() : NULL;
  if (pSource == NULL || pTarget == NULL || aTarget.mAttachmentView.isEmpty())
    return;
  cGraphics *pGraphics = Interface<cGraphics>::Get();
  auto *pCmd = &pGraphics->primary.cmds[0];

  RITextureBarrier toTarget(
      &pTarget->handle,
      aTarget.mbWritten ? RI_RESOURCE_STATE_SHADER_RESOURCE
                        : RI_RESOURCE_STATE_UNDEFINED,
      RI_RESOURCE_STATE_RENDER_TARGET,
      aTarget.mbWritten ? RI_STAGE_ALL_SHADER : RI_STAGE_NONE, RI_STAGE_NONE);
  pCmd->vk_d3d12_textureBarrier(toTarget);

  RIRenderingAttachment color = {};
  color.view = *aTarget.mAttachmentView;
  color.loadOp = RI_ATTACHMENT_LOAD_OP_DONT_CARE;
  color.storeOp = RI_ATTACHMENT_STORE_OP_STORE;
  RIBeginRenderingDesc beginDesc = {};
  beginDesc.renderArea.width = aTarget.mlWidth;
  beginDesc.renderArea.height = aTarget.mlHeight;
  beginDesc.colorCount = 1;
  beginDesc.colors = &color;
  pCmd->vk_d3d12_beginRendering(&pGraphics->device, beginDesc);
  pCmd->mtl_beginRecording(&pGraphics->device, beginDesc);

  RIViewport viewport = {};
  viewport.y = (float)aTarget.mlHeight;
  viewport.width = (float)aTarget.mlWidth;
  viewport.height = -(float)aTarget.mlHeight;
  viewport.depthMax = 1.0f;
  pCmd->setViewport(&pGraphics->device, viewport);
  RIRect scissor = {};
  scissor.width = aTarget.mlWidth;
  scissor.height = aTarget.mlHeight;
  pCmd->setScissor(&pGraphics->device, scissor);

  mProgram.bindPipeline(&pGraphics->device, pCmd,
                        hash_u32(HASH_INITIAL_VALUE, 0u), "PropScreenLight",
                        MakePostEffectPipelineDesc(kLightFormat, false));

  auto samplerDesc = pGraphics->resolve_filter_descriptor(
      eTextureWrap_ClampToEdge, eTextureWrap_ClampToEdge,
      eTextureWrap_ClampToEdge, eTextureFilter_Bilinear);
  RIProgram::DescriptorBinding bindings[2] = {};
  bindings[0].descriptor = *samplerDesc;
  bindings[0].handle = DescriptorBindingID::Create("inputSampler");
  bindings[1].descriptor = pSource->descriptor();
  bindings[1].handle = DescriptorBindingID::Create("sourceInput");
  mProgram.bindDescriptors(&pGraphics->device, pCmd,
                           (uint32_t)pGraphics->frameIndex, bindings, 2);

  cPushConstants pc = {};
  pc.mvTargetTexel[0] = 1.0f / (float)aTarget.mlWidth;
  pc.mvTargetTexel[1] = 1.0f / (float)aTarget.mlHeight;
  pCmd->vk_d3d12_setPushConstants(&pGraphics->device, mProgram, 0, sizeof(pc),
                                  &pc);
  pCmd->draw(&pGraphics->device, 3, 1, 0, 0);
  pCmd->vk_d3d12_endRendering(&pGraphics->device);
  pCmd->mtl_endRecording(&pGraphics->device);

  RITextureBarrier toSampled(&pTarget->handle, RI_RESOURCE_STATE_RENDER_TARGET,
                             RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_NONE,
                             RI_STAGE_ALL_SHADER);
  pCmd->vk_d3d12_textureBarrier(toSampled);
  aTarget.mbWritten = true;
}
