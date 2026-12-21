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

// The one translation unit that compiles the vendored single-header image
// codecs (HPL2/extern/stb, bcdec), plus the file helpers the bitmap
// loaders share. Files are always opened through cPlatform::OpenFile so wide
// paths work, so the stb stdio entry points are compiled out.

#include "impl/ImageCodecs.h"

#include "graphics/Bitmap.h"
#include "system/LowLevelSystem.h"
#include "system/Platform.h"
#include "system/String.h"

#include <algorithm>
#include <climits>
#include <cstdio>
#include <vector>

#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#define BCDEC_IMPLEMENTATION
#include <bcdec.h>

namespace hpl {

	bool ReadImageFile(const tWString& asFile, std::vector<unsigned char>& avData)
	{
		FILE* pFile = cPlatform::OpenFile(asFile, _W("rb"));
		if(pFile == NULL)
		{
			HPL_Error("System", false, "Could not open file %s for reading!", cString::To8Char(asFile).c_str());
			return false;
		}
		bool bOk = fseek(pFile, 0, SEEK_END) == 0;
		const long lSize = bOk ? ftell(pFile) : -1;
		bOk = bOk && lSize > 0 && lSize < INT_MAX && fseek(pFile, 0, SEEK_SET) == 0;
		if(bOk)
		{
			avData.resize((size_t)lSize);
			bOk = fread(avData.data(), 1, avData.size(), pFile) == avData.size();
		}
		fclose(pFile);
		if(bOk == false)
			HPL_Error("System", false, "Could not read file %s!", cString::To8Char(asFile).c_str());
		return bOk;
	}

	//-----------------------------------------------------------------------

	static void WriteToVector(void* apContext, void* apData, int alSize)
	{
		std::vector<unsigned char>* pOut = static_cast<std::vector<unsigned char>*>(apContext);
		const unsigned char* pBytes = static_cast<const unsigned char*>(apData);
		pOut->insert(pOut->end(), pBytes, pBytes + alSize);
	}

	bool EncodeImage(eImageFileType aType, const unsigned char* apPixels, int alWidth, int alHeight,
					 int alChannels, std::vector<unsigned char>& avOut)
	{
		avOut.clear();
		int lRet = 0;
		switch(aType)
		{
		case eImageFileType_Png:
			lRet = stbi_write_png_to_func(WriteToVector, &avOut, alWidth, alHeight, alChannels, apPixels, alWidth * alChannels);
			break;
		case eImageFileType_Jpg:
			lRet = stbi_write_jpg_to_func(WriteToVector, &avOut, alWidth, alHeight, alChannels, apPixels, 90);
			break;
		case eImageFileType_Tga:
			lRet = stbi_write_tga_to_func(WriteToVector, &avOut, alWidth, alHeight, alChannels, apPixels);
			break;
		case eImageFileType_Bmp:
			lRet = stbi_write_bmp_to_func(WriteToVector, &avOut, alWidth, alHeight, alChannels, apPixels);
			break;
		default:
			break;
		}
		return lRet != 0 && avOut.empty() == false;
	}

	eImageFileType ImageFileTypeFromName(const tWString& asFile)
	{
		tWString sExt = cString::ToLowerCaseW(cString::GetFileExtW(asFile));
		if(sExt == _W("png")) return eImageFileType_Png;
		if(sExt == _W("jpg") || sExt == _W("jpeg")) return eImageFileType_Jpg;
		if(sExt == _W("tga")) return eImageFileType_Tga;
		if(sExt == _W("bmp")) return eImageFileType_Bmp;
		return eImageFileType_Unknown;
	}

	//-----------------------------------------------------------------------

	bool SaveBitmapToFile(cBitmap* apBitmap, const tWString& asFile)
	{
		const eImageFileType type = ImageFileTypeFromName(asFile);
		if(type == eImageFileType_Unknown)
		{
			HPL_Error("System", false, "Filename %s has not a valid image extension!", cString::To8Char(asFile).c_str());
			return false;
		}

		// stb writes 1-4 8-bit channels in R,G,B,A order.
		int lChannels = 0;
		bool bSwapRB = false;
		switch(apBitmap->GetPixelFormat())
		{
		case ePixelFormat_Alpha:
		case ePixelFormat_Luminance:		lChannels = 1; break;
		case ePixelFormat_LuminanceAlpha:	lChannels = 2; break;
		case ePixelFormat_RGB:				lChannels = 3; break;
		case ePixelFormat_RGBA:				lChannels = 4; break;
		case ePixelFormat_BGR:				lChannels = 3; bSwapRB = true; break;
		case ePixelFormat_BGRA:				lChannels = 4; bSwapRB = true; break;
		default: break;
		}
		cBitmapData* pData = apBitmap->GetData(0, 0);
		const int lWidth = apBitmap->GetWidth(), lHeight = apBitmap->GetHeight();
		const size_t lBytes = (size_t)lWidth * lHeight * lChannels;
		if(lChannels == 0 || apBitmap->IsCompressed() || pData == NULL || pData->mpData == NULL ||
		   lWidth <= 0 || lHeight <= 0 || (size_t)pData->mlSize < lBytes)
		{
			HPL_Error("System", false, "Could not save image to '%s'! Pixel format of bitmap was not valid!", cString::To8Char(asFile).c_str());
			return false;
		}

		std::vector<unsigned char> vPixels(pData->mpData, pData->mpData + lBytes);
		if(bSwapRB)
		{
			for(size_t i = 0; i < lBytes; i += lChannels)
				std::swap(vPixels[i], vPixels[i + 2]);
		}

		std::vector<unsigned char> vEncoded;
		if(EncodeImage(type, vPixels.data(), lWidth, lHeight, lChannels, vEncoded) == false)
		{
			HPL_Error("System", false, "Error when saving image '%s' to file!", cString::To8Char(asFile).c_str());
			return false;
		}

		FILE* pFile = cPlatform::OpenFile(asFile, _W("wb"));
		if(pFile == NULL)
		{
			HPL_Error("System", false, "Could not open file %s for writing!", cString::To8Char(asFile).c_str());
			return false;
		}
		const bool bOk = fwrite(vEncoded.data(), 1, vEncoded.size(), pFile) == vEncoded.size();
		fclose(pFile);
		if(bOk == false)
			HPL_Error("System", false, "Error when saving image '%s' to file!", cString::To8Char(asFile).c_str());
		return bOk;
	}
}
