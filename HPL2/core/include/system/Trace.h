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

#ifndef HPL_TRACE_H
#define HPL_TRACE_H

// Engine-wide tracing: asserts, errors, warnings and informational output.
//
// Modelled on O3DE's AzCore/Debug/Trace.h. Every report carries the source
// file, line and function plus a "window" (a category such as "Graphics"),
// and goes through one overridable sink, ITrace::Instance(), which
// resolves through Interface<ITrace> (engine/Interface.h).
//
//   HPL_Assert(expr[, fmt, ...])           Programmer error. Debug builds log and
//                                          stop (debugger break, else abort).
//                                          Compiled out when HPL_ENABLE_ASSERTS
//                                          is 0, like the C assert.
//   HPL_Error(window, expr, fmt, ...)      Something is wrong, execution goes on.
//   HPL_Warning(window, expr, fmt, ...)    Something may be wrong.
//   HPL_ErrorOnce / HPL_WarningOnce        Report only the first failure of
//                                          that call site.
//   HPL_Info(window, fmt, ...)             Informational, at LogLevel::Info.
//   HPL_Trace(window, fmt, ...)            Verbose, at LogLevel::Trace.
//   HPL_TraceOnce(window, fmt, ...)
//   HPL_Printf(window, fmt, ...)           Unconditional output.
//   HPL_Fatal(window, fmt, ...)            Unrecoverable: logs, tells the user
//                                          and terminates. Never returns.
//   HPL_Verify / HPL_VerifyError / HPL_VerifyWarning
//                                          As Assert/Error/Warning, but the
//                                          expression is evaluated even when
//                                          the check is compiled out.
//
// Error/Warning take the failure condition like AZ_Error: the report fires
// when `expr` is false. Use `false` to report unconditionally:
//   HPL_Error("Graphics", false, "Failed to load '%s'", name);
//
// Messages need no trailing newline; one is added when missing.

#include <cstddef>
#include <string>

#if defined(_MSC_VER)
#define HPL_FUNCTION_SIGNATURE __FUNCSIG__
#define HPL_TRACE_PRINTF_FORMAT(fmtIndex, argIndex)
#else
#define HPL_FUNCTION_SIGNATURE __PRETTY_FUNCTION__
// Member functions: `this` is argument 1.
#define HPL_TRACE_PRINTF_FORMAT(fmtIndex, argIndex)                            \
  __attribute__((format(printf, fmtIndex, argIndex)))
#endif

#ifndef HPL_ENABLE_ASSERTS
#if defined(NDEBUG)
#define HPL_ENABLE_ASSERTS 0
#else
#define HPL_ENABLE_ASSERTS 1
#endif
#endif

namespace hpl::Debug {

// Window value that suppresses the "[window]" part of a report.
inline constexpr const char *NoWindow = "";

enum class LogLevel {
  Disabled = 0,
  Errors = 1,
  Warnings = 2,
  Info = 3,
  Debug = 4,
  Trace = 5
};

enum class TraceSeverity { Assert, Fatal, Error, Warning, Info };

// One formatted report, as handed to ITrace::Output.
struct TraceMessage {
  TraceSeverity severity;
  const char *file;     // nullptr for Printf-style output
  int line;
  const char *function; // nullptr for Printf-style output
  const char *window;   // never nullptr; NoWindow when there is none
  const char *message;  // formatted, without trailing newline handling
};

class ITrace {
public:
  ITrace() = default;
  virtual ~ITrace() = default;
  ITrace(const ITrace &) = delete;
  ITrace &operator=(const ITrace &) = delete;

  // The active tracer: the one registered with Interface<ITrace>::Register,
  // else the engine's built-in Trace (so reporting works before and after
  // registration, including during static initialisation). Override with
  //   Interface<ITrace>::Register(&myTrace);  ...  UnRegister(&myTrace);
  static ITrace &Instance();

  virtual void Init() {}
  // TracerPid on Linux, P_TRACED on macOS, IsDebuggerPresent on Windows.
  virtual bool IsDebuggerPresent();
  // Stop in the debugger. No-op when none is attached.
  virtual void Break();
  // Terminate abnormally (abort).
  virtual void Crash();

  bool IsTraceLoggingEnabledForLevel(LogLevel aLevel) const {
    return m_logLevel >= aLevel;
  }
  LogLevel GetLogLevel() const { return m_logLevel; }
  void SetLogLevel(LogLevel aLevel) { m_logLevel = aLevel; }

  // Format and dispatch. `expression` is the stringised condition; `fmt` may
  // be omitted (nullptr), in which case the expression is the message.
  void Assert(const char *file, int line, const char *function,
              const char *expression, const char *fmt = nullptr, ...)
      HPL_TRACE_PRINTF_FORMAT(6, 7);
  void Error(const char *file, int line, const char *function,
             const char *window, const char *fmt, ...)
      HPL_TRACE_PRINTF_FORMAT(6, 7);
  void Warning(const char *file, int line, const char *function,
               const char *window, const char *fmt, ...)
      HPL_TRACE_PRINTF_FORMAT(6, 7);
  void Printf(const char *window, const char *fmt, ...)
      HPL_TRACE_PRINTF_FORMAT(3, 4);
  [[noreturn]] void Fatal(const char *file, int line, const char *function,
                          const char *window, const char *fmt, ...)
      HPL_TRACE_PRINTF_FORMAT(6, 7);

  // A null window is a bug at the call site: pass NoWindow instead.
  void Error(const char *, int, const char *, std::nullptr_t, const char *,
             ...) = delete;
  void Warning(const char *, int, const char *, std::nullptr_t, const char *,
               ...) = delete;
  void Printf(std::nullptr_t, const char *, ...) = delete;
  void Fatal(const char *, int, const char *, std::nullptr_t, const char *,
             ...) = delete;

  // Sink for every report. The default writes to stderr/stdout.
  virtual void Output(const TraceMessage &aMessage);

protected:
  // Called after a Fatal report has been output. Must not return; if it does,
  // Fatal aborts. The default aborts.
  virtual void OnFatal(const TraceMessage &aMessage);
  // Called after an Assert report has been output. Default: Break() when a
  // debugger is attached, otherwise Crash().
  virtual void OnAssert(const TraceMessage &aMessage);

private:
  LogLevel m_logLevel = LogLevel::Info;
};

// The engine tracer: writes hpl.log, feeds the SetLogMessageCallback hook,
// and on Fatal shows a message box and exits. Implemented in
// impl/LowLevelSystemSDL.cpp next to the log writer, which registers it with
// Interface<ITrace> at static initialisation. Programs that do not link that
// file get the base ITrace (stderr/stdout).
class Trace final : public ITrace {
public:
  // Reads HPL_LOG_LEVEL (disabled|errors|warnings|info|debug|trace or 0-5).
  void Init() override;
  void Output(const TraceMessage &aMessage) override;

protected:
  void OnFatal(const TraceMessage &aMessage) override;
};

// The standard one-line rendering of a report, newline-terminated, as the
// engine writes it to hpl.log. Exposed so custom sinks can reuse it.
std::string FormatTraceLine(const TraceMessage &aMessage);

namespace Internal {
// Catches HPL_Assert("message") (always true) at compile time.
template <class T> inline constexpr bool IsStringLiteral = false;
template <std::size_t N>
inline constexpr bool IsStringLiteral<const char (&)[N]> = true;
} // namespace Internal

} // namespace hpl::Debug

#define HPL_CONCAT_VAR_NAME_(x, y) x##y
#define HPL_CONCAT_VAR_NAME(x, y) HPL_CONCAT_VAR_NAME_(x, y)

// Unevaluated, so the expression's side effects run exactly once.
#define HPL_TRACE_EXPRESSION_CHECK(macro, expression)                          \
  static_assert(                                                               \
      !::hpl::Debug::Internal::IsStringLiteral<decltype((expression))>,        \
      "String literal used in place of a boolean expression in " macro         \
      ". Did you mean " macro "(false, \"...\")?")

#if HPL_ENABLE_ASSERTS
// ", ##" rather than __VA_OPT__, which MSVC only has with /Zc:preprocessor.
#define HPL_Assert(expression, ...)                                            \
  do {                                                                         \
    HPL_TRACE_EXPRESSION_CHECK("HPL_Assert", expression);                      \
    if (!(expression)) {                                                       \
      ::hpl::Debug::ITrace::Instance().Assert(                                 \
          __FILE__, __LINE__, HPL_FUNCTION_SIGNATURE,                          \
          #expression, ##__VA_ARGS__);                                         \
    }                                                                          \
  } while (0)
#define HPL_Verify(expression, ...) HPL_Assert(0 != (expression), ##__VA_ARGS__)
#else
#define HPL_Assert(expression, ...) ((void)0)
#define HPL_Verify(expression, ...) ((void)(expression))
#endif

#define HPL_Error(window, expression, ...)                                     \
  do {                                                                         \
    HPL_TRACE_EXPRESSION_CHECK("HPL_Error", expression);                       \
    if (!(expression)) {                                                       \
      ::hpl::Debug::ITrace::Instance().Error(                                  \
          __FILE__, __LINE__, HPL_FUNCTION_SIGNATURE, window, __VA_ARGS__);    \
    }                                                                          \
  } while (0)

#define HPL_ErrorOnce(window, expression, ...)                                 \
  do {                                                                         \
    HPL_TRACE_EXPRESSION_CHECK("HPL_ErrorOnce", expression);                   \
    if (!(expression)) {                                                       \
      static bool HPL_CONCAT_VAR_NAME(hplErrorDisplayed, __LINE__) = false;    \
      if (!HPL_CONCAT_VAR_NAME(hplErrorDisplayed, __LINE__)) {                 \
        HPL_CONCAT_VAR_NAME(hplErrorDisplayed, __LINE__) = true;               \
        ::hpl::Debug::ITrace::Instance().Error(                                \
            __FILE__, __LINE__, HPL_FUNCTION_SIGNATURE, window, __VA_ARGS__);  \
      }                                                                        \
    }                                                                          \
  } while (0)

#define HPL_Warning(window, expression, ...)                                   \
  do {                                                                         \
    HPL_TRACE_EXPRESSION_CHECK("HPL_Warning", expression);                     \
    if (!(expression)) {                                                       \
      ::hpl::Debug::ITrace::Instance().Warning(                                \
          __FILE__, __LINE__, HPL_FUNCTION_SIGNATURE, window, __VA_ARGS__);    \
    }                                                                          \
  } while (0)

#define HPL_WarningOnce(window, expression, ...)                               \
  do {                                                                         \
    HPL_TRACE_EXPRESSION_CHECK("HPL_WarningOnce", expression);                 \
    if (!(expression)) {                                                       \
      static bool HPL_CONCAT_VAR_NAME(hplWarningDisplayed, __LINE__) = false;  \
      if (!HPL_CONCAT_VAR_NAME(hplWarningDisplayed, __LINE__)) {               \
        HPL_CONCAT_VAR_NAME(hplWarningDisplayed, __LINE__) = true;             \
        ::hpl::Debug::ITrace::Instance().Warning(                              \
            __FILE__, __LINE__, HPL_FUNCTION_SIGNATURE, window, __VA_ARGS__);  \
      }                                                                        \
    }                                                                          \
  } while (0)

#define HPL_VerifyError(window, expression, ...)                               \
  HPL_Error(window, 0 != (expression), __VA_ARGS__)
#define HPL_VerifyWarning(window, expression, ...)                             \
  HPL_Warning(window, 0 != (expression), __VA_ARGS__)

#define HPL_Info(window, ...)                                                  \
  do {                                                                         \
    ::hpl::Debug::ITrace &hplTrace_ = ::hpl::Debug::ITrace::Instance();        \
    if (hplTrace_.IsTraceLoggingEnabledForLevel(                               \
            ::hpl::Debug::LogLevel::Info)) {                                   \
      hplTrace_.Printf(window, __VA_ARGS__);                                   \
    }                                                                          \
  } while (0)

#define HPL_Trace(window, ...)                                                 \
  do {                                                                         \
    ::hpl::Debug::ITrace &hplTrace_ = ::hpl::Debug::ITrace::Instance();        \
    if (hplTrace_.IsTraceLoggingEnabledForLevel(                               \
            ::hpl::Debug::LogLevel::Trace)) {                                  \
      hplTrace_.Printf(window, __VA_ARGS__);                                   \
    }                                                                          \
  } while (0)

#define HPL_TraceOnce(window, ...)                                             \
  do {                                                                         \
    static bool HPL_CONCAT_VAR_NAME(hplTraceDisplayed, __LINE__) = false;      \
    if (!HPL_CONCAT_VAR_NAME(hplTraceDisplayed, __LINE__)) {                   \
      HPL_CONCAT_VAR_NAME(hplTraceDisplayed, __LINE__) = true;                 \
      HPL_Trace(window, __VA_ARGS__);                                          \
    }                                                                          \
  } while (0)

#define HPL_Printf(window, ...)                                                \
  ::hpl::Debug::ITrace::Instance().Printf(window, __VA_ARGS__)

// An expression (not a statement) so it can be used where a value would be
// expected after it, e.g. as the last statement of a non-void function.
#define HPL_Fatal(window, ...)                                                 \
  ::hpl::Debug::ITrace::Instance().Fatal(__FILE__, __LINE__,                   \
                                         HPL_FUNCTION_SIGNATURE, window,       \
                                         __VA_ARGS__)

#endif // HPL_TRACE_H
