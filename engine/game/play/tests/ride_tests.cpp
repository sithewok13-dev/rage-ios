// Riding along with a camera of the level, and what scripts want to be heard.
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"
#include "engine/game/story/story.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

TEST(the_player_looks_around_from_a_camera_that_is_carried) {
    Rig r;
    CHECK(r.start(entity("ship", "idMover", at(0, 500, 200)) +
                  entity("camera", "idRotatableCamera", at(0, 500, 260) + "bindInfo = { bindParent = \"ship\"; } startingAngles = { pitch = 10; yaw = 70; } clampedMinAngles = { pitch = -35; yaw = -100; } clampedMaxAngles = { pitch = 35; yaw = 80; }")));
    r.run(0.5, forward());  // it may begin any moment
    World& w = r.game->world();
    const Vec3 stood = r.game->playerFeet();
    CHECK(length(Vec3{stood.x, stood.y, 0}) < 1);
    CHECK(!r.game->seated());
    w.activateByName("camera", w.player());
    r.run(0.1);
    CHECK(r.game->seated() && length(r.game->view().eye - Vec3{0, 500, 260}) < 0.1f);
    CHECK(std::fabs(r.game->view().yaw - radians(70)) < 0.01f && std::fabs(r.game->view().pitch + radians(10)) < 0.01f);
    GameInput in = forward();
    in.yaw = 1, in.pitch = 3;
    r.run(0.5, in);
    CHECK(std::fabs(r.game->view().yaw - radians(80)) < 0.01f && std::fabs(r.game->view().pitch - radians(35)) < 0.01f);
    CHECK(length(r.game->playerFeet() - stood) < 1);
    w.setTransform(w.find("ship")->id, {300, 500, 200}, Axis());
    r.run(0.1);
    CHECK(length(r.game->view().eye - Vec3{300, 500, 260}) < 0.1f);
    w.activateByName("camera", w.player());
    r.run(0.1);
    CHECK(!r.game->seated() && length(r.game->view().eye - r.game->playerEye()) < 1);
    r.run(0.5, forward());
    CHECK(length(r.game->playerFeet() - stood) > 50);
}

TEST(a_ride_that_stands_still_ends) {
    Rig r;
    CHECK(r.start(entity("ship", "idMover", at(0, 500, 200)) + entity("camera", "idRotatableCamera", at(0, 500, 260) + "bindInfo = { bindParent = \"ship\"; }")));
    World& w = r.game->world();
    w.activateByName("camera", w.player());
    for (int i = 0; i < 40; ++i) w.setTransform(w.find("ship")->id, {float(i), 500, 200}, Axis()), r.run(1);
    CHECK(r.game->seated());
    r.run(20);
    CHECK(!r.game->seated());
    const Vec3 stood = r.game->playerFeet();
    r.run(1, forward());
    CHECK(length(r.game->playerFeet() - stood) > 50);
}

// Set off once by a script, a gate or a switch, and never asked for again: a load must not make it quiet, and what was
// switched off must not begin again.
TEST(what_goes_on_and_on_is_heard_after_a_load_too) {
    Rig r;
    r.assets.map = "game/one";
    r.assets.nature = [](const std::string& s) { return SoundNature{s.find("loop") != std::string::npos, "motor"}; };
    CHECK(r.start(""));
    const std::string looping = "parms = { soundShaderFlags = \"SSF_LOOPING\"; }";
    const auto speaker = [&](const char* name, bool waits) { return entity(name, "idSound", at(900, 0, 0) + "soundShader = \"fan_loop\"; " + (waits ? "waitForTrigger = true; " : "") + looping); };
    r.assets.entities += speaker("fan", false) + speaker("siren", true) + speaker("radio", true) + speaker("band", true) + entity("gate", "idInfo", at(300, 0, 0)) + entity("mill", "idInfo", at(400, 0, 0)) + entity("shut", "idInfo", at(500, 0, 0));
    Story story(*r.assets.decls);
    GameOptions options;
    std::string error;
    options.story = &story;
    const auto enter = [&] {
        story.goTo("game/one", "");
        if (r.game->story()) r.game->store(), story.leave(r.game->world());
        else story.goThere();
        r.game = std::make_unique<Game>(r.assets);
        return r.game->start(options, error);
    };
    CHECK(enter());
    r.run(0.1);
    const auto emit = [&](Event::Type type, const char* who, const char* what, const char* with = "", float value = 0) {
        World& w = r.game->world();
        w.emit(type, w.find(who)->id, w.player(), what, with, value);
        r.run(1 / 60.0);
    };
    emit(Event::Type::DoorSound, "gate", "gate_loop"), emit(Event::Type::DoorSound, "shut", "shut_loop"), emit(Event::Type::DoorSound, "shut", "shut_end");
    emit(Event::Type::Signal, "mill", "script sound body", "mill_loop"), emit(Event::Type::Signal, "mill", "script sound voice", "creak");
    emit(Event::Type::Signal, "mill", "script fade body", "2", -6);
    r.game->world().activateByName("fan", r.game->world().player()), r.game->world().activateByName("siren", r.game->world().player());
    emit(Event::Type::Signal, "radio", "speaker on", "song_loop", 1);
    emit(Event::Type::Signal, "band", "speaker on", "music/maps/a/level_loop", 1);
    r.game->takeSounds();
    // And again from there: it must not get lost the second time.
    for (int round = 0; round < 2; ++round) {
        CHECK(enter() && enter());  // also before anything has happened there
        r.run(1 / 60.0);
        const std::vector<SoundCue> all = r.game->takeSounds();
        const auto count = [&](SoundCue::Kind kind, const std::string& sound) { return std::count_if(all.begin(), all.end(), [&](const SoundCue& c) { return c.kind == kind && c.sound == sound; }); };
        using Kind = SoundCue::Kind;
        const auto last = [&](const std::string& speaker) {
            Kind k = Kind::Move;
            for (const SoundCue& c : all)
                if (c.sound == speaker) k = c.kind;
            return k;
        };
        CHECK(count(Kind::Play, "gate_loop") == 1 && count(Kind::Play, "mill_loop") == 1 && count(Kind::Play, "shut_loop") == 0 && count(Kind::Play, "creak") == 0);
        for (const SoundCue& c : all) {
            if (c.sound == "gate_loop") CHECK(c.owner == uint64_t(r.game->world().find("gate")->id) && c.positioned && c.position.x == 300);
            if (c.kind == Kind::Fade) CHECK(c.volumeDb == -6 && c.channel == "body");
        }
        CHECK(last("fan") == Kind::EmitterStop && last("siren") == Kind::EmitterStart);
        CHECK(count(Kind::Speaker, "song_loop") == 1 && count(Kind::Play, "music/maps/a/level_loop") == 1);
        r.run(0.1), r.game->takeSounds();
    }
    // What was switched off can be switched on again, and who has the music can still end it.
    r.game->world().activateByName("fan", r.game->world().player());
    emit(Event::Type::Signal, "band", "speaker off", "");
    const std::vector<SoundCue> then = r.game->takeSounds();
    CHECK(std::any_of(then.begin(), then.end(), [](const SoundCue& c) { return c.kind == SoundCue::Kind::EmitterStart && c.sound == "fan"; }) && r.game->music().empty());
}

TEST(what_a_script_wants_to_be_heard_is) {
    Rig r;
    CHECK(r.start(entity("music", "idSound", at(900, 0, 0) + "waitForTrigger = true; parms = { soundShaderFlags = \"SSF_NO_OCCLUSION SSF_GLOBAL\"; }") + entity("box", "idInfo", at(300, 0, 0))));
    r.run(0.1);
    World& w = r.game->world();
    const auto say = [&](const char* who, const char* what, const char* with, float value = 0) {
        r.game->takeSounds();
        w.emit(Event::Type::Signal, w.find(who)->id, w.player(), what, with, value);
        r.run(1 / 60.0);
        return r.game->takeSounds();
    };
    std::vector<SoundCue> s = say("music", "speaker on", "tune", 1);
    CHECK(s.size() == 1 && s[0].kind == SoundCue::Kind::Speaker && s[0].sound == "tune" && s[0].channel == "music" && !s[0].positioned && s[0].loudspeaker);
    const SoundCue on = s[0];
    s = say("music", "speaker off", "");
    CHECK(s.size() == 2 && s[0].kind == SoundCue::Kind::Stop && s[0].owner == on.owner && s[1].kind == SoundCue::Kind::EmitterStop && s[1].sound == "music");
    // There is one music of a level, whoever asks for it.
    const auto plays = [](const std::vector<SoundCue>& all) { return std::count_if(all.begin(), all.end(), [](const SoundCue& c) { return c.kind == SoundCue::Kind::Play; }); };
    r.game->music("music/maps/b/level_two", true);
    s = say("music", "speaker on", "music/maps/a/level_one", 1);
    CHECK(plays(s) == 1 && s.back().sound == "music/maps/a/level_one" && s.back().loop && s.back().owner != on.owner && r.game->music() == "music/maps/a/level_one");
    CHECK(say("music", "speaker on", "music/maps/a/level_one", 1).empty());
    CHECK(plays(say("music", "speaker on", "music/maps/a/level_one_outro")) == 1 && r.game->music().empty());
    s = say("music", "speaker on", "music/maps/a/level_one", 1);
    s = say("music", "script fade any", "1", -60);
    CHECK(plays(s) == 0 && !s.empty() && s[0].owner != on.owner);
    CHECK(plays(say("music", "script fade any", "1", 0)) == 1 && r.game->music() == "music/maps/a/level_one");
    s = say("box", "script sound body", "creak");
    CHECK(s.size() == 1 && s[0].sound == "creak" && s[0].positioned && s[0].channel == "body");
    s = say("box", "script fade body", "2.5", -6);
    CHECK(s.size() == 1 && s[0].kind == SoundCue::Kind::Fade && s[0].channel == "body" && s[0].sound == "box" && s[0].volumeDb == -6 && s[0].seconds == 2.5f);
    // "Any" is every one of them.
    s = say("box", "script sound any", "creak");
    CHECK(s.size() == 1 && s[0].channel.empty());
    s = say("box", "script sound any", "");
    CHECK(s.size() == 1 && s[0].kind == SoundCue::Kind::Stop && s[0].channel.empty());
    // It goes along with what it comes from.
    w.setTransform(w.find("box")->id, {500, 0, 0}, Axis());
    r.game->takeSounds();
    r.run(0.2);
    s = r.game->takeSounds();
    CHECK(s.size() == 1 && s[0].kind == SoundCue::Kind::Move && s[0].position.x == 500 && s[0].owner == uint64_t(w.find("box")->id));
    s = say("box", "script say #str_name", "line");
    CHECK(s.size() == 1 && s[0].kind == SoundCue::Kind::Voice && s[0].sound == "line");
    // What says it matters to walls.
    r.game->takeSounds();
    for (const char* who : {"music", "box"}) r.game->speak("line", {}, uint64_t(w.find(who)->id));
    s = r.game->takeSounds();
    CHECK(s.size() == 2 && s[0].loudspeaker && !s[1].loudspeaker);
}
