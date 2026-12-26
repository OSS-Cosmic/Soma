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

#include "impl/SqScript.h"
#include "system/LowLevelSystem.h"
#include "system/String.h"
#include "system/Platform.h"
#include "math/Math.h"
#include <stdio.h>
#include "impl/scripthelper.h"
#include "impl/scriptbuilder.h"
#include "resources/BinaryBuffer.h"
#include "resources/Resources.h"
#include "resources/TextPatch.h"

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC DATA
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	#define kEncryptKey 0x4516FFDD

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cSqScript::cSqScript(const tString& asName,asIScriptEngine *apScriptEngine,
							cScriptOutput *apScriptOutput, int alHandle)
		: iScript(asName, _W(""))
	{
		mpScriptEngine = apScriptEngine;
		mpScriptOutput = apScriptOutput;
		mlHandle = alHandle;

		mpContext = mpScriptEngine->CreateContext();
		mpModule = NULL;
		mpObject = NULL;

		//Create a unique module name
		msModuleName = "Module_"+cString::ToString(cMath::RandRectl(0,1000000))+
						"_"+cString::ToString(mlHandle);

	}

	cSqScript::~cSqScript()
	{
		if(mpObject) mpObject->Release();
		mpContext->Release();
		mpScriptEngine->DiscardModule(msModuleName.c_str());
	}

	//-----------------------------------------------------------------------

	static tScriptIncludeResolver gpIncludeResolver = NULL;

	void cSqScript::SetIncludeResolver(tScriptIncludeResolver apResolver)
	{
		gpIncludeResolver = apResolver;
	}

	static bool ReadWholeFile(const tWString& asPath, tString& asData)
	{
		FILE *pFile = cPlatform::OpenFile(asPath, _W("rb"));
		if(pFile==NULL) return false;

		fseek(pFile,0,SEEK_END);
		long lSize = ftell(pFile);
		rewind(pFile);
		asData.resize(lSize > 0 ? (size_t)lSize : 0);
		bool bRet = fread(&asData[0], 1, asData.size(), pFile) == asData.size();
		fclose(pFile);
		return bRet;
	}

	// The "x.hps_patch" a packaged mod installs beside "x.hps", or "" when there
	// is none or patching is off (the editors).
	static tWString GetScriptPatchPath(const tWString& asScriptPath)
	{
		if(cResources::GetDeltasEnabled()==false) return _W("");
		tWString sPatchPath = cString::SetFileExtW(asScriptPath, _W("hps_patch"));
		return cPlatform::FileExists(sPatchPath) ? sPatchPath : tWString();
	}

	static void PatchScript(const tWString& asScriptPath, const tWString& asPatchPath, tString& asScript)
	{
		tString sScriptPath = cString::To8Char(asScriptPath);
		tString sPatch, sError;
		if(ReadWholeFile(asPatchPath, sPatch)==false)
		{
			HPL_Error("System", false, "Could not read the patch for script '%s'!", sScriptPath.c_str());
			return;
		}

		switch(ApplyTextPatch(sPatch, asScript, sError))
		{
		case eTextPatchResult_Applied:
			HPL_Info("System", "Applied script patch to '%s'", sScriptPath.c_str());
			break;
		case eTextPatchResult_AlreadyApplied:
			break;
		case eTextPatchResult_OtherBase:
			HPL_Warning("System", false, "Script '%s' is not the version its patch was made from; using the script as it is", sScriptPath.c_str());
			break;
		case eTextPatchResult_Error:
			HPL_Error("System", false, "Could not patch script '%s' (%s); using it unpatched", sScriptPath.c_str(), sError.c_str());
			break;
		}
	}

	//-----------------------------------------------------------------------

	static int IncludeCallback(const char *include, const char *from, CScriptBuilder *builder, void *)
	{
		tString sPath;
		if(gpIncludeResolver) sPath = gpIncludeResolver(include, from);
		if(sPath.empty())
		{
			// Relative to the including file.
			sPath = cString::GetFilePath(from);
			if(sPath.empty()==false) sPath = cString::AddSlashAtEnd(sPath);
			sPath += include;
		}

		int lRet;
		tString sScript;
		tWString sScriptPath = cString::To16Char(sPath);
		tWString sPatchPath = GetScriptPatchPath(sScriptPath);
		if(sPatchPath.empty()==false && ReadWholeFile(sScriptPath, sScript))
		{
			PatchScript(sScriptPath, sPatchPath, sScript);
			lRet = builder->AddSectionFromMemory(sScript.c_str(), sPath.c_str());
		}
		else
		{
			lRet = builder->AddSectionFromFile(sPath.c_str());
		}
		if(lRet < 0)
		{
			HPL_Error("System", false, "Couldn't include script '%s' (from '%s')", include, from);
			return -1;
		}
		return 0;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cSqScript::CreateFromFile(const tWString& asFileName, tString *apCompileMessages)
	{
		SetFullPath(asFileName);

		tWString sExt = cString::ToLowerCaseW(cString::GetFileExtW(asFileName));

		/////////////////////////////////////////
		// Load file
		int lLength = 0;
		char *pCharBuffer = NULL;
		
		/////////////////////////////////////
		// Normal load
		if(sExt == _W("hps"))
		{
			pCharBuffer = LoadCharBuffer(asFileName,lLength);
			if(pCharBuffer==NULL){
				HPL_Error("System", false, "Couldn't load script '%s'!",asFileName.c_str());
				return false;
			}
		}
		/////////////////////////////////////
		// Compressed load
		else if(cResources::GetCreateAndLoadCompressedMaps())
		{
			cBinaryBuffer compBuffer;
			if(compBuffer.Load(asFileName)==false)
			{
				//Log("Could not load compressed map!\n");
				return false;
			}

			int lKey = kEncryptKey;
			compBuffer.XorTransform((char*)&lKey, sizeof(lKey));

			cBinaryBuffer textBuff;
			if(textBuff.DecompressAndAddFromBuffer(&compBuffer, false)==false)
			{
				//Log("Could not decompress map!\n");
				return false;
			}

			textBuff.SetPos(0);
			lLength = (int)textBuff.GetSize();
			pCharBuffer = hplNewArray(char,lLength);
			textBuff.GetCharArray(pCharBuffer, lLength);
		}

		/////////////////////////////////////////
		// Save compressed
		if(sExt == _W("hps") && cResources::GetCreateAndLoadCompressedMaps())
		{
			tWString sCompFile = cString::SetFileExtW(asFileName,_W("chps"));

			//Only recreate if file does not exist or if out of date.
			if(	cPlatform::FileExists(sCompFile)==false || 
				cPlatform::FileModifiedDate(sCompFile) < cPlatform::FileModifiedDate(asFileName))
			{
				cBinaryBuffer textBuff;
				textBuff.AddCharArray(pCharBuffer, lLength);

				cBinaryBuffer compBuff;
				compBuff.CompressAndAdd(textBuff.GetDataPointer(), textBuff.GetSize());

				int lKey = kEncryptKey;
				compBuff.XorTransform((char*)&lKey, sizeof(lKey));

				compBuff.Save(sCompFile);
			}
		}
		
		/////////////////////////////////////////
		// Create module
		// CScriptBuilder adds support for '#include "file.hps"' (relative to this script's
		// folder), used by version 1.5 mods. Scripts without directives are unchanged.
		CScriptBuilder builder;
		builder.SetIncludeCallback(IncludeCallback, NULL);
		if(builder.StartNewModule(mpScriptEngine, msModuleName.c_str()) < 0)
		{
			HPL_Error("System", false, "Couldn't start script module '%s'!", msModuleName.c_str());
			hplDeleteArray(pCharBuffer);
			return false;
		}
		mpModule = mpScriptEngine->GetModule(msModuleName.c_str());

		tString sSectionName = cString::To8Char(asFileName);
		tString sScriptData(pCharBuffer, lLength);
		if(sExt == _W("hps"))
		{
			tWString sPatchPath = GetScriptPatchPath(asFileName);
			if(sPatchPath.empty()==false) PatchScript(asFileName, sPatchPath, sScriptData);
		}
		if(builder.AddSectionFromMemory(sScriptData.c_str(), sSectionName.c_str()) < 0)
		{
			HPL_Error("System", false, "Couldn't add script '%s'!", sSectionName.c_str());
			if(apCompileMessages) *apCompileMessages = mpScriptOutput->GetMessage();
			mpScriptOutput->Display();
			mpScriptOutput->Clear();
			hplDeleteArray(pCharBuffer);
			return false;
		}

		int lBuildOutput = builder.BuildModule();
		if(apCompileMessages) *apCompileMessages = mpScriptOutput->GetMessage();

		if(lBuildOutput<0)
		{
			HPL_Error("System", false, "Couldn't build script '%s'!",cString::To8Char(asFileName).c_str());
			HPL_Info("System", "------- SCRIPT OUTPUT BEGIN --------------------------");
			mpScriptOutput->Display();
			mpScriptOutput->Clear();
			HPL_Info("System", "------- SCRIPT OUTPUT END ----------------------------");
			
			hplDeleteArray(pCharBuffer);
			return false;
		}
		mpScriptOutput->Clear();

		hplDeleteArray(pCharBuffer);
		return true;
	}

	//-----------------------------------------------------------------------

	int cSqScript::GetFuncHandle(const tString& asFunc)
	{
		// Handles are engine function ids (AngelScript 2.28 dropped id-based module lookups)
		asIScriptFunction *pFunc = mpModule->GetFunctionByName(asFunc.c_str());
		return pFunc ? pFunc->GetId() : -1;
	}

	//-----------------------------------------------------------------------

	void cSqScript::AddArg(const tString& asArg)
	{

	}

	//-----------------------------------------------------------------------

	bool cSqScript::Run(const tString& asFuncLine)
	{
		if(mpObject)
		{
			// "Name(args)": a method of the script object takes precedence.
			size_t lParen = asFuncLine.find('(');
			tString sName = asFuncLine.substr(0, lParen == tString::npos ? asFuncLine.size() : lParen);
			size_t lB = sName.find_first_not_of(" \t\r\n"), lE = sName.find_last_not_of(" \t\r\n");
			sName = lB == tString::npos ? tString() : sName.substr(lB, lE - lB + 1);
			if(mpObject->GetObjectType()->GetMethodByName(sName.c_str()))
			{
				tString sLine = msObjectVar + "." + asFuncLine;
				ExecuteStringLogged(sLine, asFuncLine);
				return true;
			}
		}
		ExecuteStringLogged(asFuncLine, asFuncLine);

		return true;
	}

	//-----------------------------------------------------------------------

	void cSqScript::ExecuteStringLogged(const tString& asCode, const tString& asLabel)
	{
		// Own the context so an exception (e.g. a null handle) is reported instead of
		// silently cutting the script short.
		asIScriptContext *pCtx = mpScriptEngine->CreateContext();
		int lRet = ExecuteString(mpScriptEngine, asCode.c_str(), mpModule, pCtx);
		if(lRet == asEXECUTION_EXCEPTION && pCtx)
		{
			asIScriptFunction *pExFunc = pCtx->GetExceptionFunction();
			const char *pSection = NULL;
			int lLine = pCtx->GetExceptionLineNumber(NULL, &pSection);
			const tString sExFunc = pExFunc ? pExFunc->GetDeclaration() : "?";
			HPL_Error("System", false, "Script exception in '%s' (%s): %s [at '%s' %s:%d]", asLabel.c_str(), msModuleName.c_str(),
				  pCtx->GetExceptionString() ? pCtx->GetExceptionString() : "",
				  sExFunc.c_str(), pSection ? pSection : "?", lLine);
		}
		else if(lRet < 0)
			HPL_Warning("System", false, "Script line '%s' (%s) could not be run (%d): no such function, or it does not compile",
				  asLabel.c_str(), msModuleName.c_str(), lRet);
		if(pCtx) pCtx->Release();
	}

	//-----------------------------------------------------------------------

	bool cSqScript::Run(int alHandle)
	{
		asIScriptFunction *pFunc = alHandle >= 0 ? mpScriptEngine->GetFunctionById(alHandle) : NULL;
		if(pFunc==NULL) return false;
		if(mpContext->Prepare(pFunc) < 0) return false;

		/* Set all the args here */

		mpContext->Execute();

		return true;
	}

	//-----------------------------------------------------------------------

	bool cSqScript::RunFuncString(const tString& asFuncName, const tString& asArg0)
	{
		if(PrepareSingleArgFunc(asFuncName, mpScriptEngine->GetTypeIdByDecl("tString"))==false)
			return false;

		// The script string type is std::string (`tString`); SetArgObject copies it.
		std::string sArg = asArg0;
		mpContext->SetArgObject(0, &sArg);
		return ExecutePrepared(asFuncName);
	}

	//-----------------------------------------------------------------------

	bool cSqScript::RunFuncFloat(const tString& asFuncName, float afArg0)
	{
		if(PrepareSingleArgFunc(asFuncName, asTYPEID_FLOAT)==false)
			return false;

		mpContext->SetArgFloat(0, afArg0);
		return ExecutePrepared(asFuncName);
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	bool cSqScript::PrepareSingleArgFunc(const tString& asFuncName, int alArgTypeId)
	{
		if(mpModule==NULL || mpContext==NULL || alArgTypeId < 0) return false;

		// Nested call (a script is already running on this context): let the caller fall back
		if(mpContext->GetState() == asEXECUTION_ACTIVE) return false;

		if(mpObject)
		{
			asITypeInfo *pType = mpObject->GetObjectType();
			for(asUINT i=0; i<pType->GetMethodCount(); ++i)
			{
				asIScriptFunction *pMethod = pType->GetMethodByIndex(i);
				if(asFuncName != pMethod->GetName() || pMethod->GetParamCount() != 1) continue;
				{ int lId = 0; pMethod->GetParam(0, &lId); if(lId != alArgTypeId) continue; }
				if(mpContext->Prepare(pMethod) < 0) return false;
				mpContext->SetObject(mpObject);
				return true;
			}
		}

		asIScriptFunction *pFunc = mpModule->GetFunctionByName(asFuncName.c_str());
		if(pFunc==NULL) return false;
		if(pFunc->GetParamCount() != 1) return false;
		{ int lId = 0; pFunc->GetParam(0, &lId); if(lId != alArgTypeId) return false; }

		return mpContext->Prepare(pFunc) >= 0;
	}

	//-----------------------------------------------------------------------

	asIScriptObject* cSqScript::CreateExtraScriptObject(const tString& asClassName)
	{
		if(mpModule==NULL) return NULL;
		int lTypeId = mpModule->GetTypeIdByDecl(asClassName.c_str());
		if(lTypeId < 0) return NULL;
		asITypeInfo *pType = mpScriptEngine->GetTypeInfoById(lTypeId);
		if(pType==NULL || (pType->GetFlags() & asOBJ_SCRIPT_OBJECT)==0) return NULL;
		asIScriptObject *pObject = static_cast<asIScriptObject*>(mpScriptEngine->CreateScriptObject(pType));
		if(pObject==NULL)
			HPL_Error("System", false, "Couldn't create script object '%s' in '%s'", asClassName.c_str(), msModuleName.c_str());
		return pObject;
	}

	bool cSqScript::CreateScriptObject(const tString& asClassName)
	{
		if(mpModule==NULL) return false;
		int lTypeId = mpModule->GetTypeIdByDecl(asClassName.c_str());
		if(lTypeId < 0) return false;
		asITypeInfo *pType = mpScriptEngine->GetTypeInfoById(lTypeId);
		if(pType==NULL || (pType->GetFlags() & asOBJ_SCRIPT_OBJECT)==0) return false;

		if(mpObject){ mpObject->Release(); mpObject = NULL; }
		mpObject = static_cast<asIScriptObject*>(mpScriptEngine->CreateScriptObject(pType));
		if(mpObject==NULL)
		{
			HPL_Error("System", false, "Couldn't create script object '%s' in '%s'", asClassName.c_str(), msModuleName.c_str());
			return false;
		}

		// Global handle so string commands ("Func(args)") can reach the object's methods.
		msObjectVar = "hpl_gScriptObject";
		tString sDecl = asClassName + "@ " + msObjectVar + ";";
		int lIdx = mpModule->GetGlobalVarIndexByName(msObjectVar.c_str());
		if(lIdx < 0 && mpModule->CompileGlobalVar("hpl_object", sDecl.c_str(), 0) >= 0)
			lIdx = mpModule->GetGlobalVarIndexByName(msObjectVar.c_str());
		if(lIdx >= 0)
		{
			// Holds the previous object when the class is instantiated again.
			asIScriptObject **pVar = static_cast<asIScriptObject**>(mpModule->GetAddressOfGlobalVar(lIdx));
			asIScriptObject *pOld = *pVar;
			*pVar = mpObject;
			mpObject->AddRef();
			if(pOld) pOld->Release();
		}
		return true;
	}

	//-----------------------------------------------------------------------

	asIScriptFunction* cSqScript::PrepareMethod(const tString& asMethodDecl)
	{
		if(mpObject==NULL || mpContext==NULL) return NULL;
		if(mpContext->GetState() == asEXECUTION_ACTIVE) return NULL;
		asIScriptFunction *pMethod = mpObject->GetObjectType()->GetMethodByDecl(asMethodDecl.c_str());
		if(pMethod==NULL) return NULL;
		if(mpContext->Prepare(pMethod) < 0) return NULL;
		mpContext->SetObject(mpObject);
		return pMethod;
	}

	//-----------------------------------------------------------------------

	bool cSqScript::ExecutePrepared(const tString& asFuncName)
	{
		int lRet = mpContext->Execute();
		if(lRet == asEXECUTION_EXCEPTION)
		{
			asIScriptFunction *pExFunc = mpContext->GetExceptionFunction();
			const char *pSection = NULL;
			int lLine = mpContext->GetExceptionLineNumber(NULL, &pSection);
			HPL_Error("System", false, "Script exception in '%s' (%s): %s [at '%s' %s:%d]", asFuncName.c_str(), msModuleName.c_str(),
				  mpContext->GetExceptionString() ? mpContext->GetExceptionString() : "",
				  pExFunc ? pExFunc->GetDeclaration() : "?", pSection ? pSection : "?", lLine);
		}
		// The function was found and run, even if it threw, so callers must not run it again.
		return true;
	}

	//-----------------------------------------------------------------------

	char* cSqScript::LoadCharBuffer(const tWString& asFileName, int& alLength)
	{
		FILE *pFile = cPlatform::OpenFile(asFileName, _W("rb"));
		if(pFile==NULL){
			return NULL;
		}

		fseek(pFile,0,SEEK_END);
		int lLength = (int)ftell(pFile);
		rewind(pFile);
		
		alLength = lLength;

		char *pBuffer = hplNewArray(char,lLength);
		fread(pBuffer, lLength, 1, pFile);

		fclose(pFile);

		return pBuffer;
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// STATIC PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	//-----------------------------------------------------------------------

}
