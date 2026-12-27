// What is taken from an installation, and what is not. All of it is made up.
#include <unistd.h>

#include <algorithm>
#include <chrono>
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

TEST(installation_knows_a_file_that_is_only_partly_there) {
    const Game g;
    const std::string town = g.root() + "/virtualtextures/town.pages";
    const auto write = [&](uint64_t says, size_t is) {
        std::string s(is, 'x');
        for (size_t i = 0; i < 4 && i < is; ++i) s[i] = "\x04\x99\x33\x77"[i];
        for (size_t i = 0; i < 8 && 24 + i < is; ++i) s[24 + i] = char(says >> (8 * i));
        std::ofstream(town, std::ios::binary) << s;
    };
    Installation all;
    std::string error;
    for (const size_t is : {100u, 99u, 20u, 0u}) {
        write(100, is);
        CHECK(pagesWhole(town) == (is == 100));
        CHECK(readInstallation(g.root(), {}, all, error));
        CHECK(all.partly() == (is == 100 ? std::vector<std::string>() : std::vector<std::string>({"virtualtextures/town.pages"})) && all.missing() == all.partly());
    }
    // It is not taken along, and copied once it is whole.
    CHECK(copyInstallation(g.root(), all, g.out(), error) && !fs::exists(g.out() + "/virtualtextures/town.pages"));
    write(100, 100);
    CHECK(readInstallation(g.root(), {}, all, error) && all.bytesLeft(g.out()) == 100);
    // One in the copy, of a hand that was not patient, is copied again.
    fs::copy_file(town, g.out() + "/virtualtextures/town.pages");
    fs::resize_file(g.out() + "/virtualtextures/town.pages", 60);
    CHECK(all.bytesLeft(g.out()) == 100 && copyInstallation(g.root(), all, g.out(), error) && read(g.out() + "/virtualtextures/town.pages").size() == 100);
}

TEST(installation_takes_sounds_that_seem_too_short) {
    const Game g;
    const std::string at = "generated/buildgame/game/wasteland1/town.mapresources";
    fake::Entry e{"sample", "a", "a", "x"};
    e.pieces = {{"", 0, 6}, {"english", 2, 100}};
    const fake::Bytes a = fake::archive({{"file", "", at, fake::levelList({"town"})}, e});
    std::ofstream(g.root() + "/base/gameresources.resources", std::ios::binary) << std::string(a.b.begin(), a.b.end());
    Installation all;
    std::string error;
    CHECK(readInstallation(g.root(), {}, all, error));
    CHECK(all.partly() == std::vector<std::string>({"base/english.streamed"}) && all.missing() == all.partly());
    CHECK(copyInstallation(g.root(), all, g.out(), error) && read(g.out() + "/base/english.streamed") == "voices");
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
    // Is it enough for a story that goes there? What this copy does not have does not count.
    CHECK(holdsAll(first, all, {"game/wasteland1/town", "game/tracks/race", "game/wasteland9/none"}));
    std::vector<std::string> further = all.levels;
    CHECK(further.size() > first.levels.size() && !holdsAll(first, all, further) && holdsAll(all, all, further));
}

TEST(installation_goes_on_in_the_middle_of_a_file) {
    const Game g;
    std::string big, error;
    for (int i = 0; i < 5 << 20; ++i) big += char(i * 7 + (i >> 11));
    const std::string name = "/virtualtextures/town.pages", from = g.root() + name, to = g.out() + name;
    std::ofstream(from, std::ios::binary) << big;
    Installation town;
    CHECK(readInstallation(g.root(), {"english", {"town"}}, town, error));
    // Stops when `share` of all is there. Returns the first share that was told.
    const auto copy = [&](float share) {
        float first = -1;
        const bool done = copyInstallation(g.root(), town, g.out(), error, [&](float s) { return first = first < 0 && s > 0.1f ? s : first, s < share; });
        CHECK(done == (share > 1));
        return first;
    };
    copy(0.5f);
    const uint64_t left = town.bytesLeft(g.out());
    CHECK(fs::file_size(to + ".part") >= 2 << 20 && !fs::exists(to) && left == big.size() - fs::file_size(to + ".part"));
    CHECK(copy(2) > 0.5f && read(to) == big && !fs::exists(to + ".part") && !fs::exists(to + ".part.info") && town.bytesLeft(g.out()) == 0);
    // Not if what is there is damaged, or the original is another one by now.
    for (const bool damaged : {true, false}) {
        fs::remove(to);
        copy(0.5f);
        if (damaged) {
            std::fstream f(to + ".part", std::ios::in | std::ios::out | std::ios::binary);
            f.seekp(-100, std::ios::end), f << "nothing";
        } else {
            big[5] = '!';
            std::ofstream(from, std::ios::binary) << big;
            fs::last_write_time(from, fs::last_write_time(from) + std::chrono::hours(1));
        }
        CHECK(copy(2) < 0.5f && read(to) == big);
    }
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
