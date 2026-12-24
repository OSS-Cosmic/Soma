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

#ifndef HPL_TEXT_PATCH_H
#define HPL_TEXT_PATCH_H

#include "system/SystemTypes.h"

namespace hpl {

	//-------------------------------------
	// Text patches (.hps_patch): how a packaged mod ships its edits to the game's
	// scripts without shipping the scripts. scripts/mapdelta.py writes them; the
	// format is a unified diff below a header that holds the SHA-256 of the script
	// before and after. Patching happens in memory; files are never modified.
	//-------------------------------------

	enum eTextPatchResult
	{
		eTextPatchResult_Applied,			// The text was the patch's base and is now patched.
		eTextPatchResult_AlreadyApplied,	// The text already is the patch's result.
		eTextPatchResult_OtherBase,			// Neither: an edited script or another game version.
		eTextPatchResult_Error,				// The patch is malformed or does not give its result.
	};

	/**
	 * Applies a patch to a whole file held in memory. Only the exact text the patch
	 * was made from is patched, so a script being edited is never altered.
	 * \param asPatch  The patch file's bytes.
	 * \param asText   The script's bytes. Changed only when the result is Applied.
	 * \param asError  Set to the reason when the result is Error.
	 */
	eTextPatchResult ApplyTextPatch(const tString& asPatch, tString& asText, tString& asError);

	/** SHA-256 of asData as lowercase hex. */
	tString GetSha256Hex(const tString& asData);

};
#endif // HPL_TEXT_PATCH_H
