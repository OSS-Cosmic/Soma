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

#include "LuxBase.h"
#include "system/Trace.h"

// TEMP_CRASH_TRACE: backtrace on fatal signals (resolve with addr2line).
#if defined(__linux__)
#include <execinfo.h>
#include <csignal>
#include <unistd.h>
static void TempCrashHandler(int aSig)
{
	void* vFrames[64];
	int lCount = backtrace(vFrames, 64);
	const char sMsg[] = "\n=== TEMP crash backtrace ===\n";
	write(2, sMsg, sizeof(sMsg) - 1);
	backtrace_symbols_fd(vFrames, lCount, 2);
	signal(aSig, SIG_DFL);
	raise(aSig);
}
// Installed again after engine init: other libraries (Tracy) replace SIGSEGV
// handlers during startup. Alternate stack so stack overflows are caught too.
static void TempCrashInstallNow()
{
	static char sAltStack[1 << 16];
	stack_t ss = {};
	ss.ss_sp = sAltStack;
	ss.ss_size = sizeof(sAltStack);
	sigaltstack(&ss, NULL);
	struct sigaction sa = {};
	sa.sa_handler = TempCrashHandler;
	sa.sa_flags = SA_ONSTACK;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGSEGV, &sa, NULL);
	sigaction(SIGABRT, &sa, NULL);
	sigaction(SIGBUS, &sa, NULL);
	sigaction(SIGFPE, &sa, NULL);
}
static struct TempCrashInstall {
	TempCrashInstall() { TempCrashInstallNow(); }
} gTempCrashInstall;
#else
static void TempCrashInstallNow() {}
#endif

//---------------------------------------
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

//---------------------------------------

int hplMain(const tString &asCommandline)
{
	//////////////////////////
	// Game creation and exit
	cLuxBase *pBase = hplNew( cLuxBase, ());
	Interface<cLuxBase>::Register(pBase);

	//Init and run if all okay
	if(pBase->Init(asCommandline))
	{
		TempCrashInstallNow();
		pBase->Run();
		pBase->Exit();
	}
	//Error occurred
	else
	{
		if(pBase->msErrorMessage==_W(""))
			pBase->msErrorMessage = _W("Error occured");

		HPL_Error("Game", false, "Init failed: %s", cString::To8Char(pBase->msErrorMessage).c_str());
		cPlatform::CreateMessageBox(_W("Error!"),pBase->msErrorMessage.c_str());
		//No Exit, since it was not sure everything was created as it should.
	}

	Interface<cLuxBase>::UnRegister(pBase);
	hplDelete(pBase);

	cMemoryManager::LogResults();

	return 0;
}
