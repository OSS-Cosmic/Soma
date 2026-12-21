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

#include "impl/BitmapLoaderDDS.h"

#include "graphics/Bitmap.h"
#include "impl/ImageCodecs.h"
#include "system/LowLevelSystem.h"
#include "system/String.h"

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include <bcdec.h>

namespace hpl {

	namespace {

		enum eBlockCodec { eBlockCodec_None, eBlockCodec_BC1, eBlockCodec_BC2, eBlockCodec_BC3,
						   eBlockCodec_BC4, eBlockCodec_BC5, eBlockCodec_BC6H, eBlockCodec_BC7 };

		// How the file's pixels are laid out and what the bitmap should hold.
		struct cDdsFormat
		{
			ePixelFormat mFormat = ePixelFormat_Unknown; // stored (block or pixel) format
			int mlBytesPerPixel = 0;                     // uncompressed source pixel size
			eBlockCodec mCodec = eBlockCodec_None;
			bool mbForceOpaque = false;                  // X8 layouts: alpha byte is padding
			bool mbMustDecode = false;                   // no engine format for the blocks
			bool mbSigned = false;                       // BC6H_SF16
		};

		constexpr uint32_t kDDSD_MIPMAPCOUNT = 0x20000;
		constexpr uint32_t kDDPF_ALPHAPIXELS = 0x1, kDDPF_ALPHA = 0x2, kDDPF_FOURCC = 0x4,
						   kDDPF_RGB = 0x40, kDDPF_LUMINANCE = 0x20000;
		constexpr uint32_t kDDSCAPS2_CUBEMAP = 0x200, kDDSCAPS2_ALLFACES = 0xfc00, kDDSCAPS2_VOLUME = 0x200000;
		constexpr uint32_t kDX10_MISC_TEXTURECUBE = 0x4, kDX10_DIMENSION_TEXTURE3D = 4;
		constexpr int kMaxDimension = 16384, kMaxDepth = 2048;

		uint32_t ReadU32(const unsigned char* apData)
		{
			return (uint32_t)apData[0] | ((uint32_t)apData[1] << 8) |
				   ((uint32_t)apData[2] << 16) | ((uint32_t)apData[3] << 24);
		}

		int BlockBytes(eBlockCodec aCodec)
		{
			return (aCodec == eBlockCodec_BC1 || aCodec == eBlockCodec_BC4) ? 8 : 16;
		}

		// Plain (non-FourCC) layouts, matched on bit count and channel masks. 24-bit
		// files sometimes carry a stray alpha mask; it is ignored because a 3-byte
		// pixel has no room for alpha.
		bool LegacyFormat(uint32_t alPfFlags, uint32_t alBits, const uint32_t* apMasks, cDdsFormat& aOut)
		{
			const bool bRgb = (alPfFlags & kDDPF_RGB) != 0;
			const bool bLum = (alPfFlags & kDDPF_LUMINANCE) != 0;
			const bool bAlphaOnly = (alPfFlags & kDDPF_ALPHA) && !bRgb && !bLum;
			if(alBits == 8 && (bAlphaOnly || bLum))
			{
				// DevIL handed L8 over as IL_LUMINANCE, which the engine has always
				// stored as ePixelFormat_Alpha; keep that.
				aOut.mFormat = ePixelFormat_Alpha;
				aOut.mlBytesPerPixel = 1;
				return true;
			}
			if(alBits == 16 && bLum && (alPfFlags & kDDPF_ALPHAPIXELS) && apMasks[0] == 0xff && apMasks[3] == 0xff00)
			{
				aOut.mFormat = ePixelFormat_LuminanceAlpha;
				aOut.mlBytesPerPixel = 2;
				return true;
			}
			if(bRgb == false || apMasks[1] != 0xff00) return false;
			const bool bBgr = apMasks[0] == 0xff0000 && apMasks[2] == 0xff;
			const bool bRgbOrder = apMasks[0] == 0xff && apMasks[2] == 0xff0000;
			if(bBgr == false && bRgbOrder == false) return false;
			if(alBits == 24)
			{
				aOut.mFormat = bBgr ? ePixelFormat_BGR : ePixelFormat_RGB;
				aOut.mlBytesPerPixel = 3;
				return true;
			}
			if(alBits == 32)
			{
				aOut.mFormat = bBgr ? ePixelFormat_BGRA : ePixelFormat_RGBA;
				aOut.mlBytesPerPixel = 4;
				aOut.mbForceOpaque = (alPfFlags & kDDPF_ALPHAPIXELS) == 0 || apMasks[3] != 0xff000000;
				return true;
			}
			return false;
		}

		constexpr uint32_t FourCC(char a, char b, char c, char d)
		{
			return (uint32_t)(unsigned char)a | ((uint32_t)(unsigned char)b << 8) |
				   ((uint32_t)(unsigned char)c << 16) | ((uint32_t)(unsigned char)d << 24);
		}
		constexpr uint32_t kFourCC_DX10 = FourCC('D', 'X', '1', '0');

		void SetBlock(cDdsFormat& aOut, ePixelFormat aFormat, eBlockCodec aCodec)
		{
			aOut.mFormat = aFormat;
			aOut.mCodec = aCodec;
			// No engine pixel format for these yet: decode on the CPU.
			aOut.mbMustDecode = aFormat == ePixelFormat_Unknown;
		}

		void SetPixels(cDdsFormat& aOut, ePixelFormat aFormat, int alBytesPerPixel)
		{
			aOut.mFormat = aFormat;
			aOut.mlBytesPerPixel = alBytesPerPixel;
		}

		// Legacy FourCC codes, plus the D3DFMT numbers some writers store there.
		bool FourCCFormat(uint32_t alFourCC, cDdsFormat& aOut)
		{
			switch(alFourCC)
			{
			case FourCC('D', 'X', 'T', '1'): SetBlock(aOut, ePixelFormat_DXT1, eBlockCodec_BC1); return true;
			case FourCC('D', 'X', 'T', '2'):
			case FourCC('D', 'X', 'T', '3'): SetBlock(aOut, ePixelFormat_DXT3, eBlockCodec_BC2); return true;
			case FourCC('D', 'X', 'T', '4'):
			case FourCC('D', 'X', 'T', '5'): SetBlock(aOut, ePixelFormat_DXT5, eBlockCodec_BC3); return true;
			case FourCC('A', 'T', 'I', '1'):
			case FourCC('B', 'C', '4', 'U'): SetBlock(aOut, ePixelFormat_Unknown, eBlockCodec_BC4); return true;
			// Both 'ATI2' and 'BC5U' ship in SOMA; the shader rebuilds Z
			// (kMaterialFlagNormalMapBC5). First BC4 block = Y lands in .r.
			case FourCC('A', 'T', 'I', '2'):
			case FourCC('B', 'C', '5', 'U'): SetBlock(aOut, ePixelFormat_BC5, eBlockCodec_BC5); return true;
			case 36:  SetPixels(aOut, ePixelFormat_RGBA16, 8); return true;          // D3DFMT_A16B16G16R16
			case 51:  SetPixels(aOut, ePixelFormat_LuminanceAlpha, 2); return true;  // D3DFMT_A8L8
			case 113: SetPixels(aOut, ePixelFormat_RGBA16F, 8); return true;         // D3DFMT_A16B16G16R16F
			default: return false;
			}
		}

		// DXGI_FORMAT values from the DX10 extension header. sRGB variants load
		// like their UNORM twins; the engine picks colour space per texture.
		bool DxgiFormat(uint32_t alDxgi, cDdsFormat& aOut)
		{
			switch(alDxgi)
			{
			case 71: case 72: SetBlock(aOut, ePixelFormat_DXT1, eBlockCodec_BC1); return true;
			case 74: case 75: SetBlock(aOut, ePixelFormat_DXT3, eBlockCodec_BC2); return true;
			case 77: case 78: SetBlock(aOut, ePixelFormat_DXT5, eBlockCodec_BC3); return true;
			case 80:          SetBlock(aOut, ePixelFormat_Unknown, eBlockCodec_BC4); return true;
			case 83:          SetBlock(aOut, ePixelFormat_BC5, eBlockCodec_BC5); return true;
			case 95:          SetBlock(aOut, ePixelFormat_Unknown, eBlockCodec_BC6H); return true;
			case 96:          SetBlock(aOut, ePixelFormat_Unknown, eBlockCodec_BC6H); aOut.mbSigned = true; return true;
			case 98: case 99: SetBlock(aOut, ePixelFormat_Unknown, eBlockCodec_BC7); return true;
			case 28: case 29: SetPixels(aOut, ePixelFormat_RGBA, 4); return true;
			case 87: case 91: SetPixels(aOut, ePixelFormat_BGRA, 4); return true;
			case 61: case 65: SetPixels(aOut, ePixelFormat_Alpha, 1); return true;
			case 49:          SetPixels(aOut, ePixelFormat_LuminanceAlpha, 2); return true;
			case 56:          SetPixels(aOut, ePixelFormat_Luminance16, 2); return true;
			case 10:          SetPixels(aOut, ePixelFormat_RGBA16F, 8); return true;
			case 11:          SetPixels(aOut, ePixelFormat_RGBA16, 8); return true;
			default: return false;
			}
		}

		// Pixel format and size of a decoded block texel.
		void DecodedFormat(eBlockCodec aCodec, ePixelFormat& aFormat, int& alBytesPerPixel)
		{
			switch(aCodec)
			{
			case eBlockCodec_BC4:  aFormat = ePixelFormat_Alpha;   alBytesPerPixel = 1; break;
			case eBlockCodec_BC6H: aFormat = ePixelFormat_RGBA16F; alBytesPerPixel = 8; break;
			default:               aFormat = ePixelFormat_RGBA;    alBytesPerPixel = 4; break;
			}
		}

		// Decode one w x h block-compressed slice into tightly packed pixels.
		void DecodeSlice(eBlockCodec aCodec, bool abSigned, const unsigned char* apSrc, int alW, int alH, unsigned char* apDst)
		{
			ePixelFormat format;
			int lBpp;
			DecodedFormat(aCodec, format, lBpp);
			const int lBlockBytes = BlockBytes(aCodec);
			unsigned char vBlock[4 * 4 * 8];
			for(int by = 0; by < (alH + 3) / 4; ++by)
			for(int bx = 0; bx < (alW + 3) / 4; ++bx, apSrc += lBlockBytes)
			{
				switch(aCodec)
				{
				case eBlockCodec_BC1: bcdec_bc1(apSrc, vBlock, 4 * 4); break;
				case eBlockCodec_BC2: bcdec_bc2(apSrc, vBlock, 4 * 4); break;
				case eBlockCodec_BC3: bcdec_bc3(apSrc, vBlock, 4 * 4); break;
				case eBlockCodec_BC7: bcdec_bc7(apSrc, vBlock, 4 * 4); break;
				case eBlockCodec_BC4: bcdec_bc4(apSrc, vBlock, 4); break;
				case eBlockCodec_BC5:
				{
					// RG8 -> RGBA8 with B = 0, A = 255.
					unsigned char vRG[4 * 4 * 2];
					bcdec_bc5(apSrc, vRG, 4 * 2);
					for(int i = 0; i < 16; ++i)
					{
						vBlock[i * 4 + 0] = vRG[i * 2 + 0];
						vBlock[i * 4 + 1] = vRG[i * 2 + 1];
						vBlock[i * 4 + 2] = 0;
						vBlock[i * 4 + 3] = 255;
					}
					break;
				}
				case eBlockCodec_BC6H:
				{
					// RGB half -> RGBA half with A = 1.0. Pitch counts halves.
					uint16_t vRGB[4 * 4 * 3];
					bcdec_bc6h_half(apSrc, vRGB, 4 * 3, abSigned ? 1 : 0);
					uint16_t* pOut = reinterpret_cast<uint16_t*>(vBlock);
					for(int i = 0; i < 16; ++i)
					{
						pOut[i * 4 + 0] = vRGB[i * 3 + 0];
						pOut[i * 4 + 1] = vRGB[i * 3 + 1];
						pOut[i * 4 + 2] = vRGB[i * 3 + 2];
						pOut[i * 4 + 3] = 0x3c00;
					}
					break;
				}
				default: return;
				}
				const int lRows = std::min(4, alH - by * 4), lCols = std::min(4, alW - bx * 4);
				for(int y = 0; y < lRows; ++y)
					memcpy(apDst + ((size_t)(by * 4 + y) * alW + bx * 4) * lBpp, vBlock + y * 4 * lBpp, (size_t)lCols * lBpp);
			}
		}
	}

	//////////////////////////////////////////////////////////////////////////
	// CONSTRUCTORS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cBitmapLoaderDDS::cBitmapLoaderDDS()
	{
		AddSupportedExtension("dds");
	}

	cBitmapLoaderDDS::~cBitmapLoaderDDS()
	{
	}

	//-----------------------------------------------------------------------

	//////////////////////////////////////////////////////////////////////////
	// PUBLIC METHODS
	//////////////////////////////////////////////////////////////////////////

	//-----------------------------------------------------------------------

	cBitmap* cBitmapLoaderDDS::LoadBitmap(const tWString& asFile, tBitmapLoadFlag aFlags)
	{
		std::vector<unsigned char> vData;
		if(ReadImageFile(asFile, vData) == false) return NULL;
		return LoadFromMemory(vData.data(), vData.size(), aFlags, asFile);
	}

	//-----------------------------------------------------------------------

	bool cBitmapLoaderDDS::SaveBitmap(cBitmap* apBitmap, const tWString& asFile, tBitmapSaveFlag aFlags)
	{
		HPL_Error("System", false, "Saving DDS is not supported ('%s')", cString::To8Char(asFile).c_str());
		return false;
	}

	//-----------------------------------------------------------------------

	cBitmap* cBitmapLoaderDDS::LoadFromMemory(const unsigned char* apData, size_t alSize,
											  tBitmapLoadFlag aFlags, const tWString& asName)
	{
		auto Fail = [&](const char* asReason) -> cBitmap* {
			HPL_Warning("System", false, "Could not load DDS '%s': %s", cString::To8Char(asName).c_str(), asReason);
			return NULL;
		};

		if(alSize < 128 || alSize > INT_MAX || memcmp(apData, "DDS ", 4) != 0)
			return Fail("not a DDS file");
		const unsigned char* pHeader = apData + 4;
		if(ReadU32(pHeader) != 124 || ReadU32(pHeader + 72) != 32)
			return Fail("bad header size");

		const uint32_t lFlags = ReadU32(pHeader + 4);
		const int lHeight = (int)ReadU32(pHeader + 8);
		const int lWidth = (int)ReadU32(pHeader + 12);
		const uint32_t lHeaderDepth = ReadU32(pHeader + 20);
		const uint32_t lMipCount = ReadU32(pHeader + 24);
		const uint32_t lPfFlags = ReadU32(pHeader + 76);
		const uint32_t lFourCC = ReadU32(pHeader + 80);
		const uint32_t lBitCount = ReadU32(pHeader + 84);
		const uint32_t vMasks[4] = { ReadU32(pHeader + 88), ReadU32(pHeader + 92),
									 ReadU32(pHeader + 96), ReadU32(pHeader + 100) };
		const uint32_t lCaps2 = ReadU32(pHeader + 108);

		////////////////////////////////////////
		// Pixel format and container layout
		cDdsFormat format;
		size_t lDataOffset = 128;
		int lLayers = 1;
		bool bCube = (lCaps2 & kDDSCAPS2_CUBEMAP) != 0;
		bool bVolume = (lCaps2 & kDDSCAPS2_VOLUME) != 0;
		const bool bDX10 = (lPfFlags & kDDPF_FOURCC) && lFourCC == kFourCC_DX10;
		char sCode[32];
		if(bDX10)
		{
			// DDS_HEADER_DXT10: dxgiFormat, resourceDimension, miscFlag, arraySize, miscFlags2.
			if(alSize < 148) return Fail("truncated DX10 header");
			lDataOffset = 148;
			const uint32_t lDxgi = ReadU32(apData + 128);
			if(DxgiFormat(lDxgi, format) == false)
			{
				snprintf(sCode, sizeof(sCode), "unsupported DXGI format %u", lDxgi);
				return Fail(sCode);
			}
			bVolume = bVolume || ReadU32(apData + 132) == kDX10_DIMENSION_TEXTURE3D;
			bCube = bCube || (ReadU32(apData + 136) & kDX10_MISC_TEXTURECUBE);
			const uint32_t lArraySize = ReadU32(apData + 140);
			if(lArraySize > (uint32_t)kMaxDepth) return Fail("bad array size");
			lLayers = (int)std::max<uint32_t>(1, lArraySize);
		}
		else if(lPfFlags & kDDPF_FOURCC)
		{
			if(FourCCFormat(lFourCC, format) == false)
			{
				snprintf(sCode, sizeof(sCode), "unsupported FourCC 0x%08x", lFourCC);
				return Fail(sCode);
			}
		}
		else if(LegacyFormat(lPfFlags, lBitCount, vMasks, format) == false)
		{
			return Fail("unsupported pixel format");
		}

		if(lWidth <= 0 || lHeight <= 0 || lWidth > kMaxDimension || lHeight > kMaxDimension)
			return Fail("bad dimensions");
		if(bCube && bVolume) return Fail("cube volume");
		if(bCube && bDX10 == false && (lCaps2 & kDDSCAPS2_ALLFACES) != kDDSCAPS2_ALLFACES)
			return Fail("incomplete cube map");
		if(bCube && lWidth != lHeight) return Fail("cube faces are not square");
		const int lDepth = bVolume ? (int)std::max<uint32_t>(1, lHeaderDepth) : 1;
		if(lDepth > kMaxDepth) return Fail("bad depth");
		const int lFaces = bCube ? 6 : 1;

		int lMips = (lFlags & kDDSD_MIPMAPCOUNT) ? (int)std::max<uint32_t>(1, lMipCount) : 1;
		int lFullChain = 1;
		for(int lMax = std::max(std::max(lWidth, lHeight), lDepth); lMax > 1; lMax >>= 1) ++lFullChain;
		if(lMips > lFullChain) return Fail("more mips than the image size allows");

		////////////////////////////////////////
		// Size every surface and check the payload before allocating.
		const bool bCompressed = format.mCodec != eBlockCodec_None;
		std::vector<size_t> vMipBytes(lMips);
		size_t lChainBytes = 0;
		for(int mip = 0; mip < lMips; ++mip)
		{
			const size_t w = std::max(1, lWidth >> mip), h = std::max(1, lHeight >> mip);
			const size_t d = std::max(1, lDepth >> mip);
			vMipBytes[mip] = bCompressed ? ((w + 3) / 4) * ((h + 3) / 4) * BlockBytes(format.mCodec) * d
										 : w * h * format.mlBytesPerPixel * d;
			lChainBytes += vMipBytes[mip];
		}
		const size_t lImages = (size_t)lLayers * lFaces;
		if(lChainBytes > INT_MAX || (alSize - lDataOffset) / lImages < lChainBytes)
			return Fail("file is truncated");

		const bool bDecode = bCompressed && (format.mbMustDecode || (aFlags & eBitmapLoadFlag_ForceNoCompression));
		ePixelFormat outFormat = format.mFormat;
		int lOutBpp = format.mlBytesPerPixel;
		if(bDecode) DecodedFormat(format.mCodec, outFormat, lOutBpp);

		cBitmap* pBitmap = hplNew(cBitmap, ());
		if(lImages > 1 || lMips > 1) pBitmap->SetUpData((int)lImages, lMips);
		pBitmap->SetSize(cVector3l(lWidth, lHeight, lDepth));
		pBitmap->SetPixelFormat(outFormat);
		pBitmap->SetIsCompressed(bCompressed && !bDecode);
		// Matches the old loaders: block formats reported 4 (BC5: 1).
		pBitmap->SetBytesPerPixel((char)(bCompressed && !bDecode ? (format.mCodec == eBlockCodec_BC5 ? 1 : 4) : lOutBpp));

		// DDS order: for each array layer, for each face, the whole mip chain.
		const unsigned char* pSrc = apData + lDataOffset;
		std::vector<unsigned char> vScratch;
		for(size_t image = 0; image < lImages; ++image)
		for(int mip = 0; mip < lMips; ++mip)
		{
			cBitmapData* pOut = pBitmap->GetData((int)image, mip);
			const int w = std::max(1, lWidth >> mip), h = std::max(1, lHeight >> mip);
			const int d = std::max(1, lDepth >> mip);
			if(bDecode)
			{
				const size_t lSliceIn = vMipBytes[mip] / d, lSliceOut = (size_t)w * h * lOutBpp;
				vScratch.assign(lSliceOut * d, 0);
				for(int z = 0; z < d; ++z)
					DecodeSlice(format.mCodec, format.mbSigned, pSrc + lSliceIn * z, w, h, vScratch.data() + lSliceOut * z);
				pOut->SetData(vScratch.data(), (int)vScratch.size());
			}
			else if(format.mbForceOpaque)
			{
				vScratch.assign(pSrc, pSrc + vMipBytes[mip]);
				for(size_t i = 3; i < vScratch.size(); i += 4) vScratch[i] = 0xff;
				pOut->SetData(vScratch.data(), (int)vScratch.size());
			}
			else
			{
				pOut->SetData(pSrc, (int)vMipBytes[mip]);
			}
			pSrc += vMipBytes[mip];
		}
		return pBitmap;
	}

	//-----------------------------------------------------------------------
}
