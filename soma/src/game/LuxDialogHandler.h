// SOMA dialog system (retail cLuxDialogHandler / cLuxDialogInstance,
// Soma.bin.x86_64 0xaa8830..0xab4460). A dialog is a list of branches; each
// branch is a list of voice subjects and pauses, played through
// cLuxVoiceHandler one at a time. Branch events can switch branches when a
// subject ends or a line changes. Everything is driven by polling in Update.

#ifndef LUX_DIALOG_HANDLER_H
#define LUX_DIALOG_HANDLER_H

namespace hpl { class IReflection; }

#include "LuxBase.h"

#include <map>
#include <memory>
#include <vector>

class CScriptArray;
class cLuxStateArchive;
class cLuxVoiceSceneInstance;
class cLuxDialogHandler;

enum eLuxDialogBranchEventType
{
	eLuxDialogBranchEvent_OutOfRange = 0,
	eLuxDialogBranchEvent_PlayerNotLooking = 1,
	eLuxDialogBranchEvent_SetVar = 2,
	eLuxDialogBranchEvent_IncVar = 3,
	eLuxDialogBranchEvent_VarEquals = 4,
	eLuxDialogBranchEvent_VarLesser = 5,
	eLuxDialogBranchEvent_VarGreater = 6,
	eLuxDialogBranchEvent_Callback = 7,
};

struct cLuxDialogBranchEvent
{
	int mlType=0;
	float mfValue=0;
	tString msVar, msNewBranch;
	bool mbAtEndOfSubject=false;
	void SerializeState(cLuxStateArchive &ar);
};

struct cLuxDialogVarRule { int mlType=0; tString msVar; int mlValue=0; void SerializeState(cLuxStateArchive &ar); };

struct cLuxDialogResponseOption
{
	tString msEntry, msBranch, msCallback;
	int mlOptionId=0;
	std::vector<cLuxDialogVarRule> mvConditions; // 0 equal, 1 lesser, 2 greater
	std::vector<cLuxDialogVarRule> mvEvents;     // 0 set, 1 inc
	void SerializeState(cLuxStateArchive &ar);
};

struct cLuxDialogSubject
{
	tString msSubject; // "" = pause
	tString msCallback;
	float mfPauseTime=0, mfResponseTimeLimit=0;
	std::vector<cLuxDialogBranchEvent> mvEvents;
	std::vector<cLuxDialogResponseOption> mvOptions;
	void SerializeState(cLuxStateArchive &ar);
};

struct cLuxDialogBranch
{
	tString msName, msNextBranch;
	std::vector<std::unique_ptr<cLuxDialogSubject>> mvSubjects;
	void SerializeState(cLuxStateArchive &ar);
};

struct cLuxDialogCharacter
{
	tString msName;
	float mfNotLookingTime=0;
	void SerializeState(cLuxStateArchive &ar);
};

//----------------------------------------------

class cLuxDialogInstance
{
	friend class cLuxDialogHandler;
public:
	cLuxDialogInstance(const tString& asName, cLuxDialogHandler *apHandler);
	~cLuxDialogInstance();

	void Update(float afTimeStep);
	void EndDialog();
	void SerializeState(cLuxStateArchive &ar);
	void ReturnResponseSelectChoice(int alChoice);

private:
	cLuxDialogBranch* AddBranch(const tString& asName, const tString& asNext);
	void AddCharacter(const tString& asName);
	int FindBranch(const tString& asName);
	cLuxDialogBranch* CurrentBranch();
	cLuxDialogSubject* CurrentSubject();
	void StopScene();
	void StartCurrent();
	bool PlayCurrentSubject();
	void RunCurrentSubjectCallback(bool abStart);
	void SwitchToBranch(const tString& asName);
	bool CheckEvents(bool abEnd);
	bool CheckBranchEvent(cLuxDialogBranchEvent& aEvent);
	bool CheckResponseSelection();
	bool CheckOptionConditions(cLuxDialogResponseOption& aOption);
	void RunOptionEvents(cLuxDialogResponseOption& aOption);
	void UpdatePlayerLooking(float afStep);

	tString msName;
	cLuxDialogHandler *mpHandler;
	std::vector<cLuxDialogCharacter> mvCharacters;
	std::vector<std::unique_ptr<cLuxDialogBranch>> mvBranches;
	std::vector<int> mvVisibleResponses;
	bool mbActive=false, mbWaitingForResponse=false, mbInPause=false;
	int mlCurrentBranch=-1, mlCurrentSubject=0, mlLastLineIdx=0;
	float mfPauseTimer=0, mfLookCheckTimer=0;
	cLuxVoiceSceneInstance *mpSceneInstance=NULL;
};

//----------------------------------------------

class cLuxDialogHandler : public iLuxUpdateable
{
	friend class cLuxDialogInstance;
public:
  static void Reflect(hpl::IReflection& context);
	cLuxDialogHandler();
	~cLuxDialogHandler();

	void Update(float afTimeStep);
	void Reset();
	void OnMapLeave(cLuxMap *apMap);
	void SerializeState(cLuxStateArchive &ar);

	// Script API
	void Begin(const tString& asName);
	void End(const tString& asStartBranch);
	void SetCallbackFunc(const tString& asFunc){} // unused in retail
	void GetCharactersInSubject(const tString& asSubject, CScriptArray *apOut);
	void AddBranch(const tString& asName, const tString& asNextBranch);
	void AddBranchSubject(const tString& asSubject, const tString& asCallback);
	void AddBranchPause(float afTime, const tString& asCallback);
	void AddBranchEvent(int alType, float afVar, const tString& asVar, const tString& asNewBranch, bool abOnlyCheckEndOfSubject);
	void SetResponseTimeLimit(float afTime);
	void AddResponseOption(const tString& asEntry, const tString& asBranch, int alId, const tString& asCallback);
	void AddResponseCondition(int alCondition, const tString& asVarName, int alValue);
	void AddResponseEvent(int alEvent, const tString& asVarName, int alValue);
	bool CharacterIsActive(const tString& asName);
	void Stop(const tString& asName);
	void StopAll();
	tString GetCharacterScene(const tString& asCharacterName);
	void ReturnResponseSelectChoice(int alSelectedOption);
	void SetVar(const tString& asName, int alX){ m_mapVars[asName] = alX; }
	void IncVar(const tString& asName, int alX){ m_mapVars[asName] += alX; }
	int GetVar(const tString& asName);

private:
	void AddActiveCharacter(const tString& asName);
	void RemoveActiveCharacter(const tString& asName);

	std::vector<tString> mvActiveCharacters;
	std::vector<std::unique_ptr<cLuxDialogInstance>> mvInstances;
	std::map<tString, int> m_mapVars;
	cLuxDialogInstance *mpBuildInstance=NULL;
	cLuxDialogBranch *mpBuildBranch=NULL;
	cLuxDialogSubject *mpBuildSubject=NULL;
};

#endif // LUX_DIALOG_HANDLER_H
