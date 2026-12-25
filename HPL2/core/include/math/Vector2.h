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

#ifndef HPL_VECTOR2_H
#define HPL_VECTOR2_H

#include <cmath>
#include <stdio.h>
#include "system/SystemTypes.h"

namespace hpl {

	class cVector2f {
		public:
			union{
				struct {
					float x,y;
				};
				float v[2];
			};

			//////////////////////////////////////////
			// Constructors
			/////////////////////////////////////////
			cVector2f() : x(0),y(0)
			{}
			cVector2f(float afVal) : x(afVal),y(afVal)
			{}
			cVector2f(float afX, float afY) : x(afX),y(afY)
			{}
			cVector2f(cVector2f const &avVec) : x(avVec.x), y(avVec.y)
			{}

			//////////////////////////////////////////
			// Copy
			/////////////////////////////////////////

			inline cVector2f& operator=(const cVector2f &aVec)
			{
				x = aVec.x;
				y = aVec.y;
				return *this;
			}

			inline cVector2f& operator=(const float aVal)
			{
				x = aVal;
				y = aVal;
				return *this;
			}
			
			//////////////////////////////////////////
			// Boolean
			/////////////////////////////////////////

			inline bool operator==(const cVector2f &aVec) const
			{
				if(x == aVec.x && y==aVec.y)return true;
				else return false;
			}

			inline bool operator!=(const cVector2f &aVec) const
			{
				if(x == aVec.x && y==aVec.y)return false;
				else return true;
			}
			
			//////////////////////////////////////////
			// Vector Arithmetic
			/////////////////////////////////////////

			inline cVector2f operator+(const cVector2f &aVec) const
			{
				cVector2f vec;
				vec.x = x + aVec.x;
				vec.y = y + aVec.y;
				return vec;
			}

			inline cVector2f operator-(const cVector2f &aVec) const
			{
				cVector2f vec;
				vec.x = x - aVec.x;
				vec.y = y - aVec.y;
				return vec;
			}

			inline cVector2f operator*(const cVector2f &aVec) const
			{
				cVector2f vec;
				vec.x = x * aVec.x;
				vec.y = y * aVec.y;
				return vec;
			}

			inline cVector2f operator/(const cVector2f &aVec) const
			{
				cVector2f vec;
				vec.x = x / aVec.x;
				vec.y = y / aVec.y;
				return vec;
			}

			inline cVector2f& operator-=(const cVector2f  &aVec)
			{
				x-=aVec.x;
				y-=aVec.y;
				return *this;
			}

			inline cVector2f& operator+=(const cVector2f &aVec)
			{
				x+=aVec.x;
				y+=aVec.y;
				return *this;
			}

			inline cVector2f& operator*=(const cVector2f  &aVec)
			{
				x*=aVec.x;
				y*=aVec.y;
				return *this;
			}

			inline cVector2f& operator/=(const cVector2f &aVec)
			{
				x/=aVec.x;
				y/=aVec.y;
				return *this;
			}

			//////////////////////////////////////////
			// Real Arithmetic
			/////////////////////////////////////////

			inline cVector2f operator/(const float &aVal) const
			{
				cVector2f vec;
				vec.x = x / aVal;
				vec.y = y / aVal;
				return vec;
			}

			inline cVector2f operator*(const float &aVal) const
			{
				cVector2f vec;
				vec.x = x * aVal;
				vec.y = y * aVal;
				return vec;
			}

			inline cVector2f operator+(const float &aVal) const
			{
				cVector2f vec;
				vec.x = x + aVal;
				vec.y = y + aVal;
				return vec;
			}

			cVector2f operator-(const float &aVal) const
			{
				cVector2f vec;
				vec.x = x - aVal;
				vec.y = y - aVal;
				return vec;
			}

			//////////////////////////////////////////
			// Methods 
			/////////////////////////////////////////
			
			inline void FromVec(const float *apVec)
			{
				x = apVec[0];
				y = apVec[1];
			}

			inline float Length() const
			{
				return sqrt( x * x + y * y);
			}

			inline float SqrLength() const
			{
				return x * x + y * y;
			}

			/**
			 * \return Length of Vector
			 */
			float Normalize()
			{
				float length  = std::sqrt( x * x + y * y);

				if ( length > 1e-08 )
				{
					float InvLength = 1.0f / length;
					x *= InvLength;
					y *= InvLength;
				}

				return length;
			}

			//////////////////////////////////////////
			// Printing
			/////////////////////////////////////////

			tString ToString() const{
				char buf[512];
				sprintf(buf,"%f : %f",x,y);
				tString str = buf;
				return str;
			}

			tString ToFileString() const{
				char buf[512];
				sprintf(buf,"%g %g",x,y);
				tString str = buf;
				return str;
			}
	};

	//-------------------------------------------

	class cVector2l {
		public:
			union{
				struct {
					int x,y;
				};
				int v[2];
			};

			//////////////////////////////////////////
			// Constructors
			/////////////////////////////////////////
			cVector2l() : x(0),y(0)
			{}
			cVector2l(int afVal) : x(afVal),y(afVal)
			{}
			cVector2l(int afX, int afY) : x(afX),y(afY)
			{}
			cVector2l(cVector2l const &avVec) : x(avVec.x), y(avVec.y)
			{}

			//////////////////////////////////////////
			// Copy
			/////////////////////////////////////////

			inline cVector2l& operator=(const cVector2l &aVec)
			{
				x = aVec.x;
				y = aVec.y;
				return *this;
			}

			inline cVector2l& operator=(const int aVal)
			{
				x = aVal;
				y = aVal;
				return *this;
			}
			
			//////////////////////////////////////////
			// Boolean
			/////////////////////////////////////////

			inline bool operator==(const cVector2l &aVec) const
			{
				if(x == aVec.x && y==aVec.y)return true;
				else return false;
			}

			inline bool operator!=(const cVector2l &aVec) const
			{
				if(x == aVec.x && y==aVec.y)return false;
				else return true;
			}
			
			//////////////////////////////////////////
			// Vector Arithmetic
			/////////////////////////////////////////

			inline cVector2l operator+(const cVector2l &aVec) const
			{
				cVector2l vec;
				vec.x = x + aVec.x;
				vec.y = y + aVec.y;
				return vec;
			}

			inline cVector2l operator-(const cVector2l &aVec) const
			{
				cVector2l vec;
				vec.x = x - aVec.x;
				vec.y = y - aVec.y;
				return vec;
			}

			inline cVector2l operator*(const cVector2l &aVec) const
			{
				cVector2l vec;
				vec.x = x * aVec.x;
				vec.y = y * aVec.y;
				return vec;
			}

			inline cVector2l operator/(const cVector2l &aVec) const
			{
				cVector2l vec;
				vec.x = x / aVec.x;
				vec.y = y / aVec.y;
				return vec;
			}

			inline cVector2l& operator-=(const cVector2l  &aVec)
			{
				x-=aVec.x;
				y-=aVec.y;
				return *this;
			}

			inline cVector2l& operator+=(const cVector2l &aVec)
			{
				x+=aVec.x;
				y+=aVec.y;
				return *this;
			}

			inline cVector2l& operator*=(const cVector2l  &aVec)
			{
				x*=aVec.x;
				y*=aVec.y;
				return *this;
			}

			inline cVector2l& operator/=(const cVector2l &aVec)
			{
				x/=aVec.x;
				y/=aVec.y;
				return *this;
			}

			//////////////////////////////////////////
			// Real Arithmetic
			/////////////////////////////////////////

			inline cVector2l operator/(const int &aVal) const
			{
				cVector2l vec;
				vec.x = x / aVal;
				vec.y = y / aVal;
				return vec;
			}

			inline cVector2l operator*(const int &aVal) const
			{
				cVector2l vec;
				vec.x = x * aVal;
				vec.y = y * aVal;
				return vec;
			}

			inline cVector2l operator+(const int &aVal) const
			{
				cVector2l vec;
				vec.x = x + aVal;
				vec.y = y + aVal;
				return vec;
			}

			cVector2l operator-(const int &aVal) const
			{
				cVector2l vec;
				vec.x = x - aVal;
				vec.y = y - aVal;
				return vec;
			}

			//////////////////////////////////////////
			// Methods 
			/////////////////////////////////////////
			
			inline void FromVec(const int *apVec)
			{
				x = apVec[0];
				y = apVec[1];
			}

			inline int Length() const
			{
				return sqrt( x * x + y * y);
			}

			inline int SqrLength() const
			{
				return x * x + y * y;
			}


			//////////////////////////////////////////
			// Printing
			/////////////////////////////////////////

			tString ToString() const{
				char buf[512];
				sprintf(buf,"%d : %d",x,y);
				tString str = buf;
				return str;
			}

			tString ToFileString() const{
				char buf[512];
				sprintf(buf,"%d %d",x,y);
				tString str = buf;
				return str;
			}
	};

	// Scripts, serialization and vertex data depend on these layouts.
	static_assert(sizeof(cVector2f) == 8);
	static_assert(sizeof(cVector2l) == 8);
	
};
#endif // HPL_VECTOR2_H
