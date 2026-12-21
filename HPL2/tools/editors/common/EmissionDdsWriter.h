// Uncompressed A8R8G8B8 DDS with a full mip chain: a cube map (6 faces) or a 2D texture (1).
#ifndef EMISSION_DDS_WRITER_H
#define EMISSION_DDS_WRITER_H

#include "EmissionBakeCore.h"

#include <cstdint>
#include <string>
#include <vector>

namespace emission {

// The whole file, header included. Empty if the faces are not 1 or 6 equal mip chains.
std::vector<uint8_t> EncodeDds(const std::vector<std::vector<Image>>& avFaces);
// One level, no mips: A16B16G16R16F (HDR) and A8R8G8B8 with the image's alpha.
// Empty if the image is.
std::vector<uint8_t> EncodeDdsFloat(const Image4& aImage);
std::vector<uint8_t> EncodeDdsRgba(const Image4& aImage);
// IEEE half of a float, rounded to nearest; overflow gives the largest finite half.
uint16_t ToHalf(float afX);
bool WriteFile(const std::string& asPath, const std::vector<uint8_t>& avData);
// FNV-1a, for naming a bake after its content.
uint32_t Hash32(const std::vector<uint8_t>& avData);

} // namespace emission

#endif
