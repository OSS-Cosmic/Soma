#include "LuxGuiCameraTexture.h"

#include "LuxEntity.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"
#include "LuxStateArchive.h"

#include "graphics/Graphics.h"
#include "graphics/PostEffect.h"
#include "graphics/PostEffectComposite.h"
#include "graphics/PostEffect_ToneMap.h"
#include "graphics/RIRenderer.h"
#include "graphics/Renderer.h"
#include "graphics/RITextureView.h"
#include "graphics/Texture.h"
#include "gui/Gui.h"
#include "math/Math.h"
#include "resources/Resources.h"
#include "resources/TextureManager.h"
#include "scene/Camera.h"
#include "scene/Scene.h"
#include "scene/World.h"
#include "system/Platform.h"
#include "engine/Settings.h"

namespace {
// The tone map writes display-encoded bytes, which is what GUI textures hold.
const RI_Format_e kFormat = RI_FORMAT_RGBA8_UNORM;
} // namespace

//-----------------------------------------------------------------------

void cLuxGuiCameraTexture::cCameraSettings::SerializeState(cLuxStateArchive &ar)
{
	ar.Var("SizeX", mvSize.x);
	ar.Var("SizeY", mvSize.y);
	ar.Var("FrameRate", mlFrameRate);
	ar.Var("FOV", mfFOV);
	ar.Var("Near", mfNear);
	ar.Var("Far", mfFar);
	ar.Var("Attached", mlAttachedId);
	ar.Var("Matrix", m_mtxCamera);
}

//-----------------------------------------------------------------------

cLuxGuiCameraTexture::cLuxGuiCameraTexture(const tString& asName, cLuxMap* apMap, const cCameraSettings& aSettings) :
	msName(asName), mpMap(apMap), mSettings(aSettings), mpCamera(NULL), mpViewport(NULL),
	mpComposite(NULL), mpToneMap(NULL), mlLastRenderTime(0), mbReleaseImmediately(false)
{
	mSettings.mvSize.x = cMath::Clamp(mSettings.mvSize.x, 1, 4096);
	mSettings.mvSize.y = cMath::Clamp(mSettings.mvSize.y, 1, 4096);
	mSettings.mlFrameRate = cMath::Max(mSettings.mlFrameRate, 1);
	if(CreateTarget()==false) return;

	cGraphics* pGraphics = Interface<cGraphics>::Get();
	cScene* pScene = Interface<cEngine>::Get()->GetScene();

	mpCamera = pScene->CreateCamera(eCameraMoveMode_Fly);
	mpCamera->SetAspect((float)mSettings.mvSize.x / (float)mSettings.mvSize.y);
	mpCamera->SetRotateMode(eCameraRotateMode_Matrix);
	SetCameraSettings(mSettings.mfFOV, mSettings.mfNear, mSettings.mfFar);
	ApplyMatrix(mSettings.m_mtxCamera);

	// Before the game's viewport: the screens that show the picture are in it.
	mpViewport = pScene->CreateViewport(mpCamera, apMap->GetWorld(), true);
	mpViewport->SetActive(false);
	mpViewport->SetVisible(false);
	// A small, grainy picture: the second render of the world need not match the first.
	cRenderSettings* pRenderSettings = mpViewport->GetRenderSettings();
	pRenderSettings->mbSecondaryView = true;
	pRenderSettings->mQualityCap = GraphicsQualityFromPreset(eGraphicsPreset_VeryLow);

	mpComposite = pGraphics->CreatePostEffectComposite();
	mpViewport->SetPostEffectComposite(mpComposite);
	cPostEffectParams_ToneMap params;
	mpToneMap = pGraphics->CreatePostEffect(&params);
	mpComposite->AddPostEffect(mpToneMap, 0);

	cViewport::TargetView target = {};
	target.width = (uint32_t)mSettings.mvSize.x;
	target.height = (uint32_t)mSettings.mvSize.y;
	target.texture = mpImage->GetTexture()->handle;
	target.view = *mAttachmentView;
	target.format = kFormat;
	mpViewport->SetTarget(target);

	// The texture has no contents before the first delivery, so GUIs only get it then.
	mPostDeliveryHandler = EventHandler<const WorldDrawCtx&>([this](const WorldDrawCtx&) {
		mpViewport->SetVisible(false);
		Interface<cEngine>::Get()->GetGui()->SetSpecialTexture(msName, mpImage);
	});
	mPostDeliveryHandler.Connect(mpViewport->OnPostDelivery());
	Interface<cEngine>::Get()->GetGui()->SetSpecialTexture(msName, {});
}

cLuxGuiCameraTexture::~cLuxGuiCameraTexture()
{
	cGraphics* pGraphics = Interface<cGraphics>::Get();
	cScene* pScene = Interface<cEngine>::Get()->GetScene();
	Interface<cEngine>::Get()->GetGui()->RemoveSpecialTexture(msName);

	mPostDeliveryHandler.Disconnect();
	if(mpViewport) pScene->DestroyViewport(mpViewport);
	if(mpComposite) pGraphics->DestroyPostEffectComposite(mpComposite);
	if(mpToneMap) pGraphics->DestroyPostEffect(mpToneMap);
	if(mpCamera) pScene->DestroyCamera(mpCamera);

	if(mbReleaseImmediately) return;
	if(mpImage.Get()) pGraphics->graphicsDefer.push(PinResource(mpImage.Get()));
	if(mAttachmentView.isEmpty()==false) pGraphics->graphicsDefer.push(mAttachmentView);
}

//-----------------------------------------------------------------------

bool cLuxGuiCameraTexture::CreateTarget()
{
	cGraphics* pGraphics = Interface<cGraphics>::Get();

	cTexture texture;
	RITextureDesc desc = {};
	desc.type = RI_TEXTURE_2D;
	desc.format = kFormat;
	desc.width = (uint32_t)mSettings.mvSize.x;
	desc.height = (uint32_t)mSettings.mvSize.y;
	desc.usage = RI_USAGE_SHADER_RESOURCE | RI_USAGE_COLOR_ATTACHMENT;
	texture.handle = RITexture::create(&pGraphics->device, desc);
	if(texture.handle.isEmpty())
	{
		HPL_Error("Game", false, "Camera texture '%s': could not create a %dx%d texture", msName.c_str(), mSettings.mvSize.x, mSettings.mvSize.y);
		return false;
	}

	RITextureViewDesc viewDesc = {};
	viewDesc.viewType = RI_VIEWTYPE_SHADER_RESOURCE_2D;
	viewDesc.format = kFormat;
	viewDesc.mipNum = 1;
	viewDesc.layerNum = 1;
	texture.view = RITextureView::create(&pGraphics->device, &texture.handle, viewDesc);
	viewDesc.viewType = RI_VIEWTYPE_COLOR_ATTACHMENT;
	RITextureView attachmentView = RITextureView::create(&pGraphics->device, &texture.handle, viewDesc);
	if(attachmentView.isEmpty()==false)
		mAttachmentView = RISharedPointer<RITextureView>(&pGraphics->device, attachmentView);
	if(texture.view.isEmpty() || attachmentView.isEmpty())
	{
		HPL_Error("Game", false, "Camera texture '%s': could not create the texture views", msName.c_str());
		return false;
	}
	texture.handle.setDebugObjectName(&pGraphics->device, "CameraTexture");
	texture.width = (uint16_t)mSettings.mvSize.x;
	texture.height = (uint16_t)mSettings.mvSize.y;
	texture.depth = 1;
	texture.mipNum = 1;
	texture.format = kFormat;

	Image::SingleImage single = {};
	single.image = std::move(texture);
	mpImage = AdoptStandaloneImage(new Image(std::move(single)));
	Interface<cEngine>::Get()->GetResources()->GetTextureManager()->RegisterRuntimeImage(mpImage.Get());
	return true;
}

//-----------------------------------------------------------------------

void cLuxGuiCameraTexture::SetCameraSettings(float afFOV, float afNear, float afFar)
{
	mSettings.mfFOV = afFOV;
	mSettings.mfNear = afNear;
	mSettings.mfFar = afFar;
	if(mpCamera==NULL) return;
	mpCamera->SetFOV(afFOV);
	mpCamera->SetNearClipPlane(afNear);
	mpCamera->SetFarClipPlane(afFar);
}

void cLuxGuiCameraTexture::SetMatrix(const cMatrixf& a_mtxCamera)
{
	mSettings.mlAttachedId = -1;
	ApplyMatrix(a_mtxCamera);
}

void cLuxGuiCameraTexture::SetAttachedTo(iLuxEntity* apEntity)
{
	if(apEntity==NULL) return;
	mSettings.mlAttachedId = apEntity->GetID();
	if(iEntity3D* pAttach = apEntity->GetAttachEntity())
		ApplyMatrix(cMath::MatrixMul(pAttach->GetWorldMatrix(), cMath::MatrixRotateY(kPif)));
}

void cLuxGuiCameraTexture::ApplyMatrix(const cMatrixf& a_mtxCamera)
{
	mSettings.m_mtxCamera = a_mtxCamera;
	if(mpCamera==NULL) return;
	// The camera wants the view rotation, the inverse of its own.
	mpCamera->SetRotationMatrix(a_mtxCamera.GetRotation().GetTranspose());
	mpCamera->SetPosition(a_mtxCamera.GetTranslation());
}

//-----------------------------------------------------------------------

void cLuxGuiCameraTexture::Update()
{
	if(mpViewport==NULL) return;
	mpViewport->SetVisible(false);
	if(Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap() != mpMap) return;

	// Retail VariableUpdate (0x10010c630): due, and used since the last picture.
	const unsigned long lTime = cPlatform::GetApplicationTime();
	if(lTime - mlLastRenderTime <= 1000ul / (unsigned long)mSettings.mlFrameRate) return;
	if(Interface<cEngine>::Get()->GetGui()->GetSpecialTextureUseTime(msName) < mlLastRenderTime) return;
	mlLastRenderTime = lTime;

	if(mSettings.mlAttachedId >= 0) SetAttachedTo(mpMap->GetEntityByID(mSettings.mlAttachedId));

	// Same look as the game's view. The monitor is seen through that view, which
	// applies the user's gamma, so it is taken out here.
	cPostEffect_ToneMap* pToneMap = static_cast<cPostEffect_ToneMap*>(mpToneMap);
	const cToneMapFrame frame = mpMap->GetWorld()->GetToneMapping().GetFrame();
	pToneMap->SetToneMapping(frame.mfExposure, frame.mfKey, frame.mfWhiteCut);
	pToneMap->SetColorGrading(frame.msGrading, frame.msTargetGrading, frame.mfGradingBlend);
	const float fGamma = Interface<cSettings>::Get()->display.gamma;
	cPostEffectParams_ToneMap params;
	params.mfGamma = fGamma > 0 ? 1.0f / fGamma : 1.0f;
	pToneMap->SetParams(&params);

	mpViewport->SetVisible(true);
}
