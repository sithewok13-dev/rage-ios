// What is taken from an installation, and what is not. All of it is made up.
#include <unistd.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "engine/formats/installation.h"
#include "tests/check.h"
#include "tests/formats_data.h"

using namespace rage;
namespace fs = std::filesystem;

namespace {

std::string levelList(const std::vector<std::string>& pages) {
    fake::Bytes b;
    b.be32(0).be32(0).be32(0).be32(uint32_t(pages.size()));
    for (const std::string& p : pages) b.string(p);
    return std::string(b.b.begin(), b.b.end());
}

struct Game {
    fs::path path = fs::temp_directory_path() / ("rage_installation_test_" + std::to_string(getpid()));
    Game() {
        fs::remove_all(path);
        const std::string at = "generated/buildgame/game/west/";
        const fake::Bytes a = fake::archive({{"file", "", at + "cave.mapresources", levelList({"cave", "cave", "hills"})},
                                             {"file", "", at + "town.mapresources", levelList({"town", "hills", "../out"})},
                                             {"file", "", "generated/buildgame/common.mapresources", levelList({})}});
        put("base/gameresources.resources", std::string(a.b.begin(), a.b.end()));
        put("base/streamed.resources", "sounds");
        put("base/english.streamed", "voices");
        put("base/french.streamed", "voix");
        put("base/video/intro.bik", "film");
        put("Rage.exe", "program");
        for (const char* p : {"_vmtr", "cave", "town", "unused"}) put(std::string("virtualtextures/") + p + ".pages", p);
        put("dlc/more/virtualtextures/hills.pages", "hills");
    }
    ~Game() { fs::remove_all(path); }
    void put(const std::string& name, const std::string& data) const {
        fs::create_directories((path / "game" / name).parent_path());
        std::ofstream(path / "game" / name, std::ios::binary) << data;
    }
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
    CHECK(all.levels == std::vector<std::string>({"game/west/cave", "game/west/town"}));
    CHECK(all.languages == std::vector<std::string>({"english", "french"}));
    CHECK(copyInstallation(g.root(), all, g.out(), error));
    std::vector<std::string> names;
    for (const auto& e : fs::recursive_directory_iterator(g.out()))
        if (e.is_regular_file()) names.push_back(fs::relative(e.path(), g.out()).generic_string());
    std::sort(names.begin(), names.end());
    CHECK(names == std::vector<std::string>({"base/english.streamed", "base/gameresources.resources", "base/streamed.resources", "dlc/more/virtualtextures/hills.pages",
                                             "virtualtextures/_vmtr.pages", "virtualtextures/cave.pages", "virtualtextures/town.pages"}));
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
