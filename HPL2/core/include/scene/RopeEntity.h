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

#ifndef HPL_ROPE_ENTITY_H
#define HPL_ROPE_ENTITY_H

#include "math/MathTypes.h"
#include "graphics/GraphicsTypes.h"
#include "system/SystemTypes.h"
#include "resources/ResourceBase.h"

#include "graphics/Renderable.h"

namespace hpl {

	class cMaterialManager;
	class cGraphics;
	class cResources;
	class cMaterial;
	class cVertexBuffer;
	class iPhysicsRope;
	
	//------------------------------------------

	enum eRopeType : int
	{
		eRopeType_3D,
		eRopeType_Billboard,
		eRopeType_LastEnum
	};

	//------------------------------------------

	/** A flat strip along the rope that turns towards the camera. */
	class cRopeEntity : public iRenderable
	{
	public:
		static void Reflect(hpl::IReflection& context);
		cRopeEntity(const tString& asName, cResources *apResources,cGraphics *apGraphics, iPhysicsRope *apRope, int alMaxSegments);
		~cRopeEntity();

		const tString& GetName(){return msName;}

		iPhysicsRope *GetPhysicsRope(){ return mpRope;}

		void SetMaterial(SharedResourceHandle<cMaterial> apMaterial);
		
		void SetColor(const cColor &aColor);
		const cColor& GetColor(){ return mColor;}

		void SetMultiplyAlphaWithColor(bool abX);
		bool GetMultiplyAlphaWithColor(){ return mbMultiplyAlphaWithColor;}

		void SetRadius(float afX){ mfRadius = afX;}
		float GetRadius(){ return mfRadius;}
		
		int GetMaxSegments(){ return mlMaxSegments;}

		/**
		 * Only used when segment size > 0
		 */
		void SetLengthTileAmount(float afX){ mfLengthTileAmount = afX;}
		float GetLengthTileAmount(){ return mfLengthTileAmount;}

		/**
		* Only used when segment size = 0
		*/
		void SetLengthTileSize(float afX){ mfLengthTileSize = afX;}
		float GetLengthTileSize(){ return mfLengthTileSize;}

		
		/////////////////////////////////
		//Entity implementation
		tString GetEntityType(){ return "RopeEntity";}

		bool IsVisible();
		
		/////////////////////////////////
		//Renderable implementations
		cMaterial *GetMaterial(){ return mpMaterial.Get();}
		cVertexBuffer* GetVertexBuffer(){return mpVtxBuffer;}

        void UpdateGraphicsForFrame(float afFrameTime);
		bool UpdateGraphicsForViewport(cFrustum *apFrustum,float afFrameTime);

		cBoundingVolume* GetBoundingVolume();

		cMatrixf* GetModelMatrix(cFrustum *apFrustum);

		int GetMatrixUpdateCount();


		eRenderableType GetRenderType(){ return eRenderableType_Rope;}
	protected:
		/** Leaves the vertex buffer to the sub class. */
		cRopeEntity(const tString& asName, cResources *apResources, iPhysicsRope *apRope, int alMaxSegments);

		cMaterialManager* mpMaterialManager;

		iPhysicsRope *mpRope;
		
		SharedResourceHandle<cMaterial> mpMaterial;
		cVertexBuffer* mpVtxBuffer = NULL;

		int mlMaxSegments;

		float mfRadius;
		float mfLengthTileAmount;
		float mfLengthTileSize;
		
		cColor mColor;
		bool mbMultiplyAlphaWithColor = false;

		int mlLastUpdateCount;
	};

	//------------------------------------------

	/** A tube around a smooth curve through the particles, for ropes close to the camera. */
	class cRopeEntity3D : public cRopeEntity
	{
	public:
		cRopeEntity3D(const tString& asName, cResources *apResources, iPhysicsRope *apRope, int alMaxSegments, int alRingSegments);

		int GetRingSegmentNum(){ return mlRingSegments;}

		void SetUVScale(float afX){ mfUVScale = afX;}
		float GetUVScale(){ return mfUVScale;}

		void UpdateGraphicsForFrame(float afFrameTime);
		bool UpdateGraphicsForViewport(cFrustum *apFrustum,float afFrameTime){ return true;}

	private:
		cVector3f GetCurvePosition(float afT, cVector3f& avTangent) const;

		int mlRingSegments;
		float mfUVScale = 1;
		int mlGeometryUpdateCount = -1;
		tVector3fVec mvBasePositions;
	};

};
#endif // HPL_ROPE_ENTITY_H
