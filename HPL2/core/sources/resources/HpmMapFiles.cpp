/*
 * This file is part of the SOMA Redux port of HPL2.
 *
 * It is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 */

#include "resources/HpmMapFiles.h"

#include "resources/XmlHelper.h"
#include "system/LowLevelSystem.h"
#include "system/Platform.h"
#include "system/String.h"

#include <cstdio>

namespace hpl {

	//-----------------------------------------------------------------------

	cHpmDocuments::cHpmDocuments()
	{
	}

	cHpmDocuments::~cHpmDocuments()
	{
		for(size_t i = 0; i < mvTracks.size(); ++i) delete mvTracks[i].second;
	}

	//-----------------------------------------------------------------------

	tWString cHpmDocuments::TrackFile(const tWString& asHpmFile, const std::string& asTrack)
	{
		return asHpmFile + _W("_") + cString::To16Char(asTrack);
	}

	//-----------------------------------------------------------------------

	bool cHpmDocuments::Load(const tWString& asHpmFile)
	{
		msFile = asHpmFile;
		if(LoadXmlFile(mMain, asHpmFile) == false || mMain.RootElement() == NULL)
		{
			HPL_Error("Resources", false, "Could not load SOMA map '%s'!", cString::To8Char(asHpmFile).c_str());
			return false;
		}
		mNewestDate = cPlatform::FileModifiedDate(asHpmFile);

		const std::vector<std::string>& vTrackNames = HpmTrackNames();
		for(size_t i = 0; i < vTrackNames.size(); ++i)
		{
			tinyxml2::XMLDocument* pDoc = new tinyxml2::XMLDocument();
			mvTracks.push_back(std::make_pair(vTrackNames[i], pDoc));

			tWString sTrackFile = TrackFile(asHpmFile, vTrackNames[i]);
			if(cPlatform::FileExists(sTrackFile) == false) continue;

			cDate trackDate = cPlatform::FileModifiedDate(sTrackFile);
			if(mNewestDate < trackDate) mNewestDate = trackDate;

			if(LoadXmlFile(*pDoc, sTrackFile) == false)
			{
				HPL_Warning("Resources", false, "Skipping unreadable map track '%s'", cString::To8Char(sTrackFile).c_str());
				pDoc->Clear();
			}
		}
		return true;
	}

	//-----------------------------------------------------------------------

	void cHpmDocuments::CreateNew(const tWString& asHpmFile)
	{
		msFile = asHpmFile;
		mbNew = true;
		mMain.Clear();
		tinyxml2::XMLElement* pRoot = mMain.NewElement("HPLMap");
		pRoot->SetAttribute("Version", "1.00");
		pRoot->InsertEndChild(mMain.NewElement("GlobalSettings"));
		mMain.InsertEndChild(pRoot);
		for(size_t i = 0; i < mvTracks.size(); ++i) delete mvTracks[i].second;
		mvTracks.clear();
		const std::vector<std::string>& vTrackNames = HpmTrackNames();
		for(size_t i = 0; i < vTrackNames.size(); ++i)
			mvTracks.push_back(std::make_pair(vTrackNames[i], new tinyxml2::XMLDocument()));
	}

	//-----------------------------------------------------------------------

	std::vector<std::pair<std::string, const tinyxml2::XMLDocument*> > cHpmDocuments::GetLoadedTracks() const
	{
		std::vector<std::pair<std::string, const tinyxml2::XMLDocument*> > vOut;
		for(size_t i = 0; i < mvTracks.size(); ++i)
			if(mvTracks[i].second->RootElement())
				vOut.push_back(std::make_pair(mvTracks[i].first, (const tinyxml2::XMLDocument*)mvTracks[i].second));
		return vOut;
	}

	//-----------------------------------------------------------------------

	static bool BackupOnce(const tWString& asFile)
	{
		if(cPlatform::FileExists(asFile) == false) return true;
		tWString sBackup = asFile + _W(".redux_bak");
		if(cPlatform::FileExists(sBackup)) return true;

		FILE* pIn = cPlatform::OpenFile(asFile, _W("rb"));
		if(pIn == NULL) return false;
		FILE* pOut = cPlatform::OpenFile(sBackup, _W("wb"));
		if(pOut == NULL) { fclose(pIn); return false; }
		char vBuf[65536];
		size_t lRead;
		bool bOk = true;
		while((lRead = fread(vBuf, 1, sizeof(vBuf), pIn)) > 0)
			if(fwrite(vBuf, 1, lRead, pOut) != lRead) { bOk = false; break; }
		fclose(pIn);
		fclose(pOut);
		return bOk;
	}

	static bool WriteDocument(tinyxml2::XMLDocument& aDoc, const tWString& asFile)
	{
		if(BackupOnce(asFile) == false)
		{
			HPL_Error("Resources", false, "Could not back up '%s'; not overwriting it", cString::To8Char(asFile).c_str());
			return false;
		}
		if(SaveXmlFile(aDoc, asFile) == false)
		{
			HPL_Error("Resources", false, "Could not write '%s'", cString::To8Char(asFile).c_str());
			return false;
		}
		return true;
	}

	int cHpmDocuments::SaveChanged(const cHpmApplyStats& aStats)
	{
		int lWritten = 0;
		if(aStats.mbMainChanged || mbNew)
		{
			if(WriteDocument(mMain, msFile) == false) return -1;
			++lWritten;
		}
		for(size_t i = 0; i < mvTracks.size(); ++i)
		{
			if(aStats.msChangedTracks.count(mvTracks[i].first) == 0) continue;
			if(WriteDocument(*mvTracks[i].second, TrackFile(msFile, mvTracks[i].first)) == false) return -1;
			++lWritten;
		}
		return lWritten;
	}

	//-----------------------------------------------------------------------

	bool LoadHpmAsHplMapDocument(const tWString& asHpmFile, tinyxml2::XMLDocument& aOutDoc,
								 const cHpmConvertOptions* apOptions, cDate* apNewestDate)
	{
		cHpmDocuments docs;
		if(docs.Load(asHpmFile) == false) return false;
		if(apNewestDate) *apNewestDate = docs.GetNewestDate();

		cHpmConvertStats stats;
		bool bRet = ConvertHpmToHplMap(docs.GetMain(), docs.GetLoadedTracks(), aOutDoc, &stats, apOptions);

		HPL_Info("Resources", " SOMA map '%s': %d static objects, %d detail meshes, %d primitives, %d decals, %d entities, %d combos, %d skipped",
			cString::To8Char(cString::GetFileNameW(asHpmFile)).c_str(),
			stats.mlStaticObjects, stats.mlDetailMeshes, stats.mlPrimitives, stats.mlDecals, stats.mlEntities, stats.mlCombos, stats.mlSkipped);
		if(stats.mvSkippedTypes.empty() == false)
		{
			tString sTypes;
			for(size_t i = 0; i < stats.mvSkippedTypes.size(); ++i)
				sTypes += (i ? ", " : "") + stats.mvSkippedTypes[i];
			HPL_Info("Resources", "  Unsupported object types skipped: %s", sTypes.c_str());
		}
		if(stats.mlBadFileIndex > 0)
			HPL_Warning("Resources", false, "  %d objects reference a missing file index", stats.mlBadFileIndex);
		return bRet;
	}
}
