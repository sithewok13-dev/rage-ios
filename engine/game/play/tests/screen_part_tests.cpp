// Consoles in a level: when their pictures are made, and what they are told. See screen_part.cpp.
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/world/entities_regime.h"
#include "engine/swf/tests/screen_build.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

// Red; green when it is offline; blue once it was set off, with a sound and a voice.
screens::Bytes console() {
    using namespace screens;
    Timeline shown, main;
    const auto put = [](int character, bool move) {
        Placing p;
        p.character = character, p.move = move;
        return place(p);
    };
    shown.frames = {{put(1, false), Code().stop().record()}, {removal(1), put(2, false)}, {removal(1), put(3, false)}};
    shown.labels = {{2, "off"}, {3, "set"}};
    Code offline, c;
    offline.send("it", "gotoAndStop", "off");
    Code change;  // only when the second number is 3
    change.local(2).push(3).op(0x49).op(0x12).op(0x9d, Out().lu16(uint32_t(offline.o.b.size())).b).o.add(offline.o.b);
    c.function("changeState", 2, change).function("triggered", 0, Code().send("it", "gotoAndStop", "set").say("playSound", "gui/beep").say("playSound", "vo/somebody"));
    Placing it;
    it.character = 4, it.name = "it";
    main.frames = {{place(it), c.record()}};
    return screen(main, {rectangle(64, 64, {255, 0, 0, 255}), rectangle(64, 64, {0, 255, 0, 255}), rectangle(64, 64, {0, 0, 255, 128}), sprite(shown)});
}

struct Consoles : Rig {
    int reads = 0;
    Consoles() {
        assets.screenFiles = [this](const std::string& path, std::vector<uint8_t>& out, std::string& error) {
            ++reads;
            if (path == "generated/swf/a.bswf") return out = console(), true;
            return error = path + " is missing", false;
        };
        for (const char* n : {"near", "far", "bad"}) assets.consoles[n] = {7, {0, 0, 50}};
    }
    // "none", or the colour in the middle.
    std::string shows() {
        DynamicFrame f;
        game->draw(f);
        if (f.pictures.empty()) return "none";
        const MovingPicture& p = f.pictures[0];
        Texture t;
        t.width = t.height = kScreenSize;
        t.data.resize(layoutMips(t, fullMipCount(kScreenSize, kScreenSize)));
        CHECK(f.pictures.size() == 1 && p.texture == 7 && p.stamp != 0 && p.pixels && usable({0, 1, p.pixels}, {t}));
        version = p.stamp;
        // The smaller ones show the same in the middle.
        const MipLevel& small = t.mips[3];
        const size_t large = (size_t(kScreenSize / 2 + 16) * kScreenSize + kScreenSize / 2 + 16) * 4, little = small.offset + (size_t(small.height / 2 + 2) * small.width + small.width / 2 + 2) * 4;
        for (size_t k = 0; k < 4; ++k) CHECK(std::abs(int((*p.pixels)[large + k]) - int((*p.pixels)[little + k])) < 3);
        const uint8_t* c = &(*p.pixels)[(size_t(kScreenSize / 2) * kScreenSize + kScreenSize / 2) * 4];
        return c[0] > 250 && c[3] == 255 ? "red" : c[1] > 250 && c[3] == 255 ? "green" : c[2] > 250 && c[3] == 128 ? "blue" : "?";
    }
    uint64_t version = 0;
};

std::string gui(const std::string& name, int x, const std::string& file, const std::string& more = {}) {
    return entity(name, "idGuiEntity", at(x, 0, 0) + "guiSwf = \"swf/" + file + ".swf\"; " + more);
}

}  // namespace

TEST(a_console_shows_what_becomes_of_it) {
    Consoles r;
    CHECK(r.start(gui("near", 300, "a", "initialState = \"INIT_STATE_READY\"; usable = true;") + gui("far", 4900, "a")));
    CHECK(r.shows() == "none");
    r.run(1);
    CHECK(r.shows() == "red");
    const uint64_t first = r.version;
    r.run(1);
    CHECK(r.shows() == "red" && r.version == first);  // nothing new, so not painted again
    r.game->takeSounds();
    World& w = r.game->world();
    Entity* e = w.find("near");
    screenOf(e)->moveToState(w, *e, ScreenLogic::State::Offline);
    r.run(0.2);
    CHECK(r.shows() == "green" && r.version != first);
    w.activateByName("near", w.player());
    r.run(0.2);
    CHECK(r.shows() == "blue");
    int beeps = 0, voices = 0;
    for (const SoundCue& s : r.game->takeSounds()) beeps += s.sound == "gui/beep", voices += s.sound == "vo/somebody";
    CHECK(beeps == 1 && voices == 0);
    e->hidden = true;
    CHECK(r.shows() == "none");
}

TEST(a_console_behind_the_player_is_not_painted) {
    Consoles r;
    CHECK(r.start(gui("near", -600, "a")));
    r.run(1);
    CHECK(r.reads > 0 && r.shows() == "none");
    GameInput turn;
    turn.yaw = kPi;
    r.run(1.0 / 60, turn);
    r.run(0.3);
    CHECK(r.shows() == "red");
}

TEST(a_console_without_its_file_stays_dark) {
    Consoles r;
    CHECK(r.start(gui("bad", 300, "missing")));
    r.run(3);
    CHECK(r.shows() == "none" && r.reads == 1 && r.logged("generated/swf/missing.bswf is missing") == 1);
}

TEST(a_console_that_was_set_off_is_so_after_loading) {
    Consoles r;
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    const std::string level = gui("near", 300, "a");
    CHECK(r.start(level, o));
    r.game->world().activateByName("near", r.game->world().player());
    r.run(2);
    CHECK(r.shows() == "blue");
    r.game->store();
    CHECK(r.start(level, o));
    r.run(1);
    CHECK(r.shows() == "blue");
    for (const SoundCue& s : r.game->takeSounds()) CHECK(s.sound != "gui/beep");  // that was then
    // Saves from before there were screens, and broken ones.
    for (const std::vector<uint8_t>& bytes : {std::vector<uint8_t>{}, {255, 255, 255, 255}, {2, 0, 0, 0, 1}}) {
        story.extras()["part consoles game/test"] = bytes;
        CHECK(r.start(level, o));
        r.run(1);
        CHECK(r.shows() == "red");
    }
    story.extras().erase("part consoles game/test");
    CHECK(r.start(level, o));
    r.run(1);
    CHECK(r.shows() == "red");
}
