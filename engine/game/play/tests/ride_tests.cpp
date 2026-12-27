// Riding along with a camera of the level, and what scripts want to be heard.
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"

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
    CHECK(s.size() == 1 && s[0].kind == SoundCue::Kind::Play && s[0].sound == "tune" && !s[0].positioned);
    const SoundCue on = s[0];
    s = say("music", "speaker off", "");
    CHECK(s.size() == 1 && s[0].kind == SoundCue::Kind::Stop && s[0].owner == on.owner && s[0].channel == on.channel);
    // There is one music of a level, whoever asks for it.
    const auto plays = [](const std::vector<SoundCue>& all) { return std::count_if(all.begin(), all.end(), [](const SoundCue& c) { return c.kind == SoundCue::Kind::Play; }); };
    r.game->music("music/maps/b/level_two", true);
    s = say("music", "speaker on", "music/maps/a/level_one", 1);
    CHECK(plays(s) == 1 && s.back().sound == "music/maps/a/level_one" && s.back().loop && s.back().owner != on.owner && r.game->music() == "music/maps/a/level_one");
    CHECK(say("music", "speaker on", "music/maps/a/level_one", 1).empty());
    CHECK(plays(say("music", "speaker on", "music/maps/a/level_one_outro")) == 1 && r.game->music().empty());
    s = say("music", "script fade SND_CHANNEL_ANY", "", -60);
    CHECK(plays(s) == 0 && !s.empty() && s[0].owner != on.owner);
    s = say("box", "script sound SND_CHANNEL_BODY", "creak");
    CHECK(s.size() == 1 && s[0].sound == "creak" && s[0].positioned && s[0].channel == "SND_CHANNEL_BODY");
    CHECK(say("box", "script fade SND_CHANNEL_BODY", "", -6).empty() && say("box", "script fade SND_CHANNEL_BODY", "", -60).size() == 1);
    s = say("box", "script say #str_name", "line");
    CHECK(s.size() == 1 && s[0].kind == SoundCue::Kind::Voice && s[0].sound == "line");
}
