/*
 * This file is part of the SOMA Redux port of HPL2.
 *
 * It is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 */

#ifndef HPL_HPM_MAP_ADAPTER_H
#define HPL_HPM_MAP_ADAPTER_H

// Converts a SOMA (HPL3) split map -- X.hpm (global settings) plus one
// X.hpm_<Track> file per object track -- into the single HPL2 map tree that
// cWorldLoaderHplMap already understands:
//
//   <Level><MapData ...fog/skybox...><MapContents>
//       <FileIndex_StaticObjects/> <FileIndex_Entities/> <FileIndex_Decals/>
//       <StaticObjects/> <Primitives/> <Decals/> <StaticObjectCombos/>
//       <Entities/> [<Terrain/>]
//   </MapContents></MapData></Level>
//
// Detail mesh instances become non-colliding StaticObjects (with a
// RotationQuat attribute). An active GlobalSettings/DirLight becomes a
// <DirectionalLight> in Entities (with a Direction attribute). ExposureArea
// objects are copied to MapContents/<ExposureAreas>.
//
// HPL3 track files hold one <Section> per editor user, and every Section has
// its own FileIndex_* tables, so indices are remapped into one global table.
// Absolute author paths (D:/work/.../redist/...) are rewritten to resource
// relative paths.
//
// This unit depends only on tinyxml2 and the standard library so it can be
// unit tested without the engine.

#include <array>
#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace tinyxml2 {
	class XMLDocument;
	class XMLElement;
}

namespace hpl {

	// Terrain columns advance along +X, rows along +Z. HPL's clockwise
	// front face uses cross(edge2, edge1), and Newton reverses the indices.
	inline std::array<unsigned int, 6> HpmTerrainQuadIndices(unsigned int first, unsigned int stride)
	{
		const unsigned int next = first + stride;
		return {first, first + 1, next, first + 1, next + 1, next};
	}

	// Track suffixes, as in "<map>.hpm_<Track>".
	const std::vector<std::string>& HpmTrackNames();

	struct cHpmConvertStats {
		int mlStaticObjects = 0;
		int mlPrimitives = 0;
		int mlDecals = 0;
		int mlEntities = 0;	// everything placed under <Entities>
		int mlCombos = 0;
		int mlDetailMeshes = 0;	// detail mesh instances turned into static objects
		int mlSkipped = 0;	// objects of types the engine does not support yet
		int mlBadFileIndex = 0;
		bool mbDirLight = false;	// GlobalSettings/DirLight became a DirectionalLight
		int mlExposureAreas = 0;	// ExposureArea objects copied to <ExposureAreas>
		std::vector<std::string> mvSkippedTypes; // unique type names
	};

	// Rewrite an absolute HPL3 author path to a resource-relative one:
	// "D:/work/svn_soma/redist/billboards/a.mat" -> "billboards/a.mat". Paths
	// without a drive letter or leading slash are returned with '\' turned
	// into '/'. Absolute paths with no "redist/" part reduce to the file name.
	std::string HpmNormalizeResourcePath(const std::string& asPath);

	// An uncompressed 24 or 32 bit DDS image, as SOMA stores terrain height
	// maps and blend layers. Pixels are B,G,R[,A] byte order, rows top first.
	struct cHpmDdsImage {
		int mlWidth = 0;
		int mlHeight = 0;
		int mlBytesPerPixel = 0;
		std::vector<unsigned char> mvPixels;

		// Channel 0..3 = R,G,B,A in 0..1 (A is 1 for 24 bit images).
		float Channel(int alX, int alY, int alChannel) const;
		// SOMA height maps keep a 24 bit height spread over R (high), G, B (low).
		float Height24(int alX, int alY) const;
	};
	bool HpmDecodeUncompressedDds(const unsigned char* apData, size_t alSize, cHpmDdsImage& aImage);

	struct cHpmConvertOptions {
		// Tag every converted Section object with GUID = HpmObjectKey(...), so
		// ApplyHplMapToHpm can find it again in the original track files.
		bool mbEmitGuids = true;
		// The editor cannot edit instanced detail meshes or the terrain height
		// map; it leaves them out and the write-back keeps them untouched.
		bool mbIncludeDetailMeshes = true;
		bool mbIncludeTerrain = true;
		// GlobalSettings/DirLight becomes a <DirectionalLight> in Entities. The
		// editor edits it through GlobalSettings, not as an object.
		bool mbIncludeDirLight = true;
		// ExposureArea objects go to MapContents/<ExposureAreas> for the world
		// loader's tone mapping. Not editor objects (no GUID), so the editor
		// leaves them out and the write-back keeps them untouched.
		bool mbIncludeExposureAreas = true;
		// LensFlare objects go to Entities. For the game only: the editor cannot
		// edit them and the write-back has nowhere to put them.
		bool mbIncludeLensFlares = false;
	};

	// Deterministic origin key of a Section object, as 16 lowercase hex digits
	// (the editor's GUID format). asTrack is the track name, alSection the
	// index of the <Section> in its track file and alOrdinal the index of the
	// object among all children of that Section's <Objects>.
	std::string HpmObjectKey(const std::string& asTrack, int alSection, const std::string& asSectionName, int alOrdinal);

	// True if ConvertHpmToHplMap carries this Section object into the HPL2 tree
	// (and so the editor can change or delete it).
	bool HpmIsConvertedObject(const std::string& asTrack, const tinyxml2::XMLElement* apObj);

	// apMainDoc may be NULL (all global settings take defaults). Each track
	// pair is (track name, parsed document); a NULL document is ignored.
	// aOutDoc is cleared and filled with the HPL2 map tree. Returns false only
	// if nothing usable could be produced.
	bool ConvertHpmToHplMap(const tinyxml2::XMLDocument* apMainDoc,
							const std::vector<std::pair<std::string, const tinyxml2::XMLDocument*> >& avTracks,
							tinyxml2::XMLDocument& aOutDoc,
							cHpmConvertStats* apStats = NULL,
							const cHpmConvertOptions* apOptions = NULL);

	// One SOMA detail mesh instance (.hpm_DetailMeshes). The rotation is a
	// quaternion stored w x y z; the radius is the instance's world bounding
	// radius, not a scale (see cWorldLoaderHplMap::DetailMeshMatrix).
	struct cHpmDetailMeshInstance {
		std::string msFile;	// resource-relative mesh path
		float mvPos[3] = {0, 0, 0};
		float mvQuat[4] = {1, 0, 0, 0};
		float mfRadius = 0;	// <= 0: none stored
	};
	// apDetailMeshes is the <DetailMeshes> element. Appends every instance.
	void HpmReadDetailMeshInstances(const tinyxml2::XMLElement* apDetailMeshes,
									std::vector<cHpmDetailMeshInstance>& avOut);

	struct cHpmApplyStats {
		int mlUpdated = 0;	// original objects whose attributes changed
		int mlDeleted = 0;
		int mlAdded = 0;	// new editor objects written to a redux@editor Section
		int mlUnroutable = 0;	// new editor objects with no matching track
		bool mbMainChanged = false;
		std::set<std::string> msChangedTracks;
		// Editor GUID -> origin key after the write, for every editor object now
		// stored in the tracks. Deleting shifts later ordinals in a Section and
		// added objects get their first key, so the editor must retag its
		// objects with these (and treat the values as its loaded set) or the
		// next save would see them as new.
		std::map<std::string, std::string> mmapGuidRemap;
	};

	// Give the converted GlobalSettings/DirLight the size in MapData's
	// DirLightAngularRadius, if any. Call after map deltas, before the lights
	// are created.
	void ApplyMapSunSize(const tinyxml2::XMLElement* apMapData, tinyxml2::XMLElement* apContents);

	// Section name that receives objects created in the editor.
	extern const char* const kHpmEditorSectionName;

	// Write an edited HPL2 map tree (as the editor saves it) back into the
	// original SOMA documents, in place:
	//  - an original object whose key matches an editor GUID gets the editor's
	//    value for every attribute it already has (HPL3-only data is kept);
	//    FileIndex/MaterialIndex are re-resolved into that Section's tables.
	//  - an original object whose key is in avLoadedGuids but has no editor
	//    object was deleted in the editor and is removed. Objects the editor
	//    never loaded are left alone.
	//  - editor objects with an unknown GUID are appended to a
	//    kHpmEditorSectionName Section of the matching track.
	//  - MapData Fog / SkyBox / sun size go back into GlobalSettings.
	// avTracks must hold a document for every track that may receive objects
	// (an empty document is filled in when needed). apMainDoc may be NULL.
	bool ApplyHplMapToHpm(const tinyxml2::XMLElement* apEditorLevel,
						  tinyxml2::XMLDocument* apMainDoc,
						  const std::vector<std::pair<std::string, tinyxml2::XMLDocument*> >& avTracks,
						  const std::set<std::string>& avLoadedGuids,
						  cHpmApplyStats* apStats = NULL);
}

#endif // HPL_HPM_MAP_ADAPTER_H
