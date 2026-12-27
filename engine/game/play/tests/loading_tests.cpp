// Loading a level is broken off, and nothing of it goes on afterwards.
#include <filesystem>

#include "engine/formats/rage_level.h"
#include "engine/game/play/assets.h"
#include "engine/game/play/game.h"
#include "engine/game/play/stairs.h"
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
