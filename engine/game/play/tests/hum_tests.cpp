// What goes on and on for as long as its cause does.
#include "engine/game/play/tests/rig.h"
#include "engine/game/world/entities.h"

using namespace rig;

namespace {

struct Humming : Rig {
    Humming() {
        for (const char* s : {"motor", "whirl"}) files[std::string("sound/") + s] = "{ edit = { parms = { soundShaderFlags = \"SSF_LOOPING\"; } } }";
        for (const char* s : {"chatter", "in", "goes", "out"}) files[std::string("sound/") + s] = "{ edit = { parms = { maxDistance = 100; } } }";
    }
    int hums(const std::string& sound) const {
        int n = 0;
        for (const Game::Hum& h : game->hums()) n += *h.sound == sound;
        return n;
    }
    std::string heard() {
        std::string s;
        for (const SoundCue& c : game->takeSounds())
            if (c.kind == SoundCue::Kind::Play && (c.sound == "in" || c.sound == "goes" || c.sound == "out")) s += c.sound + " ";
        return s;
    }
};

}  // namespace

TEST(a_motor_is_heard_until_its_machine_is_dead) {
    Humming r;
    const auto bot = [](const char* name, int x, const char* sound) { return entity(name, "idAI2", at(x, 1000, 0) + "aiEditable = { sounds = { sndAmbient = \"" + sound + "\"; } }"); };
    CHECK(r.start(bot("bot", 300, "motor") + bot("far", -4900, "motor") + bot("talker", 500, "chatter") + bot("none", 700, "unknown")));
    r.run(0.1);
    CHECK(r.hums("motor") == 1 && r.game->hums().size() == 1);
    r.game->world().damage(r.game->world().find("bot")->id, 10000, kNoEntity);
    r.run(0.1);
    CHECK(r.game->hums().empty());
}

TEST(a_mover_is_heard_as_it_starts_goes_and_slows_down) {
    Humming r;
    const std::string times = "move_time = 4; acceltime = 1; deceltime = 1; ";
    CHECK(r.start(entity("wheel", "idMover", at(300, 0, 0) + times + "sndAccel = \"in\"; sndMove = \"goes\"; sndDecel = \"out\";") +
                  entity("storm", "idMover", at(600, 0, 0) + times + "sndAccel = \"whirl\"; sndMove = \"whirl\"; sndDecel = \"out\"; flags = { hide = true; }") +
                  entity("lever", "idMover", at(900, 0, 0) + "move_time = 0.5; sndMove = \"goes\";") + entity("silent", "idMover", at(900, 0, 0))));
    const auto move = [&](const char* name) {
        Entity* e = r.game->world().find(name);
        moverOf(e)->moveTo(r.game->world(), *e, e->origin + Vec3{0, 0, 100});
    };
    r.run(0.5);
    CHECK(r.heard().empty() && r.game->hums().empty());
    move("wheel"), r.run(0.5);
    CHECK(r.heard() == "in ");
    r.run(1.5);
    CHECK(r.heard() == "goes ");
    r.run(1.5);
    CHECK(r.heard() == "out ");
    r.run(1), move("silent"), r.run(2);
    CHECK(r.heard().empty() && r.game->hums().empty());
    move("lever"), r.run(1);
    CHECK(r.heard() == "goes ");
    // One that loops goes on without a break from the first to the other, wherever the mover is seen or not.
    move("storm");
    for (int i = 0; i < 28; ++i) {
        r.run(0.1);
        CHECK(r.hums("whirl") == 1);
    }
    CHECK(r.heard().empty());
    r.run(0.5);
    CHECK(r.game->hums().empty() && r.heard() == "out ");
}

TEST(what_a_script_moves_is_heard_too) {
    Humming r;
    r.assets.script = "object whirl { void onTrigger( entity a ); };\nvoid whirl::onTrigger( entity a ) { self.time( 4 ); self.accelTime( 1 ); self.decelTime( 1 ); self.move( DIR_UP, 100 ); }\n";
    CHECK(r.start(entity("world", "idWorldspawn", "") + entity("storm", "idMover", at(600, 0, 0) + "scriptObject = { type = \"whirl\"; } sndAccel = \"whirl\"; sndMove = \"whirl\"; sndDecel = \"out\";")));
    r.run(0.5);
    CHECK(r.game->hums().empty());
    r.game->world().activateByName("storm", r.game->world().player());
    r.run(0.2);
    CHECK(r.hums("whirl") == 1);
    r.run(2.5);
    CHECK(r.hums("whirl") == 1 && r.heard().empty());
    r.run(0.7);
    CHECK(r.game->hums().empty() && r.heard() == "out ");
}

TEST(what_a_script_lets_sound_with_a_move_is_heard_once) {
    Humming r;
    r.assets.script = "object lift { void onTrigger( entity a ); };\nvoid lift::onTrigger( entity a ) { self.startSoundShader( \"in\", 1 ); self.time( 2 ); self.move( DIR_UP, 100 ); }\n";
    CHECK(r.start(entity("world", "idWorldspawn", "") + entity("arm", "idMover", at(600, 0, 0) + "scriptObject = { type = \"lift\"; } sndAccel = \"in\"; sndMove = \"goes\";")));
    r.run(0.5);
    r.game->world().activateByName("arm", r.game->world().player());
    r.run(0.5);
    const std::string s = r.heard();
    CHECK(s == "in goes " || s == "goes in ");
}
