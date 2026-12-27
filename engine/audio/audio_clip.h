// One recorded sound, kept in its packed form (Microsoft ADPCM, 4 bits per sample) and unpacked block
// by block while it plays. A block unpacks on its own, so playback can start or loop at any block.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rage {

struct AudioClip {
    static constexpr uint32_t kFramesPerBlock = 128;
    static constexpr uint32_t kBytesPerChannelBlock = 70;

    uint32_t channels = 0;    // 1 or 2
    uint32_t sampleRate = 0;  // often an odd value such as 44082
    uint32_t frames = 0;
    // Looping playback goes from loopEnd (exclusive) back to loopStart. Files without loop points
    // have 0 and frames here. A loopStart above 0 means the file begins with a start-up part.
    uint32_t loopStart = 0;
    uint32_t loopEnd = 0;
    float loudness = -100;  // dB, see meanLoudness(); 0 is a square wave as loud as can be
    std::vector<uint8_t> data;

    bool hasIntro() const { return loopStart > 0; }
    double seconds() const { return sampleRate ? double(frames) / sampleRate : 0; }
    uint32_t blockBytes() const { return channels * kBytesPerChannelBlock; }
    uint32_t blockCount() const { return channels ? uint32_t(data.size() / blockBytes()) : 0; }
    // Unpacks 128 frames, interleaved. Blocks past the end give silence.
    void decodeBlock(uint32_t block, int16_t* out) const;
};

// The mean over some of its blocks, all over the recording: near enough, and quick for long ones too.
float meanLoudness(const AudioClip& clip);

// Unpacks one ADPCM block of 70 * channels bytes to 128 frames. Any input is safe.
void decodeAdpcmBlock(const uint8_t* block, uint32_t channels, int16_t* out);

// Reads a compressed/**.idmsa header. The sound data itself is in a stream file; it is not needed
// here. language picks one of the recordings of a localised file; if it is not there, the call fails.
bool parseIdmsa(const uint8_t* bytes, size_t size, std::string_view language, AudioClip& clip, uint32_t& dataSize,
                std::string& error);

// Attaches the stream data to a parsed clip after checking that the sizes agree.
bool attachAudioData(AudioClip& clip, uint32_t dataSize, std::vector<uint8_t> data, std::string& error);

}  // namespace rage
