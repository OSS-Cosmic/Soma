#ifndef _OAL_BUFFER_H
#define _OAL_BUFFER_H

//----------------------------------------------------------------

#include "OAL_Types.h"
#include "OAL_LowLevelObject.h"
#include "OAL_AudioData.h"

#include <cstdint>
#include <vector>

class iOAL_AudioData;

//----------------------------------------------------------------

class cOAL_Buffer : public iOAL_LowLevelObject
{
public:
	cOAL_Buffer(iOAL_AudioData* apParent);
	~cOAL_Buffer();

	////////////////////////////////////
	// iOAL_LowLevelObject impl
	bool CreateLowLevelID();
	bool DestroyLowLevelID();

	void SaveObjectState(){}
	void RestoreObjectState(){}

	bool IsValidObject();

    bool Feed(ALvoid* apPCMData, int alDataSize, double afStartTime=0.0);
	double GetStartTime() { return mfStartTime; }
	double GetBufferTime() { return mfBufferTime; }
	/** What was fed last, interleaved. Only kept for streams. */
	const std::vector<int16_t>& GetPCM() const { return mvPCM; }

protected:
	iOAL_AudioData* mpParent;
	double mfStartTime;
	double mfBufferTime;
	std::vector<int16_t> mvPCM;
};

#endif // _OAL_BUFFER_H
