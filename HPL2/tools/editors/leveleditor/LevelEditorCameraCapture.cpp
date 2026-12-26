/*
 * See LevelEditorCameraCapture.h for the design + threading contract.
 *
 * This TU deliberately includes NO rapidjson — it only builds the
 * MCP *image* content block, whose payload is base64 (a JSON-safe alphabet), so
 * it is assembled by plain string concatenation. That keeps hpl.h's X11 headers
 * (which #define Bool) away from rapidjson entirely.
 */

#include <cstdlib>
#include "hpl.h"
using namespace hpl;

#include "LevelEditorCameraCapture.h"

#include "../common/EditorBaseClasses.h"
#include "../common/EditorWorld.h"
#include "../common/EntityWrapper.h"

#include "math/BoundingVolume.h"
#include "math/Frustum.h"

#include "graphics/Graphics.h"

#include "graphics/PostEffect_ToneMap.h"
#include "Constants.h"   // kDefaultToneMapKey / kDefaultToneMapWhiteCut
#include "graphics/RIRenderer.h"
#include "graphics/RIVK.h"
#include "scene/Camera.h"
#include "scene/Scene.h"
#include "scene/Viewport.h"
#include "scene/World.h"

#include "impl/ImageCodecs.h"

#include <cstring>
#include <vector>

//--------------------------------------------------------------------

// Default / clamp bounds for the requested image size (kept modest so a single
// readback buffer + PNG encode stays cheap and the base64 payload reasonable).
static constexpr int kCaptureDefaultW = 1024;
static constexpr int kCaptureDefaultH = 576;
static constexpr int kCaptureMaxDim   = 2048;
static constexpr int kCaptureMinDim   = 16;

// Bytes per row of the RGBA8 readback buffer. D3D12 needs a multiple of 256.
static uint32_t CaptureRowPitch(int alWidth)
{
	return ((uint32_t)alWidth * 4u + 255u) & ~255u;
}

// Consecutive frames to render the same static pose before reading back, so the
// hybrid renderer's per-viewport temporal histories (direct-lighting denoiser +
// ReSTIR DI reservoirs) and any newly-spawned surfels converge. A static camera
// reprojects as identity, so history accumulates cleanly (count ramps 1 ->
// kDirectMaxAccum=64). ~48 gets closer to the kDirectTemporalAlpha=0.02 steady
// state; 32 is a good latency/quality balance (well under the 15s call timeout).
static constexpr int kCaptureAccumFrames = 32;
// HPL_EDITOR_CAPTURE_FRAMES overrides it: a long capture holds one pose for
// GPU timing runs (HPL_GPU_TIMING_LOG averages over 120 frames).
static int CaptureAccumFrames()
{
	static const int lFrames = []{
		const char* v = std::getenv("HPL_EDITOR_CAPTURE_FRAMES");
		const int n = v ? std::atoi(v) : 0;
		return n > 0 ? (n > 4096 ? 4096 : n) : kCaptureAccumFrames;
	}();
	return lFrames;
}

static int ClampInt(int alX, int alMin, int alMax)
{
	return alX < alMin ? alMin : (alX > alMax ? alMax : alX);
}

//--------------------------------------------------------------------

// Minimal RFC 4648 base64 (kept local so httplib.h stays out of this hpl TU).
static std::string Base64Encode(const unsigned char* apData, size_t alSize)
{
	static const char* kTable =
		"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;
	out.reserve(((alSize + 2) / 3) * 4);
	size_t i = 0;
	for(; i + 3 <= alSize; i += 3)
	{
		uint32_t n = (apData[i] << 16) | (apData[i+1] << 8) | apData[i+2];
		out.push_back(kTable[(n >> 18) & 0x3F]);
		out.push_back(kTable[(n >> 12) & 0x3F]);
		out.push_back(kTable[(n >>  6) & 0x3F]);
		out.push_back(kTable[ n        & 0x3F]);
	}
	if(alSize - i == 1)
	{
		uint32_t n = apData[i] << 16;
		out.push_back(kTable[(n >> 18) & 0x3F]);
		out.push_back(kTable[(n >> 12) & 0x3F]);
		out.push_back('=');
		out.push_back('=');
	}
	else if(alSize - i == 2)
	{
		uint32_t n = (apData[i] << 16) | (apData[i+1] << 8);
		out.push_back(kTable[(n >> 18) & 0x3F]);
		out.push_back(kTable[(n >> 12) & 0x3F]);
		out.push_back(kTable[(n >>  6) & 0x3F]);
		out.push_back('=');
	}
	return out;
}

// Encode tightly-packed RGBA8 pixels (top-row-first) to an in-memory PNG.
// stb_image_write keeps row order, so the Vulkan readback goes in as is.
static bool EncodePngRGBA(const unsigned char* apData, int alWidth, int alHeight, std::string& asOut)
{
	std::vector<unsigned char> vPng;
	if(EncodeImage(eImageFileType_Png, apData, alWidth, alHeight, 4, vPng) == false)
		return false;
	asOut.assign(vPng.begin(), vPng.end());
	return true;
}

//--------------------------------------------------------------------

cLevelEditorCameraCapture::cLevelEditorCameraCapture(iEditorBase* apEditor)
{
	mpEditor              = apEditor;
	mpViewport            = NULL;
	mpCamera              = NULL;
	mpPostEffectComposite = NULL;
	mpPostEffectToneMap   = NULL;
	mlNextJobId           = 0;
	mLastEvalFrame        = 0xFFFFFFFFu;
	mpActiveJob           = NULL;

	cEngine*   pEngine = mpEditor->GetEngine();
	cScene*    pScene  = pEngine->GetScene();
	cGraphics* pGfx    = pEngine->GetGraphics();

	//////////////////////////////////////////
	// Virtual camera: Fly move mode + Euler rotation so an arbitrary look-at
	// pose (yaw/pitch) applies directly; no pitch clamp.
	mpCamera = pScene->CreateCamera(eCameraMoveMode_Fly);
	mpCamera->SetPitchLimits(0, 0);

	//////////////////////////////////////////
	// One persistent HEADLESS viewport — never in cScene's visible loop; Pump
	// Evaluates it directly. eRenderer_Main (whichever lit renderer is active) so
	// the capture matches the editor's Main viewport; the world, the renderer and
	// the per-job target are set in Pump.
	mpViewport = pScene->CreateViewport(mpCamera, NULL);
	mpViewport->SetRenderer(pGfx->GetRenderer(eRenderer_Main));
	mpViewport->SetActive(false);
	mpViewport->SetVisible(false);

	//////////////////////////////////////////
	// Post chain: the hybrid renderer outputs linear HDR; the tonemap effect is
	// the mandatory display encode — exposure multiply, sRGB OETF, then the
	// display gamma (same as the editor pane's Main viewport). Without it the
	// readback pixels are wrong.
	mpPostEffectComposite = pGfx->CreatePostEffectComposite();
	mpViewport->SetPostEffectComposite(mpPostEffectComposite);

	cPostEffectParams_ToneMap tonemapParams;
	mpPostEffectToneMap = pGfx->CreatePostEffect(&tonemapParams);
	mpPostEffectComposite->AddPostEffect(mpPostEffectToneMap, 0);

	//////////////////////////////////////////
	// Record the readback copy from the viewport's delivery stage — the handler
	// runs inside Evaluate with the delivered target in a known layout.
	mPostDeliveryHandler = EventHandler<const WorldDrawCtx&>(
		[this](const WorldDrawCtx& ctx){ RecordReadbackCopy(ctx); });
	mPostDeliveryHandler.Connect(mpViewport->OnPostDelivery());
}

//--------------------------------------------------------------------

cLevelEditorCameraCapture::~cLevelEditorCameraCapture()
{
	// Drop any queued/in-flight jobs — free their GPU resources. Parked HTTP
	// promises live in the MCP server and are error-fulfilled by its Stop().
	for (auto &job : mlstJobs)
		FreeJobResources(*job);
	mlstJobs.clear();
	mlstCompleted.clear();

	cScene* pScene = mpEditor->GetEngine()->GetScene();
	cGraphics* pGfx = mpEditor->GetEngine()->GetGraphics();

	if(mpPostEffectToneMap)   pGfx->DestroyPostEffect(mpPostEffectToneMap);
	if(mpPostEffectComposite) pGfx->DestroyPostEffectComposite(mpPostEffectComposite);
	if(mpViewport)            pScene->DestroyViewport(mpViewport);
	if(mpCamera)              pScene->DestroyCamera(mpCamera);
}

//--------------------------------------------------------------------

int cLevelEditorCameraCapture::Enqueue(const cCaptureRequest& aRequest)
{
	if(mpViewport == NULL) return -1; // headless setup failed

	auto &job = *mlstJobs.emplace_back(std::make_unique<cCaptureJob>());
	job.mlId     = mlNextJobId++;
	job.mvPos    = aRequest.mvPos;
	job.mvTarget = aRequest.mvTarget;
	job.mfFov    = aRequest.mfFov;
	job.mfNear   = aRequest.mfNear;
	job.mfFar    = aRequest.mfFar;
	job.mlWidth  = ClampInt(aRequest.mlWidth,  kCaptureMinDim, kCaptureMaxDim);
	job.mlHeight = ClampInt(aRequest.mlHeight, kCaptureMinDim, kCaptureMaxDim);
	job.mbIncludeVisible = aRequest.mbIncludeVisible;
	job.mbHideColliders  = aRequest.mbHideColliders;
	job.mfExposure = aRequest.mfExposure;
	job.mfGamma    = aRequest.mfGamma;
	job.mState   = eCaptureState_Idle;

	return job.mlId;
}

//--------------------------------------------------------------------

void cLevelEditorCameraCapture::Pump(float afFrameTime)
{
	if(mpViewport == NULL || mlstJobs.empty()) return;

	cGraphics* pGfx = Interface<cGraphics>::Get();

	//////////////////////////////////////////
	// 1) Staged -> Completed. The readback copy rode this job's submit, so it is
	//    done precisely once the GPU has reached that submit's timeline value —
	//    no frame counting. Poll the graphics timeline the frame deferral uses.
	const uint64_t lCompleted = pGfx->graphicsTimeline.completed(&pGfx->device);
	for (auto &entry : mlstJobs)
	{
		auto &job = *entry;
		if(job.mState == eCaptureState_Staged && lCompleted >= job.mStageValue)
		{
			job.mResult = BuildResultFromReadback(job);
			job.mState  = eCaptureState_Completed;
		}
	}

	//////////////////////////////////////////
	// 2) Completed -> hand the result to the MCP server + free (deferred). Any
	//    number may finish in one frame; these record no GPU work.
	std::erase_if(mlstJobs, [&](const auto &job) {
		if (job->mState != eCaptureState_Completed) return false;
		mlstCompleted.emplace_back(job->mlId, std::move(job->mResult));
		FreeJobResources(*job);
		return true;
	});

	//////////////////////////////////////////
	// 3) Serialize: keep at most ONE capture in flight (Warming or Staged). The
	//    shared headless viewport accumulates one job's temporal history at a
	//    time and is re-sized per job, so overlapping jobs would churn its render
	//    targets while the GPU reads them.
	cCaptureJob* pJob = NULL;
	for (const auto &job : mlstJobs)
		if(job->mState == eCaptureState_Warming || job->mState == eCaptureState_Staged)
		{
			pJob = job.get();
			break;
		}

	//////////////////////////////////////////
	// 4) Nothing in flight: promote one Idle job to Warming. Allocate its GPU
	//    resources and set the STATIC camera pose ONCE — kept fixed across the warm
	//    frames so temporal reprojection stays identity and history accumulates.
	if(pJob == NULL)
	{
		for (const auto &job : mlstJobs)
			if(job->mState == eCaptureState_Idle) { pJob = job.get(); break; }
		if(pJob == NULL) return;

		iEditorWorld* pEdWorld = mpEditor->GetEditorWorld();
		cWorld* pWorld = pEdWorld ? pEdWorld->GetWorld() : NULL;
		if(pWorld == NULL) return; // no world yet; retry next frame (still Idle)

		//////////////////////////////////////////
		// Per-job GPU resources: an RGBA8_UNORM color target (TRANSFER_SRC backs the
		// readback copy) + a host-readable buffer the copy lands in. UNORM is
		// deliberate: the tonemap post effect already writes DISPLAY-ENCODED sRGB
		// values (posteffect_tonemap.frag.slang does the linearToSRGB), and the
		// editor pane stores them raw too — an SRGB attachment here would encode a
		// second time and wash the capture out relative to the viewport. Same size
		// for every warm frame, so StandardViewportState::Update never recreates
		// (which would reset the temporal history we are accumulating).
		if(!CreateViewportColorTexture(&pGfx->device, (uint32_t)pJob->mlWidth, (uint32_t)pJob->mlHeight,
									   RI_FORMAT_RGBA8_UNORM,
									   RI_USAGE_COLOR_ATTACHMENT | RI_USAGE_SHADER_RESOURCE | RI_USAGE_TRANSFER_SRC,
									   &pJob->mTargetTexture, &pJob->mTargetView,
									   "MCPCameraCapture") ||
		   !CreateViewportColorAttachmentView(&pGfx->device, &pJob->mTargetTexture,
											  RI_FORMAT_RGBA8_UNORM, &pJob->mTargetAttachmentView))
		{
			// Give up on this job — report an error rather than retry forever.
			cMCPToolResult err;
			err.mbIsError = true;
			err.msContentJson = "[{\"type\":\"text\",\"text\":\"capture failed: could not allocate render target\"}]";
			mlstCompleted.push_back(std::make_pair(pJob->mlId, err));
			FreeJobResources(*pJob);
			std::erase_if(mlstJobs, [pJob](const auto &job) { return job.get() == pJob; });
			return;
		}

		RIBufferDesc bd = {};
		bd.size     = (uint64_t)CaptureRowPitch(pJob->mlWidth) * (uint64_t)pJob->mlHeight;
		bd.usage    = RI_BUFFER_USAGE_TRANSFER_DST;
		bd.location = RI_MEMORY_HOST_READBACK;
		RIBuffer rb = RIBuffer::create(&pGfx->device, bd);
		if(rb.isEmpty())
		{
			// Without a readback buffer the OnPostDelivery copy would target null —
			// fail the job cleanly instead of evaluating.
			cMCPToolResult err;
			err.mbIsError = true;
			err.msContentJson = "[{\"type\":\"text\",\"text\":\"capture failed: could not allocate readback buffer\"}]";
			mlstCompleted.push_back(std::make_pair(pJob->mlId, err));
			FreeJobResources(*pJob);
			std::erase_if(mlstJobs, [pJob](const auto &job) { return job.get() == pJob; });
			return;
		}
		pJob->mReadback = RISharedPointer<RIBuffer>(&pGfx->device, rb);

		//////////////////////////////////////////
		// Static camera pose (set ONCE): eye at position, look at target (yaw/pitch
		// from the two points, matching the thumbnail builder's look-at math),
		// aspect from the requested image size.
		mpCamera->SetPosition(pJob->mvPos);
		cVector3f vAngles = cMath::GetAngleFromPoints3D(pJob->mvPos, pJob->mvTarget);
		mpCamera->SetYaw(vAngles.y);
		if(vAngles.x > kPif) vAngles.x = vAngles.x - k2Pif;
		mpCamera->SetPitch(vAngles.x);
		mpCamera->SetFOV(pJob->mfFov);
		mpCamera->SetAspect((float)pJob->mlWidth / (float)pJob->mlHeight);
		mpCamera->SetNearClipPlane(pJob->mfNear);
		mpCamera->SetFarClipPlane(pJob->mfFar);

		// Snapshot which entities fall in this pose's frustum NOW — mpCamera is shared,
		// so a later job would re-pose it before this one's readback completes.
		if(pJob->mbIncludeVisible)
			ComputeVisibleEntities(*pJob);

		// Apply this job's tonemap overrides. Set unconditionally (defaults are the
		// editor-viewport values) so a previous job's override never leaks forward.
		// Safe: at most one job is Warming/Staged at a time.
		cPostEffectParams_ToneMap tonemapParams;
		tonemapParams.mfGamma      = pJob->mfGamma;
		mpPostEffectToneMap->SetParams(&tonemapParams);
		static_cast<cPostEffect_ToneMap*>(mpPostEffectToneMap)->SetToneMapping(
			pJob->mfExposure, kDefaultToneMapKey, kDefaultToneMapWhiteCut);

		// Apply the map's colour grading exactly as the editor viewport does
		// (iEditorViewport::UpdateMapToneMapping), so captures match what the
		// user sees. Read-only: the focused viewport advances the shared state.
		// Cleared when there is no world so a previous map's LUT never leaks.
		{
			iEditorWorld* pGradeEdWorld = mpEditor->GetEditorWorld();
			cWorld* pGradeWorld = pGradeEdWorld ? pGradeEdWorld->GetWorld() : NULL;
			cPostEffect_ToneMap* pToneMap = static_cast<cPostEffect_ToneMap*>(mpPostEffectToneMap);
			if(pGradeWorld)
			{
				const cToneMapFrame frame = pGradeWorld->GetToneMapping().GetFrame();
				pToneMap->SetColorGrading(frame.msGrading, frame.msTargetGrading, frame.mfGradingBlend);
			}
			else
				pToneMap->SetColorGrading("", "", 0.0f);
		}

		pJob->mWarmRemaining = CaptureAccumFrames();
		pJob->mState         = eCaptureState_Warming;
	}

	//////////////////////////////////////////
	// 5) Staged jobs just wait for the timeline; step 1 completes them.
	if(pJob->mState == eCaptureState_Staged)
		return;

	//////////////////////////////////////////
	// 6) Warm ONE frame (one Evaluate — the viewport's once-per-frame guard).
	//    Point at the CURRENT editor world each frame so a map reload never leaves
	//    us on a stale world. Record the readback copy + stage the timeline value
	//    ONLY on the final warm frame; earlier frames exist solely to advance the
	//    per-viewport temporal histories (+ the global surfel pool).
	//
	// At most ONE warm Evaluate per frameIndex: OnPostRender can fire more than
	// once per frame (skipped / not-yet-submitted frames), and cViewport::Evaluate
	// asserts on a second call in the same frame. Skip until frameIndex advances.
	if(pGfx->frameIndex == mLastEvalFrame)
		return;

	iEditorWorld* pEdWorld = mpEditor->GetEditorWorld();
	cWorld* pWorld = pEdWorld ? pEdWorld->GetWorld() : NULL;
	if(pWorld == NULL) return; // world gone mid-warm; retry next frame

	mpViewport->SetWorld(pWorld);
	// Re-fetched per capture, not cached from construction: View > Render mode
	// can repoint eRenderer_Main at the other lit renderer at any time.
	mpViewport->SetRenderer(pGfx->GetRenderer(eRenderer_Main));
	if(pEdWorld) mpViewport->GetRenderSettings()->mClearColor = pEdWorld->GetBGDefaultColor();

	cViewport::TargetView target = {};
	target.width  = (uint32_t)pJob->mlWidth;
	target.height = (uint32_t)pJob->mlHeight;
	target.texture      = *pJob->mTargetTexture;
	target.view   = *pJob->mTargetAttachmentView;
	target.format = RI_FORMAT_RGBA8_UNORM;
	mpViewport->SetTarget(target);

	const bool bFinalWarm = (pJob->mWarmRemaining <= 1);

	// mpActiveJob arms RecordReadbackCopy — record the copy only on the final
	// frame. That frame's commands ride the primary submit (the only
	// graphicsTimeline.next() per frame, in CloseAndSubmitActiveSet after OnDraw),
	// which signals pending()+1 — the value marking the readback copy complete.
	mpActiveJob = bFinalWarm ? pJob : NULL;
	// Collision helpers (drawn pink) are hidden for this render only; the
	// toolbar toggles and the visible viewports keep their own state.
	const eEditorVisibilityType vHelperTypes[] = { eEditorVisibilityType_StaticColliders, eEditorVisibilityType_Blockers };
	bool vRestore[2] = { false, false };
	if(pJob->mbHideColliders)
		for(int i=0;i<2;++i)
		{
			vRestore[i] = mpEditor->GetVisibilityTypeState(vHelperTypes[i]);
			if(vRestore[i]) mpEditor->SetVisibilityTypeState(vHelperTypes[i], false);
		}
	mpViewport->Evaluate(pGfx->GetActiveSet(), afFrameTime,
						 tSceneRenderFlag_World | tSceneRenderFlag_PostEffects);
	for(int i=0;i<2;++i)
		if(vRestore[i]) mpEditor->SetVisibilityTypeState(vHelperTypes[i], true);
	mpActiveJob    = NULL;
	mLastEvalFrame = pGfx->frameIndex;

	if(pJob->mWarmRemaining > 0)
		--pJob->mWarmRemaining;

	if(bFinalWarm)
	{
		pJob->mStageValue = pGfx->graphicsTimeline.pending() + 1;
		pJob->mState      = eCaptureState_Staged;
	}
}

//--------------------------------------------------------------------

void cLevelEditorCameraCapture::RecordReadbackCopy(const WorldDrawCtx& ctx)
{
	// Fired for EVERY delivery — act only when this Pump armed a job.
	if(mpActiveJob == NULL) return;
	cCaptureJob* pJob = mpActiveJob;

	RICmd* pCmd = ctx.cmd;

	// Delivery left the target SHADER_RESOURCE; move it to COPY_SRC and copy the
	// whole image into the host-readable buffer (rows padded to CaptureRowPitch).
	RITextureBarrier toCopy(pJob->mTargetTexture.Get(),
		RI_RESOURCE_STATE_SHADER_RESOURCE, RI_RESOURCE_STATE_COPY_SRC,
		RI_STAGE_FRAGMENT, RI_STAGE_COPY);
	pCmd->vk_d3d12_textureBarrier(toCopy);

	RIBufferTextureCopyDesc region = {};
	region.bytesPerRow     = CaptureRowPitch(pJob->mlWidth);
	region.bufferRowLength = region.bytesPerRow / 4u;
	region.width           = (uint32_t)pJob->mlWidth;
	region.height          = (uint32_t)pJob->mlHeight;
	region.depth           = 1;
	pCmd->copyTextureToBuffer(&Interface<cGraphics>::Get()->device, pJob->mTargetTexture.Get(),
							  pJob->mReadback.Get(), region);
	// No restore barrier: the target is a per-job image freed once the copy's
	// fence signals; layout is irrelevant to its destruction.
}

//--------------------------------------------------------------------

void cLevelEditorCameraCapture::ComputeVisibleEntities(cCaptureJob& aJob)
{
	aJob.mvVisibleIds.clear();

	iEditorWorld* pEdWorld = mpEditor->GetEditorWorld();
	if(pEdWorld == NULL) return;

	cFrustum* pFrustum = mpCamera->GetFrustum();
	tEntityWrapperMap& mapEntities = pEdWorld->GetEntities();
	for(tEntityWrapperMapIt it = mapEntities.begin(); it != mapEntities.end(); ++it)
	{
		iEntityWrapper* pEnt = it->second;
		if(pEnt == NULL || pEnt->IsVisible() == false) continue; // match the rendered image

		// Mesh entities carry a render AABB; point-like entities (lights, areas) have
		// none, so fall back to the icon volume, then to a point test. (Mirrors
		// iEngineEntity::IsCulledByFrustum; a plain IsCulledByFrustum would call every
		// engine-entity-less wrapper "visible".)
		cBoundingVolume* pBV = pEnt->GetRenderBV();
		if(pBV == NULL) pBV = pEnt->GetPickBV(NULL);
		bool bVisible = pBV ? (pFrustum->CollideBoundingVolume(pBV) != eCollision_Outside)
							: pFrustum->CollidePoint(pEnt->GetPosition());
		if(bVisible) aJob.mvVisibleIds.push_back(pEnt->GetID());
	}
}

//--------------------------------------------------------------------

cMCPToolResult cLevelEditorCameraCapture::BuildResultFromReadback(cCaptureJob& aJob)
{
	cMCPToolResult r;

	cGraphics* pGfx = Interface<cGraphics>::Get();

	// The copy's submit has completed (the caller gated on the graphics timeline);
	// invalidate in case the readback landed in non-coherent HOST_CACHED memory,
	// then read. D3D12 remaps here, so the address is only valid afterwards.
	if(aJob.mReadback.isEmpty() == false)
		aJob.mReadback->invalidateMappedRange(&pGfx->device, 0, 0);

	if(aJob.mReadback.isEmpty() || aJob.mReadback->mappedAddress == NULL)
	{
		r.mbIsError = true;
		r.msContentJson = "[{\"type\":\"text\",\"text\":\"capture failed: readback buffer not mapped\"}]";
		return r;
	}

	// The PNG encoder wants the rows without padding.
	const unsigned char* pRows = (const unsigned char*)aJob.mReadback->mappedAddress;
	const size_t lRowSize = (size_t)aJob.mlWidth * 4;
	std::vector<unsigned char> vPixels(lRowSize * (size_t)aJob.mlHeight);
	for(int y=0; y<aJob.mlHeight; ++y)
		memcpy(&vPixels[lRowSize * y], pRows + (size_t)CaptureRowPitch(aJob.mlWidth) * y, lRowSize);

	std::string sPng;
	if(EncodePngRGBA(vPixels.data(), aJob.mlWidth, aJob.mlHeight, sPng) == false)
	{
		r.mbIsError = true;
		r.msContentJson = "[{\"type\":\"text\",\"text\":\"capture failed: PNG encode error\"}]";
		return r;
	}

	// base64 uses only [A-Za-z0-9+/=] — all JSON-safe, so the content block is
	// assembled without a JSON library.
	std::string sB64 = Base64Encode((const unsigned char*)sPng.data(), sPng.size());
	r.mbIsError = false;

	std::string sContent = "[{\"type\":\"image\",\"data\":\"" + sB64 + "\",\"mimeType\":\"image/png\"}";
	if(aJob.mbIncludeVisible)
	{
		// Second content block: a text block whose text is itself JSON the agent can
		// parse. Ids are integers, so no escaping/injection concerns.
		std::string sIds;
		for(size_t i=0;i<aJob.mvVisibleIds.size();++i)
		{
			if(i) sIds += ",";
			sIds += std::to_string(aJob.mvVisibleIds[i]);
		}
		sContent += ",{\"type\":\"text\",\"text\":\"{\\\"visible\\\":[" + sIds + "]}\"}";
	}
	sContent += "]";
	r.msContentJson = sContent;
	return r;
}

//--------------------------------------------------------------------

void cLevelEditorCameraCapture::FreeJobResources(cCaptureJob& aJob)
{
	// Every per-job GPU resource is destroyed through the main graphics deferral
	// queue, so none is freed while an in-flight frame still references it — the
	// color target is left SHADER_RESOURCE and sampled by the composite/tonemap,
	// so freeing it early is a GPU use-after-free (RADV TCP read VM fault).
	// graphicsDefer.push() no-ops on an empty handle.
	cGraphics* pGfx = Interface<cGraphics>::Get();
	pGfx->graphicsDefer.push(aJob.mTargetAttachmentView);
	pGfx->graphicsDefer.push(aJob.mTargetView);
	pGfx->graphicsDefer.push(aJob.mTargetTexture);
	pGfx->graphicsDefer.push(aJob.mReadback);
	aJob.mTargetAttachmentView = {};
	aJob.mTargetView    = {};
	aJob.mTargetTexture = {};
	aJob.mReadback      = {};
}

//--------------------------------------------------------------------

bool cLevelEditorCameraCapture::PopCompleted(int& alJobId, cMCPToolResult& aResult)
{
	if(mlstCompleted.empty()) return false;
	alJobId = mlstCompleted.front().first;
	aResult = mlstCompleted.front().second;
	mlstCompleted.erase(mlstCompleted.begin());
	return true;
}
