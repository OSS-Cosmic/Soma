#include "engine/Interface.h"
#include "system/Trace.h"

#include <cstdio>
#include <cstring>
#include <string>

namespace {
bool gCallbackAllocated = false;
char gLastCallback[4096] = {};

// The standalone memory runner does not link LowLevelSystemSDL.cpp, so it has
// no engine tracer. Register the smallest equivalent sink through
// Interface<ITrace>: it echoes to stderr and keeps the last line so tests can
// check what MemoryManager reported.
class CaptureTrace final : public hpl::Debug::ITrace {
public:
	void Output(const hpl::Debug::TraceMessage &aMessage) override
	{
		const std::string line = hpl::Debug::FormatTraceLine(aMessage);
		std::fputs(line.c_str(), stderr);
		// This models a normal allocating log callback.  LogResults must invoke it
		// only after the backend report lock has been released.
		{ std::string callbackText(line); gCallbackAllocated = !callbackText.empty(); }
		std::snprintf(gLastCallback, sizeof(gLastCallback), "%s", line.c_str());
	}
};

struct CaptureTraceRegistrar {
	CaptureTraceRegistrar()
	{
		static CaptureTrace trace;
		hpl::Interface<hpl::Debug::ITrace>::Register(&trace);
	}
};
const CaptureTraceRegistrar gCaptureTraceRegistrar;
}

bool hplTestLogCallbackAllocated() { return gCallbackAllocated; }
bool hplTestLogContains(const char *needle) { return needle && std::strstr(gLastCallback, needle) != nullptr; }
