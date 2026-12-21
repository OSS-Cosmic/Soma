// Contract tests for the HPL_ trace macros (system/Trace.h) and the
// Interface<ITrace> override point. Asserts are forced on for this file so the
// assert path is covered in release builds too; trace_asserts_off.cpp covers
// the compiled-out side.
#define HPL_ENABLE_ASSERTS 1

#include "engine/Interface.h"
#include "system/Trace.h"
#include "utest.h"

#include <cstring>
#include <string>
#include <vector>

using hpl::Debug::ITrace;
using hpl::Debug::LogLevel;
using hpl::Debug::TraceMessage;
using hpl::Debug::TraceSeverity;

int VerifyEvaluatesWithAssertsOff();
bool AssertCompiledOutWithAssertsOff();

namespace {

struct Captured {
  TraceSeverity severity;
  std::string file;
  int line;
  std::string window;
  std::string message;
};

// Records reports instead of writing them, and records asserts instead of
// stopping the process.
class CaptureTrace final : public ITrace {
public:
  std::vector<Captured> reports;
  int asserts = 0;

  void Output(const TraceMessage &m) override {
    reports.push_back({m.severity, m.file ? m.file : "", m.line,
                       m.window ? m.window : "", m.message ? m.message : ""});
  }

protected:
  void OnAssert(const TraceMessage &) override { ++asserts; }
};

// Registers a CaptureTrace for the lifetime of a test.
struct ScopedCapture {
  CaptureTrace trace;
  ScopedCapture() { hpl::Interface<ITrace>::Register(&trace); }
  ~ScopedCapture() { hpl::Interface<ITrace>::UnRegister(&trace); }
};

bool EndsWith(const std::string &s, const char *suffix) {
  const size_t n = strlen(suffix);
  return s.size() >= n && s.compare(s.size() - n, n, suffix) == 0;
}

} // namespace

UTEST(Trace, InstanceResolvesThroughInterface) {
  ITrace &before = ITrace::Instance();
  {
    ScopedCapture capture;
    EXPECT_TRUE(&ITrace::Instance() == &capture.trace);
  }
  EXPECT_TRUE(&ITrace::Instance() == &before);
}

UTEST(Trace, ErrorCarriesWindowFileAndLine) {
  ScopedCapture capture;
  const int expectedLine = __LINE__ + 1;
  HPL_Error("Graphics", false, "failed to load '%s' (%d)", "rock.dds", 7);
  ASSERT_EQ(1u, capture.trace.reports.size());
  const Captured &r = capture.trace.reports[0];
  EXPECT_TRUE(r.severity == TraceSeverity::Error);
  EXPECT_STREQ("Graphics", r.window.c_str());
  EXPECT_STREQ("failed to load 'rock.dds' (7)", r.message.c_str());
  EXPECT_EQ(expectedLine, r.line);
  EXPECT_TRUE(EndsWith(r.file, "trace.cpp"));
}

UTEST(Trace, ErrorAndWarningFireOnlyWhenConditionFails) {
  ScopedCapture capture;
  int evaluations = 0;
  HPL_Error("Test", (++evaluations, true), "not reported");
  HPL_Warning("Test", (++evaluations, true), "not reported");
  EXPECT_EQ(2, evaluations); // evaluated exactly once each
  EXPECT_EQ(0u, capture.trace.reports.size());
  HPL_Warning("Test", 1 == 2, "reported");
  ASSERT_EQ(1u, capture.trace.reports.size());
  EXPECT_TRUE(capture.trace.reports[0].severity == TraceSeverity::Warning);
}

UTEST(Trace, OnceVariantsReportFirstFailureOnly) {
  ScopedCapture capture;
  for (int i = 0; i < 5; ++i) {
    HPL_ErrorOnce("Test", false, "error %d", i);
    HPL_WarningOnce("Test", false, "warning %d", i);
    HPL_TraceOnce("Test", "trace %d", i);
  }
  ASSERT_EQ(2u, capture.trace.reports.size()); // Trace level is off
  EXPECT_STREQ("error 0", capture.trace.reports[0].message.c_str());
  EXPECT_STREQ("warning 0", capture.trace.reports[1].message.c_str());
}

UTEST(Trace, InfoAndTraceFollowLogLevel) {
  ScopedCapture capture;
  capture.trace.SetLogLevel(LogLevel::Warnings);
  HPL_Info("Test", "hidden");
  HPL_Trace("Test", "hidden");
  EXPECT_EQ(0u, capture.trace.reports.size());

  capture.trace.SetLogLevel(LogLevel::Info);
  HPL_Info("Test", "shown %d", 1);
  HPL_Trace("Test", "hidden");
  ASSERT_EQ(1u, capture.trace.reports.size());
  EXPECT_TRUE(capture.trace.reports[0].severity == TraceSeverity::Info);
  EXPECT_STREQ("shown 1", capture.trace.reports[0].message.c_str());

  capture.trace.SetLogLevel(LogLevel::Trace);
  HPL_Trace("Test", "shown");
  EXPECT_EQ(2u, capture.trace.reports.size());

  // Printf ignores the level.
  capture.trace.SetLogLevel(LogLevel::Disabled);
  HPL_Printf("Test", "always");
  EXPECT_EQ(3u, capture.trace.reports.size());
}

UTEST(Trace, AssertReportsExpressionAndMessage) {
  ScopedCapture capture;
  const int value = 3;
  HPL_Assert(value == 3);
  EXPECT_EQ(0, capture.trace.asserts);

  HPL_Assert(value == 4);
  HPL_Assert(value > 10, "value was %d", value);
  ASSERT_EQ(2, capture.trace.asserts);
  ASSERT_EQ(2u, capture.trace.reports.size());
  EXPECT_STREQ("(value == 4)", capture.trace.reports[0].message.c_str());
  EXPECT_STREQ("(value > 10) value was 3",
               capture.trace.reports[1].message.c_str());
}

UTEST(Trace, VerifyEvaluatesWithAssertsOff) {
  EXPECT_TRUE(AssertCompiledOutWithAssertsOff());
  EXPECT_EQ(1, VerifyEvaluatesWithAssertsOff());
}

UTEST(Trace, FormatTraceLine) {
  const TraceMessage error{TraceSeverity::Error,
                           "/home/x/Soma/HPL2/core/sources/graphics/A.cpp", 12,
                           "f()", "Graphics", "broken\n"};
  const std::string errorLine = hpl::Debug::FormatTraceLine(error);
  EXPECT_STREQ("ERROR: [Graphics] broken (HPL2/core/sources/graphics/A.cpp:12)\n",
               errorLine.c_str());

  const TraceMessage warning{TraceSeverity::Warning, "/tmp/B.cpp", 3, "g()",
                             hpl::Debug::NoWindow, "odd"};
  const std::string warningLine = hpl::Debug::FormatTraceLine(warning);
  EXPECT_STREQ("WARNING: odd (B.cpp:3)\n", warningLine.c_str());

  // Info is the message as is, newline-terminated once.
  const TraceMessage info{TraceSeverity::Info, nullptr, 0, nullptr, "Engine",
                          "hello"};
  const std::string infoLine = hpl::Debug::FormatTraceLine(info);
  EXPECT_STREQ("hello\n", infoLine.c_str());
  const TraceMessage infoNl{TraceSeverity::Info, nullptr, 0, nullptr, "Engine",
                            "---\n\n"};
  const std::string infoNlLine = hpl::Debug::FormatTraceLine(infoNl);
  EXPECT_STREQ("---\n\n", infoNlLine.c_str());
}

UTEST_MAIN();
