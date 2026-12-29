// What is taken from an installation, and what is not. All of it is made up.
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>

#include "engine/formats/installation.h"
#include "engine/formats/resources.h"
#include "engine/formats/wrong_folder.h"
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
    CHECK(names == std::vector<std::string>({"base/english.streamed", "base/french.streamed", "base/gameresources.resources", "base/streamed.resources", "dlc/more/virtualtextures/hills.pages",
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

TEST(better_sounds_that_are_here_stay) {
    const Game g;
    std::string error;
    Installation all;
    CHECK(readInstallation(g.root(), {}, all, error));
    InstallationFile* voices = nullptr;
    for (InstallationFile& f : all.files)
        if (f.path == "base/english.streamed") voices = &f;
    CHECK(voices);
    if (!voices) return;
    voices->partly = true;  // the archives say that there is more
    fs::create_directories(g.out() + "/base");
    std::ofstream(g.out() + "/base/english.streamed") << "all of the voices";
    CHECK(copyInstallation(g.root(), all, g.out(), error) && read(g.out() + "/base/english.streamed") == "all of the voices");
}

TEST(a_copy_speaks_the_language_it_has) {
    const Game g;
    fake::Entry line{"sample", "a", "a", "x"};
    line.pieces = {{"english", 0, 6}, {"french", 0, 4}};
    const fake::Bytes a = fake::archive({{"file", "", "strings/english.lang", "yes"}, {"file", "", "strings/french.lang", "oui"}, line});
    std::ofstream(g.root() + "/base/gameresources.resources", std::ios::binary) << std::string(a.b.begin(), a.b.end());
    const auto is = [&](const std::string& wish, const std::string& language, const std::string& words, const std::string& voice) {
        GameData game;
        std::string error, all;
        CHECK(game.open(g.root(), GameData::Mode::SinglePlayer, error) && (game.language() == "english") == fs::exists(g.root() + "/base/english.streamed"));
        game.preferLanguage(wish);
        game.readStrings([&](std::string_view text) { all += text; });
        std::vector<uint8_t> bytes;
        const bool read = game.readStream(*game.find("sample", "a").entry, game.language(), bytes, error);
        CHECK(game.language() == language && all == words && read == !voice.empty() && (!read || std::string(bytes.begin(), bytes.end()) == voice));
    };
    is("english", "english", "yes", "voices"), is("french", "french", "yesoui", "voix"), is("polish", "english", "yes", "voices");
    fs::remove(g.root() + "/base/english.streamed");
    is("english", "french", "yesoui", "voix");
    // Nobody is missed then.
    Installation all;
    std::string error;
    CHECK(readInstallation(g.root(), {}, all, error) && all.languages == std::vector<std::string>{"french"});
    for (const std::string& m : all.missing()) CHECK(m.find(".streamed") == std::string::npos);
    fs::remove(g.root() + "/base/french.streamed");
    CHECK(readInstallation(g.root(), {}, all, error) && all.languages.empty());
    const std::vector<std::string> missing = all.missing();
    CHECK(std::count(missing.begin(), missing.end(), "base/english.streamed") == 1);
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
    CHECK(all.bytesLeft(g.out()) == 3 + 4 + 4);  // and other voices
    // The story cannot do without the race.
    Installation first;
    CHECK(readFirstPart(g.root(), {}, first, error));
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

// The drive is pulled out, a file on it cannot be read, or this device gets full: what is there stays, and it goes on from it.
TEST(a_copy_that_breaks_off_goes_on) {
    const Game g;
    std::string error;
    Installation all;
    for (const char* name : {"cave", "pit", "town"}) std::ofstream(g.root() + "/virtualtextures/" + name + ".pages") << std::string(3 << 20, name[0]);
    CHECK(readInstallation(g.root(), {}, all, error));
    const fs::path away = g.path / "away";
    CHECK(reachOf(g.root()) == Reach::There && reachOf(away.string()) == Reach::Gone);
    const uint64_t before = all.bytesLeft(g.out());
    CHECK(!copyInstallation(g.root(), all, g.out(), error, [&](float s) {
        std::error_code ec;
        if (s > 0.3f) fs::rename(g.root(), away, ec);
        return true;
    }));
    // The rest is not even tried.
    CHECK(error.find("cannot be read") != std::string::npos && error.find("other file") == error.npos && reachOf(g.root()) == Reach::Gone);
    fs::create_directories(g.root());
    CHECK(reachOf(g.root()) == Reach::Empty);
    fs::remove(g.root()), fs::rename(away, g.root());
    const uint64_t left = all.bytesLeft(g.out());
    CHECK(left < before && left > 0);
    // Two that end too early do not keep the others back.
    fs::resize_file(g.root() + "/virtualtextures/pit.pages", (2 << 20) + 5);
    std::ofstream(g.root() + "/virtualtextures/race.pages") << "r";
    CHECK(!copyInstallation(g.root(), all, g.out(), error) && error == "virtualtextures/pit.pages cannot be read to its end, and 1 other file");
    CHECK(read(g.out() + "/virtualtextures/town.pages").size() == 3 << 20 && !fs::exists(g.out() + "/virtualtextures/pit.pages") && fs::file_size(g.out() + "/virtualtextures/pit.pages.part") >= 2 << 20);
}

TEST(a_copy_never_fills_the_device) {
    const Game g;
    std::string error;
    Installation town;
    std::ofstream(g.root() + "/virtualtextures/town.pages") << std::string(150 << 20, 't');
    CHECK(readInstallation(g.root(), {"english", {"town"}}, town, error));
    uint64_t room = 200'000'000;
    CHECK(!copyInstallation(g.root(), town, g.out(), error, {}, [&] { return room; }) && error.find("not enough free space: ") != std::string::npos && !fs::exists(g.out() + "/base"));
    room = 300'000'000;
    CHECK(!copyInstallation(g.root(), town, g.out(), error, {}, [&] { return std::exchange(room, 90'000'000); }) && error.find("almost full") != std::string::npos);
    const uint64_t left = town.bytesLeft(g.out());
    CHECK(left > 80 << 20 && left < 90 << 20);
    room = 300'000'000;
    CHECK(copyInstallation(g.root(), town, g.out(), error, {}, [&] { return room; }) && fs::file_size(g.out() + "/virtualtextures/town.pages") == 150 << 20);
}

// The right size is not enough: a device that lost its power may have kept nothing but zeros.
TEST(a_file_that_is_no_good_is_brought_again) {
    const Game g;
    std::string error, zeros(300000, '\0'), quiet = zeros;
    quiet[0] = 'x';
    std::ofstream(g.root() + "/virtualtextures/town.pages", std::ios::binary) << std::string(300000, 't');
    std::ofstream(g.root() + "/virtualtextures/pit.pages", std::ios::binary) << quiet;  // has zeros of its own
    Installation all;
    CHECK(readInstallation(g.root(), {}, all, error) && copyInstallation(g.root(), all, g.out(), error) && markDamaged(g.root(), all, g.out()) == 0);
    std::ofstream(g.out() + "/virtualtextures/town.pages", std::ios::binary) << std::string(200000, 't') + std::string(100000, '\0');
    const auto archive = fs::file_size(g.out() + "/base/gameresources.resources");
    std::ofstream(g.out() + "/base/gameresources.resources", std::ios::binary) << std::string(size_t(archive), 'x');
    const std::string old = read(g.out() + "/virtualtextures/town.pages");
    CHECK(all.bytesLeft(g.out()) == 0 && markDamaged(g.root(), all, g.out()) == 2);
    // The app is ended while the new one comes: the old one is still there, and it goes on.
    if (const pid_t other = fork(); other == 0) {
        copyInstallation(g.root(), all, g.out(), error, [&](float) {
            if (fs::exists(g.out() + "/virtualtextures/town.pages.part")) _exit(7);
            return true;
        });
        _exit(1);
    } else {
        int how = 0;
        CHECK(other > 0 && waitpid(other, &how, 0) == other && WIFEXITED(how) && WEXITSTATUS(how) == 7);
    }
    CHECK(read(g.out() + "/virtualtextures/town.pages") == old && markDamaged(g.root(), all, g.out()) == 1);
    CHECK(all.bytesLeft(g.out()) <= 300000);
    std::ofstream(g.out() + "/base/gameresources.resources", std::ios::binary) << std::string(size_t(archive), 'x');
    fs::remove(g.out() + "/virtualtextures/town.pages.part");
    CHECK(markDamaged(g.root(), all, g.out()) == 2 && all.bytesLeft(g.out()) == archive + 300000 && copyInstallation(g.root(), all, g.out(), error) && markDamaged(g.root(), all, g.out()) == 0 && read(g.out() + "/virtualtextures/town.pages") == std::string(300000, 't'));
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

TEST(what_a_stranger_took_for_the_game_is_known) {
    using K = WrongFolder::Kind;
    const Game f;
    const fs::path root = f.path / "chosen";
    const auto holds = [&](std::initializer_list<const char*> files) {
        fs::remove_all(root), fs::create_directories(root);
        for (const char* n : files) fs::create_directories((root / n).parent_path()), std::ofstream(root / n) << "x";
        CHECK(findInstallation(root.string()).empty());
        return whatIsInstead(root.string());
    };
    const auto is = [&](std::initializer_list<const char*> files, K kind, const char* name) {
        const WrongFolder w = holds(files);
        const bool ok = w.kind == kind && w.name == name;
        if (!ok) std::printf("%s: %s \"%s\"\n", *files.begin(), nameOf(w.kind), w.name.c_str());
        return ok;
    };
    CHECK(holds({}).kind == K::Nothing && holds({"holiday.jpg", "Rage saved game.dat", "Rage log.txt"}).kind == K::Nothing);
    CHECK(is({"Setup.exe", "autorun.inf"}, K::Installer, "Setup.exe") && is({"SteamSetup.exe"}, K::Installer, "SteamSetup.exe"));
    CHECK(is({"game/default.xex"}, K::Console, "default.xex") && is({"PS3_GAME/USRDIR/EBOOT.BIN"}, K::Console, "PS3_GAME"));
    CHECK(is({"RAGE 2/RAGE2.exe", "RAGE 2/a.dll"}, K::Rage2, "RAGE2.exe") && is({"Quake/Quake.exe"}, K::OtherGame, "Quake.exe"));
    CHECK(is({"gameresources.resources", "streamed.resources"}, K::BaseFiles, "gameresources.resources"));
    CHECK(is({"Rage64.exe", "Rage.exe", "base/english.streamed"}, K::NoBase, "Rage.exe"));
    CHECK(is({"RAGE.url", "Holiday.lnk"}, K::Shortcut, "RAGE.url") && is({"disc.iso"}, K::Disc, "disc.iso") && is({"rage.part1.rar"}, K::Packed, "rage.part1.rar"));
    CHECK(is({"RAGE.app/Contents/Info.plist"}, K::MacApp, "RAGE.app"));
    // Browsers and Steam name what is not done. An empty folder of that name is always there.
    CHECK(is({"RAGE.zip.crdownload"}, K::Loading, "RAGE.zip.crdownload") && is({"downloading/9200/Rage.exe"}, K::Loading, "downloading"));
    fs::remove_all(root), fs::create_directories(root / "downloading");
    CHECK(whatIsInstead(root.string()).kind == K::Nothing);
    // Of several downloads the one with the game's name counts.
    CHECK(is({"a.zip", "storage.zip", "RAGE copy.zip", "other.crdownload", "tool-setup.exe"}, K::HalfZip, "RAGE copy.zip"));
    // A zip that is whole ends with its list of files.
    std::ofstream(root / "RAGE copy.zip", std::ios::binary) << "x" << std::string("PK\5\6", 4) << std::string(18, '\0');
    CHECK(whatIsInstead(root.string()).kind == K::Zip && whatIsInstead(root.string(), {"rage copy.zip"}).name != "RAGE copy.zip");
    CHECK(isMultiplayerHalf("/x/RAGE/mp/") && isMultiplayerHalf("/x/RAGE/MP") && !isMultiplayerHalf("/x/RAGE"));
    CHECK(whatIsInstead("/no such folder").kind == K::Nothing);
}

TEST(the_directory_of_the_game_is_in_memory_once) {
    const fs::path root = fs::temp_directory_path() / ("rage_directory_test_" + std::to_string(getpid()));
    fs::remove_all(root), fs::create_directories(root / "base");
    const auto write = [&](const std::vector<fake::Entry>& entries) {
        const fake::Bytes a = fake::archive(entries);
        std::ofstream(root / "base/gameresources.resources", std::ios::binary).write(reinterpret_cast<const char*>(a.b.data()), std::streamsize(a.b.size()));
    };
    std::vector<fake::Entry> all;
    for (int i = 0; i < 500; ++i) all.push_back({"model", "crate/no" + std::to_string(i), "models/crate/no" + std::to_string(i), std::to_string(i)});
    all.push_back({"model", "crate/no7", "models/crate/no7", "later"});
    all.push_back({"file", "nothing stored", "", ""});
    write(all);
    std::string error;
    GameData one, two;
    CHECK(one.open(root.string(), GameData::Mode::SinglePlayer, error) && two.open(root.string(), GameData::Mode::SinglePlayer, error));
    CHECK(one.archives()[0] == two.archives()[0]);
    const auto text = [&](const GameData::Hit& hit) {
        std::vector<uint8_t> bytes;
        return one.read(hit, bytes, error) ? std::string(bytes.begin(), bytes.end()) : "none";
    };
    bool found = true;
    for (int i = 0; i < 500; ++i) found = found && text(one.find("model", all[size_t(i)].name)) == all[size_t(i)].data && text(one.findFile(all[size_t(i)].file)) == all[size_t(i)].data;
    CHECK(found);  // the seventh too: the first of two is the one
    CHECK(text(one.find("Model", "Crate\\NO42")) == "42" && text(one.findFile("MODELS\\crate/no42")) == "42");
    CHECK(!one.find("model", "crate/no500") && !one.find("modelcrate/", "no1") && !one.findFile("") && one.find("file", "nothing stored"));
    // Another game in its place is read, and whoever still has the old one keeps it.
    write({{"file", "new", "new", "new"}});
    GameData three;
    CHECK(three.open(root.string(), GameData::Mode::SinglePlayer, error) && three.archives()[0] != one.archives()[0] && three.findFile("new") && !one.findFile("new"));
    fs::remove_all(root);
}
