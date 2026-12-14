/*
 * This file is part of the SOMA Redux port of HPL2.
 *
 * It is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 */

#ifndef HPL_HPM_MAP_FILES_H
#define HPL_HPM_MAP_FILES_H

// The on-disk set of documents that make up a SOMA map: "<map>.hpm" (global
// settings) plus one "<map>.hpm_<Track>" file per track. Used by the world
// loader (read) and the level editor (read + write back).

#include "resources/HpmMapAdapter.h"
#include "system/SystemTypes.h"

#include <tinyxml2.h>

#include <string>
#include <utility>
#include <vector>

namespace hpl {

	class cHpmDocuments {
	public:
		cHpmDocuments();
		~cHpmDocuments();

		// Loads the .hpm and every track file beside it. A missing track gets an
		// empty document so write-back can create it. False if the .hpm itself
		// cannot be read.
		bool Load(const tWString& asHpmFile);
		// Starts an empty map set for asHpmFile (Save As to a new file); every
		// file that gets content is written by SaveChanged, the .hpm always.
		void CreateNew(const tWString& asHpmFile);

		// Track documents that exist (loaded with a root element).
		std::vector<std::pair<std::string, const tinyxml2::XMLDocument*> > GetLoadedTracks() const;
		// Every track document, including empty ones, for ApplyHplMapToHpm.
		const std::vector<std::pair<std::string, tinyxml2::XMLDocument*> >& GetAllTracks() const { return mvTracks; }

		tinyxml2::XMLDocument* GetMain() { return &mMain; }
		const cDate& GetNewestDate() const { return mNewestDate; }

		// Writes the documents ApplyHplMapToHpm reported as changed. Before a
		// file is first overwritten, the original is kept as "<file>.redux_bak".
		// Returns the number of files written, or -1 on a write error.
		int SaveChanged(const cHpmApplyStats& aStats);

		static tWString TrackFile(const tWString& asHpmFile, const std::string& asTrack);

	private:
		tWString msFile;
		tinyxml2::XMLDocument mMain;
		std::vector<std::pair<std::string, tinyxml2::XMLDocument*> > mvTracks;
		cDate mNewestDate;
		bool mbNew = false;
	};

	// Loads a SOMA map and converts it into the HPL2 "Level" tree, logging the
	// conversion stats. apNewestDate receives the newest file date of the set.
	bool LoadHpmAsHplMapDocument(const tWString& asHpmFile, tinyxml2::XMLDocument& aOutDoc,
								 const cHpmConvertOptions* apOptions = NULL, cDate* apNewestDate = NULL);
}

#endif // HPL_HPM_MAP_FILES_H
