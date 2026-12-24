#ifndef HPL_LIPSYNC_H
#define HPL_LIPSYNC_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace hpl {

	/**
	 * Lipsync track of one voice file (retail SOMA iLipsyncResult, ".anno" files).
	 *
	 * A track is a list of short articulations, each a weighted mix of phonemes. The
	 * phonemes are shown with viseme (mouth shape) animations; a character has 17, 12 or
	 * 9 of them. Free of engine dependencies so that it can be unit tested.
	 */
	class cLipsync
	{
	public:
		static constexpr int kMaxVisemes = 17;
		static constexpr int kMaxPhonemesPerArticulation = 10;

		/**
		 * Parses the contents of an .anno file. Only the first half of a file is encrypted.
		 * On failure the track is left empty and asError, if set, says why.
		 */
		bool Load(std::vector<uint8_t> avData, std::string *apError = nullptr);

		void Clear() { mvArticulations.clear(); }
		bool IsEmpty() const { return mvArticulations.empty(); }

		/** Length in seconds: the end of the last articulation. */
		float GetTotalLength() const { return mvArticulations.empty() ? 0.0f : mvArticulations.back().mfEnd; }

		/**
		 * Weight of every viseme at a time in seconds, blended towards the next articulation.
		 * \param alVisemeNum size of the character's viseme set: 17, 12 or 9
		 * \param apWeights alVisemeNum floats, all are written
		 */
		void GetVisemeWeights(float afTime, int alVisemeNum, float *apWeights) const;

		/** Index of a phoneme name ("AA", "b"), or -1 for silence ("x") and unknown names. */
		static int GetPhoneme(const std::string& asName);

		/** 0-based viseme of a phoneme. Silence is the last viseme of a set. */
		static int GetViseme(int alPhoneme, int alVisemeNum);

	private:
		struct cConstituent { int mlPhoneme; float mfWeight; };
		struct cArticulation
		{
			float mfStart, mfEnd;
			std::vector<cConstituent> mvConstituents;
		};

		std::vector<cArticulation> mvArticulations;
	};

};
#endif // HPL_LIPSYNC_H
