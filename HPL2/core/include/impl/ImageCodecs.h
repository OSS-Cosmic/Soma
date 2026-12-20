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

#ifndef HPL_IMAGE_CODECS_H
#define HPL_IMAGE_CODECS_H

#include "system/SystemTypes.h"

#include <vector>

namespace hpl {

	class cBitmap;

	enum eImageFileType
	{
		eImageFileType_Unknown,
		eImageFileType_Png,
		eImageFileType_Jpg,
		eImageFileType_Tga,
		eImageFileType_Bmp,
	};

	// Read a whole file through cPlatform::OpenFile (wide-path safe).
	bool ReadImageFile(const tWString& asFile, std::vector<unsigned char>& avData);

	eImageFileType ImageFileTypeFromName(const tWString& asFile);

	// Encode tightly packed, top-row-first 8-bit pixels (1-4 channels, R,G,B,A
	// order) with stb_image_write.
	bool EncodeImage(eImageFileType aType, const unsigned char* apPixels, int alWidth, int alHeight,
					 int alChannels, std::vector<unsigned char>& avOut);

	// Save mip 0 of image 0 of an uncompressed 8-bit bitmap; the extension picks
	// png, jpg, tga or bmp.
	bool SaveBitmapToFile(cBitmap* apBitmap, const tWString& asFile);
}

#endif // HPL_IMAGE_CODECS_H
