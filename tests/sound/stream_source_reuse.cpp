// A stream is attached to a paused source and started later (cSoundEntry). The
// source has often played something before: the stream must still start at its
// beginning, however often the streaming thread runs in between.

#include "OpenAL/OAL_Funcs.h"
#include "OpenAL/OAL_Buffer.h"
#include "OpenAL/OAL_Stream.h"
#include "utest.h"

#include <algorithm>
#include <chrono>
#include <cmath>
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
    virtual void Fill(int16_t* apData, long alFrames) { std::fill_n(apData, alFrames, (int16_t)0); }

    bool Stream(cOAL_Buffer* apDest) override {
        long lWanted = kBufferBytes / 2;
        if (mCutoff.IsActive()) lWanted = kRate / 20; // Shorter, as cOAL_OggStream does
        const long lCount = std::min(lWanted, mlSamples - mlPos);
        if (lCount <= 0) {
            mbEOF = true;
            return false;
        }
        Fill((int16_t*)mpPCMBuffer, lCount);
        apDest->Feed(mpPCMBuffer, (int)lCount * 2, GetTime());
        mlPos += lCount;
        return true;
    }

private:
    long mlPos = 0;
};

// Tones of one second each, in whole bands of the spectrum (375 Hz steps): 2, 6, 10, 14, 18 ...
class cToneStream : public cSilentStream {
public:
    explicit cToneStream(double afSeconds) : cSilentStream(afSeconds) {}
    static int GetBand(double afTime) { return 2 + 4 * (int)afTime; }

protected:
    void Fill(int16_t* apData, long alFrames) override {
        const double fStart = GetTime();
        for (long i = 0; i < alFrames; ++i) {
            const double t = fStart + (double)i / kRate;
            apData[i] = (int16_t)(16000 * std::sin(2 * 3.14159265358979 * 375 * GetBand(t) * t));
        }
    }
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

// The bars on screens: the spectrum is that of the sound at the position that is
// heard, not of what is decoded (up to 1 s ahead here).
static void ExpectTone(int* utest_result, int alHandle, bool abHeard = true) {
    std::vector<float> bands;
    const double fBefore = OAL_Source_GetElapsedTime(alHandle);
    ASSERT_TRUE(OAL_Source_GetAverageSpectrum(alHandle, 64, bands));
    const double fAfter = OAL_Source_GetElapsedTime(alHandle);
    ASSERT_EQ(bands.size(), (size_t)64);
    const int lLoudest = (int)(std::max_element(bands.begin(), bands.end()) - bands.begin());
    if (!abHeard) {
        EXPECT_EQ(bands[lLoudest], 0.0f);
        return;
    }
    // Both tones are in the window for a moment when they change
    if (cToneStream::GetBand(fBefore - 0.03) != cToneStream::GetBand(fAfter + 0.03)) return;
    EXPECT_EQ(lLoudest, cToneStream::GetBand(fBefore));
    // Measured with the original game's FMOD, which also loses a little when it resamples
    const float kFmod[] = {0.6097f, 0.6051f, 0.5960f, 0.5824f, 0.5647f};
    if (fBefore < 5) EXPECT_NEAR(bands[lLoudest], kFmod[(int)fBefore], 0.002f);
}

UTEST(StreamSpectrum, FollowsTheSound) {
    cToneStream stream(4.0);
    const int lHandle = OAL_Stream_Play(OAL_FREE, &stream, 0.1f, true); // Volume has no part in it
    Sleep(60);
    ExpectTone(utest_result, lHandle, false); // Not started
    OAL_Source_SetPaused(lHandle, false);
    int lChecks = 0;
    for (Sleep(40); OAL_Source_IsPlaying(lHandle) && OAL_Source_GetElapsedTime(lHandle) < 3.8; Sleep(7), ++lChecks)
        ExpectTone(utest_result, lHandle);
    EXPECT_GT(lChecks, 50);
    OAL_Source_Stop(lHandle);
    std::vector<float> bands;
    EXPECT_FALSE(OAL_Source_GetAverageSpectrum(lHandle, 64, bands));
}

UTEST(StreamSpectrum, AfterSeek) {
    cToneStream stream(6.0);
    const int lHandle = OAL_Stream_Play(OAL_FREE, &stream, 1, false);
    Sleep(300);
    OAL_Source_SetElapsedTime(lHandle, 4.2);
    Sleep(150);
    EXPECT_NEAR(OAL_Source_GetElapsedTime(lHandle), 4.35, 0.1);
    ExpectTone(utest_result, lHandle);
    OAL_Source_Stop(lHandle);
}

UTEST(StreamSpectrum, Looping) {
    cToneStream stream(1.5);
    const int lHandle = OAL_Stream_Play(OAL_FREE, &stream, 1, true);
    OAL_Source_SetLoop(lHandle, true);
    OAL_Source_SetPaused(lHandle, false);
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(3300)) {
        Sleep(20);
        const double fTime = OAL_Source_GetElapsedTime(lHandle);
        if (fTime > 0.05 && fTime < 1.45) ExpectTone(utest_result, lHandle);
    }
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
