#include <cstdlib>
#include "system/Trace.h"
#include "LuxScriptObject.h"
#include "LuxMap.h"
#include "LuxMapHandler.h"

#include "impl/SqScript.h"
#include <angelscript.h>

namespace {
std::map<tString, cLuxScriptObject*> gmapScriptObjects;
}

//-----------------------------------------------------------------------

// One script method call. Uses the script's own context, or a fresh one when
// that context is already running (script -> native -> same script).
struct cLuxScriptObject::cCall
{
	cCall(cLuxScriptObject *apOwner, asIScriptFunction *apFunc) : mpCtx(NULL), mbOwned(false), mbReady(false)
	{
		if(apOwner->mpScript==NULL || apOwner->mpObject==NULL || apFunc==NULL) return;
		asIScriptContext *pCtx = apOwner->mpScript->GetContext();
		if(pCtx==NULL) return;
		if(pCtx->GetState() == asEXECUTION_ACTIVE)
		{
			pCtx = pCtx->GetEngine()->CreateContext();
			if(pCtx==NULL) return;
			mbOwned = true;
		}
		mpCtx = pCtx;
		mpFunc = apFunc;
		msModule = apOwner->msFileName;
		if(mpCtx->Prepare(apFunc) < 0) return;
		mpCtx->SetObject(apOwner->mpObject);
		mbReady = true;
	}
	~cCall()
	{
		if(mbOwned && mpCtx) mpCtx->Release();
	}

	bool Execute()
	{
		if(!mbReady) return false;
		int lRet = mpCtx->Execute();
		if(lRet == asEXECUTION_EXCEPTION)
		{
			asIScriptFunction *pExFunc = mpCtx->GetExceptionFunction();
			const char *pSection = NULL;
			int lLine = mpCtx->GetExceptionLineNumber(NULL, &pSection);
			// GetDeclaration returns a shared buffer: copy each before formatting.
			const tString sFunc = mpFunc->GetDeclaration();
			const tString sExFunc = pExFunc ? pExFunc->GetDeclaration() : "?";
			HPL_Error("Game", false, "Script exception in '%s' (%s): %s [at '%s' %s:%d]", sFunc.c_str(), msModule.c_str(),
				  mpCtx->GetExceptionString() ? mpCtx->GetExceptionString() : "",
				  sExFunc.c_str(), pSection ? pSection : "?", lLine);
			return false;
		}
		return lRet == asEXECUTION_FINISHED;
	}

	asIScriptContext *mpCtx;
	asIScriptFunction *mpFunc;
	tString msModule;
	bool mbOwned;
	bool mbReady;
};

//-----------------------------------------------------------------------

cLuxScriptObject::cLuxScriptObject() : mpScript(NULL), mpObject(NULL)
{
}

cLuxScriptObject::~cLuxScriptObject()
{
	Unload();
}

//-----------------------------------------------------------------------

bool cLuxScriptObject::Load(const tString& asObjName, const tString& asFile, const tString& asClass,
							const tString& asBaseType, void *apNative, bool abSharedModule)
{
	Unload();

	msObjName = asObjName;
	msClassName = asClass;
	msFileName = asFile;

	// SOMA's state tables name "main/MoveState_Normal.hps" while the file sits in
	// player/; resources resolve by file name, so drop the directory.
	tString sFile = cString::GetFileName(asFile);

	tString sMessages;
	mpScriptHandle = Interface<cEngine>::Get()->GetResources()->GetScriptManager()->CreateScript(sFile, &sMessages);
	mpScript = dynamic_cast<cSqScript*>(mpScriptHandle.Get());
	if(mpScript==NULL)
	{
		HPL_Error("Game", false, "Could not load script '%s' for class '%s'\n%s", asFile.c_str(), asClass.c_str(), sMessages.c_str());
		mpScriptHandle = {};
		return false;
	}
	if(abSharedModule)
	{
		// One compiled module per file, one instance per host (entities).
		mpObject = mpScript->CreateExtraScriptObject(asClass);
	}
	else if(mpScript->CreateScriptObject(asClass))
	{
		mpObject = mpScript->GetScriptObject();
		mpObject->AddRef();
	}
	if(mpObject==NULL)
	{
		HPL_Error("Game", false, "Could not create script class '%s' in '%s'", asClass.c_str(), asFile.c_str());
		mpScript = NULL;
		mpScriptHandle = {};
		return false;
	}

	if(msObjName != "") gmapScriptObjects[msObjName] = this;

	CallObject(("void SetupBaseInterface(" + asBaseType + "@)").c_str(), apNative);
	CallVoid("void Init()");
	return true;
}

//-----------------------------------------------------------------------

void cLuxScriptObject::Unload()
{
	if(msObjName != "")
	{
		std::map<tString, cLuxScriptObject*>::iterator it = gmapScriptObjects.find(msObjName);
		if(it != gmapScriptObjects.end() && it->second == this) gmapScriptObjects.erase(it);
	}
	m_mapMethods.clear();
	if(mpObject){ mpObject->Release(); mpObject = NULL; }
	mpScript = NULL;
	mpScriptHandle = {};
}

//-----------------------------------------------------------------------

bool cLuxScriptObject::Recreate(const tString& asBaseType, void *apNative)
{
	// Load() lets go of the script first: this reference keeps it loaded.
	const SharedResourceHandle<iScript> pKeepScript = mpScriptHandle;
	const tString sObjName = msObjName, sFile = msFileName, sClass = msClassName;
	return Load(sObjName, sFile, sClass, asBaseType, apNative);
}

//-----------------------------------------------------------------------

asIScriptFunction* cLuxScriptObject::GetMethod(const char *asDecl)
{
	if(mpObject==NULL) return NULL;
	std::map<tString, asIScriptFunction*>::iterator it = m_mapMethods.find(asDecl);
	if(it != m_mapMethods.end()) return it->second;
	asIScriptFunction *pFunc = mpObject->GetObjectType()->GetMethodByDecl(asDecl);
	m_mapMethods[asDecl] = pFunc;
	return pFunc;
}

bool cLuxScriptObject::HasMethod(const char *asDecl)
{
	return GetMethod(asDecl) != NULL;
}

//-----------------------------------------------------------------------

bool cLuxScriptObject::CallVoid(const char *asDecl)
{
	asIScriptFunction *pFunc = GetMethod(asDecl);
	if(pFunc==NULL) return false;
	cCall call(this, pFunc);
	call.Execute();
	return true;
}

bool cLuxScriptObject::CallFloat(const char *asDecl, float afX)
{
	asIScriptFunction *pFunc = GetMethod(asDecl);
	if(pFunc==NULL) return false;
	cCall call(this, pFunc);
	if(call.mbReady) call.mpCtx->SetArgFloat(0, afX);
	call.Execute();
	return true;
}

bool cLuxScriptObject::CallInt(const char *asDecl, int alX)
{
	asIScriptFunction *pFunc = GetMethod(asDecl);
	if(pFunc==NULL) return false;
	cCall call(this, pFunc);
	if(call.mbReady) call.mpCtx->SetArgDWord(0, (asDWORD)alX);
	call.Execute();
	return true;
}

bool cLuxScriptObject::CallIntBool(const char *asDecl, int alX, bool abX)
{
	asIScriptFunction *pFunc = GetMethod(asDecl);
	if(pFunc==NULL) return false;
	cCall call(this, pFunc);
	if(call.mbReady)
	{
		call.mpCtx->SetArgDWord(0, (asDWORD)alX);
		call.mpCtx->SetArgByte(1, abX ? 1 : 0);
	}
	call.Execute();
	return true;
}

bool cLuxScriptObject::CallString(const char *asDecl, const tString& asX)
{
	asIScriptFunction *pFunc = GetMethod(asDecl);
	if(pFunc==NULL) return false;
	cCall call(this, pFunc);
	if(call.mbReady) call.mpCtx->SetArgObject(0, const_cast<tString*>(&asX));
	call.Execute();
	return true;
}

bool cLuxScriptObject::CallObject(const char *asDecl, void *apObject)
{
	asIScriptFunction *pFunc = GetMethod(asDecl);
	if(pFunc==NULL) return false;
	cCall call(this, pFunc);
	if(call.mbReady) call.mpCtx->SetArgObject(0, apObject);
	call.Execute();
	return true;
}

bool cLuxScriptObject::CallIntString(const char *asDecl, int alX, const tString& asX)
{
	asIScriptFunction *pFunc = GetMethod(asDecl);
	if(pFunc==NULL) return false;
	cCall call(this, pFunc);
	if(call.mbReady)
	{
		call.mpCtx->SetArgDWord(0, (asDWORD)alX);
		call.mpCtx->SetArgObject(1, const_cast<tString*>(&asX));
	}
	call.Execute();
	return true;
}

bool cLuxScriptObject::CallFloatIntString(const char *asDecl, float afX, int alX, const tString& asX)
{
	asIScriptFunction *pFunc = GetMethod(asDecl);
	if(pFunc==NULL) return false;
	cCall call(this, pFunc);
	if(call.mbReady)
	{
		call.mpCtx->SetArgFloat(0, afX);
		call.mpCtx->SetArgDWord(1, (asDWORD)alX);
		call.mpCtx->SetArgObject(2, const_cast<tString*>(&asX));
	}
	call.Execute();
	return true;
}

bool cLuxScriptObject::CallIntVector3(const char *asDecl, int alX, const cVector3f& avX)
{
	asIScriptFunction *pFunc = GetMethod(asDecl);
	if(pFunc==NULL) return false;
	cCall call(this, pFunc);
	if(call.mbReady)
	{
		call.mpCtx->SetArgDWord(0, (asDWORD)alX);
		call.mpCtx->SetArgObject(1, const_cast<cVector3f*>(&avX));
	}
	call.Execute();
	return true;
}

bool cLuxScriptObject::CallVector3FloatBool(const char *asDecl, const cVector3f& avX, float afX, bool abX)
{
	asIScriptFunction *pFunc = GetMethod(asDecl);
	if(pFunc==NULL) return false;
	cCall call(this, pFunc);
	if(call.mbReady)
	{
		call.mpCtx->SetArgObject(0, const_cast<cVector3f*>(&avX));
		call.mpCtx->SetArgFloat(1, afX);
		call.mpCtx->SetArgByte(2, abX ? 1 : 0);
	}
	call.Execute();
	return true;
}

//-----------------------------------------------------------------------

bool cLuxScriptObject::CallBoolIntBool(const char *asDecl, int alX, bool abX, bool abDefault)
{
	asIScriptFunction *pFunc = GetMethod(asDecl);
	if(pFunc==NULL) return abDefault;
	cCall call(this, pFunc);
	if(call.mbReady==false) return abDefault;
	call.mpCtx->SetArgDWord(0, (asDWORD)alX);
	call.mpCtx->SetArgByte(1, abX ? 1 : 0);
	if(call.Execute()==false) return abDefault;
	return call.mpCtx->GetReturnByte() != 0;
}

bool cLuxScriptObject::CallBoolIntVector3(const char *asDecl, int alX, const cVector3f& avX, bool abDefault)
{
	asIScriptFunction *pFunc = GetMethod(asDecl);
	if(pFunc==NULL) return abDefault;
	cCall call(this, pFunc);
	if(call.mbReady==false) return abDefault;
	call.mpCtx->SetArgDWord(0, (asDWORD)alX);
	call.mpCtx->SetArgObject(1, const_cast<cVector3f*>(&avX));
	if(call.Execute()==false) return abDefault;
	return call.mpCtx->GetReturnByte() != 0;
}

bool cLuxScriptObject::CallArgs(const char *asDecl, const cArg *apArgs, int alNum,
								bool *apRetBool, int *apRetInt, float *apRetFloat)
{
	asIScriptFunction *pFunc = GetMethod(asDecl);
	if(pFunc==NULL) return false;
	cCall call(this, pFunc);
	if(call.mbReady==false) return false;
	for(int i=0; i<alNum; ++i)
	{
		const cArg &a = apArgs[i];
		switch(a.mKind)
		{
		case cArg::Int:		call.mpCtx->SetArgDWord(i, (asDWORD)a.l); break;
		case cArg::Float:	call.mpCtx->SetArgFloat(i, a.f); break;
		case cArg::Bool:	call.mpCtx->SetArgByte(i, a.b ? 1 : 0); break;
		case cArg::Object:	call.mpCtx->SetArgObject(i, a.p); break;
		case cArg::QWord:	call.mpCtx->SetArgQWord(i, (asQWORD)a.q); break;
		}
	}
	if(call.Execute()==false) return false;
	if(apRetBool)	*apRetBool = call.mpCtx->GetReturnByte() != 0;
	if(apRetInt)	*apRetInt = (int)call.mpCtx->GetReturnDWord();
	if(apRetFloat)	*apRetFloat = call.mpCtx->GetReturnFloat();
	return true;
}

void cLuxScriptObject::CallTimer(const tString& asFunc, const tString& asTimer, uint64_t alId)
{
	const tString sById = "void " + asFunc + "(uint64)";
	const tString sByName = "void " + asFunc + "(const tString&in)";
	if(HasMethod(sById.c_str()))
	{
		cArg vArg[1] = { cArg::Q(alId) };
		CallArgs(sById.c_str(), vArg, 1);
	}
	else if(HasMethod(sByName.c_str()))
	{
		cArg vArg[1] = { cArg::O(&asTimer) };
		CallArgs(sByName.c_str(), vArg, 1);
	}
	else if(mpObject && msetMissingTimerFuncs.insert(asFunc).second)
		HPL_Error("Game", false, "Script class '%s' has no callback '%s' for timer '%s'", msClassName.c_str(), sById.c_str(), asTimer.c_str());
}

float cLuxScriptObject::CallFloatGuiFont(const char *asDecl, void *apSet, void *apFont, float afX, float afDefault)
{
	asIScriptFunction *pFunc = GetMethod(asDecl);
	if(pFunc==NULL) return afDefault;
	cCall call(this, pFunc);
	if(call.mbReady==false) return afDefault;
	call.mpCtx->SetArgObject(0, apSet);
	call.mpCtx->SetArgObject(1, apFont);
	call.mpCtx->SetArgFloat(2, afX);
	if(call.Execute()==false) return afDefault;
	return call.mpCtx->GetReturnFloat();
}

//-----------------------------------------------------------------------

cLuxScriptObject* cLuxScriptObject::Find(const tString& asObjName)
{
	std::map<tString, cLuxScriptObject*>::iterator it = gmapScriptObjects.find(asObjName);
	return it != gmapScriptObjects.end() ? it->second : NULL;
}

bool cLuxScriptObject::RunGlobalFunc(const tString& asObjName, const tString& asClassName, const tString& asFunc)
{
	// Retail runs the function on every object a name with '*' matches.
	if(asObjName.find('*') != tString::npos)
	{
		// Names, not pointers: a call may destroy other objects.
		std::vector<tString> vNames;
		for(const auto &entry : gmapScriptObjects)
			if(cString::MatchWildcard(entry.first.c_str(), asObjName.c_str())) vNames.push_back(entry.first);

		const tString sFuncDecl = "void " + asFunc + "()";
		bool bAny = false;
		for(const tString &sName : vNames)
		{
			cLuxScriptObject *pMatch = Find(sName);
			if(pMatch && pMatch->HasMethod(sFuncDecl.c_str()) && RunGlobalFunc(sName, asClassName, asFunc)) bAny = true;
		}
		return bAny;
	}

	cLuxScriptObject *pObj = Find(asObjName);
	if(pObj==NULL)
	{
		// HPL3 map scripts are script objects named after the map.
		cLuxMap *pMap = Interface<cLuxBase>::Get()->mpMapHandler ? Interface<cLuxBase>::Get()->mpMapHandler->GetCurrentMap() : NULL;
		if(pMap && pMap->GetName()==asObjName && pMap->RunScriptMethodVoidNested("void " + asFunc + "()"))
			return true;

		HPL_Warning("Game", false, "cScript_RunGlobalFunc: no script object '%s' (func '%s')", asObjName.c_str(), asFunc.c_str());
		return false;
	}
	// Retail cScript::RunGlobalFunc (0xd97a30) also accepts a base class name,
	// so e.g. cScrPropTerminal_Phone answers Terminal_ calls (cScrPropTerminal).
	if(asClassName != "" && asClassName != pObj->msClassName)
	{
		bool bBase = false;
		if(pObj->mpObject)
			for(asITypeInfo* pType = pObj->mpObject->GetObjectType(); pType && !bBase; pType = pType->GetBaseType())
				bBase = asClassName == pType->GetName();
		if(!bBase) return false;
	}

	tString sDecl = "void " + asFunc + "()";
	if(pObj->CallVoid(sDecl.c_str())==false)
	{
		HPL_Warning("Game", false, "cScript_RunGlobalFunc: '%s' has no '%s'", asObjName.c_str(), sDecl.c_str());
		return false;
	}
	return true;
}
