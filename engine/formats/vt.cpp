// See vt.h. The format was worked out from the files themselves.
//
// The JPEG XR part implements the subset of ITU-T T.832 that the page streams use. Its code tables
// and transform constants were checked against jxrlib, which asks for this notice:
//
//   Copyright (c) Microsoft Corp. All rights reserved.
//   Redistribution and use in source and binary forms, with or without modification, are permitted
//   provided that the following conditions are met:
//   - Redistributions of source code must retain the above copyright notice, this list of conditions
//     and the following disclaimer.
//   - Redistributions in binary form must reproduce the above copyright notice, this list of
//     conditions and the following disclaimer in the documentation and/or other materials provided
//     with the distribution.
//   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR
//   IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND
//   FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR
//   CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
//   DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
//   DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
//   IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT
//   OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
#include "vt.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

namespace rage {
namespace {

uint32_t le16(const uint8_t* p) { return p[0] | p[1] << 8; }
uint32_t le32(const uint8_t* p) { return le16(p) | le16(p + 2) << 16; }
uint64_t le64(const uint8_t* p) { return le32(p) | uint64_t(le32(p + 4)) << 32; }
uint32_t be16(const uint8_t* p) { return p[0] << 8 | p[1]; }
uint32_t be32(const uint8_t* p) { return be16(p) << 16 | be16(p + 2); }
uint8_t clampByte(int v) { return uint8_t(v < 0 ? 0 : v > 255 ? 255 : v); }

// ---------------------------------------------------------------------------------------------
// Bits, most significant first. Reads past the end give zeros and are reported by overrun().

class BitReader {
public:
    BitReader(const uint8_t* p, size_t n) : p_(p), end_(p + n), left_(int64_t(n) * 8) {}

    uint32_t peek(int n) {  // 1..25
        if (have_ < n) fill();
        return uint32_t(acc_ >> (64 - n));
    }
    void skip(int n) {
        if (have_ < n) fill();
        acc_ <<= n;
        have_ -= n;
        left_ -= n;
    }
    uint32_t get(int n) {
        if (n == 0) return 0;
        uint32_t v = peek(n);
        skip(n);
        return v;
    }
    int bit() { return int(get(1)); }
    int negate(int v) { return bit() ? -v : v; }
    void align() { skip(int(left_ & 7)); }
    bool overrun() const { return left_ < 0; }

private:
    const uint8_t *p_, *end_;
    int64_t left_;
    uint64_t acc_ = 0;
    int have_ = 0;

    void fill() {
        while (have_ <= 56) {
            if (p_ < end_) acc_ |= uint64_t(*p_++) << (56 - have_);
            have_ += 8;
        }
    }
};

// ---------------------------------------------------------------------------------------------
// JPEG XR adaptive prefix codes. Each alphabet has up to five fixed tables; running statistics
// move the decoder between them.

struct Code { uint8_t bits, length; };

struct PrefixTable {
    uint8_t symbol[256] = {}, length[256] = {};
    PrefixTable(const Code* codes, int n) {
        for (int s = 0; s < n; s++) {
            int shift = 8 - codes[s].length;
            for (int i = 0; i < 1 << shift; i++) {
                symbol[codes[s].bits << shift | i] = uint8_t(s);
                length[codes[s].bits << shift | i] = codes[s].length;
            }
        }
    }
    int read(BitReader& in) const {
        uint32_t v = in.peek(8);
        in.skip(length[v]);
        return symbol[v];
    }
};

struct Alphabet {
    int symbols, tables;
    bool twoWay;  // separate statistics for moving down and up
    std::vector<PrefixTable> table;
    const int8_t* delta;

    Alphabet(int n, int t, bool two, const Code* codes, const int8_t* d) : symbols(n), tables(t), twoWay(two), delta(d) {
        for (int i = 0; i < t; i++) table.emplace_back(codes + i * n, n);
    }
};

const Code kCodes4[] = {{1, 1}, {1, 2}, {0, 3}, {1, 3}};
const Code kCodes5[] = {{1, 1}, {1, 2}, {1, 3}, {0, 4}, {1, 4},  {1, 1}, {0, 3}, {1, 3}, {2, 3}, {3, 3}};
const Code kCodes6[] = {{1, 1}, {0, 5}, {1, 3}, {1, 5}, {1, 2}, {1, 4},  {1, 2}, {0, 4}, {2, 2}, {1, 4}, {3, 2}, {1, 3},
                        {0, 4}, {1, 4}, {1, 2}, {2, 2}, {3, 2}, {1, 3},  {0, 5}, {1, 5}, {1, 2}, {1, 1}, {1, 4}, {1, 3}};
const Code kCodes7[] = {{1, 2}, {2, 2}, {3, 2}, {1, 3}, {1, 4}, {0, 5}, {1, 5},
                        {1, 1}, {1, 2}, {1, 3}, {1, 4}, {1, 5}, {0, 6}, {1, 6}};
const Code kCodes8[] = {{2, 2}, {1, 3}, {1, 5}, {1, 4}, {3, 2}, {2, 3}, {0, 5}, {3, 3}};
const Code kCodes9[] = {{2, 3}, {0, 5}, {2, 4}, {1, 5}, {2, 5}, {1, 1}, {3, 3}, {3, 5}, {3, 4},
                        {1, 1}, {1, 3}, {2, 3}, {1, 4}, {1, 6}, {3, 3}, {1, 5}, {0, 7}, {1, 7}};
const Code kCodes12[] = {
    {1, 5}, {1, 6}, {0, 7}, {1, 7}, {4, 5}, {2, 3}, {5, 5}, {1, 1}, {6, 5}, {1, 4}, {7, 5}, {3, 3},
    {2, 4}, {2, 5}, {0, 6}, {1, 6}, {3, 4}, {2, 3}, {3, 5}, {3, 2}, {3, 3}, {4, 3}, {1, 5}, {5, 3},
    {3, 2}, {1, 3}, {0, 7}, {1, 7}, {1, 5}, {2, 3}, {2, 7}, {3, 3}, {4, 3}, {5, 3}, {3, 7}, {1, 4},
    {1, 3}, {3, 2}, {0, 7}, {1, 5}, {2, 5}, {2, 3}, {1, 7}, {3, 3}, {3, 5}, {4, 3}, {1, 6}, {5, 3},
    {2, 3}, {1, 1}, {1, 7}, {1, 4}, {2, 7}, {3, 3}, {0, 8}, {2, 4}, {3, 7}, {3, 4}, {1, 8}, {1, 5}};
const int8_t kDelta5[] = {0, -1, 0, 1, 1};
const int8_t kDelta6[] = {-1, 1, 1, 1, 0, 1, -2, 0, 0, 2, 0, 0, -1, -1, 0, 1, -2, 0};
const int8_t kDelta7[] = {1, 0, -1, -1, -1, -1, -1};
const int8_t kDelta9[] = {2, 2, 1, 1, -1, -2, -2, -2, -3};
const int8_t kDelta12[] = {1,  1, 1, 1, 1, 0, 0, -1, 2,  1, 0, 0, 2, 2, -1, -1, -1, 0,  -2, -1, 0,  0,  -2, -1,
                           -1, 1, 0, 2, 0, 0, 0, 0,  -2, 0, 1, 1, 0, 1, 0,  1,  -2, 0,  -1, -1, -2, -1, -2, -2};

const Alphabet& alphabet(int n) {
    static const Alphabet a4(4, 1, false, kCodes4, nullptr), a5(5, 2, false, kCodes5, kDelta5),
        a6(6, 4, true, kCodes6, kDelta6), a7(7, 2, false, kCodes7, kDelta7), a8(8, 1, false, kCodes8, nullptr),
        a9(9, 2, false, kCodes9, kDelta9), a12(12, 5, true, kCodes12, kDelta12);
    switch (n) {
        case 4: return a4;
        case 5: return a5;
        case 6: return a6;
        case 7: return a7;
        case 8: return a8;
        case 9: return a9;
        default: return a12;
    }
}

class AdaptiveCode {
public:
    explicit AdaptiveCode(int symbols) : a_(&alphabet(symbols)), index_(a_->twoWay ? 1 : 0) { select(); }

    int readStatic(BitReader& in) const { return table_->read(in); }  // does not count towards adaptation
    int read(BitReader& in) {
        int s = table_->read(in);
        if (down_) {
            low_ += down_[s];
            high_ += up_[s];
        }
        return s;
    }
    void adapt() {
        if (a_->tables == 1) return;
        if (index_ > 0 && low_ < -8) {
            index_--;
            low_ = high_ = 0;
        } else if (index_ < a_->tables - 1 && high_ > 8) {
            index_++;
            low_ = high_ = 0;
        }
        low_ = std::clamp(low_, -64, 64);
        high_ = std::clamp(high_, -64, 64);
        select();
    }

private:
    const Alphabet* a_;
    int index_, low_ = 0, high_ = 0;
    const PrefixTable* table_ = nullptr;
    const int8_t *down_ = nullptr, *up_ = nullptr;

    void select() {
        table_ = &a_->table[size_t(index_)];
        if (!a_->delta) return;
        if (a_->twoWay) {
            down_ = a_->delta + a_->symbols * std::max(index_ - 1, 0);
            up_ = a_->delta + a_->symbols * std::min(index_, a_->tables - 2);
        } else {
            down_ = up_ = a_->delta;
        }
    }
};

// ---------------------------------------------------------------------------------------------
// JPEG XR lifting steps

inline void dct2x2(int& a, int& b, int& c, int& d, int round) {
    a += d;
    b -= c;
    int t = (a - b + round) >> 1, c0 = c;
    c = t - d;
    d = t - c0;
    a -= d;
    b += c;
}
inline void rotate1(int& a, int& b) { a -= (b + 1) >> 1; b += (a + 1) >> 1; }
inline void rotate2(int& a, int& b) { a -= (b * 3 + 4) >> 3; b += (a * 3 + 4) >> 3; }

inline void invOdd(int& a, int& b, int& c, int& d) {
    b += d;
    a -= c;
    d -= b >> 1;
    c += (a + 1) >> 1;
    rotate2(a, b);
    rotate2(c, d);
    c -= (b + 1) >> 1;
    d = ((a + 1) >> 1) - d;
    b += c;
    a -= d;
}
inline void invOddOdd(int& a, int& b, int& c, int& d, int r1, int r2) {
    d += a;
    c -= b;
    int t1 = d >> 1, t2 = c >> 1;
    a -= t1;
    b += t2;
    a -= (b * 3 + r1) >> 3;
    b += (a * 3 + r2) >> 2;
    a -= (b * 3 + 4) >> 3;
    b -= t2;
    a += t1;
    c += b;
    d -= a;
}
inline void overlap4(int& a, int& b, int& c, int& d) {  // at picture edges
    a += d;
    b += c;
    d -= (a + 1) >> 1;
    c -= (b + 1) >> 1;
    rotate1(c, d);
    d += (a + 1) >> 1;
    c += (b + 1) >> 1;
    a -= d - ((d * 3 + 16) >> 5);
    b -= c - ((c * 3 + 16) >> 5);
    d += (a * 3 + 8) >> 4;
    c += (b * 3 + 8) >> 4;
    a += (d * 3 + 16) >> 5;
    b += (c * 3 + 16) >> 5;
}
inline void hadamardScale(int& a, int& b, int& c, int& d) {
    a += d;
    d = (a >> 1) - d;
    a += (d * 3) >> 3;
    d += (a * 3) >> 4;
    b -= c;
    a += (d * 3 + 4) >> 3;
    d -= b >> 1;
    int t = ((a - b) >> 1) - c;
    c = d;
    d = t;
    a -= d;
    b += c;
}

// ---------------------------------------------------------------------------------------------
// Coefficients of a macroblock are 16 blocks of 16. Blocks run down columns: block = column*4+row.
// Within a block the order is the one the transform wants, see kPixel for its spatial meaning.

const uint8_t kPixel[4][4] = {{0, 1, 5, 4}, {2, 3, 7, 6}, {10, 11, 15, 14}, {8, 9, 13, 12}};
const uint8_t kCodedBlock[16] = {0, 4, 1, 5, 8, 12, 9, 13, 2, 6, 3, 7, 10, 14, 11, 15};
const uint8_t kAcOrder[16] = {0, 5, 1, 6, 10, 12, 8, 14, 2, 4, 3, 7, 9, 13, 11, 15};
const uint8_t kLpOrder[16] = {0, 128, 64, 208, 32, 240, 48, 224, 16, 192, 80, 144, 112, 176, 96, 160};
const uint8_t kScanH[16] = {0, 1, 4, 5, 2, 8, 6, 9, 3, 12, 10, 7, 13, 11, 14, 15};
const uint8_t kScanV[16] = {0, 4, 8, 5, 1, 12, 9, 6, 2, 13, 3, 15, 7, 10, 14, 11};

struct AdaptiveScan {
    uint8_t position[16];
    int total[16];
    void reset() {
        total[0] = INT_MAX;
        for (int i = 1; i < 16; i++) total[i] = 34 - 2 * i;
    }
    int next(int i) {  // i in 1..15
        int p = position[i];
        if (++total[i] > total[i - 1]) {
            std::swap(total[i], total[i - 1]);
            std::swap(position[i], position[i - 1]);
        }
        return p;
    }
};

struct BitModel {  // how many low bits of each coefficient are sent raw; one per band and channel
    int weight, bits, state = 0;
    BitModel(int w = 1, int b = 0) : weight(w), bits(b) {}
    void update(int nonzero) {
        int d = (nonzero * weight - 70) >> 2;
        if (d <= -8) {
            state += std::max(d + 4, -16);
            if (state < -8) {
                if (bits == 0) state = -8;
                else state = 0, bits--;
            }
        } else if (d >= 8) {
            state += std::min(d - 4, 15);
            if (state > 8) {
                if (bits >= 15) state = 8;
                else state = 0, bits++;
            }
        }
    }
};

struct LastMb { int dc = 0, ac[6] = {}, cbp = 0; };

int quantizer(int index, int shift) {
    if (index == 0) return 1;
    return index < 16 ? index << shift : (16 + (index & 15)) << ((index >> 4) - 1 + shift);
}

class JxrDecoder {
public:
    JxrDecoder(const uint8_t* data, size_t size, int w, int h, int overlap)
        : in_(data, size), mbW_(w / 16), mbH_(h / 16), overlap_(overlap),
          cbpCode_(5), cbpBlockCode_(5),
          vlc_{AdaptiveCode(5), AdaptiveCode(4), AdaptiveCode(8), AdaptiveCode(7), AdaptiveCode(7),
               AdaptiveCode(12), AdaptiveCode(6), AdaptiveCode(6), AdaptiveCode(12), AdaptiveCode(6), AdaptiveCode(6), AdaptiveCode(7), AdaptiveCode(7),
               AdaptiveCode(12), AdaptiveCode(6), AdaptiveCode(6), AdaptiveCode(12), AdaptiveCode(6), AdaptiveCode(6), AdaptiveCode(7), AdaptiveCode(7)} {}

    // `small`: a quarter as wide and high, each sample the mean of 4x4 ones, from the coarser coefficients alone.
    bool run(JxrPlane& out, bool small) {
        if (!header()) return false;
        if (yuv_) cbpBlockCode_ = AdaptiveCode(9);
        std::memcpy(lpScan_.position, kScanH, 16);
        for (int i = 0; i < 16; i++) {
            hpScan_[0].position[i] = kAcOrder[kScanH[i]];
            hpScan_[1].position[i] = kAcOrder[kScanV[i]];
        }
        for (int c = 0; c < channels_; c++) {
            coef_[c].assign(size_t(mbW_) * mbH_ * 256, 0);
            above_[c].assign(size_t(mbW_), LastMb());
            dcModel_[c] = BitModel(240, 8);
            lpModel_[c] = BitModel(12, 4);
            hpModel_[c] = BitModel(1, 0);
        }
        for (int y = 0; y < mbH_; y++)
            for (int x = 0; x < mbW_; x++)
                if (!macroblock(x, y) || bad_ || in_.overrun()) return false;
        out.channels = channels_;
        out.yuv444 = yuv_;
        if (small) {
            out.samples.clear();
            for (int c = 0; c < channels_; c++) {
                for (int i = 0; i < mbW_ * mbH_; i++) inverseLowpass(coef_[c].data() + size_t(i) * 256);
                for (int y = 0; y < mbH_ * 4; y++)
                    for (int x = 0; x < mbW_ * 4; x++) out.samples.push_back(*block(c, x, y));
            }
            return true;
        }
        out.samples.resize(size_t(channels_) * mbW_ * mbH_ * 256);
        for (int c = 0; c < channels_; c++) {
            reconstruct(c);
            int* dst = out.samples.data() + size_t(c) * mbW_ * mbH_ * 256;
            for (int y = 0; y < mbH_ * 16; y++)
                for (int x = 0; x < mbW_ * 16; x += 4) {
                    const int* b = block(c, x >> 2, y >> 2);
                    const uint8_t* k = kPixel[y & 3];
                    for (int i = 0; i < 4; i++) *dst++ = b[k[i]];
                }
        }
        return true;
    }

private:
    BitReader in_;
    int mbW_, mbH_, overlap_, channels_ = 0;
    bool yuv_ = false, bad_ = false;
    int qpDc_[3] = {}, qpLp_[3] = {}, qpHp_[3] = {};
    AdaptiveCode cbpCode_, cbpBlockCode_, vlc_[21];
    AdaptiveScan lpScan_, hpScan_[2];
    BitModel dcModel_[3], lpModel_[3], hpModel_[3];
    int lpCountMax_ = 1, lpCountZero_ = 1;
    int cbpCount0_[3] = {-4, -4, -4}, cbpCount1_[3] = {4, 4, 4}, cbpState_[3] = {0, 0, 0};
    std::vector<int> coef_[3];
    std::vector<LastMb> above_[3];
    LastMb left_[3], aboveLeft_[3];

    void readQp(int* qp, int chromaShift) {
        int mode = channels_ > 1 ? int(in_.get(2)) : 0, index[3];
        index[0] = int(in_.get(8));
        for (int c = 1; c < channels_; c++) index[c] = mode == 0 ? index[0] : mode == 1 && c > 1 ? index[1] : int(in_.get(8));
        for (int c = 0; c < channels_; c++) qp[c] = quantizer(index[c], c ? chromaShift : 1);
    }

    bool header() {
        int format = int(in_.get(3)), scaled = in_.bit(), bands = int(in_.get(4));
        if (!scaled || bands != 1) return false;  // always "scaled, no flexbits" in page files
        if (format == 3) {
            channels_ = 3;
            yuv_ = true;
            in_.skip(8);
        } else if (format == 6) {
            channels_ = int(in_.get(4)) + 1;
            in_.skip(4);
            if (channels_ > 3) return false;
        } else if (format == 0) {
            channels_ = 1;
        } else {
            return false;
        }
        // One quantizer set per band, uniform over the image.
        if (!in_.bit()) return false;
        readQp(qpDc_, 0);
        in_.bit();
        if (!in_.bit()) return false;
        readQp(qpLp_, 0);
        in_.bit();
        if (!in_.bit()) return false;
        readQp(qpHp_, 1);
        in_.align();
        if (in_.get(8) != 0xff || in_.get(24) != 1) return false;  // no profile bytes, then the tile start code
        in_.skip(8);
        return !in_.overrun();
    }

    int level(AdaptiveCode& code) {
        static const uint8_t base[] = {2, 3, 4, 6, 10, 14}, extra[] = {0, 0, 1, 2, 2, 2};
        int i = code.read(in_);
        if (i < 6) return base[i] + int(in_.get(extra[i]));
        int n = int(in_.get(4)) + 4;
        if (n == 19) {
            n += int(in_.get(2));
            if (n == 22) n += int(in_.get(3));
        }
        if (n > 16) {
            bad_ = true;
            return 2;
        }
        return 2 + (1 << n) + int(in_.get(n));
    }

    int run(int maxRun) {
        static const uint8_t base[] = {1, 2, 3, 5, 7, 1, 2, 3, 5, 7, 1, 2, 3, 4, 5};
        static const uint8_t extra[] = {0, 0, 1, 1, 3, 0, 0, 1, 1, 2, 0, 0, 0, 0, 1};
        if (maxRun < 5) {
            for (int r = 1; r < maxRun; r++)
                if (in_.bit()) return r;
            return std::max(maxRun, 1);
        }
        int i = vlc_[0].readStatic(in_) + (maxRun < 7 ? 10 : maxRun < 11 ? 5 : 0);
        return base[i] + int(in_.get(extra[i]));
    }

    // Calls put(position, value) for each nonzero coefficient; returns their count, 0 on error.
    template <class Put>
    int coefficients(AdaptiveCode* codes, bool chroma, Put put) {
        AdaptiveCode* index = codes + (chroma ? 3 : 0);
        int i = index[0].read(in_), at = 1, count = 0;
        int direct = i & 1, large = i & 2, more = i >> 2, context = direct & more;
        for (;;) {
            int negative = in_.bit(), v = large ? level(codes[6 + context]) : 1;
            if (!direct) at += run(15 - at);
            if (at > 15) return 0;
            put(at, negative ? -v : v);
            at++;
            count++;
            if (!more) return count;
            direct = more & 1;
            // The run comes before the next index, which depends on where that coefficient lies.
            int pos = at;
            if (!direct) {
                pos += run(15 - at);
                if (pos > 15) return 0;
            } else if (pos > 15) {
                return 0;
            }
            if (pos < 14) i = index[context + 1].read(in_);
            else if (pos == 14) i = !in_.bit() ? 0 : !in_.bit() ? 2 : 1 + 2 * in_.bit();
            else i = in_.bit();
            large = i & 1;
            more = i >> 1;
            context &= more;
            at = pos;
            direct = 1;
        }
    }

    int fourBits(int kind) {  // kind: 1 = one set, 2 = two, 3 = three, 4 = all
        static const uint8_t pairs[] = {6, 9, 10, 12};
        switch (kind) {
            case 1: return 1 << in_.get(2);
            case 2: {
                int v = int(in_.get(2));
                return v == 0 ? 3 : v == 1 ? 5 : pairs[v * 2 + in_.bit() - 4];
            }
            case 3: return 15 ^ 1 << in_.get(2);
            case 4: return 15;
            default: return 0;
        }
    }

    void codedBlocks(int* cbp) {
        static const uint8_t extra[] = {0, 2, 1, 2, 2, 0}, first[] = {0, 4, 2, 8, 12, 1};
        static const uint8_t pattern[] = {0, 15, 3, 12, 1, 2, 4, 8, 5, 6, 9, 10, 7, 11, 13, 14};
        for (int c = 0; c < (yuv_ ? 1 : channels_); c++) {
            int groups = fourBits(cbpCode_.read(in_));
            for (int g = 0; g < 4; g++) {
                if (!(groups >> g & 1)) continue;
                int v = cbpBlockCode_.read(in_) + 1, chroma = 0;
                if (v >= 6) {
                    chroma = in_.bit() ? 1 : in_.bit() ? 2 : 3;
                    if (v == 9 && !in_.bit()) v = in_.bit() ? 10 : 11;
                    v -= 6;
                }
                cbp[c] |= pattern[first[v] + in_.get(extra[v])] << (g * 4);
                for (int k = 0; k < 2; k++)
                    if (chroma >> k & 1) cbp[1 + k] |= fourBits(vlc_[1].read(in_) + 1) << (g * 4);
            }
        }
    }

    int predictCodedBlocks(int cbp, int c, int x, int y) {
        if (cbpState_[c] == 0) {
            cbp ^= x ? left_[c].cbp >> 5 & 1 : y ? above_[c][size_t(x)].cbp >> 10 & 1 : 1;
            cbp ^= 0x02 & cbp << 1;
            cbp ^= 0x10 & cbp << 3;
            cbp ^= 0x20 & cbp << 1;
            cbp ^= (cbp & 0x33) << 2;
            cbp ^= (cbp & 0xcc) << 6;
            cbp ^= (cbp & 0x3300) << 2;
        } else if (cbpState_[c] == 2) {
            cbp ^= 0xffff;
        }
        int ones = 0;
        for (int v = cbp; v; v &= v - 1) ones++;
        cbpCount0_[c] = std::clamp(cbpCount0_[c] + ones - 3, -16, 15);
        cbpCount1_[c] = std::clamp(cbpCount1_[c] + 13 - ones, -16, 15);
        if (cbpCount0_[c] < 0) cbpState_[c] = cbpCount0_[c] < cbpCount1_[c] ? 1 : 2;
        else cbpState_[c] = cbpCount1_[c] < 0 ? 2 : 0;
        return cbp;
    }

    // Legal coefficients are far smaller than this limit, which keeps later sums inside an int.
    static constexpr int kLimit = 1 << 18;
    int appendLow(int v, int bits, int low) {
        if (v >= kLimit >> bits) {
            bad_ = true;
            return 0;
        }
        return v << bits | low;
    }

    int dcLevel(bool significant, AdaptiveCode& code, BitModel& model) {
        int v = significant ? level(code) - 1 : 0;
        if (model.bits) v = appendLow(v, model.bits, int(in_.get(model.bits)));
        model.update(significant);
        return v ? in_.negate(v) : 0;
    }

    bool macroblock(int mx, int my) {
        int lp[3][16] = {}, seen[3] = {};
        // DC
        if (yuv_) {
            int s = vlc_[2].read(in_);
            lp[0][0] = dcLevel(s >> 2, vlc_[3], dcModel_[0]);
            lp[1][0] = dcLevel(s >> 1 & 1, vlc_[4], dcModel_[1]);
            lp[2][0] = dcLevel(s & 1, vlc_[4], dcModel_[2]);
        } else {
            // Without colour the raw bit count stays at its starting value.
            for (int c = 0; c < channels_; c++) {
                BitModel fixed(240, 8);
                bool s = in_.bit();
                lp[c][0] = dcLevel(s, vlc_[3], fixed);
            }
        }

        // Low pass
        bool first = mx % 16 == 0, adapt = first || mx + 1 == mbW_;
        if (first) {
            lpScan_.reset();
            hpScan_[0].reset();
            hpScan_[1].reset();
        }
        int present = 0;
        if (yuv_) {
            const int all = 7;
            if (lpCountZero_ <= 0 || lpCountMax_ < 0) {
                if (in_.bit()) {
                    present = 1;
                    int k = int(in_.get(2));
                    if (k) present = k * 2 + in_.bit();
                }
                if (lpCountMax_ < lpCountZero_) present = all - present;
            } else {
                present = int(in_.get(3));
            }
            lpCountMax_ = std::clamp(lpCountMax_ + (present == all ? -3 : 1), -8, 7);
            lpCountZero_ = std::clamp(lpCountZero_ + (present == 0 ? -3 : 1), -8, 7);
        } else {
            for (int c = 0; c < channels_; c++) present |= in_.bit() << c;
        }
        for (int c = 0; c < channels_; c++) {
            if (present >> c & 1) {
                int n = coefficients(vlc_ + 5, yuv_ && c > 0, [&](int at, int v) { lp[c][lpScan_.next(at)] = v; });
                if (!n) return false;
                seen[c] += n;
            }
            int bits = lpModel_[c].bits;
            if (bits)
                for (int k = 1; k < 16; k++) {
                    int low = int(in_.get(bits)), v = lp[c][k];
                    lp[c][k] = v > 0 ? appendLow(v, bits, low) : v < 0 ? -appendLow(-v, bits, low) : low ? in_.negate(low) : 0;
                }
            lpModel_[c].update(seen[c]);
            seen[c] = 0;
        }
        if (adapt)
            for (int i = 0; i < 13; i++) vlc_[i].adapt();

        // Predict from the neighbours, then dequantize into the transform layout.
        int mode = dcMode(mx, my);
        int* mb[3];
        for (int c = 0; c < channels_; c++) {
            const LastMb &l = left_[c], &a = above_[c][size_t(mx)];
            if (mode == 0) {
                lp[c][0] += l.dc;
                for (int i = 1; i < 4; i++) lp[c][i] += l.ac[i - 1];
            } else if (mode == 1) {
                lp[c][0] += a.dc;
                for (int i = 1; i < 4; i++) lp[c][i * 4] += a.ac[i + 2];
            } else if (mode == 2) {
                lp[c][0] += (l.dc + a.dc) >> 1;
            }
            mb[c] = coef_[c].data() + size_t(my * mbW_ + mx) * 256;
            mb[c][0] = dequantize(lp[c][0], qpDc_[c]);
            for (int i = 1; i < 16; i++) mb[c][kLpOrder[i]] = dequantize(lp[c][i], qpLp_[c]);
            for (int v : lp[c])
                if (v > kLimit || v < -kLimit) return false;
        }

        // High pass
        int h = std::abs(lp[0][1]) + std::abs(lp[0][2]) + std::abs(lp[0][3]);
        int v = std::abs(lp[0][4]) + std::abs(lp[0][8]) + std::abs(lp[0][12]);
        if (yuv_) {
            h += std::abs(lp[1][1]) + std::abs(lp[2][1]);
            v += std::abs(lp[1][4]) + std::abs(lp[2][4]);
        }
        int acMode = h * 4 < v ? 1 : v * 4 < h ? 0 : 2;
        AdaptiveScan& scan = hpScan_[acMode == 1 ? 1 : 0];
        int cbp[3] = {0, 0, 0};
        codedBlocks(cbp);
        for (int c = 0; c < channels_; c++) cbp[c] = predictCodedBlocks(cbp[c], c, mx, my);
        for (int c = 0; c < channels_; c++) {
            int64_t q = int64_t(qpHp_[c]) << hpModel_[c].bits;  // hostile data can exceed an int
            for (int b = 0; b < 16; b++) {
                if (!(cbp[c] >> b & 1)) continue;
                int* dst = mb[c] + kCodedBlock[b] * 16;
                int n = coefficients(vlc_ + 13, yuv_ && c > 0, [&](int at, int val) { dst[scan.next(at)] = dequantize(val, q); });
                if (!n) return false;
                seen[c] += n;
            }
            int* p = mb[c];
            if (acMode == 1) {
                for (int b = 1; b < 16; b++)
                    if (b & 3)
                        for (int k : {2, 9, 10}) p[b * 16 + k] += p[b * 16 - 16 + k];
            } else if (acMode == 0) {
                for (int b = 4; b < 16; b++)
                    for (int k : {1, 5, 6}) p[b * 16 + k] += p[b * 16 - 64 + k];
            }
        }
        for (int c = 0; c < channels_; c++) hpModel_[c].update(seen[c]);
        if (adapt) {
            cbpCode_.adapt();
            cbpBlockCode_.adapt();
            for (int i = 13; i < 21; i++) vlc_[i].adapt();
        }

        for (int c = 0; c < channels_; c++) {
            aboveLeft_[c] = above_[c][size_t(mx)];
            LastMb& m = left_[c];
            m.dc = lp[c][0];
            for (int i = 1; i < 4; i++) m.ac[i - 1] = lp[c][i], m.ac[i + 2] = lp[c][i * 4];
            m.cbp = cbp[c];
            above_[c][size_t(mx)] = m;
        }
        return true;
    }

    static int dequantize(int v, int64_t q) {
        return int(std::clamp<int64_t>(v * q, -kLimit, kLimit));
    }

    int dcMode(int mx, int my) const {  // 0 left, 1 above, 2 both, 3 none
        if (!mx) return my ? 1 : 3;
        if (!my) return 0;
        int h = std::abs(aboveLeft_[0].dc - left_[0].dc), v = std::abs(aboveLeft_[0].dc - above_[0][size_t(mx)].dc);
        if (yuv_) {
            h *= 2;
            v *= 2;
            for (int c = 1; c < 3; c++) {
                h += std::abs(aboveLeft_[c].dc - left_[c].dc);
                v += std::abs(aboveLeft_[c].dc - above_[c][size_t(mx)].dc);
            }
        }
        return h * 4 < v ? 1 : v * 4 < h ? 0 : 2;
    }

    int* block(int c, int bx, int by) {
        return coef_[c].data() + (size_t((by >> 2) * mbW_ + (bx >> 2)) * 16 + size_t((bx & 3) * 4 + (by & 3))) * 16;
    }

    static void inverseLowpass(int* p) {
        invOdd(p[32], p[48], p[96], p[112]);
        invOdd(p[128], p[192], p[144], p[208]);
        invOddOdd(p[160], p[224], p[176], p[240], 3, 3);
        p[224] = -p[224];
        p[176] = -p[176];
        dct2x2(p[0], p[64], p[16], p[80], 1);
        dct2x2(p[0], p[192], p[48], p[240], 0);
        dct2x2(p[64], p[128], p[112], p[176], 0);
        dct2x2(p[16], p[208], p[32], p[224], 0);
        dct2x2(p[80], p[144], p[96], p[160], 0);
    }
    static void inverseBlock(int* p) {
        dct2x2(p[0], p[1], p[2], p[3], 1);
        invOdd(p[5], p[4], p[7], p[6]);
        invOdd(p[10], p[8], p[11], p[9]);
        invOddOdd(p[15], p[14], p[13], p[12], 3, 3);
        p[14] = -p[14];
        p[13] = -p[13];
        for (int i = 0; i < 4; i++) dct2x2(p[i], p[i + 4], p[i + 8], p[i + 12], 0);
    }
    // The 4x4 overlap filter. s(r, c) gives the sample; (0,0) is top left.
    template <class S>
    static void overlap4x4(S s) {
        for (int r = 0; r < 2; r++)
            for (int c = 0; c < 2; c++) dct2x2(s(r, c), s(r, 3 - c), s(3 - r, c), s(3 - r, 3 - c), 0);
        invOddOdd(s(2, 2), s(2, 3), s(3, 2), s(3, 3), 6, 2);
        rotate1(s(3, 1), s(3, 0));
        rotate1(s(2, 1), s(2, 0));
        rotate1(s(1, 2), s(0, 2));
        rotate1(s(1, 3), s(0, 3));
        for (int r = 0; r < 2; r++)
            for (int c = 0; c < 2; c++) hadamardScale(s(r, c), s(r, 3 - c), s(3 - r, c), s(3 - r, 3 - c));
    }
    // Runs the overlap filter over a plane of w*h samples whose transform blocks are 4x4.
    template <class S>
    static void overlapPlane(int w, int h, S s) {
        for (int y = 2; y + 4 <= h; y += 4) {
            for (int x : {0, 1, w - 2, w - 1}) overlap4(s(y, x), s(y + 1, x), s(y + 2, x), s(y + 3, x));
            for (int x = 2; x + 4 <= w; x += 4) overlap4x4([&](int r, int c) -> int& { return s(y + r, x + c); });
        }
        for (int y : {0, 1, h - 2, h - 1})
            for (int x = 2; x + 4 <= w; x += 4) overlap4(s(y, x), s(y, x + 1), s(y, x + 2), s(y, x + 3));
    }

    void reconstruct(int c) {
        for (int i = 0; i < mbW_ * mbH_; i++) {
            int* p = coef_[c].data() + size_t(i) * 256;
            inverseLowpass(p);
        }
        if (overlap_ == 2) overlapPlane(mbW_ * 4, mbH_ * 4, [&](int y, int x) -> int& { return *block(c, x, y); });
        for (size_t i = 0; i < coef_[c].size(); i += 16) inverseBlock(coef_[c].data() + i);
        if (overlap_ >= 1)
            overlapPlane(mbW_ * 16, mbH_ * 16, [&](int y, int x) -> int& { return block(c, x >> 2, y >> 2)[kPixel[y & 3][x & 3]]; });
    }
};

// ---------------------------------------------------------------------------------------------
// The _vmtr pages: baseline JPEG entropy data (the example Huffman and quantization tables of
// ITU-T T.81 annex K, 8x8 blocks, zigzag order) without any markers or byte stuffing.

const uint8_t kDcLumaCounts[16] = {0, 1, 5, 1, 1, 1, 1, 1, 1};
const uint8_t kDcChromaCounts[16] = {0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1};
const uint8_t kDcValues[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
const uint8_t kAcLumaCounts[16] = {0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 125};
const uint8_t kAcChromaCounts[16] = {0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 119};
const uint8_t kAcLumaValues[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71,
    0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72,
    0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37,
    0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
    0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83,
    0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3,
    0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3,
    0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2,
    0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};
const uint8_t kAcChromaValues[162] = {
    0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22,
    0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1,
    0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36,
    0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58,
    0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a,
    0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a,
    0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba,
    0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda,
    0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};
const uint8_t kQuantLuma[64] = {16, 11, 10, 16, 24,  40,  51,  61,  12, 12, 14, 19, 26,  58,  60,  55,
                                14, 13, 16, 24, 40,  57,  69,  56,  14, 17, 22, 29, 51,  87,  80,  62,
                                18, 22, 37, 56, 68,  109, 103, 77,  24, 35, 55, 64, 81,  104, 113, 92,
                                49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99};
const uint8_t kQuantChroma[64] = {17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99,
                                  24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99, 99, 99, 99, 99, 99,
                                  99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
                                  99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99};
const uint8_t kZigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                             41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                             30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

class HuffmanTable {
public:
    HuffmanTable(const uint8_t* counts, const uint8_t* values) : values_(values) {
        int code = 0, k = 0;
        for (int l = 1; l <= 16; l++) {
            first_[l] = k - code;
            for (int i = 0; i < counts[l - 1]; i++, k++, code++)
                if (l <= 9)
                    for (int j = 0; j < 1 << (9 - l); j++) fast_[code << (9 - l) | j] = uint16_t(l << 8 | values[k]);
            limit_[l] = uint32_t(code) << (16 - l);
            code <<= 1;
        }
    }
    int read(BitReader& in) const {  // -1 if the bits are no code
        uint32_t v = in.peek(16);
        if (int e = fast_[v >> 7]) {
            in.skip(e >> 8);
            return e & 255;
        }
        for (int l = 10; l <= 16; l++)
            if (v < limit_[l]) {
                in.skip(l);
                return values_[int(v >> (16 - l)) + first_[l]];
            }
        return -1;
    }

private:
    const uint8_t* values_;
    int first_[17] = {};
    uint32_t limit_[17] = {};
    uint16_t fast_[512] = {};
};

struct HuffmanPair { HuffmanTable dc, ac; };
const HuffmanPair& huffman(bool chroma) {
    static const HuffmanPair luma{{kDcLumaCounts, kDcValues}, {kAcLumaCounts, kAcLumaValues}};
    static const HuffmanPair colour{{kDcChromaCounts, kDcValues}, {kAcChromaCounts, kAcChromaValues}};
    return chroma ? colour : luma;
}

// One 8-point inverse DCT, scaled by sqrt(8), with 12 fraction bits; results are shifted down.
inline void idct8(const int* in, int step, int* out, int shift) {
    const int c1 = 5681, c2 = 5352, c3 = 4816, c5 = 3218, c6 = 2217, c7 = 1130;  // sqrt(2)*cos(k*pi/16)*4096
    int round = 1 << (shift - 1);
    int s0 = in[0], s1 = in[step], s2 = in[2 * step], s3 = in[3 * step];
    int s4 = in[4 * step], s5 = in[5 * step], s6 = in[6 * step], s7 = in[7 * step];
    int a = (s0 + s4) * 4096 + round, b = (s0 - s4) * 4096 + round;
    int c = s2 * c2 + s6 * c6, d = s2 * c6 - s6 * c2;
    int e0 = a + c, e1 = b + d, e2 = b - d, e3 = a - c;
    int o0 = s1 * c1 + s3 * c3 + s5 * c5 + s7 * c7;
    int o1 = s1 * c3 - s3 * c7 - s5 * c1 - s7 * c5;
    int o2 = s1 * c5 - s3 * c1 + s5 * c7 + s7 * c3;
    int o3 = s1 * c7 - s3 * c5 + s5 * c3 - s7 * c1;
    out[0] = (e0 + o0) >> shift;
    out[7] = (e0 - o0) >> shift;
    out[1] = (e1 + o1) >> shift;
    out[6] = (e1 - o1) >> shift;
    out[2] = (e2 + o2) >> shift;
    out[5] = (e2 - o2) >> shift;
    out[3] = (e3 + o3) >> shift;
    out[4] = (e3 - o3) >> shift;
}

void idct8x8(const int* coef, int16_t* out, int stride) {
    int tmp[64], row[8];
    for (int x = 0; x < 8; x++) idct8(coef + x, 8, tmp + x * 8, 9);  // keeps 3 fraction bits; transposes
    for (int& v : tmp) v = std::clamp(v, -32768, 32767);
    for (int y = 0; y < 8; y++, out += stride) {
        idct8(tmp + y, 8, row, 18);
        for (int x = 0; x < 8; x++) out[x] = int16_t(std::clamp(row[x], -2048, 2047));
    }
}

struct DctLayout {
    int size;        // of plane 0
    int planes;
    bool halfColour; // planes 1 and 2 at half size, with the chroma tables
    bool grouped;    // plane 0 comes in 16x16 units of four blocks instead of row by row
};

// Fills planes of zero-centred samples, `size` wide (half that for subsampled colour).
bool decodeDct(const uint8_t* data, size_t size, DctLayout l, int lumaQuality, int chromaQuality,
               std::vector<int16_t> plane[3]) {
    int quant[2][64];
    for (int i = 0; i < 2; i++) {
        int q = std::clamp(i ? chromaQuality : lumaQuality, 1, 100);
        int scale = q < 50 ? 5000 / q : 200 - 2 * q;
        // Exact products come out one lower (10 * 0.2 gives 1, 40 * 0.2 gives 7), as if the game's tool had
        // scaled with a float just below 0.2 and truncated. Seen by comparing pages with their children.
        for (int k = 0; k < 64; k++)
            quant[i][k] = std::clamp(((i ? kQuantChroma : kQuantLuma)[k] * scale - 1) / 100, 1, 255);
    }
    BitReader in(data, size);
    int dc[3] = {0, 0, 0}, unit = l.grouped ? 16 : 8;
    for (int c = 0; c < l.planes; c++) {
        int w = l.halfColour && c ? l.size / 2 : l.size;
        plane[c].resize(size_t(w) * w);
    }
    for (int y = 0; y < l.size; y += unit)
        for (int x = 0; x < l.size; x += unit)
            for (int c = 0; c < l.planes; c++) {
                bool chroma = l.halfColour && c;
                const HuffmanPair& h = huffman(chroma);
                int blocks = l.grouped && !c ? 4 : 1, w = chroma ? l.size / 2 : l.size;
                for (int b = 0; b < blocks; b++) {
                    int coef[64] = {};
                    int n = h.dc.read(in);
                    if (n < 0) return false;
                    auto extend = [&in](int bits) {
                        int v = int(in.get(bits));
                        return v >> (bits - 1) ? v : v - (1 << bits) + 1;
                    };
                    if (n) dc[c] += extend(n);
                    if (dc[c] < -4096 || dc[c] > 4096) return false;
                    coef[0] = std::clamp(dc[c] * quant[chroma][0], -8192, 8191);
                    for (int k = 1; k < 64; k++) {
                        int s = h.ac.read(in);
                        if (s < 0) return false;
                        if (s == 0) break;
                        k += s >> 4;
                        if (k > 63) return false;
                        if (s & 15) {
                            int z = kZigzag[k];
                            coef[z] = std::clamp(extend(s & 15) * quant[chroma][z], -8192, 8191);
                        }
                    }
                    if (in.overrun()) return false;
                    int px = chroma ? x / 2 : x + (b & 1) * 8, py = chroma ? y / 2 : y + (b >> 1) * 8;
                    idct8x8(coef, plane[c].data() + size_t(py) * w + px, w);
                }
            }
    return true;
}

}  // namespace

bool decodeJxrPlane(const uint8_t* data, size_t size, int width, int height, int overlap, JxrPlane& out, bool small) {
    if (width <= 0 || height <= 0 || width > 4096 || height > 4096 || (width | height) & 15) return false;
    return JxrDecoder(data, size, width, height, overlap).run(out, small);
}

namespace {

const uint32_t kFileMagic = 0x77339904, kPageMagic = 0xcabfed04;
const size_t kFileHeader = 0x48, kPageHeader = 0x28;

// Decodes a colour or single-channel stream into planes centred on zero, in pixel units.
bool decodePlanes(const VtPage& p, int stream, int size, int maxPlanes, bool halfColour, int q, int qColour,
                  std::vector<int16_t> plane[3], int& planes) {
    planes = maxPlanes;
    if (p.codec == 4) {
        // Grey specular keeps the 16x16 units of the colour layout; normals and gloss do not have them.
        DctLayout layout{size, maxPlanes, halfColour, halfColour || stream == kVtSpecular};
        if (!decodeDct(p.stream(stream), p.streamSize[stream], layout, q, qColour, plane)) return false;
        if (halfColour && stream == kVtDiffuse)  // diffuse colour lacks JPEG's level shift: 128 means zero
            for (int c = 1; c < 3; c++)
                for (int16_t& v : plane[c]) v = int16_t(v - 128);
        if (halfColour)  // bring the colour planes to full size, keeping sample centres in place
            for (int c = 1; c < 3; c++) {
                int h = size / 2;
                std::vector<int16_t> full(size_t(size) * size);
                for (int y = 0; y < size; y++) {
                    int ya = y >> 1, yb = std::clamp(ya + (y & 1 ? 1 : -1), 0, h - 1);
                    const int16_t *a = &plane[c][size_t(ya) * h], *b = &plane[c][size_t(yb) * h];
                    for (int x = 0; x < size; x++) {
                        int xa = x >> 1, xb = std::clamp(xa + (x & 1 ? 1 : -1), 0, h - 1);
                        full[size_t(y) * size + x] = int16_t((9 * a[xa] + 3 * a[xb] + 3 * b[xa] + b[xb] + 8) >> 4);
                    }
                }
                plane[c].swap(full);
            }
        return true;
    }
    JxrPlane j;
    if (!decodeJxrPlane(p.stream(stream), p.streamSize[stream], size, size, 1, j)) return false;
    if (j.channels > maxPlanes) return false;
    planes = j.channels;
    // The overlap filter amplifies by 1.207 per direction, except in the outermost two pixels, which it
    // does not reach. Full range (+-128) is stored as +-154.5, that is one such factor. Samples have
    // 3 fraction bits; the scales have 16.
    const int scale[3] = {6787, 8192, 9888};  // 65536/8 times 1/1.207, 1, 1.207
    const int* in = j.samples.data();
    auto outer = [size](int i) { return i < 2 || i >= size - 2; };
    for (int c = 0; c < planes; c++) {
        plane[c].resize(size_t(size) * size);
        int16_t* out = plane[c].data();
        for (int y = 0; y < size; y++)
            for (int x = 0; x < size; x++)
                *out++ = int16_t(std::clamp<int64_t>((int64_t(*in++) * scale[outer(x) + outer(y)] + 32768) >> 16, -512, 511));
    }
    return true;
}

void toRgba(const std::vector<int16_t> plane[3], int planes, const uint8_t* mask, uint8_t* rgba) {
    for (size_t i = 0; i < kVtPagePixels; i++, rgba += 4) {
        int y = plane[0][i] + 128, co = planes == 3 ? plane[1][i] : 0, cg = planes == 3 ? plane[2][i] : 0;
        rgba[0] = clampByte(y + co - cg);
        rgba[1] = clampByte(y + cg);
        rgba[2] = clampByte(y - co - cg);
        rgba[3] = !mask || mask[i >> 3] >> (i & 7) & 1 ? 255 : 0;
    }
}

}  // namespace

bool parseVtPage(std::vector<uint8_t> record, VtPage& out) {
    out = VtPage();
    if (record.size() < kPageHeader + 32 || le32(&record[0]) != kPageMagic) return false;
    const uint8_t* p = record.data();
    out.codec = le32(p + 4);
    for (int i = 0; i < 4; i++)
        if (uint32_t n = le16(p + 24 + 2 * i)) out.children[i] = {uint64_t(le32(p + 8 + 4 * i)) * 2, n * 2};
    out.x = le16(p + 32);
    out.y = le16(p + 34);
    out.level = le32(p + 36);
    std::copy(p + kPageHeader, p + kPageHeader + 6, out.quality);
    uint64_t at = kPageHeader;
    uint32_t sizes[kVtStreamCount];
    if (out.codec == 5) {
        for (int i = 0; i < 4; i++) sizes[i] = be16(p + kPageHeader + 6 + 2 * i);
        at += 16;
        out.specularMono = out.quality[4] & 4;
        out.masked = out.quality[4] & 8;  // a page without a mask simply ends after the gloss stream
        sizes[4] = out.masked ? kVtPagePixels / 8 : 0;
    } else if (out.codec == 4) {
        for (int i = 0; i < 5; i++) sizes[i] = be32(p + kPageHeader + 12 + 4 * i);
        at += 32;
        out.specularMono = p[kPageHeader + 6] & 1;
        out.masked = sizes[4] != 0;
    } else {
        return false;
    }
    for (int i = 0; i < kVtStreamCount; i++) {
        if (at + sizes[i] > record.size()) return false;
        out.streamOffset[i] = size_t(at);
        out.streamSize[i] = sizes[i];
        at += sizes[i];
    }
    if (out.masked && sizes[kVtMask] != kVtPagePixels / 8) return false;
    out.bytes = std::move(record);
    return true;
}

bool decodeVtDiffuse(const VtPage& page, uint8_t* rgba) {
    std::vector<int16_t> plane[3];
    int planes;
    if (!decodePlanes(page, kVtDiffuse, kVtPageSize, 3, true, page.quality[0], page.quality[1], plane, planes)) return false;
    toRgba(plane, planes, page.masked ? page.stream(kVtMask) : nullptr, rgba);
    return true;
}

bool decodeVtNormal(const VtPage& page, uint8_t* xy) {
    std::vector<int16_t> plane[3];
    int planes;
    if (!decodePlanes(page, kVtNormal, kVtPageSize, 2, false, page.quality[2], 0, plane, planes) || planes != 2) return false;
    for (size_t i = 0; i < kVtPagePixels; i++) {
        xy[2 * i] = clampByte(plane[0][i] + 128);
        xy[2 * i + 1] = clampByte(plane[1][i] + 128);
    }
    return true;
}

bool decodeVtSpecular(const VtPage& page, uint8_t* rgba) {
    std::vector<int16_t> plane[3];
    int planes;
    if (!decodePlanes(page, kVtSpecular, kVtPageSize, page.specularMono ? 1 : 3, !page.specularMono, page.quality[3],
                      page.quality[3], plane, planes))
        return false;
    toRgba(plane, planes, nullptr, rgba);
    return true;
}

bool decodeVtGloss(const VtPage& page, uint8_t* value) {
    std::vector<int16_t> plane[3];
    int planes;
    if (!decodePlanes(page, kVtGloss, kVtGlossSize, 1, false, page.quality[4], 0, plane, planes)) return false;
    for (size_t i = 0; i < size_t(kVtGlossSize) * kVtGlossSize; i++) value[i] = clampByte(plane[0][i] + 128);
    return true;
}

bool decodeVtShine(const VtPage& page, uint8_t* rgba) {
    constexpr int kWide = kVtShineSize, kPart = kVtPageSize / kWide, kAll = kPart * kPart;
    constexpr size_t kTexels = size_t(kWide) * kWide;
    std::vector<uint8_t> gloss(size_t(kVtGlossSize) * kVtGlossSize);
    std::vector<int> lean[2], light;
    for (size_t i = 0; i < kTexels; i++) rgba[i * 4] = rgba[i * 4 + 1] = 128, rgba[i * 4 + 2] = rgba[i * 4 + 3] = 0;
    if (page.codec == 5) {
        // The mean of a block is a quarter of its first coefficient. In the middle of a page the overlap filter adds a
        // factor of 1.207, as described in decodePlanes(). Samples have 3 fraction bits.
        const auto small = [&](int stream, int channels, JxrPlane& p) {
            if (!decodeJxrPlane(page.stream(stream), page.streamSize[stream], kVtPageSize, kVtPageSize, 1, p, true) || p.channels > channels) return false;
            for (int32_t& v : p.samples) v = int(std::clamp<int64_t>((int64_t(v) * 2472 + 32768) >> 16, -512, 511));
            return true;
        };
        JxrPlane p;
        if (!small(kVtSpecular, 3, p)) return false;
        // Brightness is what the first plane has, but for a sixth of the second colour plane.
        for (size_t i = 0; i < kTexels; i++) light.push_back(p.samples[i] + 128 + (p.channels == 3 ? p.samples[i + 2 * kTexels] / 2 : 0));
        if (*std::max_element(light.begin(), light.end()) <= 2) return true;  // as on many pages: no need to read the rest
        if (!small(kVtNormal, 2, p) || p.channels != 2) return false;
        for (int c = 0; c < 2; c++) lean[c].assign(p.samples.begin() + ptrdiff_t(kTexels) * c, p.samples.begin() + ptrdiff_t(kTexels) * (c + 1));
    } else {
        std::vector<uint8_t> xy(kVtPagePixels * 2), full(kVtPagePixels * 4);
        if (!decodeVtSpecular(page, full.data()) || !decodeVtNormal(page, xy.data())) return false;
        for (int y = 0; y < kWide; y++)
            for (int x = 0; x < kWide; x++) {
                int sum[3] = {};
                for (int k = 0; k < kAll; k++) {
                    const size_t at = size_t(y * kPart + k / kPart) * kVtPageSize + size_t(x * kPart + k % kPart);
                    sum[0] += xy[at * 2] - 128, sum[1] += xy[at * 2 + 1] - 128;
                    sum[2] += (full[at * 4] * 54 + full[at * 4 + 1] * 183 + full[at * 4 + 2] * 19) >> 8;
                }
                lean[0].push_back(sum[0] / kAll), lean[1].push_back(sum[1] / kAll), light.push_back(sum[2] / kAll);
            }
    }
    if (!decodeVtGloss(page, gloss.data())) return false;
    for (size_t i = 0; i < kTexels; i++, rgba += 4)
        rgba[0] = clampByte(lean[0][i] + 128), rgba[1] = clampByte(lean[1][i] + 128), rgba[2] = gloss[i], rgba[3] = clampByte(light[i]);
    return true;
}

bool VtFile::open(const std::string& path, std::string* error) {
    close();
    auto fail = [&](const char* why) {
        if (error) *error = path + ": " + why;
        close();
        return false;
    };
    file_ = std::fopen(path.c_str(), "rb");
    if (!file_) return fail("cannot open");
    uint8_t h[kFileHeader];
    if (std::fread(h, 1, sizeof h, file_) != sizeof h) return fail("too short");
    if (le32(h) != kFileMagic || le32(h + 0x20) != kPageMagic) return fail("not a .pages file");
    pagesWide_ = le32(h + 4);
    levels_ = le32(h + 12);
    fileSize_ = le64(h + 24);
    if (levels_ < 1 || levels_ > 15 || pagesWide_ != 1u << (levels_ - 1)) return fail("unexpected size");
    if (uint32_t n = le16(h + 0x38)) {
        root_ = {uint64_t(le32(h + 0x28)) * 2, n * 2};
        known_[key(levels_ - 1, 0, 0)] = root_;
    }
    return true;
}

void VtFile::close() {
    if (file_) std::fclose(file_);
    file_ = nullptr;
    pagesWide_ = levels_ = 0;
    root_ = VtPageRef();
    known_.clear();
}

bool VtFile::read(VtPageRef ref, VtPage& out) {
    if (!file_ || !ref || ref.offset + ref.size > fileSize_) return false;
#ifdef _WIN32
    if (_fseeki64(file_, int64_t(ref.offset), SEEK_SET)) return false;
#else
    if (fseeko(file_, off_t(ref.offset), SEEK_SET)) return false;
#endif
    std::vector<uint8_t> b(ref.size);
    if (std::fread(b.data(), 1, b.size(), file_) != b.size() || !parseVtPage(std::move(b), out)) return false;
    if (out.level < levels_ && out.level > 0)
        for (uint32_t i = 0; i < 4; i++)  // absent children are remembered too
            known_[key(out.level - 1, out.x * 2 + (i & 1), out.y * 2 + (i >> 1))] = out.children[i];
    return true;
}

bool extractVtPages(const std::string& from, const std::string& to, const std::vector<std::pair<uint32_t, uint32_t>>& pages, std::string* error) {
    const auto fail = [&](const std::string& why) {
        if (error) *error = why;
        return false;
    };
    std::error_code ec;
    if (std::filesystem::equivalent(from, to, ec)) return fail(to + ": is the file to read from");
    VtFile in;
    if (!in.open(from, error)) return false;
    if (in.empty()) return fail(from + ": has no pages");
    // What to keep, the root first, so that each record is written after the one that names it.
    std::vector<std::set<std::pair<uint32_t, uint32_t>>> keep(in.levels());
    for (const auto& [x, y] : pages)
        for (uint32_t level = 0; level < in.levels(); level++) keep[level].insert({x >> level, y >> level});
    keep.back().insert({0, 0});
    uint8_t header[kFileHeader];
    {
        std::ifstream head(from, std::ios::binary);
        if (!head.read(reinterpret_cast<char*>(header), sizeof header)) return fail(from + ": too short");
    }
    const auto put32 = [](uint8_t* p, uint32_t v) {
        for (int i = 0; i < 4; i++) p[i] = uint8_t(v >> (8 * i));
    };
    struct Kept {
        uint64_t at;  // in the new file
        std::vector<uint8_t> bytes;
    };
    std::map<std::pair<uint32_t, uint32_t>, Kept> above;  // the level written last, whose links are still open
    std::ofstream out(to, std::ios::binary | std::ios::trunc);
    if (!out) return fail(to + ": cannot be written");
    out.write(reinterpret_cast<const char*>(header), sizeof header);
    uint64_t end = sizeof header;
    const auto flush = [&] {
        for (const auto& [place, k] : above) {
            out.seekp(std::streamoff(k.at));
            out.write(reinterpret_cast<const char*>(k.bytes.data()), std::streamsize(k.bytes.size()));
        }
        above.clear();
    };
    for (uint32_t level = in.levels(); level-- > 0;) {
        std::map<std::pair<uint32_t, uint32_t>, Kept> here;
        for (const auto& [x, y] : keep[level]) {
            VtPageRef ref;
            VtPage page;
            if (!in.find(level, x, y, ref)) continue;  // there is none, in the whole file either
            if (!in.read(ref, page)) return fail(from + ": a page cannot be read");
            const uint64_t at = (end + 15) / 16 * 16;
            if (at / 2 > 0xffffffffu) return fail(to + ": too large");
            for (int i = 0; i < 4; i++) put32(&page.bytes[size_t(8 + 4 * i)], 0), page.bytes[size_t(24 + 2 * i)] = page.bytes[size_t(25 + 2 * i)] = 0;
            uint8_t *place, *size;
            if (level + 1 == in.levels()) {
                place = header + 0x28, size = header + 0x38;
            } else {
                const auto parent = above.find({x / 2, y / 2});
                if (parent == above.end()) return fail(from + ": a page without one above it");
                const size_t i = (x & 1) + 2 * (y & 1);
                place = &parent->second.bytes[8 + 4 * i], size = &parent->second.bytes[24 + 2 * i];
            }
            put32(place, uint32_t(at / 2));
            size[0] = uint8_t(ref.size / 2), size[1] = uint8_t(ref.size / 2 >> 8);
            end = at + page.bytes.size();
            here[{x, y}] = {at, std::move(page.bytes)};
        }
        flush();
        above = std::move(here);
    }
    flush();
    put32(header + 24, uint32_t(end)), put32(header + 28, uint32_t(end >> 32));
    out.seekp(0);
    out.write(reinterpret_cast<const char*>(header), sizeof header);
    out.close();
    return out ? true : fail(to + ": cannot be written");
}

bool VtFile::find(uint32_t level, uint32_t x, uint32_t y, VtPageRef& out) {
    if (level >= levels_ || x >= pagesWide_ >> level || y >= pagesWide_ >> level) return false;
    uint32_t at = level;  // the finest level on the path whose reference is known
    auto it = known_.end();
    for (; at < levels_; at++)
        if ((it = known_.find(key(at, x >> (at - level), y >> (at - level)))) != known_.end()) break;
    if (it == known_.end()) return false;
    for (;; at--) {
        VtPageRef ref = it->second;
        if (!ref) return false;
        if (at == level) {
            out = ref;
            return true;
        }
        VtPage page;
        if (!read(ref, page) || page.level != at) return false;
        it = known_.find(key(at - 1, x >> (at - 1 - level), y >> (at - 1 - level)));
        if (it == known_.end()) return false;
    }
}

bool readVtPicture(VtFile& pages, const std::array<float, 4>& mapping, int largest, int& width, int& height, std::vector<uint8_t>& rgba, std::string* error) {
    const auto fail = [&](const char* why) {
        if (error) *error = why;
        return false;
    };
    for (float v : mapping)
        if (!(v >= 0 && v <= 1)) return fail("odd place");
    const float texels = float(pages.pagesWide()) * kVtPagePayload;
    const long w = std::lround(mapping[0] * texels), h = std::lround(mapping[1] * texels), x = std::lround(mapping[2] * texels), y = std::lround(mapping[3] * texels);
    if (w < 1 || h < 1 || w > largest || h > largest) return fail("odd size");
    std::vector<uint8_t> out(size_t(w) * size_t(h) * 4), colour(kVtPagePixels * 4), rest(kVtPagePixels * 2);
    for (long py = y / kVtPagePayload; py * kVtPagePayload < y + h; ++py)
        for (long px = x / kVtPagePayload; px * kVtPagePayload < x + w; ++px) {
            VtPageRef ref;
            VtPage page;
            if (!pages.find(0, uint32_t(px), uint32_t(py), ref) || !pages.read(ref, page) || !decodeVtDiffuse(page, colour.data()) || !decodeVtNormal(page, rest.data()))
                return fail("a page cannot be read");
            for (long row = std::max(y, py * kVtPagePayload); row < std::min(y + h, (py + 1) * kVtPagePayload); ++row)
                for (long at = std::max(x, px * kVtPagePayload); at < std::min(x + w, (px + 1) * kVtPagePayload); ++at) {
                    const size_t from = size_t((row - py * kVtPagePayload + kVtPageBorder) * kVtPageSize + at - px * kVtPagePayload + kVtPageBorder);
                    uint8_t* to = &out[size_t((row - y) * w + at - x) * 4];
                    std::copy_n(&colour[from * 4], 3, to);
                    to[3] = rest[from * 2 + 1];
                }
        }
    width = int(w), height = int(h), rgba = std::move(out);
    return true;
}

}  // namespace rage
