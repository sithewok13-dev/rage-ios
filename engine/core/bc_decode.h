// Block-compressed texture decoding, for GPUs that cannot sample BC formats and for the
// software renderer. Each call turns one block into 4x4 RGBA8 pixels, row by row.
#pragma once
#include <cstdint>

namespace rage {

void decodeBC1(const uint8_t block[8], uint8_t out[64]);
void decodeBC2(const uint8_t block[16], uint8_t out[64]);
void decodeBC3(const uint8_t block[16], uint8_t out[64]);
void decodeBC4(const uint8_t block[8], uint8_t out[64]);   // r, r, r, 255
void decodeBC5(const uint8_t block[16], uint8_t out[64]);  // r, g, 0, 255

// Quick encoder (bounding-box end points, opaque). Good enough for generated content and tests.
void encodeBC1(const uint8_t rgba[64], uint8_t block[8]);
// The same for what is not a colour but how a surface leans and shines: the least sum of errors, not of squares, so that
// what most of the block has is kept and what few pixels have gives way. Takes about 1 microsecond instead of 0.2.
void encodeBC1Leaning(const uint8_t rgba[64], uint8_t block[8]);

}  // namespace rage
