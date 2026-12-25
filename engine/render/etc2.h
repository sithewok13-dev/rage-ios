// ETC2 blocks: the compressed format that every iPhone GPU can sample. BC is limited to recent ones.
// All blocks are 4x4 pixels; pixel data is 16 RGBA8 pixels, row by row.
#pragma once
#include <cstdint>

namespace rage {

void encodeEtc2Rgb(const uint8_t* rgba, uint8_t* block8);     // ignores alpha
void encodeEacAlpha(const uint8_t* rgba, uint8_t* block8);    // the alpha half of a 16 byte block
void decodeEtc2Rgb(const uint8_t* block8, uint8_t* rgba);     // writes alpha 255
void decodeEtc2Rgba(const uint8_t* block16, uint8_t* rgba);   // alpha half first, then colour

}  // namespace rage
