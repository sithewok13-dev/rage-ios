// Loudspeakers that speak by themselves; see announcement_part.cpp. The lines are made up.
#include <algorithm>
#include <set>

#include "engine/game/play/game_sound.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

std::string speaker(const std::string& name) { return entity(name, "idSound", at(200, 0, 60) + "waitForTrigger = true; parms = { maxDistance = 2000; }"); }
std::string onLayer(const std::string& layer, std::string text) { return text.insert(text.find('{') + 1, "\nlayers { \"" + layer + "\" }"); }

const char* const kTwoSpeakers = "targets = { num = 3; item[0] = \"horn_a\"; item[1] = \"horn_b\"; item[2] = \"nobody\"; }\n";

struct Said {
    double at;
    std::string sound, from;
};
// Runs the game and takes down what is announced.
std::vector<Said> listen(Rig& r, double seconds) {
    std::vector<Said> out;
    for (int i = 0; i < int(seconds * 60 + 0.5); ++i) {
        r.run(1 / 60.0);
        for (const SoundCue& c : r.game->takeSounds())
            if (c.kind == SoundCue::Kind::Announce) out.push_back({r.game->seconds(), c.sound, c.channel});
    }
    return out;
}

}  // namespace

TEST(announcements_come_from_all_speakers_with_pauses) {
    Rig r;
    CHECK(r.start(speaker("horn_a") + speaker("horn_b") +
                  entity("mayor", "idAnnouncementManager", std::string(kTwoSpeakers) + "startDelay = 3; startDelayVariance = 2; iterationDelay = 10; iterationVariance = 4; firstAnnouncementVO = \"hello\";"
                                                           " announcementsVO = { num = 3; item[0] = \"one\"; item[1] = \"two\"; item[2] = \"three\"; }")));
    const std::vector<Said> all = listen(r, 200);
    CHECK(all.size() >= 16 && all.size() % 2 == 0);
    if (all.size() < 4) return;
    CHECK(all[0].at >= 2.9 && all[0].at <= 5.2 && all[0].sound == "hello");
    std::set<std::string> sounds;
    for (size_t i = 0; i + 1 < all.size(); i += 2) {
        CHECK(all[i].from == "horn_a" && all[i + 1].from == "horn_b" && all[i].sound == all[i + 1].sound && all[i].at == all[i + 1].at);
        sounds.insert(all[i].sound);
        if (i == 0) continue;
        CHECK(all[i].sound != all[i - 2].sound);  // never twice in a row
        CHECK(all[i].at - all[i - 2].at >= 9.9);
    }
    CHECK(sounds.size() == 4);
}

TEST(announcements_go_with_their_layer) {
    Rig r;
    CHECK(r.start(speaker("horn_a") + speaker("horn_b") +
                  onLayer("later", entity("mayor", "idAnnouncementManager", std::string(kTwoSpeakers) + "iterationDelay = 5; announcementsVO = { num = 1; item[0] = \"one\"; }"))));
    CHECK(listen(r, 30).empty());
    r.game->world().changeLayers({}, {"later"});
    CHECK(listen(r, 60).size() >= 4);
    r.game->world().changeLayers({"later"}, {});
    CHECK(listen(r, 60).empty());
}

TEST(announcements_with_odd_values) {
    Rig r;
    CHECK(r.start(entity("a", "idAnnouncementManager", "") + entity("b", "idAnnouncementManager", "announcementsVO = { num = 2; item[0] = \"one\"; }") +
                  entity("c", "idAnnouncementManager", std::string(kTwoSpeakers) + "startDelay = -9; iterationDelay = -1e30; iterationVariance = 1e30; chancePerIteration = 7; announcementsVO = { num = 1; item[0] = \"one\"; }") +
                  entity("d", "idAnnouncementManager", std::string(kTwoSpeakers) + "chancePerIteration = 0; announcementsVO = { num = 1; item[0] = \"never\"; }") + speaker("horn_a")));
    const std::vector<Said> all = listen(r, 20);
    CHECK(!all.empty() && std::none_of(all.begin(), all.end(), [](const Said& s) { return s.sound == "never" || s.from != "horn_a"; }));
}

TEST(the_first_announcement_is_only_said_once_and_old_saves_load) {
    const std::string level = speaker("horn_a") + speaker("horn_b") +
                              entity("mayor", "idAnnouncementManager", std::string(kTwoSpeakers) + "iterationDelay = 5; firstAnnouncementVO = \"hello\"; announcementsVO = { num = 1; item[0] = \"one\"; }");
    Rig r;
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    CHECK(r.start(level, o));
    std::vector<Said> all = listen(r, 3);
    CHECK(!all.empty() && all[0].sound == "hello");
    r.game->store();
    size_t kept = 0;
    for (const auto& [key, bytes] : story.extras()) kept += key.find("part announcements") == 0;
    CHECK(kept == 1);
    CHECK(r.start(level, o));
    all = listen(r, 3);
    CHECK(!all.empty() && all[0].sound == "one");
    // A save from before there were any, and one that is damaged.
    for (const bool damaged : {false, true}) {
        r.game->store();
        for (auto it = story.extras().begin(); it != story.extras().end();)
            if (it->first.find("part announcements") != 0) ++it;
            else if (damaged) it->second = {200, 1, 2}, ++it;
            else it = story.extras().erase(it);
        CHECK(r.start(level, o));
        all = listen(r, 3);
        CHECK(!all.empty() && all[0].sound == "hello");
    }
}

TEST(sound_does_not_change_how_the_game_goes_on) {
    const std::string level = speaker("horn_a") + entity("room", "idSoundEnvironment", at(100, 0, 60) + "parms = { RoomGain = -5; DecayTime = 300; }") +
                              entity("mayor", "idAnnouncementManager", std::string(kTwoSpeakers) + "iterationDelay = 2; announcementsVO = { num = 1; item[0] = \"one\"; }");
    Rig with, without;
    CHECK(with.start(level) && without.start(""));
    GameSound sound(with.assets);
    sound.system().setEcho(0.5f);
    sound.begin(*with.game);
    for (int i = 0; i < 600; ++i) {
        with.run(1 / 60.0), without.run(1 / 60.0);
        sound.update(1 / 60.0f, *with.game);
        float l[800], r[800];
        sound.mixer().render(l, r, 800);
    }
    CHECK(with.game->rng() == without.game->rng());
    CHECK(length(with.game->playerFeet() - without.game->playerFeet()) == 0);
}
