#include "engine/audio/echo.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace rage {
namespace {

constexpr float kLongestFront = 0.66f;  // seconds: reflections and tail may each begin 0.3 s late, and take a little more
constexpr float kInaudible = 1e-5f, kNothing = 1e-7f;
// Seconds. No two of them share a rhythm. The tail of a small room begins with shorter ones.
constexpr float kLineSeconds[8] = {0.0297f, 0.0331f, 0.0373f, 0.0419f, 0.0457f, 0.0503f, 0.0547f, 0.0587f};
constexpr float kDiffuserSeconds[2] = {0.0047f, 0.0113f};
// When the reflections come, between the first one and the tail, and how strong they are.
constexpr float kEarlyAt[2][4] = {{0, 0.31f, 0.57f, 0.83f}, {0.07f, 0.23f, 0.66f, 0.94f}};
constexpr float kEarlyGain[2][4] = {{0.70f, -0.51f, 0.40f, 0.30f}, {0.70f, 0.51f, -0.40f, 0.30f}};  // squares add up to 1

float finite(float v, float lo, float hi, float fallback) { return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback; }
float gainOf(float db) { return std::pow(10.0f, db / 20); }

uint32_t sizeFor(float frames) {
    uint32_t n = 256;
    while (float(n) < frames) n *= 2;
    return n;
}

// The pole of (1 - p) / (1 - p / z) that lets `ratio` of a tone through; the cosine is that of its angle.
float poleFor(float ratio, float cosine) {
    const double r2 = double(ratio) * double(ratio), a = 1 - r2, b = 1 - r2 * double(cosine);
    if (a < 1e-6) return 0;
    return float(std::clamp((b - std::sqrt(std::max(b * b - a * a, 0.0))) / a, 0.0, 0.9995));
}

}  // namespace

Echo::Echo(uint32_t sampleRate) : rate_(float(std::clamp(sampleRate, 8000u, 192000u))) {
    const uint32_t front = sizeFor(kLongestFront * rate_ + 2 * kChunk), line = sizeFor(kLineSeconds[kLines - 1] * rate_ + 2 * kChunk),
                   diffuser = sizeFor(kDiffuserSeconds[1] * rate_ + 2 * kChunk);
    front_.resize(front), lines_.resize(size_t(line) * kLines), diffusers_.resize(size_t(diffuser) * 2);
    frontMask_ = front - 1, lineMask_ = line - 1, diffuserMask_ = diffuser - 1;
    longest_ = int(front + line + 2 * diffuser);
    const float chunk = float(kChunk) / rate_;
    slow_ = 1 - std::exp(-chunk / 0.2f), fast_ = 1 - std::exp(-chunk / 0.03f), turnStep_ = chunk / 0.08f;
    set({});
    work();
    taps_ = next_ = wanted_, now_ = target_;
}

void Echo::set(const EchoParams& p) {
    goal_.audible.store(!p.silent(), std::memory_order_relaxed);
    if (p.silent() && goal_.version.load(std::memory_order_relaxed)) return;  // what is in the air dies away as it would have done
    const EchoParams usual;
    const float room = finite(p.roomDb, -100, 6, -100);
    const float values[] = {finite(room + finite(p.reflectionsDb, -100, 20, -100), -100, 3, -100),
                            finite(room + finite(p.reverbDb, -100, 20, -100), -100, 3, -100),
                            finite(p.roomHighDb, -60, 0, 0),
                            finite(p.decay, 0.05f, 12, usual.decay),
                            finite(p.highRatio, 0.05f, 1, usual.highRatio),
                            finite(p.reflectionsDelay, 0, 0.3f, usual.reflectionsDelay),
                            finite(p.reverbDelay, 0, 0.3f, usual.reverbDelay),
                            finite(p.diffusion, 0, 1, 1),
                            finite(p.density, 0, 1, 1),
                            finite(p.highHz, 1000, 20000, usual.highHz)};
    static_assert(sizeof values == sizeof(float) * kValues);
    for (size_t i = 0; i < kValues; ++i) goal_.value[i].store(values[i], std::memory_order_relaxed);
    goal_.version.fetch_add(1, std::memory_order_release);
}

void Echo::setLevel(float level) { goal_.level.store(finite(level, 0, 1, 0), std::memory_order_relaxed); }

int Echo::frames(float seconds, int least, int most) const { return std::clamp(int(seconds * rate_), least, most); }

void Echo::work() {
    float v[kValues];
    for (size_t i = 0; i < kValues; ++i) v[i] = goal_.value[i].load(std::memory_order_relaxed);
    const float early = v[0], late = v[1], high = v[2], decay = v[3], ratio = v[4], first = v[5], second = v[6], diffusion = v[7], density = v[8],
                hz = std::min(v[9], 0.45f * rate_);
    const float cosine = std::cos(6.2831853f * hz / rate_);

    const float size = std::clamp(decay / 0.6f, 0.2f, 1.0f) * (0.5f + 0.5f * density);
    float middle = 0;
    for (int i = 0; i < kLines; ++i) {
        // A chunk is read before it is written, so none may be shorter.
        const int n = wanted_.line[i] = frames(kLineSeconds[i] * size, kChunk + 1 + 2 * i, int(lineMask_) + 1 - kChunk);
        const float seconds = float(n) / rate_;
        middle += seconds / kLines;
        target_.gain[i] = std::pow(10.0f, -3 * seconds / decay);
        target_.pole[i] = poleFor(std::pow(10.0f, -3 * seconds / decay * (1 / ratio - 1)), cosine);
    }
    const int most = int(frontMask_) + 1 - kChunk;
    for (int e = 0; e < 2; ++e)
        for (int i = 0; i < kEarly; ++i) wanted_.early[e][i] = frames(first + kEarlyAt[e][i] * std::clamp(second, 0.01f, 0.06f), 0, most);
    // The first of it comes out of the shortest line.
    wanted_.late = std::max(0, frames(first + second, 0, most) - wanted_.line[0]);

    // An impulse sent round and round has 1 / (1 - g * g) of its energy in the end; half of it is for each ear.
    const float g = std::pow(10.0f, -3 * middle / decay);
    target_.late = gainOf(late) * std::sqrt(0.5f * (1 - g * g) / kLines);
    target_.early = gainOf(early) * std::sqrt(0.5f);
    target_.inPole = poleFor(gainOf(high), cosine);
    target_.diffusion = 0.65f * diffusion;
}

void Echo::process(const float* in, float* left, float* right) {
    if (const uint32_t version = goal_.version.load(std::memory_order_acquire); version != worked_) worked_ = version, work();
    if (asleep_) {
        // Nobody hears how it gets there.
        taps_ = wanted_, now_ = target_, turn_ = -1;
        inState_ = 0;
        std::fill(std::begin(state_), std::end(state_), 0.0f);
        asleep_ = false, quiet_ = 0;
    }
    if (turn_ < 0 && std::memcmp(&taps_, &wanted_, sizeof taps_) != 0) next_ = wanted_, turn_ = 0;
    const float turnFrom = turn_, turnBy = turnStep_ / kChunk;

    const float earlyFrom = now_.early, lateFrom = now_.late, levelFrom = levelNow_;
    const auto approach = [this](float& now, float target) { now += (target - now) * slow_; };
    approach(now_.early, target_.early), approach(now_.late, target_.late);
    approach(now_.inPole, target_.inPole), approach(now_.diffusion, target_.diffusion);
    for (int i = 0; i < kLines; ++i) approach(now_.gain[i], target_.gain[i]), approach(now_.pole[i], target_.pole[i]);
    const float level = goal_.level.load(std::memory_order_relaxed);
    levelNow_ = std::fabs(level - levelNow_) < 1e-4f ? level : levelNow_ + (level - levelNow_) * fast_;
    constexpr float kStep = 1.0f / kChunk;

    // Reads a chunk of a line; `a` frames back, and while the taps are changing also `b`.
    const auto read = [&](const float* line, uint32_t mask, int a, int b, float* out) {
        const uint32_t from = at_ - uint32_t(a);
        for (uint32_t k = 0; k < kChunk; ++k) out[k] = line[(from + k) & mask];
        if (turnFrom < 0) return;
        const uint32_t to = at_ - uint32_t(b);
        for (uint32_t k = 0; k < kChunk; ++k) out[k] += (line[(to + k) & mask] - out[k]) * std::min(1.0f, turnFrom + float(k + 1) * turnBy);
    };

    float peak = 0, loudest = 0;
    float state = inState_;
    const float p = now_.inPole;
    for (uint32_t k = 0; k < kChunk; ++k) {
        peak = std::max(peak, std::fabs(in[k]));
        state = (1 - p) * in[k] + p * state;
        front_[(at_ + k) & frontMask_] = state;
    }
    inState_ = std::fabs(state) < 1e-12f ? 0 : state;

    float wet[2][kChunk] = {}, tap[kChunk];
    for (int e = 0; e < 2; ++e)
        for (int i = 0; i < kEarly; ++i) {
            read(front_.data(), frontMask_, taps_.early[e][i], next_.early[e][i], tap);
            for (int k = 0; k < kChunk; ++k) wet[e][k] += tap[k] * kEarlyGain[e][i];
        }
    for (auto& ear : wet)
        for (int k = 0; k < kChunk; ++k) {
            ear[k] *= earlyFrom + (now_.early - earlyFrom) * kStep * float(k + 1);
            loudest = std::max(loudest, std::fabs(ear[k]));
        }

    read(front_.data(), frontMask_, taps_.late, next_.late, tap);
    for (int k = 0; k < kChunk; ++k) tap[k] *= lateFrom + (now_.late - lateFrom) * kStep * float(k + 1);
    for (int d = 0; d < 2; ++d) {
        float* line = diffusers_.data() + size_t(d) * (diffuserMask_ + 1);
        const uint32_t from = at_ - uint32_t(frames(kDiffuserSeconds[d], kChunk + 1, int(diffuserMask_) + 1 - kChunk));
        for (uint32_t k = 0; k < kChunk; ++k) {
            const float old = line[(from + k) & diffuserMask_], fresh = tap[k] - now_.diffusion * old;
            line[(at_ + k) & diffuserMask_] = fresh;
            tap[k] = old + now_.diffusion * fresh;
        }
    }

    // The lines side by side, so that the compiler can do several at once.
    float x[kLines][kChunk], y[kChunk][kLines];
    for (int i = 0; i < kLines; ++i) read(lines_.data() + size_t(i) * (lineMask_ + 1), lineMask_, taps_.line[i], next_.line[i], x[i]);
    for (int k = 0; k < kChunk; ++k)
        for (int i = 0; i < kLines; ++i) y[k][i] = x[i][k];
    static constexpr float kEar[2][kLines] = {{1, -1, 1, -1, 1, -1, 1, -1}, {1, 1, -1, -1, 1, 1, -1, -1}};
    float gain[kLines], pole[kLines], held[kLines];
    for (int i = 0; i < kLines; ++i) pole[i] = now_.pole[i], gain[i] = now_.gain[i] * (1 - pole[i]), held[i] = state_[i];
    for (int k = 0; k < kChunk; ++k) {
        float l = 0, r = 0, sum = 0;
        for (int i = 0; i < kLines; ++i) l += y[k][i] * kEar[0][i], r += y[k][i] * kEar[1][i];
        for (int i = 0; i < kLines; ++i) held[i] = gain[i] * y[k][i] + pole[i] * held[i];
        for (int i = 0; i < kLines; ++i) sum += held[i];
        // Every line gives to all: a mirror, which neither adds energy nor takes any.
        const float back = tap[k] - sum * (2.0f / kLines);
        for (int i = 0; i < kLines; ++i) y[k][i] = held[i] + back;
        wet[0][k] += l, wet[1][k] += r;
        loudest = std::max(loudest, std::max(std::fabs(l), std::fabs(r)));
    }
    for (int i = 0; i < kLines; ++i) {
        state_[i] = std::fabs(held[i]) < 1e-12f ? 0 : held[i];
        float* line = lines_.data() + size_t(i) * (lineMask_ + 1);
        for (uint32_t k = 0; k < kChunk; ++k) line[(at_ + k) & lineMask_] = y[k][i];
    }

    for (int k = 0; k < kChunk; ++k) {
        const float loud = levelFrom + (levelNow_ - levelFrom) * kStep * float(k + 1);
        left[k] += wet[0][k] * loud, right[k] += wet[1][k] * loud;
    }

    at_ += kChunk;
    if (turnFrom >= 0 && (turn_ += turnStep_) >= 1) taps_ = next_, turn_ = -1;
    // Sleeps well before the numbers get so small that they become slow.
    quiet_ = peak < kNothing && loudest < kInaudible ? quiet_ + kChunk : 0;
    asleep_ = quiet_ > longest_;
}

}  // namespace rage
