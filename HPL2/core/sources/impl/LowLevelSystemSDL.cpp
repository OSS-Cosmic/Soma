#include "system/MemoryManager.h"
#include <cstdlib>
/*
 * Copyright © 2009-2020 Frictional Games
 *
 * This file is part of Amnesia: The Dark Descent.
 *
 * Amnesia: The Dark Descent is free software: you can redistribute it and/or
 modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.

 * Amnesia: The Dark Descent is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Amnesia: The Dark Descent.  If not, see
 <https://www.gnu.org/licenses/>.
 */

// #include <vld.h>
// Use this to check for memory leaks!

#include <cassert>
#ifdef _WIN32
#define UNICODE
#include <shlobj.h>
#include <windows.h>

#endif

#define _UNICODE

#include <fstream>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <sys/stat.h>
#include <time.h>


#include "impl/LowLevelSystemSDL.h"
#include "impl/SqScript.h"
#include "system/Platform.h"

#include "SDL2/SDL.h"

#include "impl/ScriptTString.h"
#include <scriptarray.h>
#include "impl/ScriptBind.h"

#include "system/String.h"
#include "system/Trace.h"
#include "engine/Interface.h"

#include <new>

#include <csignal>
#include <cstring>

#ifndef _WIN32
#include <clocale>
#include <cstring>
#include <langinfo.h>
#include <strings.h>
#include <unistd.h>

#endif

// Include for using the versioning header
// #include "BuildID_HPL2_0.h"

// @todo redo this prototype to take a tStringVec instead

// The process entry point (main / WinMain) used to live here. It now has its
// own translation unit, HplMainShim.cpp: a static archive is linked object by
// object, so keeping it beside the log writer and the SDL system meant every
// program linking libHPL2 got an entry point whether it wanted one or not.
// On ELF that collides with a test's own main; on Windows it never did,
// because there the symbol is WinMain.

namespace hpl {

//////////////////////////////////////////////////////////////////////////
// LOG WRITER
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

static cLogWriter gLogWriter(_W("hpl.log"));
static cLogWriter gUpdateLogWriter(_W("hpl_update.log"));

//-----------------------------------------------------------------------

cLogWriter::cLogWriter(const tWString &asFileName) {
  msFileName = asFileName;
  mpFile = NULL;
}

cLogWriter::~cLogWriter() {
  if (mpFile)
    fclose(mpFile);
}

void cLogWriter::Write(const tString &asMessage) {
#ifdef _WIN32
  OutputDebugStringA(asMessage.c_str());
#endif

  if (!mpFile)
    ReopenFile();

  if (mpFile) {
    fprintf(mpFile, "%s", asMessage.c_str());
    fflush(mpFile);
  }
}

void cLogWriter::Clear() {
  ReopenFile();
  if (mpFile)
    fflush(mpFile);
}

//-----------------------------------------------------------------------

void cLogWriter::SetFileName(const tWString &asFile) {
  if (msFileName == asFile)
    return;

  msFileName = asFile;
  if (mpFile)
    ReopenFile();
}

//-----------------------------------------------------------------------

void cLogWriter::ReopenFile() {
  if (mpFile)
    fclose(mpFile);

#ifdef _WIN32
  mpFile = _wfopen(msFileName.c_str(), _W("w"));
#else
  mpFile = fopen(cString::To8Char(msFileName).c_str(), "w");
#endif
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// LOG FUNCTIONS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

static tLogMessageCallbackFunc gpLogMessageCallbackFunc = NULL;

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// TRACE
//////////////////////////////////////////////////////////////////////////

namespace Debug {

namespace {

LogLevel ParseLogLevel(const char *apValue, LogLevel aFallback) {
  if (apValue == nullptr || apValue[0] == '\0')
    return aFallback;
  static const struct {
    const char *name;
    LogLevel level;
  } kLevels[] = {{"disabled", LogLevel::Disabled}, {"errors", LogLevel::Errors},
                 {"warnings", LogLevel::Warnings}, {"info", LogLevel::Info},
                 {"debug", LogLevel::Debug},       {"trace", LogLevel::Trace}};
  for (const auto &entry : kLevels) {
    if (SDL_strcasecmp(apValue, entry.name) == 0)
      return entry.level;
  }
  char *end = nullptr;
  const long value = strtol(apValue, &end, 10);
  if (end != apValue && *end == '\0' && value >= 0 && value <= 5)
    return static_cast<LogLevel>(value);
  return aFallback;
}

// The engine tracer is registered with Interface<ITrace> during static
// initialisation of this translation unit (the one that owns the log writer),
// so everything from then on reaches hpl.log. It is constructed in static
// storage and never destroyed: reports made during static destruction must
// still find it.
struct EngineTraceRegistrar {
  EngineTraceRegistrar() {
    alignas(Trace) static unsigned char storage[sizeof(Trace)];
    Trace *trace = new (storage) Trace();
    trace->Init();
    Interface<ITrace>::Register(trace);
  }
};
const EngineTraceRegistrar gEngineTraceRegistrar;

} // namespace

//-----------------------------------------------------------------------

void Trace::Init() {
  SetLogLevel(ParseLogLevel(getenv("HPL_LOG_LEVEL"), GetLogLevel()));
}

void Trace::Output(const TraceMessage &aMessage) {
  const tString line = FormatTraceLine(aMessage);
  gLogWriter.Write(line);

  if (gpLogMessageCallbackFunc) {
    eLogOutputType type = eLogOutputType_Normal;
    switch (aMessage.severity) {
    case TraceSeverity::Assert:
    case TraceSeverity::Error:
      type = eLogOutputType_Error;
      break;
    case TraceSeverity::Fatal:
      type = eLogOutputType_FatalError;
      break;
    case TraceSeverity::Warning:
      type = eLogOutputType_Warning;
      break;
    case TraceSeverity::Info:
      type = eLogOutputType_Normal;
      break;
    }
    gpLogMessageCallbackFunc(type, line.c_str());
  }
}

void Trace::OnFatal(const TraceMessage &aMessage) {
  const tString line = FormatTraceLine(aMessage);
#if defined(__APPLE__) || defined(__linux__)
  SDL_Quit();
#endif
  // Debug builds stop in the debugger first so the stack is still there.
#if !defined(NDEBUG)
  Break();
#endif
  cPlatform::CreateMessageBox(eMsgBoxType_Error, _W("FATAL ERROR"), _W("%ls"),
                              cString::To16Char(line).c_str());
  exit(1);
}

} // namespace Debug

//-----------------------------------------------------------------------

void SetLogFile(const tWString &asFile) {
  gLogWriter.SetFileName(asFile);
  // Reports are siblings formed by appending the suffix, and the facade
  // performs a locale-independent UTF-16/UTF-32 to UTF-8 conversion.
  cMemoryManager::SetReportPath(asFile + _W(".memreport"));
}


//-----------------------------------------------------------------------

static bool gbUpdateLogIsActive;
void SetUpdateLogFile(const tWString &asFile) {
  gUpdateLogWriter.SetFileName(asFile);
}

void ClearUpdateLogFile() {
  if (!gbUpdateLogIsActive)
    return;

  gUpdateLogWriter.Clear();
}

void SetUpdateLogActive(bool abX) { gbUpdateLogIsActive = abX; }

bool GetUpdateLogActive() { return gbUpdateLogIsActive; }

//-----------------------------------------------------------------------

void LogUpdate(const char *fmt, ...) {
  if (!gbUpdateLogIsActive)
    return;

  char text[2048];
  va_list ap;
  if (fmt == NULL)
    return;
  va_start(ap, fmt);
  vsnprintf(text, sizeof(text), fmt, ap);
  va_end(ap);

  tString sMess = "";
  sMess += text;
  gUpdateLogWriter.Write(sMess);
}

//-----------------------------------------------------------------------

extern void SetLogMessageCallback(tLogMessageCallbackFunc apFunc) {
  gpLogMessageCallbackFunc = apFunc;
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// SCRIPT OUTPUT
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

void cScriptOutput::AddMessage(const asSMessageInfo *msg) {
  char sMess[1024];

  tString type = "ERR ";
  if (msg->type == asMSGTYPE_WARNING)
    type = "WARN";
  else if (msg->type == asMSGTYPE_INFORMATION)
    type = "INFO";

  snprintf(sMess, sizeof(sMess), "%s (%d, %d) : %s : %s\n", msg->section, msg->row, msg->col,
          type.c_str(), msg->message);

  msMessage += sMess;
}
//-----------------------------------------------------------------------

void cScriptOutput::Display() {
  // One report per compiler message line: each line fits the trace buffer
  // and the backend terminates it, so nothing is split mid-line.
  size_t start = 0;
  while (start < msMessage.size()) {
    size_t end = msMessage.find('\n', start);
    if (end == tString::npos)
      end = msMessage.size();
    HPL_Info("Script", "%.*s", static_cast<int>(end - start),
             msMessage.c_str() + start);
    start = end + 1;
  }
}
//-----------------------------------------------------------------------

void cScriptOutput::Clear() { msMessage = ""; }

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// CONSTRUCTORS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

#ifdef MEMORY_MANAGER_ACTIVE
// Debugging aid: with env MMGR_TRACK_ANGELSCRIPT set, AngelScript's own heap
// (script objects, values, engine data) goes through the tracked allocator so
// guards and the MMGR_QUARANTINE_MB quarantine cover it too.
static void *TrackedScriptAlloc(size_t alSize) { return hpl::memory::AllocateBuffer(alSize, "AngelScript", 0, "asAlloc"); }
static void TrackedScriptFree(void *apData) { hpl::memory::FreeBuffer(apData, "AngelScript", 0, "asFree"); }
#endif

cLowLevelSystemSDL::cLowLevelSystemSDL() {
#ifdef MEMORY_MANAGER_ACTIVE
  if (std::getenv("MMGR_TRACK_ANGELSCRIPT")) asSetGlobalMemoryFunctions(TrackedScriptAlloc, TrackedScriptFree);
#endif
  mpScriptEngine = asCreateScriptEngine(ANGELSCRIPT_VERSION);
  if (mpScriptEngine == NULL) {
    HPL_Error("Script", false, "Failed to start angel script!");
  }

  mpScriptOutput = hplNew(cScriptOutput, ());
  mpScriptEngine->SetMessageCallback(asMETHOD(cScriptOutput, AddMessage),
                                     mpScriptOutput, asCALL_THISCALL);

  // AngelScript 2.20+ moved arrays to an add-on; register it as the default
  // array type so scripts keep their `T[]` syntax.
  // SOMA scripts use character literals ('/' is a uint8 constant).
  mpScriptEngine->SetEngineProperty(asEP_USE_CHARACTER_LITERALS, true);
  // ...and plain '&' reference parameters on value types (unsafe references).
  mpScriptEngine->SetEngineProperty(asEP_ALLOW_UNSAFE_REFERENCES, true);
  // SOMA's shipped scripts were written for AngelScript 2.28.
  mpScriptEngine->SetEngineProperty(asEP_HPL_LEGACY_COMPAT, true);
  hpl::script::RegisterArrayType(mpScriptEngine);
  // The script string type is std::string under SOMA's name `tString`.
  RegisterScriptTString(mpScriptEngine);

  mlHandleCount = 0;

  HPL_Info("System", "-------- THE HPL ENGINE LOG ------------");
  // Log("Engine build ID %s\n\n",
  //	GetBuildID_HPL2_0());

  // const char* pASLibOptions = asGetLibraryOptions();
  // Log(" AngelScript options: '%s'\n", pASLibOptions);
}

//-----------------------------------------------------------------------

cLowLevelSystemSDL::~cLowLevelSystemSDL() {
  /*Release all runnings contexts */

  mpScriptEngine->Release();
  hplDelete(mpScriptOutput);

  // perhaps not the best thing to skip :)
  // if(gpLogWriter)	hplDelete(gpLogWriter);
  // gpLogWriter = NULL;
}

//-----------------------------------------------------------------------

//////////////////////////////////////////////////////////////////////////
// PUBLIC METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

iScript *cLowLevelSystemSDL::CreateScript(const tString &asName) {
  return hplNew(cSqScript,
                (asName, mpScriptEngine, mpScriptOutput, mlHandleCount++));
}

//-----------------------------------------------------------------------

bool cLowLevelSystemSDL::AddScriptFunc(const tString &asFuncDecl, void *pFunc) {
  // Amnesia-era declarations use `string`; the engine's string type is
  // `tString` (std::string, so the C++ signatures are unchanged).
  tString sDecl;
  sDecl.reserve(asFuncDecl.size() + 16);
  for (size_t i = 0; i < asFuncDecl.size();) {
    const bool bStart = i == 0 || !(isalnum((unsigned char)asFuncDecl[i - 1]) || asFuncDecl[i - 1] == '_');
    if (bStart && asFuncDecl.compare(i, 6, "string") == 0 &&
        (i + 6 == asFuncDecl.size() ||
         !(isalnum((unsigned char)asFuncDecl[i + 6]) || asFuncDecl[i + 6] == '_'))) {
      sDecl += "tString";
      i += 6;
    } else {
      sDecl += asFuncDecl[i++];
    }
  }
  if (mpScriptEngine->RegisterGlobalFunction(
          sDecl.c_str(), asFUNCTION(pFunc), asCALL_STDCALL) < 0) {
    HPL_Error("Script", false, "Couldn't add func '%s'", sDecl.c_str());
    return false;
  }

  return true;
}

//-----------------------------------------------------------------------

bool cLowLevelSystemSDL::AddScriptVar(const tString &asVarDecl, void *pVar) {
  if (mpScriptEngine->RegisterGlobalProperty(asVarDecl.c_str(), pVar) < 0) {
    HPL_Error("Script", false, "Couldn't add var '%s'", asVarDecl.c_str());
    return false;
  }

  return true;
}

//-----------------------------------------------------------------------
//////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS
//////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------

//-----------------------------------------------------------------------
} // namespace hpl
