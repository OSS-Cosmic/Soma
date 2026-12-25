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

#ifndef HPL_MATRIX_H
#define HPL_MATRIX_H

#include <math.h>
#include "Vector3.h"

namespace hpl {

// alignas(16): Newton's dgVector/dgMatrix are declared __attribute__((aligned(16)))
// and its SIMD path uses aligned moves (_mm_store_ps / movaps). HPL hands these
// matrices straight to the Newton C API (e.g. NewtonCollisionCollide takes
// &mtx.m[0][0]), which reinterpret-casts the pointer to dgMatrix& and copies it.
// Clang honors that declared alignment and emits movaps, so an under-aligned
// cMatrixf faults (SIGSEGV in dgWorld::Collide). Aligning the type to 16 makes
// HPL honor Newton's contract; sizeof is unchanged (64 bytes for cMatrixf).
class alignas(16) cMatrixf {
	public:
	//The ways to reference the matrix
	//format is [row][col]
	union
	{
		float m[4][4];
		float v[16];
	};

	//////////////////////////////////////////
	// Constructors
	/////////////////////////////////////////

	inline cMatrixf()
	{
	}


	//-----------------------------------------------------------------------

	inline cMatrixf(float* pA)
	{
		FromVec(pA);
	}

	//-----------------------------------------------------------------------

	inline cMatrixf(
		float a00, float a01, float a02, float a03,
		float a10, float a11, float a12, float a13,
		float a20, float a21, float a22, float a23,
		float a30, float a31, float a32, float a33 )
	{
		m[0][0] = a00;
		m[0][1] = a01;
		m[0][2] = a02;
		m[0][3] = a03;
		m[1][0] = a10;
		m[1][1] = a11;
		m[1][2] = a12;
		m[1][3] = a13;
		m[2][0] = a20;
		m[2][1] = a21;
		m[2][2] = a22;
		m[2][3] = a23;
		m[3][0] = a30;
		m[3][1] = a31;
		m[3][2] = a32;
		m[3][3] = a33;
	}

	static const cMatrixf Identity;
	static const cMatrixf Zero;

	//-----------------------------------------------------------------------

	inline bool operator==(const cMatrixf& aMtx) const
	{
		if(	m[0][0] == aMtx.m[0][0] &&
			m[0][1] == aMtx.m[0][1] &&
			m[0][2] == aMtx.m[0][2] &&
			m[0][3] == aMtx.m[0][3] &&
			m[1][0] == aMtx.m[1][0] &&
			m[1][1] == aMtx.m[1][1] &&
			m[1][2] == aMtx.m[1][2] &&
			m[1][3] == aMtx.m[1][3] &&
			m[2][0] == aMtx.m[2][0] &&
			m[2][1] == aMtx.m[2][1] &&
			m[2][2] == aMtx.m[2][2] &&
			m[2][3] == aMtx.m[2][3] &&
			m[3][0] == aMtx.m[3][0] &&
			m[3][1] == aMtx.m[3][1] &&
			m[3][2] == aMtx.m[3][2] &&
			m[3][3] == aMtx.m[3][3])
		{
			return true;
		}

		return false;
	}

	//-----------------------------------------------------------------------

	inline bool operator!=(const cMatrixf& aMtx) const
	{
		return !(*this == aMtx);
	}

	//-----------------------------------------------------------------------

	/**
	 * this * aMtx, column-vector convention: aMtx is applied BEFORE this.
	 */
	inline cMatrixf operator*(const cMatrixf& aMtx) const
	{
		cMatrixf mtxC;
		for(int lRow=0; lRow<4; ++lRow)
		{
			for(int lCol=0; lCol<4; ++lCol)
			{
				mtxC.m[lRow][lCol] = m[lRow][0] * aMtx.m[0][lCol] + m[lRow][1] * aMtx.m[1][lCol] +
									 m[lRow][2] * aMtx.m[2][lCol] + m[lRow][3] * aMtx.m[3][lCol];
			}
		}
		return mtxC;
	}

	//-----------------------------------------------------------------------

	inline void FromVec(const float* pA)
	{
		m[0][0] = pA[0];
		m[0][1] = pA[1];
		m[0][2] = pA[2];
		m[0][3] = pA[3];
		m[1][0] = pA[4];
		m[1][1] = pA[5];
		m[1][2] = pA[6];
		m[1][3] = pA[7];
		m[2][0] = pA[8];
		m[2][1] = pA[9];
		m[2][2] = pA[10];
		m[2][3] = pA[11];
		m[3][0] = pA[12];
		m[3][1] = pA[13];
		m[3][2] = pA[14];
		m[3][3] = pA[15];
	}

	//-----------------------------------------------------------------------

	inline void FromTranspose(const float* pA)
	{
		m[0][0] = pA[0];
		m[1][0] = pA[1];
		m[2][0] = pA[2];
		m[3][0] = pA[3];

		m[0][1] = pA[4];
		m[1][1] = pA[5];
		m[2][1] = pA[6];
		m[3][1] = pA[7];

		m[0][2] = pA[8];
		m[1][2] = pA[9];
		m[2][2]= pA[10];
		m[3][2] = pA[11];

		m[0][3] = pA[12];
		m[1][3] = pA[13];
		m[2][3] = pA[14];
		m[3][3] = pA[15];
	}


	//-----------------------------------------------------------------------

	inline cVector3f GetRight() const
	{
		/* @todo ??? */
		return cVector3f(m[0][0], m[0][1], m[0][2]);
	}

	inline void SetRight(const cVector3f&  avVec)
	{
		m[0][0] = avVec.x;
		m[0][1] = avVec.y;
		m[0][2] = avVec.z;
	}

	//-----------------------------------------------------------------------

	inline cVector3f GetUp() const
	{
		/* @todo ??? */
		return cVector3f(m[1][0], m[1][1], m[1][2]);
	}

	inline void SetUp(const cVector3f&  avVec)
	{
		m[1][0] = avVec.x;
		m[1][1] = avVec.y;
		m[1][2] = avVec.z;
	}

	//-----------------------------------------------------------------------

	inline cVector3f GetForward() const
	{
		/* @todo ??? */
		return cVector3f(m[2][0], m[2][1], m[2][2]);
	}

	inline void SetForward(const cVector3f&  avVec)
	{
		m[2][0] = avVec.x;
		m[2][1] = avVec.y;
		m[2][2] = avVec.z;
	}

	//-----------------------------------------------------------------------

	inline cVector3f GetTranslation() const
	{
		/* @todo ??? */
		return cVector3f(m[0][3], m[1][3], m[2][3]);
	}

	inline void SetTranslation(const cVector3f& avTrans)
	{
		m[0][3] = avTrans.x;
		m[1][3] = avTrans.y;
		m[2][3] = avTrans.z;
	}


	//-----------------------------------------------------------------------

	inline cMatrixf GetRotation() const
	{
		return cMatrixf(  m[0][0], m[0][1], m[0][2] ,0,
							m[1][0], m[1][1], m[1][2] ,0,
							m[2][0], m[2][1], m[2][2] ,0,
							0,		 0,		  0		  ,1);
	}


	//-----------------------------------------------------------------------

	/**
	 * cMatrixf is row-major and GPU buffers are column-major, so shader uploads
	 * copy the .v array of the transpose.
	 */
	inline cMatrixf GetTranspose() const
	{
		return cMatrixf(m[0][0], m[1][0], m[2][0] ,m[3][0],
						m[0][1], m[1][1], m[2][1] ,m[3][1],
						m[0][2], m[1][2], m[2][2] ,m[3][2],
						m[0][3], m[1][3], m[2][3] ,m[3][3]);
	}

	//-----------------------------------------------------------------------

	tString ToString() const
	{
		char buf[512];
		sprintf(buf,"[%f : %f : %f : %f] [%f : %f : %f : %f] [%f : %f : %f : %f] [%f : %f : %f : %f]",
					m[0][0],m[0][1],m[0][2],m[0][3],
					m[1][0],m[1][1],m[1][2],m[1][3],
					m[2][0],m[2][1],m[2][2],m[2][3],
					m[3][0],m[3][1],m[3][2],m[3][3]);
		return buf;
	}

	tString ToFileString() const
	{
		char buf[512];
		sprintf(buf,"%g %g %g %g %g %g %g %g %g %g %g %g %g %g %g %g",
			m[0][0],m[0][1],m[0][2],m[0][3],
			m[1][0],m[1][1],m[1][2],m[1][3],
			m[2][0],m[2][1],m[2][2],m[2][3],
			m[3][0],m[3][1],m[3][2],m[3][3]);
		return buf;
	}
};

static_assert(sizeof(cMatrixf) == 64);

};

#endif // HPL_MATRIX_H
