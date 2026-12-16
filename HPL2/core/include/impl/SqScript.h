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

#ifndef HPL_SQ_SCRIPT_H
#define HPL_SQ_SCRIPT_H

#include "system/Script.h"
#include "impl/LowLevelSystemSDL.h"
#include <angelscript.h>


namespace hpl {

	/**
	 * Resolves an '#include' directive to a file path. asFrom is the including
	 * section's name (its file path). Return "" when the include is unknown.
	 */
	typedef tString (*tScriptIncludeResolver)(const tString& asInclude, const tString& asFrom);

	class cSqScript : public iScript
	{
	public:
		/** Sets how '#include' is resolved for every script (default: relative to the including file). */
		static void SetIncludeResolver(tScriptIncludeResolver apResolver);

		cSqScript(const tString& asName, asIScriptEngine *apScriptEngine,cScriptOutput *apScriptOutput, int alHandle); 
		~cSqScript();

		bool CreateFromFile(const tWString& asFileName, tString *apCompileMessages=NULL);

		int GetFuncHandle(const tString& asFunc);
		void AddArg(const tString& asArg);

		bool Run(const tString& asFuncLine);
		bool Run(int alHandle);

		bool RunFuncString(const tString& asFuncName, const tString& asArg0);
		bool RunFuncFloat(const tString& asFuncName, float afArg0);

		/////////////////////////////////////
		// Script object mode (HPL3 style class scripts)
		// When set, Run / RunFuncString / RunFuncFloat call methods of this
		// object first and fall back to global functions.

		/** Instantiates the module class asClassName (default constructor). */
		bool CreateScriptObject(const tString& asClassName);
		asIScriptObject* GetScriptObject(){ return mpObject;}
		/** New instance of asClassName owned by the caller (one reference). Leaves the
		 *  module's own object alone, so many hosts can share one compiled module. */
		asIScriptObject* CreateExtraScriptObject(const tString& asClassName);
		asIScriptModule* GetModule(){ return mpModule;}
		asIScriptContext* GetContext(){ return mpContext;}
		/** Prepares a method of the script object; set args on GetContext() then ExecutePrepared. NULL if missing. */
		asIScriptFunction* PrepareMethod(const tString& asMethodDecl);
		bool ExecutePrepared(const tString& asFuncName);

	private:
		void ExecuteStringLogged(const tString& asCode, const tString& asLabel);
		bool PrepareSingleArgFunc(const tString& asFuncName, int alArgTypeId);

		asIScriptEngine *mpScriptEngine;
		cScriptOutput *mpScriptOutput;
        
		asIScriptContext *mpContext;
		asIScriptModule *mpModule;
		asIScriptObject *mpObject;
		tString msObjectVar;
		
		int mlHandle;
		tString msModuleName;

		char* LoadCharBuffer(const tWString& asFileName, int& alLength);
	};
};
#endif // HPL_SCRIPT_H
