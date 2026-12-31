#ifndef _OAL_STREAM_H
#define _OAL_STREAM_H

#include "sound/CutoffFilter.h"
#include "OAL_AudioData.h"

#include <cstdint>
#include <deque>
#include <vector>

//-----------------------------------------------------------------------------------

class cOAL_Stream : public iOAL_AudioData
{
public:

	cOAL_Stream();
	virtual ~cOAL_Stream();

	/////////////////////////////////////

	void AddBoundSource(cOAL_Source* apSource) { if(apSource) mpBoundSource = apSource; }
	void RemoveBoundSource(cOAL_Source* apSource) { if(apSource && (apSource == mpBoundSource)) mpBoundSource = NULL; }

	void Update();

	void DoBuffering();

	virtual void Seek(float afWhere, bool abForceRebuffer=true)=0;
	virtual double GetTime()=0;

	inline bool IsLocked() { return mpBoundSource != NULL; }

	// Streaming Config stuff
	static inline void SetBufferCount(unsigned int alBufferCount)	{ if(alBufferCount >= 1) mlBufferCount = alBufferCount; } 
	static inline void SetBufferSize(unsigned int alBufferSize)		{ if(alBufferSize >= 1) mlBufferSize = alBufferSize; }
	
	static inline unsigned int GetBufferSize()			{ return mlBufferSize; }
	static inline unsigned int GetBufferCount()			{ return mlBufferCount; }

	/** Low and high pass over what is decoded from now on, in Hz; 0 is off. */
	void SetCutoffs(float afLowPass, float afHighPass) { mCutoff.SetCutoffs(afLowPass, afHighPass); }
	bool HasCutoffs() const { return mCutoff.IsActive(); }

	ALuint* GetOALBufferPointer() { return mvOALBufferIDs; }

	double GetProcessedBuffersTime() { return mfProcessedBuffersTime; }

	/** The alFrames frames up to alOffset, counted from the start of the queued buffers.
		Silence before the start. False if nothing is queued. */
	bool GetPlayedPCM(int alOffset, int alFrames, std::vector<int16_t>& avOut);

	bool HasBufferUnderrun();
	bool NeedsRebuffering() { return mbNeedsRebuffering; }

protected:
	virtual bool Stream(cOAL_Buffer* apDestBuffer)=0;

	void QueueBuffer(cOAL_Buffer* apBuffer);
	cOAL_Buffer* UnqueueBuffer();

	cOAL_Source* mpBoundSource;

	static unsigned int mlBufferCount;
	static unsigned int mlBufferSize;

	bool mbNeedsRebuffering;

	double mfProcessedBuffersTime;

	hpl::cCutoffFilter mCutoff;

	static constexpr int kHistoryFrames = 4096;
	std::deque<cOAL_Buffer*> mvQueued; // Oldest first, as in the source
	std::vector<int16_t> mvHistory; // The end of what was played before mvQueued

	char* mpPCMBuffer;
	ALuint* mvOALBufferIDs;
};

//-----------------------------------------------------------------------------------

#endif // _OAL_STREAM_H
