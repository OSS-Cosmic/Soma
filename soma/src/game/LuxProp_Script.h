#ifndef LUX_PROP_SCRIPT_H
#define LUX_PROP_SCRIPT_H

//----------------------------------------------

#include "LuxProp.h"
#include <deque>
#include <mutex>

//----------------------------------------------

namespace tinyxml2 { class XMLElement; }

//----------------------------------------------

class cLuxProp_Script_SaveData : public iLuxProp_SaveData
{
	kSerializableClassInit(cLuxProp_Script_SaveData)
public:
};

//----------------------------------------------

// SOMA prop (EntityTypes.cfg PropType). Like retail's single cLuxProp, the C++
// side only owns mesh, bodies, joints, lights and effects; all behaviour comes
// from the type's HPL3 script class (cScrPropGrab, cScrPropSwingDoor, ...).
class cLuxProp_Script : public iLuxProp
{
typedef iLuxProp super_class;
friend class cLuxPropLoader_Script;
public:
	cLuxProp_Script(const tString &asName, int alID, cLuxMap *apMap);
	virtual ~cLuxProp_Script();

	//////////////////////
	//General
	bool CanInteract(iPhysicsBody *apBody);
	bool OnInteract(iPhysicsBody *apBody, const cVector3f &avPos);

	void OnSetupAfterLoad(cWorld *apWorld);
	void OnResetProperties();
	void UpdatePropSpecific(float afTimeStep);
	void BeforePropDestruction();

	//////////////////////
	//Agent (cLuxAgent script base): character body for the script's
	//GetCharBody(). Created inactive: the mesh stays where the map put it and
	//animation (root motion) moves the character, as with retail's
	//StaticCollider agents.
	iCharacterBody* GetAgentCharBody() const { return mpAgentCharBody; }
	// Retail cLuxAgent::GetBodyNum / GetBody.
	int GetCollideBodyNum() override { return HasOnlyCharBody() ? 1 : GetBodyNum(); }
	iPhysicsBody *GetCollideBody(int alIdx) override { return HasOnlyCharBody() ? mpAgentCharBody->GetCurrentBody() : GetBody(alIdx); }
	bool HasOnlyCharBody() { return mpAgentCharBody && GetBodyNum() == 0; }
    static void ReflectAgent(hpl::IReflection& context);
    cVector3f EyePosition();
    const cVector3f& PlayerPosition();
    cVector3f PlayerFeet();
    bool InView(const cVector3f& point,float fov,const cVector3f& forward);
    bool HasSight(float fov,const cVector3f& forward,bool checkFov);
    bool HasPlayerSight();
    bool InPlayerView();
    float PlayerDistance(bool planar);
    void Detect(bool detected);
    void ResetDetection();
    void UpdatePlayerDetection(float dt);
    void PlayerSightResult(bool inSight);
    void PlayerDetectionResult(bool noticed);
    void RevealPlayer();
    void EnableNavigation();
    // Places the mesh relative to the centre of the character body.
    void ApplyMeshOffset();
    void ImplementedOnSetActive(bool active) override;
    /** Retail cLuxAgent::SetGlobalSpaceAnimationActive (0x10001dd60). */
    void SetGlobalSpaceAnimationActive(bool active) override;
	bool GetSensesActive() const { return mbSensesActive; }
	void SetSensesActive(bool active);

	/** Sends eLuxEntityMessage_NearDoor (door in mID) while a closed door is ahead. */
	void SetCheckForDoors(bool abX) { mbCheckForDoors = abX; }
	void SetCheckForDoorsCount(float afX) { mfCheckForDoorsCount = afX; }
	void SetMaxCheckDoorDistance(float afX) { mfMaxCheckDoorDistance = afX; }

	bool GetStaticCollider() const { return mbStaticCollider; }
	/** A static agent blocks others, but neither collides nor falls itself. */
	void SetStaticCollider(bool abX);

	/** A prop has hit the agent. Safe to call from the physics threads. */
	void HitByProp(float afSpeed, float afMass);

	eLuxFocusCrosshair GetFocusCrosshair(iPhysicsBody *apBody, const cVector3f &avPos);

	//////////////////////
	//Connection callbacks
	void OnConnectionStateChange(iLuxEntity *apEntity, int alState);

	//////////////////////
	//Save data stuff
	iLuxEntity_SaveData* CreateSaveData();
	void SaveToSaveData(iLuxEntity_SaveData* apSaveData);
	void LoadFromSaveData(iLuxEntity_SaveData* apSaveData);
	void SetupSaveData(iLuxEntity_SaveData *apSaveData);
	void SerializeState(cLuxStateArchive &ar) override;

protected:
	void OnHealthChange();
	void OnStartMove();

private:
	iCharacterBody *mpAgentCharBody = NULL;
	bool mbStaticCollider = true;
	/** Turning the body's own collision test off also takes it out of the physics; retail keeps it solid. */
	void KeepCharBodySolid();
	void UpdateHitByProp(float afTimeStep);
	std::mutex mHitByPropMutex;
	bool mbHitByProp = false;
	float mfHitByPropSpeed = 0, mfHitByPropMass = 0, mfHitByPropCount = 0;
	// .ent MeshPositionOffset / MeshRotationOffset (degrees) / MeshScaleOffset.
	cVector3f mvMeshPositionOffset = 0;
	cVector3f mvMeshRotationOffset = 0;
	cVector3f mvMeshScaleOffset = 1;
	// .ent CharBodyPosBone / CharBodyBoneIsFeet / CharBodyBoneYOffset: the bone the body
	// follows while a global space animation moves the mesh (retail +0x790..+0x79c).
	tString msCharBodyPosBone;
	bool mbCharBodyBoneIsFeet = false;
	float mfCharBodyBoneYOffset = 0;
	void UpdateGlobalSpaceBody();
	bool mbSensesActive = true;
    bool mbUpdateDetection=false, mbDetected=false, mbSeen=false;
    float mfSight=20, mfSightMul=1, mfEye=0.9f, mfViewAngle=1.3962634f, mfViewMul=1;
    float mfDetectionTime=0, mfMinDetectionTime=0;
    float mfDetectionUpdateCount=0, mfCurrentSight=0; // range after the player's visibility
    int mlSeenCount=0; // checks in a row with the player in sight
	bool mbSightRangeAffectedByModifiers = true;

	void UpdateCheckForDoors(float afTimeStep);
	bool mbCheckForDoors = false;
	float mfCheckForDoorsCount = 0, mfMaxCheckDoorDistance = 1.5f;

	// Lowers the mesh onto uneven ground: the body rests on its widest point.
	void UpdateGroundAlign(float afTimeStep);
	bool mbAlignWithGround = false;
	float mfAlignCount = 0, mfAlignRayStart = 0.5f, mfAlignMaxRayDistance = 0.5f;
	std::deque<float> mvAlignGaps;
	cVector3f mvGroundAlignPosition = 0;
	cMatrixf m_mtxBaseEntityOffset = cMatrixf::Identity;

	void UpdateAutoDisable(float afTimeStep);
	bool mbAutoDisable = false;
	float mfAutoDisableMinDistance = 0, mfAutoDisableCount = 0, mfOutOfSightTime = 0;
	tString msAutoDisableCallback;
    cVector3f mvLastSeen=0;
};

//----------------------------------------------

class cLuxPropLoader_Script : public iLuxPropLoader
{
public:
	cLuxPropLoader_Script(const tString& asName, const tString& asScriptFile, const tString& asScriptClass,
						  const tString& asBaseType, bool abForceFullGameSave);
	virtual ~cLuxPropLoader_Script(){}

	iLuxProp *CreateProp(const tString& asName, int alID, cLuxMap *apMap);
	void LoadVariables(iLuxProp *apProp, tinyxml2::XMLElement *apRootElem);
	void LoadInstanceVariables(iLuxProp *apProp, cResourceVarsObject *apInstanceVars);

	void AfterLoad(tinyxml2::XMLElement *apRootElem, const cMatrixf &a_mtxTransform,cWorld *apWorld, cResourceVarsObject *apInstanceVars);

private:
	tString msScriptFile;
	tString msScriptClass;
	tString msBaseType;
};

//----------------------------------------------

#endif // LUX_PROP_SCRIPT_H
