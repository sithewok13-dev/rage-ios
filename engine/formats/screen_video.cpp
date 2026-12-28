#include "engine/formats/screen_video.h"

#include <algorithm>
#include <cmath>

namespace rage {
namespace {

constexpr uint32_t kMagic = 0x00354456;
constexpr uint32_t kMaxFrames = 100000;

// The codes of ITU-T T.81, tables K.3 to K.6: how many there are of each length, and what they mean.
struct CodeTable {
    uint8_t counts[16];
    const uint8_t* values;
};
constexpr uint8_t kSizes[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
constexpr uint8_t kRunsY[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1,
    0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37,
    0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a,
    0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3,
    0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3,
    0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};
constexpr uint8_t kRunsC[162] = {
    0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1,
    0x09, 0x23, 0x33, 0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36,
    0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
    0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a,
    0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca,
    0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};
constexpr CodeTable kSizeCodes[2] = {{{0, 1, 5, 1, 1, 1, 1, 1, 1}, kSizes}, {{0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1}, kSizes}};
constexpr CodeTable kRunCodes[2] = {{{0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 125}, kRunsY}, {{0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 119}, kRunsC}};

constexpr uint8_t kZigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
                                 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
constexpr uint8_t kStepsY[64] = {3, 2, 1,  3,  4,  7,  10, 12, 2, 2,  2,  3,  5,  11, 11, 10, 2, 2,  3,  4,  7,  11, 13, 11, 2,  3,  4,  5,  10, 17, 15, 12,
                                 3, 4, 7, 11, 13, 21, 20, 15, 4, 6, 10, 12, 16, 20, 22, 18, 9, 12, 15, 17, 20, 24, 23, 20, 14, 18, 18, 19, 22, 19, 20, 19};
constexpr uint8_t kStepC = 3;

uint32_t big(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

class Bits {
public:
    Bits(const uint8_t* data, size_t size) : data_(data), size_(size) {}
    bool bad() const { return bad_; }
    int bit() {
        if (at_ >= size_ * 8) return bad_ = true, 0;
        const int b = data_[at_ / 8] >> (7 - at_ % 8) & 1;
        return ++at_, b;
    }
    uint8_t symbol(const CodeTable& t) {
        int code = 0, first = 0, index = 0;
        for (const uint8_t n : t.counts) {
            code = code * 2 + bit(), first *= 2;
            if (bad_) return 0;
            if (code < first + n) return t.values[index + code - first];
            first += n, index += n;
        }
        return bad_ = true, 0;
    }
    int value(int size) {
        int v = 0;
        for (int i = 0; i < size; ++i) v = v * 2 + bit();
        return size && v < 1 << (size - 1) ? v - (1 << size) + 1 : v;
    }

private:
    const uint8_t* data_;
    size_t size_, at_ = 0;
    bool bad_ = false;
};

struct Waves {
    float at[8][8];  // [frequency][place]
    Waves() {
        for (int u = 0; u < 8; ++u)
            for (int x = 0; x < 8; ++x) at[u][x] = float((u ? 0.5 : std::sqrt(0.125)) * std::cos((2 * x + 1) * u * 3.14159265358979 / 16));
    }
};

// One block of 8 x 8 numbers, `stride` apart from row to row.
bool block(Bits& in, bool colour, int& level, float* out, size_t stride) {
    static const Waves waves;
    float c[64] = {};
    level += in.value(in.symbol(kSizeCodes[colour]));
    level = std::clamp(level, -4096, 4096);
    c[0] = float(level * (colour ? kStepC : kStepsY[0]));
    bool even = true;
    for (int k = 1; k < 64; ++k) {
        const uint8_t s = in.symbol(kRunCodes[colour]);
        if (in.bad()) return false;
        if (s == 0) break;
        k += s >> 4;
        if (s == 0xf0) continue;
        if (k > 63) return false;
        const int v = in.value(s & 15);
        c[kZigzag[k]] = float(v * (colour ? kStepC : kStepsY[kZigzag[k]]));
        even = false;
    }
    if (in.bad()) return false;
    if (even) {
        for (int y = 0; y < 8; ++y) std::fill_n(out + size_t(y) * stride, 8, c[0] / 8);
        return true;
    }
    float rows[64] = {};
    for (int v = 0; v < 8; ++v)
        for (int u = 0; u < 8; ++u)
            if (const float f = c[v * 8 + u]; f != 0)
                for (int x = 0; x < 8; ++x) rows[v * 8 + x] += f * waves.at[u][x];
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) {
            float sum = 0;
            for (int v = 0; v < 8; ++v) sum += rows[v * 8 + x] * waves.at[v][y];
            out[size_t(y) * stride + size_t(x)] = sum;
        }
    return true;
}

uint8_t byte(float v) { return uint8_t(std::clamp(v, 0.0f, 255.0f) + 0.5f); }

}  // namespace

bool ScreenVideo::open(std::vector<uint8_t> data, std::string& error) {
    *this = ScreenVideo();
    const auto fail = [&](const char* why) { return error = why, false; };
    if (data.size() < 16 || big(data.data()) != kMagic) return fail("not a film for screens");
    const uint32_t rate = big(data.data() + 4), n = big(data.data() + 8);
    if (rate < 1 || rate > 120 || n < 1 || n > kMaxFrames) return fail("a film with an odd number of frames");
    const size_t table = 12 + (size_t(n) + 1) * 4;
    if (data.size() < table) return fail("the film ends in its table");
    std::vector<uint32_t> starts(n + 1);
    for (size_t i = 0; i <= n; ++i) {
        starts[i] = big(data.data() + 12 + i * 4);
        if (starts[i] < (i ? starts[i - 1] : table) || starts[i] > data.size()) return fail("the film has a frame outside of it");
    }
    data_ = std::move(data), starts_ = std::move(starts), rate_ = rate;
    return true;
}

uint32_t ScreenVideo::frameAt(double seconds) const {
    if (!frames() || !(seconds > 0) || !(seconds < 1e9)) return 0;
    return uint32_t(uint64_t(seconds * rate_ + 1e-6) % frames());
}

bool ScreenVideo::read(uint32_t frame, std::vector<uint8_t>& out) const {
    out.assign(size_t(kSize) * kSize * 4, 0);
    for (size_t i = 3; i < out.size(); i += 4) out[i] = 255;
    if (frame >= frames()) return false;
    Bits in(data_.data() + starts_[frame], starts_[frame + 1] - starts_[frame]);
    int levels[3] = {};
    for (size_t top = 0; top < kSize; top += 16)
        for (size_t left = 0; left < kSize; left += 16) {
            float y[256], co[64], cg[64];
            for (size_t b = 0; b < 4; ++b)
                if (!block(in, false, levels[0], y + (b / 2) * 128 + b % 2 * 8, 16)) return false;
            if (!block(in, true, levels[1], co, 8) || !block(in, true, levels[2], cg, 8)) return false;
            for (size_t v = 0; v < 16; ++v)
                for (size_t u = 0; u < 16; ++u) {
                    uint8_t* p = &out[((top + v) * kSize + left + u) * 4];
                    const float l = y[v * 16 + u] + 128, o = (co[v / 2 * 8 + u / 2] - 64) * 2, g = (cg[v / 2 * 8 + u / 2] - 64) * 2;
                    p[0] = byte(l + o - g), p[1] = byte(l + g), p[2] = byte(l - o - g);
                }
        }
    return true;
}

void calmFilm(const std::vector<uint8_t>& shown, std::vector<uint8_t>& next, uint32_t frames) {
    constexpr uint32_t kParts = 4, kPart = ScreenVideo::kSize / kParts;
    constexpr float kMost = 0.03f;  // of full brightness, linear, in a thirtieth of a second (measured on the game's own films)
    if (shown.size() != next.size() || next.size() != size_t(ScreenVideo::kSize) * ScreenVideo::kSize * 4 || frames > 15) return;
    float most = 0;
    for (uint32_t part = 0; part < kParts * kParts; ++part) {
        float changed = 0;
        for (uint32_t y = 0; y < kPart; y += 2)
            for (uint32_t x = 0; x < kPart; x += 2) {
                const size_t at = (size_t(part / kParts * kPart + y) * ScreenVideo::kSize + part % kParts * kPart + x) * 4;
                // Squares are near enough to what the screen makes of the numbers.
                const auto light = [at](const std::vector<uint8_t>& p) { return 0.21f * float(p[at]) * float(p[at]) + 0.72f * float(p[at + 1]) * float(p[at + 1]) + 0.07f * float(p[at + 2]) * float(p[at + 2]); };
                changed += light(next) - light(shown);
            }
        most = std::max(most, std::fabs(changed) * 4 / (float(kPart * kPart) * 65025));
    }
    const float allowed = kMost * float(std::max(1u, frames));
    if (most <= allowed) return;
    const int share = std::max(1, int(allowed / most * 256));
    for (size_t i = 0; i < next.size(); ++i) {
        const int d = (int(next[i]) - int(shown[i])) * share;
        next[i] = uint8_t(int(shown[i]) + (d + (d < 0 ? -128 : 128)) / 256);
    }
}

}  // namespace rage
