// A stream is attached to a paused source and started later (cSoundEntry). The
// source has often played something before: the stream must still start at its
// beginning, however often the streaming thread runs in between.

#include "OpenAL/OAL_Funcs.h"
#include "OpenAL/OAL_Buffer.h"
#include "OpenAL/OAL_Stream.h"
#include "utest.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <thread>

UTEST_STATE();

namespace {

constexpr int kRate = 44100;
constexpr int kBufferBytes = kRate / 4 * 2; // 0.25 s, so the 4 buffers hold 1 s

class cSilentStream : public cOAL_Stream {
public:
    explicit cSilentStream(double afSeconds) {
        mlChannels = 1;
        mlFrequency = kRate;
        mFormat = AL_FORMAT_MONO16;
        mlSamples = (long)(afSeconds * kRate);
        mfTotalTime = afSeconds;
    }
    bool CreateFromFile(const std::wstring&) override { return true; }
    void Destroy() override {}
    void Seek(float afWhere, bool abForceRebuffer) override {
        mbEOF = false;
        mlPos = (long)(afWhere * mlSamples);
        if (abForceRebuffer) mbNeedsRebuffering = true;
    }
    double GetTime() override { return (double)mlPos / kRate; }

protected:
    bool Stream(cOAL_Buffer* apDest) override {
        long lWanted = kBufferBytes / 2;
        if (mCutoff.IsActive()) lWanted = kRate / 20; // Shorter, as cOAL_OggStream does
        const long lCount = std::min(lWanted, mlSamples - mlPos);
        if (lCount <= 0) {
            mbEOF = true;
            return false;
        }
        std::fill_n(mpPCMBuffer, lCount * 2, 0);
        apDest->Feed(mpPCMBuffer, (int)lCount * 2, GetTime());
        mlPos += lCount;
        return true;
    }

private:
    long mlPos = 0;
};

void Sleep(int alMs) { std::this_thread::sleep_for(std::chrono::milliseconds(alMs)); }

double SecondsUntilDone(int alHandle) {
    const auto start = std::chrono::steady_clock::now();
    auto Elapsed = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };
    while (OAL_Source_IsPlaying(alHandle) && Elapsed() < 10) Sleep(5);
    return Elapsed();
}

struct cPlayed {
    double mfPosBefore, mfPosAfter, mfElapsed, mfDuration;
};

cPlayed PlayAfterWait(cSilentStream& aStream, bool abFiltered) {
    const int lHandle = OAL_Stream_Play(OAL_FREE, &aStream, 1, true);
    if (abFiltered) OAL_Source_SetStreamCutoffs(lHandle, 3000, 0);
    Sleep(60); // Several runs of the streaming thread
    cPlayed played;
    played.mfPosBefore = OAL_Source_GetElapsedTime(lHandle);
    const auto start = std::chrono::steady_clock::now();
    OAL_Source_SetPaused(lHandle, false);
    Sleep(50);
    played.mfPosAfter = OAL_Source_GetElapsedTime(lHandle);
    // Measured: on a busy machine the sleep can take several times as long.
    played.mfElapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    played.mfDuration = played.mfElapsed + SecondsUntilDone(lHandle);
    OAL_Source_Stop(lHandle);
    return played;
}

} // namespace

#define EXPECT_WHOLE(aPlayed, aSeconds)              \
    EXPECT_NEAR((aPlayed).mfPosBefore, 0.0, 0.001);  \
    EXPECT_NEAR((aPlayed).mfPosAfter, (aPlayed).mfElapsed, 0.1); \
    EXPECT_NEAR((aPlayed).mfDuration, aSeconds, 0.2)

UTEST(StreamSourceReuse, FreshSource) {
    cSilentStream stream(0.5);
    const cPlayed played = PlayAfterWait(stream, false);
    EXPECT_WHOLE(played, 0.5);
}

// The tests run in order: from here on the source has been used.
UTEST(StreamSourceReuse, ShorterThanTheBuffers) {
    cSilentStream stream(0.5);
    const cPlayed played = PlayAfterWait(stream, false);
    EXPECT_WHOLE(played, 0.5);
}

UTEST(StreamSourceReuse, LongerThanTheBuffers) {
    cSilentStream stream(2.5);
    const cPlayed played = PlayAfterWait(stream, false);
    EXPECT_WHOLE(played, 2.5);
}

UTEST(StreamSourceReuse, Filtered) {
    cSilentStream stream(1.5);
    const cPlayed played = PlayAfterWait(stream, true);
    EXPECT_WHOLE(played, 1.5);
}

// Pausing in the middle neither skips nor repeats anything.
UTEST(StreamSourceReuse, PausedInTheMiddle) {
    cSilentStream stream(1.5);
    const int lHandle = OAL_Stream_Play(OAL_FREE, &stream, 1, false);
    Sleep(600);
    OAL_Source_SetPaused(lHandle, true);
    Sleep(40);
    const double fPaused = OAL_Source_GetElapsedTime(lHandle);
    Sleep(100);
    EXPECT_NEAR(OAL_Source_GetElapsedTime(lHandle), fPaused, 0.001);
    OAL_Source_SetPaused(lHandle, false);
    EXPECT_NEAR(fPaused + SecondsUntilDone(lHandle), 1.5, 0.2);
    OAL_Source_Stop(lHandle);
}

// Resuming music seeks before the source is started.
UTEST(StreamSourceReuse, SeekBeforeStart) {
    cSilentStream stream(3.0);
    const int lHandle = OAL_Stream_Play(OAL_FREE, &stream, 1, true);
    Sleep(40);
    OAL_Source_SetElapsedTime(lHandle, 0.5);
    Sleep(40);
    OAL_Source_SetElapsedTime(lHandle, 1.5);
    Sleep(60);
    EXPECT_NEAR(OAL_Source_GetElapsedTime(lHandle), 1.5, 0.01);
    OAL_Source_SetPaused(lHandle, false);
    EXPECT_NEAR(SecondsUntilDone(lHandle), 1.5, 0.2);
    OAL_Source_Stop(lHandle);
}

int main(int argc, const char* const argv[]) {
    // No sound card needed. Set before OpenAL Soft reads its configuration.
#ifdef _WIN32
    _putenv_s("ALSOFT_DRIVERS", "null");
#else
    setenv("ALSOFT_DRIVERS", "null", 1);
#endif
    cOAL_Init_Params params;
    params.msDeviceName = "";
    params.mlUpdateFreq = 100;
    params.mbUseHRTF = false;
    params.mlStreamingBufferSize = kBufferBytes;
    params.mlStreamingBufferCount = 4;
    if (OAL_Init(params) == false) return 1;
    const int lResult = utest_main(argc, argv);
    OAL_Close();
    return lResult;
}
