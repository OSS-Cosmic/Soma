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

// The platform-independent half of the trace API: message formatting, the
// Interface<ITrace> lookup and the stderr fallback sink. It depends on nothing
// but the C/C++ runtime, so tests that compile individual engine sources can
// link it on its own. The engine tracer (hpl.log, message box on Fatal) lives
// in impl/LowLevelSystemSDL.cpp and registers itself through Interface<ITrace>.

#include "system/Trace.h"

#include "engine/Interface.h"

#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <sys/sysctl.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace hpl::Debug {

namespace {

constexpr size_t kMaxTraceMessage = 4096;

// Repo-relative path ("HPL2/core/sources/...", "soma/src/...") when the path
// contains one of those roots, else the file name alone.
const char *ShortFile(const char *apFile) {
  if (apFile == nullptr)
    return "";
  static const char *const kRoots[] = {"HPL2/", "soma/", "HPL2\\", "soma\\"};
  for (const char *root : kRoots) {
    if (const char *p = strstr(apFile, root))
      return p;
  }
  const char *slash = strrchr(apFile, '/');
  const char *backslash = strrchr(apFile, '\\');
  const char *last = slash > backslash ? slash : backslash;
  return last ? last + 1 : apFile;
}

// Used until something registers with Interface<ITrace>.
ITrace &FallbackTrace() {
  static ITrace trace;
  return trace;
}

} // namespace

//-----------------------------------------------------------------------

std::string FormatTraceLine(const TraceMessage &aMsg) {
  std::string line;
  const char *message = aMsg.message ? aMsg.message : "";

  if (aMsg.severity == TraceSeverity::Info) {
    line = message;
    if (line.empty() || line.back() != '\n')
      line += '\n';
    return line;
  }

  switch (aMsg.severity) {
  case TraceSeverity::Assert:
    line = "ASSERT: ";
    break;
  case TraceSeverity::Fatal:
    line = "FATAL ERROR: ";
    break;
  case TraceSeverity::Error:
    line = "ERROR: ";
    break;
  case TraceSeverity::Warning:
    line = "WARNING: ";
    break;
  case TraceSeverity::Info:
    break;
  }
  if (aMsg.window && aMsg.window[0] != '\0') {
    line += '[';
    line += aMsg.window;
    line += "] ";
  }

  // The location goes on the same line, so drop the message's own newlines.
  size_t len = strlen(message);
  while (len > 0 && (message[len - 1] == '\n' || message[len - 1] == '\r'))
    --len;
  line.append(message, len);

  if (aMsg.file) {
    char location[512];
    if (aMsg.severity == TraceSeverity::Assert && aMsg.function)
      snprintf(location, sizeof(location), " (%s:%d %s)", ShortFile(aMsg.file),
               aMsg.line, aMsg.function);
    else
      snprintf(location, sizeof(location), " (%s:%d)", ShortFile(aMsg.file),
               aMsg.line);
    line += location;
  }
  line += '\n';
  return line;
}

//-----------------------------------------------------------------------

ITrace &ITrace::Instance() {
  ITrace *active = Interface<ITrace>::Get();
  return active ? *active : FallbackTrace();
}

void ITrace::Crash() { std::abort(); }

bool ITrace::IsDebuggerPresent() {
#if defined(_WIN32)
  return ::IsDebuggerPresent() != 0;
#elif defined(__APPLE__)
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, getpid()};
  struct kinfo_proc info = {};
  size_t size = sizeof(info);
  if (sysctl(mib, 4, &info, &size, nullptr, 0) != 0)
    return false;
  return (info.kp_proc.p_flag & P_TRACED) != 0;
#else
  FILE *status = fopen("/proc/self/status", "r");
  if (status == nullptr)
    return false;
  char lineBuf[256];
  bool traced = false;
  while (fgets(lineBuf, sizeof(lineBuf), status)) {
    if (strncmp(lineBuf, "TracerPid:", 10) == 0) {
      traced = strtol(lineBuf + 10, nullptr, 10) != 0;
      break;
    }
  }
  fclose(status);
  return traced;
#endif
}

void ITrace::Break() {
  if (!IsDebuggerPresent())
    return;
#if defined(_WIN32)
  __debugbreak();
#else
  raise(SIGTRAP);
#endif
}

void ITrace::Output(const TraceMessage &aMessage) {
  const std::string line = FormatTraceLine(aMessage);
  FILE *stream = aMessage.severity == TraceSeverity::Info ? stdout : stderr;
  fputs(line.c_str(), stream);
  fflush(stream);
}

void ITrace::OnFatal(const TraceMessage &) { std::abort(); }

void ITrace::OnAssert(const TraceMessage &) {
  if (IsDebuggerPresent())
    Break();
  else
    Crash();
}

//-----------------------------------------------------------------------

void ITrace::Assert(const char *file, int line, const char *function,
                    const char *expression, const char *fmt, ...) {
  char text[kMaxTraceMessage];
  if (fmt) {
    char user[kMaxTraceMessage];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(user, sizeof(user), fmt, ap);
    va_end(ap);
    // Truncation is acceptable here; checking the result tells the compiler so.
    if (snprintf(text, sizeof(text), "(%s) %s",
                 expression ? expression : "", user) < 0)
      text[0] = '\0';
  } else {
    snprintf(text, sizeof(text), "(%s)", expression ? expression : "");
  }
  const TraceMessage msg{TraceSeverity::Assert, file, line, function,
                         NoWindow, text};
  Output(msg);
  OnAssert(msg);
}

void ITrace::Error(const char *file, int line, const char *function,
                   const char *window, const char *fmt, ...) {
  if (fmt == nullptr)
    return;
  char text[kMaxTraceMessage];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(text, sizeof(text), fmt, ap);
  va_end(ap);
  Output({TraceSeverity::Error, file, line, function, window, text});
}

void ITrace::Warning(const char *file, int line, const char *function,
                     const char *window, const char *fmt, ...) {
  if (fmt == nullptr)
    return;
  char text[kMaxTraceMessage];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(text, sizeof(text), fmt, ap);
  va_end(ap);
  Output({TraceSeverity::Warning, file, line, function, window, text});
}

void ITrace::Printf(const char *window, const char *fmt, ...) {
  if (fmt == nullptr)
    return;
  char text[kMaxTraceMessage];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(text, sizeof(text), fmt, ap);
  va_end(ap);
  Output({TraceSeverity::Info, nullptr, 0, nullptr, window, text});
}

void ITrace::Fatal(const char *file, int line, const char *function,
                   const char *window, const char *fmt, ...) {
  char text[kMaxTraceMessage];
  if (fmt) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
  } else {
    text[0] = '\0';
  }
  const TraceMessage msg{TraceSeverity::Fatal, file, line, function, window,
                         text};
  Output(msg);
  OnFatal(msg);
  std::abort(); // OnFatal must not return.
}

} // namespace hpl::Debug
