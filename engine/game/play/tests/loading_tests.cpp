// Loading a level is broken off, and nothing of it goes on afterwards.
#include <chrono>
#include <filesystem>
#include <thread>

#include "engine/formats/rage_level.h"
#include "engine/game/play/assets.h"
#include "engine/game/play/game.h"
#include "engine/game/play/stairs.h"
#include "engine/render/page_room.h"
#include "engine/render/page_streamer.h"
#include "tests/check.h"
#include "tests/stand_in_game.h"

using namespace rage;
using namespace rage::game;
namespace fs = std::filesystem;

namespace {

struct MadeUpGame {
    fs::path at = fs::current_path() / "loading_test_game";
    MadeUpGame() {
        fs::remove_all(at);
        fake::writePlayableGame(at);
    }
    ~MadeUpGame() { fs::remove_all(at); }
};

// 0 where that cannot be told.
size_t threads() {
    std::error_code none;
    size_t n = 0;
    for (fs::directory_iterator it("/proc/self/task", none), end; !none && it != end; it.increment(none)) ++n;
    return n;
}

}  // namespace

// What checkPagesComeBack in the simulator stands on: the first place of the made-up game has pages enough to give some up.
// The same order here, with the pools that it has there, and with pages that are not compressed, in case its GPU cannot read
// ETC2: a warning, all of them back, and hardly any memory left. On a large tablet the floor may get less sharp, but by no
// more than what manyPagesFile() hides.
TEST(the_made_up_game_has_pages_to_give_up) {
    const MadeUpGame made;
    LevelRegistry registry;
    registerFormatProviders(registry);
    int found = 0;
    for (const BlockFormats formats : {BlockFormats::ETC2, BlockFormats::None})
        for (const LevelRegistry::Entry& e : registry.list(made.at.string())) {
            if (mapOfLevel(e.info.id) != "game/wasteland1/wasteland1") continue;
            ++found;
            LoadOptions options;
            options.blockFormats = formats;
            options.memoryBudget = 0;  // it does not say how much there is
            Scene scene;
            std::string error;
            CHECK(LevelRegistry::load(e, made.at.string(), options, scene, error));
            PageStreamer streamer(scene, scene.virtualPoolBytes);
            const auto bytes = [&] {
                size_t n = 0;
                for (const PagePool& p : streamer.pools()) n += p.bytes();
                return n;
            };
            PageStreamer::View view;  // as in the app, on the screen of a large tablet
            view.eye = scene.spawn.position + Vec3{0, 0, 1.7f * scene.unitsPerMeter};
            view.viewProjection = perspectiveReversedInfinite(radians(65), 4.0f / 3, 0.05f * scene.unitsPerMeter) * viewFromAngles(view.eye, scene.spawn.yaw, scene.spawn.pitch);
            view.pixelsPerRadian = 2064 / (2 * std::tan(radians(65) / 2));
            const auto rest = [&] {
                streamer.setView(view);
                while (streamer.wait()) {
                    std::vector<PageStreamer::Upload> uploads;
                    std::vector<PageStreamer::TableChange> changes;
                    streamer.take(64, uploads, changes);
                }
                CHECK(streamer.stats().waiting == 0);
                CHECK(streamer.stats().sharpness < 3);
            };
            rest();
            const size_t all = bytes(), loaded = streamer.stats().loaded;
            CHECK(all > size_t(40) << 20 && all < size_t(190) << 20 && loaded > 1000);
            PageRoom room;
            room.begin(all);
            // Later it is the same again, but nothing is kept, and what is in view has to be read once more.
            for (const bool keep : {true, false}) {
                const double at = keep ? 100 : 200;
                const size_t less = room.cut(at, bytes());
                CHECK(less > 0 && less < all / 10 * 7);
                CHECK(streamer.shrink(less, keep) && bytes() <= less);
                CHECK(streamer.stats().loaded < loaded && (keep ? streamer.stats().loaded > 0 : streamer.stats().loaded == 0));
                rest();
                for (double now = at + 60; keep && bytes() < all && now < at + 60 * 13; now += 60) {
                    const size_t more = room.more(now, bytes(), size_t(1) << 40);
                    CHECK(more > bytes());
                    std::vector<PagePool> to;
                    for (int i = 0; i < 1000 && (to = streamer.grown(more)).empty(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    CHECK(!to.empty() && streamer.grow(to));
                    rest();
                }
                CHECK(!keep || bytes() == all);
            }
        }
    CHECK(found == 2);
}

TEST(loading_can_be_left_at_any_time) {
    const MadeUpGame made;
    const std::string dir = made.at.string(), map = "game/wasteland1/wellspring";
    LevelRegistry registry;
    registerFormatProviders(registry);
    const LevelRegistry::Entry* level = nullptr;
    const std::vector<LevelRegistry::Entry> levels = registry.list(dir);
    for (const LevelRegistry::Entry& e : levels)
        if (mapOfLevel(e.info.id) == map) level = &e;
    CHECK(level != nullptr);
    if (!level) return;
    std::string error;
    const size_t before = threads();

    // Only the things of the game, without waiting for their paths.
    for (int i = 0; i < 5; ++i) {
        GameAssets assets;
        CHECK(loadGameAssets(dir, map, assets, error) && !assets.settled());
        if (i == 1) CHECK(loadGameAssets(dir, "game/wasteland1/bash_tv", assets, error));  // another level into the same
        if (i == 2) CHECK(!loadGameAssets(dir, "game/nowhere", assets, error) && assets.settled());
        if (i == 3) {
            Game game(assets);
            CHECK(!game.start({}, error) && !error.empty());
            assets.settle();
            CHECK(assets.settled() && game.start({}, error));
            assets.settle();  // no harm in that
        }
    }
    CHECK(threads() == before);

    // The level itself, at every step that it tells of.
    int steps = 0;
    for (int last = 0; last < 100; ++last) {
        GameAssets assets;
        CHECK(loadGameAssets(dir, map, assets, error));
        LoadOptions options;
        assets.addTo(options);
        options.blockFormats = BlockFormats::ETC2;
        steps = 0;
        options.progress = [&](float, const char*) { return ++steps <= last; };
        Scene scene;
        const bool ok = LevelRegistry::load(*level, dir, options, scene, error);
        CHECK(ok == (steps <= last));
        if (!ok) continue;
        assets.bind(scene);
        CHECK(assets.settled() && !assets.loadTimes.empty() && scene.loadTimes.find("ETC2") != std::string::npos);
        break;
    }
    CHECK(steps > 3 && steps < 100);
    CHECK(threads() == before);
}
