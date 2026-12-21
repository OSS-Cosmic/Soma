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

#include "impl/BitmapLoaderStb.h"

#include "graphics/Bitmap.h"
#include "impl/ImageCodecs.h"
#include "system/LowLevelSystem.h"
#include "system/String.h"

#include <vector>

#define STBI_NO_STDIO
#include <stb_image.h>

namespace hpl {

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cBitmapLoaderStb::cBitmapLoaderStb()
	{
		AddSupportedExtension("jpg");
		AddSupportedExtension("jpeg");
		AddSupportedExtension("png");
		AddSupportedExtension("bmp");
		AddSupportedExtension("tga");
	}

	cBitmapLoaderStb::~cBitmapLoaderStb()
	{
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cBitmap* cBitmapLoaderStb::LoadBitmap(const tWString& asFile, tBitmapLoadFlag aFlags)
	{
		std::vector<unsigned char> vData;
		if(ReadImageFile(asFile, vData) == false) return NULL;

		// Keep the file's own channel count; rows come out top row first.
		int lWidth = 0, lHeight = 0, lChannels = 0;
		stbi_uc* pPixels = stbi_load_from_memory(vData.data(), (int)vData.size(), &lWidth, &lHeight, &lChannels, 0);
		if(pPixels == NULL)
		{
			HPL_Error("System", false, "Could not decode image '%s': %s", cString::To8Char(asFile).c_str(), stbi_failure_reason());
			return NULL;
		}

		ePixelFormat format = ePixelFormat_Unknown;
		switch(lChannels)
		{
		// Single-channel images were IL_LUMINANCE under DevIL, which the engine
		// has always stored as ePixelFormat_Alpha.
		case 1: format = ePixelFormat_Alpha; break;
		case 2: format = ePixelFormat_LuminanceAlpha; break;
		case 3: format = ePixelFormat_RGB; break;
		case 4: format = ePixelFormat_RGBA; break;
		}

		cBitmap* pBitmap = hplNew(cBitmap, ());
		pBitmap->SetSize(cVector3l(lWidth, lHeight, 1));
		pBitmap->SetPixelFormat(format);
		pBitmap->SetBytesPerPixel((char)lChannels);
		pBitmap->SetIsCompressed(false);
		pBitmap->GetData(0, 0)->SetData(pPixels, lWidth * lHeight * lChannels);
		stbi_image_free(pPixels);
		return pBitmap;
	}

	//-----------------------------------------------------------------------

	bool cBitmapLoaderStb::SaveBitmap(cBitmap* apBitmap, const tWString& asFile, tBitmapSaveFlag aFlags)
	{
		return SaveBitmapToFile(apBitmap, asFile);
	}

	//-----------------------------------------------------------------------
}
