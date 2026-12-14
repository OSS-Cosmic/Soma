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

#include "impl/BitmapLoaderDevilDDS.h"

#include "graphics/Bitmap.h"
#include "system/LowLevelSystem.h"
#include "system/String.h"
#include "system/Platform.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace hpl {

	//-----------------------------------------------------------------------

	// DevIL only knows luminance and alpha-pixel DDS layouts: a plain
	// DDPF_ALPHA (A8) file falls through to an all-black RGB image. SOMA ships
	// font pages in that format, so read them here. Returns NULL for anything
	// else, which then goes through DevIL as before.
	static cBitmap* LoadAlphaOnlyDds(const tWString& asFile)
	{
		FILE* pFile = cPlatform::OpenFile(asFile, _W("rb"));
		if(pFile == NULL) return NULL;

		unsigned char vHeader[128];
		if(fread(vHeader, 1, sizeof(vHeader), pFile) != sizeof(vHeader) ||
		   vHeader[0] != 'D' || vHeader[1] != 'D' || vHeader[2] != 'S' || vHeader[3] != ' ')
		{
			fclose(pFile);
			return NULL;
		}
		auto ReadU32 = [&](int alOffset) {
			return (unsigned int)vHeader[alOffset] | ((unsigned int)vHeader[alOffset + 1] << 8) |
				   ((unsigned int)vHeader[alOffset + 2] << 16) | ((unsigned int)vHeader[alOffset + 3] << 24);
		};
		const unsigned int kDDSD_MIPMAPCOUNT = 0x20000;
		const unsigned int kDDPF_ALPHA = 0x2, kDDPF_FOURCC = 0x4, kDDPF_RGB = 0x40, kDDPF_LUMINANCE = 0x20000;

		unsigned int lFlags = ReadU32(8);
		int lHeight = (int)ReadU32(12);
		int lWidth = (int)ReadU32(16);
		unsigned int lMipCount = ReadU32(28);
		unsigned int lPfFlags = ReadU32(80);
		unsigned int lBitCount = ReadU32(88);
		unsigned int lCaps2 = ReadU32(112);

		bool bAlphaOnly = (lPfFlags & kDDPF_ALPHA) && !(lPfFlags & (kDDPF_FOURCC | kDDPF_RGB | kDDPF_LUMINANCE)) &&
						  lBitCount == 8 && lCaps2 == 0 && lWidth > 0 && lHeight > 0 && lWidth <= 16384 && lHeight <= 16384;
		if(bAlphaOnly == false)
		{
			fclose(pFile);
			return NULL;
		}

		int lMips = (lFlags & kDDSD_MIPMAPCOUNT) ? std::max(1u, lMipCount) : 1;
		std::vector<std::vector<unsigned char> > vLevels;
		for(int m = 0; m < lMips; ++m)
		{
			int lW = std::max(1, lWidth >> m), lH = std::max(1, lHeight >> m);
			std::vector<unsigned char> vData((size_t)lW * lH);
			if(fread(vData.data(), 1, vData.size(), pFile) != vData.size()) break;
			vLevels.push_back(std::move(vData));
			if(lW == 1 && lH == 1) break;
		}
		fclose(pFile);
		if(vLevels.empty()) return NULL;

		cBitmap* pBitmap = hplNew(cBitmap, ());
		if(vLevels.size() > 1) pBitmap->SetUpData(1, (int)vLevels.size());
		pBitmap->SetSize(cVector3l(lWidth, lHeight, 1));
		pBitmap->SetPixelFormat(ePixelFormat_Alpha);
		pBitmap->SetBytesPerPixel(1);
		pBitmap->SetIsCompressed(false);
		for(size_t m = 0; m < vLevels.size(); ++m)
			pBitmap->GetData(0, (int)m)->SetData(vLevels[m].data(), (int)vLevels[m].size());
		return pBitmap;
	}

	//-----------------------------------------------------------------------

	// Two-channel BC5 DDS ('ATI2' and 'BC5U' fourCC). SOMA ships its tangent
	// normal maps this way. DevIL rejects 'BC5U' outright (PF_UNKNOWN, so those
	// materials lost their normal map) and decompresses 'ATI2' to RGB8 (4x VRAM).
	// Read both as raw blocks and keep them compressed as ePixelFormat_BC5. The
	// shader rebuilds Z (kMaterialFlagNormalMapBC5). Block order, measured on
	// shipped content for both fourCCs: first BC4 block = Y, second = X, so a
	// sampled texel holds Y in .r and X in .g. Returns NULL for anything else.
	static cBitmap* LoadBC5Dds(const tWString& asFile)
	{
		FILE* pFile = cPlatform::OpenFile(asFile, _W("rb"));
		if(pFile == NULL) return NULL;

		unsigned char vHeader[128];
		if(fread(vHeader, 1, sizeof(vHeader), pFile) != sizeof(vHeader) ||
		   vHeader[0] != 'D' || vHeader[1] != 'D' || vHeader[2] != 'S' || vHeader[3] != ' ')
		{
			fclose(pFile);
			return NULL;
		}
		auto ReadU32 = [&](int alOffset) {
			return (unsigned int)vHeader[alOffset] | ((unsigned int)vHeader[alOffset + 1] << 8) |
				   ((unsigned int)vHeader[alOffset + 2] << 16) | ((unsigned int)vHeader[alOffset + 3] << 24);
		};
		const unsigned int kDDSD_MIPMAPCOUNT = 0x20000;
		const unsigned int kDDPF_FOURCC = 0x4;
		const unsigned int kDDSCAPS2_CUBEMAP = 0x200, kDDSCAPS2_VOLUME = 0x200000;

		unsigned int lFlags = ReadU32(8);
		int lHeight = (int)ReadU32(12);
		int lWidth = (int)ReadU32(16);
		unsigned int lMipCount = ReadU32(28);
		unsigned int lPfFlags = ReadU32(80);
		const unsigned char* pFourCC = &vHeader[84];
		unsigned int lCaps2 = ReadU32(112);

		bool bIsBC5 = (lPfFlags & kDDPF_FOURCC) &&
					  (memcmp(pFourCC, "ATI2", 4) == 0 || memcmp(pFourCC, "BC5U", 4) == 0);
		if(bIsBC5 == false || (lCaps2 & (kDDSCAPS2_CUBEMAP | kDDSCAPS2_VOLUME)) ||
		   lWidth <= 0 || lHeight <= 0 || lWidth > 16384 || lHeight > 16384)
		{
			fclose(pFile);
			return NULL;
		}

		int lMips = (lFlags & kDDSD_MIPMAPCOUNT) ? (int)std::max(1u, lMipCount) : 1;
		std::vector<std::vector<unsigned char> > vLevels;
		for(int m = 0; m < lMips; ++m)
		{
			int lW = std::max(1, lWidth >> m), lH = std::max(1, lHeight >> m);
			size_t lSize = (size_t)((lW + 3) / 4) * (size_t)((lH + 3) / 4) * 16;
			std::vector<unsigned char> vData(lSize);
			if(fread(vData.data(), 1, vData.size(), pFile) != vData.size()) break;
			vLevels.push_back(std::move(vData));
			if(lW == 1 && lH == 1) break;
		}
		fclose(pFile);
		if(vLevels.empty()) return NULL;

		cBitmap* pBitmap = hplNew(cBitmap, ());
		if(vLevels.size() > 1) pBitmap->SetUpData(1, (int)vLevels.size());
		pBitmap->SetSize(cVector3l(lWidth, lHeight, 1));
		pBitmap->SetPixelFormat(ePixelFormat_BC5);
		pBitmap->SetBytesPerPixel(1);
		pBitmap->SetIsCompressed(true);
		for(size_t m = 0; m < vLevels.size(); ++m)
			pBitmap->GetData(0, (int)m)->SetData(vLevels[m].data(), (int)vLevels[m].size());
		return pBitmap;
	}

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cBitmapLoaderDevilDDS::cBitmapLoaderDevilDDS() : iBitmapLoaderDevil()
	{
		AddSupportedExtension("dds");
	}
	
	cBitmapLoaderDevilDDS::~cBitmapLoaderDevilDDS()
	{
		
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------
	
	cBitmap* cBitmapLoaderDevilDDS::LoadBitmap(const tWString& asFile, tBitmapLoadFlag aFlags)
	{
		if(cBitmap* pAlphaBitmap = LoadAlphaOnlyDds(asFile)) return pAlphaBitmap;
		if((aFlags & eBitmapLoadFlag_ForceNoCompression) == 0)
		{
			if(cBitmap* pBC5Bitmap = LoadBC5Dds(asFile)) return pBC5Bitmap;
		}

		Initialize();

		//create image id
		unsigned int lImageId;
		ilGenImages(1,&lImageId);

		//Bind image
		ilBindImage(lImageId);

		//Make sure compressed data is kept
		ilSetInteger(IL_KEEP_DXTC_DATA, IL_TRUE);

		//Try and load the file.
		if(LoadDevilImageW(asFile)==false)
		{
			ilDeleteImages(1,&lImageId);
			return NULL;
		}

		cBitmap *pBitmap = hplNew(cBitmap, () );

		////////////////////////////////////////
		//Get main image properties
		int lNumOfImages = ilGetInteger(IL_NUM_IMAGES) + 1; //Returns number of images - 1, so need to add 1
		int lNumOfMipMaps = ilGetInteger(IL_NUM_MIPMAPS) + 1; //We count first image as mimap too, so add 1
		int lCubeFlags = ilGetInteger(IL_IMAGE_CUBEFLAGS);
		bool useFacesInsteadOfImages = false;

		if (lCubeFlags != 0 && lNumOfImages != 6)
		{
			lNumOfImages = ilGetInteger(IL_NUM_FACES) + 1;
			if (lNumOfImages > 1)
				useFacesInsteadOfImages = true;
			else
				lNumOfImages = 6;
		}

		//No need to setup if only one image and mipmap, data is already setup for that.
		if(lNumOfImages > 1 || lNumOfMipMaps > 1)
		{
			pBitmap->SetUpData(lNumOfImages, lNumOfMipMaps);
		}

		//Fet the size of image,
		cVector3l vSize;
		vSize.x = ilGetInteger(IL_IMAGE_WIDTH);
		vSize.y = ilGetInteger(IL_IMAGE_HEIGHT);
		vSize.z = ilGetInteger(IL_IMAGE_DEPTH);
		pBitmap->SetSize(vSize);

		//Det properties on the pixel data
		int lBytesPerPixel = ilGetInteger(IL_IMAGE_BYTES_PER_PIXEL);
		ePixelFormat pixelFormat = DevilPixelFormatToHPL(ilGetInteger(IL_IMAGE_FORMAT));

		//Get the compression format used (if any)
		int lDXTFormat = ilGetInteger( IL_DXTC_DATA_FORMAT );

		/*Log("Image: %s\n",cString::To8Char(asFile).c_str());
		Log(" Number of mipmaps: %d\n",lNumOfMipMaps);
		Log(" Number of image: %d\n",lNumOfImages);
		Log(" Compression: %d\n",lDXTFormat != IL_DXT_NO_COMP);*/

		//////////////////////////////////////////////////
		// Load compressed image
		if(	lDXTFormat != IL_DXT_NO_COMP && // (legacy GL checked DXTC caps here) &&
			(aFlags & eBitmapLoadFlag_ForceNoCompression)==0 )
		{
			ePixelFormat compressedPixelFormat = GetPixelFormatFromILDXT(lDXTFormat);
			pBitmap->SetBytesPerPixel(lBytesPerPixel);
			pBitmap->SetIsCompressed(true);
			pBitmap->SetPixelFormat(compressedPixelFormat);

			for(int image=0; image< lNumOfImages; ++image)
			for(int mip=0; mip< lNumOfMipMaps; ++mip)
			{
				if(lNumOfImages > 1 || lNumOfMipMaps > 1)
				{
					ilBindImage(lImageId); // For some reason this is needed....
					if (lNumOfImages > 1)
					{
						if (useFacesInsteadOfImages)
							ilActiveFace(image);
						else
							ilActiveImage(image);
					}
					if(lNumOfMipMaps > 1)
						ilActiveMipmap(mip);
				}

				cBitmapData *pImage = pBitmap->GetData(image,mip);

				int lSize = ilGetDXTCData(NULL, 0, lDXTFormat);
				pImage->mlSize = lSize;
				pImage->mpData = hplNewArray(unsigned char,lSize);

				ilGetDXTCData(pImage->mpData, lSize, lDXTFormat);

				//int format = ilGetInteger( IL_DXTC_DATA_FORMAT );
				//Log("  %d bounds: %dx%d size: %d\n",mip,ilGetInteger(IL_IMAGE_WIDTH),ilGetInteger(IL_IMAGE_HEIGHT),lSize);

			}
		}
		//////////////////////////////////////////////////
		// Load uncompressed image
		else
		{
			pBitmap->SetBytesPerPixel(lBytesPerPixel);
			pBitmap->SetIsCompressed(false);
			pBitmap->SetPixelFormat(pixelFormat);

			for(int image=0; image< lNumOfImages; ++image)
			for(int mip=0; mip< lNumOfMipMaps; ++mip)
			{
				if(lNumOfImages > 1 || lNumOfMipMaps > 1)
				{
					ilBindImage(lImageId); // For some reason this is needed....
					if (lNumOfImages > 1)
					{
						if (useFacesInsteadOfImages)
							ilActiveFace(image);
						else
							ilActiveImage(image);
					}
					if (lNumOfMipMaps > 1)
						ilActiveMipmap(mip);
				}

				cBitmapData *pImage = pBitmap->GetData(image,mip);
				int lSize = ilGetInteger(IL_IMAGE_SIZE_OF_DATA);
				pImage->SetData(ilGetData(), lSize);
			}
		}
	

		ilDeleteImages(1,&lImageId);

		return pBitmap;
	}

	//-----------------------------------------------------------------------


	//////////////////////////////////////////////////////////////////////////
	// PRIVATE METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	ePixelFormat cBitmapLoaderDevilDDS::GetPixelFormatFromILDXT(int alDxtFormat)
	{
		switch(alDxtFormat)
		{
		case IL_DXT1:	return ePixelFormat_DXT1;
		case IL_DXT3:	return ePixelFormat_DXT3;
		case IL_DXT5:	return ePixelFormat_DXT5;
		}

		return ePixelFormat_Unknown;
	}

	//-----------------------------------------------------------------------
}
