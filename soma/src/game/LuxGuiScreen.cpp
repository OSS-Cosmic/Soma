#include "LuxGuiScreen.h"
#include "system/Trace.h"

#include "LuxEntity.h"
#include "LuxMap.h"

#include "graphics/Graphics.h"
#include "graphics/Material.h"
#include "graphics/RIBarrier.h"
#include "graphics/RIRenderer.h"
#include "graphics/RITextureView.h"
#include "graphics/Renderer.h"
#include "graphics/SubMesh.h"
#include "graphics/Texture.h"
#include "graphics/VertexBuffer.h"
#include "gui/Gui.h"
#include "gui/GuiGfxElement.h"
#include "gui/GuiSet.h"
#include "resources/MaterialManager.h"
#include "resources/Resources.h"
#include "resources/TextureManager.h"
#include "scene/LightArea.h"
#include "scene/MeshEntity.h"
#include "scene/SubMeshEntity.h"
#include "scene/World.h"

#include <cstdlib>
#include <variant>

namespace {
// Retail mlGuiSetTextureDimension: the largest screen texture.
const float kMaxTextureSize = 1024.0f;
// The screen texture is written as plain bytes (the GUI draws in gamma
// space) and sampled through an sRGB view, like any other diffuse texture.
const RI_Format_e kTargetFormat = RI_FORMAT_RGBA8_UNORM;
const RI_Format_e kSampledFormat = RI_FORMAT_RGBA8_SRGB;
// The fade quad sits in front of everything the OnGui drew
// (cLuxGuiHandler::CreateGuiSet sets the virtual z range to +-1024).
const float kFadeZ = 1000.0f;

///////////////////////////
// Screen light
// How much brighter than its on-screen radiance a screen lights the room. The
// physical value (1) is too dim next to the lights SOMA placed at its screens.
const float kLightGain = 16.0f;
// Clear of the glass, so the screen does not shadow its own light.
const float kLightOffset = 0.01f;
// Reach, in screen diagonals, and its limits in metres.
const float kLightReachDiagonals = 4.0f;
const float kLightMinReach = 1.0f;
const float kLightMaxReach = 3.0f;
// Barn doors: full light within this angle of the screen's normal, then a fade to
// nothing near its plane, where a bare panel stops at a hard line. The shorter the
// flaps (in short sides of the screen), the wider the fade.
const float kLightFlapAngle = cMath::ToRad(30.0f);
const float kLightFlapLength = 0.3f;
// Darker offline screens emit nothing worth a light.
const float kLightMinOffline = 0.02f;
// kSceneRadianceUnit in soma/slang/Constants.h: a white texel shows 1 / this.
const float kSceneRadianceUnit = 2.5f;

// HPL_SCREEN_LIGHTS scales the screen lights; 0 turns them off.
float ScreenLightScale() {
  static const float fScale = [] {
    const char *pEnv = std::getenv("HPL_SCREEN_LIGHTS");
    return pEnv ? std::max((float)std::atof(pEnv), 0.0f) : 1.0f;
  }();
  return fScale;
}
} // namespace

//-----------------------------------------------------------------------

cLuxGuiScreen::cLuxGuiScreen(const tString &asSubMesh, const cColor &aColorMul,
                             const cColor &aClearColor,
                             const cColor &aOfflineColor,
                             const cVector2f &avScreenSize)
    : msSubMesh(asSubMesh), mColorMul(aColorMul), mClearColor(aClearColor),
      mOfflineColor(aOfflineColor), mvScreenSize(avScreenSize), mfFade(1),
      mfFadeSpeed(0), mbVisible(true), mlWidth(0), mlHeight(0),
      mbTargetWritten(false), mpFadeGfx(NULL), mbReleaseImmediately(false) {}

cLuxGuiScreen::~cLuxGuiScreen() {
  if (mpFadeGfx)
    Interface<cEngine>::Get()->GetGui()->DestroyGfx(mpFadeGfx);
  // In-flight frames may still sample the screen texture or draw with the
  // material: keep them (and the attachment view) alive until those retire.
  cGraphics *pGraphics = Interface<cGraphics>::Get();
  if (mbReleaseImmediately)
    return; // handles and the view's shared pointer release here
  if (mpMaterial.Get())
    pGraphics->graphicsDefer.push(PinResource(mpMaterial.Get()));
  if (mpImage.Get())
    pGraphics->graphicsDefer.push(PinResource(mpImage.Get()));
  if (mAttachmentView.isEmpty() == false)
    pGraphics->graphicsDefer.push(mAttachmentView);
  mLightTarget.Defer();
}

//-----------------------------------------------------------------------

cSubMeshEntity *cLuxGuiScreen::GetSubMesh(iLuxEntity *apEntity) {
  cMeshEntity *pMesh = apEntity ? apEntity->GetMeshEntity() : NULL;
  return pMesh ? pMesh->GetSubMeshEntityName(msSubMesh) : NULL;
}

bool cLuxGuiScreen::CreateTarget() {
  cGraphics *pGraphics = Interface<cGraphics>::Get();
  cVector2f vSize = mvScreenSize;
  if (vSize.x <= 0 || vSize.y <= 0)
    vSize = cVector2f(512.0f);
  const float fScale =
      std::min(1.0f, kMaxTextureSize / std::max(vSize.x, vSize.y));
  mlWidth = (uint32_t)std::max(1.0f, std::floor(vSize.x * fScale + 0.5f));
  mlHeight = (uint32_t)std::max(1.0f, std::floor(vSize.y * fScale + 0.5f));

  cTexture texture;
  RITextureDesc desc = {};
  desc.type = RI_TEXTURE_2D;
  desc.format = kTargetFormat;
  desc.width = mlWidth;
  desc.height = mlHeight;
  desc.usage = RI_USAGE_SHADER_RESOURCE | RI_USAGE_COLOR_ATTACHMENT;
  RITextureClearValue clear = {};
  clear.color[0] = mClearColor.r;
  clear.color[1] = mClearColor.g;
  clear.color[2] = mClearColor.b;
  clear.color[3] = mClearColor.a;
  desc.clearValue = clear;
  texture.handle = RITexture::create(&pGraphics->device, desc);
  if (texture.handle.isEmpty()) {
    HPL_Error("Game", false, "Prop screen: could not create %ux%u screen texture", mlWidth,
          mlHeight);
    return false;
  }

  RITextureViewDesc viewDesc = {};
  viewDesc.viewType = RI_VIEWTYPE_SHADER_RESOURCE_2D;
  viewDesc.format = kSampledFormat;
  viewDesc.mipNum = 1;
  viewDesc.layerNum = 1;
  texture.view =
      RITextureView::create(&pGraphics->device, &texture.handle, viewDesc);

  viewDesc.viewType = RI_VIEWTYPE_COLOR_ATTACHMENT;
  viewDesc.format = kTargetFormat;
  RITextureView attachmentView =
      RITextureView::create(&pGraphics->device, &texture.handle, viewDesc);
  if (texture.view.isEmpty() || attachmentView.isEmpty()) {
    HPL_Error("Game", false, "Prop screen: could not create screen texture views");
    if (attachmentView.isEmpty() == false)
      pGraphics->graphicsDefer.push(
          RISharedPointer<RITextureView>(&pGraphics->device, attachmentView));
    return false; // texture's destructor frees the rest
  }
  texture.handle.setDebugObjectName(&pGraphics->device, "PropScreen");
  texture.width = (uint16_t)mlWidth;
  texture.height = (uint16_t)mlHeight;
  texture.depth = 1;
  texture.mipNum = 1;
  texture.format = kSampledFormat;

  Image::SingleImage single = {};
  single.image = std::move(texture);
  mpImage = AdoptStandaloneImage(new Image(std::move(single)));
  Interface<cEngine>::Get()->GetResources()->GetTextureManager()->RegisterRuntimeImage(
      mpImage.Get());
  mAttachmentView =
      RISharedPointer<RITextureView>(&pGraphics->device, attachmentView);
  mbTargetWritten = false;
  return true;
}

//-----------------------------------------------------------------------

bool cLuxGuiScreen::Setup(iLuxEntity *apEntity) {
  cSubMeshEntity *pSubMesh = GetSubMesh(apEntity);
  if (pSubMesh == NULL) {
    HPL_Error("Game", false, "Could not find submesh '%s' for screen in '%s'", msSubMesh.c_str(),
          apEntity ? apEntity->GetName().c_str() : "?");
    return false;
  }
  cMaterial *pSource = pSubMesh->GetMaterial();
  if (pSource == NULL)
    return false;
  if (mpImage.Get() == NULL && CreateTarget() == false)
    return false;

  ///////////////////////////
  // Per-screen copy of the submesh's material, diffuse = screen texture.
  if (mpMaterial.Get() == NULL) {
    cMaterialManager *pMatMgr =
        Interface<cEngine>::Get()->GetResources()->GetMaterialManager();
    tString sName = "PropScreen_" + apEntity->GetName() + "_" + msSubMesh;
    mpMaterial = pMatMgr->CreateCustomMaterial(sName, pSource->GetMaterialID());
    cMaterial *pMat = mpMaterial.Get();
    pMat->Data() = pSource->Data();
    // Retail draws the GUI unlit: a dark room must not dim it, only its glass.
    if (auto *pTrans = std::get_if<MaterialTranslucent>(&pMat->Data()))
      pTrans->m_selfLitDiffuse = true;
    pMat->SetBlendMode(pSource->GetBlendMode());
    pMat->SetDepthTest(pSource->GetDepthTest());
    pMat->setTextureWrap(eTextureWrap_ClampToEdge);
    pMat->setTextureFilter(pSource->GetTextureFilter());
    pMat->SetTextureAnisotropy(pSource->GetTextureAnisotropy());
    if (SharedResourceHandle<Image> *pSlot =
            pMat->SlotForTexture(eMaterialTexture_Diffuse))
      *pSlot = mpImage;
    // Solid screens: also emissive, so the GUI is not shaded (retail draws it
    // unlit).
    if (SharedResourceHandle<Image> *pSlot =
            pMat->SlotForTexture(eMaterialTexture_Illumination))
      *pSlot = mpImage;
    pMat->IncreaseGeneration();
  }
  pSubMesh->SetCustomMaterial(mpMaterial, false);
  pSubMesh->SetIlluminationAmount(1.0f);
  mbHasLight = SetupLight(apEntity, pSubMesh);
  return true;
}

void cLuxGuiScreen::Restore(iLuxEntity *apEntity) {
  DestroyLight();
  if (cSubMeshEntity *pSubMesh = GetSubMesh(apEntity)) {
    pSubMesh->SetGiEmissionMul(1.0f);
    if (pSubMesh->GetMaterial() == mpMaterial.Get())
      pSubMesh->SetCustomMaterial(SharedResourceHandle<cMaterial>(), false);
  }
}

//-----------------------------------------------------------------------

bool cLuxGuiScreen::SetupLight(iLuxEntity *apEntity,
                               cSubMeshEntity *apSubMesh) {
  if (ScreenLightScale() <= 0)
    return false;
  cVertexBuffer *pVtx =
      apSubMesh->GetSubMesh() ? apSubMesh->GetSubMesh()->GetVertexBuffer() : NULL;
  if (pVtx == NULL)
    return false;
  const float *pNormals = pVtx->GetFloatArray(eVertexBufferElement_Normal);
  if (LuxFitScreenRect(
          pVtx->GetFloatArray(eVertexBufferElement_Position),
          pVtx->GetElementNum(eVertexBufferElement_Position),
          pVtx->GetFloatArray(eVertexBufferElement_Texture0),
          pVtx->GetElementNum(eVertexBufferElement_Texture0), pNormals,
          pNormals ? pVtx->GetElementNum(eVertexBufferElement_Normal) : 0,
          pVtx->GetIndices(), pVtx->GetIndexNum(), mLightRect) == false) {
    HPL_Warning("Game", false, "Prop screen: no light for '%s', submesh '%s' is not a usable rectangle",
                apEntity->GetName().c_str(), msSubMesh.c_str());
    return false;
  }
  if (mLightTarget.mpImage.Get() == NULL &&
      mLightTarget.Create(mlWidth, mlHeight) == false) {
    HPL_Error("Game", false, "Prop screen: could not create the light texture for '%s'",
              apEntity->GetName().c_str());
    return false;
  }
  return true;
}

// Not at setup: scripts make their screens while the map is still loading, and
// it has no world to put a light in until that is done.
void cLuxGuiScreen::CreateLight(iLuxEntity *apEntity) {
  mpLightWorld = apEntity->GetMap() ? apEntity->GetMap()->GetWorld() : NULL;
  if (mpLightWorld == NULL)
    return;
  mpLight = mpLightWorld->CreateLightArea(
      "PropScreenLight_" + cString::ToString(apEntity->GetID()), false);
  mpLight->SetIsSaved(false); // made again with the screen
  mpLight->SetDiffuseColor(cColor(1, 1));
  mpLight->SetCastShadows(true);
  // The light adopts this reference and would free the image through the texture
  // manager, which does not own it: mLightTarget must outlive the light (Restore).
  mLightTarget.mpImage->AddReference();
  mpLight->SetGoboTexture(mLightTarget.mpImage.Get());
  mpLight->SetVisible(false); // until UpdateLight has placed and textured it
  mbLightPlaced = false;
  mbLightDirty = mbTargetWritten;
}

void cLuxGuiScreen::DestroyLight() {
  if (mpLight)
    mpLightWorld->DestroyLight(mpLight);
  mpLight = NULL;
  mpLightWorld = NULL;
}

void cLuxGuiScreen::UpdateLight(iLuxEntity *apEntity,
                                cLuxScreenLightPass &aPass) {
  if (mbHasLight == false)
    return;
  if (mpLight == NULL)
    CreateLight(apEntity);
  if (mpLight == NULL)
    return;
  cSubMeshEntity *pSubMesh = GetSubMesh(apEntity);

  ///////////////////////////
  // On while the screen can be seen to glow.
  const float fOffline =
      std::max({mOfflineColor.r, mOfflineColor.g, mOfflineColor.b});
  const bool bLit = pSubMesh && mbTargetWritten && apEntity->IsActive() &&
                    pSubMesh->IsVisible() &&
                    (mbVisible || fOffline > kLightMinOffline);

  ///////////////////////////
  // Every other frame is plenty for a blurred glow; the ID spreads the screens
  // over both. The first time cannot wait.
  const bool bTurn =
      ((iRenderer::GetRenderFrameCount() + apEntity->GetID()) & 1) == 0;
  if (bLit && mbLightDirty && (bTurn || mLightTarget.mbWritten == false)) {
    aPass.Render(mpImage.Get(), mLightTarget);
    mbLightDirty = false;
  }

  const bool bOn = bLit && mLightTarget.mbWritten;
  if (mpLight->IsVisible() != bOn)
    mpLight->SetVisible(bOn);
  // The light replaces the glow GI would gather from the screen itself.
  if (pSubMesh)
    pSubMesh->SetGiEmissionMul(bOn ? 0.0f : 1.0f);
  if (bOn == false)
    return;

  ///////////////////////////
  // Placement: +X out of the screen, +Y along its width, +Z along its height.
  const cMatrixf &mtxSubMesh = pSubMesh->GetWorldMatrix();
  if (mbLightPlaced && mtxSubMesh == m_mtxLightSubMesh)
    return;
  mbLightPlaced = true;
  m_mtxLightSubMesh = mtxSubMesh;

  const cLuxScreenRect &r = mLightRect;
  const cMatrixf mtxRect(
      r.mvNormal[0], r.mvRight[0], r.mvUp[0], r.mvCenter[0],
      r.mvNormal[1], r.mvRight[1], r.mvUp[1], r.mvCenter[1],
      r.mvNormal[2], r.mvRight[2], r.mvUp[2], r.mvCenter[2], 0, 0, 0, 1);
  cMatrixf mtxLight = cMath::MatrixMul(mtxSubMesh, mtxRect);
  auto axis = [&mtxLight](int alCol) {
    return cVector3f(mtxLight.m[0][alCol], mtxLight.m[1][alCol],
                     mtxLight.m[2][alCol]);
  };
  cVector3f vNormal = axis(0);
  vNormal.Normalize();
  for (int i = 0; i < 3; ++i)
    mtxLight.m[i][3] += vNormal.v[i] * kLightOffset;

  // The renderer applies the matrix's scale to the size; the intensity is
  // spread over the area, so the light a panel gives off (radiance * area)
  // takes the area squared.
  const float fWidth = r.mfWidth * axis(1).Length();
  const float fHeight = r.mfHeight * axis(2).Length();
  const float fArea = fWidth * fHeight;
  mpLight->SetWidth(r.mfWidth);
  mpLight->SetHeight(r.mfHeight);
  mpLight->SetBarnDoorAngle(kLightFlapAngle);
  // Not scaled by the matrix, unlike the size.
  mpLight->SetBarnDoorLength(std::min(fWidth, fHeight) * kLightFlapLength);
  mpLight->SetRadius(cMath::Clamp(
      std::sqrt(fWidth * fWidth + fHeight * fHeight) * kLightReachDiagonals,
      kLightMinReach, kLightMaxReach));
  mpLight->SetIntensity(fArea * fArea / kSceneRadianceUnit * kLightGain *
                        ScreenLightScale());
  mpLight->SetMatrix(mtxLight);
}

//-----------------------------------------------------------------------

void cLuxGuiScreen::FadeIn(float afTime) {
  mbVisible = true;
  if (afTime > 0)
    mfFadeSpeed = 1.0f / afTime;
  else {
    mfFade = 1;
    mfFadeSpeed = 0;
  }
}

void cLuxGuiScreen::FadeOut(float afTime) {
  if (afTime > 0)
    mfFadeSpeed = -1.0f / afTime;
  else {
    mfFade = 0;
    mfFadeSpeed = 0;
    mbVisible = false;
  }
}

bool cLuxGuiScreen::UpdateFade(float afTimeStep) {
  if (mfFadeSpeed == 0)
    return false;
  mfFade += mfFadeSpeed * afTimeStep;
  if (mfFade >= 1) {
    mfFade = 1;
    mfFadeSpeed = 0;
  } else if (mfFade <= 0) {
    mfFade = 0;
    mfFadeSpeed = 0;
    mbVisible = false;
  }
  return true;
}

//-----------------------------------------------------------------------

void cLuxGuiScreen::Render(cGuiSet *apSet) {
  if (mpImage.Get() == NULL || mAttachmentView.isEmpty())
    return;
  cTexture *pTexture = mpImage->GetTexture();
  if (pTexture == NULL)
    return;
  cGraphics *pGraphics = Interface<cGraphics>::Get();
  auto *pCmd = &pGraphics->primary.cmds[0];

  ///////////////////////////
  // Fade: retail mixes the offline colour over the GUI with
  // alpha = visible ? 1 - fade^2 : 1 (cGuiSetEntity::GetFadeColor).
  const float fFadeAlpha = mbVisible ? 1.0f - mfFade * mfFade : 1.0f;
  if (fFadeAlpha > 0) {
    if (mpFadeGfx == NULL)
      mpFadeGfx = Interface<cEngine>::Get()->GetGui()->CreateGfxFilledRect(
          cColor(1, 1), eGuiMaterial_Alpha, false);
    apSet->DrawGfx(
        mpFadeGfx, cVector3f(0, 0, kFadeZ), apSet->GetVirtualSize(),
        cColor(mOfflineColor.r, mOfflineColor.g, mOfflineColor.b, fFadeAlpha));
  }

  RITextureBarrier toTarget(
      &pTexture->handle,
      mbTargetWritten ? RI_RESOURCE_STATE_SHADER_RESOURCE
                      : RI_RESOURCE_STATE_UNDEFINED,
      RI_RESOURCE_STATE_RENDER_TARGET,
      mbTargetWritten ? RI_STAGE_ALL_SHADER : RI_STAGE_NONE, RI_STAGE_NONE);
  pCmd->vk_d3d12_textureBarrier(toTarget);

  RIRenderingAttachment color = {};
  color.view = *mAttachmentView;
  color.loadOp = RI_ATTACHMENT_LOAD_OP_CLEAR;
  color.storeOp = RI_ATTACHMENT_STORE_OP_STORE;
  color.clearValue.color[0] = mClearColor.r;
  color.clearValue.color[1] = mClearColor.g;
  color.clearValue.color[2] = mClearColor.b;
  color.clearValue.color[3] = 1.0f;
  RIBeginRenderingDesc beginDesc = {};
  beginDesc.renderArea.width = mlWidth;
  beginDesc.renderArea.height = mlHeight;
  beginDesc.colorCount = 1;
  beginDesc.colors = &color;
  pCmd->vk_d3d12_beginRendering(&pGraphics->device, beginDesc);
  pCmd->mtl_beginRecording(&pGraphics->device, beginDesc);

  GuiRenderTarget target;
  target.mlWidth = mlWidth;
  target.mlHeight = mlHeight;
  target.mFormat = kTargetFormat;
  apSet->Render(NULL, NULL, &target);

  pCmd->vk_d3d12_endRendering(&pGraphics->device);
  pCmd->mtl_endRecording(&pGraphics->device);

  RITextureBarrier toSampled(&pTexture->handle, RI_RESOURCE_STATE_RENDER_TARGET,
                             RI_RESOURCE_STATE_SHADER_RESOURCE, RI_STAGE_NONE,
                             RI_STAGE_ALL_SHADER);
  pCmd->vk_d3d12_textureBarrier(toSampled);
  mbTargetWritten = true;
  mbLightDirty = true;
}

//-----------------------------------------------------------------------

bool cLuxGuiScreen::WasRenderedLastFrame(iLuxEntity *apEntity) {
  cSubMeshEntity *pSubMesh = GetSubMesh(apEntity);
  if (pSubMesh == NULL)
    return false;
  // The counter steps once per rendered frame; OnDraw runs before this frame's
  // render.
  return iRenderer::GetRenderFrameCount() - pSubMesh->GetRenderFrameCount() <=
         1;
}

//-----------------------------------------------------------------------

void cLuxGuiScreen::SetWatchVisibility(iLuxEntity *apEntity, bool abX) {
  cSubMeshEntity *pSubMesh = GetSubMesh(apEntity);
  if (pSubMesh == NULL || pSubMesh->GetWatchVisibility() == abX)
    return;
  pSubMesh->SetWatchVisibility(abX);
  // Seen until the renderer has had a frame to say otherwise.
  pSubMesh->SetSeenFrameCount(iRenderer::GetRenderFrameCount());
}

bool cLuxGuiScreen::MayBeSeen(iLuxEntity *apEntity) {
  cSubMeshEntity *pSubMesh = GetSubMesh(apEntity);
  return pSubMesh == NULL || pSubMesh->GetWatchVisibility() == false ||
         iRenderer::GetRenderFrameCount() - pSubMesh->GetSeenFrameCount() <= 1;
}

//-----------------------------------------------------------------------

bool cLuxGuiScreen::GetLocalGuiPosition(iLuxEntity *apEntity,
                                        const cVector3f &avStart,
                                        const cVector3f &avEnd,
                                        cVector2f &avOutPos) {
  cSubMeshEntity *pSubMesh = GetSubMesh(apEntity);
  cVertexBuffer *pVtx = pSubMesh && pSubMesh->GetSubMesh()
                            ? pSubMesh->GetSubMesh()->GetVertexBuffer()
                            : NULL;
  if (pVtx == NULL)
    return false;
  const float *pPos = pVtx->GetFloatArray(eVertexBufferElement_Position);
  const float *pUv = pVtx->GetFloatArray(eVertexBufferElement_Texture0);
  unsigned int *pIdx = pVtx->GetIndices();
  if (pPos == NULL || pUv == NULL || pIdx == NULL)
    return false;

  cMatrixf mtxInv = cMath::MatrixInverse(pSubMesh->GetWorldMatrix());
  cVector3f vHit;
  float fT = 0;
  int lTri = -1;
  if (cMath::CheckLineTriVertexBufferIntersection(
          avStart, avEnd, mtxInv, pVtx, &vHit, &fT, &lTri, false) == false ||
      lTri < 0) {
    return false;
  }

  ///////////////////////////
  // Barycentric weights of the local hit point, then the texture coordinate.
  const int lPosStride = pVtx->GetElementNum(eVertexBufferElement_Position);
  const int lUvStride = pVtx->GetElementNum(eVertexBufferElement_Texture0);
  cVector3f vP[3];
  cVector2f vUv[3];
  for (int i = 0; i < 3; ++i) {
    const unsigned int lV =
        pIdx[lTri + i]; // lTri is the triangle's first index
    vP[i] = cVector3f(pPos[lV * lPosStride], pPos[lV * lPosStride + 1],
                      pPos[lV * lPosStride + 2]);
    vUv[i] = cVector2f(pUv[lV * lUvStride], pUv[lV * lUvStride + 1]);
  }
  const cVector3f vLocal = cMath::MatrixMul(mtxInv, vHit);
  const cVector3f v0 = vP[1] - vP[0], v1 = vP[2] - vP[0], v2 = vLocal - vP[0];
  const float d00 = cMath::Vector3Dot(v0, v0), d01 = cMath::Vector3Dot(v0, v1),
              d11 = cMath::Vector3Dot(v1, v1);
  const float d20 = cMath::Vector3Dot(v2, v0), d21 = cMath::Vector3Dot(v2, v1);
  const float fDenom = d00 * d11 - d01 * d01;
  if (std::abs(fDenom) < 1e-12f)
    return false;
  const float fV = (d11 * d20 - d01 * d21) / fDenom;
  const float fW = (d00 * d21 - d01 * d20) / fDenom;
  const float fU = 1.0f - fV - fW;
  const cVector2f vTex = vUv[0] * fU + vUv[1] * fV + vUv[2] * fW;
  avOutPos = cVector2f(vTex.x * mvScreenSize.x, vTex.y * mvScreenSize.y);
  return true;
}
