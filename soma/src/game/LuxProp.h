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

#ifndef LUX_PROP_H
#define LUX_PROP_H
#include <atomic>

//----------------------------------------------

#include "LuxEntity.h"
#include "LuxSavedEngineTypes.h"


//----------------------------------------------

namespace tinyxml2 { class XMLElement; }

class iLuxInteractConnection;
class iLuxInteractConnection_SaveData;

//----------------------------------------------

class cLuxInteractData_Grab
{
public:
	bool mbGrabUseDepth;
	float mfGrabDepth;
	float mfGrabDepthInc;
	float mfGrabMinDepth;
	float mfGrabMaxDepth;
	bool mbGrabUseOffset;
	cVector3f mvGrabPositionOffset;
	cVector3f mvGrabRotationOffset;
	float mfGrabThrowImpulse;
	float mfGrabMassMul;
	float mfForceMul;
	float mfTorqueMul;
	bool mbUseRotation;
};

class cLuxInteractData_Push
{
public:
	bool mbPushAtPoint;
	float mfPushForceMul;
	float mfPushImpulse;
};

class cLuxInteractData_Slide
{
public:
	float mfSlideMaxSpeed;
	float mfSlideSlowDownFactor;
	float mfSlideSpeedFactor;
	float mfSlideThrowImpulse;
};

class iLuxInteractData_RotateBase
{
public:
	float mfMoveMaxSpeed;
	float mfMoveSlowDownFactor;
	float mfMoveSpeedFactor;
	float mfMoveThrowImpulse;
};

class cLuxInteractData_SwingDoor : public iLuxInteractData_RotateBase
{
public:
	
};

class cLuxInteractData_Lever : public iLuxInteractData_RotateBase
{
public:
};

class cLuxInteractData_Wheel : public iLuxInteractData_RotateBase
{
public:
	
};

//----------------------------------------------
class iLuxProp;

//----------------------------------------------

class cLuxPropConnectedProp  : public iSerializable
{
	kSerializableClassInit(cLuxPropConnectedProp)
public:
	tString msName;
};

//----------------------------------------------

class iLuxProp_SaveData : public iLuxEntity_SaveData
{
	kSerializableClassInit(iLuxProp_SaveData)
public:
	virtual ~iLuxProp_SaveData();

	////////////////
	//Properties
	tString msFileName;
	cMatrixf m_mtxOnLoadTransform;
	cVector3f mvOnLoadScale;

	float mfHealth;

	bool mbCheckOutsidePlayer;

	bool mbEffectsActive;
	float mfEffectsAlpha;
	// Defaults to white so saves from before it existed load untinted.
	cColor mEffectBaseColor = cColor(1,1);
	bool mbEffectColorTintsIllum = false;
	// False in saves from when mEffectBaseColor still included EffectBrightnessMul.
	bool mbEffectBrightnessSeparate = false;

	bool mbStaticPhysics;

	bool mbMoving;

	bool mbMovingLinear;
	float mfMoveLinearMaxSpeed;
	float mfMoveLinearAcc;
	float mfMoveLinearSpeed;
	float mfMoveLinearSlowdownDist;
	cVector3f mvMoveLinearGoal;

	bool mbMovingAngular;
	float mfMoveAngularMaxSpeed;
	float mfMoveAngularAcc;
	float mfMoveAngularSpeed;
	float mfMoveAngularSlowdownDist;
	cMatrixf m_mtxMoveAngularGoal;
	
	bool mbMoveAngularNoGoal;
	cVector3f mvMoveAngularNoGoalDir;
	
	bool mbMoveAngularUseOffset;
	cVector3f mvMoveAngularWorldOffset;
	cVector3f mvMoveAngularLocalOffset;

	int mlCurrentNonLoopAnimIndex;
	tString msAnimCallback;

	std::vector<cLuxProp_AttachedProp> mvAttachedProps;

	std::vector<cLuxPropConnectedProp> mvConnectedProps;

	////////////////
	//Data
	cEngineMeshEntity_SaveData mMeshEntity;

	std::vector<cEngineBody_SaveData> mvBodies;
	std::vector<cEngineJoint_SaveData> mvJoints;
	std::vector<cEnginePS_SaveData> mvPS;
	std::vector<cEngineBeam_SaveData> mvBeams;
	std::vector<cEngineLight_SaveData> mvLights;
	std::vector<cEngineSound_SaveData> mvSounds;
	std::vector<cEngineBillboard_SaveData> mvBillboards;

	std::vector<iLuxInteractConnection_SaveData*> mvInteractConnections;

	////////////////
	//Methods
	cEnginePS_SaveData* GetParticleSystem(cParticleSystem* apPS);
	cEngineSound_SaveData* GetSoundEntity(cSoundEntity* apSound);
	cEngineJoint_SaveData* GetJoint(iPhysicsJoint* apJoint);

	iLuxEntity* CreateEntity(cLuxMap *apMap);
};

//----------------------------------------------

class cLuxProp_LightData
{
public:
	// mOnColor = mBaseOnColor * effect base colour (rgb; alpha = specular kept).
	cColor mBaseOnColor;
	cColor mOnColor;
	float mfOnRadius;
	bool mbFlickering;
};

class cLuxProp_BillboardData
{
public:
	// mOnColor = mBaseOnColor * effect base colour.
	cColor mBaseOnColor;
	cColor mOnColor;
};

class cLuxProp_PSData
{
public:
	iEntity3D *mpParent;
	tString msName;
	tString msDataName;
	cMatrixf m_mtxLocalTransform;
	// Authored colour (entity file Color), before the effect base colour.
	cColor mColor;
	float mfBrightness = 1.0f;
};

class cLuxProp_BodyData
{
public:
    float mfMass;
};

//----------------------------------------------

/** The Break* variables of an .ent file with BreakActive set. */
struct cLuxPropBreakData
{
	bool mbOnlyOnMainBody = false;
	bool mbDestroyJoints = false;
	float mfMinEnergy = 0;
	float mfImpulse = 0;
	tString msEntity;
	tString msEntityAlignBody;
	tString msSound;
	tString msParticleSystem;
};

class LuxPropDefaultBodySettings
{
public:
	bool mbCollideCharacter;
};

//----------------------------------------------

// Map light driven by props (retail SOMA cLuxPropLightConnection). A prop's
// ConnectedLight / ExtraConnectedLight instance vars name unparented map
// lights (space separated, * wildcards); ConnectionLightType says how:
//  Add: the prop's light colour * amount is added to the light's default colour.
//  Mul: the light's default colour is scaled by the prop's effects alpha, so an
//       unlit lamp turns an authored-on light off.
enum eLuxLampLightConnectionType
{
	eLuxLampLightConnectionType_Add,
	eLuxLampLightConnectionType_Mul,
};

class iLuxProp;

class cLuxLampLightConnection_Lamp
{
public:
	iLuxProp *mpProp;
	float mfAmount;
	bool mbUseLightOnColor;
	bool mbUseLightSpec;
	eLuxLampLightConnectionType mType = eLuxLampLightConnectionType_Add;
};

typedef std::vector<cLuxLampLightConnection_Lamp*> tLuxLampLightConnection_LampList;
typedef tLuxLampLightConnection_LampList::iterator tLuxLampLightConnection_LampListIt;

class cLuxLampLightConnection
{
public:
	cLuxLampLightConnection(iLight *apLight);
	~cLuxLampLightConnection();

	void Update(float afTimeStep);

	iLight* GetLight(){ return mpLight;}
	void AddLamp(iLuxProp *apProp, float afAmount, bool abUseOnColor, bool abUseSpec,
				 eLuxLampLightConnectionType aType);
	void RemoveLamp(iLuxProp *apProp);

private:
	iLight *mpLight;
	tLuxLampLightConnection_LampList mlstLamps;
};

//----------------------------------------------

class iLuxProp : public iLuxEntity
{
typedef iLuxEntity super_class;
friend class cLuxLampLightConnection;
friend class cLuxSavedGameEntity;
friend class iLuxPropLoader;
friend class cLuxProp_WorldCollisionCallback;
public:	
	iLuxProp(const tString &asName, int alID, cLuxMap *apMap, eLuxPropType aPropType);
	virtual ~iLuxProp();

	//////////////////////
	//General
	void SetupAfterLoad(cWorld *apWorld);

	void OnUpdate(float afTimeStep);

	virtual float OnInteractDebugDraw(cGuiSet *apSet,iFontData *apFont, float afStartY){return afStartY;}

	void BeforeEntityDestruction();

	virtual void OnRenderSolid(DebugDraw* apDebugDraw);
    
	//////////////////////
	//Actions
	void GiveDamage(float afAmount, int alStrength);
	/** Removes the prop and, as it goes, puts its broken version in place. */
	void Break();

	/** Puts the physical state of this prop on apTo, the same prop in another map. */
	void TransferTo(iLuxProp *apTo, const cMatrixf &a_mtxOldToNew);
	/** Whether the prop follows the player through a transfer area to the next map. */
	void SetAllowMapTransfer(bool abX) { mbAllowMapTransfer = abX; }
	bool GetAllowMapTransfer() const { return mbAllowMapTransfer; }

	void SetDisableCollisionUntilOutSidePlayer(bool abX);
	void EnableCharCollisionUntilStopped();
	void EnableBodyCollisionCallback();
	void SetScriptCollisionCallbackActive(bool abX);
	bool GetScriptCollisionCallbackActive() { return mbScriptCollisionCallbackActive; }
	void DispatchPhysicsCollision(iPhysicsBody*, iPhysicsBody*, cPhysicsContactData*);
private:
	iPhysicsBodyCallback *mpGameplayBodyCallback = nullptr;
	bool mbScriptCollisionCallbackActive = false;
	void DoBreakActions();
	std::unique_ptr<cLuxPropBreakData> mpBreakData; // NULL: cannot break
	bool mbDisableBreakable = false; // breaking only removes the prop
	bool mbAllowMapTransfer = true;
	bool mbBroken = false;
	tString msBreakCallback;
	std::atomic<bool> mbBreakPending{false};
	bool mbCharCollisionUntilStopped = false;
public:

	/** HPL3 Entity_AttachToEntity: static bodies follow apParentBody (a prop's main body or an area body).
	    NULL follows GetParentAttachMatrixOf(apParent), for parents without a physics body. */
	void AttachToParentBody(iLuxEntity *apParent, iPhysicsBody *apParentBody, bool abUseRotation, bool abSnapToParent, bool abLocked=true);
	void DetachFromParent();
	virtual void AfterWorldLoad();
	static iPhysicsBody* GetParentAttachBodyOf(iLuxEntity *apParent);
	/** Body of apParent named asBodyName (exact or "<entity>_<asBodyName>"); empty name gives GetParentAttachBodyOf. */
	static iPhysicsBody* FindParentAttachBody(iLuxEntity *apParent, const tString &asBodyName);
	/** Transform something attached to apParent follows: that body's, or for a prop with no
	    physics bodies (and no body name) its character body's position and heading, else its mesh's. */
	static bool GetParentAttachMatrixOf(iLuxEntity *apParent, const tString &asBodyName, cMatrixf &a_mtxOut);
	/** The same with "Player" (character body) or "Camera" as parent; false for any other name. */
	/** Puts the bodies where the parent is now, moving an attached parent first. */
	void UpdateParentAttach();
	void OnAttachmentUpdate(const cMatrixf &a_mtxTransformAdd);
	bool AttachToPlayer(const tString &asParentName, bool abUseRotation, bool abSnapToParent, bool abLocked);
	/** Transform of the attach parents that are no entities: "Player" and "Camera". */
	static bool GetPlayerAttachMatrix(const tString &asParentName, cMatrixf &a_mtxOut);
	void MoveLinearTo(const cVector3f& avGoal, float afAcc, float afMaxSpeed, float afSlowdownDist, bool abResetSpeed, const tString& asCallback="");
	void MoveAngularTo(	const cMatrixf& a_mtxGoal, float afAcc, float afMaxSpeed, float afSlowdownDist, bool abResetSpeed, bool abUseOffset,
						const cVector3f &avWorldOffset, const cVector3f &avLocalOffset, const tString& asCallback="");
	void RotateAtSpeed(	float afAcc, float afGoalSpeed, const cVector3f& avAxis, bool abResetSpeed,
						bool abUseOffset, const cVector3f &avWorldOffset, const cVector3f &avLocalOffset);
	void StopMove(bool abCancelCallback=true);
	
	void FadeInMeshEntity(float afTime);

	/**
	 * Scales the visible mesh without touching the bodies (HPL3 readables shrink their
	 * close-up copy). Scale is applied in the space of the entity's root, so mesh
	 * offsets from the body scale too. (1,1,1) restores the loaded size.
	 */
	void SetMeshScaleMul(const cVector3f& avScale);
	const cVector3f& GetMeshScaleMul() const { return mvMeshScaleMul; }

	void ResetProperties();

	/**
	 * asCallback only used if loop is false! Callback syntax: MyFunc(string asProp)
	 */
	void PlayAnimation(const tString& asName, float afFadeTime, bool abLoop, const tString& asCallback);
	/**
	 * HPL3 form. abPlayTransition: if the target animation has a <Transition> from the
	 * animation playing now, that one plays first (non looping), then the target.
	 * Callback (non looping only): MyFunc(string asEntity, string asAnim) for SOMA maps,
	 * MyFunc(string asProp) for Amnesia maps. Returns the animation index, -1 if not found.
	 */
	int PlayAnimation(const tString& asName, float afFadeTime, bool abLoop, bool abPlayTransition, const tString& asCallback);
	/**
	 * abGlobalSpace: the animation's root bones are in world space (retail iLuxEntity::PlayAnimation
	 * 0x1000bd0a0). Switching to it resets the mesh matrix to scale only; the animation fading out
	 * keeps the old mesh transform on its root bones so the pose does not jump.
	 */
	int PlayAnimation(const tString& asName, float afFadeTime, bool abLoop, bool abPlayTransition, const tString& asCallback, bool abGlobalSpace);
	bool GetGlobalSpaceAnimationActive() const { return mbGlobalSpaceAnimation; }
	/** The animation started last by PlayAnimation (or its transition), -1 if none (retail iLuxEntity +0x3f8). */
	int GetCurrentAnimIndex() const { return mlLastAnimIndex; }
	/** Fades out the sound a PlayLoopSound animation event started. */
	void StopLoopAnimationSound();
	bool HasPendingAnimation() const { return mlTransitionAnimIndex >= 0 || mlCurrentNonLoopAnimIndex >= 0; }
	/** Forgets the current animation, as retail iLuxEntity::StopAllAnimations does. */
	void ClearCurrentAnim()
	{
		mlLastAnimIndex = -1;
		mlCurrentNonLoopAnimIndex = -1;
		mlTransitionAnimIndex = -1;
		mlTransitionTargetIndex = -1;
		msAnimCallback = "";
	}

	//////////////////////
	//Properties
	eLuxPropType GetPropType(){ return mPropType;}
	
	void SetHealth(float afX);
	float GetHealth(){ return mfHealth;}

	void SetEffectsActive(bool abActive, bool abFadeAndPlaySounds);

	float GetEffectsAlpha(){ return mfEffectsAlpha;}
	const std::vector<iLight*>& GetLights() const { return mvLights; }
	const std::vector<cBillboard*>& GetBillboards() const { return mvBillboards; }
	const std::vector<cLensFlare*>& GetLensFlares() const { return mvLensFlares; }
	// Set by the door scripts, for monsters that look for doors to break.
	void SetIsDoor(bool abX){ mbIsDoor = abX; }
	bool GetIsDoor() const { return mbIsDoor; }
	void SetIsClosedDoor(bool abX){ mbIsClosedDoor = abX; }
	bool GetIsClosedDoor() const { return mbIsClosedDoor; }

	// HPL3 effect base colour (map EffectColorMul, or scripts): tints the prop's billboards and particle systems, not its lights.
	void SetEffectBaseColor(const cColor& aColor);
	void FadeEffectBaseColor(const cColor& aColor, float afTime);
	const cColor& GetEffectBaseColor(){ return mEffectBaseColor;}

	void SetIsInteractedWith(bool abX){  mbIsInteractedWith = abX;}
	bool IsInteractedWith(){  return mbIsInteractedWith;}

	bool IsMoving(){ return mbMoving; }
	
	virtual cLuxInteractData_Grab* GetGrabData(){ return NULL;}
	virtual cLuxInteractData_Push* GetPushData(){ return NULL;}
	virtual cLuxInteractData_Slide* GetSlideData(){ return NULL;}
	virtual iLuxInteractData_RotateBase* GetMoveBaseData(){ return NULL;}

	virtual iEntity3D* GetAttachEntity();

	virtual bool ShowOutlinesOnConnectedBodies(){ return true;}
	
	const cMatrixf& GetOnLoadTransform(){ return m_mtxOnLoadTransform; }
	const cVector3f& GetOnLoadScale(){ return mvOnLoadScale; }
	const tString& GetFileName(){ return msFileName; }
	int GetBodyExtraDataNum() const { return (int)mvBodyExtraData.size(); }
	const cEntityBodyExtraData& GetBodyExtraData(int alIdx) const { return mvBodyExtraData[alIdx]; }
	int GetJointNum(){ return (int)mvJoints.size(); }
	iPhysicsJoint* GetJointAt(int alIdx){ return alIdx>=0 && alIdx<(int)mvJoints.size() ? mvJoints[alIdx] : NULL; }
	bool GetEffectsActive(){ return mbEffectsActive; }
	float GetEffectsOnTime(){ return mfEffectsOnTime; }
	float GetEffectsOffTime(){ return mfEffectsOffTime; }
	bool IsStaticPhysics(){ return mbStaticPhysics; }

	bool GetStaticPhysics(bool abX){ return mbStaticPhysics;}
	void SetStaticPhysics(bool abX);

	//////////////////////
	//Attached Prop
	iLuxProp* GetAttachmentParent(){ return mpAttachmentParent;}
	void SetAttachmentParent(iLuxProp *apProp){mpAttachmentParent = apProp; }

	void AddAndAttachProp(const tString& asName, const tString& asFileName, const cMatrixf& a_mtxOffset);
	bool DestroyAttachedProp(const tString& asName);
	void DestroyAttachedProp(cLuxProp_AttachedProp *pProp);
	bool RemoveAttachedProp(iLuxProp *apProp);
	bool HasAttachedProp(){ return mlstAttachedProps.empty()==false; }
	

    //////////////////////
	//Connections
	int AddInteractConnection(iLuxInteractConnection *apConnection);
	iLuxInteractConnection* GetInteractionConnectionFromIndex(int alIndex);
	iLuxInteractConnection* GetInteractionConnectionFromName(const tString& asName);
	void DestroyInteractConnection(iLuxInteractConnection *apConnection);
	int GetInteractionConnectionNum(){ return (int)mvInteractConnections.size(); }

	void InteractConnectionLimit(int alState);
	void InteractConnectionTurn(float afAngle, float afPrevAngle, float afMinAngle, float afMaxAngle);

	//////////////////////
	//Data
	cMeshEntity * GetMeshEntity(){ return mpMeshEntity;}
	virtual cMeshEntity* GetEffectMeshEntity(){ return mpMeshEntity;}

	int GetBodyNum(){ return (int)mvBodies.size();}
	iPhysicsBody* GetBody(int alIdx){ return mvBodies[alIdx];}
	iPhysicsBody* GetBodyFromID(int alID);
	int GetBodyIndexFromName(const tString& asName);

	iPhysicsBody* GetMainBody(){ return mpMainBody ? mpMainBody : mvBodies[0];}
		
	//////////////////////
	//Save data stuff
	virtual void SaveToSaveData(iLuxEntity_SaveData* apSaveData);
	virtual void LoadFromSaveData(iLuxEntity_SaveData* apSaveData);
	virtual void SetupSaveData(iLuxEntity_SaveData *apSaveData);
	void SerializeState(cLuxStateArchive &ar) override;

protected:
	void OnSetActive(bool abX);

	virtual void OnHealthChange(){}
	virtual void OnDamage(float afAmount, int alStrength){}

	virtual void OnResetProperties()=0;

	virtual void OnSetupAfterLoad(cWorld *apWorld)=0;
	virtual void UpdatePropSpecific(float afTimeStep)=0;
	virtual void ImplementedOnSetActive(bool abX){}
	/** Retail vtable 0x148: agents hand the mesh over to the animation (cLuxAgent). */
	virtual void SetGlobalSpaceAnimationActive(bool abX){}
	virtual void BeforePropDestruction(){}

	virtual void OnStartMove(){}

	void UpdateAttachedProps(float afTimeStep, bool abForceUpdate);
	void ResolveParentAttach();
	bool GetParentAttachMatrix(cMatrixf &a_mtxOut);
	void SetupParentAttachOffsets(bool abSnapToParent, bool abLocked);

	void UpdateAnimation(float afTimeStep);
	void UpdateAnimationEvents();

	void SetupEffectData();
	void UpdateEffectFading(float afTimeStep);
	void UpdateEffectBaseColorFading(float afTimeStep);
	void ApplyEffectBaseColor();
	cColor EffectLightOnColor(iLight *apLight, const cColor& aBase) const;
	
	void UpdateMoveSoundVolume();

	void UpdateMoving(float afTimeStep);
	void UpdateLinearMoving(float afTimeStep);
	void UpdateAngularMoving(float afTimeStep);
	
	void UpdateMeshFading(float afTimeStep);

	void CheckMoveCollision(cVector3f& avMoveVel, float &afSpeed, float afTimeStep);

	void UpdateCheckIfOutsidePlayer(float afTimeStep);

	cVector3f GetWorldCenterPos();

	//////////////
	//Variables
	float mfHealth;

	bool mbCheckOutsidePlayer;

	bool mbIsInteractedWith;

	bool mbEffectsActive;
	float mfEffectsAlpha;
	bool mbEffectAlphaFading;

	cColor mEffectBaseColor;
	// The map's EffectBrightnessMul. Kept out of the colour because light and
	// particle colours are squared; derived from the map, not saved.
	float mfEffectBrightnessMul = 1.0f;
	cColor mBaseIllumColor = cColor(1,1); // IllumColor/IllumBrightness from the map
	bool mbEffectColorTintsIllum = false; // set once a script colours the effects
	// The map's EffectColorMul tints the prop's lights too. Set at load unless the
	// tint is black on a glowing mesh (see EffectLightOnColor); derived from the
	// map, not saved.
	bool mbEffectColorTintsLights = false;
	bool IsEffectBaseColorBlack() const { return mEffectBaseColor.r <= 0 && mEffectBaseColor.g <= 0 && mEffectBaseColor.b <= 0; }
	cColor mEffectBaseColorFadeStart;
	cColor mEffectBaseColorFadeGoal;
	float mfEffectBaseColorFadeTime;
	float mfEffectBaseColorFadeCount;

    bool mbStaticPhysics;
	
	bool mbHasFlickering;

	bool mbMoving;
	
	float mfMovingVolume;
	float mfMoveStartCount;

	tString msMoveLinearCallback;
	bool mbMoveLinearCallbackReady = false;
	bool mbMoveLinearArrived = false;	// speed is cleared on the next update unless a new move started
	tString msMoveAngularCallback;
	bool mbMoveAngularCallbackReady = false;
	bool mbIsDoor = false;
	bool mbIsClosedDoor = false;
	bool mbMovingLinear;
	float mfMoveLinearMaxSpeed;
	float mfMoveLinearAcc;
	float mfMoveLinearSpeed;
	float mfMoveLinearSlowdownDist;
	cVector3f mvMoveLinearGoal;

	bool mbMovingAngular;
	float mfMoveAngularMaxSpeed;
	float mfMoveAngularAcc;
	float mfMoveAngularSpeed;
	float mfMoveAngularSlowdownDist;
	cMatrixf m_mtxMoveAngularGoal;
	bool mbMoveAngularNoGoal;
	cVector3f mvMoveAngularNoGoalDir;

	bool mbMoveAngularUseOffset;
	cVector3f mvMoveAngularWorldOffset;
	cVector3f mvMoveAngularLocalOffset;

	cMatrixf m_mtxLastBodyMoveMatrix;

	int mlCurrentNonLoopAnimIndex;
	tString msAnimCallback;

	// Last animation started (looping or not): previous animation for transitions.
	int mlLastAnimIndex = -1;
	// Sound of the last PlayLoopSound event. Not saved: the next event restarts it.
	cSoundEntity *mpLoopAnimSound = NULL;
	int mlLoopAnimSoundID = -1;
	tString msLoopAnimSound;
	// Target waiting for its transition animation to finish (-1: none).
	int mlTransitionAnimIndex = -1;
	int mlTransitionTargetIndex = -1;
	bool mbTransitionTargetLoop = false;
	// Retail iLuxEntity +0x430: the current animation plays in global space.
	bool mbGlobalSpaceAnimation = false;
	tString msTransitionTargetCallback;

	bool mbDissolveOnDestruction;
	float mfDissolveTime;

	float mfFadeInAlpha;
	float mfFadeInSpeed;

	cVector3f mvMeshScaleMul = cVector3f(1);
	std::vector<std::pair<iEntity3D*, cMatrixf>> mvMeshScaleBaseLocal;

	iLuxProp *mpAttachmentParent;
	tLuxProp_AttachedPropList mlstAttachedProps;

	// HPL3 map attachment (instance vars ParentAttachEntity/ParentAttachBody/
	// ParentAttachUseRotation/ParentAttachSnap): static bodies ride the parent's
	// body (named, or its main body), e.g. items in a drawer. A prop without
	// bodies moves its mesh entity instead (a whiteboard on a swing door).
	tString msParentAttachEntity;
	tString msParentAttachBody;
	bool mbParentAttachSnap;
	cMatrixf m_mtxParentAttachMeshOffset; // body-less props; parent-body space
	bool mbParentAttachUseRotation;
	bool mbParentAttachResolved;
	iPhysicsBody *mpParentAttachBody;
	int mlParentAttachId = -1; // the parent, unless it is the player
	tString msParentAttachSocket; // map attachment to a socket of the parent's mesh
	bool mbParentAttachToPlayer = false; // msParentAttachEntity is "Player" or "Camera"
	bool mbUpdatingParentAttach = false;
	bool mbParentAttachLocked = true; // false: moving the prop itself changes its offset
	std::vector<cMatrixf> mvParentAttachOffsets; // per body; parent-body space
	std::vector<cMatrixf> mvParentAttachPrevBodies; // where the last update left them
	cMatrixf m_mtxParentAttachPrevParent;

	tStringVec mvConnectedProps;

	//////////////
	//Map lights driven by this prop (see cLuxLampLightConnection)
	void SetupLightConnections();
	void ConnectLights(const tString &asNames, float afAmount, bool abUseOnColor, bool abUseSpec,
					   eLuxLampLightConnectionType aType);

	bool mbLightConnectionSetup = false;
	std::vector<cLuxLampLightConnection*> mvLightConnections;
	tString msConnectionLight;
	float mfConnectionLightAmount = 1.0f;
	bool mbConnectionLightUseOnColor = true;
	bool mbConnectionLightUseSpec = false;
	eLuxLampLightConnectionType mConnectionLightType = eLuxLampLightConnectionType_Add;
	tString msExtraConnectionLight;
	float mfExtraConnectionLightAmount = 1.0f;
	bool mbExtraConnectionLightUseOnColor = true;
	bool mbExtraConnectionLightUseSpec = false;
	eLuxLampLightConnectionType mExtraConnectionLightType = eLuxLampLightConnectionType_Add;

	//////////////
	//Data
	int mlToughness;

	bool mbShowMesh;
	
	cWorld *mpWorld;
	std::vector<iPhysicsBody*> mvBodies;
	std::vector<iPhysicsJoint*> mvJoints;

	std::vector<cEntityBodyExtraData> mvBodyExtraData;

	std::vector<LuxPropDefaultBodySettings> mvDefaultBodySettings;

	std::vector<iLight*> mvLights;
	std::vector<cParticleSystem*> mvParticleSystems;
	std::vector<cBillboard*> mvBillboards;
	std::vector<cLensFlare*> mvLensFlares;
	std::vector<cBeam*> mvBeams;
	std::vector<cSoundEntity*> mvSoundEntities;

	std::vector<iLuxInteractConnection*> mvInteractConnections;

	std::vector<cLuxProp_BodyData> mvBodyData;
	std::vector<cLuxProp_PSData> mvEffectPSData;
	std::vector<cLuxProp_BillboardData> mvEffectBillboardData;
	std::vector<cLuxProp_LightData> mvEffectLightData;

	cMeshEntity *mpMeshEntity;

	tString msMainBodyName;
	iPhysicsBody *mpMainBody;

	bool mbMoveCheckCollision;
	tString msMoveStartSound;
	tString msMoveStopSound;
	tString msMoveLoopSound;

	cSoundEntity* mpMoveLoopSound;
	int mlMoveLoopSoundID;

	tString msEffectsOnSound;
	tString msEffectsOffSound;
	float mfEffectsOnTime;
	float mfEffectsOffTime;
	cColor mEffectsOffLightColor;
	float mfEffectsOffLightRadius;

	bool mbShowHints;

	//////////////
	//Save specific
	tString msFileName;
	cMatrixf m_mtxOnLoadTransform;
	cVector3f mvOnLoadScale;
	
private:
	eLuxPropType mPropType;
};

//----------------------------------------------

class iLuxPropLoader : public cEntityLoader_Object
{
public:
	iLuxPropLoader(const tString& asName);
	virtual ~iLuxPropLoader(){}

	void BeforeLoad(tinyxml2::XMLElement *apRootElem, const cMatrixf &a_mtxTransform,cWorld *apWorld, cResourceVarsObject *apInstanceVars);
	void AfterLoad(tinyxml2::XMLElement *apRootElem, const cMatrixf &a_mtxTransform,cWorld *apWorld, cResourceVarsObject *apInstanceVars);

	virtual iLuxProp *CreateProp(const tString& asName, int alID, cLuxMap *apMap)=0;
	virtual void LoadVariables(iLuxProp *apProp, tinyxml2::XMLElement *apRootElem)=0;
	virtual void LoadInstanceVariables(iLuxProp *apProp, cResourceVarsObject *apInstanceVars)=0;

protected:
	float mfDefaultMaxFocusDistance;
	bool mbForceFullGameSave;
};

//----------------------------------------------


#endif // LUX_PROP_H
