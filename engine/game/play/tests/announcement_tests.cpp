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

// Some stand within what only the enemies cannot see through; a wall is another matter.
TEST(nobody_is_out_of_earshot_behind_what_only_hides_him) {
    for (const uint32_t what : {uint32_t(kContentsOpaque), uint32_t(kContentsSolid)}) {
        Rig r({{{-60, -100, 0}, {-50, 100, 200}, what}});
        r.files["job/jobs/fetch"] = "{ edit = { jobName = \"fetch\"; } }";
        r.files["aiplayerinteraction/talk/ann"] = "{ edit = { interactList = { num = 1; item[0] = { interactName = \"fetch\"; interactionJob = \"jobs/fetch\"; interactionJobVO = { jobOfferVO = \"vo/a\"; } } } } }";
        Story story(*r.assets.decls);
        story.newGame("game/test", "start");
        GameOptions o;
        o.story = &story;
        CHECK(r.start(entity("ann", "idAI2", at(-100, 0, 0) + "faction = { myFaction = \"faction/settlers\"; } aiEditable = { interactions = { playerInteraction = \"talk/ann\"; } }"), o));
        GameInput round;
        round.yaw = kPi;
        r.run(0.5, round);
        CHECK(r.game->people() && (r.game->people()->usable() != kNoEntity) == (what == kContentsOpaque));
    }
}

// What a new job is about comes once nobody says anything, also after a load, and once.
TEST(a_new_job_is_told_of_after_the_words) {
    for (const bool load : {false, true}) {
        Rig r;
        r.files["job/jobs/fetch"] = "{ edit = { jobName = \"fetch\"; jobSummary = \"about it\"; } }";
        Story story(*r.assets.decls);
        story.newGame("game/test", "start");
        GameOptions o;
        o.story = &story;
        CHECK(r.start("", o));
        r.run(0.1);
        story.jobs().setState("jobs/fetch", JobState::Accepted, "game/test");
        Notice n{};
        n.kind = Notice::Kind::JobAccepted, n.key = "fetch", n.decl = "jobs/fetch";
        story.tellLater(n);
        n.kind = Notice::Kind::JobReady;
        story.tellLater(n);
        r.run(0.3);
        CHECK(r.game->hud().title.empty());  // he may be about to speak
        if (load) {
            r.game->store();
            CHECK(r.start("", o));
        }
        r.run(1);
        CHECK(r.logged("tells of jobs/fetch") == 1 && r.game->hud().title == "fetch");
        r.run(7);
        CHECK(r.game->hud().title == "Ready to hand in");
        r.run(15);
        CHECK(r.logged("tells of jobs/fetch") == 1 && r.game->hud().title.empty());
    }
}

// Somebody stands before the player and has a job for him.
TEST(announcements_wait_for_talks_and_go_quieter_for_them) {
    Rig r;
    r.files["job/jobs/fetch"] = "{ edit = { jobName = \"fetch\"; } }";
    r.files["aiplayerinteraction/talk/ann"] = "{ edit = { interactList = { num = 1; item[0] = { interactName = \"fetch\"; interactionJob = \"jobs/fetch\"; interactionJobVO = { jobOfferVO = \"vo/a\"; } } } } }";
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    CHECK(r.start(speaker("horn_a") + speaker("horn_b") +
                  entity("ann", "idAI2", at(-90, 0, 0) + "faction = { myFaction = \"faction/settlers\"; } aiEditable = { interactions = { playerInteraction = \"talk/ann\"; } }") +
                  entity("mayor", "idAnnouncementManager", std::string(kTwoSpeakers) + "startDelay = 1; iterationDelay = 10; announcementsVO = { num = 1; item[0] = \"one\"; }"), o));
    std::vector<SoundCue> heard;
    const auto run = [&](double seconds, GameInput in = {}) {
        heard.clear();
        for (int i = 0; i < int(seconds * 60 + 0.5); ++i) {
            r.run(1 / 60.0, in);
            in = {};
            for (const SoundCue& c : r.game->takeSounds())
                if (c.kind == SoundCue::Kind::Announce || c.kind == SoundCue::Kind::Fade) heard.push_back(c);
        }
    };
    GameInput round, use;
    round.yaw = kPi, use.use = true;
    run(0.5, round);
    CHECK(r.game->people() != nullptr);
    if (!r.game->people()) return;
    CHECK(r.game->people()->usable() != kNoEntity);
    run(8);
    CHECK(heard.empty());  // it waits as long as he stands before her
    run(4, round);
    CHECK(heard.size() == 2 && heard[0].kind == SoundCue::Kind::Announce);
    run(1, round);
    CHECK(heard.empty());
    run(1, use);
    CHECK(r.game->people()->offer() != nullptr);
    CHECK(heard.size() == 2);
    for (const SoundCue& c : heard) CHECK(c.kind == SoundCue::Kind::Fade && c.volumeDb < -6 && c.owner != 0 && (c.sound == "horn_a" || c.sound == "horn_b"));
    GameInput yes;
    yes.accept = true;
    run(1, yes);
    CHECK(!r.game->people()->offer());
    CHECK(heard.size() == 2);
    for (const SoundCue& c : heard) CHECK(c.kind == SoundCue::Kind::Fade && c.volumeDb == 0);
}
