#include "engine/core/bc_decode.h"

#include <algorithm>
#include <climits>
#include <utility>

namespace rage {
namespace {

void expand565(uint32_t c, int out[3]) {
    int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    out[0] = (r << 3) | (r >> 2), out[1] = (g << 2) | (g >> 4), out[2] = (b << 3) | (b >> 2);
}

// BC2 and BC3 always use the four-colour mode; BC1 picks by comparing the end points.
void colorBlock(const uint8_t* b, uint8_t* out, bool allowThreeColor) {
    uint32_t c0 = b[0] | b[1] << 8, c1 = b[2] | b[3] << 8;
    int p[4][4] = {{0, 0, 0, 255}, {0, 0, 0, 255}, {0, 0, 0, 255}, {0, 0, 0, 255}};
    expand565(c0, p[0]);
    expand565(c1, p[1]);
    if (c0 > c1 || !allowThreeColor) {
        for (int i = 0; i < 3; ++i) {
            p[2][i] = (2 * p[0][i] + p[1][i] + 1) / 3;
            p[3][i] = (p[0][i] + 2 * p[1][i] + 1) / 3;
        }
    } else {
        for (int i = 0; i < 3; ++i) p[2][i] = (p[0][i] + p[1][i]) / 2;
        p[3][3] = 0;
    }
    uint32_t bits = b[4] | b[5] << 8 | b[6] << 16 | uint32_t(b[7]) << 24;
    for (int i = 0; i < 16; ++i, bits >>= 2)
        for (int c = 0; c < 4; ++c) out[i * 4 + c] = uint8_t(p[bits & 3][c]);
}

// Writes one channel, leaving the rest of each pixel alone.
void scalarBlock(const uint8_t* b, uint8_t* out) {
    int p[8] = {b[0], b[1]};
    if (p[0] > p[1]) {
        for (int i = 1; i < 7; ++i) p[i + 1] = ((7 - i) * p[0] + i * p[1] + 3) / 7;
    } else {
        for (int i = 1; i < 5; ++i) p[i + 1] = ((5 - i) * p[0] + i * p[1] + 2) / 5;
        p[6] = 0, p[7] = 255;
    }
    uint64_t bits = 0;
    for (int i = 0; i < 6; ++i) bits |= uint64_t(b[2 + i]) << (8 * i);
    for (int i = 0; i < 16; ++i, bits >>= 3) out[i * 4] = uint8_t(p[bits & 7]);
}

}  // namespace

void decodeBC1(const uint8_t* b, uint8_t* out) { colorBlock(b, out, true); }

void decodeBC2(const uint8_t* b, uint8_t* out) {
    colorBlock(b + 8, out, false);
    for (int i = 0; i < 16; ++i) out[i * 4 + 3] = uint8_t(((b[i / 2] >> (i % 2 * 4)) & 15) * 17);
}

void decodeBC3(const uint8_t* b, uint8_t* out) {
    colorBlock(b + 8, out, false);
    scalarBlock(b, out + 3);
}

void decodeBC4(const uint8_t* b, uint8_t* out) {
    scalarBlock(b, out);
    for (int i = 0; i < 16; ++i) out[i * 4 + 1] = out[i * 4 + 2] = out[i * 4], out[i * 4 + 3] = 255;
}

void decodeBC5(const uint8_t* b, uint8_t* out) {
    scalarBlock(b, out);
    scalarBlock(b + 8, out + 1);
    for (int i = 0; i < 16; ++i) out[i * 4 + 2] = 0, out[i * 4 + 3] = 255;
}

void encodeBC1(const uint8_t* px, uint8_t* b) {
    int lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0};
    for (int i = 0; i < 16; ++i)
        for (int c = 0; c < 3; ++c) {
            lo[c] = std::min<int>(lo[c], px[i * 4 + c]);
            hi[c] = std::max<int>(hi[c], px[i * 4 + c]);
        }
    auto pack = [](const int* c) {
        return uint32_t((c[0] * 31 + 127) / 255) << 11 | uint32_t((c[1] * 63 + 127) / 255) << 5 |
               uint32_t((c[2] * 31 + 127) / 255);
    };
    uint32_t c0 = pack(hi), c1 = pack(lo), bits = 0;
    if (c0 < c1) std::swap(c0, c1);
    if (c0 != c1) {
        uint8_t head[8] = {uint8_t(c0), uint8_t(c0 >> 8), uint8_t(c1), uint8_t(c1 >> 8), 0xE4, 0, 0, 0};
        uint8_t palette[64];  // the first row spells out palette entries 0..3
        colorBlock(head, palette, true);
        for (int i = 15; i >= 0; --i) {
            int best = INT_MAX, pick = 0;
            for (int k = 0; k < 4; ++k) {
                int e = 0;
                for (int c = 0; c < 3; ++c) {
                    int d = px[i * 4 + c] - palette[k * 4 + c];
                    e += d * d;
                }
                if (e < best) best = e, pick = k;
            }
            bits = bits << 2 | uint32_t(pick);
        }
    }
    for (int i = 0; i < 2; ++i) b[i] = uint8_t(c0 >> (8 * i)), b[2 + i] = uint8_t(c1 >> (8 * i));
    for (int i = 0; i < 4; ++i) b[4 + i] = uint8_t(bits >> (8 * i));
}

}  // namespace rage
