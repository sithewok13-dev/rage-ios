// All sounds here are made up from sine waves; no game data is involved.
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <string>
#include <thread>
#include <vector>

#include "engine/audio/sound_emitters.h"
#include "engine/core/memory.h"
#include "tests/check.h"
#include "tests/formats_data.h"

using namespace rage;

// Counts allocations of the current thread, to show that render() does none.
// Not inlined, because GCC would then warn about free() on memory from new.
static thread_local long allocations = 0;
__attribute__((noinline)) void* operator new(std::size_t n) {
    ++allocations;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
__attribute__((noinline)) void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
    ++allocations;
    return std::malloc(n ? n : 1);
}
__attribute__((noinline)) void operator delete(void* p) noexcept {
    ++allocations;
    std::free(p);
}
__attribute__((noinline)) void operator delete(void* p, std::size_t) noexcept {
    ++allocations;
    std::free(p);
}

namespace {

constexpr int kCoefficients[7][2] = {{256, 0}, {512, -256}, {0, 0}, {192, 64}, {240, 0}, {460, -208}, {392, -232}};
constexpr int kAdapt[16] = {230, 230, 230, 230, 307, 409, 512, 614, 768, 614, 512, 409, 307, 230, 230, 230};

// Packs one channel of a block with predictor 1: 7 header bytes apart, nibbles in out.
void packBlock(const std::vector<int16_t>& pcm, size_t at, uint32_t stride, int& delta, uint8_t* nibbles, int16_t head[3]) {
    const auto x = [&](size_t i) { return at + i * stride < pcm.size() ? int(pcm[at + i * stride]) : 0; };
    int s2 = x(0), s1 = x(1);
    head[0] = int16_t(delta), head[1] = int16_t(s1), head[2] = int16_t(s2);
    for (size_t i = 2; i < 128; ++i) {
        const int guess = (s1 * 512 - s2 * 256) / 256;
        const int n = std::max(-8, std::min(7, int(std::lround(double(x(i) - guess) / delta))));
        const int value = std::max(-32768, std::min(32767, guess + n * delta));
        nibbles[i - 2] = uint8_t(n & 15);
        delta = std::min(std::max(16, kAdapt[n & 15] * delta / 256), 32767);
        s2 = s1, s1 = value;
    }
}

std::vector<uint8_t> pack(const std::vector<int16_t>& pcm, uint32_t channels) {
    std::vector<uint8_t> out;
    int delta[2] = {16, 16};
    for (size_t at = 0; at < pcm.size(); at += 128 * channels) {
        uint8_t nibbles[2][126];
        int16_t head[2][3];
        for (uint32_t c = 0; c < channels; ++c) packBlock(pcm, at + c, channels, delta[c], nibbles[c], head[c]);
        for (uint32_t c = 0; c < channels; ++c) out.push_back(1);
        for (int h = 0; h < 3; ++h)
            for (uint32_t c = 0; c < channels; ++c)
                out.push_back(uint8_t(head[c][h])), out.push_back(uint8_t(uint16_t(head[c][h]) >> 8));
        if (channels == 1)
            for (int i = 0; i < 126; i += 2) out.push_back(uint8_t(nibbles[0][i] << 4 | nibbles[0][i + 1]));
        else
            for (int i = 0; i < 126; ++i) out.push_back(uint8_t(nibbles[0][i] << 4 | nibbles[1][i]));
    }
    return out;
}

// cycles whole periods over the length, so that the clip loops without a step.
AudioClip sine(uint32_t blocks, double cycles, double level, uint32_t rate = 48000, uint32_t channels = 1) {
    AudioClip clip;
    clip.channels = channels;
    clip.sampleRate = rate;
    clip.frames = clip.loopEnd = blocks * 128;
    std::vector<int16_t> pcm;
    for (uint32_t i = 0; i < clip.frames; ++i)
        for (uint32_t c = 0; c < channels; ++c)
            pcm.push_back(int16_t(std::lround(32767 * level * std::sin(2 * M_PI * cycles * i / clip.frames))));
    clip.data = pack(pcm, channels);
    return clip;
}

std::shared_ptr<const AudioClip> shared(AudioClip clip) { return std::make_shared<const AudioClip>(std::move(clip)); }

VoiceParams ears(float left, float right, float speed = 1) {
    VoiceParams p;
    p.gain[0][0] = left, p.gain[0][1] = right;
    p.speed = speed;
    return p;
}

struct Stereo {
    std::vector<float> l, r;
    explicit Stereo(size_t n) : l(n), r(n) {}
};
Stereo render(Mixer& m, int frames) {
    Stereo s{size_t(frames)};
    m.render(s.l.data(), s.r.data(), frames);
    return s;
}

// Amplitude of one frequency, by projection with a Hann window.
double tone(const std::vector<float>& x, double hz, double rate, size_t from = 0) {
    double re = 0, im = 0, sum = 0;
    const size_t n = x.size() - from;
    for (size_t i = 0; i < n; ++i) {
        const double w = 0.5 - 0.5 * std::cos(2 * M_PI * double(i) / double(n)), a = 2 * M_PI * hz * double(i) / rate;
        re += w * double(x[from + i]) * std::cos(a), im += w * double(x[from + i]) * std::sin(a), sum += w;
    }
    return 2 * std::hypot(re, im) / sum;
}
double rms(const std::vector<float>& x, size_t from = 0, size_t to = SIZE_MAX) {
    double s = 0;
    to = std::min(to, x.size());
    for (size_t i = from; i < to; ++i) s += double(x[i]) * double(x[i]);
    return std::sqrt(s / double(to - from));
}
double peak(const std::vector<float>& x) {
    double p = 0;
    for (float v : x) p = std::max(p, std::fabs(double(v)));
    return p;
}

fake::Bytes soundHeader(uint32_t channels, uint32_t rate, uint32_t frames, uint32_t loopStart, uint32_t dataSize,
                        const std::vector<std::string>& languages = {}) {
    fake::Bytes b;
    const uint32_t count = std::max<uint32_t>(1, uint32_t(languages.size()));
    b.raw("mzrt").be32(count).u8(!languages.empty());
    for (uint32_t i = 0; i < count; ++i) {
        std::string name = languages.empty() ? "" : languages[i];
        name.resize(14, '\0');
        b.raw(name).raw("zz").be32(dataSize + i).be32(9 + 24 * count + 99 * i);
    }
    for (uint32_t i = 0; i < count; ++i) {
        b.be32(1).u8(0).be32(0).be32(frames).be32(0).be32(0).be32(frames).be32(loopStart).be32(frames - 1).zeros(16);
        b.le16(2).le16(channels).le32(rate).le32(rate).le16(70 * channels).le16(4).le16(32).le16(128).le16(7);
        for (auto& c : kCoefficients) b.le16(uint32_t(c[0])).le16(uint32_t(c[1]));
    }
    return b;
}

struct FakeSource : SoundSource {
    std::map<std::string, std::string> decls;  // "type name"
    std::map<std::string, AudioClip> clips;
    std::map<std::string, std::string> tracks;  // what they name
    mutable std::atomic<int> reads{0};

    bool readDecl(std::string_view type, std::string_view name, std::string& text) const override {
        const auto it = decls.find(std::string(type) + " " + std::string(name));
        if (it == decls.end()) return false;
        text = it->second;
        return true;
    }
    bool hasSample(std::string_view name) const override { return clips.count(std::string(name)) != 0; }
    std::string sampleOfTrack(std::string_view track) const override {
        const auto it = tracks.find(std::string(track));
        return it == tracks.end() ? SoundSource::sampleOfTrack(track) : it->second;
    }
    double seconds(std::string_view name) const override {
        const auto it = clips.find(std::string(name));
        return it == clips.end() ? 0 : it->second.seconds();
    }
    bool readSample(std::string_view name, AudioClip& clip, std::string& error) const override {
        ++reads;
        const auto it = clips.find(std::string(name));
        if (it == clips.end()) return error = "none", false;
        if (name == "huge") throw std::bad_alloc();
        clip = it->second;
        return true;
    }
};

struct World {
    FakeSource* source = new FakeSource;
    SoundLibrary library{std::unique_ptr<SoundSource>(source), {false, 1u << 30}};
    Mixer mixer{48000};
    SoundSystem sounds;
    explicit World(SoundSystem::Limits limits = {}) : sounds(library, mixer, limits) {
        source->clips["tone.wav"] = sine(75, 80, 0.5);        // 0.2 s
        source->clips["long.wav"] = sine(1500, 1600, 0.5);    // 4 s
        source->decls["sound loop"] =
            "{ edit = { parms = { minDistance = 100; maxDistance = 1000; soundShaderFlags = \"SSF_LOOPING\"; }"
            " soundFiles = { num = 1; item[0] = \"tone.wav\"; } } }";
        source->decls["sound shot"] =
            "{ edit = { parms = { minDistance = 100; maxDistance = 1000; soundChannel = \"SND_A\"; }"
            " soundFiles = { num = 1; item[0] = \"long.wav\"; } } }";
    }
    // Updates and renders in steps of 1/100 s.
    Stereo run(double seconds) {
        Stereo all(0);
        for (int i = 0; i < int(seconds * 100 + 0.5); ++i) {
            sounds.update(0.01f);
            Stereo s = render(mixer, 480);
            all.l.insert(all.l.end(), s.l.begin(), s.l.end());
            all.r.insert(all.r.end(), s.r.begin(), s.r.end());
        }
        return all;
    }
};

}  // namespace

TEST(adpcm_block_by_hand) {
    // Predictor 0 (previous sample only), delta 16, s1 = 100, s2 = 50; nibbles 1, 15, 7, 8.
    uint8_t block[70] = {0, 16, 0, 100, 0, 50, 0, 0x1f, 0x78};
    int16_t out[128];
    decodeAdpcmBlock(block, 1, out);
    CHECK(out[0] == 50 && out[1] == 100);
    CHECK(out[2] == 116);             // 100 + 1 * 16
    CHECK(out[3] == 100);             // 116 - 16, delta still 16 (the least)
    CHECK(out[4] == 212);             // 100 + 7 * 16, delta becomes 614 * 16 / 256 = 38
    CHECK(out[5] == 212 - 8 * 38);    // delta becomes 114
    CHECK(out[6] == out[5]);
    // Rounding is towards zero: 460/256 of -1 is -1, not -2.
    uint8_t negative[70] = {5, 16, 0, 0xff, 0xff, 0, 0};
    decodeAdpcmBlock(negative, 1, out);
    CHECK(out[1] == -1 && out[2] == -1);
}

TEST(adpcm_round_trip) {
    for (uint32_t channels : {1u, 2u}) {
        const AudioClip clip = sine(20, 40, 0.7, 48000, channels);
        CHECK(clip.blockCount() == 20);
        double error = 0;
        int16_t out[256];
        for (uint32_t b = 0; b < 20; ++b) {
            clip.decodeBlock(b, out);
            for (uint32_t i = 0; i < 128 * channels; ++i) {
                const double want = 32767 * 0.7 * std::sin(2 * M_PI * 40 * (b * 128 + i / channels) / clip.frames);
                error = std::max(error, std::fabs(out[i] - want));
            }
        }
        CHECK(error < 900);  // the step takes a moment to grow at the start
        clip.decodeBlock(20, out);
        CHECK(out[0] == 0 && out[127] == 0);
    }
}

TEST(adpcm_any_input) {
    SoundRandom random(7);
    uint8_t block[140];
    int16_t out[256];
    for (int i = 0; i < 20000; ++i) {
        for (uint8_t& b : block) b = i % 3 ? uint8_t(random.next()) : uint8_t(i % 2 ? 0x88 : 0x77);
        decodeAdpcmBlock(block, 1 + i % 2, out);
    }
    CHECK(true);
}

TEST(idmsa_header) {
    AudioClip clip;
    uint32_t size = 0;
    std::string error;
    const auto b = soundHeader(2, 44082, 1280, 256, 1400).b;
    CHECK(parseIdmsa(b.data(), b.size(), "english", clip, size, error));
    CHECK(clip.channels == 2 && clip.sampleRate == 44082 && clip.frames == 1280 && size == 1400);
    CHECK(clip.loopStart == 256 && clip.loopEnd == 1280 && clip.hasIntro());
    CHECK(!attachAudioData(clip, size, std::vector<uint8_t>(1399), error));
    CHECK(attachAudioData(clip, size, std::vector<uint8_t>(1400), error) && clip.blockCount() == 10);

    const auto l = soundHeader(1, 22050, 128, 0, 70, {"english", "french"}).b;
    CHECK(parseIdmsa(l.data(), l.size(), "french", clip, size, error) && size == 71);
    CHECK(parseIdmsa(l.data(), l.size(), "english", clip, size, error) && size == 70);
    CHECK(!parseIdmsa(l.data(), l.size(), "polish", clip, size, error));
    for (size_t n = 0; n < b.size(); ++n) {
        const std::vector<uint8_t> cut(b.begin(), b.begin() + std::ptrdiff_t(n));
        CHECK(!parseIdmsa(cut.data(), n, "", clip, size, error));
    }
    SoundRandom random(3);
    for (int i = 0; i < 20000; ++i) {
        auto d = b;
        d[random.below(uint32_t(d.size()))] = uint8_t(random.next());
        if (parseIdmsa(d.data(), d.size(), "", clip, size, error))
            CHECK(clip.loopStart < clip.loopEnd && clip.loopEnd <= clip.frames && clip.frames <= size / 70 * 128);
    }
}

TEST(sound_decl_values) {
    Decl d;
    std::string error;
    CHECK(d.parse("{ edit = { parms = { minDistance = 80; maxDistance = 2000; volume = { min = -6; }"
                  " pitch = { min = -2; max = 2; granularity = 0.5; } lowPassStrength = 0.5;"
                  " groups = \"SSG_SFX SSG_SFX_AMBIENT\"; soundChannel = \"SND_X\"; falloff = \"f\";"
                  " soundShaderFlags = \"SSF_LOOPING SSF_NO_OCCLUSION SSF_UNHEARD_OF\"; }"
                  " soundFiles = { num = 2; item[0] = \"a.wav\"; item[1] = \"b.wav\"; }"
                  " preSound = \"click\"; postSound = \"_emptyname\"; } }",
                  error));
    SoundDecl s;
    CHECK(s.parse(d.body()));
    CHECK(s.samples.size() == 2 && s.samples[1] == "b.wav");
    CHECK(s.before == "click" && s.after.empty());
    CHECK(s.parms.flags == (SoundParms::Looping | SoundParms::NoOcclusion));
    CHECK(s.parms.group == SoundGroup::Ambient && s.parms.channel == "SND_X" && s.parms.falloffName == "f");
    CHECK(s.parms.minDistance == 80 && s.parms.maxDistance == 2000);
    SoundRandom random(5);
    int seen[9] = {};
    for (int i = 0; i < 900; ++i) {
        const float p = s.parms.pitch.pick(random), v = s.parms.volume.pick(random);
        CHECK(p >= -2 && p <= 2 && p * 2 == std::round(p * 2));
        ++seen[int(p * 2 + 4)];
        CHECK(v >= -6 && v <= 0);
    }
    for (int n : seen) CHECK(n > 50);
    CHECK((SoundRange{2, -2, 0}.pick(random)) <= 2);
    CHECK_NEAR(decibelsToGain(-6), 0.5012, 1e-3);
    CHECK_NEAR(semitonesToRatio(12), 2, 1e-6);

    SoundParms p = s.parms;  // an emitter changes single values
    Decl o;
    CHECK(o.parse("{ maxDistance = 500; }", error));
    p.apply(o.body());
    CHECK(p.maxDistance == 500 && p.minDistance == 80 && p.has(SoundParms::Looping));
}

TEST(picker_does_not_repeat) {
    SoundRandom random(9);
    SoundPicker picker, inOrder;
    size_t last = 99;
    int seen[4] = {};
    for (int i = 0; i < 4000; ++i) {
        const size_t n = picker.pick(4, false, random);
        CHECK(n < 4 && n != last);
        last = n;
        ++seen[n];
        CHECK(inOrder.pick(3, true, random) == size_t(i % 3));
    }
    for (int n : seen) CHECK(n > 850 && n < 1150);
    CHECK(picker.pick(1, false, random) == 0);
}

TEST(falloff_curve) {
    Decl d;
    std::string error;
    CHECK(d.parse("{ spline clamp min 0 max 1 left 0 right 1 {0:1, 0.25:0.9, 0.5:0.4, 1:0} }", error));
    SoundFalloff f;
    CHECK(f.parse(d.body()));
    CHECK_NEAR(f.at(0), 1, 0);
    CHECK_NEAR(f.at(0.25f), 0.9, 1e-6);
    CHECK_NEAR(f.at(0.5f), 0.4, 1e-6);
    CHECK_NEAR(f.at(1), 0, 0);
    float last = 1;
    for (int i = 0; i <= 200; ++i) {
        const float y = f.at(float(i) / 200);
        CHECK(y <= last + 1e-6f && y >= 0);
        last = y;
    }
    CHECK(SoundFalloff().at(0.5f) == 0.25f);
}

TEST(mixer_resamples_cleanly) {
    // 1 kHz recorded at 22050 Hz, played at 48000 Hz: the tone stays, and its mirror image is gone.
    AudioClip c = sine(400, 2322, 0.5, 22050);
    const double hz = 2322.0 * 22050 / (400 * 128);
    Mixer m(48000);
    m.start(shared(c), ears(1, 0.5f), true);
    const Stereo s = render(m, 48000);
    CHECK_NEAR(tone(s.l, hz, 48000, 1000), 0.5, 0.005);
    CHECK_NEAR(tone(s.r, hz, 48000, 1000), 0.25, 0.003);
    CHECK(tone(s.l, 22050 - hz, 48000, 1000) < 0.5 * 0.002);
    // An 8 kHz tone two octaves up would be at 32 kHz: it must vanish, not fold back to 16 kHz.
    Mixer high(48000);
    high.start(shared(sine(300, 6400, 0.5)), ears(1, 1, 4), true);
    // (Measured at that frequency: the packed data also has some noise of its own.)
    CHECK(tone(render(high, 24000).l, 16000, 48000, 1000) < 0.5 * 0.012);
}

TEST(mixer_loops_without_a_seam) {
    // First a start-up part of silence, then a loop of whole periods.
    AudioClip c = sine(30, 40, 0.5);
    const AudioClip quiet = sine(10, 1, 0);
    c.data.insert(c.data.begin(), quiet.data.begin(), quiet.data.end());
    c.frames += 1280, c.loopEnd = c.frames, c.loopStart = 1280;
    Mixer m(48000);
    const int voice = m.start(shared(c), ears(1, 1), true);
    const Stereo s = render(m, 48000);
    CHECK(rms(s.l, 0, 1280) < 0.001);
    const double hz = 40.0 * 48000 / 3840;
    CHECK_NEAR(tone(s.l, hz, 48000, 3000), 0.5, 0.01);
    double worst = 0;
    for (size_t i = 3000; i < s.l.size(); ++i) worst = std::max(worst, std::fabs(double(s.l[i]) - double(s.l[i - 1])));
    CHECK(worst < 1.15 * 0.5 * 2 * M_PI * hz / 48000);  // never steeper than the sine itself
    CHECK(!m.finished(voice));
    CHECK(m.playFrame(voice) >= 1280 && m.playFrame(voice) < c.frames);
}

TEST(mixer_smooths_what_does_not_fit_together) {
    const auto steepest = [](const Stereo& s, size_t from) {
        double worst = 0;
        for (size_t i = from; i < s.l.size(); ++i) worst = std::max(worst, std::fabs(double(s.l[i]) - double(s.l[i - 1])));
        return worst;
    };
    // Ends at the top of a wave: a step of half of what there is, round the loop and at the end.
    const auto clip = shared(sine(30, 10.25, 0.5));
    const double sines = 0.5 * 2 * M_PI * 10.25 / 3840;
    for (const bool loop : {true, false}) {
        Mixer m(48000);
        m.start(clip, ears(1, 1), loop);
        const Stereo s = render(m, 12000);
        CHECK(steepest(s, 100) < 3 * sines);
        CHECK(peak(s.l) < 0.65);
    }
}

TEST(mixer_begins_in_the_middle_of_a_wave_without_a_click) {
    const auto step = [](const std::vector<int16_t>& pcm) {
        AudioClip clip;
        clip.channels = 1, clip.sampleRate = 48000, clip.frames = clip.loopEnd = uint32_t(pcm.size());
        clip.data = pack(pcm, 1);
        Mixer m(48000);
        m.start(shared(std::move(clip)), ears(1, 1), false);
        const Stereo s = render(m, 1000);
        double worst = 0;
        for (size_t i = 1; i < s.l.size(); ++i) worst = std::max(worst, std::fabs(double(s.l[i]) - double(s.l[i - 1])));
        return worst;
    };
    std::vector<int16_t> middle(1280), hit(1280);
    for (size_t i = 0; i < middle.size(); ++i) {
        const double t = double(i);
        middle[i] = int16_t(14000 * std::cos(t * 0.02));
        hit[i] = int16_t(26000 * std::exp(-t / 200) * std::cos(t * 0.9));
    }
    CHECK(step(middle) < 0.04);
    CHECK(step(hit) > 0.5);  // that one is meant
}

TEST(mixer_ends_and_stops) {
    Mixer m(48000);
    const auto clip = shared(sine(10, 10, 0.5));
    const int voice = m.start(clip, ears(1, 1), false);
    CHECK(clip.use_count() == 2);
    const Stereo s = render(m, 4000);
    CHECK(m.finished(voice) && m.voicesInUse() == 0);
    CHECK(rms(s.l, 100, 1300) > 0.3 && rms(s.l, 1500) < 1e-4);
    m.release(voice);
    CHECK(clip.use_count() == 1);

    const int loop = m.start(clip, ears(1, 1), true);
    render(m, 4800);
    m.discard(loop, 0.05f);
    const Stereo f = render(m, 4800);
    CHECK(rms(f.l, 0, 500) > 0.2 && rms(f.l, 2600) < 1e-6);
    CHECK(clip.use_count() == 2);
    m.collect();
    CHECK(clip.use_count() == 1);
    CHECK(m.start(nullptr, ears(1, 1), false) == -1);
    for (int i = 0; i < Mixer::kVoices; ++i) CHECK(m.start(clip, ears(0, 0), true) >= 0);
    CHECK(m.start(clip, ears(0, 0), true) == -1);
}

TEST(mixer_pause_keeps_the_place) {
    Mixer m(48000);
    const int v = m.start(shared(sine(100, 100, 0.5)), ears(1, 1), false);
    render(m, 4800);
    m.setPaused(v, true);
    render(m, 9600);
    const uint32_t at = m.playFrame(v);
    CHECK(rms(render(m, 9600).l) == 0 && m.playFrame(v) == at && at < 7000);
    m.setPaused(v, false);
    CHECK(rms(render(m, 4800).l) > 0.2);
}

TEST(mixer_limiter) {
    Mixer m(48000);
    const auto clip = shared(sine(60, 160, 0.9));
    for (int i = 0; i < 40; ++i) m.start(clip, ears(1, 1), true, uint32_t(i * 48));  // all in step
    const Stereo s = render(m, 48000);
    CHECK(peak(s.l) <= 0.9701 && peak(s.r) <= 0.9701);
    CHECK(rms(s.l, 4800) > 0.4);
    CHECK(m.limiterGain() < 0.1);
    VoiceParams wild;
    wild.gain[0][0] = NAN, wild.gain[0][1] = INFINITY, wild.speed = NAN, wild.lowPassHz = -INFINITY;
    m.setParams(0, wild);
    for (float x : render(m, 4800).r) CHECK(std::isfinite(x));
}

TEST(mixer_block_size_does_not_matter) {
    Mixer a(44100), b(44100);
    const auto clip = shared(sine(50, 333, 0.5, 22050, 2));
    VoiceParams p = ears(1, 0.2f, 1.3f);
    p.gain[1][1] = 0.7f;
    p.lowPassHz = 3000;
    a.start(clip, p, true, 55), b.start(clip, p, true, 55);
    const Stereo whole = render(a, 10000);
    std::vector<float> parts;
    SoundRandom random(4);
    while (parts.size() < 10000) {
        std::vector<float> x(2 * (1 + random.below(700)));
        b.renderInterleaved(x.data(), int(x.size() / 2));
        for (size_t i = 0; i < x.size(); i += 2) parts.push_back(x[i]);
    }
    parts.resize(10000);
    CHECK(parts == whole.l);
}

TEST(mixer_low_pass) {
    Mixer m(48000);
    VoiceParams p = ears(1, 1);
    p.lowPassHz = 1000;
    m.start(shared(sine(100, 200, 0.5)), p, true);    // 750 Hz
    m.start(shared(sine(100, 2133, 0.5)), p, true);   // 8 kHz
    const Stereo s = render(m, 48000);
    CHECK(tone(s.l, 750, 48000, 2000) > 0.25);
    CHECK(tone(s.l, 2133.0 * 48000 / 12800, 48000, 2000) < 0.015);
}

TEST(mixer_low_pass_does_not_jump) {
    Mixer m(48000);
    const auto clip = shared(sine(150, 88, 0.5));  // 220 Hz
    VoiceParams muffled = ears(1, 1), open = muffled;
    muffled.lowPassHz = 300;
    const int voice = m.start(clip, muffled, true);
    double worst = 0;
    for (int i = 0; i < 8; ++i) {
        const Stereo s = render(m, 2000 + 37 * i);
        for (size_t n = i ? 1 : 200; n < s.l.size(); ++n) worst = std::max(worst, std::fabs(double(s.l[n]) - double(s.l[n - 1])));
        m.setParams(voice, i % 2 ? muffled : open);
    }
    CHECK(worst < 0.05);  // 0.014 is the steepest of the wave itself
}

TEST(mixer_does_not_allocate_and_survives_two_threads) {
    Mixer m(48000);
    std::atomic<bool> quit{false};
    std::atomic<long> allocated{0}, rendered{0};
    std::atomic<bool> bad{false};
    std::thread audio([&] {
        float l[512], r[512];
        const long before = allocations;
        while (!quit) {
            m.render(l, r, 512);
            for (int i = 0; i < 512; ++i)
                if (!(std::fabs(l[i]) <= 0.98f)) bad = true;
            ++rendered;
        }
        allocated = allocations - before;
    });
    SoundRandom random(11);
    std::vector<int> voices;
    // Counts work, not time, so that slow machines pass too; the time limit is for a hang.
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    int started = 0;
    while ((rendered < 40 || started < 500) && std::chrono::steady_clock::now() < end) {
        // A new clip every time, so that a clip freed too early would be noticed.
        const int v = m.start(shared(sine(1 + random.below(5), 3, 0.4, 44082)), ears(random.unit(), random.unit()),
                              random.below(2) == 0, random.below(100));
        if (v >= 0) voices.push_back(v), ++started;
        for (int k = 0; k < 4 && !voices.empty(); ++k) {
            const size_t i = random.below(uint32_t(voices.size()));
            if (random.below(3) == 0) {
                m.discard(voices[i], random.unit() * 0.02f);
                voices.erase(voices.begin() + std::ptrdiff_t(i));
            } else if (m.finished(voices[i])) {
                m.release(voices[i]);
                voices.erase(voices.begin() + std::ptrdiff_t(i));
            } else {
                m.setParams(voices[i], ears(random.unit(), random.unit(), random.unit() * 8));
                m.setPaused(voices[i], random.below(8) == 0);
            }
        }
    }
    quit = true;
    audio.join();
    CHECK(allocated == 0);
    CHECK(!bad && rendered >= 40 && started >= 500);
}

TEST(directions) {
    SoundListener l;
    l.position = {100, 100, 0};
    l.forward = forwardFromAngles(0, 0), l.right = rightFromYaw(0);
    const auto ratio = [&](Vec3 p) {
        const Spatial s = spatialize(l, p, 1, 100);
        CHECK_NEAR(s.gain[0][0] * s.gain[0][0] + s.gain[0][1] * s.gain[0][1], std::pow(1 - 0.12 * s.behind, 2), 1e-3);
        return s.gain[0][1] / s.gain[0][0];
    };
    CHECK_NEAR(ratio({600, 100, 0}), 1, 1e-4);       // ahead
    CHECK(ratio({100, -400, 0}) > 5);                // facing +x, the right hand is at -y
    CHECK(ratio({100, 600, 0}) < 0.2);
    CHECK_NEAR(ratio({100, 100, 0}), 1, 1e-4);       // at the ear
    CHECK_NEAR(ratio({100, 101, 0}), 1, 0.1);        // no jump when walking through it
    CHECK(spatialize(l, {-400, 100, 0}, 1, 100).behind > 0.99f);
    const Spatial near = spatialize(l, {100, 100, 0}, 2, 100), far = spatialize(l, {900, 100, 0}, 2, 100);
    CHECK(near.gain[0][0] > 0.95f && near.gain[1][1] > 0.95f);
    CHECK(std::fabs(far.gain[0][0] - far.gain[0][1]) < 0.3f);
}

TEST(distance_and_panning_in_the_mix) {
    World w;
    w.sounds.setListener({0, 0, 0}, 0, 0);
    const SoundHandle h = w.sounds.play("loop", at({0, -90, 0}));
    CHECK(h != 0);
    const Stereo close = w.run(0.5);
    CHECK(rms(close.r, 4800) > 5 * rms(close.l, 4800));
    w.sounds.setPosition(h, {550, 0, 0});  // halfway: a quarter
    w.run(0.3);
    const Stereo half = w.run(0.3);
    CHECK_NEAR(rms(half.l) / (0.5 / std::sqrt(2) * std::sqrt(0.5)), 0.25, 0.01);
    w.sounds.setPosition(h, {5000, 0, 0});
    w.run(0.3);
    CHECK(peak(w.run(0.2).l) == 0);
    CHECK(w.sounds.playing(h) && w.mixer.voicesInUse() == 0);
    w.sounds.setPosition(h, {90, 0, 0});
    w.run(0.3);
    CHECK(rms(w.run(0.2).l) > 0.2);
    w.sounds.stop(h);
    w.run(0.2);
    CHECK(!w.sounds.playing(h) && peak(w.run(0.1).l) == 0);
}

TEST(one_shots) {
    World w;
    CHECK(w.sounds.play("no such sound") == 0);
    CHECK(w.sounds.play("shot", at({3000, 0, 0})) == 0);  // out of range
    const SoundHandle h = w.sounds.play("tone.wav");      // a recording by its own name
    CHECK(h != 0);
    w.run(0.1);
    CHECK(w.sounds.playing(h));
    w.run(0.2);
    CHECK(!w.sounds.playing(h));
    PlayOptions o = at({50, 0, 0});
    o.owner = 5;
    const SoundHandle a = w.sounds.play("shot", o), b = w.sounds.play("shot", o);  // same owner and channel
    o.owner = 6;
    const SoundHandle c = w.sounds.play("shot", o);
    w.run(0.05);
    CHECK(!w.sounds.playing(a) && w.sounds.playing(b) && w.sounds.playing(c));
    w.sounds.setSuspended(true);
    CHECK(w.sounds.play("shot", o) == 0);
}

TEST(twice_in_one_moment_is_once) {
    World w;
    const SoundHandle a = w.sounds.play("shot", at({0, 0, 0}));
    CHECK(a && w.sounds.play("shot", at({10, 0, 0})) == a);
    CHECK(w.sounds.play("shot", at({200, 0, 0})) != a);
    PlayOptions other = at({0, 0, 0});
    other.owner = 5;
    CHECK(w.sounds.play("shot", other) != a);
    w.run(0.02);
    CHECK(w.sounds.play("shot", at({0, 0, 0})) != a && w.sounds.playing(a));
}

TEST(of_too_many_copies_the_faintest_makes_room) {
    SoundSystem::Limits limits;
    limits.sameSound = 2;
    World w(limits);
    const SoundHandle near = w.sounds.play("shot", at({0, 0, 0})), far = w.sounds.play("shot", at({900, 0, 0}));
    w.run(0.02);
    CHECK(near && far);
    const SoundHandle next = w.sounds.play("shot", at({50, 0, 0}));
    CHECK(next && w.sounds.playing(near));
    w.run(0.1);
    CHECK(!w.sounds.playing(far) && w.sounds.playing(near) && w.sounds.playing(next));
}

TEST(loops_of_an_owner) {
    World w;
    PlayOptions o = at({50, 0, 0});
    o.owner = 5;
    const SoundHandle a = w.sounds.play("loop", o), b = w.sounds.play("loop", o);  // no second copy
    const SoundHandle shot = w.sounds.play("shot", o);
    o.owner = 6;
    const SoundHandle other = w.sounds.play("loop", o);
    w.run(0.1);
    CHECK(!w.sounds.playing(a) && w.sounds.playing(b) && w.sounds.playing(other));
    w.sounds.stopLoops(5);
    w.run(0.1);
    CHECK(!w.sounds.playing(b) && w.sounds.playing(shot) && w.sounds.playing(other));
}

TEST(voice_limits) {
    SoundSystem::Limits limits;
    limits.voices = 8, limits.sameSound = 4;
    World w(limits);
    std::vector<SoundHandle> loops;
    for (int i = 0; i < 50; ++i) loops.push_back(w.sounds.play("loop", at({110.0f + 15 * float(i), 0, 0})));
    w.run(0.2);
    CHECK(w.sounds.stats().active == 50 && w.sounds.stats().mixed == 8 && w.mixer.voicesInUse() == 8);
    // Quiet loops are still there and take over when the loud ones go.
    for (int i = 0; i < 45; ++i) w.sounds.stop(loops[size_t(i)]);
    w.run(0.2);
    CHECK(w.sounds.stats().mixed == 5);
    w.sounds.stopAll();
    w.run(0.2);
    for (int i = 0; i < 20; ++i) w.sounds.play("shot", at({49 * float(i), 0, 0}));
    w.run(0.1);
    CHECK(w.sounds.stats().active == 4);
}

TEST(speech_is_never_lost) {
    SoundSystem::Limits limits;
    limits.voices = 4;
    World w(limits);
    w.source->clips["words.wav"] = sine(1500, 1600, 0.1);
    w.source->decls["sound words"] =
        "{ edit = { parms = { minDistance = 100; maxDistance = 1000; groups = \"SSG_VO\"; } soundFiles = { num = 1; item[0] = \"words.wav\"; } } }";
    CHECK_NEAR(meanLoudness(w.source->clips["words.wav"]), 20 * std::log10(0.1 * std::sqrt(0.5)), 0.5);
    for (int i = 0; i < 12; ++i) w.sounds.play("loop", at({90, float(i), 0}));
    w.run(0.3);
    const double before = rms(w.run(0.2).l);
    // Far away it is quiet, and still gets a voice; but nothing gives way to it.
    const SoundHandle far = w.sounds.play("words", at({900, 0, 0}));
    w.run(0.3);
    CHECK(w.mixer.voicesInUse() == 4);
    w.sounds.stop(far);
    w.run(0.2);
    const SoundHandle near = w.sounds.play("words", at({50, 0, 0}));
    w.run(0.5);
    const double during = rms(w.run(0.2).l);
    CHECK(during < before * 0.75);  // 6 dB less from each, and one of the four voices is taken
    w.sounds.stop(near);
    w.run(1.2);
    CHECK_NEAR(rms(w.run(0.2).l) / before, 1, 0.1);
}

// What says what is to be done is heard from further off, and more gives way to it than to chatter.
TEST(all_makes_more_way_for_a_task) {
    World w;
    w.source->clips["words.wav"] = sine(1500, 8000, 0.03);
    w.source->decls["sound words"] =
        "{ edit = { parms = { minDistance = 100; maxDistance = 1000; groups = \"SSG_VO\"; } soundFiles = { num = 1; item[0] = \"words.wav\"; } } }";
    const auto loop = [&] { return tone(w.run(0.2).l, 400, 48000); };
    w.sounds.play("loop", at({90, 0, 0}));
    w.run(0.3);
    const double before = loop();
    const auto beside = [&](float x, bool task) {
        PlayOptions o = at({x, 0, 0});
        o.task = task;
        const SoundHandle h = w.sounds.play("words", o);
        w.run(0.7);
        const double now = loop() / before;
        w.sounds.stop(h);
        w.run(2);
        CHECK_NEAR(loop() / before, 1, 0.05);
        return now;
    };
    CHECK_NEAR(beside(50, false), 0.355, 0.03);  // 9 dB
    CHECK_NEAR(beside(50, true), 0.178, 0.02);   // 15 dB
    CHECK_NEAR(beside(700, false), 1, 0.05);     // 19 dB quieter by the distance
    CHECK_NEAR(beside(700, true), 0.178, 0.02);
    CHECK_NEAR(beside(950, true), 1, 0.05);
}

// What enemies shout is no speech: all else is only a little quieter then, and it steps back itself while somebody speaks.
TEST(little_makes_way_for_shouts) {
    World w;
    for (const char* name : {"words", "high", "vo/ai/roar"}) {
        w.source->clips[std::string(name) + ".wav"] = sine(1500, name[0] == 'h' ? 8000 : 4000, 0.1);
        w.source->decls[std::string("sound ") + name] = std::string("{ edit = { parms = { minDistance = 100; maxDistance = 1000; groups = \"SSG_VO\"; } soundFiles = { num = 1; item[0] = \"") + name + ".wav\"; } } }";
    }
    const auto loop = [&] { return tone(w.run(0.2).l, 400, 48000); };  // the others are at 1000
    w.sounds.play("loop", at({90, 0, 0}));
    w.run(0.3);
    const double before = loop();
    const SoundHandle roar = w.sounds.play("vo/ai/roar", at({50, 0, 0}));
    w.run(0.5);
    CHECK_NEAR(loop() / before, 0.708, 0.04);  // 3 dB
    const double roars = tone(w.run(0.2).l, 1000, 48000);
    w.sounds.play("words", at({800, 0, 0}));  // too far away to matter
    w.run(0.3);
    CHECK_NEAR(loop() / before, 0.708, 0.04);
    w.sounds.stop(roar);
    w.sounds.stopAll(0.05f);
    w.run(0.3);
    // The roar beside speech of another pitch.
    w.sounds.play("loop", at({90, 0, 0}));
    w.sounds.play("vo/ai/roar", at({50, 0, 0}));
    w.sounds.play("high", at({50, 0, 0}));
    w.run(0.6);
    CHECK_NEAR(loop() / before, 0.355, 0.05);  // 9 dB
    CHECK_NEAR(tone(w.run(0.2).l, 1000, 48000) / roars, 0.708, 0.06);  // half of 9 dB, and it had stepped back by half of 3
    // Beside an order the roar steps back as far as all else.
    w.sounds.stopAll(0.05f);
    w.run(2);
    PlayOptions order = at({50, 0, 0});
    order.task = true;
    w.sounds.play("loop", at({90, 0, 0}));
    w.sounds.play("vo/ai/roar", at({50, 0, 0}));
    w.sounds.play("high", order);
    w.run(0.6);
    const double all = loop() / before;
    CHECK(all < 0.33);
    CHECK_NEAR(tone(w.run(0.2).l, 1000, 48000) / roars * 0.841 / all, 1, 0.12);  // `roars` had stepped back by 1.5 dB
}

TEST(silent_sounds_keep_time) {
    SoundSystem::Limits limits;
    limits.voices = 1;
    World w(limits);
    const SoundHandle quiet = w.sounds.play("shot", at({500, 0, 0}));
    const SoundHandle loud = w.sounds.play("shot", at({50, 0, 0}));
    w.run(2.0);
    CHECK(w.sounds.stats().mixed == 1);
    w.sounds.stop(loud);
    w.run(1.5);
    CHECK(w.sounds.playing(quiet));
    w.run(1.0);
    CHECK(!w.sounds.playing(quiet));  // 4 s in all, although it had no voice for 2 of them
}

TEST(pause_fade_groups_occlusion) {
    World w;
    const SoundHandle h = w.sounds.play("loop", at({90, 0, 0}));
    w.run(0.3);
    const double full = rms(w.run(0.2).l);
    w.sounds.setPaused(true);
    w.run(0.1);
    CHECK(peak(w.run(0.1).l) == 0 && w.sounds.playing(h));
    w.sounds.setPaused(false);
    w.run(0.2);
    w.sounds.fade(h, -20, 0.5f);
    w.run(0.8);
    CHECK_NEAR(rms(w.run(0.2).l) / full, 0.1, 0.005);
    w.sounds.fade(h, 0, 0);
    w.sounds.setGroupVolume(SoundGroup::Effects, 0.5f);
    w.run(0.2);
    CHECK_NEAR(rms(w.run(0.2).l) / full, 0.5, 0.01);
    int tests = 0;
    w.sounds.setOcclusionTest([&](Vec3, Vec3) { return ++tests, 1.0f; });
    w.run(1.0);
    CHECK(tests > 0 && rms(w.run(0.2).l) / full < 0.3);
    // Of the words of a loudspeaker less is lost, and of an order.
    w.source->clips["words.wav"] = sine(1500, 1600, 0.1);
    w.source->decls["sound words"] = "{ edit = { parms = { minDistance = 100; maxDistance = 1000; groups = \"SSG_VO\"; } soundFiles = { num = 1; item[0] = \"words.wav\"; } } }";
    double heard[3];
    for (const int who : {0, 1, 2}) {
        w.sounds.stopAll();
        w.run(0.3);
        PlayOptions o = at({50, 0, 0});
        o.loudspeaker = who == 1, o.task = who == 2;
        w.sounds.play("words", o);
        w.run(0.5);
        heard[who] = rms(w.run(0.2).l);
    }
    CHECK(heard[1] > heard[0] * 1.7 && heard[2] > heard[0] * 1.7);
}

TEST(words_are_louder_from_a_phone) {
    // Those that somebody has to understand, by 3 dB, and nothing else.
    const auto decl = [](const char* groups) { return std::string("{ edit = { parms = { minDistance = 100; maxDistance = 1000; groups = \"") + groups + "\"; } soundFiles = { num = 1; item[0] = \"words.wav\"; } } }"; };
    for (const auto& [name, groups, louder] : {std::tuple{"line", "SSG_VO", 1.4125}, {"vo/ai/shout", "SSG_VO", 1.0}, {"shot", "SSG_SFX", 1.0}}) {
        World w;
        w.source->clips["words.wav"] = sine(1500, 1600, 0.1);
        w.source->decls[std::string("sound ") + name] = decl(groups);
        w.sounds.play(name, at({50, 0, 0}));
        w.run(0.3);
        const double before = rms(w.run(0.2).l);
        w.sounds.setSmallSpeaker(true);
        w.run(0.2);
        const double phone = rms(w.run(0.2).l);
        w.sounds.setSmallSpeaker(false);
        w.run(0.2);
        CHECK(before > 0);
        CHECK_NEAR(phone / before, louder, 0.01);
        CHECK_NEAR(rms(w.run(0.1).l) / before, 1, 0.01);
    }
}

// Headphones in and out in the middle of a sentence, as fast as the system may tell of it.
TEST(words_change_without_a_click_when_the_speaker_does) {
    World w;
    w.source->clips["words.wav"] = sine(1500, 1600, 0.1);
    w.source->decls["sound line"] = "{ edit = { parms = { groups = \"SSG_VO\"; } soundFiles = { num = 1; item[0] = \"words.wav\"; } } }";
    w.sounds.play("line");
    w.run(0.3);
    const auto steepest = [](const std::vector<float>& x) {
        double most = 0;
        for (size_t i = 1; i < x.size(); ++i) most = std::max(most, std::fabs(double(x[i]) - double(x[i - 1])));
        return most;
    };
    const Stereo quiet = w.run(0.2);
    std::vector<float> all;
    for (const bool small : {true, false, true, false, true}) {
        w.sounds.setSmallSpeaker(small);
        const std::vector<float> now = w.run(0.1).l;
        // Most of the way within a twentieth of a second, but not at once.
        const double to = small ? 1.4125 : 1, first = peak({now.begin(), now.begin() + 480}) / peak(quiet.l), then = peak({now.begin() + 2880, now.end()}) / peak(quiet.l);
        CHECK_NEAR(then, to, 0.02);
        CHECK(small ? first < 1.33 : first > 1.08);
        all.insert(all.end(), now.begin(), now.end());
    }
    CHECK(steepest(all) < steepest(quiet.l) * 1.45);
}

TEST(clicks_around_a_sound) {
    World w;
    w.source->decls["sound click"] = "{ edit = { soundFiles = { num = 1; item[0] = \"tone.wav\"; } } }";
    w.source->decls["sound radio"] =
        "{ edit = { soundFiles = { num = 1; item[0] = \"tone.wav\"; } preSound = \"click\"; postSound = \"click\"; } }";
    const SoundHandle h = w.sounds.play("radio");
    w.run(0.15);
    CHECK(w.sounds.stats().active == 2 && w.sounds.stats().mixed == 1);
    w.run(0.15);
    CHECK(w.sounds.playing(h) && w.sounds.stats().active == 1);
    w.run(0.18);
    CHECK(!w.sounds.playing(h));
    w.run(0.05);
    CHECK(w.sounds.stats().active == 1);
    w.run(0.3);
    CHECK(w.sounds.stats().active == 0);
}

TEST(library_cache_and_missing_recordings) {
    auto* source = new FakeSource;
    for (int i = 0; i < 20; ++i) source->clips["s" + std::to_string(i)] = sine(100, 10, 0.1);
    source->decls["sound some"] =
        "{ edit = { soundFiles = { num = 3; item[0] = \"gone\"; item[1] = \"s3\"; item[2] = \"gone2\"; } } }";
    source->decls["sound none"] = "{ edit = { soundFiles = { num = 1; item[0] = \"gone\"; } } }";
    source->decls["sound broken"] = "{ edit = { ";
    source->decls["voiceover hello"] =
        "{ edit = { tracks = { num = 2; item[0] = \"voicetrack/english/a.vtr\"; item[1] = \"other\"; } } }";
    source->clips["sound/vo/english/a.wav"] = sine(1, 1, 0.1);
    SoundLibrary library(std::unique_ptr<SoundSource>(source), {true, 5 * 7000});
    CHECK(library.find("SOME") && library.find("some")->samples.size() == 1);
    CHECK(!library.find("none") && !library.find("broken") && !library.find(""));
    CHECK(library.voiceOverSamples("hello") == std::vector<std::string>{"sound/vo/english/a.wav"});
    // Speech is known by its recording, and has what its declaration says; that may even name another recording.
    source->decls["sound vo/english/far"] = "{ edit = { parms = { minDistance = 512; maxDistance = 4096; groups = \"SSG_VO\"; } soundFiles = { num = 1; item[0] = \"s4\"; } } }";
    source->decls["voiceover far"] = "{ edit = { tracks = { num = 1; item[0] = \"voicetrack/english/far.vtr\"; } } }";
    const auto far = library.find("sound/vo/english/far.wav"), plain = library.find("sound/vo/english/a.wav");
    CHECK(far && far->parms.maxDistance == 4096 && far->parms.group == SoundGroup::Voice && far->samples == std::vector<std::string>{"s4"});
    CHECK(plain && plain->parms.maxDistance == 1024 && !library.find("sound/vo/english/none.wav"));
    CHECK(library.voiceOverSamples("far").size() == 1);
    // The track may name a recording that is called something else.
    source->decls["voiceover odd"] = "{ edit = { tracks = { num = 1; item[0] = \"voicetrack/english/odd.vtr\"; } } }";
    source->tracks["voicetrack/english/odd.vtr"] = "s5";
    CHECK(library.voiceOverSamples("odd") == std::vector<std::string>{"s5"});
    // How long: the longest that it may be, and nothing is loaded for that.
    source->clips["long"] = sine(200, 10, 0.1);
    source->decls["sound two"] = "{ edit = { soundFiles = { num = 3; item[0] = \"s3\"; item[1] = \"long\"; item[2] = \"gone\"; } } }";
    const double s4 = source->clips["s4"].seconds(), longest = source->clips["long"].seconds();
    CHECK(s4 > 0 && longest > s4);
    for (int i = 0; i < 2; ++i) CHECK(library.seconds("Two", false) == longest && library.seconds("far", true) == s4 && library.seconds("two", true) == 0 && library.seconds("none", false) == 0);
    CHECK(source->reads == 0);
    const auto held = library.request("s0");
    for (int i = 1; i < 20; ++i) library.request("s" + std::to_string(i));
    library.waitForLoads();
    CHECK(held->state() == SoundSample::State::Ready && held->clip()->frames == 12800);
    CHECK(library.bytesLoaded() <= 5 * 7000 && source->reads == 20);
    CHECK(library.request("s0") == held);
    const auto missing = library.request("gone");
    library.waitForLoads();
    CHECK(missing->state() == SoundSample::State::Failed && library.lastError() == "gone: none");
    // One that there is no memory for is one sound less, also in a thread of its own.
    source->clips["huge"] = sine(1, 1, 0.1);
    const auto huge = library.request("huge");
    library.waitForLoads();
    CHECK(huge->state() == SoundSample::State::Failed && library.lastError() == std::string("huge: ") + kNoMemory);
    // Without its thread it goes on as before once something is asked for.
    source->clips["late"] = sine(1, 1, 0.1);
    for (int i = 0; i < 2; ++i) library.rest();
    const auto late = library.request("late");
    library.waitForLoads();
    CHECK(late->state() == SoundSample::State::Ready);
}

TEST(emitters_of_a_level) {
    World w;
    Decl d;
    std::string error;
    CHECK(d.parse("Version 3\n"
                  "entity { entityDef hum { class = \"idSound\"; edit = { spawnPosition = { x = 90; y = 0; z = 0; }"
                  " soundShader = \"loop\"; wait = 100; } } }\n"
                  "entity { layers { \"day\" } entityDef bird { class = \"idSound\"; edit = { soundShader = \"tone.wav\";"
                  " wait = 1; random = 0.5; } } }\n"
                  "entity { entityDef bell { class = \"idSound\"; edit = { soundShader = \"tone.wav\";"
                  " waitForTrigger = true; parms = { maxDistance = 50; } } } }\n"
                  "entity { entityDef lamp { class = \"idLight\"; edit = { } } }\n"
                  "entity { entityDef lost { class = \"idSound\"; edit = { soundShader = \"nothing\"; } } }\n",
                  error));
    // What is kept of the level: the four that are to sound, in their order, and no lamp.
    Decl few;
    CHECK(few.parse(textOfEmitters(d), error) && few.root().children.size() == 4 && few.text().find("lamp") == std::string::npos);
    CHECK(few.root().children[1].find("entityDef.edit")->string("soundShader") == "tone.wav" && few.root().children[1].child("layers"));
    SoundEmitters e(w.sounds);
    CHECK(e.load(few) == 3 && e.size() == 3);
    e.setActiveLayers([](std::string_view layer) { return layer == "day"; });
    int birds = 0;
    SoundHandle last = 0;
    for (int i = 0; i < 1000; ++i) {
        e.update(0.01f);
        w.sounds.update(0.01f);
        render(w.mixer, 480);
        const SoundHandle h = e.handle("bird");
        birds += h != last && h != 0;
        last = h;
    }
    CHECK(birds >= 7 && birds <= 16);
    CHECK(w.sounds.playing(e.handle("hum")) && e.handle("bell") == 0);
    CHECK(e.trigger("bell") && !e.trigger("nobody"));
    e.update(0.01f);
    CHECK(w.sounds.playing(e.handle("bell")));
    e.setActiveLayers([](std::string_view) { return false; });
    CHECK(e.handle("bird") == 0 && w.sounds.playing(e.handle("hum")));
    CHECK(e.stop("hum"));
    w.run(0.5);
    CHECK(w.sounds.stats().active == 0);
}

TEST(the_world_fades_for_who_is_dazed) {
    // Not what is his own, such as his heart, and not the interface.
    for (const int kind : {0, 1, 2}) {
        World w;
        w.source->decls["sound own"] =
            "{ edit = { parms = { minDistance = 100; maxDistance = 1000; soundShaderFlags = \"SSF_LOOPING SSF_NO_EFFECTS\"; }"
            " soundFiles = { num = 1; item[0] = \"tone.wav\"; } } }";
        PlayOptions o = at({90, 0, 0});
        SoundParms menu;
        menu.minDistance = 100, menu.maxDistance = 1000, menu.flags = SoundParms::Looping, menu.group = SoundGroup::Interface;
        if (kind == 2) o.parms = &menu;
        w.sounds.play(kind == 1 ? "own" : "loop", o);
        w.run(0.3);
        const double full = rms(w.run(0.2).l);
        w.sounds.setWorldVolume(-20);
        w.run(0.3);
        CHECK(full > 0.01);
        CHECK_NEAR(rms(w.run(0.2).l) / full, kind ? 1 : 0.1, 0.01);
    }
}

TEST(a_report_says_what_became_of_each_sound) {
    World w;
    std::map<std::string, SoundSystem::Fate> fates;
    w.sounds.setReport(&fates);
    w.sounds.setListener({0, 0, 0}, 0, 0);
    w.sounds.play("nothing");
    w.sounds.play("shot", at({5000, 0, 0}));
    w.sounds.play("loop", at({50, 0, 0}));
    w.run(0.5);
    CHECK(fates["nothing"].asked == 1 && fates["nothing"].unknown == 1 && fates["nothing"].seconds == 0);
    CHECK(fates["shot"].far == 1 && fates["shot"].unknown == 0 && fates["shot"].seconds == 0);
    CHECK(fates["loop"].asked == 1 && fates["loop"].seconds > 0.3 && fates["loop"].loudest > -60 && fates["loop"].loudest <= 0);
}

TEST(a_witness_hears_how_well_words_are_heard) {
    std::vector<SoundSystem::Life> lives;  // before the sounds: what still plays at the end is told as well
    World w;
    Mixer::Meter meter;
    w.mixer.setMeter(&meter);
    w.source->clips["words.wav"] = sine(1500, 4000, 0.3);  // 4 s of 1000 Hz
    w.source->clips["hum.wav"] = sine(1500, 240, 0.9);     // 60 Hz: loud, but in nobody's way
    w.source->clips["hiss.wav"] = sine(1500, 8000, 0.9);   // 2000 Hz
    for (const char* const n : {"words", "more", "hum", "hiss"})
        w.source->decls[std::string("sound ") + n] = std::string("{ edit = { parms = { minDistance = 100; maxDistance = 1000;") + (*n == 'h' ? "" : " groups = \"SSG_VO\";") + " } soundFiles = { num = 1; item[0] = \"" + (n[0] == 'm' ? "words" : n) + ".wav\"; } } }";
    w.sounds.setWitness([&](const SoundSystem::Life& l) { lives.push_back(l); });
    const auto run = [&](double seconds) {
        for (int i = 0; i < int(seconds * 100 + 0.5); ++i) w.run(0.01), w.sounds.measured(meter, 0.01), meter.clear();
    };
    w.sounds.setListener({0, 0, 0}, 0, 0);
    w.sounds.play("nothing");
    w.sounds.play("words", at({5000, 0, 0}));
    CHECK(lives.size() == 2 && lives[0].end == "no such sound" && lives[1].end == "too far");
    const SoundHandle first = w.sounds.play("words", at({50, 0, 0}));
    w.sounds.play("hum", at({50, 0, 0}));
    run(1);
    w.sounds.play("hiss", at({50, 0, 0}));
    run(1);
    w.sounds.stop(first, 0.05f, "next line");
    run(0.2);
    CHECK(lives.size() == 3);
    const SoundSystem::Life& l = lives.back();
    CHECK(l.end == "next line" && l.name == "words" && l.group == SoundGroup::Voice);
    CHECK_NEAR(l.length, 4, 0.01);
    CHECK_NEAR(l.done, 2, 0.1);
    CHECK_NEAR(l.lost, 2, 0.1);
    CHECK_NEAR(l.words, 2, 0.1);
    CHECK_NEAR(l.clear, 1, 0.1);
    CHECK(l.under.count("hiss") == 1 && l.under.count("hum") == 0 && l.with.empty());
    // The same out of two loudspeakers is no noise; somebody else is.
    lives.clear();
    w.sounds.stopAll();
    run(0.2);
    lives.clear();
    PlayOptions here = at({50, 0, 0}), there = at({-60, 200, 0});
    here.loudspeaker = there.loudspeaker = true;
    w.sounds.play("words", here), w.sounds.play("words", there);
    run(2);
    w.sounds.play("more", at({50, 0, 0}));
    run(2.2);
    CHECK(lives.size() == 2);
    for (const SoundSystem::Life& two : lives) CHECK(two.end == "over" && two.beside > 1.5 && two.beside < 2.2 && two.lost == 0);
}

TEST(loudspeakers_say_what_they_are_told) {
    World w;
    Decl d;
    std::string error;
    CHECK(d.parse("entity { layers { \"day\" } entityDef horn { class = \"idSound\"; edit = { waitForTrigger = true; spawnPosition = { x = 300; y = 0; z = 0; }"
                  " parms = { minDistance = 100; maxDistance = 400; volume = { min = -6; max = -6; } } } } }\n",
                  error));
    SoundEmitters e(w.sounds);
    CHECK(e.load(d) == 1);
    CHECK(!e.trigger("horn"));  // it has nothing of its own
    const SoundHandle h = e.say("horn", "long.wav");
    CHECK(h != 0 && e.handle("horn") == h && e.say("nobody", "long.wav") == 0);
    w.run(0.2);
    CHECK(w.sounds.playing(h));
    const SoundHandle again = e.say("horn", "long.wav");  // one thing at a time
    w.run(0.2);
    CHECK(!w.sounds.playing(h) && w.sounds.playing(again));
    w.sounds.setListener({-500, 0, 0}, 0, 0);
    CHECK(e.say("horn", "long.wav") == 0);  // too far to be heard
    w.sounds.setListener({0, 0, 0}, 0, 0);
    e.setActiveLayers([](std::string_view) { return false; });
    CHECK(e.say("horn", "long.wav") == 0);
}

TEST(words_out_of_a_loudspeaker_reach_as_far_as_it_says) {
    World w;
    w.source->clips["words.wav"] = sine(1500, 48000, 0.1);
    w.source->decls["sound words"] = "{ edit = { parms = { minDistance = 100; maxDistance = 400; groups = \"SSG_VO\"; } soundFiles = { num = 1; item[0] = \"words.wav\"; } } }";
    w.source->decls["voiceover line"] = "{ edit = { tracks = { num = 1; item[0] = \"words\"; } } }";
    const auto one = [](const char* name, const char* parms) {
        return std::string("entity { entityDef ") + name + " { class = \"idSound\"; edit = { waitForTrigger = true; voiceOver = \"line\"; spawnPosition = { x = 3000; y = 0; z = 0; } " + parms + " } } }\n";
    };
    Decl d;
    std::string error;
    CHECK(d.parse(one("pa", "parms = { groups = \"SSG_SFX\"; soundShaderFlags = \"SSF_GLOBAL\"; }") + one("far", "parms = { maxDistance = 9000; }") +
                      one("near", "parms = { volume = { min = -1; max = -1; } }") + one("plain", ""), error));
    SoundEmitters e(w.sounds);
    CHECK(e.load(d) == 4);
    SoundHandle h = 0;
    CHECK(e.speak("pa", "words", h) && h != 0 && e.handle("pa") == h);
    w.run(0.2);
    CHECK(rms(w.run(0.2).l) > 0.03);  // as if it were beside him
    CHECK(e.stop("pa"));
    CHECK(e.speak("far", "words", h) && h != 0);
    CHECK(e.speak("near", "words", h) && h == 0);  // its reach is that of the recording, and he is not within it
    CHECK(!e.speak("plain", "words", h) && !e.speak("nobody", "words", h));
    e.setActiveLayers([](std::string_view) { return true; });
}

TEST(scripts_switch_loudspeakers_and_fade_them) {
    World w;
    Decl d;
    std::string error;
    const std::string place = "class = \"idSound\"; edit = { spawnPosition = { x = 90; y = 0; z = 0; } soundShader = \"tone.wav\"; ";
    CHECK(d.parse("entity { entityDef pump { " + place + "waitForTrigger = true; parms = { minDistance = 100; maxDistance = 1000; soundShaderFlags = \"SSF_LOOPING\"; volume = { min = -20; max = -20; } } } } }\n"
                  "entity { entityDef engine { " + place + "parms = { minDistance = 100; maxDistance = 1000; soundShaderFlags = \"SSF_LOOPING\"; volume = { min = -80; max = -80; } } } } }\n", error));
    SoundEmitters e(w.sounds);
    CHECK(e.load(d) == 2);
    const auto loud = [&] {
        for (int i = 0; i < 30; ++i) e.update(0.01f), w.run(0.01);
        return rms(w.run(0.2).l);
    };
    CHECK(loud() == 0);  // the engine is silent by itself
    e.on("pump", "tone.wav");
    const double own = loud();
    w.run(3);  // over and over, though the sound alone would end
    CHECK(own > 0.001 && std::fabs(loud() / own - 1) < 0.02);
    e.fade("pump", -60, 0.1f);
    CHECK(loud() < own * 0.01);
    e.fade("pump", 0, 0.1f);
    CHECK(std::fabs(loud() / own - 1) < 0.02);
    e.fade("pump", -60, 0.1f), e.on("pump", "tone.wav");  // begins anew
    CHECK(std::fabs(loud() / own - 1) < 0.02);
    CHECK(e.stop("pump"));
    CHECK(loud() == 0);
    e.fade("engine", 60, 0.1f);  // on top of its own
    CHECK(std::fabs(loud() / own - 1) < 0.02);
    e.fade("nobody", 0, 0), e.on("nobody", "tone.wav");
    // Before it has begun.
    SoundEmitters late(w.sounds);
    CHECK(late.load(d) == 2 && e.stop("engine"));
    late.fade("engine", 60, 1);
    CHECK(std::fabs(loud()) < own);
    late.update(0.01f);
    CHECK(std::fabs(loud() / own - 1) < 0.02);
}

TEST(what_echoes_and_what_does_not) {
    World w;
    EchoParams room;
    room.roomDb = 0, room.decay = 2;
    w.mixer.setEcho(room);
    const auto echoes = [&](const char* parms, bool positioned = true, float distance = 50) {
        SoundParms p;
        Decl d;
        std::string error;
        CHECK(d.parse(std::string("{ parms = { minDistance = 100; maxDistance = 1000; ") + parms + " } }", error));
        p.apply(*d.body().child("parms"));
        PlayOptions o = at({distance, 0, 0});
        o.positioned = positioned, o.parms = &p;
        CHECK(w.sounds.play("tone.wav", o) != 0);
        w.run(0.25);
        const double heard = rms(w.run(0.3).l);  // after its end
        for (int i = 0; i < 60 && w.mixer.echoing(); ++i) w.run(0.25);
        CHECK(!w.mixer.echoing());
        return heard;
    };
    const double near = echoes("");
    CHECK(near > 0.01);
    CHECK(echoes("soundShaderFlags = \"SSF_NO_EFFECTS\";") == 0);
    CHECK(echoes("groups = \"SSG_MUSIC\";") == 0 && echoes("groups = \"SSG_SFX_UI\";") == 0);
    CHECK(echoes("groups = \"SSG_VO\";") > 0.01 && echoes("groups = \"SSG_VO\";", false) == 0);
    CHECK(echoes("", false) > 0.01);
    CHECK_NEAR(echoes("", true, 550) / near, 0.5, 0.05);  // the sound itself is down to a quarter there
    w.sounds.setWorldVolume(-20);  // for who is dazed, all of it fades
    CHECK_NEAR(echoes("") / near, 0.1, 0.02);
    w.sounds.setWorldVolume(0);
    w.sounds.setEcho(0);
    CHECK(echoes("") == 0);
}

int main() { return check::runAll(); }
