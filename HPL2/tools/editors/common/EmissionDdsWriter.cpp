#include "EmissionDdsWriter.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace emission {

std::vector<uint8_t> EncodeDds(const std::vector<std::vector<Image>>& avFaces)
{
	std::vector<uint8_t> vOut;
	if ((avFaces.size() != 1 && avFaces.size() != 6) || avFaces[0].empty())
		return vOut;
	for (const auto& chain : avFaces)
		if (chain.size() != avFaces[0].size())
			return vOut;

	auto u32 = [&](uint32_t x) {
		for (int i = 0; i < 4; ++i)
			vOut.push_back((uint8_t)(x >> (8 * i)));
	};
	const Image& top = avFaces[0][0];
	const bool bCube = avFaces.size() == 6;

	vOut.insert(vOut.end(), { 'D', 'D', 'S', ' ' });
	u32(124);
	u32(0x1 | 0x2 | 0x4 | 0x8 | 0x1000 | 0x20000); // caps, height, width, pitch, pixel format, mip count
	u32(top.h);
	u32(top.w);
	u32(top.w * 4);
	u32(0);
	u32((uint32_t)avFaces[0].size());
	for (int i = 0; i < 11; ++i)
		u32(0);
	u32(32); // pixel format
	u32(0x41); // RGB | alpha
	u32(0);
	u32(32);
	u32(0x00FF0000);
	u32(0x0000FF00);
	u32(0x000000FF);
	u32(0xFF000000);
	u32(0x1000 | 0x8 | 0x400000); // texture, complex, mipmap
	u32(bCube ? (0x200 | 0xFC00) : 0);
	u32(0);
	u32(0);
	u32(0);

	for (const auto& chain : avFaces)
		for (const Image& mip : chain)
			for (size_t i = 0; i < (size_t)mip.w * mip.h; ++i)
			{
				for (int k = 2; k >= 0; --k)
				{
					float f = mip.rgb[i * 3 + k] * 255.0f;
					vOut.push_back((uint8_t)std::lround(f < 0 ? 0 : f > 255 ? 255 : f));
				}
				vOut.push_back(255);
			}
	return vOut;
}

namespace {

// A 2D, single-level header. alFourCC 0 writes A8R8G8B8.
void Header(std::vector<uint8_t>& avOut, int w, int h, uint32_t alFourCC, uint32_t alBytesPerPixel)
{
	auto u32 = [&](uint32_t x) {
		for (int i = 0; i < 4; ++i)
			avOut.push_back((uint8_t)(x >> (8 * i)));
	};
	avOut.insert(avOut.end(), { 'D', 'D', 'S', ' ' });
	u32(124);
	u32(0x1 | 0x2 | 0x4 | 0x8 | 0x1000); // caps, height, width, pitch, pixel format
	u32(h);
	u32(w);
	u32(w * alBytesPerPixel);
	u32(0);
	u32(1);
	for (int i = 0; i < 11; ++i)
		u32(0);
	u32(32);
	if (alFourCC)
	{
		u32(0x4);
		u32(alFourCC);
		for (int i = 0; i < 5; ++i)
			u32(0);
	}
	else
	{
		u32(0x41);
		u32(0);
		u32(32);
		u32(0x00FF0000);
		u32(0x0000FF00);
		u32(0x000000FF);
		u32(0xFF000000);
	}
	u32(0x1000);
	for (int i = 0; i < 4; ++i)
		u32(0);
}

} // namespace

uint16_t ToHalf(float afX)
{
	if (!(afX == afX))
		return 0;
	uint32_t bits;
	memcpy(&bits, &afX, 4);
	const uint16_t sign = (uint16_t)((bits >> 16) & 0x8000);
	const int exp = (int)((bits >> 23) & 0xFF) - 127 + 15;
	uint32_t man = bits & 0x7FFFFF;
	if (exp >= 31)
		return sign | 0x7BFF;
	if (exp <= 0)
	{
		if (exp < -10)
			return sign;
		man = (man | 0x800000) >> (1 - exp);
		return sign | (uint16_t)((man + 0x1000) >> 13);
	}
	// A carry out of the mantissa moves into the exponent, as it should.
	uint32_t half = ((uint32_t)exp << 10) + ((man + 0x1000) >> 13);
	return sign | (uint16_t)(half > 0x7BFF ? 0x7BFF : half);
}

std::vector<uint8_t> EncodeDdsFloat(const Image4& aImage)
{
	std::vector<uint8_t> vOut;
	if (aImage.w < 1 || aImage.h < 1 || aImage.rgba.size() != (size_t)aImage.w * aImage.h * 4)
		return vOut;
	Header(vOut, aImage.w, aImage.h, 113, 8);
	for (float f : aImage.rgba)
	{
		uint16_t h = ToHalf(f);
		vOut.push_back((uint8_t)h);
		vOut.push_back((uint8_t)(h >> 8));
	}
	return vOut;
}

std::vector<uint8_t> EncodeDdsRgba(const Image4& aImage)
{
	std::vector<uint8_t> vOut;
	if (aImage.w < 1 || aImage.h < 1 || aImage.rgba.size() != (size_t)aImage.w * aImage.h * 4)
		return vOut;
	Header(vOut, aImage.w, aImage.h, 0, 4);
	const int order[4] = { 2, 1, 0, 3 };
	for (size_t i = 0; i < (size_t)aImage.w * aImage.h; ++i)
		for (int k : order)
		{
			float f = aImage.rgba[i * 4 + k] * 255.0f;
			vOut.push_back((uint8_t)std::lround(f < 0 ? 0 : f > 255 ? 255 : f));
		}
	return vOut;
}

bool WriteFile(const std::string& asPath, const std::vector<uint8_t>& avData)
{
	std::string sTemp = asPath + ".tmp";
	FILE* f = fopen(sTemp.c_str(), "wb");
	if (f == nullptr)
		return false;
	bool bOk = fwrite(avData.data(), 1, avData.size(), f) == avData.size();
	bOk = fclose(f) == 0 && bOk;
	if (bOk)
	{
		remove(asPath.c_str());
		bOk = rename(sTemp.c_str(), asPath.c_str()) == 0;
	}
	if (bOk == false)
		remove(sTemp.c_str());
	return bOk;
}

uint32_t Hash32(const std::vector<uint8_t>& avData)
{
	uint32_t h = 2166136261u;
	for (uint8_t b : avData)
		h = (h ^ b) * 16777619u;
	return h;
}

} // namespace emission
