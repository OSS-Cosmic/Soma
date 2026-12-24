#ifndef HPL_ACTOR_ANIM_CONTROLLER_H
#define HPL_ACTOR_ANIM_CONTROLLER_H

#include "graphics/Lipsync.h"

#include <memory>
#include <vector>

namespace hpl {
	class IReflection;

	class cAnimationState;
	class cMeshEntity;

	/**
	 * Plays lipsync on a character by driving its viseme animations (retail SOMA
	 * cActorAnimController). These are named Visemes_17_1..17, Visemes_12_1..12 or
	 * Visemes_9_1..9 and play in their own layer, on top of the body animation.
	 * Not ported: gestures and emotions.
	 */
	class cActorAnimController
	{
	public:
		static void Reflect(IReflection& context);

		explicit cActorAnimController(cMeshEntity *apMeshEntity);

		bool HasVisemes() const { return mvVisemes.empty()==false; }

		void BeginLipsync(std::shared_ptr<const cLipsync> apLipsync);
		void StopLipsync();
		void Stop(bool abFadeOut);

		/** Seconds until the current lipsync ends, 0 if there is none. */
		float GetLipsyncTimeLeft() const;

		/** Called by the mesh entity before its animations are applied. */
		void Update(float afTimeStep);

	private:
		void FadeOutVisemes();

		std::vector<cAnimationState*> mvVisemes; // Owned by the mesh entity
		std::shared_ptr<const cLipsync> mpLipsync;
		float mfTime = 0;
	};

};
#endif // HPL_ACTOR_ANIM_CONTROLLER_H
