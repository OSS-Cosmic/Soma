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

#ifndef LUX_PLAYER_H
#define LUX_PLAYER_H
namespace hpl { class IReflection; }

//----------------------------------------------

#include "LuxBase.h"
#include "LuxEntity.h"

//----------------------------------------------

class cLuxNode_PlayerStart;
class cLuxScriptObject;
class cLuxScriptPlayerState;
class cLuxScriptMoveState;
class cLuxStateArchive;

//----------------------------------------------

// HPL3 scripts treat the player as an entity named "Player" (doorway triggers,
// head tracking, cLux_ID_Entity). Not part of any map's entity list, never saved.
class cLuxPlayerAttachNode : public iEntity3D
{
public:
	cLuxPlayerAttachNode() : iEntity3D("Player") {}
	tString GetEntityType(){ return "PlayerProxy"; }
};

class cLuxPlayerEntityProxy : public iLuxEntity
{
public:
	static const int kID = 0x7FFFFFF0;

	cLuxPlayerEntityProxy();

	/** Points the proxy at the current map and moves it to the character body. */
	void Sync();

	bool CanInteract(iPhysicsBody *apBody){ return false; }
	bool OnInteract(iPhysicsBody *apBody, const cVector3f &avPos){ return false; }
	void GiveDamage(float afAmount, int alStrength){}
	eLuxFocusCrosshair GetFocusCrosshair(iPhysicsBody *apBody, const cVector3f &avPos){ return eLuxFocusCrosshair_Default; }
	iEntity3D* GetAttachEntity(){ Sync(); return &mAttachNode; }
	iLuxEntity_SaveData* CreateSaveData(){ return NULL; }
	int GetBodyNum();
	iPhysicsBody* GetBody(int alIdx);

protected:
	void OnConnectionStateChange(iLuxEntity *apEntity, int alState){}
	void OnUpdate(float afTimeStep){}

private:
	cLuxPlayerAttachNode mAttachNode;
};

//----------------------------------------------

// Retail SOMA cLuxPlayer: a thin host for script class cScrPlayer, whose Init()
// registers script states with AddState / AddMoveState. Owns the camera, health,
// state tables and camera helpers; all gameplay is in script/player/*.hps.
// Methods match the retail script API (hps_api.hps) so they bind automatically.
class cLuxPlayer : public iLuxUpdateable, public iLuxCollideCallbackContainer
{
friend class cLuxHelpFuncs;
friend class cLuxPlayer_SaveData;
friend class cLuxScriptState;
public:
  static void Reflect(hpl::IReflection& context);
	cLuxPlayer();
	~cLuxPlayer();

	///////////////////
	//Main callbacks
	void OnStart();
	void Update(float afTimeStep);
	void PostUpdate(float afTimeStep);
	void Reset();
	void OnDraw(float afFrameTime);
	void LoadUserConfig();
	void SaveUserConfig();
	void OnMapEnter(cLuxMap *apMap);
	void OnMapLeave(cLuxMap *apMap);
	void CreateWorldEntities(cLuxMap *apMap);
	void DestroyWorldEntities(cLuxMap *apMap);
	void OnEnterContainer(const tString& asOldContainer);
	void OnLeaveContainer(const tString& asNewContainer);

	void PlaceAtStartNode(cLuxNode_PlayerStart *apNode);

	////////////////////
	// Data
	cCamera* GetCamera(){ return mpCamera;}
	iCharacterBody* GetCharacterBody(){ return mpCharBody; }
	cLuxPlayerEntityProxy* GetEntityProxy(){ mpEntityProxy->Sync(); return mpEntityProxy; }

	////////////////////
	// Properties
	void SetActive(bool abX){ mbActive = abX; }
	bool IsActive(){ return mbActive;}

	/** Entity_AttachToEntity("player", ...): the character body moves along with the parent's body. */
	bool AttachToParent(iLuxEntity *apParent, const tString &asParentBody, bool abUseRotation, bool abSnapToParent);
	void DetachFromParent(){ mlParentAttachId = -1; }

	void SetHealth(float afX);
	float GetHealth(){ return mfHealth; }
	bool IsDead(){ return mfHealth <=0;}

	int GetBodyNum(){ return mpCharBody ? 1 : 0;}
	iPhysicsBody* GetBody(int alIdx){ return mpCharBody->GetCurrentBody();};

	void SetLookSpeedMul(float afX){ mfLookSpeedMul = afX;}
	float GetLookSpeedMul() { return mfLookSpeedMul;}

	/** Field of view from the options menu (degrees, vertical). Effects still multiply it. */
	void SetFOVDegrees(float afDegrees);
	float GetFOVDegrees();
	/** FOV from game.cfg (or 70 if it has none); used when the profile has no FOV of its own. */
	float GetDefaultFOVDegrees(){ return mfDefaultFOVDegrees; }
	static const float kfMinFOVDegrees;
	static const float kfMaxFOVDegrees;

	////////////////////
	// Free cam
	void SetFreeCamActive(bool abX);
	void SetFreeCamSpeed(float afSpeed){ mfFreeCameraSpeed = afSpeed; }

	////////////////////
	// Script player
	bool LoadScript();
	cLuxScriptObject* GetScriptPlayer(){ return mpScriptPlayer; }

	/** Script-mode input entry points (retail cLuxPlayer::OnAction 0x902070 / OnAnalogInput 0x9021a0). */
	void OnAction(int alAction, bool abPressed) override;
	void OnAnalogInput(int alAnalogId, const cVector3f& avAmount);
	void OnExitPressed();

	void SetCharacterBody(iCharacterBody *apBody);
	iCollideShape* GetCameraCollideShape(){ return NULL; }

	/** Liquid areas the body is inside (retail 0x8eeea0 / 0x8eef80 / 0x8ef010). */
	void AddUsedLiquidArea(iLuxEntity *apArea);
	void RemoveUsedLiquidArea(iLuxEntity *apArea);
	bool GetIsLiquidAreaUsed(iLuxEntity *apArea);
	bool IsInLiquid();
	/** Highest used liquid surface above the feet. */
	float GetLiquidHeight();

	using iLuxCollideCallbackContainer::CheckEntityCollision;
	bool CheckEntityCollision(iLuxEntity *apEntity);
	bool CheckBodyCollision(iPhysicsBody *apBody, cLuxMap *apMap);
	bool CheckCharacterCollision(iCharacterBody *apBody, cLuxMap *apMap);

	/** Script hooks (retail 0x902410, 0x902570, 0x902780, 0x902890, 0x9011d0). */
	void MoveToPosition(const cVector3f& avPos, float afAngle, bool abCrouching);
	void OnUnderwaterEffectActive(bool abX, bool abUseStartAndEndEffects);
	int GetCharacterState();
	void SetCharacterState(int alState);
	void OnGui(float afTimeStep);
	void ResetMapSpecifics();
	void EnterDefaultStates();

	void ResetBasicProperties();

	float GetAverageMoveSpeed(){ return mfAvgMoveSpeed; }
	const cVector3f& GetAverageMoveDirection(){ return mvAvgMoveDir; }

	void ChangeState(int alId);
	int GetCurrentStateId();
	const tString& GetCurrentStateName();
	void ChangeMoveState(int alId);
	int GetCurrentMoveStateId();
	const tString& GetCurrentMoveStateName();
	cLuxScriptMoveState* GetCurrentScriptMoveState(){ return mpCurrentScriptMoveState; }
	cLuxScriptPlayerState* GetCurrentScriptState(){ return mpCurrentScriptState; }

	void AddState(const tString& asName, int alId, const tString& asScriptFile, const tString& asScriptClass);
	void AddMoveState(const tString& asName, int alId, const tString& asScriptFile, const tString& asScriptClass);

	void GiveDamage(float afAmount, int alStrength, int aType, float afMinHealth, const tString& asSource);

	void SetBaseCameraPosAdd(const cVector3f& avVec){ mvBaseCameraPosAdd = avVec; }
	const cVector3f& GetBaseCameraPosAdd(){ return mvBaseCameraPosAdd; }
	void SetCameraPosAdd(int alType, const cVector3f& avVector);
	const cVector3f& GetCameraPosAdd(int alType);
	const cVector3f& GetCameraPosAddGoal(int alType);
	const cVector3f& GetCameraPosAddSum(){ return mvCameraPosAddSum; }
	void MoveCameraPosAdd(int alType, const cVector3f& avGoal, float afAcc, float afSpeed, float afSlowdownDist);

	void EnableCameraLock(float afLocalYawMin, float afLocalYawMax, float afLocalPitchMin, float afLocalPitchMax);
	void DisableCameraLock();
	void RotateCameraTowards(float afAcc, float afSpeedMul, float afMaxSpeed, const cVector3f& avLookAtPos, bool abLocalCoord);
	void SetRotateCameraTarget(const cVector3f& avLookAtPos, bool abLocalCoord);
	float GetRotateCameraTargetDistance();
	bool IsCameraRotateActive(){ return mbCameraRotateActive; }
	void StopCameraRotate(float afDeacc);

	void FadeCameraFOVMulTo(float afX, float afSpeed){ mfFOVMulGoal = afX; mfFOVMulSpeed = afSpeed; }
	void FadeCameraAspectMulTo(float afX, float afSpeed){ mfAspectMulGoal = afX; mfAspectMulSpeed = afSpeed; }
	void FadeCameraRollTo(int alId, float afX, float afSpeedMul, float afMaxSpeed);
	void SetCameraRoll(int alId, float afX);
	float GetDefaultFOV(){ return mfFOV; }
	// HPL3: afTargetFOV is the vertical FOV in radians (-1 = default), afSpeed radians per second.
	void FadeCameraFOVTo(float afTargetFOV, float afSpeed){ mfFOVGoal = afTargetFOV; mfFOVSpeed = afSpeed; mbFOVFading = true; }

	void AutomoveCharBodyTo(float afAcc, float afSpeedMul, float afMaxSpeed, const cVector3f& avPosition);
	void SetAutomoveCharBodyTarget(const cVector3f& avPosition){ mvAutomoveTarget = avPosition; }
	float GetAutoMoveTargetDistance();
	bool IsAutomoveCharBodyActive(){ return mbAutomoveActive; }
	void StopAutomoveCharBody(){ mbAutomoveActive = false; }

	void SetMaxHealth(float afX){ mfMaxHealth = afX; }
	float GetMaxHealth(){ return mfMaxHealth; }

	/** Safe Mode ("exploration mode" in retail): damage never takes health below 0.8. The menu sets it
	 *  just before the new game resets everything, so Reset leaves it alone. */
	void SetExplorationMode(bool abX){ mbExplorationMode = abX; }
	bool GetExplorationMode() const { return mbExplorationMode; }
	void AddHealth(float afX, float afMinHealth);

	using iLuxCollideCallbackContainer::AddCollideCallback;
	void AddCollideCallback(iLuxEntity *apEntity, const tString& asCallbackFunc);

	void SetMaxCameraTrackingAmount(int alSize);
	const cVector2f& GetCameraTrackingAvgMovement(){ return mvCameraTrackingAvg; }

	float GetVisibilityRangeMul();
	void SetVisibilityRangeMul(int alId, float afX);
	void SetVisibilityMaxRange(int alId, float afX);
	float GetVisibilityMaxRange();

	float GetTimeSincePhysicsObjectInteraction(){ return mfTimeSincePhysicsInteraction; }
	void ResetTimeSincePhysicsObjectInteraction(){ mfTimeSincePhysicsInteraction = 0; }

	/** Camera moves, attachment, current states; health and body are in cLuxPlayer_SaveData. */
	void SerializeState(cLuxStateArchive &ar);

private:
	void InitMembers();
	void UpdateParentAttach();
	void DestroyStates();
	void UpdateCameraPosAdd(float afTimeStep);
	void UpdateCameraRotate(float afTimeStep);
	void UpdateAutomoveCharBody(float afTimeStep);
	void UpdateCameraMovementTracking(float afTimeStep);
	void UpdateCameraPropertyFading(float afTimeStep);
	void UpdateAverageMovement(float afTimeStep);
	void CallPlayerDeadCallback(int alType, const tString& asSource);

	struct cScriptMoveVector
	{
		cVector3f mvPos = 0;
		cVector3f mvGoal = 0;
		float mfAcc = 0;
		float mfSpeed = 0;
		float mfMaxSpeed = 0;
		float mfSlowdownDist = 0;
		bool mbMoving = false;
		void Update(float afTimeStep);
		void SerializeState(cLuxStateArchive &ar);
	};
	struct cScriptRoll
	{
		float mfRoll = 0;
		float mfGoal = 0;
		float mfSpeedMul = 0;
		float mfMaxSpeed = 0;
		void SerializeState(cLuxStateArchive &ar);
	};

	cLuxScriptObject *mpScriptPlayer;
	std::map<int, cLuxScriptPlayerState*> m_mapScriptStates;
	std::map<int, cLuxScriptMoveState*> m_mapScriptMoveStates;
	cLuxScriptPlayerState *mpCurrentScriptState;
	cLuxScriptMoveState *mpCurrentScriptMoveState;

	float mfMaxHealth;
	bool mbExplorationMode = false;
	std::vector<int> mvUsedLiquidAreas;
	int mlLiquidCheckCount;
	iCharacterBodyCallback *mpCharBodyCallback;

	cVector3f mvBaseCameraPosAdd;
	cVector3f mvCameraPosAddSum;
	std::map<int, cScriptMoveVector> m_mapCameraPosAdds;
	std::vector<cScriptRoll> mvCameraRolls;

	float mfFOVGoal;
	float mfFOVSpeed;
	bool mbFOVFading;
	float mfUserFOV; // radians, from the user setting

	bool mbCameraLockActive;

	bool mbCameraRotateActive;
	cVector3f mvCameraRotateTarget;
	bool mbCameraRotateLocal;
	float mfCameraRotateAcc;
	float mfCameraRotateSpeedMul;
	float mfCameraRotateMaxSpeed;
	cVector2f mvCameraRotateSpeed; // x pitch, y yaw

	bool mbAutomoveActive;
	cVector3f mvAutomoveTarget;
	float mfAutomoveAcc;
	float mfAutomoveSpeedMul;
	float mfAutomoveMaxSpeed;

	std::vector<float> mvAvgSpeedSamples;
	size_t mlAvgSpeedCount;
	size_t mlAvgSpeedPos;
	float mfAvgMoveSpeed;
	std::vector<cVector3f> mvAvgDirSamples;
	size_t mlAvgDirCount;
	size_t mlAvgDirPos;
	cVector3f mvAvgMoveDir;

	std::vector<cVector2f> mvCameraTracking; // ring buffer of yaw/pitch speed
	size_t mlCameraTrackingCount;
	size_t mlCameraTrackingPos;
	cVector2f mvCameraTrackingAvg;
	cVector2f mvLastCameraAngles; // x yaw, y pitch

	std::map<int, float> m_mapVisibilityRangeMul;
	std::map<int, float> m_mapVisibilityMaxRange;

	float mfTimeSincePhysicsInteraction;


	// Current screen aspect, pulled live from cGraphics (no cached copy — the
	// swapchain is the source of truth, so a resize is picked up immediately).
	float GetScreenAspect() const;

	cCamera *mpCamera;
	iCharacterBody *mpCharBody;
	cLuxPlayerEntityProxy *mpEntityProxy;

	int mlParentAttachId;
	tString msParentAttachBody;
	bool mbParentAttachUseRotation;
	cMatrixf m_mtxParentAttachPrev;

	bool mbActive;
	float mfHealth;
	float mfLookSpeedMul;

	float mfFOV;
	float mfDefaultFOVDegrees;
	float mfAspectMul;
	float mfFOVMul;
	float mfAspectMulGoal;
	float mfFOVMulGoal;
	float mfAspectMulSpeed;
	float mfFOVMulSpeed;

	bool mbFreeCameraActive;
	float mfFreeCameraSpeed;
};

//----------------------------------------------

#endif // LUX_PLAYER_H
