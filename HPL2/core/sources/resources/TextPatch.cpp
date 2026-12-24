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

#include "resources/TextPatch.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace hpl {

	//-----------------------------------------------------------------------

	namespace {

		const char* const kPatchMagic = "# mapdelta-text-patch";
		const int kPatchVersion = 1;
		const char* const kNoNewlineMarker = "\\ No newline at end of file";

		struct cTextHunk
		{
			size_t mlStart;	// 0-based line in the base text
			tStringVec mvOld;
			tStringVec mvNew;
		};

		bool StartsWith(const tString& asText, const char* apPrefix)
		{
			return asText.compare(0, strlen(apPrefix), apPrefix)==0;
		}

		// Splits after each '\n' only; lines keep their terminators.
		tStringVec SplitLines(const tString& asText)
		{
			tStringVec vLines;
			size_t lPos =0;
			while(lPos < asText.size())
			{
				size_t lEnd = asText.find('\n', lPos);
				lEnd = lEnd == tString::npos ? asText.size() : lEnd + 1;
				vLines.push_back(asText.substr(lPos, lEnd - lPos));
				lPos = lEnd;
			}
			return vLines;
		}

		uint32_t RotateRight(uint32_t alX, int alN) { return (alX >> alN) | (alX << (32 - alN)); }
	}

	//-----------------------------------------------------------------------

	tString GetSha256Hex(const tString& asData)
	{
		static const uint32_t vK[64] = {
			0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
			0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
			0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
			0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
			0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
			0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
			0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
			0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
		uint32_t vState[8] = {
			0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};

		tString sData = asData;
		const uint64_t lBits = (uint64_t)asData.size() * 8;
		sData += (char)0x80;
		while(sData.size() % 64 != 56) sData += (char)0;
		for(int i=7; i>=0; --i) sData += (char)(lBits >> (i * 8));

		for(size_t lBlock=0; lBlock < sData.size(); lBlock += 64)
		{
			const unsigned char* pBlock = reinterpret_cast<const unsigned char*>(sData.data()) + lBlock;
			uint32_t vW[64];
			for(int i=0; i<16; ++i)
				vW[i] = (uint32_t)pBlock[i*4] << 24 | (uint32_t)pBlock[i*4+1] << 16 |
						(uint32_t)pBlock[i*4+2] << 8 | (uint32_t)pBlock[i*4+3];
			for(int i=16; i<64; ++i)
			{
				uint32_t lS0 = RotateRight(vW[i-15],7) ^ RotateRight(vW[i-15],18) ^ (vW[i-15] >> 3);
				uint32_t lS1 = RotateRight(vW[i-2],17) ^ RotateRight(vW[i-2],19) ^ (vW[i-2] >> 10);
				vW[i] = vW[i-16] + lS0 + vW[i-7] + lS1;
			}

			uint32_t v[8];
			memcpy(v, vState, sizeof(v));
			for(int i=0; i<64; ++i)
			{
				uint32_t lS1 = RotateRight(v[4],6) ^ RotateRight(v[4],11) ^ RotateRight(v[4],25);
				uint32_t lT1 = v[7] + lS1 + ((v[4] & v[5]) ^ (~v[4] & v[6])) + vK[i] + vW[i];
				uint32_t lS0 = RotateRight(v[0],2) ^ RotateRight(v[0],13) ^ RotateRight(v[0],22);
				uint32_t lT2 = lS0 + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
				for(int j=7; j>0; --j) v[j] = v[j-1];
				v[4] += lT1;
				v[0] = lT1 + lT2;
			}
			for(int i=0; i<8; ++i) vState[i] += v[i];
		}

		char vHex[65];
		for(int i=0; i<8; ++i) snprintf(vHex + i*8, 9, "%08x", (unsigned int)vState[i]);
		return tString(vHex, 64);
	}

	//-----------------------------------------------------------------------

	eTextPatchResult ApplyTextPatch(const tString& asPatch, tString& asText, tString& asError)
	{
		tStringVec vPatch = SplitLines(asPatch);
		for(size_t i=0; i<vPatch.size(); ++i)
			if(vPatch[i][vPatch[i].size()-1] == '\n') vPatch[i].erase(vPatch[i].size()-1);

		////////////////////////////////////
		// Header
		int lVersion =0;
		if(vPatch.empty() || StartsWith(vPatch[0], kPatchMagic)==false ||
			sscanf(vPatch[0].c_str() + strlen(kPatchMagic), "%d", &lVersion) != 1)
		{
			asError = "not a text patch";
			return eTextPatchResult_Error;
		}
		if(lVersion != kPatchVersion)
		{
			asError = "unsupported patch version";
			return eTextPatchResult_Error;
		}

		tString sEol, sBaseHash, sResultHash;
		size_t lLine =1;
		for(; lLine < vPatch.size() && StartsWith(vPatch[lLine], "# "); ++lLine)
		{
			const tString& sLine = vPatch[lLine];
			if(StartsWith(sLine, "# eol "))					sEol = sLine.substr(6);
			else if(StartsWith(sLine, "# base-sha256 "))	sBaseHash = sLine.substr(14);
			else if(StartsWith(sLine, "# result-sha256 "))	sResultHash = sLine.substr(16);
		}
		if(sBaseHash.size() != 64 || sResultHash.size() != 64)
		{
			asError = "missing or damaged checksums";
			return eTextPatchResult_Error;
		}

		const tString sTextHash = GetSha256Hex(asText);
		if(sTextHash == sResultHash) return eTextPatchResult_AlreadyApplied;
		if(sTextHash != sBaseHash) return eTextPatchResult_OtherBase;

		////////////////////////////////////
		// Hunks
		const tString sTerminator = sEol == "crlf" ? "\r\n" : "\n";
		std::vector<cTextHunk> vHunks;
		char lLastKind =0;
		for(; lLine < vPatch.size(); ++lLine)
		{
			const tString& sLine = vPatch[lLine];
			const char lKind = sLine.empty() ? 0 : sLine[0];
			if(StartsWith(sLine, "@@"))
			{
				unsigned int lStart, lOldCount, lNewStart, lNewCount;
				if(sscanf(sLine.c_str(), "@@ -%u,%u +%u,%u @@", &lStart, &lOldCount, &lNewStart, &lNewCount) != 4 || lStart ==0)
				{
					asError = "malformed hunk header '" + sLine + "'";
					return eTextPatchResult_Error;
				}
				vHunks.push_back(cTextHunk());
				vHunks.back().mlStart = lStart - 1;
				lLastKind =0;
			}
			else if(vHunks.empty())
			{
				if(StartsWith(sLine, "--- ")==false && StartsWith(sLine, "+++ ")==false)
				{
					asError = "unexpected line before the first hunk";
					return eTextPatchResult_Error;
				}
			}
			else if(sLine == kNoNewlineMarker && lLastKind != 0)
			{
				// Belongs to the line just read: take its terminator back off.
				cTextHunk& hunk = vHunks.back();
				if(lLastKind != '+') hunk.mvOld.back().resize(hunk.mvOld.back().size() - sTerminator.size());
				if(lLastKind != '-') hunk.mvNew.back().resize(hunk.mvNew.back().size() - sTerminator.size());
				lLastKind =0;
			}
			else if(lKind == ' ' || lKind == '-' || lKind == '+')
			{
				const tString sText = sLine.substr(1) + sTerminator;
				if(lKind != '+') vHunks.back().mvOld.push_back(sText);
				if(lKind != '-') vHunks.back().mvNew.push_back(sText);
				lLastKind = lKind;
			}
			else
			{
				asError = "malformed patch line '" + sLine + "'";
				return eTextPatchResult_Error;
			}
		}

		////////////////////////////////////
		// Apply. The base is byte for byte the one the patch was made from, so
		// every hunk must sit exactly where it says.
		const tStringVec vLines = SplitLines(asText);
		tString sResult;
		sResult.reserve(asText.size() + asPatch.size());
		size_t lCursor =0;
		for(size_t i=0; i<vHunks.size(); ++i)
		{
			const cTextHunk& hunk = vHunks[i];
			bool bFits = hunk.mlStart >= lCursor && hunk.mlStart + hunk.mvOld.size() <= vLines.size();
			for(size_t j=0; bFits && j<hunk.mvOld.size(); ++j)
				bFits = vLines[hunk.mlStart + j] == hunk.mvOld[j];
			if(bFits==false)
			{
				asError = "hunk at line " + std::to_string(hunk.mlStart + 1) + " does not match the script";
				return eTextPatchResult_Error;
			}

			for(; lCursor < hunk.mlStart; ++lCursor) sResult += vLines[lCursor];
			for(size_t j=0; j<hunk.mvNew.size(); ++j) sResult += hunk.mvNew[j];
			lCursor += hunk.mvOld.size();
		}
		for(; lCursor < vLines.size(); ++lCursor) sResult += vLines[lCursor];

		if(GetSha256Hex(sResult) != sResultHash)
		{
			asError = "the patched script does not match the patch's checksum";
			return eTextPatchResult_Error;
		}

		asText.swap(sResult);
		return eTextPatchResult_Applied;
	}

	//-----------------------------------------------------------------------

}
