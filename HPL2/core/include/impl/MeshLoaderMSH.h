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

#ifndef HPL_MESH_LOADER_MSH_H
#define HPL_MESH_LOADER_MSH_H

#include "resources/MeshLoader.h"

namespace hpl {

	class cMesh;
	class cNode3D;
	class cVertexBuffer;
	class cBinaryBuffer;
	class cVertexBuffer;
	class cBone;
	class cAnimation;
	class cNode3D;

	//----------------------------------------------------------

	#define MSH_FORMAT_MAGIC_NUMBER		0x76034569
	#define MSH_FORMAT_VERSION			7
	// SOMA (HPL3) meshes; read only, the cache writer keeps writing version 7.
	#define MSH_FORMAT_VERSION_HPL3		8
	// SOMA (HPL3) .anm caches, read only. Version 8 is the version 7 layout.
	// Version 10 adds the animated skeleton bounds: an int count right after
	// the track count, and that many { float time; vec3 min; vec3 max }
	// records after the tracks (retail cMeshLoaderMSH::GetAnimation fills a
	// vector<cSkeletonAABB> from them). Every retail .anm is 7, 8 or 10.
	#define MSH_ANIM_FORMAT_VERSION_HPL3		8
	#define MSH_ANIM_FORMAT_VERSION_HPL3_BOUNDS	10

	//----------------------------------------------------------
	
	class cMeshLoaderMSH : public iMeshLoader
	{
	public:
		cMeshLoaderMSH();
		~cMeshLoaderMSH();

		cMesh* LoadMesh(const tWString& asFile, tMeshLoadFlag aFlags);
		bool SaveMesh(cMesh* apMesh,const tWString& asFile);

		cWorld* LoadWorld(const tWString& asFile, cScene* apScene,tWorldLoadFlag aFlags);

		cAnimation* LoadAnimation(const tWString& asFile);
		bool SaveAnimation(cAnimation* apAnimation, const tWString& asFile);

	private:
		void AddAnimation(cAnimation *apAnimation, cBinaryBuffer* apBuffer);
		cAnimation* GetAnimation(cBinaryBuffer* apBuffer, const tWString &asFullPath,
								 int alVersion = MSH_FORMAT_VERSION);

		void AddNodeToBuffer(cNode3D *apNode, cBinaryBuffer* apBuffer, int alLevel);
		void GetNodeFromBuffer(cNode3D *apParentNode, cMesh *apMesh, cBinaryBuffer* apBuffer, int alLevel);

		void AddBoneToBuffer(cBone *apBone, cBinaryBuffer* apBuffer, int alLevel);
		void GetBoneFromBuffer(cBone *apParentBone, cBinaryBuffer* apBuffer, int alLevel);

		void* GetVertexBufferWithFormat(cVertexBuffer *apVtxBuffer, eVertexBufferElement aElement, eVertexBufferElementFormat aFormat);
		void AddBinaryBufferDataWithFormat(cBinaryBuffer* apBuffer, void *apSrcData, size_t alSize, eVertexBufferElementFormat aFormat);
		void GetBinaryBufferDataWithFormat(cBinaryBuffer* apBuffer, void *apDestData, size_t alSize, eVertexBufferElementFormat aFormat);
	};

};
#endif // HPL_MESH_LOADER_MSH_H
