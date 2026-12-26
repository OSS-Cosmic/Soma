#ifndef LUX_SCREEN_RECT_H
#define LUX_SCREEN_RECT_H

// Fits the rectangle a prop screen's area light emits from to the screen's
// submesh. Header only and free of engine types, so it can be unit tested.

#include <algorithm>
#include <cmath>
#include <cstddef>

struct cLuxScreenRect
{
	float mvCenter[3] = {0, 0, 0};
	float mvNormal[3] = {0, 0, 0};	// out of the screen
	float mvRight[3] = {0, 0, 0};	// along +U
	float mvUp[3] = {0, 0, 0};		// along -V
	float mfWidth = 0;
	float mfHeight = 0;
};

namespace lux_screen_rect_detail
{
	inline float Dot(const float *a, const float *b) { return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]; }
	inline bool Normalize(float *a)
	{
		const float fLength = std::sqrt(Dot(a, a));
		if(!(fLength > 1e-12f)) return false;
		for(int i=0; i<3; ++i) a[i] /= fLength;
		return true;
	}
}

/** Strides are in floats. apNormals may be NULL: the winding then gives the
 *  side the screen faces. False if the mesh has no area or no usable UVs. */
inline bool LuxFitScreenRect(const float *apPos, size_t alPosStride, const float *apUv, size_t alUvStride,
							 const float *apNormals, size_t alNormalStride,
							 const unsigned int *apIdx, size_t alIdxNum, cLuxScreenRect &aOut)
{
	using namespace lux_screen_rect_detail;
	if(apPos==NULL || apUv==NULL || apIdx==NULL || alIdxNum < 3) return false;

	///////////////////////////
	// Area weighted directions
	float vU[3] = {0,0,0}, vV[3] = {0,0,0}, vN[3] = {0,0,0}, vVtxN[3] = {0,0,0};
	for(size_t i=0; i+2<alIdxNum; i+=3)
	{
		const float *p[3], *t[3];
		for(int k=0; k<3; ++k)
		{
			p[k] = apPos + apIdx[i+k]*alPosStride;
			t[k] = apUv + apIdx[i+k]*alUvStride;
			if(apNormals)
				for(int c=0; c<3; ++c) vVtxN[c] += apNormals[apIdx[i+k]*alNormalStride + c];
		}
		float e1[3], e2[3];
		for(int c=0; c<3; ++c) { e1[c] = p[1][c]-p[0][c]; e2[c] = p[2][c]-p[0][c]; }
		const float n[3] = { e1[1]*e2[2]-e1[2]*e2[1], e1[2]*e2[0]-e1[0]*e2[2], e1[0]*e2[1]-e1[1]*e2[0] };
		const float fArea = std::sqrt(Dot(n, n));
		const float du1 = t[1][0]-t[0][0], dv1 = t[1][1]-t[0][1];
		const float du2 = t[2][0]-t[0][0], dv2 = t[2][1]-t[0][1];
		const float fDet = du1*dv2 - du2*dv1;
		for(int c=0; c<3; ++c) vN[c] += n[c];
		if(std::abs(fDet) < 1e-12f) continue;
		for(int c=0; c<3; ++c)
		{
			vU[c] += (e1[c]*dv2 - e2[c]*dv1) / fDet * fArea;
			vV[c] += (e2[c]*du1 - e1[c]*du2) / fDet * fArea;
		}
	}
	if(!Normalize(vN)) return false;
	if(Dot(vN, vVtxN) < 0) for(float &f : vN) f = -f;

	///////////////////////////
	// Orthonormal frame. A mirrored UV layout gives a left-handed one, which
	// the area light accepts.
	const float fUN = Dot(vU, vN);
	for(int c=0; c<3; ++c) vU[c] -= vN[c]*fUN;
	if(!Normalize(vU)) return false;
	float vUp[3];
	const float fVN = Dot(vV, vN), fVU = Dot(vV, vU);
	for(int c=0; c<3; ++c) vUp[c] = -(vV[c] - vN[c]*fVN - vU[c]*fVU);
	if(!Normalize(vUp)) return false;

	///////////////////////////
	// Extents. The rectangle sits at the front of a curved screen.
	float vMin[3] = {1e30f,1e30f,1e30f}, vMax[3] = {-1e30f,-1e30f,-1e30f};
	const float *vAxes[3] = { vU, vUp, vN };
	for(size_t i=0; i<alIdxNum; ++i)
		for(int a=0; a<3; ++a)
		{
			const float f = Dot(apPos + apIdx[i]*alPosStride, vAxes[a]);
			vMin[a] = std::min(vMin[a], f);
			vMax[a] = std::max(vMax[a], f);
		}
	aOut.mfWidth = vMax[0]-vMin[0];
	aOut.mfHeight = vMax[1]-vMin[1];
	if(!(aOut.mfWidth > 1e-4f) || !(aOut.mfHeight > 1e-4f)) return false;
	for(int c=0; c<3; ++c)
	{
		aOut.mvRight[c] = vU[c];
		aOut.mvUp[c] = vUp[c];
		aOut.mvNormal[c] = vN[c];
		aOut.mvCenter[c] = vU[c]*(vMin[0]+vMax[0])*0.5f + vUp[c]*(vMin[1]+vMax[1])*0.5f + vN[c]*vMax[2];
	}
	return true;
}

#endif // LUX_SCREEN_RECT_H
