// Checks and auditions the game's sounds on a computer.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "engine/audio/sound_emitters.h"
#include "engine/formats/resources.h"

using namespace rage;

namespace {

int usage() {
    std::fputs(
        "rage_sound verify ROOT [mp]             read every sound header, declaration and sound emitter,\n"
        "                                        and unpack every recording\n"
        "rage_sound wav ROOT RECORDING OUT.wav   unpack one recording\n"
        "rage_sound mix ROOT OUT.wav [options]   render a scene\n"
        "  --map NAME          the sound emitters of a map, for example ghost_hideout\n"
        "  --eye X,Y,Z,YAW     listener, degrees; repeat to move from one to the next\n"
        "  --play NAME@T[,X,Y,Z]  start a sound at T seconds\n"
        "  --seconds S  --voices N  --stats\n",
        stderr);
    return 2;
}

bool writeWav(const std::string& path, const std::vector<int16_t>& samples, uint32_t channels, uint32_t rate) {
    std::ofstream out(path, std::ios::binary);
    const auto le = [&](uint32_t v, int n) {
        for (int i = 0; i < n; ++i) out.put(char(v >> (8 * i)));
    };
    const uint32_t bytes = uint32_t(samples.size() * 2);
    out.write("RIFF", 4), le(36 + bytes, 4), out.write("WAVEfmt ", 8);
    le(16, 4), le(1, 2), le(channels, 2), le(rate, 4), le(rate * channels * 2, 4), le(channels * 2, 2), le(16, 2);
    out.write("data", 4), le(bytes, 4);
    for (int16_t s : samples) le(uint16_t(s), 2);
    return bool(out);
}

int verify(const GameData& game) {
    const auto source = makeGameSoundSource(game);
    int samples = 0, bad = 0, loops = 0, noData = 0, badPredictor = 0;
    double seconds = 0;
    std::string error;
    for (const ResourceEntry& e : game.archives()[0]->entries()) {
        if (e.type != "sample") continue;
        if (e.file.empty()) {
            ++noData;
            continue;
        }
        AudioClip clip;
        if (!source->readSample(e.name, clip, error)) {
            std::printf("BAD %s: %s\n", std::string(e.name).c_str(), error.c_str());
            ++bad;
            continue;
        }
        ++samples;
        loops += clip.hasIntro();
        seconds += clip.seconds();
        int16_t out[256];
        for (uint32_t b = 0; b < clip.blockCount(); ++b) {
            for (uint32_t c = 0; c < clip.channels; ++c) badPredictor += clip.data[b * clip.blockBytes() + c] > 6;
            clip.decodeBlock(b, out);
        }
    }
    std::printf("recordings: %d good, %d bad, %d without data, %.2f hours, %d with a start-up part, %d bad predictors\n",
                samples, bad, noData, seconds / 3600, loops, badPredictor);

    int decls = 0, unparsed = 0, silent = 0, withFalloff = 0, unknownFalloff = 0;
    SoundLibrary library(makeGameSoundSource(game), {false, 0});
    std::vector<uint8_t> bytes;
    int maps = 0, emitters = 0, usable = 0, badMaps = 0;
    Mixer mixer;
    SoundSystem sounds(library, mixer);
    for (const ResourceEntry& e : game.archives()[0]->entries()) {
        if (e.type == "sound" && !e.file.empty()) {
            ++decls;
            Decl decl;
            SoundDecl sound;
            std::string text;
            if (!source->readDecl("sound", e.name, text) || !decl.parse(std::move(text), error) ||
                !sound.parse(decl.body())) {
                ++unparsed;
                std::printf("BAD %s: %s\n", std::string(e.name).c_str(), error.c_str());
            }
            const auto found = library.find(e.name);
            silent += !found;
            if (found && !found->parms.falloffName.empty()) {
                ++withFalloff;
                unknownFalloff += !found->parms.falloff;
            }
        }
        if (e.file.size() > 9 && e.file.substr(e.file.size() - 9) == ".entities") {
            Decl decl;
            if (!game.readFile(e.file, bytes, error) || !decl.parse(bytes.data(), bytes.size(), error)) {
                ++badMaps;
                continue;
            }
            ++maps;
            SoundEmitterDef def;
            int here = 0;
            for (const DeclNode& n : decl.root().children) here += readSoundEmitter(n, def);
            SoundEmitters level(sounds);
            const int playable = level.load(decl);
            emitters += here;
            usable += playable;
        }
    }
    std::printf("declarations: %d, %d not parsed, %d without any recording, %d with a curve (%d not found)\n", decls,
                unparsed, silent, withFalloff, unknownFalloff);
    std::printf("maps: %d (%d bad), %d emitters with a sound, %d of them can play\n", maps, badMaps, emitters, usable);
    return bad || unparsed || badMaps ? 1 : 0;
}

bool numbers(const char* s, double* out, int n) {
    for (int i = 0; i < n; ++i) {
        char* end;
        out[i] = std::strtod(s, &end);
        if (end == s || (i + 1 < n && *end != ',')) return false;
        s = end + 1;
    }
    return true;
}

int mix(const GameData& game, const std::string& path, int argc, char** argv) {
    struct Eye {
        double v[4];
    };
    struct Cue {
        std::string name;
        double time, at[3];
        bool positioned;
    };
    std::vector<Eye> eyes;
    std::vector<Cue> cues;
    std::string map, error;
    double seconds = 10;
    bool stats = false;
    SoundSystem::Limits limits;
    for (int i = 0; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--stats") {
            stats = true;
            continue;
        }
        if (++i >= argc) return usage();
        const std::string v = argv[i];
        if (a == "--map") {
            map = v;
        } else if (a == "--seconds") {
            seconds = std::clamp(std::atof(v.c_str()), 0.1, 600.0);
        } else if (a == "--voices") {
            limits.voices = std::atoi(v.c_str());
        } else if (a == "--eye") {
            Eye e;
            if (!numbers(v.c_str(), e.v, 4)) return usage();
            eyes.push_back(e);
        } else if (a == "--play") {
            Cue c{};
            const size_t sign = v.rfind('@');
            if (sign == std::string::npos) return usage();
            c.name = v.substr(0, sign);
            double n[4];
            c.positioned = numbers(v.c_str() + sign + 1, n, 4);
            if (!c.positioned && !numbers(v.c_str() + sign + 1, n, 1)) return usage();
            c.time = n[0];
            if (c.positioned) std::copy(n + 1, n + 4, c.at);
            cues.push_back(c);
        } else {
            return usage();
        }
    }
    if (eyes.empty()) eyes.push_back({{0, 0, 0, 0}});

    SoundLibrary library(makeGameSoundSource(game));
    Mixer mixer(48000);
    SoundSystem sounds(library, mixer, limits);
    SoundEmitters emitters(sounds);
    Decl entities;
    if (!map.empty()) {
        std::vector<uint8_t> bytes;
        const std::string suffix = "/" + map + ".entities";
        for (const ResourceEntry& e : game.archives()[0]->entries())
            if (e.file.size() > suffix.size() && e.file.substr(e.file.size() - suffix.size()) == suffix &&
                !game.readFile(e.file, bytes, error)) {
                std::fprintf(stderr, "%s\n", error.c_str());
                return 1;
            }
        if (bytes.empty() || !entities.parse(bytes.data(), bytes.size(), error)) {
            std::fprintf(stderr, "cannot read map %s %s\n", map.c_str(), error.c_str());
            return 1;
        }
        std::printf("%d emitters\n", emitters.load(entities));
    }
    for (const Cue& c : cues) sounds.preload(c.name);

    constexpr int kFrames = 800;  // 60 updates per second
    const int steps = int(seconds * 60);
    std::vector<int16_t> out;
    double time = 0, renderTime = 0, updateTime = 0, worst = 0;
    float quietest = 1;
    int mostMixed = 0;
    const auto now = [] { return std::chrono::steady_clock::now(); };
    const auto since = [&](auto t) { return std::chrono::duration<double>(now() - t).count(); };
    for (int s = 0; s < steps; ++s, time += 1.0 / 60) {
        const double along = double(s) / steps * double(eyes.size() - 1);
        const size_t from = size_t(along), to = std::min(from + 1, eyes.size() - 1);
        double e[4];
        for (int i = 0; i < 4; ++i) e[i] = eyes[from].v[i] + (eyes[to].v[i] - eyes[from].v[i]) * (along - double(from));
        for (Cue& c : cues)
            if (c.time >= 0 && time >= c.time) {
                PlayOptions o;
                if (c.positioned) o = at({float(c.at[0]), float(c.at[1]), float(c.at[2])});
                if (!sounds.play(c.name, o)) std::fprintf(stderr, "%s: not played\n", c.name.c_str());
                c.time = -1;
            }
        auto t = now();
        sounds.setListener({float(e[0]), float(e[1]), float(e[2])}, radians(float(e[3])), 0);
        emitters.update(1.0f / 60);
        sounds.update(1.0f / 60);
        updateTime += since(t);
        library.waitForLoads();
        float block[2 * kFrames];
        t = now();
        mixer.renderInterleaved(block, kFrames);
        const double took = since(t);
        renderTime += took;
        worst = std::max(worst, took);
        quietest = std::min(quietest, mixer.limiterGain());
        mostMixed = std::max(mostMixed, sounds.stats().mixed);
        for (float v : block) out.push_back(int16_t(std::lround(clampf(v, -1, 1) * 32767)));
        if (stats && s % 60 == 30) {
            const auto st = sounds.stats();
            std::printf("%5.1f s  active %d audible %d mixed %d  loaded %.1f MB  limiter %.2f\n", time, st.active,
                        st.audible, st.mixed, double(library.bytesLoaded()) / 1e6, double(mixer.limiterGain()));
        }
    }
    std::printf("%.1f s mixed: %.2f%% of real time in render (worst block %.0f us), %.0f us per update, up to %d voices, "
                "lowest limiter gain %.2f\n",
                seconds, 100 * renderTime / seconds, worst * 1e6, updateTime / steps * 1e6, mostMixed, double(quietest));
    if (!library.lastError().empty()) std::printf("last error: %s\n", library.lastError().c_str());
    return writeWav(path, out, 2, 48000) ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return usage();
    const std::string command = argv[1];
    GameData game;
    std::string error;
    const bool mp = argc > 3 && std::strcmp(argv[3], "mp") == 0;
    if (!game.open(argv[2], mp ? GameData::Mode::Multiplayer : GameData::Mode::SinglePlayer, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return 1;
    }
    if (command == "verify") return verify(game);
    if (command == "wav" && argc == 5) {
        AudioClip clip;
        if (!makeGameSoundSource(game)->readSample(argv[3], clip, error)) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return 1;
        }
        std::vector<int16_t> out(size_t(clip.blockCount()) * AudioClip::kFramesPerBlock * clip.channels);
        for (uint32_t b = 0; b < clip.blockCount(); ++b)
            clip.decodeBlock(b, out.data() + size_t(b) * AudioClip::kFramesPerBlock * clip.channels);
        out.resize(size_t(clip.frames) * clip.channels);
        return writeWav(argv[4], out, clip.channels, clip.sampleRate) ? 0 : 1;
    }
    if (command == "mix" && argc >= 4) return mix(game, argv[3], argc - 4, argv + 4);
    return usage();
}
