#include "engine/render/etc2.h"

#include <algorithm>
#include <climits>
#include <cmath>

namespace rage {
namespace {

// Pixels are numbered down the columns: pixel n is at x = n / 4, y = n % 4.
constexpr int kModifier[8][2] = {{2, 8}, {5, 17}, {9, 29}, {13, 42}, {18, 60}, {24, 80}, {33, 106}, {47, 183}};
constexpr int kDistance[8] = {3, 6, 11, 16, 23, 32, 41, 64};
constexpr int kAlpha[16][8] = {
    {-3, -6, -9, -15, 2, 5, 8, 14}, {-3, -7, -10, -13, 2, 6, 9, 12}, {-2, -5, -8, -13, 1, 4, 7, 12},
    {-2, -4, -6, -13, 1, 3, 5, 12}, {-3, -6, -8, -12, 2, 5, 7, 11},  {-3, -7, -9, -11, 2, 6, 8, 10},
    {-4, -7, -8, -11, 3, 6, 7, 10}, {-3, -5, -8, -11, 2, 4, 7, 10},  {-2, -6, -8, -10, 1, 5, 7, 9},
    {-2, -5, -8, -10, 1, 4, 7, 9},  {-2, -4, -8, -10, 1, 3, 7, 9},   {-2, -5, -7, -10, 1, 4, 6, 9},
    {-3, -4, -7, -10, 2, 3, 6, 9},  {-1, -2, -3, -10, 0, 1, 2, 9},   {-4, -6, -8, -9, 3, 5, 7, 8},
    {-3, -5, -7, -9, 2, 4, 6, 8}};

int clamp8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
int from4(int v) { return v << 4 | v; }
int from5(int v) { return v << 3 | v >> 2; }
int from6(int v) { return v << 2 | v >> 4; }
int from7(int v) { return v << 1 | v >> 6; }

uint64_t load(const uint8_t* b) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v = v << 8 | b[i];
    return v;
}
void store(uint64_t v, uint8_t* b) {
    for (int i = 0; i < 8; ++i) b[i] = uint8_t(v >> (56 - 8 * i));
}

// ---- Encoding ----------------------------------------------------------------------------------

// Eight numbers at a time, on whatever the processor has for that.
using Eight = int16_t __attribute__((vector_size(16)));
using Sixteen = uint8_t __attribute__((vector_size(16)));
using EightWide = int32_t __attribute__((vector_size(32)));
constexpr Eight kSmall = {6, 15, 27, 39, 54, 72, 99, 141}, kLarge = {24, 51, 87, 126, 180, 240, 318, 549};  // kModifier times 3, by table

Eight apart(Eight a, Eight b) {
    const Eight d = a - b, below = d < 0;
    return (d ^ below) - below;
}

struct Half {
    int sum[3] = {};
    int16_t spread[8];  // per pixel, r + g + b
    uint8_t pixel[8];   // number within the block
};

// Best table for one half with the given base colour. A modifier moves all channels alike, so only the
// distance along grey matters. Returns that part of the error times 3. `before`: the error without any modifier.
int chooseTable(const Half& h, const int base[3], int& table, uint32_t& bits, int& before) {
    const int grey = base[0] + base[1] + base[2];
    EightWide error = {};  // by table
    before = 0;
    for (int i = 0; i < 8; ++i) {
        const int d = h.spread[i] - grey;
        before += d * d;
        const Eight m = Eight{} + int16_t(std::abs(d)), a = apart(m, kSmall), b = apart(m, kLarge), nearer = b < a;
        const EightWide e = __builtin_convertvector((b & nearer) | (a & ~nearer), EightWide);
        error += e * e;
    }
    table = 0;
    for (int t = 1; t < 8; ++t)
        if (error[t] < error[table]) table = t;
    const int a = kSmall[table], b = kLarge[table];
    bits = 0;
    for (int i = 0; i < 8; ++i) {
        const int d = h.spread[i] - grey, m = std::abs(d);
        bits |= (uint32_t(std::abs(m - b) < std::abs(m - a)) | uint32_t(d < 0) << 16) << h.pixel[i];
    }
    return error[table];
}

uint64_t encodePlanar(const uint8_t* px, int& error) {
    // Least squares fit of o + x * h + y * v per channel over the 4x4 grid.
    int o[3], h[3], v[3], oq[3], hq[3], vq[3];
    for (int c = 0; c < 3; ++c) {
        int sum = 0, sx = 0, sy = 0;
        for (int i = 0; i < 16; ++i) {
            const int p = px[i * 4 + c];
            sum += p, sx += p * (2 * (i % 4) - 3), sy += p * (2 * (i / 4) - 3);
        }
        // Slopes are sx / 40 and sy / 40 per pixel; the far corners are 4 pixels away.
        const float mean = float(sum) / 16, dx = float(sx) / 40, dy = float(sy) / 40, zero = mean - 1.5f * (dx + dy);
        const float limit = c == 1 ? 127 : 63;
        auto quantize = [&](float f) { return int(std::min(std::max(f, 0.0f), 255.0f) * limit / 255 + 0.5f); };
        auto expand = [&](int q) { return c == 1 ? from7(q) : from6(q); };
        oq[c] = quantize(zero), hq[c] = quantize(zero + 4 * dx), vq[c] = quantize(zero + 4 * dy);
        o[c] = expand(oq[c]), h[c] = expand(hq[c]), v[c] = expand(vq[c]);
    }
    error = 0;
    for (int i = 0; i < 16; ++i)
        for (int c = 0; c < 3; ++c) {
            const int d = clamp8((i % 4 * (h[c] - o[c]) + i / 4 * (v[c] - o[c]) + 4 * o[c] + 2) >> 2) - px[i * 4 + c];
            error += d * d;
        }
    uint64_t b = 0;
    auto put = [&](int value, int shift) { b |= uint64_t(uint32_t(value)) << shift; };
    put(oq[0], 57), put(oq[1] >> 6, 56), put(oq[1] & 63, 49);
    put(oq[2] >> 5, 48), put(oq[2] >> 3 & 3, 43), put(oq[2] & 7, 39);
    put(hq[0] >> 1, 34), put(1, 33), put(hq[0] & 1, 32);
    put(hq[1], 25), put(hq[2], 19), put(vq[0], 13), put(vq[1], 6), put(vq[2], 0);
    // The mode is signalled by red and green staying in range and blue leaving it.
    auto field = [&](int shift) { return int(b >> shift & 31) + (int(b >> (shift - 3) & 7) ^ 4) - 4; };
    if (field(59) < 0) put(1, 63);
    if (field(51) < 0) put(1, 55);
    if (int(b >> 43 & 3) + int(b >> 40 & 3) > 3) put(7, 45);
    else put(1, 42);
    return b;
}

// ---- Decoding ----------------------------------------------------------------------------------

void paint(const int color[4][3], uint64_t b, uint8_t* out) {
    for (int n = 0; n < 16; ++n) {
        const int* c = color[(b >> (16 + n) & 1) << 1 | (b >> n & 1)];
        uint8_t* o = out + (n % 4 * 4 + n / 4) * 4;
        for (int k = 0; k < 3; ++k) o[k] = uint8_t(clamp8(c[k]));
        o[3] = 255;
    }
}

}  // namespace

void encodeEtc2Rgb(const uint8_t* px, uint8_t* out) {
    uint64_t best = 0;
    int bestError = INT_MAX;
    int grey[16], energy[3] = {};
    for (int i = 0; i < 16; ++i) {
        grey[i] = px[i * 4] + px[i * 4 + 1] + px[i * 4 + 2];
        for (int c = 0; c < 3; ++c) energy[c] += px[i * 4 + c] * px[i * 4 + c];
    }
    const int total = energy[0] + energy[1] + energy[2];
    for (int flip = 0; flip < 2; ++flip) {
        Half half[2];
        int count[2] = {};
        for (int n = 0; n < 16; ++n) {
            const int x = n / 4, y = n % 4, k = (flip ? y : x) >> 1, i = y * 4 + x;
            Half& h = half[k];
            for (int c = 0; c < 3; ++c) h.sum[c] += px[i * 4 + c];
            h.spread[count[k]] = int16_t(grey[i]), h.pixel[count[k]++] = uint8_t(n);
        }
        int q[2][3], base[2][3];
        bool close = true;
        for (int k = 0; k < 2; ++k)
            for (int c = 0; c < 3; ++c) q[k][c] = (half[k].sum[c] * 31 + 1020) / 2040;
        for (int c = 0; c < 3; ++c) close &= q[1][c] - q[0][c] >= -4 && q[1][c] - q[0][c] <= 3;
        for (int k = 0; k < 2; ++k)
            for (int c = 0; c < 3; ++c) {
                if (!close) q[k][c] = (half[k].sum[c] * 15 + 1020) / 2040;
                base[k][c] = close ? from5(q[k][c]) : from4(q[k][c]);
            }
        int table[2] = {}, along = 0, error = total;
        uint32_t bits[2] = {};
        for (int k = 0; k < 2; ++k) {
            int before;
            along += chooseTable(half[k], base[k], table[k], bits[k], before);
            // Whole error = |p - base|^2 over the half, with its part along grey replaced.
            for (int c = 0; c < 3; ++c) error += base[k][c] * (8 * base[k][c] - 2 * half[k].sum[c]);
            along -= before;
        }
        error += along / 3;
        if (error >= bestError) continue;
        bestError = error;
        best = uint64_t(table[0]) << 37 | uint64_t(table[1]) << 34 | uint64_t(close) << 33 | uint64_t(flip) << 32 |
               (bits[0] | bits[1]);
        for (int c = 0; c < 3; ++c) {
            const int shift = 56 - 8 * c;
            best |= close ? uint64_t(q[0][c] << 3 | ((q[1][c] - q[0][c]) & 7)) << shift
                          : uint64_t(q[0][c] << 4 | q[1][c]) << shift;
        }
    }
    if (bestError > 48) {  // smooth gradients
        int error;
        const uint64_t planar = encodePlanar(px, error);
        if (error < bestError) best = planar;
    }
    store(best, out);
}

void encodeEacAlpha(const uint8_t* px, uint8_t* out) {
    int lo = 255, hi = 0;
    for (int i = 0; i < 16; ++i) lo = std::min<int>(lo, px[i * 4 + 3]), hi = std::max<int>(hi, px[i * 4 + 3]);
    if (lo == hi) {
        store(uint64_t(lo) << 56 | uint64_t(1) << 52 | uint64_t(13) << 48 | 0x924924924924ull, out);  // all index 4: +0
        return;
    }
    Sixteen alpha;  // down the columns
    for (int n = 0; n < 16; ++n) alpha[n] = px[(n % 4 * 4 + n / 4) * 4 + 3];
    Sixteen best = {};
    uint64_t head = 0;
    int bestError = INT_MAX;
    for (int t = 0; t < 16 && bestError; ++t) {
        const int* row = kAlpha[t];
        const int span = row[7] - row[3], m = std::min(15, std::max(1, (hi - lo + span - 1) / span));
        const int base = clamp8((lo - row[3] * m + hi - row[7] * m + 1) / 2);
        Sixteen near = Sixteen{} + uint8_t(255), pick = {};  // the first of those that are equally near
        for (int k = 0; k < 8; ++k) {
            const Sixteen value = Sixteen{} + uint8_t(clamp8(base + row[k] * m));
            const Sixteen d = value > alpha ? value - alpha : alpha - value;
            const auto nearer = d < near;
            near = nearer ? d : near, pick = nearer ? Sixteen{} + uint8_t(k) : pick;
        }
        int error = 0;
        for (int n = 0; n < 16; ++n) error += near[n] * near[n];
        if (error < bestError) bestError = error, best = pick, head = uint64_t(base) << 56 | uint64_t(m) << 52 | uint64_t(t) << 48;
    }
    for (int n = 0; n < 16; ++n) head |= uint64_t(best[n]) << (45 - 3 * n);
    store(head, out);
}

void decodeEtc2Rgb(const uint8_t* in, uint8_t* out) {
    const uint64_t b = load(in);
    auto get = [&](int low, int bits) { return int(b >> low & ((1u << bits) - 1)); };
    int base[2][3];
    if (!get(33, 1)) {
        for (int c = 0; c < 3; ++c) base[0][c] = from4(get(60 - 8 * c, 4)), base[1][c] = from4(get(56 - 8 * c, 4));
    } else {
        for (int c = 0; c < 3; ++c) {
            const int first = get(59 - 8 * c, 5), second = first + (get(56 - 8 * c, 3) ^ 4) - 4;
            if (second >= 0 && second <= 31) {
                base[0][c] = from5(first), base[1][c] = from5(second);
                continue;
            }
            int p[4][3];
            if (c == 0) {  // "T"
                const int d = kDistance[get(34, 2) << 1 | get(32, 1)];
                const int one[3] = {get(59, 2) << 2 | get(56, 2), get(52, 4), get(48, 4)};
                for (int k = 0; k < 3; ++k) {
                    p[0][k] = from4(one[k]), p[2][k] = from4(get(44 - 4 * k, 4));
                    p[1][k] = p[2][k] + d, p[3][k] = p[2][k] - d;
                }
            } else if (c == 1) {  // "H"
                const int one[3] = {get(59, 4), get(56, 3) << 1 | get(52, 1), get(51, 1) << 3 | get(47, 3)};
                const int two[3] = {get(43, 4), get(39, 4), get(35, 4)};
                const bool order = (one[0] << 8 | one[1] << 4 | one[2]) >= (two[0] << 8 | two[1] << 4 | two[2]);
                const int d = kDistance[get(34, 1) << 2 | get(32, 1) << 1 | int(order)];
                for (int k = 0; k < 3; ++k) {
                    p[0][k] = from4(one[k]) + d, p[1][k] = from4(one[k]) - d;
                    p[2][k] = from4(two[k]) + d, p[3][k] = from4(two[k]) - d;
                }
            } else {  // planar
                const int o[3] = {from6(get(57, 6)), from7(get(56, 1) << 6 | get(49, 6)),
                                  from6(get(48, 1) << 5 | get(43, 2) << 3 | get(39, 3))};
                const int h[3] = {from6(get(34, 5) << 1 | get(32, 1)), from7(get(25, 7)), from6(get(19, 6))};
                const int v[3] = {from6(get(13, 6)), from7(get(6, 7)), from6(get(0, 6))};
                for (int i = 0; i < 16; ++i) {
                    for (int k = 0; k < 3; ++k)
                        out[i * 4 + k] = uint8_t(clamp8((i % 4 * (h[k] - o[k]) + i / 4 * (v[k] - o[k]) + 4 * o[k] + 2) >> 2));
                    out[i * 4 + 3] = 255;
                }
                return;
            }
            paint(p, b, out);
            return;
        }
    }
    const int table[2] = {get(37, 3), get(34, 3)};
    for (int n = 0; n < 16; ++n) {
        const int x = n / 4, y = n % 4, k = (get(32, 1) ? y : x) >> 1;
        int m = kModifier[table[k]][b >> n & 1];
        if (b >> (16 + n) & 1) m = -m;
        uint8_t* o = out + (y * 4 + x) * 4;
        for (int c = 0; c < 3; ++c) o[c] = uint8_t(clamp8(base[k][c] + m));
        o[3] = 255;
    }
}

void decodeEtc2Rgba(const uint8_t* in, uint8_t* out) {
    decodeEtc2Rgb(in + 8, out);
    const uint64_t b = load(in);
    const int base = int(b >> 56), m = int(b >> 52 & 15);
    const int* row = kAlpha[b >> 48 & 15];
    for (int n = 0; n < 16; ++n)
        out[(n % 4 * 4 + n / 4) * 4 + 3] = uint8_t(clamp8(base + row[b >> (45 - 3 * n) & 7] * m));
}

}  // namespace rage
