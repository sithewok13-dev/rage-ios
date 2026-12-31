#include "engine/audio/mixer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

namespace rage {
namespace {

constexpr double kPiD = 3.14159265358979323846;

// Resampling uses a windowed sinc of 24 points, tabulated at 128 positions between two input frames
// with linear interpolation in between. Speeding a sound up needs a lower cut-off to avoid aliasing,
// so there is one table for each of these speeds.
constexpr int kTaps = 24, kPhases = 128, kBefore = kTaps / 2 - 1;
constexpr float kLevels[] = {1.0f, 1.2f, 1.45f, 1.8f, 2.4f, 3.2f, 4.5f, 8.0f};
constexpr int kLevelCount = int(std::size(kLevels));
constexpr int kTableSize = (kPhases + 1) * kTaps;

double bessel0(double x) {
    double sum = 1, term = 1;
    for (int k = 1; k < 40; ++k) {
        term *= (x / (2 * k)) * (x / (2 * k));
        sum += term;
    }
    return sum;
}

std::vector<float> makeKernels() {
    std::vector<float> out(size_t(kLevelCount) * kTableSize);
    float* k = out.data();
    const double beta = 5.6;
    for (float level : kLevels) {
        const double cutoff = 0.92 / level;  // relative to half the input rate
        for (int phase = 0; phase <= kPhases; ++phase, k += kTaps) {
            double sum = 0;
            double w[kTaps];
            for (int i = 0; i < kTaps; ++i) {
                const double t = i - kBefore - double(phase) / kPhases;
                const double r = t / (kTaps / 2);
                const double window = std::fabs(r) < 1 ? bessel0(beta * std::sqrt(1 - r * r)) / bessel0(beta) : 0;
                const double a = kPiD * cutoff * t;
                w[i] = window * (std::fabs(a) < 1e-9 ? 1 : std::sin(a) / a);
                sum += w[i];
            }
            for (int i = 0; i < kTaps; ++i) k[i] = float(w[i] / sum);
        }
    }
    return out;
}

float finite(float v, float lo, float hi, float fallback) {
    return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
}

using AtomicFloat = std::atomic<float>;
static_assert(AtomicFloat::is_always_lock_free && std::atomic<uint32_t>::is_always_lock_free);

}  // namespace

struct Mixer::Voice {
    enum State : uint32_t { Free, Playing, Finished };
    static constexpr int kSmooth = 96;  // frames, about 2 ms
    static constexpr int kInput = kTaps + int(AudioClip::kFramesPerBlock);

    // Shared.
    std::atomic<uint32_t> state{Free};
    AtomicFloat gain[2][2] = {};
    AtomicFloat speed{1}, lowPassHz{0}, send{0};
    AtomicFloat stopFade{-1};  // seconds; negative while the voice should go on
    std::atomic<bool> paused{false};
    std::atomic<uint32_t> frame{0};

    // Written by the control thread before it sets Playing; constant until it sees Finished.
    std::shared_ptr<const AudioClip> owner;
    const AudioClip* clip = nullptr;
    bool loop = false;
    uint32_t startFrame = 0;
    float fadeIn = 0;

    bool discarded = false;  // control thread only

    // Audio thread only.
    bool running = false;
    float level = 1;        // fade in and out
    float pauseLevel = 1;
    float now[2][2] = {}, sendNow = 0;
    float filter[2][2] = {};
    float open = -1;  // the low pass as it is now: share of the way to the next sample, 1 is off; -1 before the first chunk
    float input[2][kInput];  // unpacked frames; the kernel reads kTaps of them
    int filled = 0;
    int endAt = -1;          // index in input where a clip that does not loop ends
    uint64_t position = 0;   // in input, 32.32 fixed point
    bool wrapped = false;    // has been round the loop
    uint32_t next = 0;       // clip frame that comes after input[filled - 1]

    void begin();
    void refill();
    void end() {
        running = false;
        state.store(Finished, std::memory_order_release);
    }
};

void Mixer::Voice::begin() {
    running = true;
    level = fadeIn > 0 ? 0.0f : 1.0f;
    pauseLevel = paused.load(std::memory_order_relaxed) ? 0.0f : 1.0f;
    for (int c = 0; c < 2; ++c)
        for (int e = 0; e < 2; ++e) {
            now[c][e] = gain[c][e].load(std::memory_order_relaxed);
            filter[c][e] = 0;
        }
    open = -1;
    sendNow = send.load(std::memory_order_relaxed);
    std::memset(input, 0, sizeof input);
    filled = kBefore;  // silence before the first frame
    endAt = -1;
    position = 0;
    wrapped = false;
    next = startFrame;
}

// Drops frames the kernel has passed and unpacks up to one more block.
void Mixer::Voice::refill() {
    const int used = std::min(int(position >> 32), filled);
    const uint32_t channels = clip->channels;
    for (uint32_t c = 0; c < channels; ++c)
        std::memmove(input[c], input[c] + used, sizeof(float) * size_t(filled - used));
    filled -= used;
    position -= uint64_t(used) << 32;
    if (endAt >= 0) endAt = std::max(0, endAt - used);

    constexpr uint32_t kBlock = AudioClip::kFramesPerBlock;
    const uint32_t stop = loop ? clip->loopEnd : clip->frames;
    const bool around = loop && next >= stop;
    if (around) {
        next = clip->loopStart;
        wrapped = true;
    }
    if (next >= stop) {
        if (endAt < 0) endAt = filled;
        for (uint32_t c = 0; c < channels; ++c) std::fill_n(input[c] + filled, kBlock, 0.0f);
        filled += kBlock;
        return;
    }
    int16_t frames[2 * kBlock];
    clip->decodeBlock(next / kBlock, frames);
    const uint32_t from = next % kBlock, count = std::min(kBlock - from, stop - next);
    for (uint32_t c = 0; c < channels; ++c)
        for (uint32_t i = 0; i < count; ++i)
            input[c][uint32_t(filled) + i] = float(frames[(from + i) * channels + c]) * (1.0f / 32768.0f);
    // Some recordings do not end where they begin, or break off: that would be heard as a click.
    const int n = int(count);
    for (uint32_t c = 0; c < channels; ++c) {
        float* const at = input[c] + filled;
        if (around && filled > 0) {
            const float step = at[-1] - at[0];
            float usual = 0;
            for (int i = 1; i < std::min(n, kSmooth); ++i) usual = std::max(usual, std::fabs(at[i] - at[i - 1]));
            for (int i = 1; i < std::min(filled, kSmooth); ++i) usual = std::max(usual, std::fabs(at[-i] - at[-i - 1]));
            if (std::fabs(step) > 0.02f && std::fabs(step) > 2 * usual)
                for (int i = 0; i < std::min(n, kSmooth); ++i) at[i] += step * (1 - (float(i) + 0.5f) / float(std::min(n, kSmooth)));
        }
        if (!wrapped && next == startFrame && std::fabs(at[0]) > 0.02f) {
            // Others begin in the middle of a wave. The hit at the start of a shot is not that: it has steps like it in itself.
            float usual = 0;
            for (int i = 1; i < n; ++i) usual = std::max(usual, std::fabs(at[i] - at[i - 1]));
            if (std::fabs(at[0]) > 5 * usual)
                for (int i = 0; i < std::min(n, kSmooth); ++i) at[i] *= (float(i) + 0.5f) / float(std::min(n, kSmooth));
        }
        if (!loop && next + count >= stop && std::fabs(at[n - 1]) > 0.02f)
            for (int i = 0; i < std::min(n, kSmooth); ++i) at[n - 1 - i] *= (float(i) + 0.5f) / float(std::min(n, kSmooth));
    }
    filled += n;
    next += count;
}

Mixer::Mixer(uint32_t sampleRate)
    : rate_(std::clamp(sampleRate, 8000u, 192000u)), kernels_(makeKernels()), voices_(new Voice[kVoices]), echo_(rate_) {
    static_assert(kChunk == Echo::kChunk);
    const float chunkSeconds = float(kChunk) / float(rate_);
    smoothing_ = 1 - std::exp(-chunkSeconds / 0.012f);
    pauseStep_ = chunkSeconds / 0.03f;
    limiterRelease_ = 1 - std::exp(-chunkSeconds / 0.15f);
}

Mixer::~Mixer() = default;

int Mixer::start(std::shared_ptr<const AudioClip> clip, const VoiceParams& params, bool loop, uint32_t startFrame,
                 float fadeIn) {
    if (!clip || clip->channels < 1 || clip->channels > 2 || !clip->sampleRate || !clip->frames ||
        clip->loopStart >= clip->loopEnd || clip->loopEnd > clip->frames)
        return -1;
    collect();
    for (int i = 0; i < kVoices; ++i) {
        Voice& v = voices_[i];
        if (v.state.load(std::memory_order_acquire) != Voice::Free) continue;
        v.clip = clip.get();
        v.owner = std::move(clip);
        v.loop = loop;
        v.startFrame = std::min(startFrame, v.clip->frames);
        v.fadeIn = fadeIn > 0 ? fadeIn : 0;
        v.stopFade.store(-1, std::memory_order_relaxed);
        v.paused.store(false, std::memory_order_relaxed);
        v.frame.store(v.startFrame, std::memory_order_relaxed);
        setParams(i, params);
        v.state.store(Voice::Playing, std::memory_order_release);
        return i;
    }
    return -1;
}

void Mixer::setParams(int voice, const VoiceParams& p) {
    if (voice < 0 || voice >= kVoices) return;
    Voice& v = voices_[voice];
    for (int c = 0; c < 2; ++c)
        for (int e = 0; e < 2; ++e) v.gain[c][e].store(finite(p.gain[c][e], 0, 16, 0), std::memory_order_relaxed);
    v.speed.store(finite(p.speed, 0.01f, kMaxSpeed, 1), std::memory_order_relaxed);
    v.lowPassHz.store(finite(p.lowPassHz, 0, 1e6f, 0), std::memory_order_relaxed);
    v.send.store(finite(p.send, 0, 4, 0), std::memory_order_relaxed);
}

void Mixer::setPaused(int voice, bool paused) {
    if (voice >= 0 && voice < kVoices) voices_[voice].paused.store(paused, std::memory_order_relaxed);
}

void Mixer::stop(int voice, float fade) {
    if (voice >= 0 && voice < kVoices) voices_[voice].stopFade.store(finite(fade, 0, 60, 0), std::memory_order_relaxed);
}

bool Mixer::finished(int voice) const {
    return voice >= 0 && voice < kVoices && voices_[voice].state.load(std::memory_order_acquire) == Voice::Finished;
}

uint32_t Mixer::playFrame(int voice) const {
    return voice >= 0 && voice < kVoices ? voices_[voice].frame.load(std::memory_order_relaxed) : 0;
}

void Mixer::release(int voice) {
    if (!finished(voice)) return;
    Voice& v = voices_[voice];
    v.owner.reset();
    v.discarded = false;
    v.clip = nullptr;
    v.state.store(Voice::Free, std::memory_order_release);
}

void Mixer::discard(int voice, float fade) {
    if (voice < 0 || voice >= kVoices) return;
    stop(voice, fade);
    voices_[voice].discarded = true;
}

void Mixer::collect() {
    for (int i = 0; i < kVoices; ++i)
        if (voices_[i].discarded) release(i);
}

int Mixer::voicesInUse() const {
    int n = 0;
    for (int i = 0; i < kVoices; ++i) n += voices_[i].state.load(std::memory_order_relaxed) == Voice::Playing;
    return n;
}

void Mixer::addVoice(Voice& v) {
    if (!v.running) {
        v.begin();
        if (meter_) std::memset(meter_->filter[&v - voices_.get()], 0, sizeof meter_->filter[0]);
    }

    const float paused = v.paused.load(std::memory_order_relaxed) ? 0.0f : 1.0f;
    const float stopFade = v.stopFade.load(std::memory_order_relaxed);
    const float pauseFrom = v.pauseLevel;
    if (pauseFrom == 0 && paused == 0) {
        if (stopFade >= 0) v.end();
        return;
    }
    v.pauseLevel += std::clamp(paused - pauseFrom, -pauseStep_, pauseStep_);

    const float chunkSeconds = float(kChunk) / float(rate_);
    const float levelFrom = v.level;
    if (stopFade >= 0)
        v.level = stopFade > chunkSeconds ? std::max(0.0f, v.level - chunkSeconds / stopFade) : 0.0f;
    else if (v.level < 1)
        v.level = std::min(1.0f, v.level + chunkSeconds / std::max(v.fadeIn, chunkSeconds));
    const float outerFrom = levelFrom * pauseFrom, outerTo = v.level * v.pauseLevel;

    const uint32_t channels = v.clip->channels;
    const float ratio =
        std::min(v.speed.load(std::memory_order_relaxed) * float(v.clip->sampleRate) / float(rate_), kMaxSpeed);
    const uint64_t step = uint64_t(double(ratio) * 4294967296.0);
    int table = 0;
    while (table + 1 < kLevelCount && kLevels[table] * 1.01f < ratio) ++table;
    const float* kernels = kernels_.data() + size_t(table) * kTableSize;

    float dry[2][kChunk];
    for (int i = 0; i < kChunk; ++i) {
        while (int(v.position >> 32) + kTaps > v.filled) v.refill();
        const int at = int(v.position >> 32);
        const uint32_t fraction = uint32_t(v.position);
        const float* k = kernels + (fraction >> 25) * kTaps;
        const float t = float(fraction & 0x1ffffffu) * (1.0f / 33554432.0f);
        for (uint32_t c = 0; c < channels; ++c) {
            const float* in = v.input[c] + at;
            float sum[4] = {};
            for (int j = 0; j < kTaps; j += 4)
                for (int n = 0; n < 4; ++n)
                    sum[n] += in[j + n] * (k[j + n] + (k[j + n + kTaps] - k[j + n]) * t);
            dry[c][i] = sum[0] + sum[1] + sum[2] + sum[3];
        }
        v.position += step;
    }

    // The low pass glides like the loudness: set at once, a sound let out from behind a wall would jump.
    const float hz = v.lowPassHz.load(std::memory_order_relaxed);
    const float open = hz > 0 && hz < 0.45f * float(rate_) ? 1 - std::exp(float(-2 * kPiD) * hz / float(rate_)) : 1;
    v.open = v.open < 0 ? open : v.open + (open - v.open) * smoothing_;
    if (open == 1 && v.open > 0.99f) v.open = 1;
    if (v.open < 1) {
        const float a = v.open;
        for (uint32_t c = 0; c < channels; ++c) {
            float s0 = v.filter[c][0], s1 = v.filter[c][1];
            for (float& x : dry[c]) {
                s0 += a * (x - s0);
                s1 += a * (s0 - s1);
                x = s1;
            }
            // Keeps the state out of the very slow range of tiny numbers.
            v.filter[c][0] = std::fabs(s0) < 1e-12f ? 0 : s0;
            v.filter[c][1] = std::fabs(s1) < 1e-12f ? 0 : s1;
        }
    } else {
        for (uint32_t c = 0; c < channels; ++c) v.filter[c][0] = v.filter[c][1] = dry[c][kChunk - 1];
    }

    if (meter_) {
        const size_t n = size_t(&v - voices_.get());
        const float a = 1 - std::exp(float(-2 * kPiD) * 400 / float(rate_));
        for (uint32_t c = 0; c < channels; ++c) {
            float all = 0, high = 0;
            float (&f)[2] = meter_->filter[n][c];
            for (const float x : dry[c]) {
                f[0] += a * (x - f[0]);
                const float once = x - f[0];
                f[1] += a * (once - f[1]);
                all += x * x, high += (once - f[1]) * (once - f[1]);
            }
            const float gains = (v.now[c][0] * v.now[c][0] + v.now[c][1] * v.now[c][1]) * outerTo * outerTo * (1.0f / kChunk);
            meter_->power[n] += all * gains, meter_->high[n] += high * gains;
        }
    }

    for (uint32_t c = 0; c < channels; ++c)
        for (int e = 0; e < 2; ++e) {
            const float from = v.now[c][e] * outerFrom;
            v.now[c][e] += (v.gain[c][e].load(std::memory_order_relaxed) - v.now[c][e]) * smoothing_;
            const float slope = (v.now[c][e] * outerTo - from) * (1.0f / kChunk);
            if (from == 0 && slope == 0) continue;
            float* out = mix_[e];
            for (int i = 0; i < kChunk; ++i) out[i] += dry[c][i] * (from + slope * float(i + 1));
        }

    const float sendFrom = v.sendNow * outerFrom;
    v.sendNow += (v.send.load(std::memory_order_relaxed) - v.sendNow) * smoothing_;
    if (v.sendNow < 1e-6f) v.sendNow = 0;
    const float sendSlope = (v.sendNow * outerTo - sendFrom) * (1.0f / kChunk);
    if (gathering_ && (sendFrom != 0 || sendSlope != 0)) {
        // Both channels of a stereo recording, no louder than one of them would be.
        const float half = channels > 1 ? 0.7071f : 1.0f;
        for (uint32_t c = 0; c < channels; ++c)
            for (int i = 0; i < kChunk; ++i) send_[i] += dry[c][i] * half * (sendFrom + sendSlope * float(i + 1));
        sent_ = true;
    }

    // Where the ear is, approximately: the frames read ahead lie between here and next.
    const uint32_t ahead = uint32_t(std::max(0, v.filled - kBefore - int(v.position >> 32)));
    const uint32_t first = v.wrapped ? v.clip->loopStart : 0, since = v.next - first;
    uint32_t frame = first;
    if (since >= ahead)
        frame = v.next - ahead;
    else if (v.wrapped)
        frame = v.clip->loopEnd - std::min(ahead - since, v.clip->loopEnd - first);
    v.frame.store(frame, std::memory_order_relaxed);

    const bool ended = v.endAt >= 0 && int(v.position >> 32) >= v.endAt;
    if (ended || (stopFade >= 0 && v.level <= 0)) v.end();
}

void Mixer::renderChunk() {
    rendered_.store(rendered_.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
    std::memset(mix_, 0, sizeof mix_);
    if (sent_) std::memset(send_, 0, sizeof send_), sent_ = false;
    gathering_ = echo_.wanted();
    for (int i = 0; i < kVoices; ++i)
        if (voices_[i].state.load(std::memory_order_acquire) == Voice::Playing) addVoice(voices_[i]);
    if (sent_ || !echo_.asleep()) echo_.process(send_, mix_[0], mix_[1]);
    shownEcho_.store(!echo_.asleep(), std::memory_order_relaxed);

    const float masterFrom = masterNow_;
    masterNow_ += (finite(master_.load(std::memory_order_relaxed), 0, 16, 1) - masterNow_) * smoothing_;
    const float slope = (masterNow_ - masterFrom) * (1.0f / kChunk);
    float peak = 0;
    for (auto& ear : mix_)
        for (int i = 0; i < kChunk; ++i) {
            ear[i] *= masterFrom + slope * float(i + 1);
            peak = std::max(peak, std::fabs(ear[i]));
        }

    // Limiter. The gain moves in a straight line over the held chunk between two values that are both
    // low enough for it, so the output never passes the ceiling and there is no clipping.
    constexpr float kCeiling = 0.97f;
    const float need = peak > kCeiling ? kCeiling / peak : 1.0f;
    const float from = limiter_;
    limiter_ = std::min({from + (1 - from) * limiterRelease_, need, heldNeed_});
    const float gainSlope = (limiter_ - from) * (1.0f / kChunk);
    for (int e = 0; e < 2; ++e)
        for (int i = 0; i < kChunk; ++i) ready_[e][i] = held_[e][i] * (from + gainSlope * float(i + 1));
    std::memcpy(held_, mix_, sizeof held_);
    heldNeed_ = need;
    readyLeft_ = kChunk;
    peak_.store(peak, std::memory_order_relaxed);
    shownLimiter_.store(limiter_, std::memory_order_relaxed);
    if (meter_) ++meter_->chunks, meter_->peak = std::max(meter_->peak, peak), meter_->limiter = std::min(meter_->limiter, limiter_);
}

void Mixer::render(float* left, float* right, int frames) {
    while (frames > 0) {
        if (!readyLeft_) renderChunk();
        const int n = std::min(frames, readyLeft_), at = kChunk - readyLeft_;
        std::memcpy(left, ready_[0] + at, sizeof(float) * size_t(n));
        std::memcpy(right, ready_[1] + at, sizeof(float) * size_t(n));
        left += n;
        right += n;
        readyLeft_ -= n;
        frames -= n;
    }
}

void Mixer::renderInterleaved(float* out, int frames) {
    while (frames > 0) {
        if (!readyLeft_) renderChunk();
        const int n = std::min(frames, readyLeft_), at = kChunk - readyLeft_;
        for (int i = 0; i < n; ++i) {
            *out++ = ready_[0][at + i];
            *out++ = ready_[1][at + i];
        }
        readyLeft_ -= n;
        frames -= n;
    }
}

}  // namespace rage
