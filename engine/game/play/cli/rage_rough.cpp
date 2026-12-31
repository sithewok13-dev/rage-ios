// Loading that goes wrong on purpose, or is left in the middle: nothing of it may end the program, hang or keep memory. Loads
// as rage_load does. What it finds shows best in builds with sanitizers.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

#ifdef __GLIBC__
#include <malloc.h>
#endif

#include "engine/core/memory.h"
#include "engine/game/play/game.h"
#include "engine/game/play/game_sound.h"
#include "engine/render/draw_list.h"
#include "engine/render/horizon.h"
#include "engine/render/occlusion.h"
#include "engine/render/page_streamer.h"
#include "engine/scene/level_provider.h"

namespace {

std::atomic<long long> asked{0}, inUse{0};  // how often memory was asked for, and what is taken
std::atomic<long long> failAt{-1};          // that one gets none
std::atomic<size_t> failOver{0};            // from then on none of this size does; 0: only the one

void* taken(size_t n, size_t align) {
    const long long at = failAt.load(std::memory_order_relaxed), now = asked.fetch_add(1, std::memory_order_relaxed);
    const size_t over = failOver.load(std::memory_order_relaxed);
    if (at >= 0 && (now == at || (over && now > at && n >= over))) throw std::bad_alloc();
    void* p = align ? std::aligned_alloc(align, (n + align - 1) / align * align) : std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
#ifdef __GLIBC__
    inUse += (long long)malloc_usable_size(p);
#endif
    return p;
}
void given(void* p) {
    if (!p) return;
#ifdef __GLIBC__
    inUse -= (long long)malloc_usable_size(p);
#endif
    std::free(p);
}

}  // namespace

void* operator new(size_t n) { return taken(n, 0); }
void* operator new[](size_t n) { return taken(n, 0); }
void* operator new(size_t n, std::align_val_t a) { return taken(n, size_t(a)); }
void* operator new[](size_t n, std::align_val_t a) { return taken(n, size_t(a)); }
void* operator new(size_t n, const std::nothrow_t&) noexcept {
    try {
        return taken(n, 0);
    } catch (const std::bad_alloc&) {
        return nullptr;
    }
}
void* operator new[](size_t n, const std::nothrow_t& t) noexcept { return operator new(n, t); }
void operator delete(void* p) noexcept { given(p); }
void operator delete[](void* p) noexcept { given(p); }
void operator delete(void* p, size_t) noexcept { given(p); }
void operator delete[](void* p, size_t) noexcept { given(p); }
void operator delete(void* p, std::align_val_t) noexcept { given(p); }
void operator delete[](void* p, std::align_val_t) noexcept { given(p); }
void operator delete(void* p, size_t, std::align_val_t) noexcept { given(p); }
void operator delete[](void* p, size_t, std::align_val_t) noexcept { given(p); }

using namespace rage;
using namespace rage::game;

namespace {

enum class Until { Assets, Level, Start, All };

const std::vector<LevelRegistry::Entry>* known = nullptr;

// `steps`: how often the level may say how far it is before it is told to stop; below 0 never.
bool load(const std::string& dir, const std::string& id, int steps, Until until, std::string& error, int* said = nullptr) {
    return withMemory([&] {
        GameAssets assets;
        Scene scene;
        if (!loadGameAssets(dir, mapOfLevel(id), assets, error)) return false;
        if (until == Until::Assets) return true;
        LoadOptions options;
        options.memoryBudget = 1000u << 20, options.blockFormats = BlockFormats::ETC2, options.collision = false;
        int step = 0;
        options.progress = [&](float, const char*) { return ++step, steps < 0 || step <= steps; };
        assets.addTo(options);
        const LevelRegistry::Entry* entry = nullptr;
        for (const LevelRegistry::Entry& e : *known)
            if (e.info.id == id) entry = &e;
        if (!entry) return error = "no such level: " + id, false;
        const bool ok = LevelRegistry::load(*entry, dir, options, scene, error);
        if (said) *said = step;
        if (!ok) return false;
        for (const std::string& f : scene.missingFiles) std::printf("  told as missing: %s\n", f.c_str());
        if (until == Until::Level) return true;
        assets.bind(scene);
        finalize(scene);
        if (!validate(scene, &error)) return false;
        std::unique_ptr<PageStreamer> pages;
        {
            DrawList draws;
            draws.build(scene);
            Occluders walls;
            walls.build(scene, draws);
            Horizon horizon;
            horizon.build(scene, draws);
        }
        if (!scene.virtualTextures.empty()) {
            pages = std::make_unique<PageStreamer>(scene, scene.virtualPoolBytes, 2);
            PageStreamer::View view;
            view.eye = scene.spawn.position + Vec3{0, 0, 1.7f * scene.unitsPerMeter};
            view.viewProjection = perspectiveReversedInfinite(radians(65), 2, 0.05f * scene.unitsPerMeter) * viewFromAngles(view.eye, scene.spawn.yaw, scene.spawn.pitch);
            pages->setView(view);
            std::vector<PageStreamer::Upload> uploads;
            std::vector<PageStreamer::TableChange> changes;
            for (size_t n = 0; n < 1536 && pages->fetch(32); n += uploads.size()) pages->take(64, uploads, changes);
            if (const PageStreamer::Stats s = pages->stats(); s.failed) std::printf("  %zu of %zu pages could not be read\n", size_t(s.failed), size_t(s.read));
        }
        Game game(assets);
        if (!game.start({}, error)) return false;
        if (until == Until::Start) return true;
        GameSound sound(assets);
        sound.begin(game);
        for (int i = 0; i < 90; ++i) {
            DynamicFrame frame;
            game.update(1 / 30.0f, {});
            game.draw(frame);
        }
        return true;
    }, error);
}

double mb(long long n) { return double(n) / double(1 << 20); }

struct Watch {
    std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();
    double seconds() const { return std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count(); }
};

}  // namespace

int main(int argc, char** argv) {
    const auto usage = [] {
        return std::fputs("usage: rage_rough GAMEDIR changes N LEVEL...   loads one after the other, N in all: what is in use must not climb\n"
                          "       rage_rough GAMEDIR leave N LEVEL...     told to stop at N places, and left again at once\n"
                          "       rage_rough GAMEDIR memory N LEVEL...    N times there is none left for one thing, N times for no large one from then on\n"
                          "       rage_rough GAMEDIR once 1 LEVEL...      for damaged copies of the game's files\n", stderr), 2;
    };
    if (argc < 5) return usage();
    const std::string dir = argv[1], what = argv[2];
    const int times = std::max(1, std::atoi(argv[3]));
    const std::vector<std::string> levels(argv + 4, argv + argc);
    const LevelRegistry registry;
    const std::vector<LevelRegistry::Entry> entries = registry.list(dir);
    known = &entries;
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::string error;
    const auto tell = [&](const std::string& how, const std::string& id, bool ok, double took, long long before) {
        std::printf("%-22s %-24s %6.2f s  %7.2f MB kept  %s\n", how.c_str(), id.c_str(), took, mb(inUse - before), ok ? "loaded" : error.empty() ? "NO REASON GIVEN" : error.c_str());
        const bool good = ok || !error.empty();
        error.clear();
        return good;
    };
    bool good = true;
    if (what == "changes") {
        for (int i = 0; i < times; ++i) {
            const Watch w;
            const std::string& id = levels[size_t(i) % levels.size()];
            const bool ok = load(dir, id, -1, Until::All, error);
            good &= tell("change " + std::to_string(i + 1), id, ok, w.seconds(), 0) && ok;
        }
    } else if (what == "once") {
        for (const std::string& id : levels) {
            const Watch w;
            const bool ok = load(dir, id, -1, Until::All, error);
            good &= tell("once", id, ok, w.seconds(), 0);
        }
    } else if (what == "leave" || what == "memory") {
        for (const std::string& id : levels) {
            int said = 0;
            const long long first = asked;
            if (!load(dir, id, -1, Until::All, error, &said)) {
                std::fprintf(stderr, "%s: %s\n", id.c_str(), error.c_str());
                return 1;
            }
            const long long all = asked - first, before = inUse;
            std::printf("%s: %d steps, asks for memory %lld times\n", id.c_str(), said, all);
            const auto run = [&](const std::string& how, int steps, Until until) {
                const Watch w;
                const bool ok = load(dir, id, steps, until, error);
                failAt = -1, failOver = 0;
                good &= tell(how, id, ok, w.seconds(), before);
            };
            if (what == "leave") {
                for (const Until u : {Until::Assets, Until::Level, Until::Start}) run("left after part " + std::to_string(int(u) + 1), -1, u);
                for (int i = 0; i < times; ++i) {
                    const int step = int((long long)said * i / times);
                    run("stopped at " + std::to_string(step), step, Until::All);
                }
                continue;
            }
            for (int i = 0; i < 2 * times; ++i) {
                const long long at = (long long)(double(all) * (double(i / 2) + 0.5) / times);
                failOver = i % 2 ? size_t(256) << 10 : 0;
                failAt = asked + at;
                run((i % 2 ? "none left from " : "none for ") + std::to_string(at), -1, Until::All);
            }
        }
    } else return usage();
    return good ? 0 : 1;
}
