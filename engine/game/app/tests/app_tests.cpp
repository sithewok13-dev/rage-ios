// The parts of the app around the game: settings, menu, saved games, touch layout, haptics.
#include <unistd.h>

#include <cctype>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>

#include "engine/core/touch_input.h"
#include "engine/formats/game_files.h"
#include "engine/game/app/app_name.h"
#include "engine/game/app/arms_focus.h"
#include "engine/game/app/doings.h"
#include "engine/game/app/feedback.h"
#include "engine/game/app/film_file.h"
#include "engine/game/app/first_start.h"
#include "engine/game/app/guide.h"
#include "engine/game/app/area_map.h"
#include "engine/game/app/haptics.h"
#include "engine/game/app/news.h"
#include "engine/game/app/notices.h"
#include "engine/game/app/loading.h"
#include "engine/formats/rage_level.h"
#include "engine/game/app/menu_facts.h"
#include "engine/game/app/menu_layout.h"
#include "engine/game/app/sentences.h"
#include "engine/game/app/stuck.h"
#include "engine/game/app/units.h"
#include "engine/game/play/bandit_traits.h"
#include "engine/game/play/campaign.h"
#include "engine/game/play/deeds.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/story/save_file.h"
#include "engine/game/story/save_history.h"
#include "engine/game/world/state_io.h"

using namespace rage;
using namespace rage::app;
using Do = MenuCommand::Kind;

namespace {

float textHeight(const std::string& text, float size, bool, float width) {
    const float letters = std::max(1.0f, width / (size * 0.5f));
    return std::ceil(float(text.size()) / letters) * std::ceil(size * 1.2f);
}

MenuFacts playing() {
    MenuFacts f;
    f.playing = f.mission = f.campaign = f.canSave = f.story = f.map = true;
    f.place = "A town";
    f.slots[0].there = f.slots[0].good = true, f.slots[0].info.savedAt = 100;
    f.slots[2].there = f.slots[2].good = true, f.slots[2].info.savedAt = 300;
    f.slotTitle = {"A town", "", "A cave"}, f.slotDetail = {"1:00", "", "2:00"};
    for (int i = 0; i < 30; ++i) f.levels.push_back("Level " + std::to_string(i));
    f.journal.next = "Go there";
    f.journal.jobs = {{"One", "Do it", JournalJob::State::HandIn}, {"Two", "Do that", JournalJob::State::Open}, {"Three", "It was done", JournalJob::State::Done}};
    f.things = {{"weapon/a", "Pistol", "", "Weapons", true, false}, {"weapon/b", "Rifle", "", "Weapons", false, true}, {"part", "Part", "3", "Other", false, false}};
    return f;
}

int find(const Menu& m, const std::string& title) {
    for (size_t i = 0; i < m.rows().size(); ++i)
        if (m.rows()[i].title == title) return int(i);
    std::printf("no row \"%s\" on \"%s\"\n", title.c_str(), m.title().c_str());
    ++check::failures();
    return -1;
}
MenuCommand press(Menu& m, const std::string& title) { return m.press(find(m, title)); }

struct Folder {
    std::string path = "app_test_" + std::to_string(::getpid());
    Folder() { std::filesystem::create_directory(path); }
    ~Folder() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

}  // namespace

// ---- Settings.

TEST(brightness_goes_from_dim_to_bright_and_back_to_usual) {
    CHECK(Settings().brightness == 1 && Settings::parse("brightness 900").brightness == Settings::kBrightest && Settings::parse("brightness 0").brightness == Settings::kDimmest);
    Settings s;
    s.brightness = 1.05f;
    s = Settings::parse(s.text());
    CHECK_NEAR(s.brightness, 1.05, 1e-6);
    Menu m;
    m.open(playing(), {}, MenuPage::Picture);
    const int row = find(m, "Brightness");
    while (m.step(row, 1).kind == Do::Settings) {}
    CHECK_NEAR(m.settings().brightness, Settings::kBrightest, 1e-6);
    for (int i = 0; i < 10; ++i) m.step(row, -1);
    CHECK(m.settings().brightness == 1);  // exactly, or something would change in every picture
    while (m.step(row, -1).kind == Do::Settings) {}
    for (int i = 0; i < 6; ++i) m.step(row, 1);
    CHECK(m.settings().brightness == 1);
    // Under the finger: usual in the middle, and the ends at the ends.
    const auto at = [&](float f) { return m.slide(row, f), m.settings().brightness; };
    CHECK_NEAR(at(0), Settings::kDimmest, 1e-6);
    CHECK_NEAR(at(1), Settings::kBrightest, 1e-6);
    CHECK(at(0.5f) == 1 && m.rows()[size_t(row)].fraction == 0.5f && at(0.52f) == 1 && at(0.6f) > 1 && at(0.4f) < 1);
    for (float f = 0; f <= 1; f += 0.01f) {
        const float v = at(f);
        CHECK_NEAR(m.rows()[size_t(row)].fraction, f, 0.09);
        CHECK(at(m.rows()[size_t(row)].fraction) == v);  // where the knob comes to rest is what it stands for
    }
    // The game is seen while it moves, if there is one.
    CHECK(m.rows()[size_t(row)].showsGame && std::count_if(m.rows().begin(), m.rows().end(), [](const MenuRow& r) { return r.showsGame; }) == 1);
    Menu before;
    before.open({}, {}, MenuPage::Picture);
    CHECK(!before.rows()[size_t(find(before, "Brightness"))].showsGame);
}

TEST(settings_come_back_as_they_were) {
    Settings s;
    s.touchSpeed = 1.35f, s.invertLook = s.leftHanded = true, s.assist = Assist::Strong, s.music = 0.05f, s.framesPerSecond = 120, s.picture = Picture::Low, s.detail = Detail::Low, s.difficulty = 3, s.subtitles = false, s.twoPasses = true, s.senses = 0.4f, s.gore = false, s.calm = Calm::On, s.places = false, s.shaking = false, s.echo = 0.3f, s.walls = Walls::Off, s.brightness = 1.25f;
    const Settings t = Settings::parse(s.text());
    CHECK(t == s && t != Settings());
    CHECK_NEAR(t.touchSpeed, 1.35, 1e-5);
    CHECK(t.leftHanded && t.assist == Assist::Strong && t.framesPerSecond == 120 && t.difficulty == 3 && !t.subtitles);
}

TEST(settings_survive_nonsense) {
    CHECK(Settings::parse("") == Settings());
    CHECK(Settings::parse("music\n\n = 3\nmusic x\nmusic 5y\nnews_of_a_later_version 7\n") == Settings());
    const Settings s = Settings::parse("music 90000000000000000000\r\ntouch_speed -5\ndifficulty 900\nframes_per_second 5000\naim_assist 100000\npicture -100\nsubtitles 0\n");
    CHECK(s.music == 1 && s.touchSpeed == Settings::kSlowest && s.difficulty == 3 && s.framesPerSecond == 60 && s.assist == Assist::Strong && s.picture == Picture::Automatic && !s.subtitles);
}

TEST(settings_survive_being_cut_off) {
    Settings s;
    s.touchSpeed = 1.35f, s.leftHanded = true, s.music = 0.65f, s.brightness = 1.25f, s.difficulty = 3, s.subtitles = s.opening = false, s.textSize = TextSize::Largest;
    const std::string all = s.text();
    const auto lines = [](const Settings& of) {
        std::vector<std::string> out;
        std::istringstream in(of.text());
        for (std::string l; std::getline(in, l);) out.push_back(l);
        return out;
    };
    const std::vector<std::string> his = lines(s), usual = lines(Settings());
    for (size_t n = all.find('\n') + 1; n < all.size(); ++n) {
        const std::vector<std::string> now = lines(Settings::parse(std::string_view(all).substr(0, n)));
        CHECK(now.size() == his.size());
        // Each is what he chose or what is usual, never a third.
        for (size_t i = 0; i < now.size() && i < his.size(); ++i) CHECK(now[i] == his[i] || now[i] == usual[i]);
    }
    CHECK(Settings::parse("left_handed 100").leftHanded);  // for tests of the app
}

// The first version that kept settings knew fewer of them.
TEST(settings_of_the_first_version_can_be_read) {
    const Settings s = Settings::parse("touch_speed 135\nstick_speed 100\naim_speed 80\ninvert_look 100\nleft_handed 0\nbutton_size 120\nvibration 0\naim_assist 300\nmusic 40\neffects 100\nvoices 100\nsubtitles 0\nframes_per_second 12000\npicture 400\nshow_frame_rate 0\ndifficulty 200\nopening 0\n");
    CHECK_NEAR(s.touchSpeed, 1.35, 1e-5);
    CHECK_NEAR(s.music, 0.4, 1e-5);
    CHECK(s.invertLook && !s.vibration && s.assist == Assist::Strong && !s.subtitles && s.framesPerSecond == 120 && s.picture == Picture::Low && !s.showFrameRate && s.difficulty == 2 && !s.opening);
    // What it did not know is as usual.
    CHECK(s.brightness == 1 && s.detail == Detail::High && s.calm == Calm::Automatic && s.gore && s.hints && s.help && s.language == 0 && s.textSize == TextSize::Automatic && s.shaking);
}

TEST(settings_mean_something) {
    Settings s;
    // What the app always had.
    CHECK_NEAR(s.damageToPlayer(), 0.6, 1e-6);
    CHECK_NEAR(s.assistAngle(), radians(2.5f), 1e-6);
    CHECK(s.pictureScale() == 0 && s.frameRate(60) == 60 && s.lookScale(false, false) == 1 && s.pitchSign() == 1);
    float before = 0;
    for (s.difficulty = 0; s.difficulty < 4; ++s.difficulty) CHECK(s.damageToPlayer() > before), before = s.damageToPlayer();
    s.framesPerSecond = 120;
    CHECK(s.frameRate(60) == 60 && s.frameRate(120) == 120);
    s.framesPerSecond = 30;
    CHECK(s.frameRate(120) == 30);
    s.stickSpeed = 2, s.aimSpeed = 0.5f;
    CHECK(s.lookScale(true, true) == 1 && s.lookScale(true, false) == 2 && s.lookScale(false, true) == 0.5f);
}

TEST(difficulty_reaches_the_enemies) {
    rig::Rig r;
    r.files["aibehavior/some"] =
        "{ edit = { takeCoverBehaviors = { minWaitInCoverTime = { setting = { setting[0] = 1700; setting[1] = 900; } } maxWaitInCoverTime = { setting = { setting[2] = 4100; setting[3] = 3300; } } }"
        " maxThrowError = { setting = { setting[0] = 210; setting[1] = 170; setting[2] = 90; setting[3] = 35; } } } }";
    game::Field edit;
    Decl decl;
    std::string error;
    CHECK(decl.parse("{ aiEditable = { behaviors = { decl = \"some\"; } } }", error));
    edit = game::fieldsFrom(&decl.body());
    const auto at = [&](int skill) { return game::readTraits(*r.assets.decls, edit, "pistol", skill); };
    CHECK_NEAR(at(0).hideMin, 1.7, 1e-4);
    CHECK_NEAR(at(1).hideMin, 0.9, 1e-4);
    CHECK_NEAR(at(3).hideMax, 3.3, 1e-4);
    CHECK_NEAR(at(0).throwError, 210, 1e-3);
    CHECK_NEAR(at(3).throwError, 35, 1e-3);
}

TEST(difficulty_changes_while_playing) {
    rig::Rig r;
    CHECK(r.start(""));
    const auto lost = [&] {
        const float before = r.game->hud().health;
        r.game->hurtPlayer(10, {100, 0, 50}, game::kNoEntity);
        r.run(1 / 60.0);
        return before - r.game->hud().health;
    };
    r.game->tune(0.5f, 0, 0, true);
    CHECK_NEAR(lost(), 5, 0.1);
    r.game->tune(1.5f, 0, 3, true);
    CHECK_NEAR(lost(), 15, 0.1);
    CHECK(r.game->skill() == 3);
}

// ---- Saved games.

TEST(the_first_slot_is_the_old_save) {
    CHECK(slotFile("/there", 0) == "/there/Rage saved game.dat");
    CHECK(slotFile("/there", 2) == "/there/Rage saved game 3.dat");
}

TEST(three_games_next_to_each_other) {
    Folder folder;
    rig::Rig rig;
    rig.files["job/jobs/support/support_game_start"] = "{ edit = { } }";
    game::Campaign c;
    std::string error;
    SaveSlots slots = readSlots(folder.path);
    CHECK(latestSlot(slots) == -1);
    // One that an earlier version of the app has saved.
    c.open(rig.assets.decls, folder.path + "/Rage saved game.dat");
    c.story().give("thing/first", 1);
    CHECK(c.write(c.story().save(1000), error));
    slots = readSlots(folder.path);
    CHECK(slots[0].good && slots[0].info.savedAt == 1000 && !slots[1].there && latestSlot(slots) == 0);
    // Another game in the third.
    c.setSaveFile(slotFile(folder.path, 2));
    c.newGame();
    c.story().give("thing/third", 3);
    CHECK(c.write(c.story().save(2000), error));
    slots = readSlots(folder.path);
    CHECK(latestSlot(slots) == 2 && slots[0].good && slots[2].good);
    // Each is still itself.
    c.setSaveFile(slotFile(folder.path, 0));
    CHECK(c.resume(error) && c.story().count("thing/first") == 1 && c.story().count("thing/third") == 0);
    c.setSaveFile(slotFile(folder.path, 2));
    CHECK(c.resume(error) && c.story().count("thing/third") == 3);
    // One that cannot be read is told, not taken for empty, and put aside when something else is saved there.
    std::ofstream(slotFile(folder.path, 1)) << "nonsense";
    slots = readSlots(folder.path);
    CHECK(slots[1].there && !slots[1].good && !slots[1].problem.empty() && latestSlot(slots) == 2);
    c.setSaveFile(slotFile(folder.path, 1));
    CHECK(!c.resume(error) && c.write(c.story().save(3000), error));
    CHECK(std::filesystem::exists(folder.path + "/Rage saved game 2 (old).dat") && latestSlot(readSlots(folder.path)) == 1);
    CHECK(deleteSlot(folder.path, 1, error) && !readSlots(folder.path)[1].there && latestSlot(readSlots(folder.path)) == 2);
    CHECK(deleteSlot(folder.path, 1, error));
}

namespace {

// A campaign that saves to the first slot of a folder of its own.
struct Saver {
    Folder folder;
    rig::Rig rig;
    game::Campaign c;
    std::string error, file = slotFile(folder.path, 0);
    Saver() {
        rig.files["job/jobs/support/support_game_start"] = "{ edit = { } }";
        c.open(rig.assets.decls, file);
    }
    // What a save says about itself decides, so a made-up one does.
    static std::vector<uint8_t> made(const std::string& map, double played, int64_t at) {
        game::StateIo io;
        uint16_t version = 1;
        std::string m = map, job;
        io.io(version), io.io(m), io.io(job), io.io(played), io.io(at);
        return std::move(io.bytes());
    }
    bool put(const std::string& map, double played, int64_t at) { return c.write(made(map, played, at), error); }
    SaveSlot slot() { return readSlots(folder.path)[0]; }
    std::vector<double> played() {
        std::vector<double> all;
        for (const SaveSlot& e : slot().earlier) all.push_back(e.info.playSeconds);
        return all;
    }
};

}  // namespace

TEST(what_is_tried_never_touches_a_saved_game) {
    Saver s;
    s.rig.files["key/inventory/keys/dunebuster"] = "{ edit = { vehicleDef = \"vehicle/class2/mine\"; } }";
    for (const char* race : {"timetrial", "sponsored"}) s.rig.files[std::string("race/races/dusty8/forward/") + race] = "{ edit = { raceDescription = \"d\"; } }";
    s.rig.files["racedescription/d"] = "{ edit = { raceType = \"RACETYPE_TIMETRIAL\"; raceName = \"#ring\"; mapName = \"game/tracks/dusty8\"; raceLayers = { num = 1; item[0] = \"lay/ring\"; } } }";
    for (const game::TryOut& what : game::tryOuts())
        if (!what.legend.empty()) s.rig.files["coopmap/" + what.legend] = "{ edit = { challenges = { num = 1; item[0] = { mapLayers = \"lay/one\"; } } } }";
    // Games in all three places, one of them with earlier saves and one that cannot be read.
    CHECK(s.put("game/a", 100, 1000) && s.put("game/b", 200, 2000) && s.put("game/c", 4000, 9000) && s.played().size() >= 1);
    s.c.setSaveFile(slotFile(s.folder.path, 1));
    s.c.story().give("thing/mine", 1);
    CHECK(s.c.write(s.c.story().save(3000), s.error));
    std::ofstream(slotFile(s.folder.path, 2)) << "nonsense";
    struct File {
        std::string name, bytes;
        std::filesystem::file_time_type date;
        bool operator==(const File& o) const { return name == o.name && bytes == o.bytes && date == o.date; }
    };
    const auto all = [&] {
        std::vector<File> out;
        for (const auto& e : std::filesystem::recursive_directory_iterator(s.folder.path)) {
            if (!e.is_regular_file()) continue;
            std::ifstream f(e.path(), std::ios::binary);
            out.push_back({e.path().string(), {std::istreambuf_iterator<char>(f), {}}, e.last_write_time()});
        }
        std::sort(out.begin(), out.end(), [](const File& a, const File& b) { return a.name < b.name; });
        return out;
    };
    const std::vector<File> before = all();
    CHECK(before.size() >= 4);
    CHECK(!s.c.trying("nothing", 1) && s.c.keeps());
    for (const game::TryOut& what : game::tryOuts()) {
        const std::shared_ptr<game::Campaign> c = s.c.trying(what.name, 1);
        CHECK(c && !c->keeps() && c->tried() == what.name && c->map() == what.map);
        if (!c) continue;
        CHECK(c->story().count("thing/mine") == 0 && s.c.story().count("thing/mine") == 1 && s.c.story().count("weapon/pistol") == 0);
        rig::Rig level;
        level.assets.map = what.map;
        game::GameOptions o;
        o.story = &c->story();
        CHECK(level.start("", o));
        level.run(0.5);
        // On each way by which the app saves: by the game's own wish and when it is left alone,
        CHECK(c->save(*level.game, s.error) && all() == before);
        CHECK(c->write(c->pack(*level.game), s.error) && all() == before);
        // to a place that the player picks,
        for (int slot = 0; slot < kSaveSlots; ++slot) {
            c->setSaveFile(slotFile(s.folder.path, slot));
            CHECK(c->saveFile().empty() && c->save(*level.game, s.error) && c->write(c->pack(*level.game), s.error) && all() == before);
        }
        // and on the way to another level.
        if (!c->story().leaving()) c->story().visiting() ? c->story().endVisit() : c->story().goTo("game/else", "");
        c->leave(*level.game);
        CHECK(c->write(c->pack(), s.error) && all() == before && !c->keeps());
    }
    // The game itself goes on where it was.
    CHECK(s.c.saveFile() == slotFile(s.folder.path, 1) && s.c.resume(s.error) && s.c.story().count("thing/mine") == 1);
    CHECK(s.c.write(s.c.story().save(4000), s.error) && !(all() == before));
}

TEST(what_was_saved_before_a_sudden_end_is_offered_until_the_next_save) {
    Saver s;
    const auto sudden = [&](double played) { return s.c.writeSudden(Saver::made("a", played, 5), s.error); };
    CHECK(s.put("a", 10, 1) && !suddenOf(s.slot()).good);
    CHECK(sudden(70) && suddenOf(s.slot()).good && suddenOf(s.slot()).info.playSeconds == 70);
    // It is none of the saves that one sees.
    CHECK(s.slot().info.playSeconds == 10 && s.played().empty());
    CHECK(s.put("a", 80, 6) && !suddenOf(s.slot()).there);
    // Older than the save: it could not be deleted.
    CHECK(sudden(75) && !suddenOf(s.slot()).good);
    CHECK(sudden(200) && deleteSlot(s.folder.path, 0, s.error) && !suddenOf(s.slot()).there);
    // Whoever takes it has it as his last save, and the one before it is kept.
    game::World w(*s.rig.assets.decls, s.c.story().jobs());
    const auto plays = [&](int seconds) {
        for (int i = 0; i < seconds * game::kTicksPerSecond; ++i) s.c.story().step(w);
    };
    const std::vector<uint8_t> before = s.c.story().save(1000);
    plays(2);
    const std::vector<uint8_t> after = s.c.story().save(1100);
    CHECK(s.c.write(before, s.error) && s.c.writeSudden(after, s.error) && suddenOf(s.slot()).good);
    CHECK(s.c.goBack(suddenOf(s.slot()).file, s.error) && std::fabs(s.slot().info.playSeconds - 2) < 0.1 && !suddenOf(s.slot()).there);
    CHECK((s.played() == std::vector<double>{0}));
    // Or he goes on from the last one. The other stays until there is a newer save: nothing else has what is in it.
    plays(2);
    const std::vector<uint8_t> third = s.c.story().save(1200);
    CHECK(s.c.writeSudden(third, s.error) && suddenOf(s.slot()).good);
    CHECK(s.c.resume(s.error) && suddenOf(s.slot()).good && s.slot().info.playSeconds < 3);
    CHECK(s.c.write(s.c.story().save(1300), s.error) && !suddenOf(s.slot()).there);
    // The last save is damaged, so what he goes on from is not in its place before the next one.
    CHECK(s.c.writeSudden(third, s.error));
    std::ofstream(s.file) << "no save";
    CHECK(s.c.goBack(suddenOf(s.slot()).file, s.error) && suddenOf(s.slot()).there);
    CHECK(s.c.write(s.c.story().save(1400), s.error) && !suddenOf(s.slot()).there && std::fabs(s.slot().info.playSeconds - 4) < 0.1);
}

TEST(the_last_saves_of_each_level_are_kept) {
    Saver s;
    CHECK(s.put("a", 10, 1) && s.put("a", 70, 2) && s.put("a", 130, 3) && s.played().empty());
    CHECK(s.put("b", 140, 4) && (s.played() == std::vector<double>{130}));
    CHECK(s.put("b", 200, 5) && s.played().size() == 1);
    // Long in one level: one of every ten minutes.
    CHECK(s.put("b", 740, 6) && s.put("b", 800, 7) && (s.played() == std::vector<double>{740, 130}));
    // A clock that was set back changes nothing.
    CHECK(s.put("c", 860, -100) && s.slot().info.playSeconds == 860 && (s.played() == std::vector<double>{800, 740, 130}));
    // Gone back to an earlier one, or begun anew: what was the last is not lost.
    CHECK(s.put("c", 150, 9) && (s.played() == std::vector<double>{860, 800, 740, 130}));
    // In quick succession, and more than are kept.
    for (int i = 0; i < 20; ++i) CHECK(s.put(i % 2 ? "d" : "e", 1000 + i, 10));
    CHECK(int(s.played().size()) == game::kEarlierSaves && s.played()[0] == 1018 && s.slot().info.playSeconds == 1019);
    CHECK(deleteSlot(s.folder.path, 0, s.error) && !s.slot().there && s.played().empty());
}

TEST(a_save_that_is_no_good_gives_way_to_the_one_before) {
    for (const std::string& with : {std::string(), std::string("nonsense"), std::string("gone")}) {
        Saver s;
        s.c.story().give("thing/first", 1);
        CHECK(s.c.write(s.c.story().save(1000), s.error));
        CHECK(s.put("elsewhere", 50, 2000));
        if (with == "gone") std::filesystem::remove(s.file);
        else std::ofstream(s.file) << with;
        SaveSlot slot = s.slot();
        CHECK(slot.there && slot.good && slot.fromEarlier() && slot.info.savedAt == 1000 && latestSlot(readSlots(s.folder.path)) == 0);
        s.c.newGame();
        CHECK(s.c.resume(s.error, slot.goOnWith()) && s.c.story().count("thing/first") == 1);
        CHECK(s.c.write(s.c.story().save(3000), s.error) && !s.slot().fromEarlier() && s.slot().info.savedAt == 3000);
        CHECK(std::filesystem::exists(s.folder.path + "/Rage saved game (old).dat") == (with != "gone"));
    }
}

TEST(a_save_of_a_newer_version_is_kept_for_it) {
    Saver s;
    CHECK(s.put("a", 10, 1) && s.put("b", 20, 2));
    std::vector<uint8_t> newer = Saver::made("c", 30, 3);
    newer[0] = 2;
    CHECK(game::writeSaveFile(s.file, newer, s.error));
    SaveSlot slot = s.slot();
    CHECK(slot.fromEarlier() && slot.problem.find("newer version") != std::string::npos && slot.info.playSeconds == 10);
    // Played on with this version: it is put aside whole, and deleting what can be seen does not take it.
    CHECK(s.put("b", 40, 4) && s.slot().info.playSeconds == 40);
    std::vector<uint8_t> got;
    const std::string aside = s.folder.path + "/Rage saved game (old).dat";
    CHECK(game::readSaveFile(aside, got, s.error) && got == newer);
    CHECK(deleteSlot(s.folder.path, 0, s.error) && !s.slot().there && std::filesystem::exists(aside));
}

TEST(a_full_device_loses_no_save) {
    Saver s;
    CHECK(s.put("a", 10, 1) && s.put("b", 20, 2));
    // In the way of what is written first; the same as no room.
    std::filesystem::create_directory(s.file + ".part");
    for (int i = 0; i < 20; ++i) CHECK(!s.put("c", 30 + i, 3 + i) && !s.error.empty());
    CHECK(s.slot().info.playSeconds == 20 && !s.slot().fromEarlier() && (s.played() == std::vector<double>{20, 10}));
    std::filesystem::remove(s.file + ".part");
    CHECK(s.put("c", 60, 60) && s.slot().info.playSeconds == 60 && (s.played() == std::vector<double>{20, 10}));
    CHECK(saveFailedText("cannot write x: No space left on device").find("free space") != std::string::npos);
    CHECK(saveFailedText("cannot write x: Input/output error").find("Input/output") != std::string::npos);
}

TEST(the_game_played_last_goes_on_whatever_the_clock_says) {
    Saver s;
    CHECK(s.put("a", 10, 5000));
    s.c.setSaveFile(slotFile(s.folder.path, 1));
    CHECK(s.put("b", 10, 100));  // the clock was set back
    const SaveSlots slots = readSlots(s.folder.path);
    CHECK(latestSlot(slots) == 0 && latestSlot(slots, 1) == 1 && latestSlot(slots, 2) == 0 && latestSlot(slots, 9) == 0);
}

TEST(earlier_saves_can_be_gone_back_to) {
    Menu m;
    MenuFacts f = playing();
    f.slots[0].earlier.resize(2);
    f.earlier[0] = {{"The town", "1:00 played"}, {"The dam", "0:40 played"}};
    m.open(f, {});
    press(m, "Go back further");
    CHECK(m.page() == MenuPage::Slot);
    press(m, "The dam");
    CHECK(m.page() == MenuPage::Confirm);
    const MenuCommand c = press(m, "Go back");
    CHECK(c.kind == Do::Continue && c.slot == 0 && c.earlier == 1);
}

TEST(whoever_is_stuck_gets_back_to_where_they_came_in) {
    Folder folder;
    rig::Rig rig;
    rig.files["job/jobs/support/support_game_start"] = "{ edit = { } }";
    std::string error;
    const std::string file = slotFile(folder.path, 0);
    game::Campaign c;
    c.open(rig.assets.decls, file);
    const auto slot = [&] { return readSlots(folder.path)[0]; };
    const auto go = [&](const std::string& map) { return c.story().goTo(map, "in"), c.story().goThere() && c.write(c.pack(), error); };
    const auto save = [&] { return c.write(c.story().save(5000), error); };  // later in the level
    const auto maps = [&](const SaveSlot& s) {
        std::string all;
        for (const SaveSlot& e : s.entrances) all += (e.good ? e.info.map : "-") + " ";
        return all;
    };
    // The game has begun and is on the disk with the first save.
    CHECK(slot().entrances.empty() && save() && maps(slot()) == std::string(game::Story::kFirstMap) + " ");
    CHECK(go("game/a") && maps(slot()) == std::string("game/a ") + game::Story::kFirstMap + " ");
    c.story().give("thing/before", 1);
    CHECK(go("game/b"));
    c.story().give("thing/lost", 1);
    for (int i = 0; i < 30; ++i) CHECK(save());  // however often
    CHECK(maps(slot()) == "game/b game/a ");
    // What came with the player is there, what was found since then is not.
    CHECK(c.resume(error, slot().entrances[0].file) && c.map() == "game/b" && c.story().count("thing/before") == 1 && c.story().count("thing/lost") == 0);
    CHECK(c.entranceFiles().size() == 2 && !c.entranceFiles()[0].empty() && !c.entranceFiles()[1].empty());
    // One level further back. The last save is still of the other level, so the game itself has to say which are its own.
    const std::string b = slot().entrances[0].file;
    CHECK(c.resume(error, slot().entrances[1].file) && c.map() == "game/a" && c.story().count("thing/before") == 0);
    SaveSlot now = slot();
    CHECK(maps(now) == "game/b game/a ");
    readEntrances(now, c.story().entrances());
    CHECK(maps(now) == "game/a - ");
    // Gone back for good: whoever dies then starts from there, and the way back to where it went wrong is kept.
    CHECK(c.resume(error) && c.map() == "game/b" && c.goBack(b, error) && c.resume(error) && c.map() == "game/b" && c.story().count("thing/lost") == 0);
    CHECK(slot().earlier.size() >= 1 && c.resume(error, slot().earlier[0].file) && c.map() == "game/b" && c.story().count("thing/lost") == 1);
    CHECK(c.goBack(slot().entrances[1].file, error) && c.resume(error) && c.map() == "game/a");
    CHECK(save() && maps(slot()) == "game/a - " && go("game/c") && maps(slot()) == "game/c game/a ");
    // To another place, with all that belongs to it.
    c.setSaveFile(slotFile(folder.path, 1));
    CHECK(save());
    game::copyEntrances(file, c.saveFile(), c.story().entrances());
    CHECK(maps(readSlots(folder.path)[1]) == "game/c game/a " && maps(slot()) == "game/c game/a ");
    // A visit, such as a race, ends by itself.
    c.story().visit("game/ring", "in", {}, "game/c", "in");
    c.story().goThere();
    CHECK(c.write(c.pack(), error) && maps(readSlots(folder.path)[1]) == "game/c game/a ");
    // A new game in the first place: nothing of the old one leads into it, and nothing is lost before it is saved.
    game::Campaign other;
    other.open(rig.assets.decls, file);
    CHECK(maps(slot()) == "game/c game/a " && other.write(other.story().save(6000), error) && maps(slot()) == std::string(game::Story::kFirstMap) + " ");
    // Nothing of what is tried is kept.
    CHECK(c.entranceFiles().size() == 2 && deleteSlot(folder.path, 1, error) && deleteSlot(folder.path, 0, error));
    CHECK(std::none_of(std::filesystem::directory_iterator(folder.path), {}, [](const auto& e) { return e.path().string().find("entrance") != std::string::npos; }));
}

TEST(a_start_of_a_level_is_never_half_kept) {
    Folder folder;
    rig::Rig rig;
    rig.files["job/jobs/support/support_game_start"] = "{ edit = { } }";
    std::string error;
    const std::string file = slotFile(folder.path, 0), stem = file.substr(0, file.size() - 4);
    game::Campaign c;
    c.open(rig.assets.decls, file);
    const auto go = [&](const std::string& map) { return c.story().goTo(map, "in"), c.story().goThere() && c.write(c.pack(), error); };
    CHECK(go("game/a") && go("game/b"));
    namespace fs = std::filesystem;
    const auto is = [&](size_t n) {
        const SaveSlot s = readSlots(folder.path)[0];
        return n < s.entrances.size() && s.entrances[n].good ? s.entrances[n].info.map : std::string();
    };
    // The app ended between the two steps: the new one still has the name that it had on its way.
    fs::rename(stem + " (entrance 1).dat", stem + " (entrance new).dat");
    CHECK(is(0) == "game/b" && is(1) == "game/a");
    CHECK(go("game/c") && is(0) == "game/c" && is(1) == "game/b");
    // A damaged one is not offered, and the next one takes its place.
    fs::remove(stem + " (entrance 1).dat");  // the save itself may be the same file
    std::ofstream(stem + " (entrance 1).dat") << "half";
    CHECK(is(0).empty() && is(1) == "game/b");
    CHECK(go("game/d") && is(0) == "game/d" && is(1).empty());
    // It cannot be written now: what there is stays, and the next save makes up for it.
    fs::create_directory(stem + " (entrance new).dat");
    std::ofstream(stem + " (entrance new).dat/x") << "in the way";
    CHECK(go("game/e") && is(0).empty() && is(1) == "game/d");
    fs::remove_all(stem + " (entrance new).dat");
    CHECK(c.write(c.story().save(9), error) && is(0) == "game/e" && is(1) == "game/d");
}

TEST(a_save_can_go_to_another_slot_while_the_game_keeps_its_own) {
    // As the menu does it: the file changes hands only when the other one is on the disk.
    rig::Rig rig;
    rig.files["job/jobs/support/support_game_start"] = "{ edit = { } }";
    const Folder folder;
    std::string error;
    game::Campaign c;
    c.open(rig.assets.decls, slotFile(folder.path, 0));
    const auto map = [&](size_t slot) { const SaveSlot s = readSlots(folder.path)[slot]; return s.good ? s.info.map : std::string(); };
    c.story().goTo("game/a", "in");
    CHECK(c.story().goThere() && c.write(c.pack(), error) && map(0) == "game/a" && map(1).empty());
    c.story().goTo("game/b", "in");
    CHECK(c.story().goThere() && c.write(c.pack(), error, slotFile(folder.path, 1)));
    CHECK(map(0) == "game/a" && map(1) == "game/b" && c.saveFile() == slotFile(folder.path, 0));
    // Where it cannot be written, there is a reason, and the other one is as it was.
    CHECK(!c.write(c.pack(), error, folder.path + "/no folder/x.dat") && !error.empty() && map(0) == "game/a" && map(1) == "game/b");
    // What another game left there for a sudden end is not offered with this one. That of its own slot is the menu's to delete.
    const auto sudden = [&](int slot) { return std::filesystem::exists(game::suddenSave(slotFile(folder.path, slot))); };
    game::Campaign other;
    other.open(rig.assets.decls, slotFile(folder.path, 1));
    CHECK(other.writeSudden(other.pack(), error) && c.writeSudden(c.pack(), error) && sudden(0) && sudden(1));
    CHECK(!c.write(c.pack(), error, folder.path + "/no folder/x.dat") && sudden(0) && sudden(1));
    CHECK(c.write(c.pack(), error, slotFile(folder.path, 1)) && sudden(0) && !sudden(1));
}

TEST(the_menu_leads_out_of_where_one_is_stuck) {
    Menu m;
    MenuFacts f = playing();
    f.levelMap = "game/b", f.played = 1000;
    m.open(f, {});
    const auto offered = [&](const char* title) { return std::any_of(m.rows().begin(), m.rows().end(), [&](const MenuRow& r) { return r.title == title; }); };
    CHECK(!offered("Stuck? Back to the start of this place"));
    SaveSlot b, a;
    b.good = a.good = true, b.info.map = "game/b", b.info.playSeconds = 300, a.info.map = "game/a", a.info.playSeconds = 100;
    f.slots[0].there = f.slots[0].good = true;
    f.slots[0].entrances = {b, a};
    f.entrances[0] = {{"The town", "0:05 played"}, {"The dam", "0:01 played"}};
    m.open(f, {});
    press(m, "Stuck? Back to the start of this place");
    CHECK(m.page() == MenuPage::Confirm && m.rows()[0].title.find("The town") != std::string::npos && m.rows()[0].title.find("about 12 minutes") != std::string::npos);
    CHECK(press(m, "Cancel").kind == Do::None && m.page() == MenuPage::Game);
    press(m, "Stuck? Back to the start of this place");
    MenuCommand c = press(m, "Go back");
    CHECK(c.kind == Do::Continue && c.slot == 0 && c.entrance == 0 && c.earlier == -1);
    // One step further away, and on the page of the save.
    press(m, "Go back further");
    CHECK(!offered("It cannot be read") && !offered("Empty"));  // of a save that is all right
    CHECK(m.page() == MenuPage::Slot && find(m, "Places you entered") > 0 && m.rows()[size_t(find(m, "The dam"))].detail == "0:01 played");
    press(m, "The dam");
    c = press(m, "Go back");
    CHECK(c.kind == Do::Continue && c.entrance == 1);
    // During a race the level is another one.
    f.levelMap = "game/ring";
    m.open(f, {});
    CHECK(!offered("Stuck? Back to the start of this place") && offered("Stuck? Back to the place before"));
}

TEST(after_the_end_continue_leads_to_before_the_last_mission) {
    Folder folder;
    rig::Rig rig;
    rig.files["job/jobs/support/support_game_start"] = "{ edit = { } }";
    rig.files[std::string("job/") + game::Story::kLastJob] = "{ edit = { } }";
    std::string error;
    game::Campaign c;
    c.open(rig.assets.decls, slotFile(folder.path, 0));
    const auto slot = [&] { return readSlots(folder.path)[0]; };
    const auto go = [&](const std::string& map) { return c.story().goTo(map, "in"), c.story().goThere() && c.write(c.pack(), error); };
    CHECK(go("game/open") && go("game/last"));
    c.story().jobs().setState(game::Story::kLastJob, game::JobState::Accepted, "game/last");
    CHECK(c.write(c.story().save(5000), error) && !slot().over && !wayOn(slot()).there());
    c.story().jobs().setState(game::Story::kLastJob, game::JobState::Completed, "game/last");
    CHECK(c.write(c.story().save(6000), error) && slot().over && wayOn(slot()).entrance == 1 && slot().entrances[1].info.map == "game/open" && !slot().entrances[1].over);

    MenuFacts f;
    f.story = true;
    f.slots = readSlots(folder.path), f.slotTitle[0] = "The last room", f.entrances[0] = {{"The last place", ""}, {"The open country", "9:00 played"}};
    Menu m;
    m.open(f, {});
    CHECK(m.rows()[size_t(find(m, "Continue"))].detail == "Slot 1: the story is over. Go on before the last mission: The open country, 9:00 played");
    MenuCommand to = press(m, "See the end again");
    CHECK(to.kind == Do::Continue && to.slot == 0 && to.entrance == -1 && to.earlier == -1);
    m.open(f, {});
    to = press(m, "Continue");
    CHECK(to.kind == Do::Continue && to.slot == 0 && to.entrance == 1);
    // What it does: the end is among the earlier ones, and from now on the game is one like any other.
    CHECK(c.goBack(slot().entrances[1].file, error) && c.map() == "game/open");
    CHECK(!slot().over && slot().info.map == "game/open" && !slot().earlier.empty() && slot().earlier[0].over);

    // Without that entrance, as in an older save: the newest of the earlier ones that is elsewhere.
    SaveSlot s = f.slots[0], there, other;
    there.good = other.good = true, there.info.map = "game/last", other.info.map = "game/open";
    s.entrances.clear(), s.earlier = {there, other};
    CHECK(wayOn(s).entrance == -1 && wayOn(s).earlier == 1);
    s.earlier.pop_back();
    CHECK(!wayOn(s).there());
    f.slots[0] = s, f.earlier[0] = {{"The last place", ""}};
    m.open(f, {});
    CHECK(std::none_of(m.rows().begin(), m.rows().end(), [](const MenuRow& r) { return r.title == "See the end again"; }) && press(m, "Continue").entrance == -1);
}

TEST(an_older_version_says_that_a_save_is_from_a_newer_one) {
    Folder folder;
    rig::Rig rig;
    rig.files["job/jobs/support/support_game_start"] = "{ edit = { } }";
    std::string error;
    game::Campaign c;
    c.open(rig.assets.decls, slotFile(folder.path, 0));
    const auto slot = [&] { return readSlots(folder.path)[0]; };
    const auto saved = [&](int build) { return game::Story::setBuild(build), c.write(c.story().save(5000), error); };
    c.story().goTo("game/open", "in");
    CHECK(c.story().goThere() && saved(0));
    game::Story::setBuild(1800);
    CHECK(slot().good && !slot().newer);  // as before there was a number in it
    CHECK(saved(1801) && !slot().newer);
    game::Story::setBuild(1800);
    CHECK(slot().good && slot().newer);

    MenuFacts f;
    f.story = true, f.slots = readSlots(folder.path), f.slotTitle[0] = "The open country";
    Menu m;
    m.open(f, {});
    const MenuRow& on = m.rows()[size_t(find(m, "Continue"))];
    CHECK(on.ask.find("newer version") != std::string::npos && !on.answer.empty() && on.enabled);

    CHECK(c.resume(error) && c.map() == "game/open" && saved(1800) && !slot().newer);  // once it has been saved here
    f.slots = readSlots(folder.path);
    m.open(f, {});
    CHECK(m.rows()[size_t(find(m, "Continue"))].ask.empty());
    game::Story::setBuild(0);
    CHECK(!slot().newer);
}

TEST(who_keeps_dying_is_offered_a_way_out) {
    Deaths d;
    CHECK(!d.died("game/a", 100) && !d.died("game/a", 80) && d.died("game/a", 95));
    CHECK(!d.died("game/a", 95) && !d.died("game/a", 95) && d.died("game/a", 95));
    CHECK(!d.died("game/a", 95) && !d.died("game/a", 900) && !d.died("game/b", 905) && !d.died("game/b", 910));
    rig::Rig r;
    CHECK(r.start(""));
    r.game->placePlayer({10, 20, 0}, 0);
    game::SaveInfo to;
    to.map = "game/x";
    const std::string line = stuckLine(*r.game, to);
    CHECK(line.find("Stuck in ") == 0 && line.find(" at 10 20 ") != std::string::npos && line.find("into game/x") != std::string::npos);
}

// ---- What a level tells the menu.

TEST(a_level_tells_of_jobs_belongings_and_places) {
    rig::Rig r;
    r.files["job/jobs/support/support_game_start"] = "{ edit = { } }";
    r.files["job/jobs/first"] = "{ edit = { jobNameId = \"#str_first\"; jobSummaryId = \"#str_first_text\"; } }";
    r.files["job/jobs/second"] = "{ edit = { jobNameId = \"#str_second\"; jobSummaryId = \"#str_second_text\"; } }";
    r.files["job/jobs/switch"] = "{ edit = { jobNameId = \"#str_first\"; } }";
    r.assets.strings.load("{\n\"#str_first\" \"The first\"\n\"#str_first_text\" \"Find it.\"\n\"#str_second\" \"The second\"\n\"#str_second_text\" \"Bring it.\"\n}\n");
    game::Campaign c;
    c.open(r.assets.decls, "app_test_no_such_file");
    game::JobLog& jobs = c.story().jobs();
    const std::string map = "game/wasteland1/wasteland1";
    jobs.setState("jobs/first", game::JobState::Completed, map);
    jobs.setState("jobs/switch", game::JobState::Completed, map);
    jobs.setState("jobs/second", game::JobState::ReadyToTurnIn, map);
    game::GameOptions options;
    options.story = &c.story();
    r.assets.map = map;
    CHECK(r.start("", options));
    MenuFacts f;
    tellOfGame(f, *r.game);
    CHECK(f.mission && f.campaign && f.map);
    CHECK(f.journal.jobs.size() == 2);
    if (f.journal.jobs.size() == 2) {
        CHECK(f.journal.jobs[0].title == "The second" && f.journal.jobs[0].text == "Bring it." && f.journal.jobs[0].state == JournalJob::State::HandIn);
        CHECK(f.journal.jobs[1].title == "The first" && f.journal.jobs[1].state == JournalJob::State::Done);
    }
    const MapMarks m = readMarks(*r.game);
    CHECK(m.known && !m.goal && !m.car && m.way.empty());
    CHECK_NEAR(m.player.x, r.game->playerFeet().x, 1e-3);
    CHECK(playedFor(3725) == "1:02 played" && playedFor(-5) == "0:00 played" && playedFor(NAN) == "0:00 played");
}

// ---- Before there is a game.

TEST(the_offer_to_copy_tells_what_it_takes) {
    CopyFacts f;
    f.all = 14'500'000'000, f.first = 9'200'000'000, f.room = 60'000'000'000, f.bytesPerSecond = 35e6;
    CopyOffer o = copyOffer(f);
    CHECK(o.everything && o.first && !o.firstIsBest && o.body.find("stops after the first") != std::string::npos);
    CHECK(o.body.find("9.2 GB, about 5 minutes") != std::string::npos && o.body.find("14.5 GB, about 7 minutes") != std::string::npos && o.body.find("60.0 GB") != std::string::npos);
    // A device that gives an app little memory: said before anything is copied, and it can be tried all the same.
    for (const uint64_t memory : {uint64_t(0), kMemoryNeeded, uint64_t(1'400'000'000)}) f.memory = memory, CHECK(copyOffer(f).body == o.body);
    f.memory = 1'000'000'000;
    CHECK(copyOffer(f).everything && copyOffer(f).body.find("This iPhone may be too small for the game") == 0 && copyOffer(f).body.find("1.0 GB of memory") != std::string::npos);
    f.memory = 0;
    // Room for the first part only.
    f.room = 10'000'000'000;
    o = copyOffer(f);
    CHECK(!o.everything && o.first && o.firstIsBest && o.body.find("not enough space for everything") != std::string::npos);
    // For nothing at all: how much has to go.
    f.room = 4'000'000'000;
    o = copyOffer(f);
    CHECK(!o.everything && !o.first && o.title == "Not enough free space" && o.body.find("free up 5.5 GB more") != std::string::npos);
    // After the first part.
    f.first = 0, f.all = 5'300'000'000, f.room = 60'000'000'000, f.bytesPerSecond = 0, f.languages.clear();
    f.missing.assign(11, "virtualtextures/a.pages");
    o = copyOffer(f);
    CHECK(o.everything && !o.first && !o.firstIsBest && o.body.find("The rest of the game: 5.3 GB.") != std::string::npos);
    CHECK(o.body.find("depends on") != std::string::npos && o.body.find("no voices") != std::string::npos && o.body.find("and 3 more") != std::string::npos);
    f.all = 0;
    o = copyOffer(f);
    CHECK(!o.everything && !o.first && o.title == "This copy of the game is not complete");
    f.missing.clear();
    CHECK(copyOffer(f).title == "Everything is already here");
    f.languages = {"german", "polish"};
    CHECK(copyOffer(f).body.find("people speak German") != std::string::npos);
    f.languages = {"english", "german"};
    CHECK(copyOffer(f).body.find("speak") == std::string::npos);
}

TEST(the_language_can_be_chosen_if_there_are_several) {
    Menu m;
    MenuFacts f = playing();
    for (const std::vector<std::string>& one : {std::vector<std::string>{}, {"english"}, {"german"}}) {
        f.languages = one;
        m.open(f, {}, MenuPage::Sound);
        for (const MenuRow& r : m.rows()) CHECK(r.title != "Game language");
    }
    f.languages = {"english", "german", "polish"};
    m.open(f, {}, MenuPage::Sound);
    const auto value = [&] { return m.rows()[size_t(find(m, "Game language"))].value; };
    CHECK(value() == "English");
    press(m, "Game language");
    CHECK(value() == "German" && voiceLanguages()[size_t(m.settings().language)] == "german" && Settings::parse(m.settings().text()).language == m.settings().language);
    press(m, "Game language");
    CHECK(value() == "Polish");
    press(m, "Game language");
    CHECK(value() == "English");
}

TEST(sizes_and_times_are_said_roughly) {
    CHECK(sizeText(0) == "1 MB" && sizeText(34'800'000) == "35 MB" && sizeText(1'208'000'000) == "1.2 GB");
    CHECK(roughTime(5) == "less than a minute" && roughTime(59) == "about a minute" && roughTime(61) == "about 2 minutes" && roughTime(23 * 60) == "about 25 minutes");
    CHECK(roughTime(3600) == "about an hour" && roughTime(95 * 60) == "about 1½ hours" && roughTime(3 * 3600) == "about 3 hours" && roughTime(1e12) == "several days" && roughTime(NAN) == "several days");
    CHECK(addFilesText("iPad").find("into this iPad.") != std::string::npos);
}

// ---- The menu.

TEST(what_was_not_copied_can_be_copied_later) {
    Menu m;
    MenuFacts f = playing();
    m.open(f, {});
    for (const MenuRow& r : m.rows()) CHECK(r.title != "Copy more of the game");
    f.levels = {"Well", "Town"};
    f.notHere = {{"Well", "virtualtextures/well.pages", "game/wasteland1/well", true, true}, {"Subway Town", "virtualtextures/subway_town.pages", "game/wasteland2/subway_town"},
                 {"A part of Town", "virtualtextures/a_terrain.pages", "", false, false, false, "That part is gray"}};
    m.update(f);
    CHECK(m.rows()[size_t(find(m, "Copy more of the game"))].detail.find("2 places are") == 0);
    f.notHere[1].wanted = true;
    m.update(f);
    CHECK(m.rows()[size_t(find(m, "Copy more of the game"))].detail.find("Subway Town") != std::string::npos);
    press(m, "Copy more of the game");
    CHECK(find(m, "Your job leads there") < find(m, "Subway Town") && find(m, "Subway Town") < find(m, "Well") && find(m, "Well") < find(m, "A part of Town"));
    CHECK(m.rows()[size_t(find(m, "Well"))].detail.find("Only part of this file") != std::string::npos);
    CHECK(m.rows()[size_t(find(m, "Subway Town"))].detail == "virtualtextures/subway_town.pages");
    CHECK(press(m, "Choose the game's folder").kind == Do::CopyMore);
    f.canSave = false;  // what was played since the last save would be gone
    m.update(f);
    CHECK(!m.rows()[size_t(find(m, "Choose the game's folder"))].enabled);
}

TEST(the_places_that_are_missing_are_those_of_the_story) {
    const auto file = [](const std::string& path, bool there, std::vector<std::string> levels) {
        InstallationFile f;
        f.path = path, f.there = there, f.levels = std::move(levels);
        return f;
    };
    Installation here;
    here.files = {file("base/gameresources.resources", true, {}), file("base/english.streamed", false, {}), file("virtualtextures/wellspring.pages", false, {"game/wasteland1/wellspring"}),
                  file("virtualtextures/subway_town.pages", false, {"game/wasteland2/subway_town"}), file("virtualtextures/a_terrain.pages", false, {"game/wasteland1/wasteland1"}),
                  file("virtualtextures/moon.pages", false, {"game/moon/moon"}), file("virtualtextures/wasteland1.pages", true, {"game/wasteland1/wasteland1"})};
    here.files[2].partly = true;
    const std::vector<MenuFacts::Place> p = missingPlaces(here);
    CHECK(p.size() == 4);
    if (p.size() != 4) return;
    CHECK(levelTitle("game/wasteland1/deadcity1") == "Dead City 1" && levelTitle("game/wasteland1/bash_tv_entrance") == "Bash TV Entrance" && levelTitle("game/wasteland1/rcbombbase") == "RC Bomb Base");
    CHECK(levelTitle("game/wasteland2/mutantcave") == "Mutant Cave" && levelTitle("game/wasteland2/authority_base") == "Authority Base" && levelTitle("dusty8") == "Dusty 8");
    CHECK(p[0].title == "Wellspring" && p[0].first && p[0].partly && p[0].file == "virtualtextures/wellspring.pages");
    CHECK(p[1].title == "Subway Town" && !p[1].first);
    CHECK(p[2].map.empty() && p[2].title == "Voices" && p[3].title == "Part of Wasteland 1" && !p[3].without.empty());
}

TEST(half_a_copy_is_told_in_words) {
    const std::string s = unreadableText("/private/var/x/Rage", "/private/var/x/Rage/base/gameresources.resources: directory is outside the file", true);
    CHECK(s.find("/private") == std::string::npos && s.find("base/gameresources.resources") != std::string::npos && s.find("the copy stopped too early") != std::string::npos);
    CHECK(unreadableText("/x", "/x/base/a: b", false).find("Verify integrity") != std::string::npos);
    CHECK(nothingInItText().find("“base”") != std::string::npos);
    CHECK(unreadableText("/x", "/x/base/a: not a resource archive", false).find("PlayStation") != std::string::npos && unreadableText("/x", "/x/base/a: not a resource archive", true).find("copies the damaged file again") != std::string::npos);
    CopyFacts f;
    f.all = 9'000'000'000, f.room = 60'000'000'000, f.files = 54;
    f.missing = {"virtualtextures/sewer_level_02.pages"};
    CopyOffer o = copyOffer(f);
    CHECK(o.whole && o.title == "Copy your game?" && o.body.find("sewers") != std::string::npos);
    f.missing.push_back("virtualtextures/well.pages"), f.partly = {"virtualtextures/well.pages"};
    o = copyOffer(f);
    CHECK(!o.whole && o.everything && o.title.find("not complete") != std::string::npos && o.body.find("1 of the 54 files") == 0 && o.body.find("well.pages (only a part of it)") != std::string::npos);
}

// Each says what to do now, and that nothing is lost.
TEST(a_copy_that_broke_off_says_what_to_do) {
    const std::string read = "virtualtextures/full.pages cannot be read to its end";
    CHECK(copyEnd(read, true) == CopyEnd::Unreadable && copyEnd(read, false) == CopyEnd::OutOfReach);
    CHECK(copyEnd("a.pages was not copied right, and has to be read again from its beginning", true) == CopyEnd::Unreadable && copyEnd("the zip file: it could not be opened", true) == CopyEnd::Unreadable);
    // What comes first is this device: the drive may have been pulled out since.
    for (const char* full : {"a.pages cannot be written; is the disk full?", "a.pages cannot be written: the disk is almost full", "there is not enough free space: 3 MB more are needed", "the zip file: its files could not be written; is the device full?"})
        CHECK(copyEnd(full, true) == CopyEnd::Full && copyEnd(full, false) == CopyEnd::Full);
    CHECK(copyEnd("the zip file: it is damaged; make it or download it again", true) == CopyEnd::DamagedZip && copyEnd("a.pages was not copied, as asked", true) == CopyEnd::Other && copyEnd("", true) == CopyEnd::Other);
    for (const char* error : {"a.pages cannot be read", "a.pages cannot be written; is the disk full?", "it is damaged", "something", ""})
        for (const bool reachable : {true, false}) {
            const std::string s = copyFailedText(error, reachable, "iPad");
            CHECK(s.find("“Try again”") != std::string::npos && s.find("stays") != std::string::npos && s.size() < 520 && s.back() == '.');
        }
    CHECK(copyFailedText("a.pages cannot be written; is the disk full?", true, "iPad").find("iPad Storage") != std::string::npos);
    CHECK(noAnswerText(25).find("25 seconds") != std::string::npos && zipFailedText("a.zip", "it is damaged; make it or download it again").find("same place") != std::string::npos);
}

TEST(other_ways_to_bring_the_game_are_told_in_words) {
    CopyFacts f;
    f.zip = true, f.all = f.first = 15'000'000'000, f.room = 60'000'000'000, f.bytesPerSecond = 35e6;
    CopyOffer o = copyOffer(f);
    CHECK(o.everything && !o.first && o.whole && o.title == "Unpack your game?" && o.body.find("Unpacked: 15.0 GB, about 8 minutes") != std::string::npos);
    f.room = 1'000'000'000;
    o = copyOffer(f);
    CHECK(!o.everything && o.title == "Not enough free space" && o.body.find("free up 14.3 GB more") != std::string::npos);
    CHECK(o.body.find("move it to a drive") != std::string::npos);
    CHECK(o.body.find("in a zip file") != std::string::npos && o.body.find("“Recently Deleted”") != std::string::npos);
    f.zips = 3, f.room = 60'000'000'000;
    CHECK(copyOffer(f).body.find("in 3 zip files") != std::string::npos && copyOffer(f).body.find("delete the zips") != std::string::npos);
    f.zips = 1;
    // One of several, or one beside them that is of no use.
    f.room = 60'000'000'000, f.missing = {"base/gameresources.resources"};
    o = copyOffer(f);
    CHECK(o.everything && !o.whole && o.title == "The main part of the game is missing" && o.body.find("several zips") < o.body.find("Unpacked:") && o.body.find("Steam") == std::string::npos);
    f.missing.clear(), f.useless = {{"b.zip", "it is not complete"}};
    o = copyOffer(f);
    CHECK(o.everything && !o.whole && o.title == "Unpack your game?" && o.body.find("“b.zip” cannot be used: it is not complete. If the game is in it, put a good one there first, then check again.\n\nUnpacked: 15.0 GB") == 0 && o.body.size() < 330 && o.body.find("do not lock") != std::string::npos);
    CHECK(uselessZipsText({{"a.zip", "x"}, {"b.zip", "x"}, {"c.zip", "x"}, {"d.zip", "x"}, {"e.zip", "x"}}).find("And 2 more.") != std::string::npos);
    // Only the half of the folders, or the files in the wrong one.
    f = CopyFacts();
    f.all = f.first = 2'400'000'000, f.room = 60'000'000'000, f.files = 54, f.noPictures = true;
    f.missing.assign(50, "virtualtextures/a.pages");
    o = copyOffer(f);
    CHECK(!o.whole && o.everything && o.body.find("“virtualtextures” is missing") != std::string::npos && o.body.find("a.pages") == std::string::npos);
    f.stray = "base";
    CHECK(copyOffer(f).body.find("in the folder “base”") != std::string::npos && picturesText("base", true).find("Files app") != std::string::npos);
    CHECK(notLoadedText(1, 0).find("1 file of the game is not") == 0 && notLoadedText(12, 9'000'000'000).find("9.0 GB in all") != std::string::npos);
    CHECK(zipFailedText("a.zip", "there is not enough free space on this device").find("on a drive") != std::string::npos && zipFailedText("a.zip", "it is damaged").find("drive") == std::string::npos);
    CHECK(zipDoneText(1, "a.zip", 12'000'000'000, 0).find("12.0 GB") != std::string::npos && zipDoneText(1, "a.zip", 1, 0).find("did not unpack") == std::string::npos && zipDoneText(1, "a.zip", 1, 1).find("1 file in it") != std::string::npos && zipDoneText(1, "a.zip", 1, 20).find("20 files in it") != std::string::npos && zipDoneText(13, "", 1, 20).find("13 zip files are still") != std::string::npos && !otherEditionText().empty() && arrivingText(3'400'000'000).find("3.4 GB so far") == 0);
}

TEST(every_wrong_folder_gets_a_sentence_that_helps) {
    using K = WrongFolder::Kind;
    CHECK(wrongFolderText({}, true).empty());
    for (int k = int(K::Nothing) + 1; k <= int(K::OtherGame); ++k)
        for (const bool ours : {true, false}) {
            const std::string s = wrongFolderText({K(k), "a file"}, ours);
            CHECK(s.size() > 80 && s.size() < 520 && s.back() == '.' && nameOf(K(k))[0] != 0);
        }
    CHECK(notHereTitle({K::HalfZip, "a.zip"}) == "The zip file is not complete" && notHereTitle({K::Zip, "a.zip"}) != notHereTitle({K::Zip, "a.zip", "x"}) && notHereTitle({K::Disc, "a.iso"}) == "The game is not here yet");
    CHECK(wrongFolderText({K::Zip, "a.zip", "it is locked with a password"}, true).find("it is locked with a password.") != std::string::npos);
    CHECK(wrongFolderText({K::Installer, "Setup.exe"}, false).find("“Setup.exe” is a program") == 0);
}

TEST(menu_resumes_and_goes_back) {
    Menu m;
    m.open(playing(), {});
    CHECK(m.isOpen() && m.page() == MenuPage::Game && m.rows()[size_t(m.focus())].title == "Resume" && m.tabs().size() == 5);
    CHECK(press(m, "Saved games").kind == Do::None && m.page() == MenuPage::Slots && m.canGoBack());
    CHECK(m.back().kind == Do::None && m.page() == MenuPage::Game && m.rows()[size_t(m.focus())].title == "Saved games");
    CHECK(m.back().kind == Do::Resume && !m.isOpen());
    CHECK(m.key(MenuKey::Accept).kind == Do::None);
    m.open(playing(), {});
    CHECK(m.key(MenuKey::Accept).kind == Do::Resume && !m.isOpen());
}

TEST(a_race_can_be_left_from_the_menu) {
    Menu m;
    MenuFacts f = playing();
    m.open(f, {});
    for (const MenuRow& r : m.rows()) CHECK(r.title.find("race") == std::string::npos);
    f.race = true;
    m.update(f);
    CHECK(press(m, "Start the race over").kind == Do::RaceAgain);
    CHECK(press(m, "Leave the race").kind == Do::None && m.page() == MenuPage::Confirm);
    CHECK(press(m, "Leave").kind == Do::LeaveRace);
}

TEST(menu_says_what_paused_the_game) {
    MenuFacts f = playing();
    Menu m;
    m.open(f, {});
    CHECK(m.rows()[0].title == "Resume" && m.rows()[0].detail == "Next: " + f.journal.next && !f.journal.next.empty());
    f.paused = Pause::Controller;  // told of only after the menu came
    m.update(f);
    CHECK(m.rows()[0].title == "Resume" && m.rows()[0].detail == "Paused: controller disconnected");
}

// The app has a name of its own, and its folder in Files that name: every sentence that leads there says it.
TEST(ways_to_the_files_name_the_app) {
    const std::string way = "On My iPad, then " + std::string(kAppName);
    std::string all;
    for (const GuidePart& p : gettingStarted("iPad")) all += p.text + "\n";
    CHECK(all.find(way) != std::string::npos && all.find("onto " + std::string(kAppName)) != std::string::npos);
    MenuFacts f = playing();
    f.device = "iPad", f.notHere = {{"A place", "a.pages", "game/a"}};
    Menu m;
    m.open(f, {}, MenuPage::NotHere);
    bool said = false;
    for (const MenuRow& r : m.rows()) said |= r.detail.find(way) != std::string::npos;
    CHECK(said);
}

TEST(start_menu_goes_on_with_the_latest_game) {
    MenuFacts f = playing();
    f.playing = f.mission = f.campaign = f.map = false;
    Menu m;
    m.open(f, {});
    CHECK(m.tabs().size() == 2 && m.title() == kAppName);
    CHECK(m.back().kind == Do::None && m.isOpen());  // nothing behind it
    CHECK(m.key(MenuKey::Close).kind == Do::None && m.isOpen());
    const MenuCommand c = m.key(MenuKey::Accept);
    CHECK(c.kind == Do::Continue && c.slot == 2);
    // Without a saved game or the files for it.
    f.slots = {};
    m.open(f, {});
    CHECK(m.rows()[size_t(m.focus())].title == "New game" && m.rows()[size_t(m.focus())].primary);
    f.story = false;
    m.open(f, {});
    CHECK(m.rows()[size_t(m.focus())].title == "Choose a place");
}

TEST(a_new_game_asks_before_it_takes_a_place) {
    Menu m;
    m.open(playing(), {});
    press(m, "New game");
    press(m, "Slot 2");
    CHECK(m.page() == MenuPage::NewDifficulty && m.rows()[size_t(m.focus())].title == "Normal");
    CHECK(m.settings().opening && press(m, "Play the opening").kind == Do::Settings && !m.settings().opening);
    CHECK(m.page() == MenuPage::NewDifficulty && !Settings::parse(m.settings().text()).opening && Settings::parse("difficulty 100").opening);
    MenuCommand c = press(m, "Hard");
    CHECK(c.kind == Do::NewGame && c.slot == 1 && m.settings().difficulty == 2 && !m.settings().opening);

    m.open(playing(), {});
    press(m, "New game");
    press(m, "Slot 3");
    CHECK(press(m, "Nightmare").kind == Do::None && m.page() == MenuPage::Confirm);
    CHECK(m.rows()[size_t(m.focus())].title == "Cancel" && m.settings().difficulty == 1);
    m.key(MenuKey::Accept);
    CHECK(m.page() == MenuPage::NewDifficulty && m.settings().difficulty == 1);
    press(m, "Nightmare");
    m.key(MenuKey::Up);
    c = m.key(MenuKey::Accept);
    CHECK(c.kind == Do::NewGame && c.slot == 2 && m.settings().difficulty == 3);
}

TEST(slots_load_save_and_delete) {
    Menu m;
    MenuFacts f = playing();
    m.open(f, {});
    press(m, "Saved games");
    CHECK(m.rows()[0].value == "Playing" && m.rows()[1].detail == "Empty");
    press(m, "Slot 3");
    CHECK(press(m, "Play this one").kind == Do::None && m.page() == MenuPage::Confirm);
    CHECK(press(m, "Play it").kind == Do::Continue && m.page() == MenuPage::Slot);
    press(m, "Save the game here");
    MenuCommand c = press(m, "Save");
    CHECK(c.kind == Do::SaveTo && c.slot == 2);
    press(m, "Delete");
    CHECK(m.rows()[1].danger);
    c = press(m, "Delete");
    CHECK(c.kind == Do::Delete && c.slot == 2);
    m.back();
    press(m, "Slot 2");
    CHECK(!m.rows()[size_t(find(m, "Play this one"))].enabled && !m.rows()[size_t(find(m, "Delete"))].enabled);
    CHECK(press(m, "Play this one").kind == Do::None && m.page() == MenuPage::Slot);
    CHECK(press(m, "Save the game here").kind == Do::SaveTo);  // nothing to lose there
    m.back();
    press(m, "Slot 1");
    CHECK(!m.rows()[size_t(find(m, "Delete"))].enabled);  // it is played
    CHECK(press(m, "Save the game here").kind == Do::SaveNow);
    const auto said = [&] { return m.rows()[size_t(find(m, "Save the game here"))].value; };
    f.justSaved = true, f.savingTo = 0;
    m.update(f);
    CHECK(said() == "Saving");
    f.savingTo = -1;
    m.update(f);
    CHECK(said() == "Saved");
    f.canSave = false;
    m.update(f);
    CHECK(m.page() == MenuPage::Slot && press(m, "Save the game here").kind == Do::None);
}

TEST(settings_change_by_touch_and_by_controller) {
    Menu m;
    m.open(playing(), {}, MenuPage::Settings);
    CHECK(m.tab() == 4);
    press(m, "Controls");
    const int look = find(m, "Look speed");
    CHECK(m.slide(look, 1).kind == Do::Settings);
    CHECK_NEAR(m.settings().touchSpeed, Settings::kFastest, 1e-5);
    CHECK(m.slide(look, 1).kind == Do::None);
    CHECK(m.key(MenuKey::Right).kind == Do::None);
    CHECK(m.key(MenuKey::Left).kind == Do::Settings);
    CHECK_NEAR(m.settings().touchSpeed, Settings::kFastest - 0.05f, 1e-5);
    CHECK(press(m, "Left-handed").kind == Do::Settings && m.settings().leftHanded);
    CHECK(m.key(MenuKey::Right).kind == Do::None && m.key(MenuKey::Left).kind == Do::Settings && !m.settings().leftHanded);
    const int assist = find(m, "Aim assist");
    CHECK(m.press(assist).kind == Do::Settings && m.settings().assist == Assist::Strong);
    CHECK(m.press(assist).kind == Do::Settings && m.settings().assist == Assist::Off);  // around
    CHECK(m.step(assist, -1).kind == Do::None);
    m.back();
    press(m, "Graphics");
    CHECK(press(m, "Frames per second").kind == Do::Settings && m.settings().framesPerSecond == 30);
    CHECK(press(m, "Visual effects").kind == Do::Settings && m.settings().detail == Detail::Low);  // from High, around
    m.back();
    press(m, "Difficulty");
    CHECK(press(m, "Easy").kind == Do::Settings && m.settings().difficulty == 0);
    // A slider in all its steps, there and back.
    m.back();
    press(m, "Sound and text");
    int steps = 0;
    while (m.step(0, -1).kind == Do::Settings) ++steps;
    CHECK(steps == 20 && m.settings().music == 0);
    while (m.step(0, 1).kind == Do::Settings) --steps;
    CHECK(steps == 0 && m.settings().music == 1);
}

TEST(a_display_that_can_do_more_offers_more) {
    Menu m;
    MenuFacts f = playing();
    Settings s;
    s.framesPerSecond = 120;  // from another device
    m.open(f, s, MenuPage::Picture);
    CHECK(m.rows()[size_t(find(m, "Frames per second"))].value == "60");
    f.displayRate = 120;
    m.open(f, s, MenuPage::Picture);
    CHECK(m.rows()[size_t(find(m, "Frames per second"))].value == "120");
}

// Who passes on the app has to pass on these notices with it.
TEST(notices_of_others_are_in_the_app) {
    const auto words = [](std::string_view s) {
        std::string all = " ";
        for (const char c : s)
            if (std::isalnum(uint8_t(c))) all += char(std::tolower(uint8_t(c)));
            else if (all.back() != ' ') all += ' ';
        return all;
    };
    const auto read = [](const char* name) {
        std::ifstream in(std::string(RAGE_SOURCE_DIR) + "/" + name);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    CHECK(!read("THIRD_PARTY.md").empty() && noticesFile() == read("THIRD_PARTY.md"));
    MenuFacts f = playing();
    Menu m;
    m.open(f, {}, MenuPage::Help);
    press(m, "Notices");
    CHECK(m.page() == MenuPage::Notices && m.title() == "Notices" && !m.rows()[0].focusable());
    std::string page;
    for (const MenuRow& r : m.rows()) {
        CHECK(!r.title.empty() && r.title.size() < 1000 && r.title[0] != '#');
        page += r.title + "\n";
    }
    const std::string said = words(page);
    // As the sources have them, from the first word to the last.
    const auto has = [&](const std::string& source, const char* from, const char* to) {
        const size_t i = source.find(from), n = i == source.npos ? i : source.find(to, i);
        CHECK(n != source.npos && n > i + 1000);
        return n != source.npos && said.find(words(source.substr(i, n - i))) != said.npos;
    };
    CHECK(has(read("engine/formats/vt.cpp"), "Copyright (c) Microsoft", "#include"));
    CHECK(has(read("engine/render/preview/third_party/stb_image_write.h"), "Copyright (c) 2017", "-----"));
    for (const char* who : {"id Software", "Bethesda Softworks", "ZeniMax Media", "Microsoft", "none of them endorses it", "trademark of its owner", "your own copy"}) CHECK(page.find(who) != page.npos);
    CHECK(page.find("This file") == page.npos);
}

TEST(news_are_short_and_told_once) {
    CHECK(!news().empty() && !newsKey().empty());
    for (size_t i = 0; i < news().size(); ++i) {
        const News& n = news()[i];
        CHECK(!n.date.empty() && !n.lines.empty() && n.lines.size() <= 5);
        CHECK(i == 0 || (n.build > 0 && (i == 1 || n.build < news()[i - 1].build)));
        for (const std::string& line : n.lines) CHECK(line.size() < 120 && line.back() == '.');
    }
    const auto told = [](const Menu& m) { return std::any_of(m.rows().begin(), m.rows().end(), [](const MenuRow& r) { return r.title == "New in this version"; }); };
    Menu m;
    MenuFacts f;
    m.open(f, {});
    CHECK(!told(m));
    f.news = true;
    m.open(f, {});
    CHECK(told(m) && press(m, "New in this version").kind == Do::NewsRead && m.page() == MenuPage::News);
    f.news = false;
    m.update(f);
    CHECK(m.page() == MenuPage::News);
    m.key(MenuKey::Back);
    CHECK(m.page() == MenuPage::Game && !told(m));
    // Not in the middle of a game, but always with the help.
    f = playing(), f.news = true;
    m.open(f, {});
    CHECK(!told(m));
    m.open(f, {}, MenuPage::Help);
    CHECK(told(m));
}

TEST(the_version_is_at_the_top_of_the_help) {
    Menu m;
    MenuFacts f = playing();
    m.open(f, {}, MenuPage::Help);
    CHECK(m.rows()[0].command.kind != Do::CopyVersion);
    f.version = "Version 0.1 (431), 27 Dec 2026, 3a4a8de";
    m.open(f, {}, MenuPage::Help);
    CHECK(m.rows()[0].title == f.version && m.rows()[0].detail == "Copy it");
    CHECK(press(m, f.version).kind == Do::CopyVersion && m.page() == MenuPage::Help);
    f.copied = true;
    m.update(f);
    CHECK(m.rows()[0].detail == "Copied");
}

TEST(feedback_says_what_is_needed_and_not_who) {
    FeedbackFacts f;
    f.words = "The door stays shut";
    f.about = "Version 1, iPhone15,2, iOS 26.0";
    f.log = "  1.0  Loading\n  2.0  /private/var/mobile/Shared/Ann Example's Mac/RAGE/base/game.pages cannot be read\n";
    f.missing = {"virtualtextures/pit.pages"};
    f.settings.invertLook = true;
    f.running = "Mostly 60 frames a second.", f.speeds = {"A town: 25 ms"};
    const std::string t = feedbackText(f);
    CHECK(t.find("How it runs: Mostly 60 frames a second.\n") != std::string::npos);
    CHECK(t.find("\nSpeed and memory, place by place:\n  A town: 25 ms\n") != std::string::npos && t.find("the time before") == std::string::npos);
    const auto has = [&](const char* s) { return t.find(s) != std::string::npos; };
    CHECK(has("The door stays shut") && has("iPhone15,2") && has("Place: no level") && has("virtualtextures/pit.pages") && has("  1.0  Loading\n"));
    CHECK(has("…/game.pages cannot be read") && !has("Ann") && !has("/private"));
    CHECK(has("Settings: ") && !has("as usual"));
    f.settings = {}, f.words = {}, f.place = "A town";
    CHECK(feedbackText(f).find("Settings: as usual") != std::string::npos && feedbackText(f).find("(nothing written)") != std::string::npos && feedbackText(f).find("Place: A town") != std::string::npos);
}

TEST(a_report_is_ready_to_paste) {
    FeedbackFacts f;
    f.about = "Version 1, iPhone15,2, iOS 26.0", f.heat = "serious", f.difficulty = "Hard";
    f.place = "A town (game/town, story)", f.where = "1 2 3, facing 90";
    f.lastEnd = "It crashed.";
    f.doings = {"9 s ago: jumps", "2 s ago: opens ~/Documents/Ann's/x"}, f.doingsThen = {"0 s ago: fires"};
    for (int i = 0; i < 100; ++i) f.log += "line " + std::to_string(i) + " of /Volumes/Ann Example/holiday.zip\n";
    std::string t = reportText(f);
    size_t at = 0;
    // In the order in which it is read.
    for (const char* s : {"1. Where were you?\n\n", "2. What happened?\n\n", "3. What did you expect?\n\n", "```\nApp and device: Version 1, iPhone15,2", "Heat: serious\n", "Place: A town", "Position: 1 2 3", "Difficulty: Hard\n",
                          "Last time: It crashed.\n", "\nThe last half minute:\n  9 s ago: jumps\n  2 s ago: opens …\n", "before the app ended last time:\n  0 s ago: fires\n", "The log, the newest at the end\nline 0 of …\n", "line 99 of …\n```\n"}) {
        const size_t found = t.find(s, at);
        CHECK(found != std::string::npos);
        if (found != std::string::npos) at = found;
    }
    CHECK(t.find("Ann") == std::string::npos && t.find("holiday") == std::string::npos && t.find("left out") == std::string::npos);
    // Too long for one message: the oldest of the log goes, whole lines of it.
    f.log.clear();
    for (int i = 0; i < 20000; ++i) f.log += "line " + std::to_string(i) + "\n";
    t = reportText(f);
    CHECK(t.size() <= kMostReport && t.size() > kMostReport - 20);
    CHECK(t.find("(older lines are left out)\nline ") != std::string::npos && t.find("line 19999\n```\n") != std::string::npos && t.find("line 5\n") == std::string::npos);
    f.log = std::string(2 * kMostReport, 'x');
    CHECK(reportText(f).size() <= kMostReport);
    CHECK(feedbackText(f).size() > 2 * kMostReport && feedbackText(f).find("9 s ago: jumps") != std::string::npos);
}

// The app can only copy text that is text. One bad letter must not cost the whole report.
TEST(a_report_survives_damaged_text) {
    FeedbackFacts f;
    f.about = "Version 1", f.next = "Go to \xe9 the \xe2\x80\x9cplace\xe2\x80\x9d", f.doingsThen = {"0 s ago: \xe2\x80"};
    f.log = std::string("\x80 half a letter\nsome", 20) + '\0' + std::string("thing\n\xed\xa0\x80 \xc0\xaf \xf5\x80\x80\x80 \xf0\x9f\x98\x80\nthe last line\n");
    for (const std::string& t : {reportText(f), feedbackText(f)}) {
        const auto has = [&](const char* s) { return t.find(s) != std::string::npos; };
        CHECK(has("Go to ? the \xe2\x80\x9cplace\xe2\x80\x9d") && has("0 s ago: ?") && has("? half a letter\nsome?thing\n") && has("\xf0\x9f\x98\x80\nthe last line\n"));
        CHECK(!has("\xed\xa0\x80") && !has("\xc0") && !has("\xf5") && t.find('\0') == std::string::npos);
    }
}

TEST(a_report_is_offered_once_for_each_end) {
    const std::string a = endKey("Version 1", "It crashed. Level: A town. After 12 s, 900 MB used."), b = endKey("Version 1", "It crashed. Level: A town. After 340 s, 1200 MB used.");
    CHECK(a == b && a != endKey("Version 1", "It crashed. Level: A cave. After 12 s, 900 MB used.") && a != endKey("Version 2", "It crashed. Level: A town. After 12 s, 900 MB used."));
    Menu m;
    MenuFacts f = playing();
    f.playing = f.mission = f.campaign = false;
    f.notice = endedText();
    m.open(f, {});
    // What most came for stays the first.
    CHECK(m.rows()[0].title == "Continue" && m.rows()[1].title == endedText() && m.rows()[2].title == "Copy a report" && m.rows()[2].value.empty());
    CHECK(m.press(2).kind == Do::CopyReport && m.page() == MenuPage::Game);
    f.reportCopied = true;
    m.update(f);
    CHECK(m.rows()[2].value == "Copied" && m.rows()[2].detail.find("paste it") != std::string::npos);
    f.playing = true;
    m.open(f, {});
    for (const MenuRow& r : m.rows()) CHECK(r.title != "Copy a report");
    m.open(f, {}, MenuPage::Help);
    const int at = find(m, "Copy a report");
    CHECK(at > 1 && at < 5 && m.rows()[size_t(at - 1)].detail == "Where were you? What happened? What did you expect?");
    CHECK(m.press(at).kind == Do::CopyReport);
}

TEST(doings_tell_the_last_half_minute) {
    Doings d;
    game::HudState h;
    game::GameInput in;
    Vec3 at{10, 20, 30};
    h.weapon = "Pistol";
    using Lines = std::vector<std::string>;
    CHECK(d.look(h, in, at, 0.1f) == Lines({"at 10 20 30"}));
    in.fire = true;
    CHECK(d.look(h, in, at, 0.1f) == Lines({"fires \"Pistol\""}));
    CHECK(d.look(h, in, at, 0.1f).empty());  // held
    in = {}, in.use = true;
    CHECK(d.look(h, in, at, 0.1f) == Lines({"presses use, with nothing there"}));
    in = {}, h.prompt = "Open";
    CHECK(d.look(h, in, at, 0.1f).empty());
    in.use = true;
    CHECK(d.look(h, in, at, 0.1f) == Lines({"presses use: \"Open\""}));
    in = {}, h.driving = true;
    CHECK(d.look(h, in, at, 0.1f) == Lines({"gets into a vehicle"}));
    // Small harm adds up, and is told once.
    h.health = 95;
    CHECK(d.look(h, in, at, 0.1f).empty());
    h.health = 88;
    CHECK(d.look(h, in, at, 0.1f) == Lines({"is hurt, health 88"}));
    h.health = 100;
    CHECK(d.look(h, in, at, 0.1f).empty());
    h.health = 0, h.dead = true, h.kills = 2;
    CHECK(d.look(h, in, at, 0.1f) == Lines({"2 enemies fall", "dies"}));
    h.health = 100, h.dead = false, h.objective = "Go there";
    CHECK(d.look(h, in, at, 0.1f) == Lines({"is up again", "new goal: \"Go there\""}));
    // A clock in it must not push out everything else.
    size_t told = 0;
    for (int i = 0; i < 200; ++i) h.objective = "Lap 1   0:" + std::to_string(100 + i), told += d.look(h, in, at, 0.1f).size();
    CHECK(told >= 3 && told <= 5);
    h.objective = "Lap 1   the last one";
    CHECK(d.look(h, in, at, 0.1f) == Lines({"new goal: \"Lap 1   the last one\""}));
    // The place now and then, and only after a change of it.
    for (int i = 0; i < 100; ++i) CHECK(d.look(h, in, at, 0.1f).empty());
    at.x = 100;
    CHECK(d.look(h, in, at, 0.1f) == Lines({"at 100 20 30"}));
    h.offer = true, h.offerTitle = "A job";
    CHECK(d.look(h, in, at, 0.1f) == Lines({"is offered the job \"A job\""}));
    in.accept = true;
    CHECK(d.look(h, in, at, 0.1f) == Lines({"takes the job \"A job\""}));
    // After another level nothing of the one before is compared.
    d.reset();
    CHECK(d.look(game::HudState(), {}, at, 0.1f) == Lines({"at 100 20 30"}));
}

TEST(somebody_new_finds_out_what_to_do) {
    Menu m;
    MenuFacts f;
    f.device = "iPad";
    m.open(f, {});
    press(m, "Getting started");
    CHECK(m.page() == MenuPage::Guide && m.rows().size() > 10);
    bool named = false;
    for (const MenuRow& r : m.rows()) {
        named |= r.detail.find("iPad") != std::string::npos;
        CHECK(r.detail.find("iPhone") == std::string::npos && r.title.find("iPhone") == std::string::npos);
    }
    CHECK(named);
    m.open(playing(), {}, MenuPage::Help);
    CHECK(press(m, "Send a report").kind == Do::Feedback);
    press(m, "What works so far");
    CHECK(m.page() == MenuPage::Works && m.title() == "What works so far" && find(m, "The story") > 0 && m.rows().size() < 16);
}

TEST(something_can_be_tried_beside_the_game) {
    MenuFacts f = playing();
    f.tryOuts = {{"A race", "Three laps", ""}, {"A show", "Rounds", "virtualtextures/show.pages"}};
    Menu m;
    m.open(f, {});
    press(m, "Try something");
    CHECK(m.page() == MenuPage::TryOut && !m.rows()[1].enabled && m.rows()[1].detail.find("show.pages") != std::string::npos);
    CHECK(press(m, "A show").kind == Do::None);
    const MenuCommand c = press(m, "A race");
    CHECK(c.kind == Do::TryOut && c.number == 0);
    for (const char* const device : {"iPhone", "iPad"}) {
        MenuFacts g = playing();
        g.device = device;
        Menu controls;
        controls.open(g, {}, MenuPage::Controls);
        for (const MenuRow& r : controls.rows())
            if (r.title == "Vibration") CHECK((r.detail.find("phone") != std::string::npos) == (g.device == "iPhone"));  // the other has no motor
    }
    // In a fight: what was done since the last save would be gone, so that is asked.
    f.canSave = false;
    CHECK(m.rows().back().detail.find("is saved first") != std::string::npos);
    m.open(f, {}, MenuPage::TryOut);
    CHECK(m.rows().back().detail.find("is saved first") == std::string::npos);
    CHECK(press(m, "A race").kind == Do::None && m.page() == MenuPage::Confirm);
    CHECK(press(m, "Leave").kind == Do::TryOut);
    // While something is tried there is nothing to save, and a way back to the game that was played last.
    f.campaign = false, f.trying = true;
    m.open(f, {});
    for (const MenuRow& r : m.rows()) CHECK(r.title != "Save now" && r.title != "Go back to the last save" && r.ask != "Start this place over?");
    const MenuCommand back = press(m, "Back to my game");
    CHECK(back.kind == Do::Continue && back.slot == 2 && back.earlier == -1);
    m.open(f, {});
    CHECK(press(m, "Start over").kind == Do::Restart);
    for (const char* const slot : {"Slot 1", "Slot 3"}) {
        m.open(f, {}, MenuPage::Slots);
        press(m, slot);
        for (const MenuRow& r : m.rows()) CHECK(r.title != "Save the game here");
    }
    // Before any game was begun there is none to go back to.
    f.slots = {};
    m.open(f, {});
    for (const MenuRow& r : m.rows()) CHECK(r.title != "Back to my game");
}

TEST(everything_can_be_reached_with_a_controller) {
    // From every page, by the direction keys alone, each row gets the focus.
    for (const MenuPage page : {MenuPage::Game, MenuPage::Jobs, MenuPage::Map, MenuPage::Things, MenuPage::Settings, MenuPage::Controls, MenuPage::Sound, MenuPage::Picture, MenuPage::Difficulty,
                                MenuPage::Slots, MenuPage::Slot, MenuPage::NewGame, MenuPage::NewDifficulty, MenuPage::Levels, MenuPage::TryOut, MenuPage::Help, MenuPage::Touch, MenuPage::Pad, MenuPage::Guide, MenuPage::Works, MenuPage::Notices, MenuPage::News, MenuPage::Credits, MenuPage::Achievements}) {
        Menu m;
        MenuFacts f = playing();
        f.tryOuts = {{"A race", "Three laps", ""}, {"A show", "Rounds", "virtualtextures/show.pages"}};
        f.feats = {{"First", "Do it", 1, 1, true}, {"Second", "Do it ten times", 4, 10, false}};
        f.credits = {{"Made by", ""}, {"Work", "Somebody\nAnother"}, {"Thanks", "All"}};
        m.open(f, {}, page);
        CHECK(m.page() == page && !m.title().empty());
        for (size_t i = 0; i < m.rows().size(); ++i) m.key(MenuKey::Up);
        std::set<int> seen{m.focus()};
        for (size_t i = 0; i < m.rows().size(); ++i) m.key(MenuKey::Down), seen.insert(m.focus());
        size_t can = 0;
        for (const MenuRow& r : m.rows()) can += r.focusable();
        CHECK(seen.size() == can && can > 0);
    }
    Menu m;
    m.open(playing(), {});
    for (int i = 0; i < 5; ++i) CHECK(m.tab() == i), m.key(MenuKey::NextTab);
    CHECK(m.tab() == 0);
    m.key(MenuKey::PreviousTab);
    CHECK(m.page() == MenuPage::Settings);
}

TEST(things_and_levels_are_picked) {
    Menu m;
    m.open(playing(), {}, MenuPage::Things);
    CHECK(press(m, "Pistol").kind == Do::None);
    MenuCommand c = press(m, "Rifle");
    CHECK(c.kind == Do::UseThing && c.item == "weapon/b");
    m.open(playing(), {}, MenuPage::Levels);
    c = press(m, "Level 7");
    CHECK(c.kind == Do::Level && c.number == 7);
    CHECK(press(m, "Test level (built in)").kind == Do::TestLevel);
}

// Late in the game there are dozens of jobs that are done, and a bag of many screens.
TEST(long_lists_are_folded_until_somebody_asks_for_them) {
    const auto has = [](const Menu& m, const char* title) { return std::any_of(m.rows().begin(), m.rows().end(), [&](const MenuRow& r) { return r.title == title; }); };
    MenuFacts f = playing();
    f.journal.jobs = {{"Main", "What to do", JournalJob::State::Open, "jobs/main", true}};
    for (int i = 0; i < 30; ++i) f.journal.jobs.push_back({"Old " + std::to_string(i), "", JournalJob::State::Done});
    Menu m;
    m.open(f, {}, MenuPage::Jobs);
    const size_t closed = m.rows().size();
    int at = find(m, "Done");
    CHECK(at == int(closed) - 1 && m.rows()[size_t(at)].value == "30" && !m.rows()[size_t(at)].on && !has(m, "Old 0"));
    // By keys alone, with the focus staying on it.
    for (int i = 0; i < 40; ++i) m.key(MenuKey::Down);
    CHECK(m.focus() == at && m.key(MenuKey::Accept).kind == Do::None && m.page() == MenuPage::Jobs && !m.canGoBack());
    CHECK(m.rows().size() == closed + 30 && m.focus() == at && m.rows()[size_t(at)].on);
    m.update(f);  // stays as it is while the menu is open
    CHECK(m.rows().size() == closed + 30);
    m.key(MenuKey::Accept);
    CHECK(m.rows().size() == closed && m.focus() == at);
    m.key(MenuKey::Accept);
    m.open(f, {}, MenuPage::Jobs);
    CHECK(m.rows().size() == closed);

    for (const int parts : {5, 30}) {
        f.things = {{"weapon/a", "Rifle", "", "Weapons", false, true}};
        for (int i = 0; i < parts; ++i) f.things.push_back({"inventory/ingredients/" + std::to_string(i), "Part " + std::to_string(i), "", "Parts", false, false, "", true});
        m.open(f, {}, MenuPage::Things);
        CHECK(has(m, "Rifle") && has(m, "Part 0") == (parts == 5));
        at = find(m, "Parts");
        CHECK(at >= 0 && m.rows()[size_t(at)].folds == (parts == 30));
        if (parts == 30) press(m, "Parts"), CHECK(find(m, "Part 29") == at + 30);
    }
}

TEST(the_player_picks_the_job_that_the_arrow_leads_to) {
    using State = JournalJob::State;
    MenuFacts f = playing();
    f.journal.jobs = {{"Main", "", State::Open, "jobs/main", true}, {"Aside", "", State::HandIn, "jobs/aside"}, {"Silent", "", State::Open}, {"Over", "", State::Done, "jobs/over"}};
    Menu m;
    m.open(f, {}, MenuPage::Jobs);
    MenuCommand c = press(m, "Aside");
    CHECK(c.kind == Do::FollowJob && c.item == "jobs/aside");
    CHECK(m.rows().back().title == "Done" && press(m, "Done").kind == Do::None);
    CHECK(press(m, "Silent").kind == Do::None && press(m, "Over").kind == Do::None);
    // Once more, and it is left to the story again.
    f.journal.jobs[0].followed = false, f.journal.jobs[1].followed = f.journal.jobs[1].picked = true;
    m.update(f);
    for (const MenuRow& r : m.rows()) CHECK(r.on == (r.title == "Aside" || r.title == "Done" || r.title == "Over"));
    c = press(m, "Aside");
    CHECK(c.kind == Do::FollowJob && c.item.empty());
}

TEST(the_menu_fits_the_screens) {
    const TouchArea screens[] = {{568, 320, 0, 0, 0, 0}, {667, 375, 0, 0, 0, 0}, {956, 440, 62, 0, 62, 21}, {1366, 1024, 0, 24, 0, 20}};
    for (const TouchArea& a : screens)
        for (int page = 0; page < int(MenuPage::Confirm); ++page) {
            Menu m;
            m.open(playing(), {}, MenuPage(page));
            for (const float text : {1.0f, 1.4f}) {
                const MenuLayout l = layMenu(m, a, textHeight, text);
                CHECK(l.rows.size() == m.rows().size() && l.tabs.size() == m.tabs().size());
                CHECK(l.card.x >= a.left && l.card.y >= a.top && l.card.right() <= a.width - a.right && l.card.bottom() <= a.height - a.bottom);
                CHECK(l.list.h > 180 && l.list.w > 400 && l.list.bottom() <= l.card.bottom());
                for (const MenuBox& t : l.tabs) CHECK(t.bottom() <= l.card.bottom() && t.h >= 40 && t.right() < l.list.x);
                float y = 0;
                for (size_t i = 0; i < l.rows.size(); ++i) {
                    const MenuLayout::Row& r = l.rows[i];
                    CHECK(r.box.y >= y && r.box.w <= l.list.w);
                    y = r.box.bottom();
                    CHECK(r.title.w > 60 || m.rows()[i].kind == MenuRow::Kind::Map);
                    CHECK(r.title.y >= r.box.y && r.detail.bottom() <= r.box.bottom());
                    if (r.bar.w > 0) CHECK(r.bar.x >= r.title.right() && r.bar.right() <= r.value.x);
                }
                CHECK(l.listHeight >= y);
                // Whatever has the focus can be seen.
                float at = 0;
                for (int i = 0; i < int(l.rows.size()); ++i) {
                    at = l.scrollTo(i, at);
                    CHECK(l.rows[size_t(i)].box.y >= at - 0.01f && (l.rows[size_t(i)].box.bottom() <= at + l.list.h + 0.01f || l.rows[size_t(i)].box.h > l.list.h));
                }
            }
        }
}

// With the D-pad alone, from the top of each page to its end and back, as MenuView does it: the frame is always to be seen, at
// least in part, unless one reads what lies between two rows, and no line is jumped over.
TEST(a_controller_reads_every_line_at_any_size_of_text) {
    const TouchArea screens[] = {{568, 320, 0, 0, 0, 0}, {667, 375, 0, 0, 0, 0}, {844, 390, 47, 0, 47, 21}, {956, 440, 62, 0, 62, 21}, {1366, 1024, 0, 24, 0, 20}};
    MenuFacts f = playing();
    f.journal.jobs[1].text = std::string(1500, 'x');
    int skipped = 0, hidden = 0;
    for (const TouchArea& a : screens)
        for (int page = 0; page < int(MenuPage::Confirm); ++page)
            for (const float text : {1.0f, 1.2f, 1.4f}) {
                Menu m;
                m.open(f, {}, MenuPage(page));
                if (m.rows().empty() || m.rows()[0].kind == MenuRow::Kind::Map) continue;
                const MenuLayout l = layMenu(m, a, textHeight, text);
                float at = l.scrollTo(m.focus(), 0);
                for (const bool down : {false, true, false}) {
                    float edge = down ? at + l.list.h : at;  // read up to here
                    for (int n = 0; n < 600; ++n) {
                        const int was = m.focus();
                        const float before = at;
                        at = l.byKey(m, down, at);
                        const float from = at, to = at + l.list.h;
                        if (down ? from > edge + 1 : to < edge - 1) {
                            if (skipped++ < 12) std::printf("jumped over %.0f points on \"%s\", %g x %g, text %g\n", double(down ? from - edge : edge - to), m.title().c_str(), double(a.width), double(a.height), double(text));
                        }
                        edge = down ? std::max(edge, to) : std::min(edge, from);
                        if (m.focus() >= 0 && m.focus() != was) {
                            const MenuBox& b = l.rows[size_t(m.focus())].box;
                            hidden += b.bottom() < from + 8 || b.y > to - 8;
                        }
                        if (m.focus() == was && at == before) break;
                    }
                    CHECK(down ? edge >= l.listHeight - 1 : edge <= 1);
                }
            }
    CHECK(skipped == 0 && hidden == 0);
}

// On the smallest phone but one, and as large as usual: a tap on a difficulty begins the game, so all has to be read before it.
TEST(the_page_that_begins_a_game_needs_no_scrolling) {
    Menu m;
    m.open(playing(), {});
    press(m, "New game");
    press(m, "Slot 2");
    CHECK(m.rows().size() == 5 && m.rows()[0].title == "Play the opening");
    for (const MenuRow& r : m.rows()) CHECK(!r.detail.empty());
    const MenuLayout l = layMenu(m, {667, 375, 0, 0, 0, 0}, textHeight);
    CHECK(l.listHeight <= l.list.h);
    for (const MenuLayout::Row& r : l.rows) CHECK(r.box.h >= 48);
}

TEST(what_a_row_is_set_to_has_room_and_a_high_one_is_read_to_its_end) {
    MenuFacts f = playing();
    f.journal.jobs[1].followed = true;
    f.journal.jobs[1].text = std::string(900, 'x');
    Menu m;
    m.open(f, {}, MenuPage::Jobs);
    const size_t i = size_t(find(m, "Two"));
    const std::string& value = m.rows()[i].value;
    for (const float width : {667.0f, 852.0f}) CHECK(layMenu(m, {width, 375, 0, 0, 0, 0}, textHeight).rows[i].value.w > float(value.size()) * 15 * 0.5f * 0.95f);
    const MenuLayout l = layMenu(m, {568, 320, 0, 0, 0, 0}, textHeight, 1.4f);
    const MenuBox& b = l.rows[i].box;
    CHECK(b.h > l.list.h);
    float at = l.scrollTo(int(i), 0);
    CHECK(at == b.y && l.readOn(int(i), at, false) == at);
    for (int k = 0; k < 20 && l.readOn(int(i), at, true) != at; ++k) at = l.readOn(int(i), at, true);
    CHECK_NEAR(at + l.list.h, b.bottom(), 0.01);
    for (int k = 0; k < 20 && l.readOn(int(i), at, false) != at; ++k) at = l.readOn(int(i), at, false);
    CHECK_NEAR(at, b.y, 0.01);
    CHECK(l.readOn(0, 5, true) == 5 && l.readOn(-1, 5, true) == 5);  // that can be seen as a whole
}

TEST(the_map_moves_within_its_edges) {
    MapView v;
    v.show({1200, 1200}, {600, 300}, {100, 1100});
    CHECK_NEAR(v.scale(), 0.5, 1e-6);
    CHECK(v.picture().x <= 0.01f && v.picture().right() >= 599.9f && v.picture().bottom() >= 299.9f);
    v.zoom(4, {300, 150});
    CHECK_NEAR(v.scale(), 2, 1e-5);
    v.move({-100, 0});
    const Vec2 p = v.toWindow({300, 1000});
    v.zoom(1.2f, p);  // what is under the fingers stays there
    CHECK_NEAR(v.toWindow({300, 1000}).x, p.x, 0.05);
    v.move({1e6f, 1e6f});
    CHECK_NEAR(v.picture().x, 0, 0.01);
    CHECK_NEAR(v.picture().y, 0, 0.01);
    v.zoom(1e-6f, {0, 0});
    CHECK_NEAR(v.picture().h, 300, 0.01);  // all of it, in the middle
    CHECK_NEAR(v.picture().x, 150, 0.01);
    float before = v.scale();
    for (int i = 0; i < 3; ++i) v.nextZoom(), CHECK(std::fabs(v.scale() - before) > 0.01f), before = v.scale();
    CHECK_NEAR(v.picture().h, 300, 0.01);
}

TEST(only_known_places_have_a_map) {
    MapMarks at;
    CHECK(inWords(at, false).empty());
    at.known = at.goal = at.car = true, at.goalAt = {39.37f * 300, 39.37f * 300, 0}, at.carAt = {0, -39.37f * 52, 0};
    CHECK(inWords(at, false) == "The next goal is 420 meters to the northeast. Your vehicle is 50 meters to the south.");
    CHECK(inWords(at, true) == "The next goal is 0.3 miles to the northeast. Your vehicle is 170 feet to the south.");
    at.carAt = {}, at.goal = false;
    CHECK(inWords(at, false) == "Your vehicle is right here.");
    CHECK(hasAreaMap("game/wasteland1/wasteland1") && !hasAreaMap("game/wasteland1/wellspring") && !hasAreaMap(""));
    AreaMap m;
    std::string error;
    GameData none;
    CHECK(!loadAreaMap(none, "game/cave", m, error) && !error.empty() && m.empty());
    CHECK(!loadAreaMap(none, "game/wasteland1/wasteland1", m, error) && !error.empty());
    m.unitsPerPixel = 50, m.middle = {600, 600};
    CHECK_NEAR(m.place({500, 1000, 0}).x, 610, 1e-3);
    CHECK_NEAR(m.place({500, 1000, 0}).y, 580, 1e-3);
}

// ---- Controls.

TEST(pad_keys_repeat_and_wait) {
    PadKeys k;
    PadState s;
    const float dt = 1 / 60.0f;
    s.accept = true;  // still held from before the menu
    CHECK(k.update(s, dt).empty());
    s.accept = false;
    CHECK(k.update(s, dt).empty());
    s.accept = true;
    CHECK(k.update(s, dt) == std::vector<MenuKey>{MenuKey::Accept} && k.update(s, dt).empty());
    s = {};
    s.down = true;
    int n = 0;
    for (int i = 0; i < 60; ++i) n += int(k.update(s, dt).size());
    CHECK(n >= 6 && n <= 8);
    s = {};
    k.update(s, dt);
    s.y = 0.5f;
    CHECK(k.update(s, dt).empty());
    s.y = 0.8f, s.x = 0.3f;
    CHECK(k.update(s, dt) == std::vector<MenuKey>{MenuKey::Up});
    s.y = 0.45f;  // trembling is not a second push
    CHECK(k.update(s, dt).empty());
    k.hold();
    s = {};
    s.back = true;
    CHECK(k.update(s, dt).empty() && k.update(s, dt).empty());
}

TEST(touch_buttons_fit_for_both_hands) {
    const TouchArea screens[] = {{568, 320, 0, 0, 0, 0}, {667, 375, 0, 0, 0, 0}, {844, 390, 47, 0, 47, 21}, {956, 440, 62, 0, 62, 21}, {1366, 1024, 0, 24, 0, 20}};
    for (const TouchArea& a : screens)
        for (const float size : {Settings::kSmallest, 1.0f, Settings::kLargest})
            for (const bool left : {false, true}) {
                const TouchLayout l = layTouch(a, size, left, 60);
                CHECK(l.scale <= size + 1e-5f);
                for (int i = 0; i < kTouchButtons; ++i) {
                    const TouchLayout::Spot& s = l.button[i];
                    CHECK(s.middle.x - s.size / 2 >= a.left && s.middle.x + s.size / 2 <= a.width - a.right);
                    CHECK(s.middle.y - s.size / 2 >= a.top + 56 && s.middle.y + s.size / 2 <= a.height - a.bottom);
                    CHECK((s.middle.x > a.width / 2) != left);  // the stick has the other half
                    for (int k = 0; k < i; ++k)
                        if (shownTogether(TouchButton(i), TouchButton(k))) CHECK(length(s.middle - l.button[k].middle) > (s.size + l.button[k].size) / 2);
                }
                CHECK((l.stick.x < a.width / 2) != left);
                // What is written at the lower edge has room, and nothing lies over it.
                CHECK(l.textTo - l.textFrom > (a.width < 600 ? 100 : 150));
                const LowerPlaces low = lowerPlaces(l.textFrom, l.textTo, a.width / 2);
                CHECK(low.bar.x >= l.textFrom && low.ammo.x + low.ammo.width <= l.textTo + 1e-3f && low.bar.x + low.bar.width <= low.ammo.x + 20.001f);
                CHECK(low.bar.width > (a.width < 600 ? 40 : 60) && low.ammo.width > (a.width < 600 ? 50 : 80));
                for (const TouchLayout::Spot& s : l.button)
                    CHECK(s.middle.y + s.size / 2 <= a.height - a.bottom - 80 || s.middle.x + s.size / 2 <= l.textFrom || s.middle.x - s.size / 2 >= l.textTo);
            }
    // On the phone that is played on, the usual size is as it always was.
    const TouchLayout l = layTouch({956, 440, 62, 0, 62, 21}, 1, false, 60);
    CHECK_NEAR(l.scale, 1, 1e-6);
    CHECK_NEAR(l.button[int(TouchButton::Fire)].middle.x, 956 - 62 - 14 - 58, 1e-3);
    CHECK_NEAR(l.button[int(TouchButton::Fire)].middle.y, 440 - 21 - 14 - 108, 1e-3);
    // The texts below have all of the room up to the buttons, not only half of the screen.
    CHECK(l.textTo > 580 && layTouch({956, 440, 62, 0, 62, 21}, 1, true, 60).textFrom < 376);
    const TouchLayout s = layTouch({667, 375, 0, 0, 0, 0}, 1, false, 60);
    CHECK(s.textTo - s.textFrom > 205);
}

TEST(health_and_ammo_stay_where_they_were_if_there_is_room) {
    for (const LowerPlaces& p : {lowerPlaces(0, 0, 400), lowerPlaces(200, 600, 400)}) CHECK(p.bar.x == 300 && p.bar.width == 120 && p.ammo.x == 400 && p.ammo.width == 110);
    CHECK(lowerPlaces(200, 450, 400).ammo.x == 340 && lowerPlaces(350, 600, 400).bar.x == 350);
}

TEST(what_is_on_the_glass_in_each_state) {
    using B = TouchButton;
    const auto count = [](const TouchShown& s) { return std::count(s.begin(), s.end(), true); };
    const auto on = [](const TouchShown& s, B b) { return s[size_t(b)]; };
    game::HudState foot;
    foot.weapons = 2, foot.ammoKinds = 2, foot.throwables = 1, foot.throwableKinds = 2, foot.gadgets = 1, foot.bandages = 1, foot.health = 50, foot.prompt = "Open";
    TouchShown s = touchShown(foot);
    CHECK(count(s) == 13 && !on(s, B::Scope) && !on(s, B::Boost) && !on(s, B::Accept));
    foot.scope = true, foot.scopeLevels = 2;
    CHECK(on(touchShown(foot), B::Scope));
    foot.scope = false, foot.aim = 1;  // down the sights, and a scope is the next step
    CHECK(on(touchShown(foot), B::Scope));
    foot.aim = 0;
    CHECK(!on(touchShown(foot), B::Scope));
    foot.scope = true;
    foot.aims = false;  // nothing to look through: the button would do nothing
    s = touchShown(foot);
    CHECK(!on(s, B::Aim) && on(s, B::Reload) && on(s, B::Fire) && on(s, B::Melee));
    foot.aims = true;
    foot.fists = true;  // a mounted gun says so too
    s = touchShown(foot);
    CHECK(on(s, B::Fire) && on(s, B::Use) && !on(s, B::Aim) && !on(s, B::Reload) && !on(s, B::Scope));
    foot.seated = true;
    s = touchShown(foot);
    CHECK(on(s, B::Fire) && on(s, B::Use) && on(s, B::Heal) && !on(s, B::Jump) && !on(s, B::Crouch) && !on(s, B::Gadget));
    foot.seated = false;
    game::HudState car = foot;
    car.driving = true;
    s = touchShown(car);
    CHECK(on(s, B::Boost) && on(s, B::Handbrake) && on(s, B::Use) && on(s, B::Throw) && !on(s, B::Fire) && !on(s, B::Jump) && !on(s, B::Recover) && !on(s, B::Heal));
    car.vehicleWeapons = 2, car.stuck = true, car.repairs = 1, car.vehicleHealth = 1, car.vehicleMaxHealth = 2;
    s = touchShown(car);
    CHECK(on(s, B::Fire) && on(s, B::Weapon) && on(s, B::Recover) && on(s, B::Heal));
    game::HudState other = foot;
    other.remote = true;
    s = touchShown(other);
    CHECK(count(s) == 2 && on(s, B::Fire) && on(s, B::Use));
    other.remoteBoost = other.remoteHandbrake = true;
    s = touchShown(other);
    CHECK(count(s) == 4 && on(s, B::Boost) && on(s, B::Handbrake));
    other = foot, other.offer = true;
    s = touchShown(other);
    CHECK(count(s) == 2 && on(s, B::Accept) && on(s, B::Decline));
    other = foot, other.film = true;
    CHECK(count(touchShown(other)) == 1);  // to skip it
    other = foot, other.rise.on = true;
    CHECK(count(touchShown(other)) == 0);
    other = foot, other.hangs = true, other.prompt.clear();  // on a zipline
    CHECK(count(touchShown(other)) == 0);
}

TEST(small_buttons_are_as_large_as_a_fingertip) {
    TouchShown all{};
    for (int i = 0; i < int(TouchButton::Boost); ++i) all[size_t(i)] = true;
    for (const float size : {Settings::kSmallest, 1.0f, Settings::kLargest})
        for (const bool left : {false, true}) {
            const TouchLayout l = layTouch({667, 375, 0, 0, 0, 0}, size, left, 60);
            for (int i = 0; i < int(TouchButton::Boost); ++i) {
                const TouchLayout::Spot& b = l.button[i];
                CHECK(size < 1 || b.size >= 44);
                CHECK(touchAt(l, all, b.middle) == i);
                // Alone it has all of its place.
                TouchShown one{};
                one[size_t(i)] = true;
                CHECK(touchAt(l, one, b.middle + Vec2{21.5f, -21.5f}) == i);
                CHECK(touchAt(l, one, b.middle + Vec2{std::max(b.size, 44.0f) / 2 + 1, 0}) == -1);
            }
        }
    // Between two of them it is the nearer one.
    const TouchLayout l = layTouch({667, 375, 0, 0, 0, 0}, Settings::kSmallest, false, 60);
    const Vec2 a = l.button[int(TouchButton::NextThrow)].middle, b = l.button[int(TouchButton::Melee)].middle;
    CHECK(touchAt(l, all, a + (b - a) * 0.4f) == int(TouchButton::NextThrow));
    CHECK(touchAt(l, all, a + (b - a) * 0.6f) == int(TouchButton::Melee));
    CHECK(touchAt(l, {}, a) == -1);
}

TEST(no_text_under_the_buttons) {
    TouchShown all{};
    for (int i = 0; i < int(TouchButton::Boost); ++i) all[size_t(i)] = true;
    for (const TouchArea& area : {TouchArea{667, 375, 0, 0, 0, 0}, TouchArea{812, 375, 50, 0, 50, 21}, TouchArea{1366, 1024, 0, 24, 0, 20}})
        for (const bool left : {false, true})
            for (const TextPlace want : {TextPlace{area.width / 2 - 50, 100}, TextPlace{area.width / 2 - 160, 320}, TextPlace{area.width / 2 - 200, 400}})
                for (float top = 60; top + 40 < area.height - 90; top += 10) {
                    const TouchLayout l = layTouch(area, 1, left, 60);
                    const TextPlace p = besideButtons(l, all, want, top, top + 40);
                    bool there = false, before = false;
                    for (int i = 0; i < int(TouchButton::Boost); ++i) {
                        const TouchLayout::Spot& b = l.button[i];
                        const float x = b.middle.x - b.size / 2, y = b.middle.y - b.size / 2;
                        const bool beside = y < top + 40 && y + b.size > top;
                        there |= beside && x < p.x + p.width && x + b.size > p.x;
                        before |= beside && x < want.x + want.width + 6 && x + b.size + 6 > want.x;
                    }
                    CHECK(!there && p.width >= std::min(want.width, 180.0f) && p.x >= 0 && p.x + p.width <= area.width);
                    if (!before) CHECK(p.x == want.x && p.width == want.width);
                    // And not over the stick, once it had to move.
                    if (before && std::fabs(top + 20 - l.stick.y) < 60) CHECK(std::fabs(p.x + p.width / 2 - l.stick.x) >= 60 + p.width / 2);
                }
}

TEST(who_goes_on_to_the_trigger_keeps_what_he_held) {
    using B = TouchButton;
    for (const B b : {B::Aim, B::Crouch, B::Boost}) {
        TouchHolds h;
        CHECK(!h.goesOn(b, 0));
        h.down(b, 1), h.up(b, 3);
        CHECK(h.goesOn(b, 3.1) == (b != B::Boost));  // the gap
        h.down(B::Fire, 3.2);
        CHECK(h.goesOn(b, 3.3) && h.goesOn(b, 9));
        h.up(B::Fire, 9);
        h.down(B::Fire, 9.2);  // one shot after another
        CHECK(h.goesOn(b, 9.3));
        h.up(B::Fire, 9.4);
        CHECK(!h.goesOn(b, 9.8));
        h.down(B::Fire, 9.9);  // too late
        CHECK(!h.goesOn(b, 10));
        h.up(B::Fire, 10);
        CHECK(!h.goesOn(b, 10.1));
        // The button itself again: from now on it counts.
        h.down(b, 11), h.up(b, 12), h.down(B::Fire, 12.1), h.down(b, 12.2);
        CHECK(!h.goesOn(b, 12.3));
        h.up(b, 13), h.clear();
        CHECK(!h.goesOn(b, 13.1));
    }
    // Who runs has let go, but not who was at the end of the stick already.
    for (const bool before : {false, true}) {
        TouchHolds r;
        r.stick(before);
        r.down(B::Crouch, 1), r.up(B::Crouch, 2), r.stick(before);
        CHECK(r.goesOn(B::Crouch, 2.1));
        r.stick(true);
        CHECK(r.goesOn(B::Crouch, 2.1) == before);
        r.down(B::Fire, 2.2);
        CHECK(r.goesOn(B::Crouch, 5) == before);
        r.stick(false), r.stick(true);
        CHECK(r.goesOn(B::Crouch, 5) == before);  // while he fires it stays
    }
    TouchHolds h;
    h.down(B::Reload, 1), h.up(B::Reload, 1.1), h.down(B::Fire, 1.2);
    CHECK(!h.goesOn(B::Reload, 1.3) && !h.goesOn(B::Aim, 1.3));
}

TEST(long_messages_end_with_a_sentence) {
    const auto room = [](size_t n) { return [n](const std::string& s) { return s.size() <= n; }; };
    const std::string text = "Go to Mr. Smith.\n\nHe is \"there.\" Take 3.5 of it! Is that all? Yes";
    CHECK(wholeSentences(text, "More.", room(100)) == text);
    CHECK(wholeSentences(text, "", room(17)) == "Go to Mr. Smith.");
    CHECK(wholeSentences(text, "More.", room(22)) == "Go to Mr. Smith. More.");
    CHECK(wholeSentences(text, "More.", room(33)) == "Go to Mr. Smith. He is \"there.\"");
    CHECK(wholeSentences(text, "", room(50)) == "Go to Mr. Smith. He is \"there.\" Take 3.5 of it!");
    CHECK(wholeSentences(text, "", room(5)) == text);
    CHECK(wholeSentences("", "More.", room(5)).empty());
}

TEST(the_stick_changes_sides) {
    TouchInput t;
    t.setViewSize(800, 400);
    t.mirrored = true;
    t.began(1, {600, 200});
    t.moved(1, {600, 140});
    t.began(2, {200, 200});
    t.moved(2, {180, 200});
    CHECK_NEAR(t.move().y, 1, 1e-5);
    CHECK(t.takeLook().x > 0);
}

// ---- What the hand feels.

TEST(haptics_follow_the_display) {
    using Kind = Haptic::Kind;
    Haptics h;
    game::HudState s;
    s.clip = 6, s.reserve = 20, s.weapon = "Pistol";
    const float dt = 1 / 60.0f;
    CHECK(h.update(s, dt).empty() && h.update(s, dt).empty());
    --s.clip, s.hitMark = 1;
    std::vector<Haptic> felt = h.update(s, dt);
    CHECK(felt.size() == 2 && felt[0].kind == Kind::Shot && felt[1].kind == Kind::Hit);
    s.hitMark = 0.9f;
    CHECK(h.update(s, dt).empty());
    s.weapon = "Rifle", s.clip = 2;  // another weapon, no shot
    CHECK(h.update(s, dt).empty());
    s.reloading = true;
    CHECK(h.update(s, dt).empty());
    s.reloading = false, s.clip = 20;
    felt = h.update(s, dt);
    CHECK(felt.size() == 1 && felt[0].kind == Kind::Loaded);
    s.health -= 30;
    felt = h.update(s, dt);
    CHECK(felt.size() == 1 && felt[0].kind == Kind::Hurt && felt[0].strength > 0.9f);
    s.health = 0, s.dead = true;
    felt = h.update(s, dt);
    CHECK(felt.size() == 1 && felt[0].kind == Kind::Died);
    s.dead = false, s.health = 100;
    CHECK(h.update(s, dt).empty());
}

TEST(guns_feel_as_their_data_says) {
    const auto shot = [](game::WeaponDef::Rumble r) {
        Haptics h;
        game::HudState s;
        s.clip = 20, s.rumble = r;
        h.update(s, 0.1f);
        --s.clip;
        const std::vector<Haptic> felt = h.update(s, 0.1f);
        CHECK(felt.size() == 1);
        return felt.empty() ? Haptic{Haptic::Kind::Notice} : felt[0];
    };
    const Haptic quick = shot({0.6f, 0.025f, 0.25f, 0.1f}), heavy = shot({1, 0.1f, 0.9f, 0.25f}), unknown = shot({});
    CHECK(quick.strength < 0.5f && !quick.dull && quick.rumble.fast == 0.6f);
    CHECK(heavy.strength > 0.8f && heavy.strength <= 1 && heavy.dull);
    CHECK(shot({1, 1, 1, 1}).strength == 1);
    CHECK(unknown.strength > 0.2f && unknown.rumble.fast == 0 && !unknown.dull);
}

TEST(haptics_tell_a_wall_from_the_brakes) {
    using Kind = Haptic::Kind;
    Haptics h;
    game::HudState s;
    s.driving = true, s.speed = 90, s.boost = 1;
    const float dt = 1 / 60.0f;
    int crashes = 0;
    const auto run = [&](float to, float perSecond, float seconds) {
        for (float t = 0; t < seconds; t += dt) {
            s.speed = s.speed > to ? std::max(to, s.speed - perSecond * dt) : std::min(to, s.speed + perSecond * dt);
            for (const Haptic& x : h.update(s, dt)) crashes += x.kind == Kind::Crash;
        }
    };
    run(90, 1, 0.5f);
    run(0, 60, 2);
    CHECK(crashes == 0);
    run(90, 40, 3);
    CHECK(crashes == 0);
    s.speed = 30;
    run(30, 1, 0.5f);
    CHECK(crashes == 1);
}

// ---- Loading.

TEST(loading_only_goes_on) {
    LoadProgress p;
    using Part = LoadProgress::Part;
    float last = 0;
    const auto grows = [&](float seconds) {
        for (float t = 0; t < seconds; t += 1 / 60.0f) {
            const float now = p.shown(1 / 60.0f);
            CHECK(now >= last && now <= 1);
            last = now;
        }
    };
    p.set(Part::Mission, 0);
    grows(60);
    CHECK(last > 0.18f && last < 0.2f);  // creeps, but not into the next part
    p.set(Part::Level, 0.5f);
    grows(1);
    CHECK(last > 0.35f && last < 0.45f);  // half of the second part
    p.set(Part::Level, 0.2f);
    p.set(Part::Mission, 1);
    p.set(Part::Level, NAN);
    grows(1);
    p.set(Part::Graphics, 0);
    CHECK(p.known() < 0.65f);  // the pages of the picture are still to come, and that takes a third of the time
    p.set(Part::Graphics, 0.5f);
    CHECK(p.known() > 0.7f);
    p.set(Part::Collision, 0);
    grows(1);
    CHECK(last < 1 && last > 0.9f);
    p.finish();
    grows(2);
    CHECK(last > 0.99f);
}

int main() { return check::runAll(); }

TEST(players_are_asked_only_about_what_they_have_met) {
    const auto shows = [](const Menu& m, const char* title) { return std::any_of(m.rows().begin(), m.rows().end(), [&](const MenuRow& r) { return r.title == title; }); };
    game::Deeds deeds;
    CHECK(questionsFor(deeds).empty() && questions().size() == 15);
    for (const Question& q : questions()) CHECK(!q.id.empty() && !q.met.empty() && q.answers.size() >= 3 && q.answers.size() <= 4 && q.answers.back() == "I don't remember" && q.ask.back() == '?');
    MenuFacts f = playing();
    Menu m;
    m.open(f, {}, MenuPage::Help);
    CHECK(!shows(m, "Played the original?"));  // nothing to ask yet
    deeds.add("won/races/a"), deeds.add("met/giant");
    f.met = questionsFor(deeds), f.version = "Version 1";
    CHECK(f.met == std::vector<std::string>({"giant", "races"}));

    m.open(f, {}, MenuPage::Help);
    press(m, "Played the original?");
    CHECK(m.page() == MenuPage::Questions && m.rows()[0].detail.find("Nothing is sent by itself") != std::string::npos);
    CHECK(!shows(m, "Your answers") && !shows(m, "Send a report") && m.rows()[size_t(find(m, "Start"))].detail == "2 questions. More come as you play");
    press(m, "Start");
    CHECK(m.page() == MenuPage::Question && m.title() == "The giant in Dead City");
    CHECK(press(m, "Longer").kind == Do::Answer && m.page() == MenuPage::Answered && m.facts().answers.size() == 1);
    CHECK(m.rows()[0].detail == "Your answer: Longer");
    const MenuCommand words = press(m, "Add a comment, if you like");
    CHECK(words.kind == Do::AnswerWords && words.item == "giant");
    // Another answer keeps the line.
    f.answers = m.facts().answers;
    f.answers.set("giant", {"Longer", "12 minutes\twith\nthe shotgun", "Version 1"});
    m.update(f);
    CHECK(m.page() == MenuPage::Answered && m.rows()[0].detail == "Your answer: Longer. 12 minutes with the shotgun");
    press(m, "Change my answer");
    CHECK(m.page() == MenuPage::Question && m.rows()[size_t(find(m, "Longer"))].on);
    press(m, "The same");
    CHECK(m.page() == MenuPage::Answered && m.facts().answers.find("giant")->answer == "The same" && m.facts().answers.find("giant")->words == "12 minutes with the shotgun");
    press(m, "Next question");
    CHECK(m.page() == MenuPage::Question && m.title() == "Races");
    press(m, "Yes");
    press(m, "Done");
    CHECK(m.page() == MenuPage::Questions && !shows(m, "Start") && !shows(m, "Continue") && find(m, "Thank you! No more questions for now") > 0);
    CHECK(press(m, "Send a report").kind == Do::Feedback);
    CHECK(m.key(MenuKey::Back).kind == Do::None && m.page() == MenuPage::Help);  // one step, however many were asked

    // What is kept, and what is told.
    const Answers kept = Answers::parse(m.facts().answers.text());
    CHECK(kept.size() == 2 && kept.find("giant")->words == "12 minutes with the shotgun" && kept.find("races")->version == "Version 1");
    CHECK(Answers::parse("nonsense\n\t\t\t\n\n").empty());
    Answers odd;
    odd.set("giant", {"", "without an answer", ""});
    CHECK(odd.empty());
    odd.set("giant", {"Longer", std::string(Answers::kMostWords - 1, 'x') + "\xc3\xa9", ""});
    CHECK(odd.find("giant")->words == std::string(Answers::kMostWords - 1, 'x'));
    FeedbackFacts told;
    CHECK(feedbackText(told).find("Compared with the original") == std::string::npos);
    told.answers = kept.told();
    CHECK(feedbackText(told).find("how long does that fight take?\n  The same. 12 minutes") != std::string::npos);

    press(m, "Played the original?");
    CHECK(press(m, "Delete my answers").kind == Do::None && m.page() == MenuPage::Confirm);
    CHECK(press(m, "Delete").kind == Do::Answer && m.page() == MenuPage::Questions && m.facts().answers.empty() && find(m, "Start") > 0);
}

// With the keys of a controller alone: every page there is, everything on it that can be chosen or changed, and back.
TEST(the_focus_stays_on_its_row_when_others_come_and_go) {
    // On the first page before a game, on each row in turn: something is told above it, and later it is gone again.
    MenuFacts calm = playing(), more;
    calm.playing = calm.mission = calm.campaign = false;
    more = calm;
    more.notice = "Something to tell.", more.news = true;
    Menu m;
    m.open(calm, {});
    const size_t rows = m.rows().size();
    for (int i = 0; i < int(rows); ++i) {
        m.open(calm, {});
        while (m.focus() < i && m.focus() + 1 < int(rows)) {
            const int was = m.focus();
            m.key(MenuKey::Down);
            if (m.focus() == was) break;
        }
        const std::string on = m.rows()[size_t(m.focus())].title;
        m.update(more);
        CHECK(m.rows().size() > rows && m.rows()[size_t(m.focus())].title == on);
        m.update(calm);
        CHECK(m.rows().size() == rows && m.rows()[size_t(m.focus())].title == on);
        // The same while he is one page further, or asked whether he is sure.
        const MenuPage first = m.page();
        m.key(MenuKey::Accept);
        if (!m.isOpen() || m.page() == first) continue;
        m.update(more);
        m.key(MenuKey::Back);
        CHECK(m.page() == first && m.rows()[size_t(m.focus())].title == on);
    }
    // What it was on is gone: something else has it.
    m.open(more, {});
    while (m.rows()[size_t(m.focus())].title != "Copy a report") m.key(m.focus() > find(m, "Copy a report") ? MenuKey::Up : MenuKey::Down);
    m.update(calm);
    CHECK(m.focus() >= 0 && m.focus() < int(rows) && m.rows()[size_t(m.focus())].focusable());
}

TEST(a_controller_reaches_all_of_the_menu) {
    MenuFacts f = playing();
    f.device = "iPhone", f.version = "Version 1", f.help = "3 places";
    f.slots[0].there = f.slots[0].good = true, f.slots[1].there = true, f.slots[1].problem = "it is damaged";
    f.slotTitle[0] = "A town", f.slotDetail[0] = "2:05 played";
    f.levels = {"First level", "Second level"};
    f.tryOuts = {{"A race", "Three laps", ""}};
    f.feats = {{"First", "What to do", 1, 3, false}};
    f.credits = {{"Work", "Somebody"}};
    f.journal.jobs = {{"A letter", "Bring it.", JournalJob::State::Open}};
    f.things = {{"weapon/a", "Pistol", "", "Weapons", true, false}, {"weapon/b", "Rifle", "", "Weapons", false, true}};
    MenuFacts::Place lacking;
    lacking.title = "A town", lacking.file = "a.pages", lacking.map = "a";
    f.notHere = {lacking};
    for (const Question& q : questions()) f.met.push_back(q.id);
    MenuFacts before = f;
    before.playing = before.mission = before.campaign = false;

    std::set<MenuPage> seen;
    int changed = 0, commands = 0;
    // The way to a page: how often down and then accept, for each page before it. The first number is the page of the tab.
    const std::function<void(const MenuFacts&, std::vector<int>)> walk = [&](const MenuFacts& facts, std::vector<int> way) {
        const auto there = [&] {
            Menu m;
            m.open(facts, {});
            for (int i = 0; i < way[0]; ++i) m.key(MenuKey::NextTab);
            for (size_t i = 1; i < way.size(); ++i) {
                for (size_t k = 0; k < m.rows().size(); ++k) m.key(MenuKey::Up);
                while (m.focus() < way[i]) {
                    const int was = m.focus();
                    m.key(MenuKey::Down);
                    if (m.focus() == was) break;
                }
                m.key(MenuKey::Accept);
            }
            return m;
        };
        Menu m = there();
        const bool fresh = seen.insert(m.page()).second;
        if (!fresh || way.size() > 6) return;
        const std::vector<MenuRow> rows = m.rows();
        std::set<int> stood = {m.focus()};
        for (size_t i = 0; i <= rows.size(); ++i) m.key(MenuKey::Up), stood.insert(m.focus());
        for (size_t i = 0; i <= rows.size(); ++i) m.key(MenuKey::Down), stood.insert(m.focus());
        for (size_t i = 0; i < rows.size(); ++i) {
            const MenuRow& r = rows[i];
            using Kind = MenuRow::Kind;
            if (r.kind == Kind::Heading || r.kind == Kind::Text || r.kind == Kind::Map || !r.enabled) continue;
            if (!stood.count(int(i))) std::printf("out of reach: \"%s\" on \"%s\"\n", r.title.c_str(), m.title().c_str());
            CHECK(stood.count(int(i)));
            Menu at = there();
            for (size_t k = 0; k < rows.size(); ++k) at.key(MenuKey::Up);
            while (at.focus() < int(i)) at.key(MenuKey::Down);
            const Settings old = at.settings();
            if (r.kind == Kind::Slider || r.kind == Kind::Toggle || r.kind == Kind::Choice) {
                at.key(MenuKey::Right);
                if (at.settings() == old) at.key(MenuKey::Left);
                CHECK(at.settings() != old);
                ++changed;
            } else if (r.kind == Kind::Open || !r.ask.empty()) {
                std::vector<int> on = way;
                on.push_back(int(i));
                walk(facts, on);
            } else {
                const MenuPage from = at.page();
                commands += at.key(MenuKey::Accept).kind != Do::None;
                if (!at.isOpen() || at.page() == from) continue;
                std::vector<int> on = way;  // an answer leads on by itself
                on.push_back(int(i));
                walk(facts, on);
            }
        }
        if (way.size() > 1) {
            const MenuPage here = m.page();
            m.key(MenuKey::Back);
            CHECK(m.isOpen() && m.page() != here);
        }
    };
    for (const MenuFacts& facts : {f, before}) {
        Menu m;
        m.open(facts, {});
        const size_t tabs = m.tabs().size();
        for (size_t i = 0; i < tabs; ++i) walk(facts, {int(i)});
    }
    for (int page = 0; page <= int(MenuPage::Confirm); ++page)
        if (!seen.count(MenuPage(page))) std::printf("page %d was not reached\n", page), CHECK(false);
    CHECK(changed >= 25 && commands >= 15);
}

TEST(left_handed_texts_name_the_other_side) {
    CHECK(forHand("Your left thumb walks: put it down at the lower left. Your right thumb looks around.", true) == "Your right thumb walks: put it down at the lower right. Your left thumb looks around.");
    CHECK(forHand("Left and right: steer. Right-click it.", true) == "Left and right: steer. Right-click it." && forHand("left thumb", false) == "left thumb" && forHand("", true).empty());
    Settings s;
    Menu m;
    m.open(playing(), s, MenuPage::Touch);
    CHECK(find(m, "Left thumb, right thumb") > 0);
    s.leftHanded = true;
    m.open(playing(), s, MenuPage::Touch);
    CHECK(find(m, "Right thumb, left thumb") > 0);
}

TEST(all_settings_can_be_put_back) {
    Menu m;
    Settings s;
    m.open(playing(), s, MenuPage::Settings);
    CHECK(!m.rows()[size_t(find(m, "Reset all settings"))].enabled);
    s.difficulty = 0, s.help = false, s.opening = false, s.language = 2;  // these belong to the game
    m.open(playing(), s, MenuPage::Settings);
    CHECK(!m.rows()[size_t(find(m, "Reset all settings"))].enabled);
    const Settings kept = s;
    s.brightness = 0.7f, s.touchSpeed = 0.3f, s.leftHanded = true, s.hints = false, s.effects = 0;
    m.open(playing(), s, MenuPage::Settings);
    CHECK(press(m, "Reset all settings").kind == Do::None && m.page() == MenuPage::Confirm && m.settings() == s);
    press(m, "Cancel");
    CHECK(m.page() == MenuPage::Settings && m.settings() == s);
    press(m, "Reset all settings");
    CHECK(press(m, "Reset").kind == Do::Settings && m.page() == MenuPage::Settings && m.settings() == kept);
    CHECK(!m.rows()[size_t(find(m, "Reset all settings"))].enabled);
}

TEST(buttons_are_called_as_on_the_controller) {
    CHECK(padKind("DualSense") == PadKind::PlayStation5 && padKind("DualShock 4") == PadKind::PlayStation4 && padKind("Xbox One") == PadKind::Xbox && padKind("MFi") == PadKind::Other);
    CHECK(padKind("MFi", "a.circle") == PadKind::Other && padKind("MFi", "xmark.circle") == PadKind::PlayStation5 && padKind("Xbox One", "a.circle") == PadKind::Xbox);
    CHECK(padWords("Press [A] to jump. [RB] is next.", PadKind::Xbox) == "Press A to jump. RB is next.");
    CHECK(padWords("Press [A] to jump. [RT] fires.", PadKind::PlayStation5) == "Press Cross to jump. R2 fires.");
    CHECK(padWords("Hold [LT]. [RT] fires.", PadKind::Other) == "Hold the left trigger. The right trigger fires.");
    CHECK(padWords("[Note] a [B", PadKind::Xbox) == "[Note] a [B");
    CHECK(padMark("X", PadKind::PlayStation4) == "□" && padMark("X", PadKind::Nintendo) == "X" && padMark("▶", PadKind::PlayStation5) == "▶");
    MenuFacts f = playing();
    f.pad = PadKind::PlayStation5;
    Menu m;
    m.open(f, {}, MenuPage::Help);
    press(m, "Buttons on a controller");
    CHECK(m.page() == MenuPage::Pad);
    CHECK(m.rows()[size_t(find(m, "Cross, Circle, Square, Triangle"))].detail == "Jump, crouch, reload, use");
    for (const MenuRow& r : m.rows()) CHECK(r.title.find('[') == std::string::npos && r.detail.find('[') == std::string::npos);
}

TEST(the_quick_choice_goes_by_keys) {
    const std::vector<ArmsColumn> all = {{true, 2}, {true, 0}, {false, 3}};
    ArmsFocus a;
    a.key(MenuKey::Up, all), a.key(MenuKey::Left, all);
    CHECK(a.column == 0 && a.row == 0);
    for (int i = 0; i < 5; ++i) a.key(MenuKey::Down, all);
    CHECK(a.row == 2);
    a.key(MenuKey::Right, all);
    CHECK(a.column == 1 && a.row == 0);
    a.key(MenuKey::NextTab, all);
    CHECK(a.column == 2 && a.row == 1);  // its head is only a name
    a.key(MenuKey::Up, all), a.key(MenuKey::Right, all);
    CHECK(a.column == 2 && a.row == 1);
    a.keep({});
    CHECK(a.column == 0 && a.row == 0);
}

TEST(settings_for_eyes_and_hands) {
    Settings s;
    CHECK(!s.aimHolds(false) && s.aimHolds(true) && !s.crouchHolds() && s.textScale(1) == 1 && s.textScale(0.8f) == 1 && s.textScale(1.15f) == 1.15f && s.textScale(3) == 1.4f && s.shakes(false) == 1);
    CHECK(s.shakes(true) > 0 && s.shakes(true) < 0.5f);
    CHECK(s.isCalm(true) && !s.isCalm(false));
    s.calm = Calm::On;
    CHECK(s.isCalm(false));
    s.calm = Calm::Off;
    CHECK(!s.isCalm(true));
    s.aim = Press::Hold, s.crouch = Press::Hold, s.textSize = TextSize::Largest, s.shaking = false;
    CHECK(s.aimHolds(false) && s.crouchHolds() && s.textScale(1) == 1.4f && s.shakes(false) == 0 && s.shakes(true) == 0);
    CHECK(Settings::parse(s.text()) == s);
    s.aim = Press::Tap;
    CHECK(!s.aimHolds(true));
    CHECK(Settings::parse("text_size 900\naim_press 700\n").textSize == TextSize::Normal);
    // As it was saved before the text could follow the system: who chose a size keeps it.
    CHECK(Settings::parse("text_size 0\n").textSize == TextSize::Automatic && Settings::parse("text_size 100\n").textScale(1) == 1.2f && Settings::parse("text_size 200\n").textScale(1) == 1.4f);
    s.textSize = TextSize::Normal;
    CHECK(s.textScale(1.4f) == 1);
}

TEST(speeds_and_distances_as_the_region_has_them) {
    Settings s;
    CHECK(s.miles(true) && !s.miles(false));
    s.units = Units::Miles;
    CHECK(s.miles(false) && Settings::parse(s.text()).units == Units::Miles);
    s.units = Units::Kilometers;
    CHECK(!s.miles(true));
    CHECK(speedText(64, false) == "64 km/h" && speedText(64, true) == "40 mph" && speedText(-1, true) == "0 mph" && speedText(NAN, false) == "0 km/h");
    CHECK(distanceText(340.9f, false) == "340 m" && distanceText(1230, false) == "1.2 km" && distanceText(137, true) == "450 ft" && distanceText(303, true) == "990 ft" && distanceText(304, true) == "0.2 mi" && distanceText(1900, true) == "1.2 mi");
    CHECK(distanceInWords(994, false) == "990 meters" && distanceInWords(996, false) == "1.0 kilometers" && distanceInWords(1e30f, true).find(" miles") != std::string::npos);
    for (const bool miles : {true, false}) {
        MenuFacts f;
        f.miles = miles;
        Menu m;
        m.open(f, {}, MenuPage::Sound);
        CHECK(m.rows()[size_t(find(m, "Speed and distance"))].detail.find(miles ? "miles" : "kilometers") != std::string::npos);
    }
}

// Everything that is taken in hand, thrown or used, for who has a button to hold and a way to go through it.
TEST(the_quick_choice_has_what_is_thrown_and_used) {
    rig::Rig r;
    r.files["weapon/weapon/bow"] = "{ edit = { displayName = \"Bow\"; } }";
    r.files["throwable/throwable/ball"] = "{ edit = { displayName = \"Ball\"; } }";
    r.files["inventoryitem/health/bandage"] = "{ edit = { displayName = \"Bandage\"; } }";
    CHECK(r.start(""));
    CHECK(r.game->give("weapon/bow") == 1);
    const size_t arms = r.game->choices().size();
    CHECK(quickChoices(*r.game).size() == arms);  // no empty column
    CHECK(r.game->give("throwable/ball", 2) == 2 && r.game->give("health/bandage", 1) == 1);
    const std::vector<game::Game::Choice> all = quickChoices(*r.game);
    CHECK(all.size() == arms + 2);
    if (all.size() != arms + 2) return;
    CHECK(all[arms].weapon.empty() && all[arms].name == "To throw" && all[arms].rounds.size() == 1 && all[arms].rounds[0].ammo == "throwable/ball" && all[arms].rounds[0].count == 2);
    CHECK(all[arms + 1].weapon.empty() && all[arms + 1].name == "To use" && all[arms + 1].rounds.size() == 1 && all[arms + 1].rounds[0].ammo == "health/bandage");
}

TEST(films_are_found_however_they_are_written) {
    Folder f;
    CHECK(findFilm("", kOpeningFilm).empty() && findFilm(f.path, kOpeningFilm).empty() && findFilm(f.path + "/nothing", kOpeningFilm).empty());
    std::filesystem::create_directories(f.path + "/Base/VIDEO/rage_outro.mp4");  // a folder of that name is no film
    std::ofstream(f.path + "/Base/VIDEO/Rage_Intro.MP4") << "x";
    CHECK(findFilm(f.path, kOpeningFilm) == f.path + "/Base/VIDEO/Rage_Intro.MP4" && findFilm(f.path, kClosingFilm).empty());
    std::ofstream(f.path + "/Base/VIDEO/Rage_Intro.MP4", std::ios::trunc).flush();
    CHECK(findFilm(f.path, kOpeningFilm).empty());  // empty
    Settings s;
    s.music = 0, s.effects = 0.3f, s.voices = 0.6f;
    CHECK(filmVolume(s) == 0.6f);
    s.effects = s.voices = 0;
    CHECK(filmVolume(s) == 0);
}
