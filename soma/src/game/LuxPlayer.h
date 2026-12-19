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

namespace hpl { class ReflectContext; }

//----------------------------------------------

#include "LuxBase.h"
#include "LuxEntity.h"

//----------------------------------------------

class iLuxMoveState;
class iLuxPlayerState;

class cLuxPlayerLightLevel;
class cLuxPlayerInDarkness;
class cLuxPlayerHudEffect;
class cLuxPlayerLean;
class cLuxPlayerDeath;
class cLuxPlayerLantern;
class cLuxPlayerSanity;
class cLuxPlayerLookAt;
class cLuxPlayerFlashback;
class cLuxPlayerHurt;
class cLuxPlayerSpawnPS;
class cLuxPlayerCamDirEffects;
class cLuxPlayerInsanityCollapse;
class cLuxNode_PlayerStart;

class cLuxPlayerHands;

class cLuxScriptObject;
class cLuxScriptPlayerState;
class cLuxScriptMoveState;

//----------------------------------------------

enum eLuxFocusIconStyle
{
	eLuxFocusIconStyle_Default,
	eLuxFocusIconStyle_Simple,

	eFocusIconStyle_LastEnum,
};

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

class cLuxPlayer : public iLuxUpdateable, public iLuxCollideCallbackContainer
{
friend class cLuxPlayer_SaveData;
friend class cLuxHelpFuncs;
public:	
  static void Reflect(hpl::ReflectContext& context);
	cLuxPlayer();
	~cLuxPlayer();
	
	///////////////////
	//Main callbacks
	void LoadFonts();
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
	
	void RenderSolid(DebugDraw* apDebugDraw);
	void RenderTrans(cRendererCallbackFunctions* apFunctions);

	////////////////////
	// Actions
	void GiveDamage(float afAmount, int alStrength, eLuxDamageType aType, bool abSpinHead, bool abLethal);
	
	void GiveSanityDamage(float afAmount);
	void LowerSanity(float afAmount, bool abUseEffect);

	void Move(eCharDir aDir, float afMul);
	void AddYaw(float afAmount);
	void AddPitch(float afAmount);
	void SetLean(float afMul);
	void AddLean(float afAdd);
	
	void Scroll(float afAmount);
	
	void DoAction(eLuxPlayerAction aAction, bool abPressed);
	
	void Run(bool abPressed);
	void Jump(bool abPressed);
	void Crouch(bool abPressed);
	
	void ChangeState(eLuxPlayerState aState);
	eLuxPlayerState GetCurrentState(){ return mState;}
	iLuxPlayerState* GetStateData(eLuxPlayerState aState){ return mvStates[aState];}
	// SOMA script states use ids past the native state table: no native data then.
	iLuxPlayerState* GetCurrentStateData(){ return (size_t)mState < mvStates.size() ? mvStates[mState] : NULL;}

	void ChangeMoveState(eLuxMoveState aState);
	eLuxMoveState GetCurrentMoveState(){ return mMoveState;}
	iLuxMoveState* GetMoveStateData(eLuxMoveState aState){ return mvMoveStates[aState];}
	iLuxMoveState* GetCurrentMoveStateData(){ return mvMoveStates[mMoveState];}
	
	void MoveHeadPosAdd(eLuxHeadPosAdd aType, const cVector3f& avGoal, float afSpeed, float afSlowdownDist);

	void PlaceAtStartNode(cLuxNode_PlayerStart *apNode);

	////////////////////
	// Data
	cCamera* GetCamera(){ return mpCamera;}
	iCharacterBody* GetCharacterBody(){ return mpCharBody; }
	cLuxPlayerEntityProxy* GetEntityProxy(){ mpEntityProxy->Sync(); return mpEntityProxy; }

	////////////////////
	// Variables Properties
	void SetHeadPosAdd(eLuxHeadPosAdd aType, const cVector3f& avVector);
	const cVector3f& GetHeadPosAdd(eLuxHeadPosAdd aType);
	const cVector3f& GetHeadPosAddSum(){ return mvHeadPosAddSum; }

	////////////////////
	// Properties
	void SetActive(bool abX);
	bool IsActive(){ return mbActive;}

	void SetUsePermaDeath(bool abX){mbUsePermaDeath = abX;}
	bool UsePermaDeath(){ return mbUsePermaDeath;}

	void SetCurrentPermaDeathSound(const tString& asSound){ msCurrentPermaDeathSound = asSound;}
	const tString& GetCurrentPermaDeathSound(){ return msCurrentPermaDeathSound;}

	void SetHealth(float afX);
	void SetSanity(float afX);
	void SetLampOil(float afX);

	void AddHealth(float afX);
	void AddSanity(float afX, bool abShowEffect=true);
	void AddLampOil(float afX);

	float GetHealth(){ return mfHealth; }
	float GetSanity(){ return mfSanity; }
	float GetLampOil(){ return mfLampOil; }

	float GetTerror(){ return mfTerror; }
	
	void SetTerror(float afX){ mfTerror=afX; }
	void AddTerrorEnemy(iLuxEnemy *apEnemy);
	void RemoveTerrorEnemy(iLuxEnemy *apEnemy);
	void ClearTerrorEnemies();
	void StopTerrorSound();

	int GetBodyNum(){ return 1;}
	iPhysicsBody* GetBody(int alIdx){ return mpCharBody->GetCurrentBody();};

	bool IsInWater(){ return mbIsInWater;}
	void SetIsInWater(bool abX){ mbIsInWater = abX;}
	void SetWaterStepSound(const tString& asStepSound){ msWaterStepSound = asStepSound; }
	const tString& GetWaterStepSound(){ return msWaterStepSound; }
	void SetWaterSpeedMul(float afX){ mfWaterSpeedMul = afX;}
	float GetWaterSpeedMul(){ return mfWaterSpeedMul;}

	void SetLookSpeedMul(float afX){ mfLookSpeedMul = afX;}
	float GetLookSpeedMul() { return mfLookSpeedMul;}

	void SetFocusText(const tWString &asText);

	int GetCoins(){ return mlCoins;}
	void SetCoins(int alX){ mlCoins = alX;}
	void AddCoins(int alX);

	int GetTinderboxes(){ return mlTinderboxes;}
	void SetTinderboxes(int alX){ mlTinderboxes = alX; }
	void AddTinderboxes(int alX){ mlTinderboxes += alX; }
	
	bool IsDead(){ return mfHealth <=0;}

	float GetDefaultMass() {return mfDefaultMass;}

	const cVector3f& GetCameraPosAdd() { return mvCameraPosAdd;}

	const cVector3f& GetBodySize(){ return mvBodySize;}
	const cVector3f& GetBodyCrouchSize(){ return mvBodyCrouchSize;}
	
	bool GetPressedMove(){ return mbPressedMove;}
	bool IsPressingRun(){ return mbPressingRun;}
	bool IsPressingJump(){ return mbPressingJump;}

	void SetJumpDisabled(bool abX){ mbJumpDisabled = abX;}
	bool GetJumpDisabled(){ return mbJumpDisabled;}

	void SetCrouchDisabled(bool abX){ mbCrouchDisabled = abX; }
	bool GetCrouchDisabled() { return mbCrouchDisabled; }

	void SetSanityDrainDisabled(bool abX){ mbSanityDrainDisabled = abX;}
	bool GetSanityDrainDisabled(){ return mbSanityDrainDisabled;}
	/** Blocks every sanity loss (darkness, enemies, script damage), unlike SetSanityDrainDisabled which only stops the darkness drain. */
	void SetGlobalSanityDrainDisabled(bool abX){ mbGlobalSanityDrainDisabled = abX;}
	bool GetGlobalSanityDrainDisabled(){ return mbGlobalSanityDrainDisabled;}

	float GetInteractionMoveSpeedMul(){ return mfInteractionMoveSpeedMul;}
	void SetInteractionMoveSpeedMul(float afX){ mfInteractionMoveSpeedMul = afX;}

	void SetEventMoveSpeedMul(float afX){ mfEventMoveSpeedMul = afX;}
	void SetEventRunSpeedMul(float afX){ mfEventRunSpeedMul = afX;}
	float GetEventMoveSpeedMul(){ return mfEventMoveSpeedMul;}
	float GetEventRunSpeedMul(){ return mfEventRunSpeedMul;}
	
	void SetScriptMoveSpeedMul(float afX){ mfScriptMoveSpeedMul = afX;}
	void SetScriptRunSpeedMul(float afX){ mfScriptRunSpeedMul = afX;}
	float GetScriptMoveSpeedMul(){ return mfScriptMoveSpeedMul;}
	float GetScriptRunSpeedMul(){ return mfScriptRunSpeedMul;}

	void SetHurtMoveSpeedMul(float afX){ mfHurtMoveSpeedMul = afX;}
	float GetHurtMoveSpeedMul(){ return mfHurtMoveSpeedMul;}

	void SetInsanityCollapseSpeedMul(float afX){ mfInsanityCollapseSpeedMul = afX;}
	float GetInsanityCollapseSpeedMul(){ return mfInsanityCollapseSpeedMul;}
	
	void SetScriptJumpForceMul(float afX){ mfScriptJumpForceMul = afX;}
	float GetScriptJumpForceMul(){ return mfScriptJumpForceMul;}

	void SetCurrentFocusDistance(float afX){ mfCurrentFocusDistance = afX;}
	
	void SetEntityInFocus(iLuxEntity *apEntity){ mpEntityInFocus =apEntity;}
	iLuxEntity* GetEntityInFocus(){ return mpEntityInFocus;}


	void SetBodyInFocus(iPhysicsBody *apBody){ mpBodyInFocus =apBody;}
	iPhysicsBody* GetBodyInFocus(){ return mpBodyInFocus;}

	void SetScriptShowFocusIconAndCrossHair(bool abX){ mbScriptShowFocusIconAndCrossHair = abX;}
	
	void SetCurrentHandObjectDrawn(bool abX);

	float GetAvgSpeed(){ return mfAvgSpeed; }

	void FadeFOVMulTo(float afX, float afSpeed);
	void FadeAspectMulTo(float afX, float afSpeed);
	void FadeRollTo(float afX, float afSpeedMul, float afMaxSpeed);
	void FadeLeanRollTo(float afX, float afSpeedMul, float afMaxSpeed);
	void SetRoll(float afX);

	bool GetNoFallDamage(){ return mbNoFallDamage;}
	void SetNoFallDamage(bool abX){ mbNoFallDamage = abX;}

	bool GetShowCrosshair() { return mbShowCrossHair; }
	void SetShowCrosshair(bool abX) { mbShowCrossHair = abX; }

	/** Field of view from the options menu (degrees, vertical). Effects still multiply it. */
	void SetFOVDegrees(float afDegrees);
	float GetFOVDegrees();
	/** FOV from game.cfg (or 70 if it has none); used when the profile has no FOV of its own. */
	float GetDefaultFOVDegrees(){ return mfDefaultFOVDegrees; }

	static const float kfMinFOVDegrees;
	static const float kfMaxFOVDegrees;

	eLuxFocusIconStyle GetFocusIconStyle() { return mFocusIconStyle; }
	void SetFocusIconStyle(eLuxFocusIconStyle aX) { mFocusIconStyle = aX; }

	static eLuxFocusIconStyle StringToFocusIconStyle(const tString& asX);
	static tString FocusIconStyleToString(eLuxFocusIconStyle aX);
	
	////////////////////
	// Free cam
	void SetFreeCamActive(bool abX);
	void SetFreeCamSpeed(float afSpeed);
	
	////////////////////
	// Helpers
	cLuxPlayerLightLevel *GetHelperLightLevel(){ return mpHelperLightLevel;}
	cLuxPlayerInDarkness *GetHelperInDarkness(){ return mpHelperInDarkness;}
	cLuxPlayerHudEffect *GetHelperHudEffect(){ return mpHudEffect;}
	cLuxPlayerLantern *GetHelperLantern(){ return mpLantern;}
	cLuxPlayerSanity *GetHelperSanity(){ return mpSanity; }
	cLuxPlayerLookAt *GetHelperLookAt(){ return mpLookAt; }
	cLuxPlayerDeath *GetHelperDeath(){ return mpDeath; }
	cLuxPlayerFlashback *GetHelperFlashback(){ return mpFlashback; }
	cLuxPlayerSpawnPS* GetHelperSpawnPS(){ return mpSpawnPS;}
	cLuxPlayerCamDirEffects* GetCamDirEffects(){ return mpCamDirEffects;}
	cLuxPlayerInsanityCollapse* GetInsanityCollapse(){ return mpInsanityCollapse;}

	cLuxPlayerHands* GetHands(){ return mpHands;}

	void RunHelperMessage(eUpdateableMessage aMessage, float afX);
	void RunHelperLuxMessage(eLuxUpdateableMessage aMessage, void *apData);

	////////////////////////////////////////////////
	// SOMA (HPL3) script player
	//
	// When game.cfg names ScriptFiles/Player (retail SOMA data), the player runs
	// like retail Soma.bin: this class is a thin host for script class cScrPlayer,
	// whose Init() registers script states with AddState / AddMoveState. The
	// Amnesia states and helpers above are then idle. Methods below match the
	// retail cLuxPlayer script API (hps_api.hps) so they bind automatically.
	bool IsScriptMode(){ return mbScriptMode; }
	bool LoadScript();
	cLuxScriptObject* GetScriptPlayer(){ return mpScriptPlayer; }

	/** Script-mode input entry points (retail cLuxPlayer::OnAction 0x902070 / OnAnalogInput 0x9021a0). */
	void OnAction(int alAction, bool abPressed) override;
	void OnAnalogInput(int alAnalogId, const cVector3f& avAmount);
	void OnExitPressed();

	void SetCharacterBody(iCharacterBody *apBody);
	iCollideShape* GetCameraCollideShape(){ return NULL; }

	bool IsInLiquid(){ return mbIsInWater; }
	float GetLiquidHeight(){ return mfLiquidHeight; }
	void SetLiquidHeight(float afX){ mfLiquidHeight = afX; }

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
	void AddHealth(float afX, float afMinHealth);

	using iLuxCollideCallbackContainer::AddCollideCallback;
	void AddCollideCallback(iLuxEntity *apEntity, const tString& asCallbackFunc);

	void SetMaxCameraTrackingAmount(int alSize){ mlMaxCameraTracking = alSize > 0 ? alSize : 1; }
	const cVector2f& GetCameraTrackingAvgMovement(){ return mvCameraTrackingAvg; }

	float GetVisibilityRangeMul();
	void SetVisibilityRangeMul(int alId, float afX);
	void SetVisibilityMaxRange(int alId, float afX);
	float GetVisibilityMaxRange();

	float GetTimeSincePhysicsObjectInteraction(){ return mfTimeSincePhysicsInteraction; }
	void ResetTimeSincePhysicsObjectInteraction(){ mfTimeSincePhysicsInteraction = 0; }

private:
	void ScriptInitMembers();
	void ScriptUpdate(float afTimeStep);
	void ScriptPostUpdate(float afTimeStep);
	void ScriptReset();
	void ScriptOnMapEnter(cLuxMap *apMap);
	void ScriptOnMapLeave(cLuxMap *apMap);
	void ScriptCreateWorldEntities(cLuxMap *apMap);
	void ScriptDestroyWorldEntities(cLuxMap *apMap);
	void ScriptPlaceAtStartNode(cLuxNode_PlayerStart *apNode);
	void ScriptDestroyStates();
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
	};
	struct cScriptRoll
	{
		float mfRoll = 0;
		float mfGoal = 0;
		float mfSpeedMul = 0;
		float mfMaxSpeed = 0;
	};

	bool mbScriptMode;
	cLuxScriptObject *mpScriptPlayer;
	std::map<int, cLuxScriptPlayerState*> m_mapScriptStates;
	std::map<int, cLuxScriptMoveState*> m_mapScriptMoveStates;
	cLuxScriptPlayerState *mpCurrentScriptState;
	cLuxScriptMoveState *mpCurrentScriptMoveState;

	float mfMaxHealth;
	float mfLiquidHeight;

	cVector3f mvBaseCameraPosAdd;
	cVector3f mvCameraPosAddSum;
	std::map<int, cScriptMoveVector> m_mapCameraPosAdds;
	std::vector<cScriptRoll> mvCameraRolls;

	float mfFOVGoal;
	float mfFOVSpeed;
	bool mbFOVFading;
	float mfUserFOV; // radians, from the user setting

	bool mbCameraLockActive;
	cVector2f mvCameraLockYaw;
	cVector2f mvCameraLockPitch;

	bool mbCameraRotateActive;
	cVector3f mvCameraRotateTarget;
	bool mbCameraRotateLocal;
	float mfCameraRotateAcc;
	float mfCameraRotateSpeedMul;
	float mfCameraRotateMaxSpeed;
	float mfCameraRotateSpeed;
	float mfCameraRotateDeacc;

	bool mbAutomoveActive;
	cVector3f mvAutomoveTarget;
	float mfAutomoveAcc;
	float mfAutomoveSpeedMul;
	float mfAutomoveMaxSpeed;
	float mfAutomoveSpeed;

	std::vector<float> mvAvgSpeedSamples;
	size_t mlAvgSpeedCount;
	size_t mlAvgSpeedPos;
	float mfAvgMoveSpeed;
	std::vector<cVector3f> mvAvgDirSamples;
	size_t mlAvgDirCount;
	size_t mlAvgDirPos;
	cVector3f mvAvgMoveDir;

	int mlMaxCameraTracking;
	std::vector<cVector2f> mlstCameraTracking;
	cVector2f mvCameraTrackingAvg;
	cVector2f mvLastCameraAngles;

	std::map<int, float> m_mapVisibilityRangeMul;
	std::map<int, float> m_mapVisibilityMaxRange;

	float mfTimeSincePhysicsInteraction;

private:
	bool CanDrawCrossHair();
	void DrawHud(float afFrameTime);

	// Current screen aspect, pulled live from cGraphics (no cached copy — the
	// swapchain is the source of truth, so a resize is picked up immediately).
	float GetScreenAspect() const;

	void UpdateHeadPosAdd(float afTimeStep);
	void UpdateCamera(float afTimeStep);
	void UpdateTerror(float afTimeStep);
	void UpdateLean(float afTimeStep);
	void UpdateFocusText(float afTimeStep);
	void UpdateAvgSpeed(float afTimeStep);
	
	void SpinHead(float afSpeed);
	void UpdateHeadSpin(float afTimeStep);

	void CreateCharacterBody(iPhysicsWorld *apPhysicsWorld);

	cCamera *mpCamera;
	iCharacterBody *mpCharBody;
	cLuxPlayerEntityProxy *mpEntityProxy;

	///////////////////////////////
	// Variables
	bool mbActive;

	bool mbUsePermaDeath;
	tString msCurrentPermaDeathSound;

	bool mbNoFallDamage;

	eLuxPlayerState mState;
	eLuxMoveState mMoveState;

	float mfHealth;
	float mfSanity;
	float mfLampOil;
	float mfTerror;
	int mlCoins;
	int mlTinderboxes;

	bool mbPressedMove;
	bool mbPressingRun;
	bool mbPressingJump;

	bool mbIsInWater;
	tString msWaterStepSound;
	float mfWaterSpeedMul;

	float mfInteractionMoveSpeedMul;

	float mfLookSpeedMul;

	bool mbJumpDisabled;
	bool mbCrouchDisabled;
	bool mbSanityDrainDisabled;
	bool mbGlobalSanityDrainDisabled;

	float mfEventMoveSpeedMul;
	float mfEventRunSpeedMul;

	float mfScriptMoveSpeedMul;
	float mfScriptRunSpeedMul;

	float mfHurtMoveSpeedMul;

	float mfInsanityCollapseSpeedMul;

	float mfScriptJumpForceMul;

	cVector2f mvHeadSpinSpeed;

	cVector3f mvHeadPosAddSum;
	
	float mfCurrentFocusDistance;
	iLuxEntity *mpEntityInFocus;
	iPhysicsBody* mpBodyInFocus;

	tLuxEnemySet m_setTerrorEnemies;

	cSoundEntry *mpTerrorSound;
	int mlTerrorSoundID;

	float mfAspectMul;
	float mfFOVMul;
	float mfAspectMulGoal;
	float mfFOVMulGoal;
	float mfAspectMulSpeed;
	float mfFOVMulSpeed;
	
	float mfRoll;
	float mfRollGoal;
	float mfRollSpeedMul;
	float mfRollMaxSpeed;

	float mfLeanRoll;
	float mfLeanRollGoal;
	float mfLeanRollSpeedMul;
	float mfLeanRollMaxSpeed;

	cVector3f mvCamAnimPos;
	cVector3f mvCamAnimPosGoal;
	float mfCamAnimPosSpeedMul;
	float mfCamAnimPosMaxSpeed;
	
	tWString msFocusText;
	tWString msLastFocusText;
	float mfFocusTextAlpha;

	bool mbShowCrossHair;
	bool mbScriptShowFocusIconAndCrossHair;

	eLuxFocusIconStyle mFocusIconStyle;

	std::vector<float> mlstPrevSpeeds;
	int mlMaxPrevSpeeds;
	float mfAvgSpeed;

	///////////////////////////////
	// Data
	cVector3f mvBodySize;
	cVector3f mvBodyCrouchSize;
	cVector3f mvCameraPosAdd;

	float mfHeadSpinDamageSpeed;
	float mfHeadSpinDeacc;

	float mfDefaultMass;

	float mfFOV;
	float mfDefaultFOVDegrees;

	float mfTerrorIncSpeed;
	float mfTerrorDecSpeed;

	float mfAutoKillYPos;

	cVector2f mvHeadSpeed;

	tString msTerrorSound;

	iFontData *mpFocusFont;

	std::vector<cLuxHeadPosAdd> mvHeadPosAdds;

	cLuxPlayerLightLevel *mpHelperLightLevel;
	cLuxPlayerInDarkness *mpHelperInDarkness;
	cLuxPlayerLantern *mpLantern;
	cLuxPlayerHudEffect *mpHudEffect;
	cLuxPlayerLean *mpLean;
	cLuxPlayerDeath *mpDeath;
	cLuxPlayerSanity *mpSanity;
	cLuxPlayerLookAt *mpLookAt;
	cLuxPlayerFlashback *mpFlashback;
	cLuxPlayerHurt *mpHurt;
	cLuxPlayerSpawnPS *mpSpawnPS;
	cLuxPlayerCamDirEffects *mpCamDirEffects;
	cLuxPlayerInsanityCollapse *mpInsanityCollapse;
	

	cLuxPlayerHands *mpHands;

	std::vector<iLuxPlayerHelper*> mvHelpers;
	std::vector<iLuxMoveState*> mvMoveStates;
	std::vector<iLuxPlayerState*> mvStates;


	//////////////////////
	// Free camera
	bool mbFreeCameraActive;
	float mfFreeCameraSpeed;
};

//----------------------------------------------


#endif // LUX_PLAYER_H
