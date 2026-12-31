#include <cstdlib>
#include <cstdio>
#include "LuxGameplayQueryQueue.h"
#include "system/Trace.h"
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

#include "graphics/GraphicUtils.h"
#include "LuxMap.h"
#include "LuxProp.h"

#include "impl/SqScript.h"
#include <angelscript.h>

#include "LuxConfigHandler.h"

#include "LuxEntity.h"
#include "LuxEntityScript.h"
#include "Hpl3ScriptHelpers.h"
#include "LuxAIComponents.h"
#include "LuxAreaNodes.h"
#include "LuxArea.h"

#include "LuxPlayer.h"
#include "LuxDebugHandler.h"
#include "LuxMusicHandler.h"
#include "LuxProgressLogHandler.h"
#include "LuxEffectHandler.h"
#include "LuxMapHandler.h"
#include "LuxVoiceHandler.h"
#include "LuxFmodEventSystem.h"



#include <sstream>

//////////////////////////////////////////////////////////////////////////
// DISSOLVE ENTITIES
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxDissolveEntity::cLuxDissolveEntity(cLuxMap *apMap)
{
	mpMap = apMap;
}

cLuxDissolveEntity::~cLuxDissolveEntity()
{
	mpMap->mpWorld->DestroyMeshEntity(mpEntity);	
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

cLuxMap::cLuxMap(const tString& asName)
{
	mpEngine = Interface<cEngine>::Get();

	msName = asName;

	mpLatestAddedEntity = NULL;
	mpWorld = NULL;
	mpPhysicsWorld = NULL;

	mpScript = {};


	mlNumberOfQuests = 0;
	mlTotalCompletionAmount = 0;
	mlCurrentCompletionAmount = 0;

	mbUpdatingTimers = false;

	mbDeletingAllWorldEntities = false;

	mbCommentaryIconsActive = false;

	// Same flags on every load, whatever the scripts ask for first.
	for(const char *pGroup : {"+player", "+agent", "+critter"}) GetCollideFlag(pGroup);
}

//-----------------------------------------------------------------------

// Two bodies collide when their flags share a bit. Any two groups share one, so
// only the inverse of a group ("-name") keeps that group out.
unsigned int cLuxMap::GetCollideFlag(const tString& asGroupName)
{
	if(asGroupName=="") return 0;

	const bool bExclude = asGroupName[0] == '-';
	const bool bPrefix = asGroupName.size() > 1 && (bExclude || asGroupName[0] == '+');
	const tString sGroup = bPrefix ? asGroupName.substr(1) : asGroupName;

	auto it = m_mapCollideGroups.find(sGroup);
	if(it == m_mapCollideGroups.end())
	{
		const unsigned int lNum = (unsigned int)(m_mapCollideGroups.size() % 255);
		const unsigned int lPair = ((lNum ^ 0xff) << 8) | lNum;
		const unsigned int lFlag = ((((0x80 - lNum) & 0xff) << 24) | lPair) | (lPair << 16);
		it = m_mapCollideGroups.insert({sGroup, lFlag}).first;
	}
	return bExclude ? ~it->second : it->second;
}

void cLuxMap::AddStaticCollideGroup(const tString& asGroupName, const std::vector<iPhysicsBody*>& avBodies)
{
	if(asGroupName!="" && avBodies.empty()==false) mvStaticCollideGroups.push_back({asGroupName, avBodies});
}

// Groups are numbered by first use, and saves hold the resulting flags of the
// props. Static bodies come last, so that they do not change those numbers.
void cLuxMap::ApplyStaticCollideGroups()
{
	for(const auto &group : mvStaticCollideGroups)
	{
		const unsigned int lFlags = GetCollideFlag(group.first);
		for(iPhysicsBody *pBody : group.second) pBody->SetCollideFlags(lFlags);
	}
	mvStaticCollideGroups.clear();
}

void cLuxMap::SetPlayerTerrainCollision(bool abX)
{
	mbPlayerTerrainCollision = abX;
	if(mpWorld==NULL) return;
	const unsigned int lFlags = GetCollideFlag(abX ? "+player" : "-player");
	for(iPhysicsBody *pBody : mpWorld->GetTerrainBodies()) pBody->SetCollideFlags(lFlags);
}

//-----------------------------------------------------------------------

cLuxMap::~cLuxMap()
{
	StopSoundscapes();
	hpl3script::ClearGameplayPhysicsQueries(this);
	msetPausedTimers.clear();
	mmapTimerIntervals.clear();
	mpCurrentTimer = NULL;
	STLDeleteAll(mlstTimers);
	
	STLDeleteAll(mlstLampLightConnections);


	mbDeletingAllWorldEntities = true;
	STLDeleteAll(mlstEntities);
	mbDeletingAllWorldEntities = false;
	

	STLMapDeleteAll(m_mapPlayerStartNodes);

	for(cMesh *pMesh : mvPreloadedMeshes) mpEngine->GetResources()->GetMeshManager()->Destroy(pMesh);
	mvPreloadedMeshes.clear();
	STLMapDeleteAll(m_mapPosNodes);
	STLDeleteAll(mlstUseItemCallbacks);
	STLDeleteAll(mlstDissolveEntities);

	mpEngine->GetScene()->DestroyWorld(mpWorld);

	// mpScript handle auto-releases.
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

bool cLuxMap::LoadFromFile(const tString & asFile, bool abLoadEntities)
{
	msFileName = asFile;

	Interface<cLuxBase>::Get()->mpCurrentMapLoading = this;	

	//////////////////////////////
	//Extra demo check!
	#ifdef LUX_DEMO_VERSION
		if(cString::GetFirstStringPos(asFile, "demo")<0)
		{
			HPL_Fatal("Game", "Do not use demo exe to run full game!");
		}
		static int lDemoCount;
	#endif

	tWorldLoadFlag lFlags =0;
	//if(abLoadEntities==false) lFlags |= eWorldLoadFlag_NoGameEntities;
	if(abLoadEntities==false) lFlags |= eWorldLoadFlag_NoDynamicGameEntities;
	if(Interface<cLuxBase>::Get()->mpConfigHandler->mbFastPhysicsLoad) lFlags |= eWorldLoadFlag_FastPhysicsLoad;
	if(Interface<cLuxBase>::Get()->mpConfigHandler->mbFastStaticLoad) lFlags |= eWorldLoadFlag_FastStaticLoad;
	if(Interface<cLuxBase>::Get()->mpConfigHandler->mbFastEntityLoad) lFlags |= eWorldLoadFlag_FastEntityLoad;

	//Script file
	bool bScriptExists = false;
	tString sScriptFile = cString::SetFileExt(asFile,"hps");
	if(Interface<cEngine>::Get()->GetResources()->GetFileSearcher()->GetFilePath(sScriptFile)!=_W("")) 
	{
		bScriptExists = true;
	}
	else if(cResources::GetCreateAndLoadCompressedMaps())
	{
		sScriptFile = cString::SetFileExt(asFile,"chps");
		if(Interface<cEngine>::Get()->GetResources()->GetFileSearcher()->GetFilePath(sScriptFile)!=_W("")) 
		{
			bScriptExists = true;
		}
	}
	
	if(bScriptExists)
	{
		tString sCompileMessages = "";
		mpScript = mpEngine->GetResources()->GetScriptManager()->CreateScript(sScriptFile, &sCompileMessages);
		if(!mpScript)
		{
			//Only get errors!
			tStringVec sMessRows;
			tString sSepp = "\n";
			cString::GetStringVec(sCompileMessages, sMessRows, &sSepp);
			
			tString sErrorMess="";
			for(size_t i=0; i<sMessRows.size(); ++i)
			{
				if(cString::GetFirstStringPos(sMessRows[i], "ERR") >= 0)
				{
					sErrorMess += " "+sMessRows[i]+"\n";
				}
			}

			HPL_Fatal("Game", "Could not load script file '%s'!\n%s", sScriptFile.c_str(), sErrorMess.c_str());
		}
	}
	else
	{
		HPL_Error("Game", false, "Script file %s does not exist!", sScriptFile.c_str());
	}

	//Load the world
	mpWorld = mpEngine->GetScene()->LoadWorld(asFile,lFlags);
	if(mpWorld==NULL) 
		HPL_Fatal("Game", "Could not load world file '%s'", asFile.c_str());

	mpPhysicsWorld = mpWorld->GetPhysicsWorld();

	ApplyStaticCollideGroups();

	if(abLoadEntities) AfterWorldLoadEntitySetup();

	SetupScriptClass();

	Interface<cLuxBase>::Get()->mpCurrentMapLoading = NULL;


	return true;
}

//-----------------------------------------------------------------------

namespace {
	// Retail SOMA keeps an entity named "Camera" that follows the player camera;
	// scripts look it up by name (PlayerState_InteractiveCameraAnimation sets its
	// matrix every frame) and attach particle systems to it. This stand-in has no
	// body and is never saved.
	class cLuxCameraProxyEntity : public iEntity3D
	{
	public:
		cLuxCameraProxyEntity() : iEntity3D("Camera") {}
		tString GetEntityType(){ return "CameraProxy"; }
	};

	class cLuxCameraProxy : public iLuxEntity
	{
	public:
		cLuxCameraProxy(int alID, cLuxMap *apMap) : iLuxEntity("Camera", alID, apMap, eLuxEntityType_LastEnum) {}
		bool CanInteract(iPhysicsBody *apBody){ return false; }
		bool OnInteract(iPhysicsBody *apBody, const cVector3f &avPos){ return false; }
		void GiveDamage(float afAmount, int alStrength){}
		eLuxFocusCrosshair GetFocusCrosshair(iPhysicsBody *apBody, const cVector3f &avPos){ return eLuxFocusCrosshair_Default; }
		iEntity3D* GetAttachEntity(){ FollowCamera(); return &mEntity; }
		iLuxEntity_SaveData* CreateSaveData(){ return NULL; }
		int GetBodyNum(){ return 0; }
		iPhysicsBody* GetBody(int alIdx){ return NULL; }
	protected:
		void OnConnectionStateChange(iLuxEntity *apEntity, int alState){}
		void OnUpdate(float afTimeStep){ FollowCamera(); }
	private:
		void FollowCamera()
		{
			cMatrixf mtxCamera;
			if(iLuxProp::GetPlayerAttachMatrix("Camera", mtxCamera)) mEntity.SetMatrix(mtxCamera);
		}
		cLuxCameraProxyEntity mEntity;
	};
}

void cLuxMap::AfterWorldLoadEntitySetup()
{
	if(GetEntityByName("Camera", eLuxEntityType_LastEnum, -1)==NULL)
		AddEntity(new cLuxCameraProxy(GetFreeEntityID(), this));

	// Entity callbacks may append to the vector. Re-read its size and elements by index.
	for (size_t i = 0; i < mlstEntities.size(); ++i)
	{
		iLuxEntity *pEntity = mlstEntities[i];

		pEntity->AfterWorldLoad();
		if(pEntity->GetScriptComponent()) pEntity->GetScriptComponent()->AfterWorldLoad();
	}

	// HPL3 ConnectedEntity links, now that every entity exists.
	for(iLuxEntity *pEntity : mlstEntities) pEntity->SetupEntityConnection();
}

//-----------------------------------------------------------------------

void cLuxMap::OnEnter(bool abRunScript, bool abFirstTime)
{
	///////////////
	//On world load for all entities
	for (size_t i = 0; i < mlstEntities.size(); ++i)
	{
		iLuxEntity *pEntity = mlstEntities[i];

		pEntity->OnMapEnter();
	}

	if(abRunScript)
	{
		///////////////
		//Run script
		if(mpScript) 
		{
			if(abFirstTime)
			{
				mpScript->Run("OnStart()");
			}

			mpScript->Run("OnEnter()");
		}
	}
	
}


//-----------------------------------------------------------------------

void cLuxMap::OnLeave(bool abRunScript)
{
	StopSoundscapes();
	if(abRunScript)
	{
		if(mpScript) mpScript->Run("OnLeave()");
	}
}

//-----------------------------------------------------------------------

void cLuxMap::StopSoundscapes()
{
	auto *system = Interface<iSoundEventSystem>::Get();
	for(auto &level : mvSoundscapeLevels)
	{
		if(level.background.event && system) system->DestroyEvent(level.background.event, false);
		for(const tString &name : level.inside)
			if(auto *sound = mpWorld->GetSoundEntity(name)) sound->SetActive(false);
		level = SoundscapeLevel();
	}
	if(system)
		for(auto &old : mvOldBackgrounds) system->DestroyEvent(old.event, false);
	mvOldBackgrounds.clear();
	mvInsideRooms.clear();
	mSoundscapePick.fill(-1);
}

// Retail cLuxSoundscapeHandler::UpdateCharBodyAreas: unlike the background sound,
// which follows the camera, this is about the areas the player's body touches.
void cLuxMap::UpdateSoundPrefix()
{
	const cLuxSoundscapeRoom *pBest = NULL;
	for(const cLuxSoundscapeRoom& room : mvRooms)
	{
		if(pBest && room.prefixPriority <= pBest->prefixPriority) continue;
		auto *pArea = static_cast<iLuxArea*>(GetEntityByID(room.id, eLuxEntityType_Area));
		if(	pArea && pArea->IsActive() && pArea->GetBody() &&
			Interface<cLuxBase>::Get()->mpPlayer->CheckBodyCollision(pArea->GetBody(), this)) pBest = &room;
	}
	msSoundPrefix = pBest ? pBest->prefix : "";
}

//-----------------------------------------------------------------------

bool cLuxMap::GetRoomContains(const cLuxSoundscapeRoom& aRoom, const cVector3f& avPos)
{
	auto *area = static_cast<iLuxArea*>(GetEntityByID(aRoom.id, eLuxEntityType_Area));
	if(!area || !area->IsActive() || !area->GetBody()) return false;
	const auto local = cMath::MatrixMul(cMath::MatrixInverse(area->GetBody()->GetLocalMatrix()), avPos);
	const auto half = area->GetSize() * 0.5f;
	return std::abs(local.x) <= half.x && std::abs(local.y) <= half.y && std::abs(local.z) <= half.z;
}

// The areas the camera is in, in the order they were entered.
void cLuxMap::UpdateInsideRooms()
{
	const cVector3f listener = Interface<cLuxBase>::Get()->mpPlayer->GetCamera()->GetPosition();
	std::erase_if(mvInsideRooms, [&](int i){ return GetRoomContains(mvRooms[i], listener)==false; });
	for(int i = 0; i < (int)mvRooms.size(); ++i)
		if(std::find(mvInsideRooms.begin(), mvInsideRooms.end(), i)==mvInsideRooms.end() && GetRoomContains(mvRooms[i], listener))
			mvInsideRooms.push_back(i);
}

// Of the areas the camera is in, the one with the highest priority sets the reverb. The one entered
// first wins a tie. Outside every area there is none.
void cLuxMap::UpdateReverb()
{
	auto *system = dynamic_cast<cLuxFmodEventSystem*>(Interface<iSoundEventSystem>::Get());
	if(!system) return;

	const cLuxSoundscapeRoom *best = nullptr;
	for(int i : mvInsideRooms)
		if(mvRooms[i].reverb >= 0 && (!best || mvRooms[i].reverbPriority > best->reverbPriority)) best = &mvRooms[i];
	if(!best) system->SetReverb(0, 1, 1);
	else system->SetReverb(best->reverb, best->reverbAmount, best->reverbFade);
}

//-----------------------------------------------------------------------

// Retail cLuxSoundscapeHandler::UpdateActiveAreas. Every level has its own background sound and sound
// entities. As there, BG_FadeInTime is also the time the old sound fades out; BG_FadeOutTime is unused.
void cLuxMap::UpdateSoundscapes(float dt)
{
	if(mvRooms.empty()) return;
	auto *system = Interface<iSoundEventSystem>::Get();
	if(!system) return;

	const cVector3f listener = Interface<cLuxBase>::Get()->mpPlayer->GetCamera()->GetPosition();
	std::vector<cLuxSoundscapeLayer> layers;
	for(const auto &room : mvRooms) layers.push_back(room.layer);
	const tLuxSoundscapePick pick = LuxPickSoundscapes(layers, mvInsideRooms);
	if(pick != mSoundscapePick)
	{
		mSoundscapePick = pick;
		for(int i = 0; i < glLuxSoundscapeLevels; ++i)
			SetSoundscapeLevel(mvSoundscapeLevels[i], pick[i] < 0 ? nullptr : &mvRooms[pick[i]],
							   LuxSoundscapeParentVolume(layers, pick, i), listener);
	}

	auto update = [&](Background &bg)
	{
		const float step = bg.rate * dt;
		if(bg.rate == 0 || std::abs(bg.target - bg.volume) <= step) bg.volume = bg.target;
		else bg.volume += bg.target > bg.volume ? step : -step;
		bg.event->SetPosition(listener);
		bg.event->SetVolume(bg.volume);
	};
	for(auto &level : mvSoundscapeLevels)
		if(level.background.event) update(level.background);
	for(size_t i = 0; i < mvOldBackgrounds.size();)
	{
		update(mvOldBackgrounds[i]);
		if(mvOldBackgrounds[i].volume > 0){ ++i; continue; }
		system->DestroyEvent(mvOldBackgrounds[i].event, false);
		mvOldBackgrounds.erase(mvOldBackgrounds.begin() + i);
	}
}

void cLuxMap::SetSoundscapeLevel(SoundscapeLevel &level, const cLuxSoundscapeRoom *room, float parentVolume, const cVector3f &listener)
{
	auto missing = [this](const tString &name) {
		if(mMissingSounds.insert(name).second)
			HPL_Warning("Game", false, "Missing soundscape event or entity '%s'", name.c_str());
	};

	////////////////////////
	// Background sound
	Background &bg = level.background;
	const tString name = room ? room->background : tString();
	if(bg.event && name == level.name && room->volume == level.volume && bg.event->IsPlaying())
	{
		bg.target = room->volume * parentVolume;
		bg.rate = room->transitionSpeed;
	}
	else
	{
		const float fadeTime = name.empty() ? level.fadeTime : room->fadeIn;
		if(bg.event)
		{
			bg.target = 0;
			bg.rate = fadeTime > 0 ? bg.volume / fadeTime : 0;
			mvOldBackgrounds.push_back(bg);
		}
		bg = Background();
		level.name = name;
		if(!name.empty())
		{
			level.volume = room->volume;
			level.fadeTime = fadeTime;
			bg.event = Interface<iSoundEventSystem>::Get()->CreateEvent(name, false);
			if(bg.event)
			{
				bg.target = room->volume * parentVolume;
				bg.rate = fadeTime > 0 ? bg.target / fadeTime : 0;
				bg.event->SetPosition(listener);
				bg.event->SetVolume(0);
				bg.event->Start();
			}
			else missing(name);
		}
	}

	////////////////////////
	// Sound entities: heard only inside the area, or only outside it.
	if(room){ level.spotIn = room->spotIn; level.spotOut = room->spotOut; }
	const tStringVec inside = room ? room->inside : tStringVec();
	const tStringVec outside = room ? room->outside : tStringVec();
	auto fade = [&](const tStringVec &names, const tStringVec &skip, bool in, bool activate) {
		for(const tString &sName : names)
		{
			if(std::find(skip.begin(), skip.end(), sName) != skip.end()) continue;
			auto *sound = mpWorld->GetSoundEntity(sName);
			if(!sound){ missing(sName); continue; }
			const float time = in ? level.spotIn : level.spotOut;
			const float speed = time > 0 ? 1 / time : 0;
			if(activate) sound->SetActive(true);
			if(in) sound->FadeIn(speed);
			else sound->FadeOut(speed);
		}
	};
	fade(level.inside, inside, false, false);
	fade(inside, level.inside, true, true);
	fade(level.outside, outside, true, false);
	fade(outside, level.outside, false, false);
	level.inside = inside;
	level.outside = outside;
}

//-----------------------------------------------------------------------

float cLuxMap::GetElapsedTime(int alTimeStamp) const
{
	return (float)(mlTimeStamp - alTimeStamp) / (float)Interface<cEngine>::Get()->GetUpdatesPerSec();
}

//-----------------------------------------------------------------------

void cLuxMap::Update(float afTimeStep)
{
	++mlTimeStamp;
	UpdateCheckCommentaryIconActive(afTimeStep);
    UpdateDissolveEntities(afTimeStep);
	UpdateTimers(afTimeStep);
	
	UpdateToBeDesotroyedEntities(true);	
	{ // TEMP_TEST_SCRIPT
		struct cLine { float a, b; bool done; tString code; };
		static std::vector<cLine> vLines; static bool bInit = false; static float fT = 0; fT += afTimeStep;
		if(!bInit) { bInit = true;
			if(const char *f = std::getenv("HPL_TEMP_SCRIPT")) if(FILE *h = fopen(f, "r")) { char b[4096];
				while(fgets(b, sizeof(b), h)) { cLine l{0,0,false,""}; int n = 0; if(sscanf(b, "%f %f %n", &l.a, &l.b, &n) >= 2) { l.code = b + n; vLines.push_back(l); } } fclose(h); } }
		for(auto &l : vLines) if(!l.done && fT >= l.a) { if(fT >= l.b) l.done = true; if(l.b <= l.a) HPL_Info("Game", "TEMPTEST %.1f %s", fT, l.code.c_str()); RunScript(l.code); }
	} // TEMP_TEST_SCRIPT_END

	////////////////////////////////////
	// Iterate entities
	for (size_t i = 0; i < mlstEntities.size(); ++i)
	{
		iLuxEntity *pEntity = mlstEntities[i];

		// Inactive areas follow their parent too: scripts activate them later.
		if(pEntity->GetEntityType() == eLuxEntityType_Area)
			static_cast<iLuxArea*>(pEntity)->UpdateParentAttach();

        if(pEntity->IsActive()) 
			pEntity->UpdateLogic(afTimeStep);
		else // as do inactive entities on a socket, which active ones do in UpdateLogic
			hpl3script::UpdateSocketAttachment(pEntity);
	}

	UpdateToBeDesotroyedEntities(true);

	// HPL3 entity scripts: OnPostUpdate after every entity has updated.
	for (size_t i = 0; i < mlstEntities.size(); ++i)
	{
		iLuxEntity *pEntity = mlstEntities[i];
		if(pEntity->IsActive() && pEntity->GetScriptComponent())
			pEntity->PostUpdateLogic(afTimeStep);
	}

	UpdateLampLightConnections(afTimeStep);
	UpdateSoundPrefix();
	UpdateInsideRooms();
	UpdateSoundscapes(afTimeStep);
	UpdateReverb();

	RunUpdateCallback(afTimeStep);
	hpl3script::DeliverGameplayPhysicsQueries(this);
}

//-----------------------------------------------------------------------

void cLuxMap::BroadcastSoundHeardEvent(const tString& asName, const cVector3f& avPosition, float afRadius, int alPrio, bool abPhysicsObject)
{
	for(iLuxEntity *pEntity : mlstEntities)
		for(iLuxEntityComponent *pComponent : pEntity->GetComponents())
			if(auto *pListener = dynamic_cast<cLuxSoundListener*>(pComponent))
				pListener->OnSound(asName, avPosition, afRadius, alPrio, abPhysicsObject);
}

//-----------------------------------------------------------------------

void cLuxMap::PostUpdate(float afTimeStep)
{
	// Parents are moved by the physics step, after Update. Without this, attached
	// props are drawn one step behind a moving parent. Inactive props follow too, as
	// in retail (iLuxEntity::PostUpdate): scripts swap them in for their parent.
	for(size_t i = 0; i < mlstEntities.size(); ++i)
	{
		iLuxEntity *pEntity = mlstEntities[i];
		if(pEntity->GetEntityType() == eLuxEntityType_Area)
			static_cast<iLuxArea*>(pEntity)->UpdateParentAttach();
		else if(pEntity->GetEntityType() == eLuxEntityType_Prop)
			static_cast<iLuxProp*>(pEntity)->UpdateParentAttach();
	}
}

//-----------------------------------------------------------------------

void cLuxMap::RunTimer(const tString& asTimerFunc, const tString& asTimerName)
{
	if(!mpScript) return;
	if(this != Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap()) return;

	// "$Func": a global function of the script helpers, not a method of the map class.
	if(asTimerFunc.find('$') != tString::npos)
	{
		LuxCallMapScript("void", asTimerFunc, "const tString &in asTimer",
						 [&](asIScriptContext *apCtx) { apCtx->SetArgObject(0, (void*)&asTimerName); });
		return;
	}

	// Call the function directly instead of compiling a line of script for every timer.
	// Fall back to the old way for anything that is not a plain void Func(string) callback.
	if(mpScript->RunFuncString(asTimerFunc, asTimerName)==false)
		mpScript->Run(asTimerFunc+"(\""+asTimerName+"\")");
}

//-----------------------------------------------------------------------

void cLuxMap::RunUpdateCallback(float afTimeStep)
{
	if(!mpScript) return;
	if(this != Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap()) return;

	// Optional per-frame map script callback: void OnUpdate(float afStep)
	mpScript->RunFuncFloat("OnUpdate", afTimeStep);

	// HPL3 map classes (cScrMap): retail calls Update then PostUpdate each logic step.
	RunScriptMethodFloat("void Update(float)", afTimeStep);
	RunScriptMethodFloat("void PostUpdate(float)", afTimeStep);
}

void cLuxMap::RunScriptMethodFloat(const char* asDecl, float afX)
{
	if(mbScriptClass==false) return;
	cSqScript *pScript = dynamic_cast<cSqScript*>(mpScript.Get());
	if(pScript && pScript->PrepareMethod(asDecl))
	{
		pScript->GetContext()->SetArgFloat(0, afX);
		pScript->ExecutePrepared(asDecl);
	}
}

bool cLuxMap::RunScriptMethodVoidNested(const tString& asDecl)
{
	if(mbScriptClass==false) return false;
	cSqScript *pScript = dynamic_cast<cSqScript*>(mpScript.Get());
	asIScriptObject *pObject = pScript ? pScript->GetScriptObject() : NULL;
	if(pObject==NULL) return false;
	asIScriptFunction *pFunc = pObject->GetObjectType()->GetMethodByDecl(asDecl.c_str());
	if(pFunc==NULL) return false;

	asIScriptContext *pCtx = pScript->GetContext();
	bool bOwned = false;
	if(pCtx==NULL || pCtx->GetState()==asEXECUTION_ACTIVE)
	{
		pCtx = pObject->GetEngine()->CreateContext();
		bOwned = true;
	}
	if(pCtx && pCtx->Prepare(pFunc) >= 0)
	{
		pCtx->SetObject(pObject);
		if(pCtx->Execute()==asEXECUTION_EXCEPTION)
			HPL_Error("Game", false, "Script exception in '%s' (map %s): %s", asDecl.c_str(), msName.c_str(),
				  pCtx->GetExceptionString() ? pCtx->GetExceptionString() : "");
	}
	if(bOwned && pCtx) pCtx->Release();
	return true;
}

void cLuxMap::RunScriptVariableUpdate(float afFrameTime)
{
	if(this != Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap()) return;
	RunScriptMethodFloat("void VariableUpdate(float)", afFrameTime);
}

//-----------------------------------------------------------------------

void cLuxMap::RunScript(const tString& asCommand)
{
	if(!mpScript) return;
	if(this != Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap()) return;

    mpScript->Run(asCommand);
}

bool cLuxMap::SetupScriptClass()
{
	mbScriptClass = false;
	cSqScript *pScript = dynamic_cast<cSqScript*>(mpScript.Get());
	if(pScript==NULL || pScript->CreateScriptObject("cScrMap")==false) return false;
	mbScriptClass = true;

	if(pScript->PrepareMethod("void SetupBaseInterface(cLuxMap@)"))
	{
		pScript->GetContext()->SetArgObject(0, this);
		pScript->ExecutePrepared("SetupBaseInterface");
	}
	return true;
}

void cLuxMap::RunSetup()
{
	if(mbScriptClass==false) return;
	cSqScript *pScript = dynamic_cast<cSqScript*>(mpScript.Get());
	if(pScript && pScript->PrepareMethod("void Setup()")) pScript->ExecutePrepared("Setup");
}

void cLuxMap::RunScriptAction(int alAction, bool abPressed)
{
	if(mbScriptClass==false) return;
	cSqScript *pScript = dynamic_cast<cSqScript*>(mpScript.Get());
	if(pScript && pScript->PrepareMethod("void OnAction(int, bool)"))
	{
		pScript->GetContext()->SetArgDWord(0, (asDWORD)alAction);
		pScript->GetContext()->SetArgByte(1, abPressed ? 1 : 0);
		pScript->ExecutePrepared("OnAction");
	}
}

void cLuxMap::RunScriptOnGui(float afTimeStep)
{
	if(mbScriptClass==false) return;
	cSqScript *pScript = dynamic_cast<cSqScript*>(mpScript.Get());
	if(pScript && pScript->PrepareMethod("void OnGui(float)"))
	{
		pScript->GetContext()->SetArgFloat(0, afTimeStep);
		pScript->ExecutePrepared("OnGui");
	}
}

bool cLuxMap::RunScriptPropGui(const tString& asFunc, const tString& asEntity, float afTimeStep)
{
	if(mbScriptClass==false || asFunc.empty()) return false;

	// "$Func": a global function of the script helpers, not a method of the map class.
	if(asFunc.find('$') != tString::npos)
	{
		return LuxCallMapScript("void", asFunc, "const tString &in asEntityName, float afTimeStep",
								[&](asIScriptContext *apCtx) { apCtx->SetArgObject(0, (void*)&asEntity); apCtx->SetArgFloat(1, afTimeStep); });
	}

	cSqScript *pScript = dynamic_cast<cSqScript*>(mpScript.Get());
	if(pScript==NULL || pScript->PrepareMethod("void " + asFunc + "(const tString&in, float)")==NULL) return false;
	tString sEntity = asEntity;
	pScript->GetContext()->SetArgAddress(0, &sEntity);
	pScript->GetContext()->SetArgFloat(1, afTimeStep);
	return pScript->ExecutePrepared(asFunc);
}

//-----------------------------------------------------------------------

bool cLuxMap::RecompileScript(tString *apOutput)
{
	mpScript = {}; // release old script

	tString sScriptFile = cString::SetFileExt(msFileName,"hps");
	if(Interface<cEngine>::Get()->GetResources()->GetFileSearcher()->GetFilePath(sScriptFile)!=_W(""))
	{
		mpScript = mpEngine->GetResources()->GetScriptManager()->CreateScript(sScriptFile, apOutput);
		mbScriptClass = false;
		SetupScriptClass();
		RunSetup();

		return mpScript.IsValid();
	}
	else
	{
		HPL_Error("Game", false, "Script file %s does not exist!", sScriptFile.c_str());
		return true;
	}
}

//-----------------------------------------------------------------------

void cLuxMap::OnRenderSolid(DebugDraw* apDebugDraw)
{
	if(Interface<cLuxBase>::Get()->mpDebugHandler->GetShowEntityInfo()==false) return;

	for (size_t i = 0; i < mlstEntities.size(); ++i)
	{
		iLuxEntity *pEntity = mlstEntities[i];

		if(pEntity->IsActive())
			pEntity->OnRenderSolid(apDebugDraw);
	}
}

//-----------------------------------------------------------------------

void cLuxMap::PlacePlayerAtStartPos(const tString& asPosName)
{
	cLuxNode_PlayerStart *pNode = GetPlayerStart(asPosName);

	if(pNode == NULL)
	{
		HPL_Error("Game", false, "StartPos '%s' does not exist!", asPosName.c_str());
		pNode = GetFirstPlayerStart();
	}
	if(pNode)
	{
		Interface<cLuxBase>::Get()->mpPlayer->PlaceAtStartNode(pNode);
		// HPL_DIAGNOSTIC_START_XYZ="x y z [yaw radians]": stand there instead
		// (repeatable timings and captures away from the start area).
		if(const char* pXyz = std::getenv("HPL_DIAGNOSTIC_START_XYZ"))
		{
			cVector3f vPos(0);
			float fAngle = pNode->GetAngle();
			if(std::sscanf(pXyz, "%f %f %f %f", &vPos.x, &vPos.y, &vPos.z, &fAngle) >= 3)
				Interface<cLuxBase>::Get()->mpPlayer->MoveToPosition(vPos, fAngle, false);
		}
	}
}

//-----------------------------------------------------------------------

void cLuxMap::SetCheckPoint(const tString& asName, const tString& asStartPos, const tString& asCallback)
{
	if(msCheckPointName == asName) return;

	msCheckPointName = asName;
	msCheckPointStartPos = asStartPos;
	msCheckPointCallback = asCallback;
	mlCheckPointCount =0;

	////////////////////////////////////
	// Get the highest prio looping music playing
	msCheckPointMusic = "";
	for(int i= Interface<cLuxBase>::Get()->mpMusicHandler->GetMaxPrio();i>=0; --i)
	{
		cLuxMusic *pMusic = Interface<cLuxBase>::Get()->mpMusicHandler->GetMusic(i);
		if(pMusic->msFile != "" && pMusic->mbLoop && pMusic->mbSpecialEffect==false)
		{
			msCheckPointMusic = pMusic->msFile;
			mlCheckPointMusicPrio = i;
			mbCheckPointMusicResume = pMusic->mbResume;

			mfCheckPointMusicVolume = pMusic->mfVolume;
			
			//When music handler plays music, it multiplies it to get a new volume. Need to change that back when storing.
			float fMusicVolumeMul =Interface<cLuxBase>::Get()->mpMusicHandler->GetVolumeMul();
			if(fMusicVolumeMul>0) mfCheckPointMusicVolume /= fMusicVolumeMul;

			break;
		}
	}
	
	Interface<cLuxBase>::Get()->mpDebugHandler->AddMessage(	_W("Setting check point ") + cString::To16Char(msCheckPointName) +
										_W(" Music: '") + cString::To16Char(msCheckPointMusic)+_W("'"), 
										false);

}

//-----------------------------------------------------------------------


void cLuxMap::LoadCheckPoint()
{
	Interface<cLuxBase>::Get()->mpDebugHandler->AddMessage(_W("Loading check point ") + cString::To16Char(msCheckPointName) +_W(" Count: ") + cString::ToStringW(mlCheckPointCount), false);
	Interface<cLuxBase>::Get()->mpProgressLogHandler->AddLog(eLuxProgressLogLevel_High, "Loading checkpoint "+msCheckPointName+" count: "+cString::ToString(mlCheckPointCount));

	//////////////////////////////
	// Place player
	PlacePlayerAtStartPos(msCheckPointStartPos);

	//////////////////////////////
	// Effects
    Interface<cLuxBase>::Get()->mpEffectHandler->GetFade()->FadeIn(0.2f);
    
	//////////////////////////////
	// Music
	Interface<cLuxBase>::Get()->mpMusicHandler->Reset();
	if(msCheckPointMusic != "")
		Interface<cLuxBase>::Get()->mpMusicHandler->Play(msCheckPointMusic, true, mfCheckPointMusicVolume, 1, mlCheckPointMusicPrio,mbCheckPointMusicResume, false);


	//////////////////////////////
	// Run script (last thing done!)
	RunScript(msCheckPointCallback + "(\""+ msCheckPointName + "\", "+cString::ToString(mlCheckPointCount)+")"  );
	
	mlCheckPointCount++;
}

//-----------------------------------------------------------------------

void cLuxMap::CreateEntity(const tString& asName, const tString& asFile, const cMatrixf& a_mtxTransform,const cVector3f& avScale)
{
	//Only set var if not already set!
	bool bSetCurrentMapLoading = Interface<cLuxBase>::Get()->mpCurrentMapLoading==NULL;
	
	if(bSetCurrentMapLoading)	Interface<cLuxBase>::Get()->mpCurrentMapLoading = this;

	mpWorld->CreateEntity(asName, a_mtxTransform, asFile,GetFreeEntityID() , true, avScale);

	if(bSetCurrentMapLoading)	Interface<cLuxBase>::Get()->mpCurrentMapLoading = NULL;
}
//-----------------------------------------------------------------------

void cLuxMap::DestroyAllEntities()
{
	hpl3script::ClearGameplayPhysicsQueries(this);
	msetPausedTimers.clear();
	mmapTimerIntervals.clear();
	mpCurrentTimer = NULL;
	STLDeleteAll(mlstTimers);

	STLDeleteAll(mlstLampLightConnections);//Since these depend on entities, destroy...

	mbDeletingAllWorldEntities = true;
	STLDeleteAll(mlstEntities);
	mbDeletingAllWorldEntities = false;
	
	m_mapEntitiesByID.clear();
	m_mapEntitiesByName.clear();
	mlstToBeDestroyedEntities.clear();
	mpLatestAddedEntity = NULL;

	mbCommentaryIconsActive = false;//Can reset this since all commentary icons are destroyed
}

//-----------------------------------------------------------------------

void cLuxMap::AddEntity(iLuxEntity *apEntity)
{
	tString sLowerName = cString::ToLowerCase(apEntity->GetName());
	// A duplicate name makes lookups by name pick either entity.
	if(sLowerName != "" && m_mapEntitiesByName.find(sLowerName) != m_mapEntitiesByName.end())
		HPL_Warning("Game", false, "Map '%s': more than one entity is named '%s'; lookups by name pick one of them.",
				msName.c_str(), apEntity->GetName().c_str());
	m_mapEntitiesByName.insert(tLuxEntityNameMap::value_type(sLowerName, apEntity));
	m_mapEntitiesByID.insert(tLuxEntityIDMap::value_type(apEntity->GetID(), apEntity));
	mlstEntities.push_back(apEntity);

	mpLatestAddedEntity = apEntity;
}

void cLuxMap::DestroyEntity(iLuxEntity *apEntity)
{
	if(mbDeletingAllWorldEntities) HPL_Warning("Game", false, "Trying to delete entity '%s' when Map is destroying all entities!", apEntity->GetName().c_str());

	if(apEntity->GetDestroyMe()) return;

	apEntity->DestroyMe();
    mlstToBeDestroyedEntities.push_back(apEntity);
}

//-----------------------------------------------------------------------

void cLuxMap::PreloadEntity(const tString &asFile)
{
	if(asFile=="" || msetPreloadedEntities.insert(asFile).second==false) return;
	if(cMesh *pMesh = iLuxEntity::LoadEntityModelMesh(asFile)) mvPreloadedMeshes.push_back(pMesh);
}

//-----------------------------------------------------------------------

bool cLuxMap::NameMatches(const char *apPattern, const char *apName)
{
	if(*apPattern == 0) return *apName == 0;
	if(*apPattern == '*') return NameMatches(apPattern + 1, apName) || (*apName && NameMatches(apPattern, apName + 1));
	return *apName && (*apPattern == '?' || *apPattern == *apName) && NameMatches(apPattern + 1, apName + 1);
}

void cLuxMap::GetEntityArray(const tString& asPattern, std::vector<iLuxEntity*>& avOutEntities)
{
	for(iLuxEntity *pEntity : mlstEntities)
		if(NameMatches(asPattern.c_str(), pEntity->GetName().c_str())) avOutEntities.push_back(pEntity);
}

//-----------------------------------------------------------------------

iLuxEntity *cLuxMap::GetEntityByName(const tString& asName, eLuxEntityType aType, int alSubType)
{
	tLuxEntityNameMapIt it = m_mapEntitiesByName.find(cString::ToLowerCase(asName));
	if(it == m_mapEntitiesByName.end()) return NULL;

	iLuxEntity *pEntity = it->second;
	if(LuxIsCorrectType(pEntity, aType, alSubType)== false) return NULL;

	return pEntity;
}

iLuxEntity *cLuxMap::GetEntityByID(int alID, eLuxEntityType aType, int alSubType)
{
	tLuxEntityIDMapIt it = m_mapEntitiesByID.find(alID);
	if(it == m_mapEntitiesByID.end()) return NULL;

	iLuxEntity *pEntity = it->second;

	if(LuxIsCorrectType(pEntity, aType, alSubType)== false) return NULL;

	return pEntity;
}

//-----------------------------------------------------------------------

bool cLuxMap::EntityExists(iLuxEntity *apEntity)
{
	return std::find(mlstEntities.begin(), mlstEntities.end(), apEntity) != mlstEntities.end();
}

//-----------------------------------------------------------------------

const tLuxEntityList &cLuxMap::GetEntities() const
{
	return mlstEntities;
}

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------


//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

void cLuxMap::DestroyAllRopes()
{
	// DestroyRopeEntity erases from the world and deletes the renderable.
	const auto ropes = mpWorld->GetRopeEntities();
	for (auto *rope : ropes)
	{
		auto *physicsRope = rope->GetPhysicsRope();
		mpWorld->DestroyRopeEntity(rope);
		mpPhysicsWorld->DestroyRope(physicsRope);
	}
}

//-----------------------------------------------------------------------

iPhysicsBody* cLuxMap::GetBodyFromEntityBodyIdPair(const cLuxIdPair &aIdPair)
{
	iLuxEntity *pEntity = GetEntityByID(aIdPair.mlParentId);
	if(pEntity==NULL) return NULL;

	if(pEntity->GetEntityType() == eLuxEntityType_Prop)
	{	
		iLuxProp *pProp = static_cast<iLuxProp*>(pEntity);

        return pProp->GetBodyFromID(aIdPair.mlChildId);	
	}
	else
	{
		return NULL;
	}
}

//-----------------------------------------------------------------------

bool cLuxMap::CheckCollision(iLuxCollideCallbackContainer *apCollider1, iLuxCollideCallbackContainer* apCollider2)
{
	cCollideData collideData;
	collideData.SetMaxSize(1);

	for(int body1=0; body1<apCollider1->GetBodyNum(); ++body1)
	for(int body2=0; body2<apCollider2->GetBodyNum(); ++body2)
	{
		iPhysicsBody *pBody1 = apCollider1->GetBody(body1);
		iPhysicsBody *pBody2 = apCollider2->GetBody(body2);

		if(cMath::CheckBVIntersection(*pBody1->GetBoundingVolume(), *pBody2->GetBoundingVolume())==false)
		{
			continue;
		}

		if(mpPhysicsWorld->CheckShapeCollision(pBody1->GetShape(), pBody1->GetLocalMatrix(), 
											pBody2->GetShape(), pBody2->GetLocalMatrix(),
											collideData,1,false))
		{
			return true;
		}
	}

	return false;
}

//-----------------------------------------------------------------------
void cLuxMap::AddPlayerStart(cLuxNode_PlayerStart *apNode)
{
	m_mapPlayerStartNodes.insert(tLuxPlayerStartMap::value_type(apNode->GetName(), apNode));
	mvPlayerStartNodes.push_back(apNode);
}

cLuxNode_PlayerStart * cLuxMap::GetPlayerStart(const tString & asName)
{
	tLuxPlayerStartMapIt it = m_mapPlayerStartNodes.find(asName);
	if(it == m_mapPlayerStartNodes.end()){
		HPL_Warning("Game", false, "Could not find player start node '%s'", asName.c_str());
		return NULL;
	}

	return it->second;
}

//-----------------------------------------------------------------------

cLuxNode_PlayerStart *cLuxMap::GetFirstPlayerStart()
{
	tLuxPlayerStartMapIt it = m_mapPlayerStartNodes.begin();
	if(it == m_mapPlayerStartNodes.end()) return NULL;

	return it->second;
}

//-----------------------------------------------------------------------

void cLuxMap::AddPosNode(cLuxNode_Pos *apNode)
{
	m_mapPosNodes.insert(tLuxPosNodeMap::value_type(apNode->GetName(), apNode));
}

cLuxNode_Pos *cLuxMap::GetPosNode(const tString & asName)
{
	tLuxPosNodeMapIt it = m_mapPosNodes.find(asName);
	if(it == m_mapPosNodes.end()){
		HPL_Warning("Game", false, "Could not find pos node '%s'", asName.c_str());
		return NULL;
	}

	return it->second;
}

//-----------------------------------------------------------------------

void cLuxMap::AddUseItemCallback(	const tString& asName, const tString& asItem, const tString& asEntity,
									const tString& asFunction, bool abAutoCallback)
{
	cLuxUseItemCallback *pCallback = new cLuxUseItemCallback();

	pCallback->msName = asName;
	pCallback->msItem = asItem;
	pCallback->msEntity = asEntity;
	pCallback->msFunction = asFunction;
	pCallback->mbAutoDestroy = abAutoCallback;
	
	mlstUseItemCallbacks.push_back(pCallback);
}

void cLuxMap::RemoveUseItemCallback( const tString& asName)
{
	tLuxUseItemCallbackListIt it = mlstUseItemCallbacks.begin();
	for(; it != mlstUseItemCallbacks.end(); ++it)
	{
		cLuxUseItemCallback *pCallback = *it;

		if(pCallback->msName == asName)
		{
			delete pCallback;
			mlstUseItemCallbacks.erase(it);
			return;
		}
	}

	HPL_Warning("Game", false, "Could not find use item callback '%s'!", asName.c_str());
}

void cLuxMap::RemoveUseItemCallback(cLuxUseItemCallback * apCallback, const tString& asName)
{
	tLuxUseItemCallbackListIt it = mlstUseItemCallbacks.begin();
	for(; it != mlstUseItemCallbacks.end(); ++it)
	{
		cLuxUseItemCallback *pCallback = *it;
		
		if(pCallback == apCallback)
		{
			//Safety check that the callback really is the same!
			if(asName != "" && pCallback->msName != asName)
			{
				break;	
			}

			delete apCallback;
			mlstUseItemCallbacks.erase(it);
			break;
		}
	}
}

cLuxUseItemCallback* cLuxMap::GetUseItemCallback(const tString& asItem, const tString& asEntity)
{
	tLuxUseItemCallbackListIt it = mlstUseItemCallbacks.begin();
	for(; it != mlstUseItemCallbacks.end(); ++it)
	{
		cLuxUseItemCallback *pCallback = *it;
		//Log("Checking '%s' n '%s' vs callback: '%s' '%s' '%s' '%s'\n", 
		//	asItem.c_str(), asEntity.c_str(), 
		//	pCallback->msName.c_str(), pCallback->msEntity.c_str(), pCallback->msItem.c_str(), pCallback->msFunction.c_str());


        if(pCallback->msItem == asItem && pCallback->msEntity == asEntity)
		{
			return pCallback;
		}
	}

	return NULL;
}

//-----------------------------------------------------------------------

void cLuxMap::AddTimer(const tString& asName, float afTime, const tString& asFunction)
{
	cLuxEventTimer *pTimer = new cLuxEventTimer();
	pTimer->msName = asName;
	pTimer->mfCount = afTime > 0 ? afTime : 0.001f; //Not allow 0 or lower for time!
	pTimer->msFunction = asFunction;
	pTimer->mbDestroyMe = false;

	mmapTimerIntervals[pTimer] = pTimer->mfCount;
	// In front, as retail: a timer's function can add a timer with its own name
	// (every step of a sequence does), and GetTimer must find the new one, not
	// the expired one that is running. SequenceStates_IsActive depends on it.
	mlstTimers.insert(mlstTimers.begin(), pTimer);
}

//-----------------------------------------------------------------------

void cLuxMap::RemoveTimer(const tString& asName)
{
	for(tLuxEventTimerListIt it= mlstTimers.begin(); it != mlstTimers.end(); )
	{
		cLuxEventTimer *pTimer = *it;
		if(pTimer->msName == asName)
		{
			if(mbUpdatingTimers)
			{
				pTimer->mbDestroyMe = true;
				++it;
			}
			else
			{
				it = mlstTimers.erase(it);
				msetPausedTimers.erase(pTimer);
			mmapTimerIntervals.erase(pTimer);
			delete pTimer;
				
			}
			
		}
		else
		{
			++it;
		}
	}
}

//-----------------------------------------------------------------------

cLuxEventTimer* cLuxMap::GetTimer(const tString& asName)
{
	for(tLuxEventTimerListIt it= mlstTimers.begin(); it != mlstTimers.end();++it)
	{
		cLuxEventTimer *pTimer = *it;
		if(pTimer->msName == asName)
		{
			return pTimer;
		}
	}

	return NULL;
}

cLuxEventTimer* cLuxMap::GetTimerForUserVar(const tString& asName)
{
	if(mpCurrentTimer && mpCurrentTimer->msName == asName) return mpCurrentTimer;
	for(cLuxEventTimer *pTimer : mlstTimers)
		if(pTimer->msName == asName && pTimer->mbDestroyMe==false) return pTimer;

	HPL_Error("Game", false, "Could not find timer '%s' for its user variable", asName.c_str());
	return NULL;
}

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

void cLuxMap::AddDissolveEntity(cMeshEntity *apMeshEntity, float afTime)
{
	cMesh *pMesh = apMeshEntity->GetMesh();
	pMesh->AddReference();

	cMeshEntity *pNewEntity = mpWorld->CreateMeshEntity(apMeshEntity->GetName()+"_Dissolve", pMesh);
	pNewEntity->SetIlluminationAmount(apMeshEntity->GetIlluminationAmount());

	pNewEntity->Stop();

    cLuxDissolveEntity *pDissolveEnt = new cLuxDissolveEntity(this);
	pDissolveEnt->mpEntity = pNewEntity;
	pDissolveEnt->mfFadeSpeed = 1.0f/afTime;
	pDissolveEnt->mfAlpha =1;

	//////////////////////
	//Set up transform
	if(pMesh->GetSkeleton())
	{
		pNewEntity->SetMatrix(apMeshEntity->GetWorldMatrix());

		for(int i=0; i<pNewEntity->GetBoneStateNum(); ++i)
		{
			cBoneState *pOldBone = apMeshEntity->GetBoneState(i);
			cBoneState *pNewBone = pNewEntity->GetBoneState(i);

			pNewBone->SetActive(false);
			pNewBone->SetMatrix(pOldBone->GetLocalMatrix());
		}
	}
	else
	{
		for(int i=0; i<pNewEntity->GetSubMeshEntityNum(); ++i)
		{
			cSubMeshEntity *pOldEnt = apMeshEntity->GetSubMeshEntity(i);
			cSubMeshEntity *pSubEnt = pNewEntity->GetSubMeshEntity(i);
			pSubEnt->SetMatrix(pOldEnt->GetWorldMatrix());
		}
	}

	
	mlstDissolveEntities.push_back(pDissolveEnt);
}

//-----------------------------------------------------------------------

cLuxLampLightConnection* cLuxMap::AddLampLightConnection(iLuxProp *apProp, iLight *apLight, float afAmount, bool abUseOnColor, bool abUseSpec, int alType)
{
	cLuxLampLightConnection *pConnection = GetLampLightConnection(apLight);
	if(pConnection == NULL)
	{
		pConnection = new cLuxLampLightConnection(apLight);
		mlstLampLightConnections.push_back(pConnection);
	}
    
	pConnection->AddLamp(apProp, afAmount, abUseOnColor, abUseSpec, (eLuxLampLightConnectionType)alType);
	pConnection->Update(0.001f);
	return pConnection;
}

//-----------------------------------------------------------------------

cLuxLampLightConnection* cLuxMap::GetLampLightConnection(iLight *apLight)
{
	tLuxLampLightConnectionListIt it = mlstLampLightConnections.begin();
	for(; it != mlstLampLightConnections.end(); ++it)
	{
		cLuxLampLightConnection* pConnection = *it;
        if(pConnection->GetLight() ==apLight) return pConnection;
	}
	return NULL;
}

//-----------------------------------------------------------------------

cLuxScriptVar* cLuxMap::GetVar(const tString &asName)
{
	tLuxScriptVarMapIt it = m_mapVars.find(asName);
	if(it != m_mapVars.end()) return &(it->second);

	m_mapVars.insert(tLuxScriptVarMap::value_type(asName, cLuxScriptVar(asName)));
	it = m_mapVars.find(asName);
	return &(it->second);
}

//-----------------------------------------------------------------------


//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------

int cLuxMap::GetFreeEntityID()
{
	int lEntId =0;

	//Iterate the IDs until a free is found
	tLuxEntityIDMapIt it = m_mapEntitiesByID.begin();
	for(; it != m_mapEntitiesByID.end(); ++it)
	{
		int lId = it->first;
		
		if(lId != lEntId) return lEntId;
		++lEntId;
	}
	
	return lEntId;
}

//-----------------------------------------------------------------------

void cLuxMap::UpdateToBeDesotroyedEntities(bool abUseCallbacks)
{
	// HPL3 EntityWasDestroyed(): true for the update in which entities were destroyed.
	mbEntityWasDestroyed = mlstToBeDestroyedEntities.empty()==false;

	for (size_t i = 0; i < mlstToBeDestroyedEntities.size(); ++i)
	{
		iLuxEntity *pEntity = mlstToBeDestroyedEntities[i];

		if(abUseCallbacks)
		{
			pEntity->BeforeEntityDestruction();
			if(pEntity->GetScriptComponent()) pEntity->GetScriptComponent()->BeforeEntityDestruction();
		}
		
		STLFindAndRemove(mlstEntities, pEntity);
		STLMapFindAndRemove(m_mapEntitiesByName, pEntity);
		STLMapFindAndRemove(m_mapEntitiesByID, pEntity);

		delete pEntity;
	}

	mlstToBeDestroyedEntities.clear();
}
//-----------------------------------------------------------------------

void cLuxMap::UpdateTimers(float afTimeStep)
{
	// A callback must not recursively walk or delete the active timer list.
	if(mbUpdatingTimers) return;
	mbUpdatingTimers = true;

	//////////////////////
	// Update time (do this here so a timer callback is not called in the same loop as it is created)
	for(tLuxEventTimerListIt it= mlstTimers.begin(); it != mlstTimers.end(); ++it)
	{
		cLuxEventTimer *pTimer = *it;
		// Saved legacy timers have no sidecar interval until their first update.
		mmapTimerIntervals.emplace(pTimer, pTimer->mfCount);
		if(msetPausedTimers.count(pTimer)==0) pTimer->mfCount -= afTimeStep;
	}

	//////////////////////
	// See if any timers should be deleted / called
	// RunTimer may add timers and reallocate the vector.
	for (size_t i = 0; i < mlstTimers.size(); )
	{
		cLuxEventTimer *pTimer = mlstTimers[i];

		if(pTimer->mfCount <=0 && pTimer->mbDestroyMe==false && msetPausedTimers.count(pTimer)==0)
		{
			mpCurrentTimer = pTimer;
			RunTimer(pTimer->msFunction, pTimer->msName);
			mpCurrentTimer = NULL;
			// AddTimer inserts in front, so the timer may have moved. It is gone
			// when its function reset the map.
			i = std::find(mlstTimers.begin(), mlstTimers.end(), pTimer) - mlstTimers.begin();
			if(i == mlstTimers.size()) break;
			if(pTimer->mfCount > 0 && !pTimer->mbDestroyMe)
			{
				++i;
				continue;
			}
			mlstTimers.erase(mlstTimers.begin() + i);
			msetPausedTimers.erase(pTimer);
			mmapTimerIntervals.erase(pTimer);
			delete pTimer;
			
		}
		else
		{
			++i;
		}
	}
	
	for(tLuxEventTimerListIt it= mlstTimers.begin(); it != mlstTimers.end(); )
	{
		cLuxEventTimer *pTimer = *it;
		if(pTimer->mbDestroyMe)
		{
			it = mlstTimers.erase(it);
			msetPausedTimers.erase(pTimer);
			mmapTimerIntervals.erase(pTimer);
			delete pTimer;
			
		}
		else
		{
			++it;
		}
	}

	mbUpdatingTimers = false;
}

//-----------------------------------------------------------------------

void cLuxMap::UpdateDissolveEntities(float afTimeStep)
{
	tLuxDissolveEntityListIt it = mlstDissolveEntities.begin();
	for(; it != mlstDissolveEntities.end(); )
	{
		cLuxDissolveEntity *pEntity = *it;

        pEntity->mfAlpha-= pEntity->mfFadeSpeed *afTimeStep;
		pEntity->mpEntity->SetCoverageAmount(pEntity->mfAlpha);
		if(pEntity->mfAlpha<=0)
		{
			it = mlstDissolveEntities.erase(it);
			delete pEntity;
		}
		else
		{
			++it;
		}
	}
}

//-----------------------------------------------------------------------

void cLuxMap::UpdateLampLightConnections(float afTimeStep)
{
	tLuxLampLightConnectionListIt it = mlstLampLightConnections.begin();
	for(; it != mlstLampLightConnections.end(); ++it)
	{
		cLuxLampLightConnection* pConnection = *it;
		
		pConnection->Update(afTimeStep);
	}
}

//-----------------------------------------------------------------------

void cLuxMap::UpdateCheckCommentaryIconActive(float afTimeStep)
{
	if(mbCommentaryIconsActive == Interface<cLuxBase>::Get()->mpMapHandler->GetShowCommentary()) return;

	mbCommentaryIconsActive = Interface<cLuxBase>::Get()->mpMapHandler->GetShowCommentary();

	//////////////////////////////
	//Go through all entities and set commentary icons with proper active value
	for (size_t i = 0; i < mlstEntities.size(); ++i)
	{
		iLuxEntity *pEntity = mlstEntities[i];

		if(pEntity->GetEntityType() == eLuxEntityType_CommentaryIcon)
		{
			pEntity->SetActive(mbCommentaryIconsActive);
		}
	}
}

//-----------------------------------------------------------------------




void cLuxMap::SetTimerPaused(const tString& asName, bool abPaused)
{
	for(cLuxEventTimer* timer : mlstTimers)
		if(timer->msName == asName) {
			if(abPaused) msetPausedTimers.insert(timer);
			else msetPausedTimers.erase(timer);
		}
}

void cLuxMap::RestartCurrentTimer(float afNewTime)
{
 if(!mpCurrentTimer) return;
 if(afNewTime < 0)
 {
  auto it = mmapTimerIntervals.find(mpCurrentTimer);
  if(it == mmapTimerIntervals.end()) return;
  afNewTime = it->second;
 }
 mpCurrentTimer->mfCount = afNewTime;
}
