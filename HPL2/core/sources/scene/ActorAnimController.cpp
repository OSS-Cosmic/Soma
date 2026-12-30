#include "scene/ActorAnimController.h"
#include "graphics/Lipsync.h"

#include "impl/Reflection.h"
#include "scene/AnimationState.h"
#include "scene/MeshEntity.h"
#include "system/String.h"
#include "system/Trace.h"

#include <algorithm>

namespace hpl {

	static const float gfVisemeFadeTime = 0.1f;
	static const float gfLipsyncStartTime = 0.03f;

	//-----------------------------------------------------------------------

	cActorAnimController::cActorAnimController(cMeshEntity *apMeshEntity)
	{
		for(int lNum : {17, 12, 9})
		{
			const tString sPrefix = "Visemes_" + cString::ToString(lNum) + "_";
			if(apMeshEntity->GetAnimationStateIndex(sPrefix + "1") < 0) continue;

			for(int i=1; i<=lNum; ++i)
			{
				cAnimationState *pState = apMeshEntity->GetAnimationStateFromName(sPrefix + cString::ToString(i));
				if(pState) mvVisemes.push_back(pState);
			}
			if((int)mvVisemes.size() != lNum)
			{
				HPL_Warning("Scene", false, "'%s' has %d of %d viseme animations. Lipsync will not work", apMeshEntity->GetName().c_str(),
							(int)mvVisemes.size(), lNum);
				mvVisemes.clear();
			}
			break;
		}

		for(cAnimationState *pState : mvVisemes) pState->SetLayer(cAnimationState::kLipsyncLayer);
	}

	//-----------------------------------------------------------------------

	void cActorAnimController::BeginLipsync(std::shared_ptr<const cLipsync> apLipsync)
	{
		StopLipsync();
		if(HasVisemes()==false || apLipsync==nullptr || apLipsync->IsEmpty()) return;

		mpLipsync = std::move(apLipsync);
		mfTime = gfLipsyncStartTime;
	}

	void cActorAnimController::StopLipsync()
	{
		if(mpLipsync==nullptr) return;
		FadeOutVisemes();
		mpLipsync.reset();
	}

	void cActorAnimController::Stop(bool abFadeOut)
	{
		StopLipsync();
		if(abFadeOut) return;
		for(cAnimationState *pState : mvVisemes) pState->FadeOut(0);
	}

	float cActorAnimController::GetLipsyncTimeLeft() const
	{
		return mpLipsync ? std::max(mpLipsync->GetTotalLength() - mfTime, 0.0f) : 0.0f;
	}

	//-----------------------------------------------------------------------

	void cActorAnimController::Update(float afTimeStep)
	{
		if(mpLipsync==nullptr) return;

		mfTime += afTimeStep;
		if(mfTime > mpLipsync->GetTotalLength())
		{
			StopLipsync();
			return;
		}

		float vWeights[cLipsync::kMaxVisemes];
		mpLipsync->GetVisemeWeights(mfTime, (int)mvVisemes.size(), vWeights);

		for(size_t i=0; i<mvVisemes.size(); ++i)
		{
			cAnimationState *pState = mvVisemes[i];
			if(vWeights[i] > 0)
			{
				pState->SetActive(true);
				pState->SetLoop(true);
				pState->SetFadeStep(0);
				pState->SetWeight(vWeights[i]);
			}
			// One that is fading out belongs to the previous lipsync.
			else if(pState->IsFadingOut()==false)
			{
				pState->SetActive(false);
			}
		}
	}

	//-----------------------------------------------------------------------

	void cActorAnimController::FadeOutVisemes()
	{
		for(cAnimationState *pState : mvVisemes)
			if(pState->IsActive()) pState->FadeOut(gfVisemeFadeTime);
	}

	//-----------------------------------------------------------------------

	void cActorAnimController::Reflect(IReflection& context)
	{
		// BeginLipsync(iLipsyncResult@) is not bound: scripts have no way to get a result.
		auto binding = context.Class<cActorAnimController>("cActorAnimController");
		binding.Method<&cActorAnimController::StopLipsync>("void StopLipsync()");
		binding.Method<&cActorAnimController::Stop>("void Stop(bool abFadeOut=false)");
	}

};
