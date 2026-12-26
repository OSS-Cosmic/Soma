/*
 * Copyright © 2009-2020 Frictional Games
 * 
 * This file is part of Amnesia: The Dark Descent.
 * 
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version. 

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "scene/ParticleEmitter.h"
#include "scene/ParticleLifeCurve.h"

#include "system/LowLevelSystem.h"

#include "resources/Resources.h"
#include "resources/MaterialManager.h"

#include "graphics/Graphics.h"
#include "graphics/VertexBuffer.h"
#include "graphics/Renderer.h"
#include "graphics/Graphics.h"
#include "graphics/RISegmentAlloc.h"

#include "scene/Camera.h"
#include "math/Math.h"

#include "engine/Engine.h"
#include "scene/Scene.h"
#include "scene/World.h"
#include "scene/LightSpot.h"
#include <cmath>
#include "scene/EnvironmentParticles.h"
#include "physics/PhysicsBody.h"
#include "physics/PhysicsWorld.h"
#include "scene/MeshEntity.h"
#include "graphics/LightProbeQuery.h"
#include "resources/XmlHelper.h"
#include <random>
#include <algorithm>

#include "scene/ParticleSystem.h"
#include "impl/Reflection.h"
#include "impl/ScriptMathTypes.h"


namespace hpl {

// Retail cLightSpot starts with SpotFalloffPow = 1. Here 0 means the spot
// never had one set (script-created lights such as the flashlight).
static float RetailSpotFalloffPow(cLightSpot *spot) {
  return spot->GetSpotFalloffPow() > 0.0f ? spot->GetSpotFalloffPow() : 1.0f;
}

	//////////////////////////////////////////////////////////////////////////
	// DATA LOADER
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	iParticleEmitterData::iParticleEmitterData(const tString &asName,cResources* apResources,
		cGraphics *apGraphics)
	{
		msName = asName;
		mpResources = apResources;
		mpGraphics = apGraphics;

		mfWarmUpTime =0;
		mfWarmUpStepsPerSec = 20;
	}

	//-----------------------------------------------------------------------

	iParticleEmitterData::~iParticleEmitterData()
	{
		for(int i=0;i<(int)mvMaterials.size();i++)
		{
			if(mvMaterials[i]) mpResources->GetMaterialManager()->Destroy(mvMaterials[i]);
		}
	}
	//-----------------------------------------------------------------------

	void iParticleEmitterData::AddMaterial(cMaterial *apMaterial)
	{
		mvMaterials.push_back(apMaterial);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	iParticleEmitter::iParticleEmitter(tString asName,tMaterialVec *avMaterials,
										unsigned int alMaxParticles, cVector3f avSize,
										cGraphics *apGraphics,cResources *apResources) 
		:iRenderable(asName)
	{

		mpGraphics = apGraphics;
		mpResources = apResources;

		/////////////////////////////////////
		//Create and set up particle data
		mvParticles.resize(alMaxParticles);
		for(int i=0;i<(int)alMaxParticles;i++)
		{
			mvParticles[i] = hplNew( cParticle, () );
		}
		mlMaxParticles = alMaxParticles;
		mlNumOfParticles =0;

		mvMaterials = avMaterials;

		//////////////////////////////////
		// No persistent vertex buffer: every renderer builds this emitter's
		// camera-facing quads per frame/viewport into its own scratch segment
		// via BuildViewportVertices (hybrid + wireframe/simple all share
		// Interface<cGraphics>::Get()->translucentVtx/Idx). A shared persistent VB couldn't serve
		// multiple viewports — the uploader pre-pass coalesces per-pane copies
		// (last-write-wins). See [[per-viewport-translucent-scratch]].

		////////////////////////////////////
		//Setup vars
		mlSleepCount = 60*5; //Start with high sleep count to make sure a looping particle system reaches equilibrium. 5 secs should eb enough!

		mbMultiplyRGBWithAlpha = false;
		mbDying = false;
		mfFrame =0;

		mbUpdateGfx = true;
		mbUpdateBV = true;

		mlDirectionUpdateCount = -1;
		mvDirection = cVector3f(0,0,0);

		mvMaxDrawSize =0;

		mlAxisDrawUpdateCount = -1;

		mbApplyTransformToBV = false; 

		mBoundingVolume.SetSize(0);
		mBoundingVolume.SetPosition(0);

		mDrawType = eParticleEmitterType_FixedPoint;
		mCoordSystem = eParticleEmitterCoordSystem_World;
		
		mbUsesDirection = false;	//If Direction should be udpdated
		
	}

	//-----------------------------------------------------------------------

	iParticleEmitter::~iParticleEmitter()
	{
		for(int i=0;i<(int)mvParticles.size();i++)
		{
			hplDelete(mvParticles[i]);
		}
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cEnvironmentParticles::cEnvironmentParticles(
	    const tinyxml2::XMLElement *xml, int count, int iterations,
	    SharedResourceHandle<cMaterial> material, cGraphics *graphics,
	    cResources *resources)
	    : iParticleEmitter(GetAttributeString(xml, "Name", "EnvParticles"),
	                       nullptr, count * iterations, 1, graphics,
	                       resources),
	      mSystem(GetName(), nullptr, resources, graphics),
	      mMaterial(std::move(material)), mMaterials{mMaterial.Get()},
	      mLayers(iterations), mSeeds(count), mIterations(iterations) {
	  mvMaterials = &mMaterials;
	  SetSystem(&mSystem);
	  mPEType = ePEType_Normal;
	  mAffectedByLight = GetAttributeBool(xml, "AffectedByLight");
	  mSize = GetAttributeFloat(xml, "BoxSize");
	  mDistance = GetAttributeFloat(xml, "BoxDistance");
	  mGravity = GetAttributeVector3f(xml, "GravityVelocity");
	  mWind = GetAttributeVector3f(xml, "WindVelocity");
	  mRotation = GetAttributeVector3f(xml, "RotateVelocity");
	  mFadeInStart = GetAttributeFloat(xml, "FadeInStart");
	  mFadeInEnd = GetAttributeFloat(xml, "FadeInEnd");
	  mFadeOutStart = GetAttributeFloat(xml, "FadeOutStart", mSize);
	  mFadeOutEnd = GetAttributeFloat(xml, "FadeOutEnd", mSize);
	  SetColor(GetAttributeColor(xml, "Color", cColor(1, 1)));
	  SetBrightness(GetAttributeFloat(xml, "Brightness", 1));
	  mvDrawSize = GetAttributeVector2f(xml, "ParticleSize", 0.1f) * 0.5f;
	  const auto grid = GetAttributeVector2f(xml, "SubDivUV", 1);
	  SetSubDivUV(cVector2l(int(std::clamp(grid.x, 1.f, 256.f)),
	                        int(std::clamp(grid.y, 1.f, 256.f))));

	  // Keep the field independent of gameplay randomness and camera
	  // motion.
	  std::mt19937 rng(42);
	  std::uniform_real_distribution<float> unit(0, 1);
	  auto random = [&]() { return unit(rng); };
	  auto vector = [&]() {
	    return cVector3f{random(), random(), random()};
	  };
	  for (auto &seed : mSeeds)
	    seed = (vector() - cVector3f(0.5f)) * mSize;
	  for (auto &layer : mLayers) {
	    layer.offset = vector() * mSize;
	    layer.gravityScale =
	        1 + (2 * random() - 1) *
	                GetAttributeFloat(xml, "GravitySpeedRandomAmount");
	    layer.windScale =
	        1 + (2 * random() - 1) *
	                GetAttributeFloat(xml, "WindSpeedRandomAmount");
	    layer.windRotation = (vector() * 2 - cVector3f(1)) *
	                         GetAttributeFloat(xml, "WindDirRandomAmount");
	    layer.rotateScale =
	        1 + (2 * random() - 1) *
	                GetAttributeFloat(xml, "RotateSpeedRandomAmount");
	    if (GetAttributeBool(xml, "RotateBothDirs") && random() < 0.5f)
	      layer.rotateScale *= -1;
	  }
	  // The field follows each viewport, so no single camera's bounds can
	  // cull it.
	  mbUpdateBV = false;
	  mBoundingVolume.SetSize(cVector3f(1e6f));
	}

	void cEnvironmentParticles::SetIterationNum(float value) {
	  mIterations = std::clamp(value, 0.f, float(mLayers.size()));
	}

	void cEnvironmentParticles::UpdateMotion(float dt) {
	  for (auto &layer : mLayers) {
	    auto wind =
	        cMath::MatrixMul(cMath::MatrixRotate(layer.windRotation,
	                                             eEulerRotationOrder_XYZ),
	                         mWind);
	    layer.offset +=
	        (wind * layer.windScale + mGravity * layer.gravityScale) * dt;
	    layer.angles += mRotation * (layer.rotateScale * dt);
	  }
	}

	void cEnvironmentParticles::SetSpotLight(cLightSpot *light, float mul) {
	  // A flashlight may be destroyed or replaced between viewports.
	  mSpotCookie = light ? light->GetUniqueCookie() : 0;
	  mSpotMul = mul;
	}

	static cEnvironmentParticles::ClipArea ClipAreaOf(iEntity3D *entity) {
	  cEnvironmentParticles::ClipArea area;
	  area.msName = entity->GetName();
	  area.mbBody = dynamic_cast<iPhysicsBody *>(entity) != nullptr;
	  return area;
	}

	void cEnvironmentParticles::AddClipArea(iEntity3D *entity, bool subtractive) {
	  if (!entity)
	    return;
	  RemoveClipArea(entity);
	  mClipAreas.push_back(ClipAreaOf(entity));
	  mClipAreas.back().mbSubtractive = subtractive;
	}

	void cEnvironmentParticles::RemoveClipArea(iEntity3D *entity) {
	  if (!entity)
	    return;
	  const ClipArea area = ClipAreaOf(entity);
	  std::erase_if(mClipAreas, [&](const ClipArea &x) {
	    return x.msName == area.msName && x.mbBody == area.mbBody;
	  });
	}

	void cEnvironmentParticles::PrepareViewport(cFrustum *frustum) {
	  mlNumOfParticles = 0;
	  // Looked up every time: the entity may move, or be gone.
	  struct ClipBox {
	    cMatrixf toLocal;
	    cVector3f min, max;
	    bool subtractive;
	  };
	  std::vector<ClipBox> clips;
	  bool intersect = false;
	  for (const ClipArea &area : mClipAreas) {
	    iEntity3D *entity = nullptr;
	    if (!area.mbBody)
	      entity = mpWorld->GetDynamicMeshEntity(area.msName);
	    else if (mpWorld->GetPhysicsWorld())
	      entity = mpWorld->GetPhysicsWorld()->GetBody(area.msName);
	    if (!entity || !entity->IsActive())
	      continue;
	    cBoundingVolume *bv = entity->GetBoundingVolume();
	    clips.push_back({cMath::MatrixInverse(bv->GetTransform()),
	                     bv->GetLocalMin(), bv->GetLocalMax(),
	                     area.mbSubtractive});
	    intersect |= !area.mbSubtractive;
	  }
	  auto clipped = [&](const cVector3f &pos) {
	    bool inside = !intersect;
	    for (const ClipBox &clip : clips) {
	      const cVector3f p = cMath::MatrixMul(clip.toLocal, pos);
	      if (p.x < clip.min.x || p.y < clip.min.y || p.z < clip.min.z ||
	          p.x > clip.max.x || p.y > clip.max.y || p.z > clip.max.z)
	        continue;
	      if (clip.subtractive)
	        return true;
	      inside = true;
	    }
	    return !inside;
	  };
	  const auto centre =
	      frustum->GetOrigin() - frustum->GetForward() * mDistance;
	  const auto lower = centre - cVector3f(mSize * 0.5f);
	  auto wrap = [&](float x) {
	    return x - mSize * std::floor(x / mSize);
	  };
	  auto ramp = [](float z, float a, float b) {
	    return b > a ? std::clamp((z - a) / (b - a), 0.f, 1.f)
	                 : float(z >= b);
	  };
	  cLightSpot *spot = nullptr;
	  if (mSpotCookie) {
	    for (auto *light : *mpWorld->GetLightList()) {
	      if (light->GetUniqueCookie() == mSpotCookie &&
	          light->GetLightType() == eLightType_Spot &&
	          light->IsVisible() && light->GetRadius() > 0) {
	        spot = static_cast<cLightSpot *>(light);
	        break;
	      }
	    }
	  }
	  if (mAffectedByLight) {
	    // deferred_env_particles_vtx blends three light levels taken along
	    // the view direction. Retail can afford that because its levels
	    // include the box lights, an ambient floor around the camera. Those
	    // are not used here, so points ahead go from a lamp to open water as
	    // the camera turns and the whole field fades with them. Take the
	    // light at the camera instead: the same whichever way it looks.
	    //
	    // The renderer's light sensor (radiance cascades or ray tracing)
	    // measures it with shadows and bounce light. Its answer is a few
	    // frames old; until one arrives the field keeps its last level, dark
	    // at first, so it fades in rather than flashing bright in a dark
	    // room. The spot light is left out because it is added per particle
	    // below. Retail halves each light's distance term
	    // (GetLightLevelAtBV), hence the 0.5; the clamp is the one of
	    // Standard.particle.3d, as light grows without bound near a lamp.
	    auto *query = Interface<cGraphics>::Get()->lightProbe;
	    cVector3f light;
	    if (query && query->Sense(cLightProbeQuery::Key(this, 0),
	                              frustum->GetOrigin(), spot, light))
	      mLightLevel = std::clamp(
	          0.5f * (0.2126f * light.x + 0.7153f * light.y + 0.0721f * light.z),
	          0.f, 1.f);
	  }
	  const float radius = std::sqrt(mvDrawSize.x * mvDrawSize.x +
	                                 mvDrawSize.y * mvDrawSize.y);
	  for (int i = 0; i < GetIterationNumInt(); ++i) {
	    const auto &layer = mLayers[i];
	    const auto rotation =
	        cMath::MatrixRotate(layer.angles, eEulerRotationOrder_XYZ);
	    for (size_t j = 0; j < mSeeds.size(); ++j) {
	      const auto q =
	          cMath::MatrixMul(rotation, mSeeds[j]) + layer.offset - lower;
	      const auto pos =
	          lower + cVector3f(wrap(q.x), wrap(q.y), wrap(q.z));
	      // deferred_env_particles_vtx fades on projected Z before dividing by W.
	      const auto &projection = frustum->GetProjectionMatrix();
	      const float depth = projection.m[2][2] *
	          cMath::MatrixMul(frustum->GetViewMatrix(), pos).z + projection.m[2][3];
	      const float fade = ramp(depth, mFadeInStart, mFadeInEnd) *
	                         (1 - ramp(depth, mFadeOutStart, mFadeOutEnd));
	      if (depth <= 0 || fade <= 0)
	        continue;
	      if (!clips.empty() && clipped(pos))
	        continue;
	      bool outside = false;
	      for (int plane = 0; plane < 4; ++plane) {
	        if (cMath::PlaneToPointDist(
	                frustum->GetPlane(eFrustumPlane(plane)), pos) <
	            -radius) {
	          outside = true;
	          break;
	        }
	      }
	      if (outside)
	        continue;
	      float alpha = fade * std::min(1.f, mIterations - i);
	      if (mAffectedByLight)
	        alpha *= mLightLevel;
	      cColor tint(1, 1);
	      if (spot && -cMath::MatrixMul(spot->GetViewMatrix(), pos).z >
	                      spot->GetNearClipPlane()) {
	        auto uv =
	            cMath::MatrixMulDivideW(spot->GetViewProjMatrix(), pos);
	        float x = 2 * uv.x - 1, y = 2 * uv.y - 1;
	        float r = (pos - spot->GetWorldPosition()).Length() /
	                  spot->GetRadius();
	        if (x * x + y * y < 1 && r < 1) {
	          // SetupProgramBase passes both exponents doubled.
	          float atten = std::pow(1 - r, 2.f * spot->GetFalloffPow()) *
	                        std::pow(1 - std::sqrt(x * x + y * y),
	                                 2.f * RetailSpotFalloffPow(spot));
	          // The texture-space fix biases Z by 0.5 even on the [0,1] projection.
	          const float z = std::clamp(2.f * uv.z - 1.f, 0.f, 1.f);
	          atten *= z * std::min(1.f, (1.f - z) * 128.f);
	          const auto color = ParticleLinearColor(spot->GetDiffuseColor(),
	              spot->GetRetailBrightness() * mSpotMul * atten /
	              std::max(0.001f, GetColor().a));
	          tint.r += color.r;
	          tint.g += color.g;
	          tint.b += color.b;
	          alpha = std::min(1.f, alpha * (1 + atten));
	        }
	      }
	      if (alpha <= 0)
	        continue;
	      auto *p = CreateParticle();
	      p->mvPos = pos;
	      p->mvOffset = 0;
	      p->mlSubDivNum = mvSubDivUV.empty() ? 0 : j % mvSubDivUV.size();
	      tint.a = alpha;
	      p->mColor = tint;
	    }
	  }
	}

	void iParticleEmitter::SetSubDivUV(const cVector2l &avSubDiv)
	{
		//Check so that there is any subdivision and that no sub divison axis is
		//equal or below zero
		if( (avSubDiv.x > 1 || avSubDiv.y > 1) && (avSubDiv.x >0 && avSubDiv.y >0))
		{
			int lSubDivNum = avSubDiv.x * avSubDiv.y;

			mvSubDivUV.resize(lSubDivNum);

			float fInvW = 1.0f / (float)avSubDiv.x;
			float fInvH = 1.0f / (float)avSubDiv.y;

			for(int x=0; x < avSubDiv.x; ++x)
				for(int y=0; y < avSubDiv.y; ++y)
				{
					int lIdx = y*avSubDiv.x + x;

					float fX = (float)x;
					float fY = (float)y;

					cPESubDivision *pSubDiv = &mvSubDivUV[lIdx];

					pSubDiv->mvUV[0] = cVector3f( (fX +1)*fInvW,	(fY +1)*fInvH,0);	//1,1
					pSubDiv->mvUV[1] = cVector3f( fX*fInvW,			(fY +1)*fInvH,0);	//0,1
					pSubDiv->mvUV[2] = cVector3f( fX*fInvW,			fY*fInvH,0);		//0,0
					pSubDiv->mvUV[3] = cVector3f( (fX +1)*fInvW,	fY*fInvH,0);		//1,0
				}
		}

	}

	//-----------------------------------------------------------------------

	//Seems like this fucntion is never called any more...
	void iParticleEmitter::UpdateLogic(float afTimeStep)
	{
		if(IsActive()==false) return;

		//////////////////////////////
		// Update sleep
		if(IsDying()==false && iRenderer::GetRenderFrameCount() != mlRenderFrameCount)
		{
			if(mlSleepCount <= 0)return;
			mlSleepCount--;
		}
		else
		{
			if(mlSleepCount<10) mlSleepCount =10;
		}

		//////////////////////////////
		// Update vars
		mbUpdateGfx = true;
		mbUpdateBV = true;

		//////////////////////////////
		// Update direction
		if(mbUsesDirection)
		{
			if(mlDirectionUpdateCount != GetMatrixUpdateCount())
			{
				mlDirectionUpdateCount = GetMatrixUpdateCount();
				cMatrixf mtxInv = cMath::MatrixInverse(GetWorldMatrix());
				mvDirection = mtxInv.GetUp();
			}
		}

		UpdateMotion(afTimeStep);

		SetTransformUpdated();
	}

	//-----------------------------------------------------------------------

	void iParticleEmitter::KillInstantly()
	{
		mlMaxParticles = 0;
		mlNumOfParticles = 0;
		mbDying = true;
	}

	//-----------------------------------------------------------------------

	cMaterial* iParticleEmitter::GetMaterial()
	{
		// Empty when the .ps names a material that doesn't exist (retail's
		// elec_spark_bolt_oneshot.ps): renderers skip objects without a material.
		if(mvMaterials == NULL || mvMaterials->empty()) return NULL;

		return (*mvMaterials)[(int)mfFrame];
	}

	//-----------------------------------------------------------------------

	static inline void SetCol(float *apCol, const cColor &aCol)
	{
		apCol[0] = aCol.r;
		apCol[1] = aCol.g;
		apCol[2] = aCol.b;
		apCol[3] = aCol.a;
	}

	static inline void SetPos(float *apPos, const cVector3f &aPos)
	{
		apPos[0] = aPos.x;
		apPos[1] = aPos.y;
		apPos[2] = aPos.z;
	}

	static inline void SetTex(float *apTex, const cVector3f &aPos)
	{
		apTex[0] = aPos.x;
		apTex[1] = aPos.y;
		apTex[2] = aPos.z;
	}

	iParticleEmitter::ParticleScratchGeometry
	iParticleEmitter::BuildScratchGeometry(cFrustum *apFrustum, float afFrameTime,
										   bool abWithUv)
	{
		ParticleScratchGeometry geom;

		PrepareViewport(apFrustum);
		const int lNumParticles = GetParticleNum();
		if(lNumParticles <= 0) return geom;

		// Vertex stream is interleaved-by-stream within one scratch slice:
		// [pos(4f)·V][col(4f)·V][uv(3f)·V]. Wireframe omits uv (8 floats/vert).
		const uint32_t lNumVerts = (uint32_t)lNumParticles * 4;
		const uint32_t lFloatsPerVert = abWithUv ? 11u : 8u;

		cGraphics::FrameContext *cntx = mpGraphics->GetActiveSet();
		RISegmentReq vtxReq = {};
		RISegmentReq idxReq = {};
		if(!mpGraphics->RequestTranslucentVtx(cntx, (size_t)lNumVerts * lFloatsPerVert, &vtxReq))
			return geom;
		if(!mpGraphics->RequestTranslucentIdx(cntx, (size_t)lNumParticles * 6, &idxReq))
			return geom;

		float *pDst = (float*)mpGraphics->translucentVtxBuffer->mappedAddress + vtxReq.elementOffset;
		float *pDstPos = pDst;
		float *pDstCol = pDst + (size_t)lNumVerts * 4;
		float *pDstUv  = abWithUv ? pDst + (size_t)lNumVerts * 8 : NULL;
		if(!BuildViewportVertices(apFrustum, afFrameTime, pDstPos, 4, pDstCol, pDstUv))
			return geom; // distance-faded out

		// Quad index pattern (two tris per particle: 0,1,2, 2,3,0 + q·4).
		uint32_t *pDstIdx = (uint32_t*)mpGraphics->translucentIdxBuffer->mappedAddress + idxReq.elementOffset;
		for(int q = 0; q < lNumParticles; ++q)
		{
			const uint32_t s = (uint32_t)q * 4;
			pDstIdx[q*6 + 0] = s;     pDstIdx[q*6 + 1] = s + 1;
			pDstIdx[q*6 + 2] = s + 2; pDstIdx[q*6 + 3] = s + 2;
			pDstIdx[q*6 + 4] = s + 3; pDstIdx[q*6 + 5] = s;
		}

		geom.valid         = true;
		geom.vertexCount   = lNumVerts;
		geom.indexCount    = (uint32_t)lNumParticles * 6;
		geom.posByteOffset = (size_t)vtxReq.elementOffset * sizeof(float);
		geom.colByteOffset = geom.posByteOffset + (size_t)lNumVerts * 4 * sizeof(float);
		geom.uvByteOffset  = geom.posByteOffset + (size_t)lNumVerts * 8 * sizeof(float);
		geom.idxByteOffset = (size_t)idxReq.elementOffset * sizeof(uint32_t);
		return geom;
	}

	//-----------------------------------------------------------------------

	bool iParticleEmitter::BuildViewportVertices(cFrustum *apFrustum, float afFrameTime,
												 float *apPosArray, int alPosStrideFloats,
												 float *apColArray, float *apUvArray)
	{
		//if(mbUpdateGfx == false) return;

		float *pPosArray = apPosArray;
		float *pColArray = apColArray;

		//////////////////////////
		// Set up color mul
		cColor colorMul = ParticleLinearColor(mpParentSystem->mColor, mpParentSystem->mfBrightness);
		if(mpParentSystem->mpConnectedLight)
		{
			cMaterial *pMaterial = GetMaterial();
			colorMul = ParticleApplyConnectedLight(colorMul,
				ParticleLinearColor(mpParentSystem->mConnectedLightColor, mpParentSystem->mfConnectedLightBrightness),
				pMaterial && pMaterial->GetBlendMode() == eMaterialBlendMode_Add);
		}
		
		//Set alpha based on fade distance.
		if(mpParentSystem->mbFadeAtDistance)
		{
			float fDistSqr = cMath::Vector3DistSqr(mpParentSystem->GetBoundingVolume()->GetWorldCenter(), apFrustum->GetOrigin());
			float fMinStart = mpParentSystem->mfMinFadeDistanceStart;
			float fMaxStart = mpParentSystem->mfMaxFadeDistanceStart;
			float fMinEnd = mpParentSystem->mfMinFadeDistanceEnd;
			float fMaxEnd = mpParentSystem->mfMaxFadeDistanceEnd;

			///////////
			// Below min
			if(fMinStart >0 && fDistSqr < fMinStart* fMinStart)
			{
				if(fDistSqr <= fMinEnd * fMinEnd)
				{
					colorMul.a = 0;
				}
				else
				{
					float fDist = sqrt(fDistSqr);
                    colorMul.a *= (fDist - fMinEnd)/(fMinStart - fMinEnd);
				}
			}
			///////////
			// Above max
			if(fMaxStart >0 && fDistSqr > fMaxStart* fMaxStart)
			{
				if(fDistSqr >= fMaxEnd * fMaxEnd)
				{
					colorMul.a = 0;
				}
				else
				{
					float fDist = sqrt(fDistSqr);
					colorMul.a *= 1 - (fDist - fMaxStart)/(fMaxEnd - fMaxStart);
				}
			}
		}
		//Change color based on alpha
		if(mbMultiplyRGBWithAlpha)
		{
			colorMul.r *= colorMul.a;
			colorMul.g *= colorMul.a;
			colorMul.b *= colorMul.a;
		}

		//Lamp flicker (AMFP); 1 unless a game sets it.
		const float fFlickerMul = mpParentSystem->GetFlickerMultiplier();
		if(fFlickerMul != 1.0f)
		{
			colorMul.r *= fFlickerMul;
			colorMul.g *= fFlickerMul;
			colorMul.b *= fFlickerMul;
			colorMul.a *= fFlickerMul;
		}

		//////////////////////////////
		// If alpha is 0, skip rendering anything
		if(colorMul.a <= 0)
		{
			return false;
		}
		
		//////////////////////////////
		// RENDERING

		const cVector2f vDrawSize = mvDrawSize * ParticleWorldSizeScale(GetWorldMatrix());

		if ( mPEType == ePEType_Beam)
		{
			//				for (int i=0; i<(int)mlNumOfParticles; i++)
			//				{
			//					cParticle *pParticle = mvParticles[i];

			//					for (int j = 0; j < (int) pParticle->mvBeamPoints->size(); j++)
			//					{

			//					}
			//				}

		}
		else
		{
			//////////////////////////////////////////////////
			// UV SET UP — subdivision (animated) UVs when present, otherwise
			// the static quad pattern (matches the VB-creation fill). The
			// persistent-VB wrapper only passes apUvArray for the subdivision
			// case (static UVs already live in the shadow); the scratch path
			// always passes a destination.
			if(apUvArray != NULL)
			{
				float *pTexArray = apUvArray;

				if(mvSubDivUV.size() > 1)
				{
					for(int i=0;i<(int)mlNumOfParticles;i++)
					{
						cParticle *pParticle = mvParticles[i];

						cPESubDivision &subDiv = mvSubDivUV[pParticle->mlSubDivNum];

						SetTex(&pTexArray[i*12 + 0*3],subDiv.mvUV[0]);
						SetTex(&pTexArray[i*12 + 1*3],subDiv.mvUV[1]);
						SetTex(&pTexArray[i*12 + 2*3],subDiv.mvUV[2]);
						SetTex(&pTexArray[i*12 + 3*3],subDiv.mvUV[3]);
					}
				}
				else
				{
					for(int i=0;i<(int)mlNumOfParticles;i++)
					{
						SetTex(&pTexArray[i*12 + 0*3], cVector3f(1,1,0));
						SetTex(&pTexArray[i*12 + 1*3], cVector3f(0,1,0));
						SetTex(&pTexArray[i*12 + 2*3], cVector3f(0,0,0));
						SetTex(&pTexArray[i*12 + 3*3], cVector3f(1,0,0));
					}
				}
			}

			//////////////////////////////////////////////////
			// FIXED POINT
			if(mDrawType == eParticleEmitterType_FixedPoint)
			{
				cVector3f vAdd[4] = {
					cVector3f( vDrawSize.x,-vDrawSize.y,0),
						cVector3f(-vDrawSize.x,-vDrawSize.y,0),
						cVector3f(-vDrawSize.x, vDrawSize.y,0),
						cVector3f( vDrawSize.x, vDrawSize.y,0)
				};
				
				//If this is a reflection, need to invert the ordering.
				if(apFrustum->GetInvertsCullMode())
				{
					for(int i=0; i<4; ++i)	vAdd[i].y = -vAdd[i].y;
				}

				// NEW

				// ---


				int lVtxStride = alPosStrideFloats;
				int lVtxQuadSize = lVtxStride*4;

				for(int i=0;i<(int)mlNumOfParticles;i++)
				{
					cParticle *pParticle = mvParticles[i];

					//This is not the fastest thing possible...
					cVector3f vParticlePos = pParticle->mvPos;	

					if(mCoordSystem == eParticleEmitterCoordSystem_Local){
						vParticlePos = cMath::MatrixMul(GetWorldMatrix(), vParticlePos);
					}

					cVector3f vPos = cMath::MatrixMul(apFrustum->GetViewMatrix(), vParticlePos);
					vPos += cVector3f(pParticle->mvOffset.x, pParticle->mvOffset.y, 0);
					cColor finalColor = pParticle->mColor * colorMul;

					SetPos(&pPosArray[i*lVtxQuadSize + 0*lVtxStride], vPos + vAdd[0]);
					SetCol(&pColArray[i*16 + 0*4], finalColor);

					SetPos(&pPosArray[i*lVtxQuadSize + 1*lVtxStride], vPos + vAdd[1]);
					SetCol(&pColArray[i*16 + 1*4], finalColor);

					SetPos(&pPosArray[i*lVtxQuadSize + 2*lVtxStride], vPos + vAdd[2]);
					SetCol(&pColArray[i*16 + 2*4], finalColor);

					SetPos(&pPosArray[i*lVtxQuadSize + 3*lVtxStride], vPos + vAdd[3]);
					SetCol(&pColArray[i*16 + 3*4], finalColor);
				}
			}
			//////////////////////////////////////////////////
			// DYNAMIC POINT
			else if(mDrawType == eParticleEmitterType_DynamicPoint)
			{
				cVector3f vAdd[4] = {
						cVector3f( vDrawSize.x,-vDrawSize.y,0),
						cVector3f(-vDrawSize.x,-vDrawSize.y,0),
						cVector3f(-vDrawSize.x, vDrawSize.y,0),
						cVector3f( vDrawSize.x, vDrawSize.y,0)
				};

				//If this is a reflection, need to invert the ordering.
				if(apFrustum->GetInvertsCullMode())
				{
					for(int i=0; i<4; ++i)	vAdd[i].y = -vAdd[i].y;
				}
				
				int lVtxStride = alPosStrideFloats;
				int lVtxQuadSize = lVtxStride*4;

				for(int i=0;i<(int)mlNumOfParticles;i++)
				{
					cParticle *pParticle = mvParticles[i];

					//This is not the fastest thing possible
					cVector3f vParticlePos = pParticle->mvPos;


					if(mCoordSystem == eParticleEmitterCoordSystem_Local){
						vParticlePos = cMath::MatrixMul(GetWorldMatrix(), vParticlePos);
					}

					cVector3f vPos = cMath::MatrixMul(apFrustum->GetViewMatrix(), vParticlePos);


					// NEW

					cVector3f vParticleSize = pParticle->mvSize;
					const cVector3f vOffset(pParticle->mvOffset.x, pParticle->mvOffset.y, 0);
					cColor finalColor = pParticle->mColor * colorMul;

					if ( mbUsePartSpin )
					{
						cMatrixf mtxRotationMatrix = cMath::MatrixRotateZ(pParticle->mfSpin);


						SetPos(&pPosArray[i*lVtxQuadSize + 0*lVtxStride], vPos + cMath::MatrixMul(mtxRotationMatrix, (vOffset + vAdd[0])*vParticleSize));
						SetCol(&pColArray[i*16 + 0*4], finalColor);

						SetPos(&pPosArray[i*lVtxQuadSize + 1*lVtxStride], vPos + cMath::MatrixMul(mtxRotationMatrix, (vOffset + vAdd[1])*vParticleSize));
						SetCol(&pColArray[i*16 + 1*4], finalColor);

						SetPos(&pPosArray[i*lVtxQuadSize + 2*lVtxStride], vPos + cMath::MatrixMul(mtxRotationMatrix, (vOffset + vAdd[2])*vParticleSize));
						SetCol(&pColArray[i*16 + 2*4], finalColor);

						SetPos(&pPosArray[i*lVtxQuadSize + 3*lVtxStride], vPos + cMath::MatrixMul(mtxRotationMatrix, (vOffset + vAdd[3])*vParticleSize));
						SetCol(&pColArray[i*16 + 3*4], finalColor);

					}
					else
					{
						//--

						SetPos(&pPosArray[i*lVtxQuadSize + 0*lVtxStride], vPos + (vOffset + vAdd[0])*vParticleSize);
						SetCol(&pColArray[i*16 + 0*4], finalColor);

						SetPos(&pPosArray[i*lVtxQuadSize + 1*lVtxStride], vPos + (vOffset + vAdd[1])*vParticleSize);
						SetCol(&pColArray[i*16 + 1*4], finalColor);

						SetPos(&pPosArray[i*lVtxQuadSize + 2*lVtxStride], vPos + (vOffset + vAdd[2])*vParticleSize);
						SetCol(&pColArray[i*16 + 2*4], finalColor);

						SetPos(&pPosArray[i*lVtxQuadSize + 3*lVtxStride], vPos + (vOffset + vAdd[3])*vParticleSize);
						SetCol(&pColArray[i*16 + 3*4], finalColor);

					}
				}
			}
			//////////////////////////////////////////////////
			// LINE
			else if(mDrawType == eParticleEmitterType_Line)
			{
				int lVtxStride = alPosStrideFloats;
				int lVtxQuadSize = lVtxStride*4;	

				for(int i=0;i<(int)mlNumOfParticles;i++)
				{
					cParticle *pParticle = mvParticles[i];

					//This is not the fastest thing possible...

					cVector3f vParticlePos1 = pParticle->mvPos;
					cVector3f vParticlePos2 = pParticle->mvLastPos;

					if(mCoordSystem == eParticleEmitterCoordSystem_Local){
						vParticlePos1 = cMath::MatrixMul(GetWorldMatrix(), vParticlePos1);
						vParticlePos2 = cMath::MatrixMul(GetWorldMatrix(), vParticlePos2);
					}

					cVector3f vPos1 = cMath::MatrixMul(apFrustum->GetViewMatrix(), vParticlePos1);
					cVector3f vPos2 = cMath::MatrixMul(apFrustum->GetViewMatrix(), vParticlePos2);

					cVector3f vDirY;
					cVector2f vDirX;

					if(vPos1 == vPos2)
					{
						vDirY = cVector3f(0,1,0);
						vDirX = cVector2f(1,0);
					}
					else
					{
						vDirY = vPos1 - vPos2;
						vDirY.Normalize();
						vDirX = cVector2f(vDirY.y,-vDirY.x);
						vDirX.Normalize();
					}

					vDirX = vDirX * vDrawSize.x * pParticle->mvSize.x;
					vDirY = vDirY * vDrawSize.y * pParticle->mvSize.y;

					if(apFrustum->GetInvertsCullMode()) vDirY = vDirY*-1;

					cColor finalColor = pParticle->mColor * colorMul;
					
					SetPos(&pPosArray[i*lVtxQuadSize + 0*lVtxStride], vPos2 + vDirY*-1 + vDirX);
					SetCol(&pColArray[i*16 + 0*4], finalColor);

					SetPos(&pPosArray[i*lVtxQuadSize + 1*lVtxStride], vPos2 + vDirY*-1 + vDirX*-1);
					SetCol(&pColArray[i*16 + 1*4], finalColor);

					SetPos(&pPosArray[i*lVtxQuadSize + 2*lVtxStride], vPos1 + vDirY + vDirX*-1);
					SetCol(&pColArray[i*16 + 2*4], finalColor);

					SetPos(&pPosArray[i*lVtxQuadSize + 3*lVtxStride], vPos1 + vDirY + vDirX);
					SetCol(&pColArray[i*16 + 3*4], finalColor);
				}
			}
			//////////////////////////////////////////////////
			// AXIS
			else if(mDrawType == eParticleEmitterType_Axis)
			{
				if(mlAxisDrawUpdateCount != GetMatrixUpdateCount())
				{
					mlAxisDrawUpdateCount = GetMatrixUpdateCount();
					cMatrixf mtxInv = cMath::MatrixInverse(GetWorldMatrix());
					mvRight = mtxInv.GetRight();
					mvForward = mtxInv.GetForward();
				}

				cVector3f vAdd[4];
				/*= 
				{
				mvRight		 +	mvForward * 1,
				mvRight * -1 +	mvForward * 1,
				mvRight * -1 +	mvForward * -1,
				mvRight		 +	mvForward * -1
				};*/

				int lVtxStride = alPosStrideFloats;
				int lVtxQuadSize = lVtxStride*4;

				for(int i=0;i<(int)mlNumOfParticles;i++)
				{
					cParticle *pParticle = mvParticles[i];

					//This is not the fastest thing possible
					cVector3f vParticlePos = pParticle->mvPos;


					if(mCoordSystem == eParticleEmitterCoordSystem_Local){
						vParticlePos = cMath::MatrixMul(GetWorldMatrix(), vParticlePos);
					}

					cVector3f vPos = vParticlePos;//cMath::MatrixMul(apCamera->GetViewMatrix(), vParticlePos);
					// The inverse-matrix axes already hold 1/scale, so a uniform
					// scale cancels out here, as in retail.
					const cVector2f vSize = pParticle->mvSize * vDrawSize;

					vAdd[0] = mvRight	* vSize.x	 +	mvForward * vSize.y;
					vAdd[1] = mvRight * -vSize.x	 +	mvForward * vSize.y;
					vAdd[2] = mvRight * -vSize.x	 +	mvForward * -vSize.y;
					vAdd[3] = mvRight	* vSize.x	 +	mvForward * -vSize.y;

					cColor finalColor = pParticle->mColor * colorMul;

					SetPos(&pPosArray[i*lVtxQuadSize + 0*lVtxStride], vPos + vAdd[0]);
					SetCol(&pColArray[i*16 + 0*4], finalColor);

					SetPos(&pPosArray[i*lVtxQuadSize + 1*lVtxStride], vPos + vAdd[1]);
					SetCol(&pColArray[i*16 + 1*4], finalColor);

					SetPos(&pPosArray[i*lVtxQuadSize + 2*lVtxStride], vPos + vAdd[2]);
					SetCol(&pColArray[i*16 + 2*4], finalColor);

					SetPos(&pPosArray[i*lVtxQuadSize + 3*lVtxStride], vPos + vAdd[3]);
					SetCol(&pColArray[i*16 + 3*4], finalColor);
				}
			}

		}

		return true;
	}

	//-----------------------------------------------------------------------

	cVertexBuffer* iParticleEmitter::GetVertexBuffer()
	{
		// No persistent VB — renderers build per-frame scratch geometry via
		// BuildViewportVertices. NULL is handled by every caller (the lit renderer's
		// translucent prep / particle pass, wireframe/simple panes, RenderList
		// pointer-compare sorts).
		return NULL;
	}

	//-----------------------------------------------------------------------

	bool iParticleEmitter::IsVisible()
	{ 
		if(IsActive()==false) return false;
		return mbIsVisible; 
	}

	//-----------------------------------------------------------------------

	cBoundingVolume* iParticleEmitter::GetBoundingVolume()
	{
		if(mbUpdateBV)
		{
            cVector3f vMin;
			cVector3f vMax;

			if(mlNumOfParticles >0)
			{
				//Make a bounding volume that encompasses start pos too!
				vMin = GetWorldPosition();
				vMax = GetWorldPosition();

				for(int i=0;i<(int)mlNumOfParticles;i++)
				{
					cParticle *pParticle = mvParticles[i];

					//X
					if(pParticle->mvPos.x < vMin.x)		 vMin.x = pParticle->mvPos.x;
					else if(pParticle->mvPos.x > vMax.x) vMax.x = pParticle->mvPos.x;

					//Y
					if(pParticle->mvPos.y < vMin.y)		 vMin.y = pParticle->mvPos.y;
					else if(pParticle->mvPos.y > vMax.y) vMax.y = pParticle->mvPos.y;

					//Z
					if(pParticle->mvPos.z < vMin.z)		 vMin.z = pParticle->mvPos.z;
					else if(pParticle->mvPos.z > vMax.z) vMax.z = pParticle->mvPos.z;
				}
			}
			else
			{
				vMin = GetWorldPosition();
				vMax = GetWorldPosition();;
			}

			// Local bounds get the world scale from their transform below.
			cVector2f vMaxDrawSize = mvMaxDrawSize;
			if(mCoordSystem != eParticleEmitterCoordSystem_Local)
				vMaxDrawSize = vMaxDrawSize * ParticleWorldSizeScale(GetWorldMatrix());

			/////////////////////////7
			// Add size for axis
			if(mDrawType == eParticleEmitterType_Axis)
			{
				if(mlAxisDrawUpdateCount != GetMatrixUpdateCount())
				{
					mlAxisDrawUpdateCount = GetMatrixUpdateCount();
					cMatrixf mtxInv = cMath::MatrixInverse(GetWorldMatrix());
					mvRight = mtxInv.GetRight();
					mvForward = mtxInv.GetForward();
				}
				
				cVector3f vAdd = mvRight*vMaxDrawSize.x + mvForward*vMaxDrawSize.y;

				vMax += vAdd;
				vMin -= vAdd;
			}
			/////////////////////////7
			// Add size for other particle types.
			else
			{
				vMax += cVector3f(vMaxDrawSize.x,vMaxDrawSize.y, vMaxDrawSize.x);
				vMin -= cVector3f(vMaxDrawSize.x,vMaxDrawSize.y, vMaxDrawSize.x);
			}
			
			mBoundingVolume.SetLocalMinMax(vMin, vMax);

			//Log("Min: (%f, %f, %f) Max: (%f, %f, %f)\n", vMin.x, vMin.y, vMin.z, vMax.x,vMax.y,vMax.z);

			if(mCoordSystem == eParticleEmitterCoordSystem_Local)
			{
				mBoundingVolume.SetTransform(GetWorldMatrix());
			}

			mbUpdateBV = false;
		}

		return &mBoundingVolume;
	}

	//-----------------------------------------------------------------------

	cMatrixf* iParticleEmitter::GetModelMatrix(cFrustum *apFrustum)
	{
		if(apFrustum)
		{
			if(mDrawType == eParticleEmitterType_Axis)
			{
				m_mtxTemp = cMatrixf::Identity;
			}
			//This is really not good...
			else if(mCoordSystem == eParticleEmitterCoordSystem_World)
			{
				m_mtxTemp = cMath::MatrixInverse(apFrustum->GetViewMatrix());
			}
			else
			{
				m_mtxTemp = cMath::MatrixInverse(apFrustum->GetViewMatrix());
				//m_mtxTemp = cMath::MatrixMul(cMath::MatrixInverse(apCamera->GetViewMatrix()), 
				//								GetWorldMatrix());
			}

			//m_mtxTemp.SetTranslation(cVector3f(0,0,0));//GetWorldMatrix().GetTranslation());

			//m_mtxTemp = cMatrixf::Identity;

			//cMatrixf mtxCam = apCamera->GetViewMatrix();
			//Log("MATRIX: %s\n",mtxCam.ToString().c_str());

			return &m_mtxTemp;

		}
		else
		{
			return &GetWorldMatrix();
		}
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PROTECTED METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cParticle* iParticleEmitter::CreateParticle()
	{
		if(mlNumOfParticles == mlMaxParticles) return NULL;
		++mlNumOfParticles;
		return mvParticles[mlNumOfParticles-1];
	}

	//-----------------------------------------------------------------------

	void iParticleEmitter::SwapRemove(unsigned int alIndex)
	{
		if(alIndex < mlNumOfParticles-1)
		{
			cParticle* pTemp = mvParticles[alIndex];
			mvParticles[alIndex] = mvParticles[mlNumOfParticles-1];
			mvParticles[mlNumOfParticles-1] = pTemp;
		}
		mlNumOfParticles--;
	}

	//-----------------------------------------------------------------------

	//-----------------------------------------------------------------------
}

//-----------------------------------------------------------------------
// Script reflection

namespace hpl {

void cEnvironmentParticles::Reflect(IReflection& context) {
  auto binding = context.Class<cEnvironmentParticles>("cEnvironmentParticles");
  binding.Adapter<[](cEnvironmentParticles* self) -> const std::string& { return self->GetName(); }>("const tString& GetName()");
  binding.Adapter<[](cEnvironmentParticles* self, bool visible) { self->SetVisible(visible); return self->IsVisible(); }>("bool SetVisible(bool abX)");
  binding.Method<&cEnvironmentParticles::AddClipArea>("void AddClipArea(iEntity3D@ apClipEntity, bool abSubtractive)");
  binding.Method<&cEnvironmentParticles::RemoveClipArea>("void RemoveClipArea(iEntity3D@ apClipEntity)");
  binding.Method<&cEnvironmentParticles::GetColor>("cColor GetColor()");
  binding.Method<&cEnvironmentParticles::GetGravityVelocity>("cVector3f GetGravityVelocity()");
  binding.Method<&cEnvironmentParticles::GetRotateVelocity>("cVector3f GetRotateVelocity()");
  binding.Method<&cEnvironmentParticles::GetWindVelocity>("cVector3f GetWindVelocity()");
  binding.Method<&cEnvironmentParticles::GetBrightness>("float GetBrightness()");
  binding.Method<&cEnvironmentParticles::GetIterationNum>("float GetIterationNum()");
  binding.Method<&cEnvironmentParticles::GetIterationNumInt>("int GetIterationNumInt()");
  binding.Method<&cEnvironmentParticles::SetBoxDistance>("void SetBoxDistance(float afDistance)");
  binding.Method<&cEnvironmentParticles::SetBrightness>("void SetBrightness(float afX)");
  binding.Method<&cEnvironmentParticles::SetColor>("void SetColor(const cColor&in aCol)");
  binding.Method<&cEnvironmentParticles::SetFadeInEnd>("void SetFadeInEnd(float afX)");
  binding.Method<&cEnvironmentParticles::SetFadeInStart>("void SetFadeInStart(float afX)");
  binding.Method<&cEnvironmentParticles::SetFadeOutEnd>("void SetFadeOutEnd(float afX)");
  binding.Method<&cEnvironmentParticles::SetFadeOutStart>("void SetFadeOutStart(float afX)");
  binding.Method<&cEnvironmentParticles::SetGravityVelocity>("void SetGravityVelocity(const cVector3f&in avVel)");
  binding.Method<&cEnvironmentParticles::SetIterationNum>("void SetIterationNum(float afNum)");
  binding.Method<&cEnvironmentParticles::SetRotateVelocity>("void SetRotateVelocity(const cVector3f&in avVel)");
  binding.Method<&cEnvironmentParticles::SetSpotLight>("void SetSpotLight(cLightSpot@ apSpotLight, float afMul)");
  binding.Method<&cEnvironmentParticles::SetWindVelocity>("void SetWindVelocity(const cVector3f&in avVel)");
}

} // namespace hpl
