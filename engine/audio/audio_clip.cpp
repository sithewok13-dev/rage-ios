#include "engine/audio/audio_clip.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>

namespace rage {
namespace {

// The predictor pairs and step table of Microsoft ADPCM.
constexpr int kPredictors[7][2] = {{256, 0}, {512, -256}, {0, 0}, {192, 64}, {240, 0}, {460, -208}, {392, -232}};
constexpr int kStep[16] = {230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230};

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint32_t le16(const uint8_t* p) { return uint32_t(p[1]) << 8 | p[0]; }
uint32_t le32(const uint8_t* p) { return le16(p + 2) << 16 | le16(p); }
int le16s(const uint8_t* p) { return int16_t(uint16_t(le16(p))); }

struct Channel {
    int c1, c2, delta, s1, s2;

    int16_t next(int nibble) {
        // The division rounds towards zero; a shift would drift away from the original.
        const int value = (s1 * c1 + s2 * c2) / 256 + (nibble >= 8 ? nibble - 16 : nibble) * delta;
        s2 = s1;
        s1 = std::clamp(value, -32768, 32767);
        delta = std::clamp(kStep[nibble] * delta / 256, 16, INT_MAX / 768);
        return int16_t(s1);
    }
};

constexpr size_t kHeaderSize = 9, kLanguageSize = 24, kInfoSize = 99;

}  // namespace

void decodeAdpcmBlock(const uint8_t* p, uint32_t channels, int16_t* out) {
    Channel ch[2];
    if (channels < 1 || channels > 2) return;
    for (uint32_t c = 0; c < channels; ++c) {
        const int* k = kPredictors[p[c] < 7 ? p[c] : 0];
        const uint8_t* q = p + channels + 2 * c;
        ch[c] = {k[0], k[1], std::max(le16s(q), 16), le16s(q + 2 * channels), le16s(q + 4 * channels)};
        out[c] = int16_t(ch[c].s2);
        out[channels + c] = int16_t(ch[c].s1);
    }
    p += 7 * channels;
    out += 2 * channels;
    Channel& left = ch[0];
    Channel& right = ch[channels - 1];
    for (uint32_t i = 0; i < 63 * channels; ++i) {
        *out++ = left.next(p[i] >> 4);
        *out++ = right.next(p[i] & 15);
    }
}

void AudioClip::decodeBlock(uint32_t block, int16_t* out) const {
    if (block < blockCount())
        decodeAdpcmBlock(data.data() + size_t(block) * blockBytes(), channels, out);
    else
        std::memset(out, 0, sizeof(int16_t) * kFramesPerBlock * std::min(channels, 2u));
}

float meanLoudness(const AudioClip& clip) {
    constexpr uint32_t kMost = 64;
    if (clip.channels < 1 || clip.channels > 2) return -100;
    const uint32_t blocks = clip.blockCount(), tried = std::min(blocks, kMost);
    if (!tried) return -100;
    double sum = 0;
    int16_t out[AudioClip::kFramesPerBlock * 2];
    for (uint32_t i = 0; i < tried; ++i) {
        clip.decodeBlock(uint32_t(uint64_t(i) * blocks / tried), out);
        for (uint32_t k = 0; k < AudioClip::kFramesPerBlock * clip.channels; ++k) sum += double(out[k]) * out[k];
    }
    return float(10 * std::log10(std::max(sum / (double(tried) * AudioClip::kFramesPerBlock * clip.channels) / (32768.0 * 32768.0), 1e-10)));
}

bool parseIdmsa(const uint8_t* bytes, size_t size, std::string_view language, AudioClip& clip, uint32_t& dataSize,
                std::string& error) {
    clip = AudioClip();
    dataSize = 0;
    const auto fail = [&](const char* what) {
        clip = AudioClip();
        error = std::string("idmsa: ") + what;
        return false;
    };
    if (size < kHeaderSize || std::memcmp(bytes, "mzrt", 4) != 0) return fail("not a sound header");
    const uint32_t count = be32(bytes + 4);
    if (count == 0 || count > (size - kHeaderSize) / kLanguageSize) return fail("bad language count");
    const bool localised = bytes[8] != 0;

    const uint8_t* entry = nullptr;
    for (uint32_t i = 0; i < count && !entry; ++i) {
        const uint8_t* e = bytes + kHeaderSize + i * kLanguageSize;
        size_t n = 0;  // there is rubbish after the terminating zero
        while (n < 16 && e[n]) ++n;
        if (!localised || std::string_view(reinterpret_cast<const char*>(e), n) == language) entry = e;
    }
    if (!entry) return fail("no recording in this language");
    dataSize = be32(entry + 16);
    const uint32_t offset = be32(entry + 20);
    if (size < kInfoSize || offset > size - kInfoSize) return fail("sound description is outside the file");

    const uint8_t* info = bytes + offset;
    const uint8_t* format = info + 49;  // a little-endian ADPCMWAVEFORMAT
    clip.frames = be32(info + 9);
    clip.loopStart = be32(info + 25);
    const uint32_t loopLast = be32(info + 29);
    clip.channels = le16(format + 2);
    clip.sampleRate = le32(format + 4);
    if (le16(format) != 2 || le16(format + 14) != 4 || le16(format + 18) != AudioClip::kFramesPerBlock)
        return fail("unknown codec");
    if (clip.channels < 1 || clip.channels > 2 || le16(format + 12) != clip.blockBytes())
        return fail("unsupported channel layout");
    if (clip.sampleRate < 4000 || clip.sampleRate > 192000) return fail("bad sample rate");
    if (le16(format + 20) != 7) return fail("unknown predictors");
    for (int i = 0; i < 7; ++i)
        if (le16s(format + 22 + 4 * i) != kPredictors[i][0] || le16s(format + 24 + 4 * i) != kPredictors[i][1])
            return fail("unknown predictors");
    const uint64_t capacity = uint64_t(dataSize / clip.blockBytes()) * AudioClip::kFramesPerBlock;
    if (clip.frames == 0 || clip.frames > capacity) return fail("length does not match the data size");
    clip.loopEnd = loopLast < clip.frames ? loopLast + 1 : clip.frames;
    if (clip.loopStart >= clip.loopEnd) clip.loopStart = 0;
    return true;
}

bool attachAudioData(AudioClip& clip, uint32_t dataSize, std::vector<uint8_t> data, std::string& error) {
    if (data.size() != dataSize) {
        error = "sound data has the wrong size";
        return false;
    }
    clip.data = std::move(data);
    return true;
}

}  // namespace rage
