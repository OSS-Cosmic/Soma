#ifndef LUX_CRITTER_H
#define LUX_CRITTER_H

// SOMA critters (EntityTypes.cfg CritterType: fish, crabs, nautilus, spiders).
// Port of retail cLuxCritter: the type's script class (cScrCritterFishSmall,
// ...) adds steering terms to mvWantedVel every variable update; the native
// side integrates the velocity, turns and places the mesh, and drives the
// move / idle animation from the speed.

#include "LuxProp_Script.h"
#include "LuxEntityComponent.h"

#include <vector>

namespace hpl { class IReflection; }

class cLuxCritter;

//----------------------------------------------

// Critters sharing a GroupEntityName (retail cLuxCritterGroup): flocking
// neighbours and the entity the school stays around.
class cLuxCritterGroup
{
public:
	cLuxCritterGroup(const tString& asName, cLuxMap *apMap, iLuxEntity *apCenterEntity);

	iLuxEntity* GetCenterEntity();
	const cVector3f& GetGroupCenter();

	tString msName;
	cLuxMap *mpMap;
	int mlCenterEntityID;
	std::vector<cLuxCritter*> mvCritters;

private:
	double mfCenterTime = -1;
	cVector3f mvCenter = 0;
};

//----------------------------------------------

class cLuxCritter : public cLuxProp_Script
{
typedef cLuxProp_Script super_class;
friend class cLuxCritterLoader;
public:
	static void Reflect(hpl::IReflection& context);

	cLuxCritter(const tString &asName, int alID, cLuxMap *apMap);
	~cLuxCritter();

	void OnSetupAfterLoad(cWorld *apWorld);
	void AfterWorldLoad();
	void UpdatePropSpecific(float afTimeStep);
	void BeforePropDestruction();
	void SerializeState(cLuxStateArchive &ar) override;

	//////////////////////
	// Script API
	cVector3f GetPosition();
	float GetDistanceToPlayerSqr();
	float GetDistanceToPlayer(bool abPlanar);
	float GetDistanceToPos(const cVector3f& avPos, bool abPlanar);

	void SetGroup(const tString& asEntityName);
	void SetGroup(iLuxEntity *apEntity);

	cVector3f Move_GetWanderAdd2D(float afLength, float afRadius, float afTimeStep);
	cVector3f Move_GetWanderAdd3D(float afLength, float afRadius, float afTimeStep);
	cVector3f Move_GetTowardPlayerAdd(bool abNormalize, float afTimeStep);
	cVector3f Move_GetTowardPosAdd(const cVector3f& avPos, bool abNormalize, float afTimeStep);
	cVector3f Move_GetTowardCenterAdd(float afTimeStep);
	cVector3f Move_GetFlockingAdd(float afCenterMul, float afCenterYMul, float afSeparationMul, float afAlignmentMul,
								  float afCohesionMul, int alMaxMemberChecks, float afTimeStep);
	cVector3f Move_GetTowardsGroundAdd(float afMaxHeight, float afTimeStep);
	cVector3f Move_GetWallAvoidAdd(float afDistanceForward, float afTimeStep);
	cVector3f Move_GetStopAdd(float afAmount, float afTimeStep);
	void Move_ChangeMaxSpeed(float afGoal, float afAcc, float afTimeStep);
	cVector3f Move_Normalize(const cVector3f& avVec);

	const cVector3f& GetOrientationAngles() const { return mvAngles; }
	/** Rotation from mesh model space to the critter's orientation frame. */
	const cMatrixf& GetMeshOffsetRotation() const { return m_mtxMeshOffsetRot; }
	bool IsDisabledByDistance() const { return mbDisabledByDistance; }

	//////////////////////
	// Script properties (names as in hps_api.hps)
	cVector3f mvWantedVel = 0;
	cVector3f mvGravityVel = 0;
	cVector3f mvGroundNormal = cVector3f(0,1,0);
	cVector3f mvWallAvoidNormal = 0;
	cVector3f mvWallAvoidPosition = 0;
	bool mbWallAvoidDetected = false;
	int mlAnimState = 0;
	tString msMoveAnim = "Move";
	tString msIdleAnim = "Idle";
	float mfMaxVelocity = 1;
	float mfMaxGravityVelocity = 5;
	float mfTurnSpeedMul = 10;
	float mfMaxTurnSpeed = 6;
	float mfForwardRotationYOffset = 0;

	bool mbTestCollision = true;
	bool mbUseRayCollision = true;
	bool mbIsFlying = false;
	bool mbCanRunOnWalls = false;
	bool mbAlignToGround = false;
	float mfNotRenderedCount = 0;

private:
	void SetPosition(const cVector3f& avPos);
	bool IsFarFromPlayer();
	bool CastRay(const cVector3f& avStart, const cVector3f& avEnd, float *apT, cVector3f *apNormal, cVector3f *apPoint);
	cVector3f RemoveGroundComponent(const cVector3f& avVec);

	void UpdateEnabled(float afTimeStep);
	void UpdateMovement(float afTimeStep);
	void UpdateGroundAlign(float afTimeStep);
	void UpdateMesh(float afTimeStep);
	void UpdateAnimation(float afTimeStep);
	void DoRayCollision(const cVector3f& avVelAdd, const cVector3f& avGravityAdd);
	void DoShapeCollision(const cVector3f& avVelAdd, const cVector3f& avGravityAdd);
	void LeaveGroup();

	// .ent / map variables
	float mfMaxEnabledDistance = 0;
	float mfMaxAnimationDistance = 10;
	bool mbDisableAtMaxDistance = false;
	cVector3f mvMeshRotationOffset = 0;
	tString msGroupEntityName;

	bool mbUpdateAnimation = true;
	bool mbDisabledByDistance = false;

	// Orientation: Euler angles (pitch, yaw, roll) and the forward they give.
	cVector3f mvAngles = 0;
	cVector3f mvForward = cVector3f(0,0,1);
	float mfSpeed = 0;
	std::vector<cVector3f> mvDirHistory;
	size_t mlDirCount = 0, mlDirIndex = 0;

	std::vector<cVector3f> mvNormalHistory;
	size_t mlNormalCount = 0, mlNormalIndex = 0;
	float mfGroundAlignCount = 0;

	float mfGroundDistance = -1;
	float mfGroundCheckCount = 0;
	float mfWallAvoidCount = 0;

	// Mesh placement relative to position * orientation, and the sub meshes
	// relative to the mesh (meshes without a skeleton move per sub mesh).
	cMatrixf m_mtxMeshOffset = cMatrixf::Identity;
	cMatrixf m_mtxMeshOffsetRot = cMatrixf::Identity;
	std::vector<cMatrixf> mvSubMeshOffsets;

	cLuxCritterGroup *mpGroup = NULL;
};

//----------------------------------------------

// Retail cLuxBackboneTail: the listed bones take the orientation the entity
// had a bone-distance of travel ago, so the tail trails behind in turns.
class cLuxBackboneTail : public iLuxEntityComponent
{
public:
	static void Reflect(hpl::IReflection& context);
	explicit cLuxBackboneTail(iLuxEntity *apEntity) : iLuxEntityComponent(apEntity, 8) {}

	void Setup(const std::vector<tString>& avBoneNames);
	void LoadFromVariables(cResourceVarsObject *apVars);
	void SetStiffness(float afX) { mfStiffness = afX; }
	void SetMaxTrailSize(int alX);
	void SetAddTrailFreq(float afX) { mfAddTrailInterval = afX > 0 ? 1.0f / afX : 0; }

	void Update(float afTimeStep);

private:
	struct cBone { cBoneState *mpState; float mfDistance; cMatrixf m_mtxParentRot; cVector3f mvLocalPos; };
	struct cTrail { cQuaternion mqRotation; float mfDistance; };

	const cTrail& Trail(size_t alAge) const; // 0 = newest

	std::vector<cBone> mvBones;
	std::vector<cTrail> mvTrail;
	size_t mlTrailCount = 0, mlTrailIndex = 0;
	float mfTotalLength = 0;
	cVector3f mvLastPos = 0;
	cVector3f mvLastAngles = 0;
	float mfAddTrailCount = 0;
	float mfAddTrailInterval = 0.1f;
	float mfStiffness = 1;
};

//----------------------------------------------

class cLuxCritterLoader : public cLuxPropLoader_Script
{
public:
	cLuxCritterLoader(const tString& asName, const tString& asScriptFile, const tString& asScriptClass, bool abForceFullGameSave);

	iLuxProp *CreateProp(const tString& asName, int alID, cLuxMap *apMap);
	void LoadVariables(iLuxProp *apProp, tinyxml2::XMLElement *apRootElem);
	void LoadInstanceVariables(iLuxProp *apProp, cResourceVarsObject *apInstanceVars);
};

//----------------------------------------------

/** The entity as a critter, NULL for anything else. */
cLuxCritter* LuxToCritter(iLuxEntity *apEntity);

#endif // LUX_CRITTER_H
