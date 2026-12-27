// What is taken from an installation, and what is not. All of it is made up.
#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "engine/formats/installation.h"
#include "tests/check.h"
#include "tests/stand_in_game.h"

using namespace rage;
namespace fs = std::filesystem;

namespace {

struct Game {
    fs::path path = fs::temp_directory_path() / ("rage_installation_test_" + std::to_string(getpid()));
    Game() {
        fs::remove_all(path);
        fake::writeGame(root());
    }
    ~Game() { fs::remove_all(path); }
    std::string root() const { return (path / "game").string(); }
    std::string out() const { return (path / "out").string(); }
};

std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

}  // namespace

TEST(installation_takes_what_levels_need) {
    const Game g;
    Installation all;
    std::string error;
    CHECK(readInstallation(g.root(), {}, all, error));
    CHECK(all.missing().empty());
    CHECK(all.levels == std::vector<std::string>({"game/tracks/race", "game/wasteland1/cave", "game/wasteland1/town", "game/wasteland2/pit"}));
    CHECK(all.languages == std::vector<std::string>({"english", "french"}));
    CHECK(copyInstallation(g.root(), all, g.out(), error));
    std::vector<std::string> names;
    for (const auto& e : fs::recursive_directory_iterator(g.out()))
        if (e.is_regular_file()) names.push_back(fs::relative(e.path(), g.out()).generic_string());
    std::sort(names.begin(), names.end());
    CHECK(names == std::vector<std::string>({"base/english.streamed", "base/gameresources.resources", "base/streamed.resources", "dlc/more/virtualtextures/hills.pages",
                                             "virtualtextures/_vmtr.pages", "virtualtextures/cave.pages", "virtualtextures/pit.pages", "virtualtextures/race.pages", "virtualtextures/town.pages"}));
    CHECK(read(g.out() + "/virtualtextures/town.pages") == "town");
    // What is copied is an installation again, and complete.
    Installation again;
    CHECK(readInstallation(g.out(), {}, again, error));
    CHECK(again.missing().empty() && again.bytes() == all.bytes());
}

TEST(installation_copies_one_level_and_goes_on) {
    const Game g;
    Installation some;
    std::string error;
    CHECK(readInstallation(g.root(), {"French", {"cave"}}, some, error));
    CHECK(!copyInstallation(g.root(), some, g.out(), error, [](float) { return false; }));
    for (const auto& e : fs::recursive_directory_iterator(g.out())) CHECK(e.path().extension() != ".part");
    CHECK(copyInstallation(g.root(), some, g.out(), error));
    CHECK(fs::exists(g.out() + "/base/french.streamed") && !fs::exists(g.out() + "/base/english.streamed"));
    CHECK(fs::exists(g.out() + "/virtualtextures/cave.pages") && !fs::exists(g.out() + "/virtualtextures/town.pages"));
}

TEST(installation_names_what_is_missing) {
    const Game g;
    fs::remove(g.root() + "/virtualtextures/town.pages");
    Installation all;
    std::string error;
    CHECK(readInstallation(g.root(), {}, all, error));
    CHECK(all.missing() == std::vector<std::string>({"virtualtextures/town.pages"}));
    CHECK(!readInstallation(g.root(), {"english", {"moon"}}, all, error) && error.find("moon") != std::string::npos);
    CHECK(!copyInstallation(g.root(), all, g.root(), error));
    CHECK(!readInstallation((g.path / "nothing").string(), {}, all, error) && !error.empty());
}

TEST(installation_takes_a_part_of_the_world) {
    const Game g;
    Installation west;
    std::string error;
    CHECK(readInstallation(g.root(), {"english", {"wasteland1/"}}, west, error));
    CHECK(west.levels == std::vector<std::string>({"game/wasteland1/cave", "game/wasteland1/town"}));
    CHECK(!readInstallation(g.root(), {"english", {"land1/"}}, west, error));
    CHECK(readInstallation(g.root(), {"english", {"wasteland1/"}}, west, error));
    CHECK(west.bytesLeft(g.out()) == west.bytes());
    CHECK(copyInstallation(g.root(), west, g.out(), error) && west.bytesLeft(g.out()) == 0);
    // The rest later.
    Installation all;
    CHECK(readInstallation(g.root(), {}, all, error));
    CHECK(all.bytesLeft(g.out()) == 3 + 4);
    // The story cannot do without the race.
    Installation first;
    CHECK(readFirstPart(g.root(), "english", first, error));
    CHECK(first.levels == std::vector<std::string>({"game/tracks/race", "game/wasteland1/cave", "game/wasteland1/town"}));
    CHECK(copyInstallation(g.root(), first, g.out(), error) && all.bytesLeft(g.out()) == 3);
}

TEST(installation_leaves_nothing_half_done_behind) {
    const Game g;
    Installation all;
    std::string error;
    CHECK(readInstallation(g.root(), {}, all, error) && copyInstallation(g.root(), all, g.out(), error));
    std::ofstream(g.out() + "/virtualtextures/town.pages.part") << "to";
    std::ofstream(g.out() + "/notes.part") << "somebody's own";
    removeUnfinished(g.out());
    CHECK(!fs::exists(g.out() + "/virtualtextures/town.pages.part") && fs::exists(g.out() + "/notes.part") && all.bytesLeft(g.out()) == 0);
    removeUnfinished((g.path / "nothing").string());
    CHECK(readSpeed(g.root(), all, 0.01) == 0);  // a few bytes tell nothing
    std::ofstream(g.root() + "/virtualtextures/town.pages") << std::string(20 << 20, 'x');
    CHECK(readInstallation(g.root(), {}, all, error) && readSpeed(g.root(), all, 0.01) > 0);
}

TEST(installation_is_found_in_what_somebody_chose) {
    const Game g;
    CHECK(findInstallation(g.root()) == g.root());
    CHECK(findInstallation(g.path.string()) == g.root());
    CHECK(findInstallation(g.root() + "/virtualtextures").empty());
    CHECK(findInstallation((g.path / "nothing").string()).empty());
    CHECK(isInsideInstallation(g.root() + "/base") && isInsideInstallation(g.root() + "/virtualtextures") && !isInsideInstallation(g.path.string()));
    fs::create_directories(g.path / "a/mp/base");
    fs::copy_file(g.root() + "/base/gameresources.resources", g.path / "a/mp/base/gameresources.resources");
    CHECK(findInstallation((g.path / "a").string()).empty());
}
