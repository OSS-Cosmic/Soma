// Scene script reflection: each class's Reflect lives in its own source file.
#include "impl/Reflection.h"
#include "scene/ActorAnimController.h"
#include "scene/AnimationState.h"
#include "scene/Beam.h"
#include "scene/BillBoard.h"
#include "scene/Camera.h"
#include "scene/Entity3D.h"
#include "scene/FogArea.h"
#include "scene/ForceField.h"
#include "scene/GuiSetEntity.h"
#include "scene/Light.h"
#include "scene/LensFlare.h"
#include "scene/LightDirectional.h"
#include "scene/LightPoint.h"
#include "scene/LightSpot.h"
#include "scene/MeshEntity.h"
#include "scene/Node3D.h"
#include "scene/ParticleSystem.h"
#include "scene/EnvironmentParticles.h"
#include "scene/RopeEntity.h"
#include "scene/SoundEntity.h"
#include "scene/SubMeshEntity.h"
#include "scene/Viewport.h"
#include "scene/World.h"

namespace hpl {

void ReflectScene(IReflection& context) {
  cActorAnimController::Reflect(context);
  cAnimationState::Reflect(context);
  cBeam::Reflect(context);
  cBeamEnd::Reflect(context);
  cBillboard::Reflect(context);
  cCamera::Reflect(context);
  cFogArea::Reflect(context);
  cForceField::Reflect(context);
  cForceFieldIterator::Reflect(context);
  cSoundEntityIterator::Reflect(context);
  cGuiSetEntity::Reflect(context);
  cLensFlare::Reflect(context);
  cLensFlareIterator::Reflect(context);
  cLightDirectional::Reflect(context);
  cLightPoint::Reflect(context);
  cLightSpot::Reflect(context);
  cMeshEntity::Reflect(context);
  cNode3D::Reflect(context);
  cParticleSystem::Reflect(context);
  cRopeEntity::Reflect(context);
  cSoundEntity::Reflect(context);
  cSubMeshEntity::Reflect(context);
  cViewport::Reflect(context);
  cEnvironmentParticles::Reflect(context);
  cWorld::Reflect(context);
  iEntity3D::Reflect(context);
  iLight::Reflect(context);
}

} // namespace hpl
