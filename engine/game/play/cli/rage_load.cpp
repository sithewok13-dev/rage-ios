// How long a level takes to load, part by part, done as the app does it but for the GPU.
#include <sys/resource.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "engine/game/play/game.h"
#include "engine/game/play/game_sound.h"
#include "engine/render/draw_list.h"
#include "engine/render/occlusion.h"
#include "engine/render/page_streamer.h"
#include "engine/scene/level_provider.h"

using namespace rage;
using namespace rage::game;

namespace {

struct Clock {
    double wall = 0, cpu = 0;
    Clock operator-(const Clock& o) const { return {wall - o.wall, cpu - o.cpu}; }
    static Clock now() {
        rusage u{};
        getrusage(RUSAGE_SELF, &u);
        const auto s = [](const timeval& t) { return double(t.tv_sec) + double(t.tv_usec) / 1e6; };
        return {std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(), s(u.ru_utime) + s(u.ru_stime)};
    }
};

constexpr const char* kParts[] = {"game", "level", "bind", "walls", "pages", "start", "sound"};
constexpr size_t kFirstPages = 1536;
constexpr size_t kCount = std::size(kParts);

bool load(const std::string& dir, const std::string& id, const LoadOptions& how, unsigned readers, bool together, bool detail) {
    Clock at[kCount + 1];
    GameAssets assets;
    Scene scene;
    std::string error;
    size_t n = 0;
    at[n++] = Clock::now();
    if (!loadGameAssets(dir, mapOfLevel(id), assets, error)) return std::fprintf(stderr, "%s: %s\n", id.c_str(), error.c_str()), false;
    const Clock game1 = Clock::now();
    ++n;
    LoadOptions options = how;
    options.collision = false;
    assets.addTo(options);
    // The app has looked for the levels already: this counts for nothing.
    static const LevelRegistry registry;
    static const std::vector<LevelRegistry::Entry> known = registry.list(dir);
    const Clock looked = Clock::now() - game1;
    LevelRegistry::Entry entry{};
    for (const LevelRegistry::Entry& e : known)
        if (e.info.id == id) entry = e;
    if (!entry.provider) return std::fprintf(stderr, "no such level: %s\n", id.c_str()), false;
    if (!LevelRegistry::load(entry, dir, options, scene, error)) return std::fprintf(stderr, "%s: %s\n", id.c_str(), error.c_str()), false;
    at[n++] = Clock::now();
    assets.bind(scene);
    finalize(scene);
    if (!validate(scene, &error)) return std::fprintf(stderr, "%s: %s\n", id.c_str(), error.c_str()), false;
    at[n++] = Clock::now();
    {
        DrawList draws;
        draws.build(scene);
        Occluders walls;
        walls.build(scene, draws);
    }
    at[n++] = Clock::now();
    // What the app waits for before it shows the level: MetalRenderer::createPages.
    size_t pages = 0;
    double planned = 0;
    if (!scene.virtualTextures.empty()) {
        PageStreamer streamer(scene, scene.virtualPoolBytes, readers);
        planned = Clock::now().wall - at[n - 1].wall;
        PageStreamer::View view;
        view.eye = scene.spawn.position + Vec3{0, 0, 1.7f * scene.unitsPerMeter};
        view.viewProjection = perspectiveReversedInfinite(radians(65), 2, 0.05f * scene.unitsPerMeter) * viewFromAngles(view.eye, scene.spawn.yaw, scene.spawn.pitch);
        streamer.setView(view);
        std::vector<PageStreamer::Upload> uploads;
        std::vector<PageStreamer::TableChange> changes;
        while (pages < kFirstPages && (together ? streamer.fetch(32) : streamer.wait())) streamer.take(64, uploads, changes), pages += uploads.size();
    }
    at[n++] = Clock::now();
    Game game(assets);
    if (!game.start({}, error)) return std::fprintf(stderr, "%s: %s\n", id.c_str(), error.c_str()), false;
    at[n++] = Clock::now();
    GameSound sound(assets);
    sound.begin(game);
    DynamicFrame first;
    game.draw(first);
    at[n++] = Clock::now();
    at[1] = game1;
    const auto tell = [](Clock c) { std::printf("\t%.2f\t%.2f", c.wall, c.cpu); };
    std::printf("%-34s", id.c_str());
    for (size_t i = 0; i < kCount; ++i) tell(at[i + 1] - at[i] - (i == 1 ? looked : Clock()));
    tell(at[kCount] - at[0] - looked);
    std::printf("\n");
    if (detail) std::printf("  %zu pages, %.2f s before the first of them\n  %s\n  %s\n", pages, planned, assets.loadTimes.c_str(), scene.loadTimes.c_str());
    std::fflush(stdout);
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    LoadOptions how;
    how.memoryBudget = 1000u << 20, how.blockFormats = BlockFormats::ETC2;
    bool detail = false;
    unsigned readers = 2;
    bool together = true;
    int times = 1, i = 1;
    for (; i < argc && !std::strncmp(argv[i], "--", 2); ++i) {
        const std::string a = argv[i];
        if (a == "--detail") detail = true;
        else if (a == "--bc") how.blockFormats = BlockFormats::BC;
        else if (a == "--times" && i + 1 < argc) times = std::max(1, std::atoi(argv[++i]));
        else if (a == "--readers" && i + 1 < argc) readers = unsigned(std::clamp(std::atoi(argv[++i]), 1, 8));
        else if (a == "--wait") together = false;
        else if (a == "--memory" && i + 1 < argc) how.memoryBudget = size_t(std::max(0, std::atoi(argv[++i]))) << 20;
        else return std::fprintf(stderr, "unknown option %s\n", a.c_str()), 2;
    }
    if (argc - i < 2) return std::fputs("usage: rage_load [--detail] [--bc] [--times N] [--memory MB] [--readers N] [--wait] GAMEDIR LEVEL...\nseconds and seconds of all cores, as the app loads it for a phone without BC textures. For fewer cores: taskset -c 0,1\n", stderr), 2;
    std::printf("level");
    for (const char* p : kParts) std::printf("\t%s\tcpu", p);
    std::printf("\tall\tcpu\n");
    bool good = true;
    for (int l = i + 1; l < argc; ++l)
        for (int t = 0; t < times; ++t) {
            good &= load(argv[i], argv[l], how, readers, together, detail);
#ifdef __GLIBC__
            malloc_trim(0);
#endif
        }
    return good ? 0 : 1;
}
