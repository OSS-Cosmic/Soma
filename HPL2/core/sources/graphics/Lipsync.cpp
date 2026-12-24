#include "graphics/Lipsync.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace hpl {

	namespace
	{
		constexpr uint32_t kMagic = 0x414E4E4F; // "ANNO"
		constexpr uint32_t kVersion = 0;
		constexpr uint32_t kKey[4] = {0x8F812A90, 0x71823FAD, 0x0317FAB7, 0xC3856AA5};

		// Order of retail ePhoneme.
		const char* const kPhonemes[] = {
			"AA","AE","AH","AO","AW","AY","EY","EH","IY","IH","OW","OY","UW","UH","l","r","ER","w","y","b",
			"CH","d","DH","f","g","h","j","k","m","n","NG","p","SH","s","t","TH","v","z","ZH"};
		constexpr int kPhonemeNum = (int)std::size(kPhonemes);

		// Retail cActorAnimController::GetPhonemeToVisemes.
		const int kVisemes17[] = {0,5,1,2,3,6,7,5,8,6,3,4,4,4,10,9,9,11,8,12,14,13,13,15,13,1,14,13,12,13,13,12,14,13,13,13,15,13,13};
		const int kVisemes12[] = {0,2,0,1,1,2,3,2,3,2,1,1,1,1,5,4,4,6,3,7,9,8,8,10,8,0,9,8,7,8,8,7,9,8,8,8,10,8,9};
		const int kVisemes9[]  = {0,2,0,1,1,2,3,2,3,2,1,1,1,1,5,4,4,6,3,8,6,7,7,8,7,0,6,7,8,7,7,8,6,7,7,7,8,7,6};
		static_assert(std::size(kVisemes17)==kPhonemeNum && std::size(kVisemes12)==kPhonemeNum && std::size(kVisemes9)==kPhonemeNum,
					  "One viseme per phoneme");

		uint32_t ReadU32(const uint8_t *apData)
		{
			return (uint32_t)apData[0] | (uint32_t)apData[1]<<8 | (uint32_t)apData[2]<<16 | (uint32_t)apData[3]<<24;
		}

		void WriteU32(uint8_t *apData, uint32_t alX)
		{
			for(int i=0; i<4; ++i) apData[i] = (uint8_t)(alX >> (8*i));
		}

		// TEA. Retail counts blocks of 8 bytes but steps through them as 4 byte words,
		// so only the first half of a file is encrypted.
		void Decrypt(std::vector<uint8_t>& avData)
		{
			for(size_t word=0; word < avData.size()/8; word+=2)
			{
				uint8_t *pBlock = &avData[word*4];
				uint32_t v0 = ReadU32(pBlock), v1 = ReadU32(pBlock+4);
				uint32_t lSum = 0xC6EF3720;
				for(int i=0; i<32; ++i)
				{
					v1 -= ((v0<<4) + kKey[2]) ^ (v0 + lSum) ^ ((v0>>5) + kKey[3]);
					v0 -= ((v1<<4) + kKey[0]) ^ (v1 + lSum) ^ ((v1>>5) + kKey[1]);
					lSum -= 0x9E3779B9;
				}
				WriteU32(pBlock, v0);
				WriteU32(pBlock+4, v1);
			}
		}
	}

	//-----------------------------------------------------------------------

	bool cLipsync::Load(std::vector<uint8_t> avData, std::string *apError)
	{
		Clear();
		auto Fail = [&](const char *apReason)
		{
			Clear();
			if(apError) *apError = apReason;
			return false;
		};

		if(avData.size() < 12) return Fail("file too small");
		// Retail only decrypts files padded to whole blocks.
		if(avData.size() % 8 == 0) Decrypt(avData);

		if(ReadU32(&avData[0]) != kMagic) return Fail("wrong magic number");
		if(ReadU32(&avData[4]) != kVersion) return Fail("unsupported version");
		const uint32_t lCount = ReadU32(&avData[8]);

		size_t lPos = 12;
		auto Left = [&]() { return avData.size() - lPos; };
		if(lCount > Left() / 12) return Fail("truncated");

		mvArticulations.reserve(lCount);
		for(uint32_t i=0; i<lCount; ++i)
		{
			if(Left() < 12) return Fail("truncated");
			const int32_t lStart = (int32_t)ReadU32(&avData[lPos]);
			const int32_t lEnd = (int32_t)ReadU32(&avData[lPos+4]);
			const uint32_t lNum = ReadU32(&avData[lPos+8]);
			lPos += 12;

			if(lNum > (uint32_t)kMaxPhonemesPerArticulation) return Fail("too many phonemes in an articulation");
			if(lEnd < lStart || (i > 0 && lStart / 1000.0f < mvArticulations.back().mfStart)) return Fail("articulations out of order");
			if(Left() < lNum * 7) return Fail("truncated");

			cArticulation articulation;
			articulation.mfStart = lStart / 1000.0f;
			articulation.mfEnd = lEnd / 1000.0f;
			for(uint32_t j=0; j<lNum; ++j, lPos += 7)
			{
				const char *pName = reinterpret_cast<const char*>(&avData[lPos]);
				size_t lLength = 0;
				while(lLength < 3 && pName[lLength] != 0) ++lLength;

				const uint32_t lBits = ReadU32(&avData[lPos+3]);
				float fWeight;
				std::memcpy(&fWeight, &lBits, sizeof(fWeight));
				if(std::isfinite(fWeight)==false) return Fail("invalid weight");

				articulation.mvConstituents.push_back({GetPhoneme(std::string(pName, lLength)), fWeight});
			}
			mvArticulations.push_back(std::move(articulation));
		}
		return true;
	}

	//-----------------------------------------------------------------------

	void cLipsync::GetVisemeWeights(float afTime, int alVisemeNum, float *apWeights) const
	{
		std::fill(apWeights, apWeights + alVisemeNum, 0.0f);
		if(mvArticulations.empty()) return;

		auto it = std::upper_bound(mvArticulations.begin(), mvArticulations.end(), afTime,
								   [](float afT, const cArticulation& aX){ return afT < aX.mfStart; });
		const size_t lA = it == mvArticulations.begin() ? 0 : (size_t)(it - mvArticulations.begin()) - 1;
		const size_t lB = std::min(lA + 1, mvArticulations.size() - 1);
		const cArticulation& a = mvArticulations[lA];

		const float fLength = a.mfEnd - a.mfStart;
		const float fT = fLength > 0 ? std::min(std::max((afTime - a.mfStart) / fLength, 0.0f), 1.0f) : 1.0f;

		auto Add = [&](const cArticulation& aX, float afMul)
		{
			for(const cConstituent& c : aX.mvConstituents)
				apWeights[GetViseme(c.mlPhoneme, alVisemeNum)] += c.mfWeight * afMul;
		};
		Add(a, 1.0f - fT);
		Add(mvArticulations[lB], fT);

		for(int i=0; i<alVisemeNum; ++i) apWeights[i] = std::min(std::max(apWeights[i], 0.0f), 2.0f);
	}

	//-----------------------------------------------------------------------

	int cLipsync::GetPhoneme(const std::string& asName)
	{
		// Case matters: vowels and digraphs are upper case, single consonants lower case.
		for(int i=0; i<kPhonemeNum; ++i)
			if(asName == kPhonemes[i]) return i;
		return -1;
	}

	int cLipsync::GetViseme(int alPhoneme, int alVisemeNum)
	{
		if(alPhoneme < 0 || alPhoneme >= kPhonemeNum) return alVisemeNum - 1;
		if(alVisemeNum == 17) return kVisemes17[alPhoneme];
		if(alVisemeNum == 12) return kVisemes12[alPhoneme];
		return kVisemes9[alPhoneme];
	}

};
