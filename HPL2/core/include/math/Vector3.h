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

#ifndef HPL_VECTOR3_H
#define HPL_VECTOR3_H

#include <cmath>
#include "Vector2.h"

namespace hpl {

	class cVector3f {
	public:
		
		union{
			struct {
				float x,y,z;
			};
			float v[3];
		};

		//////////////////////////////////////////
		// Constructors
		/////////////////////////////////////////
		cVector3f() : x(0),y(0),z(0)
		{}
		cVector3f(float afVal) : x(afVal),y(afVal),z(afVal)
		{}
		cVector3f(float afX, float afY, float afZ) : x(afX),y(afY),z(afZ)
		{}

		cVector3f(cVector3f const &avVec) : x(avVec.x), y(avVec.y), z(avVec.z)
		{}

		cVector3f(cVector2f const &avVec) : x(avVec.x), y(avVec.y),z(0)
		{}

		//////////////////////////////////////////
		// Copy
		/////////////////////////////////////////

		inline cVector3f& operator=(const cVector3f &aVec)
		{
			x = aVec.x;
			y = aVec.y;
			z = aVec.z;
			return *this;
		}

		inline cVector3f& operator=(const cVector2f &aVec)
		{
			x = aVec.x;
			y = aVec.y;
			return *this;
		}

		inline cVector3f& operator=(const float aVal)
		{
			x = aVal;
			y = aVal;
			z = aVal;
			return *this;
		}

		//////////////////////////////////////////
		// Boolean
		/////////////////////////////////////////

		inline bool operator==(const cVector3f &aVec) const
		{
			if(x == aVec.x && y==aVec.y && z==aVec.z)return true;
			else return false;
		}

		inline bool operator!=(const cVector3f &aVec) const
		{
			if(x == aVec.x && y==aVec.y && z==aVec.z)return false;
			else return true;
		}

		inline bool operator<(const cVector3f &aVec) const
		{
			if(x != aVec.x) return x < aVec.x;
			if(y != aVec.y) return y < aVec.y;
			return z < aVec.z;
		}

		inline bool operator>(const cVector3f &aVec) const
		{
			if(x != aVec.x) return x > aVec.x;
			if(y != aVec.y) return y > aVec.y;
			return z > aVec.z;
		}

		//////////////////////////////////////////
		// Vector3 Arithmetic
		/////////////////////////////////////////

		inline cVector3f operator+(const cVector3f &aVec) const
		{
			cVector3f vec;
			vec.x = x + aVec.x;
			vec.y = y + aVec.y;
			vec.z = z + aVec.z;
			return vec;
		}

		inline cVector3f operator-(const cVector3f &aVec) const
		{
			cVector3f vec;
			vec.x = x - aVec.x;
			vec.y = y - aVec.y;
			vec.z = z - aVec.z;
			return vec;
		}

		inline cVector3f operator*(const cVector3f &aVec) const
		{
			cVector3f vec;
			vec.x = x * aVec.x;
			vec.y = y * aVec.y;
			vec.z = z * aVec.z;
			return vec;
		}

		inline cVector3f operator/(const cVector3f &aVec) const
		{
			cVector3f vec;
			vec.x = x / aVec.x;
			vec.y = y / aVec.y;
			vec.z = z / aVec.z;
			return vec;
		}

		inline cVector3f& operator-=(const cVector3f  &aVec)
		{
			x-=aVec.x;
			y-=aVec.y;
			z-=aVec.z;
			return *this;
		}

		inline cVector3f& operator+=(const cVector3f &aVec)
		{
			x+=aVec.x;
			y+=aVec.y;
			z+=aVec.z;
			return *this;
		}

		inline cVector3f& operator*=(const cVector3f  &aVec)
		{
			x*=aVec.x;
			y*=aVec.y;
			z*=aVec.z;
			return *this;
		}

		inline cVector3f& operator/=(const cVector3f &aVec)
		{
			x/=aVec.x;
			y/=aVec.y;
			z/=aVec.z;
			return *this;
		}
		
		//////////////////////////////////////////
		// Vector2 Arithmetic
		/////////////////////////////////////////

		inline cVector3f operator+(const cVector2f &aVec) const
		{
			cVector3f vec;
			vec.x = x + aVec.x;
			vec.y = y + aVec.y;
			vec.z = z;
			return vec;
		}

		inline cVector3f operator-(const cVector2f &aVec) const
		{
			cVector3f vec;
			vec.x = x - aVec.x;
			vec.y = y - aVec.y;
			vec.z = z;
			return vec;
		}

		inline cVector3f operator*(const cVector2f &aVec) const
		{
			cVector3f vec;
			vec.x = x * aVec.x;
			vec.y = y * aVec.y;
			vec.z = z;
			return vec;
		}

		inline cVector3f operator/(const cVector2f &aVec) const
		{
			cVector3f vec;
			vec.x = x / aVec.x;
			vec.y = y / aVec.y;
			vec.z = z;
			return vec;
		}

		inline cVector3f& operator-=(const cVector2f  &aVec)
		{
			x-=aVec.x;
			y-=aVec.y;
            return *this;
		}

		inline cVector3f& operator+=(const cVector2f &aVec)
		{
			x+=aVec.x;
			y+=aVec.y;
			return *this;
		}

		inline cVector3f& operator*=(const cVector2f  &aVec)
		{
			x*=aVec.x;
			y*=aVec.y;
			return *this;
		}

		inline cVector3f& operator/=(const cVector2f &aVec)
		{
			x/=aVec.x;
			y/=aVec.y;
			return *this;
		}

		//////////////////////////////////////////
		// Single Float Arithmetic
		/////////////////////////////////////////

		inline cVector3f operator/(const float &aVal) const
		{
			cVector3f vec;
			vec.x = x / aVal;
			vec.y = y / aVal;
			vec.z = z / aVal;
			return vec;
		}

		inline cVector3f operator*(const float &aVal) const
		{
			cVector3f vec;
			vec.x = x * aVal;
			vec.y = y * aVal;
			vec.z = z * aVal;
			return vec;
		}

		inline cVector3f operator+(const float &aVal) const
		{
			cVector3f vec;
			vec.x = x + aVal;
			vec.y = y + aVal;
			vec.z = z + aVal;
			return vec;
		}

		cVector3f operator-(const float &aVal) const
		{
			cVector3f vec;
			vec.x = x - aVal;
			vec.y = y - aVal;
			vec.z = z - aVal;
			return vec;
		}

		//////////////////////////////////////////
		// Methods 
		/////////////////////////////////////////
		
		inline void FromVec(const float *apVec)
		{
			x = apVec[0];
			y = apVec[1];
			z = apVec[2];
		}

		inline float Length() const
		{
			return sqrt( x * x + y * y +  z * z);
		}

		inline float SqrLength() const
		{
			return x * x + y * y +  z * z;
		}

		/**
		* \return Length of Vector
		*/
		float Normalize()
		{
			float length  = std::sqrt( x * x + y * y +  z * z);

			// Will also work for zero-sized vectors, but will change nothing
			if ( length > 1e-08 )
			{
				float InvLength = 1.0f / length;
				x *= InvLength;
				y *= InvLength;
				z *= InvLength;
			}

			return length;
		}

		//////////////////////////////////////////
		// Printing
		/////////////////////////////////////////

		tString ToString() const{
			char buf[512];
			sprintf(buf,"%f : %f : %f",x,y,z);
			tString str = buf;
			return str;
		}

		tString ToFileString() const{
			char buf[512];
			sprintf(buf,"%g %g %g",x,y,z);
			tString str = buf;
			return str;
		}
	};

	//-------------------------------------------

	class cVector3l {
	public:
		
		union{
			struct {
				int x,y,z;
			};
			int v[3];
		};

		//////////////////////////////////////////
		// Constructors
		/////////////////////////////////////////
		cVector3l() : x(0),y(0),z(0)
		{}
		cVector3l(int afVal) : x(afVal),y(afVal),z(afVal)
		{}
		cVector3l(int afX, int afY, int afZ) : x(afX),y(afY),z(afZ)
		{}

		cVector3l(cVector3l const &avVec) : x(avVec.x), y(avVec.y), z(avVec.z)
		{}

		cVector3l(cVector2l const &avVec) : x(avVec.x), y(avVec.y),z(0)
		{}

		//////////////////////////////////////////
		// Copy
		/////////////////////////////////////////

		inline cVector3l& operator=(const cVector3l &aVec)
		{
			x = aVec.x;
			y = aVec.y;
			z = aVec.z;
			return *this;
		}

		inline cVector3l& operator=(const cVector2l &aVec)
		{
			x = aVec.x;
			y = aVec.y;
			return *this;
		}

		inline cVector3l& operator=(const int aVal)
		{
			x = aVal;
			y = aVal;
			z = aVal;
			return *this;
		}

		//////////////////////////////////////////
		// Boolean
		/////////////////////////////////////////

		inline bool operator==(const cVector3l &aVec) const
		{
			if(x == aVec.x && y==aVec.y && z==aVec.z)return true;
			else return false;
		}

		inline bool operator!=(const cVector3l &aVec) const
		{
			if(x == aVec.x && y==aVec.y && z==aVec.z)return false;
			else return true;
		}

		inline bool operator<(const cVector3l &aVec) const
		{
			if(x != aVec.x) return x < aVec.x;
			if(y != aVec.y) return y < aVec.y;
			return z < aVec.z;
		}

		inline bool operator>(const cVector3l &aVec) const
		{
			if(x != aVec.x) return x > aVec.x;
			if(y != aVec.y) return y > aVec.y;
			return z > aVec.z;
		}

		//////////////////////////////////////////
		// Vector3 Arithmetic
		/////////////////////////////////////////

		inline cVector3l operator+(const cVector3l &aVec) const
		{
			cVector3l vec;
			vec.x = x + aVec.x;
			vec.y = y + aVec.y;
			vec.z = z + aVec.z;
			return vec;
		}

		inline cVector3l operator-(const cVector3l &aVec) const
		{
			cVector3l vec;
			vec.x = x - aVec.x;
			vec.y = y - aVec.y;
			vec.z = z - aVec.z;
			return vec;
		}

		inline cVector3l operator*(const cVector3l &aVec) const
		{
			cVector3l vec;
			vec.x = x * aVec.x;
			vec.y = y * aVec.y;
			vec.z = z * aVec.z;
			return vec;
		}

		inline cVector3l operator/(const cVector3l &aVec) const
		{
			cVector3l vec;
			vec.x = x / aVec.x;
			vec.y = y / aVec.y;
			vec.z = z / aVec.z;
			return vec;
		}

		inline cVector3l& operator-=(const cVector3l  &aVec)
		{
			x-=aVec.x;
			y-=aVec.y;
			z-=aVec.z;
			return *this;
		}

		inline cVector3l& operator+=(const cVector3l &aVec)
		{
			x+=aVec.x;
			y+=aVec.y;
			z+=aVec.z;
			return *this;
		}

		inline cVector3l& operator*=(const cVector3l  &aVec)
		{
			x*=aVec.x;
			y*=aVec.y;
			z*=aVec.z;
			return *this;
		}

		inline cVector3l& operator/=(const cVector3l &aVec)
		{
			x/=aVec.x;
			y/=aVec.y;
			z/=aVec.z;
			return *this;
		}
		
		//////////////////////////////////////////
		// Vector2 Arithmetic
		/////////////////////////////////////////

		inline cVector3l operator+(const cVector2l &aVec) const
		{
			cVector3l vec;
			vec.x = x + aVec.x;
			vec.y = y + aVec.y;
			vec.z = z;
			return vec;
		}

		inline cVector3l operator-(const cVector2l &aVec) const
		{
			cVector3l vec;
			vec.x = x - aVec.x;
			vec.y = y - aVec.y;
			vec.z = z;
			return vec;
		}

		inline cVector3l operator*(const cVector2l &aVec) const
		{
			cVector3l vec;
			vec.x = x * aVec.x;
			vec.y = y * aVec.y;
			vec.z = z;
			return vec;
		}

		inline cVector3l operator/(const cVector2l &aVec) const
		{
			cVector3l vec;
			vec.x = x / aVec.x;
			vec.y = y / aVec.y;
			vec.z = z;
			return vec;
		}

		inline cVector3l& operator-=(const cVector2l  &aVec)
		{
			x-=aVec.x;
			y-=aVec.y;
            return *this;
		}

		inline cVector3l& operator+=(const cVector2l &aVec)
		{
			x+=aVec.x;
			y+=aVec.y;
			return *this;
		}

		inline cVector3l& operator*=(const cVector2l  &aVec)
		{
			x*=aVec.x;
			y*=aVec.y;
			return *this;
		}

		inline cVector3l& operator/=(const cVector2l &aVec)
		{
			x/=aVec.x;
			y/=aVec.y;
			return *this;
		}

		//////////////////////////////////////////
		// Single Float Arithmetic
		/////////////////////////////////////////

		inline cVector3l operator/(const int &aVal) const
		{
			cVector3l vec;
			vec.x = x / aVal;
			vec.y = y / aVal;
			vec.z = z / aVal;
			return vec;
		}

		inline cVector3l operator*(const int &aVal) const
		{
			cVector3l vec;
			vec.x = x * aVal;
			vec.y = y * aVal;
			vec.z = z * aVal;
			return vec;
		}

		inline cVector3l operator+(const int &aVal) const
		{
			cVector3l vec;
			vec.x = x + aVal;
			vec.y = y + aVal;
			vec.z = z + aVal;
			return vec;
		}

		cVector3l operator-(const int &aVal) const
		{
			cVector3l vec;
			vec.x = x - aVal;
			vec.y = y - aVal;
			vec.z = z - aVal;
			return vec;
		}

		//////////////////////////////////////////
		// Methods 
		/////////////////////////////////////////
		
		inline void FromVec(const int *apVec)
		{
			x = apVec[0];
			y = apVec[1];
			z = apVec[2];
		}

		inline int Length() const
		{
			return sqrt( x * x + y * y +  z * z);
		}

		inline int SqrLength() const
		{
			return x * x + y * y +  z * z;
		}


		//////////////////////////////////////////
		// Printing
		/////////////////////////////////////////

		tString ToString() const{
			char buf[512];
			sprintf(buf,"%d : %d : %d",x,y,z);
			tString str = buf;
			return str;
		}

		tString ToFileString() const{
			char buf[512];
			sprintf(buf,"%d %d %d",x,y,z);
			tString str = buf;
			return str;
		}
	};

	// Scripts, serialization and vertex data depend on these layouts.
	static_assert(sizeof(cVector3f) == 12);
	static_assert(sizeof(cVector3l) == 12);

};
#endif // HPL_VECTOR3_H
