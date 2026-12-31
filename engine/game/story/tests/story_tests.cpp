// Tests of the campaign around the levels: talking, jobs, travel and saves. All data here is made up.
#include "tests/check.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>

#include <unistd.h>

#include "engine/audio/sound_library.h"
#include "engine/game/story/people.h"
#include "engine/game/story/story_steps.h"
#include "engine/game/story/save_file.h"

using namespace rage;
using namespace rage::game;
using What = TalkChoice::What;

namespace {

using Files = std::map<std::string, std::string>;

DeclLibrary::Reader sourceOf(const Files& files) {
    return [&files](const std::string& type, const std::string& name, std::string& text) {
        const auto it = files.find(type + "/" + name);
        if (it == files.end()) return false;
        text = it->second;
        return true;
    };
}

std::string entity(const std::string& name, const std::string& cls, const std::string& edit, const std::string& layer = {}) {
    return "entity {\n" + (layer.empty() ? "" : "layers { \"" + layer + "\" }\n") + "entityDef " + name + " {\ninherit = \"none\"; class = \"" + cls +
           "\"; expandInheritance = false; edit = {\n" + edit + "\n}\n}\n}\n";
}
std::string at(int x, int y) { return "spawnPosition = { x = " + std::to_string(x) + "; y = " + std::to_string(y) + "; }\n"; }
const std::string kBox = "clipModelInfo = { clipModelName = \"test/box\"; }\n";

const char* const kJob = "jobs/fetch";

// Two levels and somebody with a job: find the cup in the other level.
Files campaign() {
    Files f;
    f["entitydef/none"] = "{ edit = { } }";
    f["job/jobs/support/support_game_start"] = "{ edit = { jobLayerInfo = { completeLayers = { num = 1; item[0] = \"lay/new\"; } } } }";
    f["job/jobs/fetch"] =
        "{ edit = { jobNameId = \"#fetch\"; jobSummaryId = \"#summary\";"
        " completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"inventory/cup\"; count = 1; } }"
        " acceptRewards = { num = 1; item[0] = { reward = \"JOBREWARD_ITEM\"; inventoryDecl = \"inventory/coin\"; count = 5; } }"
        " rewards = { num = 2; item[0] = { reward = \"JOBREWARD_ITEM\"; inventoryDecl = \"inventory/coin\"; count = 10; }"
        " item[1] = { reward = \"JOBREWARD_ITEM_REMOVE\"; inventoryDecl = \"inventory/cup\"; count = 1; } }"
        " jobLayerInfo = { acceptLayers = { num = 1; item[0] = \"lay/cup\"; } acceptLayersRemove = { num = 1; item[0] = \"lay/new\"; } } } }";
    f["inventoryitem/inventory/coin"] = "{ edit = { displayName = \"#coin\"; } }";
    f["aiplayerinteraction/talk/ann"] =
        "{ edit = { approachRadius = 150; departureRadius = 300; interactList = { num = 2;"
        " item[0] = { interactName = \"Fetch\"; approachVO = \"vo/hey\"; interactionJob = \"jobs/fetch\"; interactionJobVO = {"
        " jobOfferVO = \"vo/offer\"; jobEndVO = \"vo/end\"; jobByeVO = \"vo/bye\"; jobInProgressVO = \"vo/progress\"; jobCompleteVO = \"vo/thanks\"; } }"
        " item[1] = { interactName = \"Tale\"; messageVO = \"vo/tale\"; messageTriggerEnt = \"bell\"; isAvailableCondition = { num = 1;"
        " item[0] = { condition = \"INTERACTIONCONDITION_JOB\"; jobDecl = \"jobs/fetch\"; } } } } } }";
    f["map/town"] = entity("spot_a", "idPlayerStart", at(0, 0)) + entity("spot_b", "idPlayerStart", at(900, 0)) +
                    entity("ann", "idAI2", at(100, 0) + "npcName = \"#ann\"; aiEditable = { interactions = { playerInteraction = \"talk/ann\"; } }") +
                    entity("bell", "idTarget_GameStateIntSet", at(0, 50) + "gameStateDecl = \"state/bell\"; value = 3;") +
                    entity("knife", "idProp2", at(0, 90) + "inventoryDecl = \"weapon/knife\"; requiredJobDecl = \"jobs/fetch\";", "lay/new") +
                    entity("shop", "idVolume_ShowGui_Leveltransition", at(1000, 0) + kBox + "targets = { num = 1; item[0] = \"shelves\"; }") + entity("shelves", "idTarget_ShowGui", "") +
                    entity("way", "idVolume_ShowGui_Leveltransition", at(1000, 0) + kBox + "targets = { num = 1; item[0] = \"to_cave\"; }") +
                    entity("to_cave", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/cave\"; spawnSpot = \"mouth\";");
    f["map/game/cave"] = entity("other", "idPlayerStart", at(700, 0)) + entity("mouth", "idPlayerStart", at(50, 0)) +
                    entity("cup", "idProp2", at(100, 0) + "inventoryDecl = \"inventory/cup\";", "lay/cup");
    return f;
}

bool boxes(const std::string& name, ClipVolume& v) {
    if (name != "test/box") return false;
    v.pieces.push_back({{{-50, -50, 0}, {50, 50, 100}}, {}});
    return true;
}

struct Rig {
    Files files = campaign();
    DeclLibrary decls{sourceOf(files)};
    Story story{decls};
    std::unique_ptr<World> world;
    std::unique_ptr<People> people;
    Listener who;
    std::vector<std::string> cues, subtitles;
    bool task = false;  // the last of them
    std::vector<Notice> notices;

    bool enter(std::string* problem = nullptr) {
        world = std::make_unique<World>(decls, story.jobs());
        std::string error;
        const std::string text = "Version 3\n" + files["map/" + story.map()];
        if (!world->load(text, "game/" + story.map(), boxes, story.worldOptions(), error)) return std::printf("%s\n", error.c_str()), false;
        const bool ok = story.entered(*world, problem);
        PeopleSources s;
        s.line = [](const std::string& vo, uint32_t, VoiceLine& out) {
            out.textKey = "#" + vo, out.sample = vo + ".wav", out.seconds = 1;
            return true;
        };
        people = std::make_unique<People>(s, story, decls);
        people->enter(*world);
        if (const Entity* p = world->get(world->player())) look(p->origin, 0);
        return ok;
    }
    void look(Vec3 feet, float yaw) { who.feet = feet, who.eye = feet + Vec3{0, 0, 70}, who.yaw = yaw; }
    void steps(int n) {
        while (n--) {
            people->step(*world, who);
            world->step();
            story.handle(world->takeEvents());
            story.step(*world);
            for (const Notice& x : story.takeNotices()) notices.push_back(x);
            for (const SpeechCue& c : people->takeCues()) cues.push_back(c.sample), task = c.task;
            const std::string s = people->subtitle().text;
            if (!s.empty() && (subtitles.empty() || subtitles.back() != s)) subtitles.push_back(s);
        }
    }
    Person& ann() { return *people->find(world->find("ann")->id); }
    // Saves and loads into another rig, as after a restart.
    std::unique_ptr<Rig> again() {
        auto r = std::make_unique<Rig>();
        r->files = files;
        std::string error, problem;
        CHECK(r->story.load(story.save(*world, 5), error));
        CHECK(r->enter(&problem) && problem.empty());
        CHECK(r->story.save(*r->world, 5) == story.save(*world, 5));
        return r;
    }
};

struct Bytes {
    std::vector<uint8_t> b;
    Bytes& n(uint32_t v, int bytes) {
        while (bytes--) b.push_back(uint8_t(v >> (8 * bytes)));
        return *this;
    }
    Bytes& s(const std::string& t) {
        for (int i = 0; i < 4; ++i) b.push_back(uint8_t(t.size() >> (8 * i)));
        b.insert(b.end(), t.begin(), t.end());
        return *this;
    }
    Bytes& raw(const std::string& t) { return b.insert(b.end(), t.begin(), t.end()), *this; }
    Bytes& zero(int k) { return b.insert(b.end(), size_t(k), 0), *this; }
};

std::vector<uint8_t> voiceTrack() {
    Bytes line;
    line.raw("\x1fRTV").n(1, 4).s("shapes").s("#str_hello").zero(8).s("vo/hello").zero(8).s("nod").zero(46).n(1500, 4).zero(2);
    line.n(1, 2).zero(2).n(1, 2).zero(4);
    line.n(2, 4).n(400, 4).n(100, 2).n(3, 1).n(50, 2).n(255, 1).n(100, 4).n(200, 2).n(1, 1).n(20, 2).n(51, 1);
    line.n(0, 4).n(1, 4).n(100, 4).n(300, 2).s("hello").n(1, 4).zero(7);
    line.n(1, 4).n(250, 4).n(1, 2).s("wave").n(7, 2).n(100, 2).n(200, 2).n(4096, 4).n(0, 1);
    Bytes file;
    file.raw("\x1fVTR").n(2, 4);
    file.raw("german").zero(10).n(0, 4).n(56, 4);
    file.raw("english").zero(9).n(uint32_t(line.b.size()), 4).n(56, 4);
    file.b.insert(file.b.end(), line.b.begin(), line.b.end());
    return file.b;
}

}  // namespace

TEST(voice_tracks) {
    const std::vector<uint8_t> file = voiceTrack();
    VoiceLine v;
    std::string error;
    CHECK(parseVoiceTrack(file, "english", v, error));
    CHECK(v.textKey == "#str_hello" && v.sample == "sound/vo/hello.wav" && v.gesture == "nod" && std::fabs(v.seconds - 1.5f) < 1e-5f);
    CHECK(sampleInVoiceTrack(file, "english") == v.sample && sampleInVoiceTrack(file, "german").empty() && sampleInVoiceTrack(file, "french").empty());
    CHECK(v.visemes.size() == 2 && v.visemes[0].shape == 1 && v.visemes[1].shape == 3 && v.visemes[1].weight == 1);
    CHECK(v.words.size() == 1 && v.words[0].text == "hello");
    CHECK(v.gestures.size() == 1 && v.gestures[0].clip == "wave" && v.gestures[0].channel == 7 && v.gestures[0].start == 0.25f);
    CHECK(!parseVoiceTrack(file, "french", v, error) && !parseVoiceTrack(file, "german", v, error));
    for (size_t n = 0; n < file.size(); ++n) CHECK(!parseVoiceTrack({file.begin(), file.begin() + long(n)}, "english", v, error) && sampleInVoiceTrack({file.begin(), file.begin() + long(n)}, "english").empty());
    // Any byte may be wrong; it only must not crash.
    for (size_t i = 0; i < file.size(); ++i)
        for (const uint8_t x : {0xff, 0x80, 0x01}) {
            std::vector<uint8_t> bad = file;
            bad[i] ^= x;
            parseVoiceTrack(bad, "english", v, error), sampleInVoiceTrack(bad, "english");
        }
}

TEST(lines_that_take_longer_than_their_recordings) {
    VoiceLine usual;
    usual.seconds = 3, usual.words = {{0, 1, "one"}, {2, 0.9f, "two"}};
    usual.visemes = {{0, 1, 0, 1, 1}, {2.5f, 0.4f, 0, 1, 1}};
    VoiceLine l = usual;
    fitToRecording(l, 2.9f), CHECK(l.seconds == 3 && l.shown == 0 && l.words.size() == 2);
    fitToRecording(l, 0), CHECK(l.seconds == 3 && l.shown == 0);  // there is none
    // A pause at the end: whoever speaks still takes his time, only the text goes.
    l.seconds = 7;
    fitToRecording(l, 3);
    CHECK(l.seconds == 7 && l.shown == 3.5f && l.words.size() == 2);
    CHECK(subtitlePart("Hello.", l, 3.4f) == "Hello." && subtitlePart("Hello.", l, 3.6f).empty());
    // The recording was cut later on.
    l = usual;
    fitToRecording(l, 1);
    CHECK(l.seconds == 1.5f && l.words.empty() && l.visemes.size() == 1);
}

TEST(ways_through_an_animation_web) {
    const auto node = [](const std::string& name, const char* wrap, const std::string& edges) {
        return "node \"" + name + "\" { blendTrees { tree { anims { alias {\nname \"clip_" + name + "\"\nwrap " + wrap + "\n} } } } edges { " + edges + " } }\n";
    };
    const auto edge = [](const char* state, const char* web) { return std::string("edge {\ntoState \"") + state + "\"\ntoSubWeb \"" + web + "\"\n} "; };
    Files f;
    f["animweb/w"] = "{ subWebs { subWeb \"stand\" {\n" + node("idle", "WRAP_REPEAT", edge("idle_interact_into", "stand") + edge("nod", "more") + edge("gone", "more")) +
                     node("idle_interact_into", "WRAP_CLAMP", edge("idle_interact", "stand")) + node("idle_interact", "WRAP_REPEAT", edge("idle", "stand")) +
                     "} subWeb \"more\" { " + node("nod", "WRAP_CLAMP", edge("idle", "stand")) + node("alone", "WRAP_CLAMP", "") + "} } }";
    f["animweb/empty"] = "{ }";
    DeclLibrary decls(sourceOf(f));
    const Field* decl = decls.find("animweb", "w");
    CHECK(decl);
    if (!decl) return;
    const AnimWeb w(*decl);
    const int idle = w.find("Stand/Idle"), into = w.find("stand/idle_interact_into"), talk = w.find("stand/idle_interact"), nod = w.find("more/nod");
    CHECK(w.size() == 5 && idle >= 0 && into >= 0 && talk >= 0 && nod >= 0 && w.find("more/gone") == -1);
    CHECK(w.node(idle).loops && !w.node(into).loops && w.node(nod).clip == "clip_nod");
    CHECK(w.talkNode(idle) == talk && w.talkNode(nod) == -1);
    CHECK((w.path(idle, talk) == std::vector<int>{into, talk}) && (w.path(nod, talk) == std::vector<int>{idle, into, talk}));
    CHECK(w.path(idle, idle).empty() && w.path(idle, -1).empty() && w.path(idle, 99).empty());
    CHECK((w.path(idle, w.find("more/alone")) == std::vector<int>{w.find("more/alone")}));
    const Field* empty = decls.find("animweb", "empty");
    CHECK(empty && AnimWeb(*empty).size() == 0);

    std::string web, name;
    CHECK(splitWebNode("ai/dan/body/hands/idle", web, name) && web == "ai/dan/body" && name == "hands/idle");
    CHECK(!splitWebNode("idle", web, name));
}

// Errands from Ann: each brings the player to the cave as it is for the errand alone.
void addErrands(Files& f) {
    for (const char* n : {"1", "2"})
        f[std::string("job/jobs/errand_") + n] = std::string("{ edit = { jobNameId = \"#errand") + n + "\"; readyRewards = { num = 1; item[0] = { reward = \"JOBREWARD_JOBCOMPLETION\"; jobDecl = \"jobs/errand_" + n + "\"; } }"
            " completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_GAMESTATEINT\"; gameStateIntDecl = \"state/box\"; } }"
            " jobLayerInfo = { completeLayers = { num = 1; item[0] = \"lay/thanks\"; } }"
            " jobAutoTransitionInfo = { acceptSpawnInfo = { spawnSpot = \"other\"; mapName = \"game/cave.map\"; layerList = { num = 1; item[0] = \"lay/errand\"; } delayTime = 500; }"
            " completeSpawnInfo = { spawnSpot = \"spot_b\"; mapName = \"town\"; } } } }";
    f["job/jobs/bus"] = "{ edit = { jobType = \"JOBTYPE_JUSTGUI\"; jobAutoTransitionInfo = { acceptSpawnInfo = { spawnSpot = \"other\"; mapName = \"game/cave\"; } } } }";
    f["aiplayerinteraction/talk/ann"] = "{ edit = { interactList = { num = 1; item[0] = { interactName = \"Errands\"; messageVO = \"vo/tale\"; messageExpiresInteraction = false; finishedVO = \"vo/bye\";"
                                        " stanleyExpressJobs = { num = 2; item[0] = \"jobs/errand_1\"; item[1] = \"jobs/errand_2\"; } } } } }";
    f["map/game/cave"] += entity("parcel", "idProp2", at(200, 0), "lay/errand");
}

TEST(a_level_begins_anew_for_a_job_from_a_board) {
    // So it does for another one that is not of the story, if that takes something away there.
    const std::string kinds[] = {"OPTIONAL", "OPTIONAL_POSTED", "OPTIONAL swaps", "REQUIRED swaps"};
    for (size_t kind = 0; kind < 4; ++kind) {
        const bool posted = kind == 1 || kind == 2;  // as if
        Rig r;
        std::string& job = r.files["job/jobs/fetch"];
        job.insert(job.find("jobNameId"), "jobType = \"JOBTYPE_" + kinds[kind].substr(0, kinds[kind].find(' ')) + "\"; ");
        if (kind > 1) job.replace(job.find("lay/new"), 7, "lay/before"), r.files["map/game/cave"] += entity("rubble", "idProp2", at(300, 0), "lay/before");
        r.story.newGame("town", "spot_a");
        CHECK(r.enter());
        const auto go = [&](const char* map, const char* spot) { return r.story.goTo(map, spot), r.story.leave(*r.world), r.enter(); };
        const auto changed = [&] { return r.world->find("other")->hidden; };
        CHECK(go("game/cave", "mouth") && !changed());
        r.world->setHidden(r.world->find("other")->id, true);
        // Without the job it stays as it was left.
        CHECK(go("town", "spot_a") && go("game/cave", "mouth") && changed() && !r.world->renewed());
        CHECK(go("town", "spot_a"));
        r.world->setHidden(r.world->find("bell")->id, true);
        r.world->applyJob("jobs/fetch", JobState::Accepted);
        CHECK(go("game/cave", "mouth") && r.world->find("cup")->present());
        CHECK(changed() == !posted && r.world->renewed() == posted);
        // Only the level that the job is about, and only once.
        r.world->setHidden(r.world->find("other")->id, true);
        CHECK(go("town", "spot_a") && r.world->find("bell")->hidden && !r.world->renewed());
        CHECK(go("game/cave", "mouth") && changed() && !r.world->renewed());
        r.story.extras() = {{"part x game/cave", {1}}, {"part x cave", {1}}, {"player", {1}}};
        r.story.forget("game/cave");
        CHECK(r.story.extras().size() == 2 && !r.story.extras().count("part x game/cave"));
    }
}

TEST(a_level_does_not_begin_anew_while_something_else_is_under_way_there) {
    for (const char* where : {"maps/game/game/cave.map", "maps/game/town.map"}) {
        Rig r;
        std::string& job = r.files["job/jobs/fetch"];
        job.insert(job.find("jobNameId"), "jobType = \"JOBTYPE_OPTIONAL_POSTED\"; ");
        r.files["job/jobs/hunt"] = std::string("{ edit = { jobType = \"JOBTYPE_REQUIRED\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_GAMESTATEINT\"; gameStateIntDecl = \"state/box\"; } } relevantMaps = { num = 1; item[0] = \"") + where + "\"; } } }";
        r.story.newGame("town", "spot_a");
        CHECK(r.enter());
        const auto go = [&](const char* map, const char* spot) { return r.story.goTo(map, spot), r.story.leave(*r.world), r.enter(); };
        r.world->applyJob("jobs/hunt", JobState::Accepted);
        CHECK(go("game/cave", "mouth"));
        r.world->setHidden(r.world->find("other")->id, true);
        CHECK(go("town", "spot_a"));
        r.world->applyJob("jobs/fetch", JobState::Accepted);
        CHECK(go("game/cave", "mouth") && r.world->find("cup")->present());
        CHECK(r.world->find("other")->hidden == (std::string(where) == "maps/game/game/cave.map"));
    }
}

// Accepted before a job brought anybody anywhere, or set up so: at it still where it takes place, and lost anywhere else.
TEST(who_is_where_a_job_brings_him_is_at_it_without_the_trip) {
    for (const bool there : {true, false}) {
        Rig r;
        addErrands(r.files);
        r.story.startAt(there ? "game/cave" : "town", there ? "other" : "spot_a", {{"jobs/errand_1", JobState::Accepted}}, there ? std::set<std::string>{"lay/errand"} : std::set<std::string>{});
        CHECK(r.enter());
        std::string error;
        CHECK(r.story.load(r.story.save(*r.world, 1000), error) && r.enter());
        CHECK(r.story.jobs().state("jobs/errand_1") == (there ? JobState::Accepted : JobState::Failed));
        if (!there) continue;
        r.story.setGameState("state/box", 1);
        r.world->applyJob("jobs/errand_1", JobState::ReadyToTurnIn);
        r.steps(120);
        CHECK(r.story.jobs().state("jobs/errand_1") == JobState::Completed);
    }
}

TEST(a_job_brings_the_player_there_and_back) {
    Rig r;
    addErrands(r.files);
    r.files["job/jobs/elsewhere"] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL\"; acceptedMiniMapTravelEnt = { num = 1; item[0] = \"mark_far\"; } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; triggerMessage = \"#far\"; } } } }";
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    // The cave as the campaign knows it.
    r.story.goTo("game/cave", "mouth"), r.story.leave(*r.world);
    CHECK(r.enter());
    r.world->setHidden(r.world->find("other")->id, true);
    r.story.extras()["part x game/cave"] = {1, 2}, r.story.extras()["player"] = {7};
    r.story.goTo("town", "spot_a"), r.story.leave(*r.world);
    CHECK(r.enter());
    const std::set<std::string> layers = r.world->layers();
    // One after the other is offered; the second is taken.
    r.look({40, 0, 0}, 0);
    r.steps(2);
    r.people->use(*r.world);
    r.steps(120);
    CHECK(r.people->offer() && r.people->offer()->job == "jobs/errand_1");
    r.people->answer(*r.world, false);
    CHECK(r.people->offer() && r.people->offer()->job == "jobs/errand_2");
    r.people->answer(*r.world, true);
    r.steps(20);
    CHECK(!r.story.leaving());
    auto later = r.again();  // saved before it begins
    for (Rig* x : {&r, later.get()}) {
        x->steps(40);
        CHECK(x->story.leaving());
        x->story.leave(*x->world);
        CHECK(x->story.trip() && x->story.map() == "game/cave" && !x->story.extras().count("part x game/cave") && x->story.extras().count("player"));
        CHECK(x->enter());
        CHECK(x->world->layerOn("lay/errand") && !x->world->layerOn("lay/new") && !x->world->find("other")->hidden);
        CHECK_NEAR(x->world->get(x->world->player())->origin.x, 700, 0.1);
        // What he picked before has to wait: there is no way to it from here.
        const std::string goes = x->story.objective(*x->world).job;
        x->world->applyJob("jobs/elsewhere", JobState::Accepted);
        x->story.follow("jobs/elsewhere");
        CHECK(x->story.followed() == "jobs/elsewhere" && x->story.objective(*x->world).job == goes);
        x->story.follow("");
        x->story.extras()["part x game/cave"] = {9};
        auto half = x->again();
        CHECK(half->story.trip() && half->world->layerOn("lay/errand"));
        for (Rig* y : {x, half.get()}) {
            y->story.setGameState("state/box", 1);
            y->steps(60);
            CHECK(y->story.jobs().state("jobs/errand_2") == JobState::Completed && !y->story.leaving());
            y->steps(210);
            CHECK(y->story.leaving());
            y->story.leave(*y->world);
            CHECK(!y->story.trip() && y->story.map() == "town" && (y->story.extras()["part x game/cave"] == std::vector<uint8_t>{1, 2}));
            CHECK(y->enter());
            std::set<std::string> now = y->world->layers();
            CHECK(now.erase("lay/thanks") == 1 && now == layers);
            // And the cave is as he left it.
            y->story.goTo("game/cave", "mouth"), y->story.leave(*y->world);
            CHECK(y->enter() && y->world->find("other")->hidden && !y->world->layerOn("lay/errand"));
        }
    }
}

// A show can be had again from whoever gives it, and only from him.
TEST(a_show_that_is_over_can_be_booked_again) {
    Rig r;
    addErrands(r.files);
    r.files["aiplayerinteraction/talk/ann"] = "{ edit = { interactList = { num = 1; item[0] = { interactName = \"Again\"; messageVO = \"vo/tale\"; messageExpiresInteraction = false;"
                                              " bashTVJobs = { num = 1; item[0] = \"jobs/errand_1\"; } } } } }";
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.world->applyJob("jobs/errand_1", JobState::Completed);
    r.steps(2);
    const JobLog& jobs = r.story.jobs();
    CHECK(!r.story.jobs().available("jobs/errand_1", r.story.query()) && r.story.jobs().available("jobs/errand_1", r.story.query(), true));
    r.world->applyJob("jobs/errand_1", JobState::Accepted);
    CHECK(jobs.state("jobs/errand_1") == JobState::Completed);
    r.look({40, 0, 0}, 0);
    for (const bool yes : {false, true}) {
        r.steps(2);
        r.people->use(*r.world);
        r.steps(120);
        CHECK(r.people->offer() && r.people->offer()->job == "jobs/errand_1");
        r.people->answer(*r.world, yes);
        CHECK(!r.people->offer() && jobs.state("jobs/errand_1") == (yes ? JobState::Accepted : JobState::Completed));
    }
    // Lost this time. That takes nothing away from who had won it, as another job shows.
    CHECK(r.world->jobs().state("jobs/errand_1") == JobState::Accepted);
    r.world->applyJob("jobs/errand_1", JobState::Failed);
    CHECK(jobs.state("jobs/errand_1") == JobState::Failed);
    r.world->applyJob("jobs/errand_1", JobState::Accepted);
    r.files["job/jobs/after"] = "{ edit = { preconditions = { num = 1; item[0] = { precondition = \"JOBPRECONDITION_JOB\"; jobDecl = \"jobs/errand_1\"; } } } }";
    r.world->applyJob("jobs/after", JobState::Completed);
    r.world->applyJob("jobs/errand_1", JobState::Failed);
    CHECK(jobs.state("jobs/errand_1") == JobState::Completed);
    // Once for each time that it was asked for.
    r.world->applyJob("jobs/errand_1", JobState::Completed);
    r.world->applyJob("jobs/errand_1", JobState::Accepted);
    CHECK(jobs.state("jobs/errand_1") == JobState::Completed);
}

// Also when it was won before, and what it took then is not taken again.
TEST(who_loses_a_show_that_he_had_won_is_brought_home) {
    for (const bool won : {false, true}) {
        Rig r;
        addErrands(r.files);
        r.files["job/jobs/show"] = "{ edit = { jobNameId = \"#str_show\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"item/ticket\"; count = 1; removeInventory = true; } }"
                                   " jobAutoTransitionInfo = { acceptSpawnInfo = { mapName = \"game/cave.map\"; spawnSpot = \"other\"; layerList = { num = 1; item[0] = \"lay/errand\"; } delayTime = 500; }"
                                   " failSpawnInfo = { mapName = \"town\"; spawnSpot = \"spot_b\"; delayTime = 1000; } } } }";
        r.files["job/jobs/after"] = "{ edit = { preconditions = { num = 1; item[0] = { precondition = \"JOBPRECONDITION_JOB\"; jobDecl = \"jobs/show\"; } } } }";
        r.story.newGame("town", "spot_a");
        CHECK(r.enter());
        if (won) r.world->applyJob("jobs/show", JobState::Completed), r.world->applyJob("jobs/after", JobState::Accepted);
        r.steps(2);
        r.world->jobs().takeAgain("jobs/show");
        r.world->applyJob("jobs/show", JobState::Accepted);
        r.steps(60);
        CHECK(r.story.leaving());
        r.story.leave(*r.world);
        CHECK(r.enter() && r.story.trip());
        r.steps(2);
        r.story.give("item/ticket", 1);
        r.world->applyJob("jobs/show", JobState::Failed);
        r.steps(1);
        CHECK(r.story.jobs().state("jobs/show") == (won ? JobState::Completed : JobState::Failed) && r.story.count("item/ticket") == 1);
        r.steps(90);
        CHECK(r.story.leaving());
        r.story.leave(*r.world);
        CHECK(r.story.map() == "town" && !r.story.trip());
    }
}

TEST(a_trip_that_ends_otherwise_can_be_made_again) {
    Rig r;
    addErrands(r.files);
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.world->applyJob("jobs/errand_1", JobState::Accepted);
    r.steps(40);
    CHECK(r.story.leaving());
    r.story.leave(*r.world);
    CHECK(r.enter() && r.story.trip());
    r.story.goTo("town", "spot_a"), r.story.leave(*r.world);
    CHECK(!r.story.trip() && r.story.jobs().state("jobs/errand_1") == JobState::Failed && r.story.jobs().available("jobs/errand_1", r.story.query()));
    CHECK(r.enter() && r.world->layerOn("lay/new"));
    // There may be no going there: whoever knows takes the event away.
    r.world->applyJob("jobs/errand_1", JobState::Accepted);
    for (int i = 0; i < 60; ++i) {
        r.world->step();
        std::vector<Event> events = r.world->takeEvents();
        events.erase(std::remove_if(events.begin(), events.end(), [](const Event& e) { return e.type == Event::Type::LevelTransition; }), events.end());
        r.story.handle(events), r.story.step(*r.world);
    }
    CHECK(!r.story.leaving() && r.story.jobs().state("jobs/errand_1") == JobState::Failed);
    // A way to travel is no trip, and open again at once.
    for (int i = 0; i < 2; ++i) {
        r.world->applyJob("jobs/bus", JobState::Accepted);
        r.steps(70);
        CHECK(r.story.leaving());
        r.story.leave(*r.world);
        CHECK(!r.story.trip() && r.story.map() == "game/cave" && r.enter() && r.world->layerOn("lay/new"));
    }
}

TEST(a_job_from_offer_to_reward) {
    Rig r;
    r.story.newGame("town", "spot_a");
    CHECK(r.enter() && r.world->layerOn("lay/new"));
    CHECK(length(r.world->get(r.world->player())->origin) < 0.01f);
    const EntityId knife = r.world->find("knife")->id;
    CHECK(!r.story.canTake(*r.world, knife) && !r.story.take(*r.world, knife));
    CHECK(!r.story.take(*r.world, kNoEntity) && !r.story.take(*r.world, 9999));

    r.steps(2);
    CHECK(r.subtitles == std::vector<std::string>{"#vo/hey"} && r.cues.back() == "vo/hey.wav" && !r.task);
    CHECK(r.people->usable() == r.ann().entity());
    r.people->use(*r.world);
    r.steps(30);
    CHECK(r.subtitles.back() == "#vo/offer" && r.task && !r.people->offer());
    r.steps(125);
    CHECK(r.people->offer() && r.people->offer()->job == kJob && r.people->offer()->title == "#fetch" && r.people->offer()->giver == "#ann");
    CHECK(r.people->usable() == kNoEntity);
    r.people->answer(*r.world, false);
    CHECK(!r.people->offer() && r.story.jobs().state(kJob) == JobState::None);

    // Walking off takes the question back.
    r.steps(1);
    r.people->use(*r.world), r.people->use(*r.world), r.people->use(*r.world);
    CHECK(r.people->offer());
    r.look({-900, 0, 0}, 0);
    r.steps(1);
    CHECK(!r.people->offer());
    r.people->answer(*r.world, true);
    CHECK(r.story.jobs().state(kJob) == JobState::None);

    r.look({0, 0, 0}, kPi);  // the back to her
    r.steps(1);
    CHECK(r.people->usable() == kNoEntity);
    r.look({0, 0, 0}, 0);
    r.steps(1);
    CHECK(r.subtitles.back() == "#vo/end");  // greeted only once
    r.people->use(*r.world), r.people->use(*r.world), r.people->use(*r.world);
    r.people->answer(*r.world, true);
    r.steps(2);
    CHECK(r.subtitles.back() == "#vo/bye" && r.story.jobs().state(kJob) == JobState::Accepted && r.story.count("Inventory/Coin") == 5);
    CHECK(r.story.take(*r.world, knife) && r.story.count("weapon/knife") == 1 && !r.story.take(*r.world, knife));
    r.steps(70);
    r.people->use(*r.world);
    r.steps(1);
    CHECK(r.subtitles.back() == "#vo/progress");

    r.story.give("inventory/cup", 1);
    r.steps(16);
    CHECK(r.story.jobs().state(kJob) == JobState::ReadyToTurnIn);
    r.people->use(*r.world);  // skips
    r.people->use(*r.world);
    r.steps(1);
    CHECK(r.subtitles.back() == "#vo/thanks" && r.story.jobs().state(kJob) == JobState::Completed);
    CHECK(r.story.count("inventory/coin") == 15 && r.story.count("inventory/cup") == 0);
    std::vector<Notice::Kind> kinds;
    for (const Notice& n : r.notices)
        if (n.kind != Notice::Kind::Item) kinds.push_back(n.kind);
    CHECK((kinds == std::vector<Notice::Kind>{Notice::Kind::JobAccepted, Notice::Kind::JobReady, Notice::Kind::JobCompleted}));

    // Then a story, once, which rings the bell.
    r.steps(70);
    r.people->use(*r.world);
    r.steps(70);
    CHECK(r.subtitles.back() == "#vo/tale" && r.story.gameState("state/bell") == 3 && r.story.heard().size() == 1);
    CHECK(r.people->usable() == kNoEntity);
}

TEST(whoever_can_be_talked_to_is_not_out_of_earshot) {
    Rig r;
    for (auto& [name, text] : r.files)
        if (const size_t at = text.find("departureRadius = 300"); at != std::string::npos) text.replace(at, 21, "departureRadius = 150");
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    const Vec3 her = r.world->get(r.ann().entity())->origin;
    r.look(her - Vec3{157, 0, 0}, 0);
    r.steps(2);
    CHECK(r.people->usable() == r.ann().entity());
    r.people->use(*r.world);
    r.steps(30);
    CHECK(!r.subtitles.empty() && r.subtitles.back() == "#vo/offer");
    r.steps(125);
    CHECK(r.people->offer() != nullptr);
}

TEST(some_say_it_to_the_end_when_he_goes_away) {
    for (const bool finishes : {false, true}) {
        Rig r;
        std::string& ann = r.files["aiplayerinteraction/talk/ann"];
        const std::string name = "interactName = \"Fetch\";";
        if (finishes) ann.insert(ann.find(name), "forceDoNotStopOnPlayerDepature = true; ");
        r.story.newGame("town", "spot_a");
        CHECK(r.enter());
        const Vec3 her = r.world->get(r.ann().entity())->origin;
        r.look(her - Vec3{100, 0, 0}, 0);
        r.steps(2);
        r.people->use(*r.world);
        r.steps(10);
        CHECK(r.ann().talking());
        r.look(her - Vec3{500, 0, 0}, 0);
        r.steps(10);
        CHECK(r.ann().talking() == finishes);
        r.steps(200);
        CHECK(!r.ann().talking() && !r.people->offer());  // nothing to answer from there
    }
}

TEST(a_skipped_film_takes_nothing_off_a_line) {
    Rig r;
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.look(r.world->get(r.ann().entity())->origin - Vec3{100, 0, 0}, 0);
    r.steps(2);
    r.people->use(*r.world);
    r.steps(10);
    CHECK(r.ann().talking());
    r.who.skipping = true;
    r.steps(600);
    CHECK(r.ann().talking() && !r.people->offer());
    r.who.skipping = false;
    r.steps(200);
    CHECK(!r.ann().talking() && r.people->offer());
}

TEST(jobs_that_follow_jobs_and_keep_what_they_asked_for) {
    Rig r;
    r.files["job/jobs/parent"] = "{ edit = { jobNameId = \"#parent\"; completion = { num = 1; item[0] = { jobDecl = \"jobs/fetch\"; } } } }";  // no kind given
    r.files["job/jobs/bring"] =
        "{ edit = { jobNameId = \"#bring\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"inventory/coin\"; count = 3; removeInventory = true; } } } }";
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.world->applyJob("jobs/parent", JobState::Accepted);
    r.world->applyJob("jobs/bring", JobState::Accepted);
    r.steps(20);
    CHECK(r.story.jobs().state("jobs/parent") == JobState::Accepted && r.story.jobs().state("jobs/bring") == JobState::Accepted);
    r.story.give("inventory/coin", 2);
    CHECK(r.story.tallyOf("jobs/bring").have == 2 && r.story.tallyOf("jobs/bring").of == 3 && r.story.tallyOf("jobs/parent").of == 0 && r.story.tallyOf("jobs/none").of == 0);
    r.story.give("inventory/coin", 2);
    r.world->applyJob(kJob, JobState::Completed);
    r.steps(20);
    const int coins = r.story.count("inventory/coin");
    CHECK(r.story.jobs().state("jobs/parent") == JobState::ReadyToTurnIn && r.story.jobs().state("jobs/bring") == JobState::ReadyToTurnIn);
    r.world->applyJob("jobs/bring", JobState::Completed);
    r.steps(2);
    CHECK(r.story.count("inventory/coin") == coins - 3);
}

TEST(there_and_back_with_a_save_at_every_stage) {
    auto r = std::make_unique<Rig>();
    r->story.newGame("town", "spot_a");
    CHECK(r->enter());
    r->steps(5);
    r = r->again();
    CHECK(r->story.map() == "town" && r->world->tick() == 5);
    r->world->applyJob(kJob, JobState::Accepted);
    r->steps(1);
    CHECK(r->story.take(*r->world, r->world->find("knife")->id));
    r = r->again();
    CHECK(r->story.jobs().state(kJob) == JobState::Accepted && r->story.count("weapon/knife") == 1 && !r->world->find("knife"));

    CHECK(transitionAt(*r->world, {0, 0, 0}, 0) == kNoEntity);
    const EntityId way = transitionAt(*r->world, {1000, 0, 10}, 0);
    CHECK(way == r->world->find("way")->id);
    r->world->use(way, r->world->player());
    r->steps(1);
    CHECK(r->story.leaving());
    r->story.leave(*r->world);
    CHECK(!r->story.leaving() && r->story.map() == "game/cave" && r->story.spot() == "mouth");
    CHECK(r->enter());
    CHECK(length(r->world->get(r->world->player())->origin - Vec3{50, 0, 0}) < 0.01f);
    CHECK(r->world->layerOn("lay/cup") && r->story.take(*r->world, r->world->find("cup")->id));
    r->steps(20);
    CHECK(r->story.jobs().state(kJob) == JobState::ReadyToTurnIn);

    r->story.extras()["car"] = {1, 2, 3};
    r->story.goTo("town", "spot_b");
    r->story.leave(*r->world);
    CHECK(r->enter());
    CHECK(length(r->world->get(r->world->player())->origin - Vec3{900, 0, 0}) < 0.01f);
    CHECK(!r->world->find("knife") && !r->world->layerOn("lay/new"));
    r = r->again();
    CHECK((r->story.extras()["car"] == std::vector<uint8_t>{1, 2, 3}));
    r->look({0, 0, 0}, 0);
    r->steps(1);
    CHECK(r->subtitles.empty());  // no greeting when it is about the pay
    r->people->use(*r->world);
    r->steps(1);
    r = r->again();
    CHECK(r->story.jobs().state(kJob) == JobState::Completed && r->story.count("inventory/coin") == 15);
}

// Whoever drives out of town before he has talked to whom it goes on with has nothing to do outside.
TEST(who_wants_a_plant_is_brought_one_that_still_stands) {
    Rig r;
    r.files["job/jobs/pick"] = "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"inventory/ingredients/fern\"; } } "
                               "acceptedMiniMapTravelEnt = { num = 1; item[0] = \"mark\"; } jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/pick\"; } } } }";
    r.files["jobnotes/note/pick"] = "{ edit = { jobDeclReference = \"jobs/pick\"; hudInformation = \"#pick\"; } }";
    const auto fern = [](const char* name, int x) { return entity(name, "idProp_Flower", at(x, 0) + "inventoryDecl = \"inventory/ingredients/fern\";"); };
    r.files["map/land/land"] = entity("spot", "idPlayerStart", at(0, 0)) + entity("mark", "idInfo", at(2000, 0)) + fern("by_the_mark", 2050) + fern("another", 3000) + fern("far", 9000);
    r.story.newGame("land/land", "spot");
    CHECK(r.enter());
    r.world->applyJob("jobs/pick", JobState::Accepted);
    const auto to = [&] {
        const Entity* e = r.world->get(r.story.objective(*r.world).entity);
        return e ? e->name : "";
    };
    CHECK(to() == "mark");
    r.world->remove(r.world->find("by_the_mark")->id);
    CHECK(to() == "another");
    r.world->remove(r.world->find("another")->id);
    CHECK(to() == "far");
    r.world->remove(r.world->find("far")->id);
    CHECK(to() == "mark");
}

TEST(the_objective_leads_there_and_back) {
    Rig r;
    r.files["job/jobs/fetch"].insert(r.files["job/jobs/fetch"].find("jobNameId"),
                                     "jobType = \"JOBTYPE_REQUIRED\"; relevantMaps = { num = 1; item[0] = \"maps/game/cave.map\"; }"
                                     " jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/go\"; } readyJobNotes = { num = 1; item[0] = \"note/back\"; }"
                                     " readyJobNotesRemove = { num = 1; item[0] = \"note/go\"; } completeJobNotesRemove = { num = 1; item[0] = \"note/back\"; } } ");
    r.files["jobnotes/note/go"] = "{ edit = { jobDeclReference = \"jobs/fetch\"; hudInformation = \"#go\"; } }";
    r.files["jobnotes/note/back"] = "{ edit = { jobDeclReference = \"jobs/fetch\"; hudInformation = \"#back\"; } }";
    r.files["map/game/cave"] += entity("out", "idVolume_ShowGui_Leveltransition", at(-500, 0) + kBox + "targets = { num = 1; item[0] = \"to_town\"; }") +
                                entity("to_town", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/town/town\";") +
                                entity("side", "idVolume_ShowGui_Leveltransition", at(-900, 0) + kBox + "targets = { num = 1; item[0] = \"to_hall\"; }") +
                                entity("to_hall", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/town/hall\";");
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    // Nobody asked for anything yet: somebody will.
    Objective o = r.story.objective(*r.world);
    CHECK(o.noteKey.empty() && o.personKey == "#ann" && o.hasPlace && o.entity == r.world->find("ann")->id);
    // A job in the background may say so too, and comes first.
    r.files["job/jobs/meet"] = "{ edit = { completeNPCName = \"#bell\"; acceptedMiniMapTravelEnt = { num = 2; item[0] = \"nobody\"; item[1] = \"bell\"; } } }";
    r.world->applyJob("jobs/meet", JobState::Accepted);
    o = r.story.objective(*r.world);
    CHECK(o.personKey == "#bell" && o.hasPlace && o.entity == r.world->find("bell")->id);
    // Or what to fetch, in words of its own.
    r.world->applyJob("jobs/meet", JobState::Completed);
    r.files["job/jobs/get"] = "{ edit = { acceptedMiniMapTravelEnt = { num = 1; item[0] = \"bell\"; }"
                              " completion = { num = 2; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; } item[1] = { completion = \"JOBCOMPLETE_JUSTDISPLAY\"; triggerMessage = \"#get\"; } } } }";
    r.world->applyJob("jobs/get", JobState::Accepted);
    o = r.story.objective(*r.world);
    CHECK(o.noteKey == "#get" && o.personKey.empty() && o.entity == r.world->find("bell")->id);
    // A silent errand that somebody pays for comes after what goes on with the story.
    r.files["job/jobs/aab"] = "{ edit = { completeNPCName = \"#ann\"; jobType = \"JOBTYPE_SIMPLE\"; normalFlowVars = { showsGUI = false; } acceptedMiniMapTravelEnt = { num = 1; item[0] = \"ann\"; } } }";
    r.files["job/jobs/zzy"] = "{ edit = { acceptedMiniMapTravelEnt = { num = 1; item[0] = \"bell\"; } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JUSTDISPLAY\"; triggerMessage = \"#onward\"; } }"
                              " rewards = { num = 1; item[0] = { reward = \"JOBREWARD_JOBACCEPT\"; jobDecl = \"jobs/meet\"; } } } }";
    r.world->applyJob("jobs/get", JobState::Completed);
    r.world->applyJob("jobs/aab", JobState::Accepted), r.world->applyJob("jobs/zzy", JobState::Accepted);
    CHECK(r.story.objective(*r.world).noteKey == "#onward");
    r.world->applyJob("jobs/zzy", JobState::Failed);
    CHECK(r.story.objective(*r.world).personKey == "#ann");
    r.world->applyJob("jobs/aab", JobState::Completed);
    // One that brings another goes before a mere challenge, whatever their names are, and one with a person before both.
    const std::string shows = "completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JUSTDISPLAY\"; triggerMessage = \"#";
    r.files["job/jobs/aaa"] = "{ edit = { acceptedMiniMapTravelEnt = { num = 1; item[0] = \"ann\"; } " + shows + "race\"; } } } }";
    r.files["job/jobs/zzz"] = "{ edit = { acceptedMiniMapTravelEnt = { num = 1; item[0] = \"bell\"; } " + shows + "grab\"; } } rewards = { num = 1; item[0] = { reward = \"JOBREWARD_JOBACCEPT\"; jobDecl = \"jobs/meet\"; } } } }";
    r.world->applyJob("jobs/get", JobState::Completed);
    r.world->applyJob("jobs/aaa", JobState::Accepted);
    CHECK(r.story.objective(*r.world).noteKey == "#race");
    r.world->applyJob("jobs/zzz", JobState::Accepted);
    CHECK(r.story.objective(*r.world).noteKey == "#grab");
    r.world->applyJob("jobs/aaa", JobState::Completed), r.world->applyJob("jobs/zzz", JobState::Failed);
    r.world->applyJob("jobs/get", JobState::Completed);
    // To the level that the job is about.
    r.world->applyJob(kJob, JobState::Accepted);
    o = r.story.objective(*r.world);
    CHECK(o.noteKey == "#go" && o.personKey.empty() && o.hasPlace && o.entity == r.world->find("way")->id);
    // Somebody else's errand elsewhere does not lead out of the level before this one is done with.
    const std::string elsewhere = "{ edit = { relevantMaps = { num = 1; item[0] = \"maps/game/far.map\"; } jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/far\"; } } } }";
    r.files["job/jobs/far"] = elsewhere;
    r.files["jobnotes/note/far"] = "{ edit = { jobDeclReference = \"jobs/far\"; hudInformation = \"#far\"; } }";
    r.story.goTo("game/cave", "mouth");
    r.story.leave(*r.world);
    CHECK(r.enter() && r.story.objective(*r.world).entity == r.world->find("cup")->id);  // what the job asks for
    r.world->applyJob("jobs/far", JobState::Accepted);
    CHECK(r.story.objective(*r.world).noteKey == "#far" && r.story.objective(*r.world).entity != r.world->find("out")->id);
    r.world->applyJob("jobs/far", JobState::Completed);
    // Out, and to whoever pays.
    r.world->applyJob(kJob, JobState::ReadyToTurnIn);
    o = r.story.objective(*r.world);
    CHECK(o.noteKey == "#back" && o.hasPlace && o.entity == r.world->find("out")->id);
    // With no way into the open from here, by the one there is.
    r.world->setHidden(r.world->find("out")->id, true);
    o = r.story.objective(*r.world);
    CHECK(o.hasPlace && o.entity == r.world->find("side")->id);
    r.world->setHidden(r.world->find("out")->id, false);
    r.story.goTo("town", "spot_b");
    r.story.leave(*r.world);
    CHECK(r.enter());
    o = r.story.objective(*r.world);
    CHECK(o.noteKey == "#back" && o.hasPlace && o.entity == r.world->find("ann")->id);
}

TEST(whoever_leaves_without_the_next_job_is_led_back_to_who_has_it) {
    for (const bool main : {true, false}) {
        Rig r;
        r.files["job/jobs/first"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; readyToTurnInMiniMapCompletionEnt = { num = 1; item[0] = \"road\"; } } }";
        r.files["job/jobs/fetch"].insert(r.files["job/jobs/fetch"].find("jobNameId"), std::string("jobType = \"") + (main ? "JOBTYPE_REQUIRED" : "JOBTYPE_OPTIONAL") +
                                                                                          "\"; preconditions = { num = 1; item[0] = { precondition = \"JOBPRECONDITION_JOB\"; jobDecl = \"jobs/first\"; } } ");
        r.files["map/game/cave"] += entity("road", "idEntity", at(700, 0));
        r.story.newGame("town", "spot_a");
        CHECK(r.enter());
        r.world->applyJob("jobs/first", JobState::Completed);
        const auto on = [&](const char* map, const char* spot) {
            r.story.goTo(map, spot);
            r.story.leave(*r.world);
            return r.enter();
        };
        CHECK(on("game/cave", "mouth"));
        Objective o = r.story.objective(*r.world);
        if (!main) {
            CHECK(o.personKey.empty());
            continue;
        }
        CHECK(o.job == kJob && o.personKey == "#ann" && o.hasPlace && o.entity == r.world->find("road")->id);
        // Until he has it.
        CHECK(on("town", "spot_b") && r.story.objective(*r.world).entity == r.world->find("ann")->id);
        r.world->applyJob(kJob, JobState::Accepted), r.world->applyJob(kJob, JobState::Completed);
        CHECK(on("game/cave", "mouth") && r.story.objective(*r.world).personKey.empty());
    }
}

TEST(the_way_to_what_lies_outside) {
    Rig r;
    r.files["job/jobs/tower"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/tower\"; } } acceptedMiniMapTravelEnt = { num = 1; item[0] = \"far_guard\"; } } }";
    r.files["jobnotes/note/tower"] = "{ edit = { jobDeclReference = \"jobs/tower\"; hudInformation = \"#tower\"; } }";
    r.files["map/game/cave"] += entity("out", "idVolume_ShowGui_Leveltransition", at(-500, 0) + kBox + "targets = { num = 1; item[0] = \"on_foot\"; }") +
                                entity("on_foot", "idTarget_Count", at(0, 0) + "targets = { num = 2; item[0] = \"on_foot\"; item[1] = \"to_town\"; }") +
                                entity("to_town", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/town/town\";");
    r.story.newGame("game/cave", "mouth");
    CHECK(r.enter());
    r.world->applyJob("jobs/tower", JobState::Accepted);
    const Objective o = r.story.objective(*r.world);
    CHECK(o.noteKey == "#tower" && o.hasPlace && o.entity == r.world->find("out")->id);
}

// A job of the other country, for whoever has gone back to the first one: out there the way leads into the town, and in it to
// who takes people across, not out again.
TEST(a_job_of_the_other_country_leads_to_the_ferryman) {
    const auto ferry = [](const std::string& town) {
        return "{ edit = { jobType = \"JOBTYPE_JUSTGUI\"; preconditions = { num = 1; item[0] = { precondition = \"JOBPRECONDITION_JOB\"; jobDecl = \"jobs/west/crossed\"; } } "
               "jobAutoTransitionInfo = { acceptSpawnInfo = { mapName = \"game/" + town + "\"; } } } }";
    };
    for (const bool open : {true, false}) for (const std::string map : {"game/west/west", "game/west/town"}) {
        Rig r;
        r.files["job/jobs/travel/to_wellspring"] = ferry("west/town"), r.files["job/jobs/travel/to_subway"] = ferry("east/city");
        r.files["job/jobs/west/crossed"] = "{ edit = { } }";
        r.files["job/jobs/east/city/gates"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/gates\"; } } acceptedMiniMapTravelEnt = { num = 1; item[0] = \"gates_in_the_east\"; } } }";
        r.files["jobnotes/note/gates"] = "{ edit = { jobDeclReference = \"jobs/east/city/gates\"; hudInformation = \"#gates\"; } }";
        r.files["aiplayerinteraction/talk/ferry"] = "{ edit = { interactList = { num = 1; item[0] = { interactionJob = \"jobs/travel/to_subway\"; } } } }";
        const bool town = map == "game/west/town";
        r.files["map/" + map] = entity("spot", "idPlayerStart", at(0, 0)) +
                                entity("near", "idVolume_ShowGui_Leveltransition", at(200, 0) + kBox + "targets = { num = 1; item[0] = \"to_cave\"; }") +
                                entity("to_cave", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/west/cave\";") +
                                entity("far", "idVolume_ShowGui_Leveltransition", at(900, 0) + kBox + "targets = { num = 1; item[0] = \"to_other\"; }") +
                                entity("to_other", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/west/" + (town ? "west" : "town") + "\";") +
                                (town ? entity("ferryman", "idAI2", at(300, 300) + "npcName = \"#ferryman\"; aiEditable = { interactions = { playerInteraction = \"talk/ferry\"; } }") : "");
        r.story.newGame(map, "spot");
        CHECK(r.enter());
        r.world->applyJob("jobs/west/crossed", JobState::Accepted);
        if (open) r.world->applyJob("jobs/west/crossed", JobState::Completed);
        r.world->applyJob("jobs/east/city/gates", JobState::Accepted);
        const Objective o = r.story.objective(*r.world);
        CHECK(o.job == "jobs/east/city/gates" && o.noteKey == "#gates");
        // As long as nobody takes him across it is as ever: nothing out there, and out of the town.
        if (open) CHECK(o.hasPlace && o.entity == r.world->find(town ? "ferryman" : "far")->id && o.personKey == (town ? "#ferryman" : ""));
        else CHECK(o.hasPlace == town && (!town || o.entity == r.world->find("far")->id));
    }
}

TEST(a_job_that_waits_for_another_leads_to_where_that_goes_on) {
    // Whoever gave the first one is no goal either: he only says that it is not done yet.
    for (const bool giver : {false, true}) for (const bool taken : {true, false}) {
        Rig r;
        r.files["job/jobs/car"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JOB\"; jobDecl = \"jobs/race\"; } } } }";
        r.files["job/jobs/race"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; preconditions = { num = 1; item[0] = { precondition = \"JOBPRECONDITION_JOB\"; jobDecl = \"jobs/letter\"; } } } }";
        r.files["job/jobs/letter"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; } }";
        // The one has its mark outside, the other one somebody in here.
        r.files["jobnotes/note/car"] = std::string("{ edit = { jobDeclReference = \"jobs/car\"; hudInformation = \"#car\"; waypointEntOverride = \"") + std::string(giver ? "boss" : "mark_outside") + "\"; } }";
        r.files["jobnotes/note/letter"] = "{ edit = { jobDeclReference = \"jobs/letter\"; hudInformation = \"#letter\"; waypointEntOverride = \"producer\"; } }";
        r.files["map/game/show"] = entity("spot", "idPlayerStart", at(0, 0)) + entity("producer", "idAI2", at(400, 0)) +
                                   entity("boss", "idAI2", at(200, 0) + "npcName = \"#boss\"; aiEditable = { interactions = { playerInteraction = \"talk/boss\"; } }") +
                                   entity("out", "idVolume_ShowGui_Leveltransition", at(-300, 0) + kBox + "targets = { num = 1; item[0] = \"to_west\"; }") +
                                   entity("to_west", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/west/west\";");
        r.files["aiplayerinteraction/talk/boss"] = "{ edit = { interactList = { num = 1; item[0] = { interactionJob = \"jobs/car\"; interactionJobVO = { jobInProgressVO = \"vo/not_yet\"; } } } } }";
        r.story.newGame("game/show", "spot");
        CHECK(r.enter());
        if (taken) r.world->applyJob("jobs/letter", JobState::Accepted), r.world->jobs().giveNote("note/letter");
        r.world->applyJob("jobs/car", JobState::Accepted), r.world->jobs().giveNote("note/car");
        r.story.follow("jobs/car");
        const Objective o = r.story.objective(*r.world);
        CHECK(o.job == "jobs/car" && o.noteKey == "#car" && r.story.followed() == "jobs/car");
        CHECK(!taken || (o.hasPlace && o.entity == r.world->find("producer")->id));
        CHECK(taken || !o.hasPlace || o.entity == r.world->find(giver ? "boss" : "out")->id);
    }
}

TEST(what_was_picked_leads_out_also_where_all_doors_lead_into_the_town) {
    Rig r;
    r.files["job/jobs/bounty"] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL\"; completeNPCName = \"#sally\"; readyToTurnInMiniMapCompletionEnt = { num = 1; item[0] = \"mark_far\"; } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; } } } }";
    r.files["map/game/well"] = entity("spot", "idPlayerStart", at(0, 0)) + entity("out", "idVolume_ShowGui_Leveltransition", at(-300, 0) + kBox + "targets = { num = 1; item[0] = \"to_town\"; }") +
                               entity("to_town", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/west/town\";");
    r.story.newGame("game/well", "spot");
    CHECK(r.enter());
    r.world->applyJob("jobs/bounty", JobState::ReadyToTurnIn);
    r.story.follow("jobs/bounty");
    CHECK(r.story.objective(*r.world).entity == r.world->find("out")->id);
    // So does one that only sends to somebody in there.
    r.files["job/jobs/visit"] = "{ edit = { jobType = \"JOBTYPE_SIMPLE\"; completeNPCName = \"#brick\"; acceptedMiniMapTravelEnt = { num = 1; item[0] = \"mark_far\"; } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JUSTDISPLAY\"; } } } }";
    r.world->applyJob("jobs/visit", JobState::Accepted);
    r.story.follow("jobs/visit");
    const Objective o = r.story.objective(*r.world);
    CHECK(o.job == "jobs/visit" && o.entity == r.world->find("out")->id);
}

TEST(a_picked_job_leads_to_what_was_put_here_for_it) {
    Rig r;
    r.files["job/jobs/fetch"] = "{ edit = { jobType = \"JOBTYPE_SIMPLE\"; acceptedMiniMapTravelEnt = { num = 1; item[0] = \"mark_far\"; } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"weapon/big\"; triggerMessage = \"#fetch\"; } } } }";
    r.files["map/game/base"] = entity("spot", "idPlayerStart", at(0, 0)) + entity("other", "idProp_Moveable", at(100, 0) + "inventoryDecl = \"weapon/small\"; requiredJobDecl = \"jobs/fetch\";") +
                               entity("case", "idProp_Moveable", at(400, 0) + "inventoryDecl = \"weapon/big\"; requiredJobDecl = \"jobs/fetch\";") +
                               entity("out", "idVolume_ShowGui_Leveltransition", at(-300, 0) + kBox + "targets = { num = 1; item[0] = \"to_land\"; }") +
                               entity("to_land", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/west/west\";");
    r.story.newGame("game/base", "spot");
    CHECK(r.enter());
    r.world->applyJob("jobs/fetch", JobState::Accepted);
    r.story.follow("jobs/fetch");
    CHECK(r.story.objective(*r.world).entity == r.world->find("case")->id);
    r.world->find("case")->hidden = true;
    CHECK(r.story.objective(*r.world).entity == r.world->find("out")->id);
}

TEST(what_goes_on_in_a_town_leads_from_outside_to_its_way_in_and_says_so) {
    Rig r;
    r.files["job/jobs/fetch"] = "{ edit = { jobType = \"JOBTYPE_SIMPLE\"; acceptedMiniMapTravelEnt = { num = 1; item[0] = \"mark\"; } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"weapon/big\"; triggerMessage = \"#fetch\"; } } } }";
    r.files["map/game/wasteland1/wasteland1"] = entity("spot", "idPlayerStart", at(0, 0)) + entity("mark", "idEntity", at(3000, 0)) + entity("in", "idVolume_ShowGui_Leveltransition", at(3050, 0) + kBox + "targets = { num = 1; item[0] = \"to_town\"; }") +
                                                entity("to_town", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/wasteland1/town\";");
    r.story.newGame("game/wasteland1/wasteland1", "spot");
    CHECK(r.enter());
    r.world->applyJob("jobs/fetch", JobState::Accepted);
    const Objective o = r.story.objective(*r.world);
    CHECK(o.entity == r.world->find("in")->id && o.job == "jobs/fetch" && o.noteKey == "#fetch");
}

TEST(where_the_way_out_has_shut_behind_him_what_is_left_to_do_here_comes_first) {
    Rig r;
    r.files["job/jobs/plant"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/plant\"; } } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; } } } }";
    r.files["jobnotes/note/plant"] = "{ edit = { jobDeclReference = \"jobs/plant\"; hudInformation = \"#plant\"; waypointEntOverride = \"lever\"; } }";
    r.files["job/jobs/visit"] = "{ edit = { jobType = \"JOBTYPE_SIMPLE\"; completeNPCName = \"#brick\"; acceptedMiniMapTravelEnt = { num = 1; item[0] = \"mark_far\"; } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JUSTDISPLAY\"; } } } }";
    r.files["map/game/works"] = entity("spot", "idPlayerStart", at(0, 0)) + entity("lever", "idMover", at(400, 0)) + entity("tube", "idMover", at(-100, 0)) +
                                entity("out", "idVolume_ShowGui_Leveltransition", at(-300, 0) + kBox + "targets = { num = 1; item[0] = \"to_land\"; }") +
                                entity("to_land", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/west/west\";");
    r.story.newGame("game/works", "spot");
    CHECK(r.enter());
    r.world->applyJob("jobs/plant", JobState::Accepted);
    r.world->applyJob("jobs/visit", JobState::Accepted);
    r.story.follow("jobs/visit");
    const EntityId out = r.world->find("out")->id, tube = r.world->find("tube")->id, lever = r.world->find("lever")->id;
    CHECK(r.story.objective(*r.world).entity == out);
    r.story.exitIsBarred(out, tube, r.world->get(tube)->origin);
    CHECK(r.story.objective(*r.world).entity == lever && r.story.objective(*r.world).job == "jobs/plant");
    // Once it has moved he goes where he wanted to.
    r.world->get(tube)->origin.y += 80;
    CHECK(r.story.objective(*r.world).entity == out && r.story.objective(*r.world).job == "jobs/visit");
}

TEST(what_is_picked_inside_goes_before_what_the_place_is_about) {
    Rig r;
    r.files["map/game/town"] = entity("spot", "idPlayerStart", at(0, 0)) + entity("done", "idTarget_Job", "jobDecl = \"jobs/drain\"; action = \"TARGETJOB_COMPLETED\";");
    r.story.newGame("game/town", "spot");
    r.files["job/jobs/drain"] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL\"; relevantMaps = { num = 1; item[0] = \"maps/game/game/town.map\"; } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; triggerMessage = \"#drain\"; } } } }";
    r.files["job/jobs/main"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; } }";
    r.files["jobnotes/note/main"] = "{ edit = { jobDeclReference = \"jobs/main\"; hudInformation = \"#main\"; } }";
    CHECK(r.enter());
    r.world->applyJob("jobs/drain", JobState::Accepted), r.world->applyJob("jobs/main", JobState::Accepted);
    r.world->jobs().giveNote("note/main");
    CHECK(r.story.objective(*r.world).job == "jobs/drain");
    r.story.follow("jobs/main");
    CHECK(r.story.objective(*r.world).job == "jobs/main");
    r.story.follow("");
    CHECK(r.story.objective(*r.world).job == "jobs/drain");
    // Picked before he came in here, the place comes first.
    r.story.follow("jobs/main");
    r.story.goTo("game/cellar", ""), CHECK(r.story.goThere());
    r.story.goTo("game/town", ""), CHECK(r.story.goThere());
    CHECK(r.story.followed() == "jobs/main" && r.story.objective(*r.world).job == "jobs/drain");
}

TEST(a_note_leads_to_what_gives_the_next_one) {
    Rig r;
    r.files["job/jobs/blast"] = "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; } } relevantMaps = { num = 1; item[0] = \"maps/game/cave.map\"; } acceptedMiniMapTravelEnt = { num = 1; item[0] = \"cave_door_outside\"; } "
                               "jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/one\"; } } } }";
    r.files["jobnotes/note/one"] = "{ edit = { jobDeclReference = \"jobs/blast\"; hudInformation = \"#one\"; } }";
    r.files["jobnotes/note/two"] = "{ edit = { jobDeclReference = \"jobs/blast\"; hudInformation = \"#two\"; removeNote = \"note/one\"; } }";
    r.files["map/game/cave"] += entity("out", "idVolume_ShowGui_Leveltransition", at(900, 0) + kBox + "targets = { num = 1; item[0] = \"to_town\"; }") + entity("to_town", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/town/town\";") +
                                entity("store", "idTrigger", at(-500, 0) + kBox + "targets = { num = 1; item[0] = \"relay\"; }") +
                                entity("relay", "idTarget_Count", at(0, 0) + "targets = { num = 1; item[0] = \"give\"; }") + entity("give", "idTarget_GiveJobNote", at(0, 0) + "jobNote = \"note/two\";") +
                                entity("exit", "idTrigger", at(-900, 0) + kBox + "targets = { num = 1; item[0] = \"done\"; }") +
                                entity("done", "idTarget_Job", at(0, 0) + "action = \"TARGETJOB_COMPLETED\"; jobDecl = \"jobs/blast\";");
    r.story.newGame("game/cave", "mouth");
    CHECK(r.enter());
    r.world->applyJob("jobs/blast", JobState::Accepted);
    Objective o = r.story.objective(*r.world);
    CHECK(o.noteKey == "#one" && o.hasPlace && o.entity == r.world->find("store")->id);
    r.world->activateByName("store", r.world->player());
    r.steps(5);
    o = r.story.objective(*r.world);
    CHECK(o.noteKey == "#two" && o.hasPlace && o.entity == r.world->find("exit")->id);
}

TEST(a_mark_leads_to_what_is_to_be_used_beside_it) {
    Rig r;
    r.files["job/jobs/blast"] = "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; } } acceptedMiniMapTravelEnt = { num = 1; item[0] = \"mark\"; } jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/one\"; } } } }";
    r.files["jobnotes/note/one"] = "{ edit = { jobDeclReference = \"jobs/blast\"; hudInformation = \"#one\"; } }";
    r.files["jobnotes/note/two"] = "{ edit = { jobDeclReference = \"jobs/blast\"; hudInformation = \"#two\"; removeNote = \"note/one\"; waypointEntOverride = \"mark\"; } }";
    const std::string gives = "targets = { num = 1; item[0] = \"give\"; }";
    r.files["map/game/cave"] += entity("mark", "idEntity", at(-500, 0)) + entity("give", "idTarget_GiveJobNote", at(0, 0) + "jobNote = \"note/two\";") +
                                entity("trigger", "idTrigger", at(-510, 0) + kBox + gives) +  // nothing to use
                                entity("lever", "idAnimatedInteractable", at(-400, 0) + kBox + gives) + entity("other", "idAnimatedInteractable", at(-480, 0) + kBox) +
                                entity("far", "idAnimatedInteractable", at(-1500, 0) + kBox + gives);
    r.story.newGame("game/cave", "mouth");
    CHECK(r.enter());
    r.world->applyJob("jobs/blast", JobState::Accepted);
    CHECK(r.story.objective(*r.world).entity == r.world->find("lever")->id);
    // Nothing gives this one's successor.
    r.world->jobs().removeNote("note/one"), r.world->jobs().giveNote("note/two");
    const Objective o = r.story.objective(*r.world);
    CHECK(o.noteKey == "#two" && o.entity == r.world->find("mark")->id);
}

TEST(a_hatch_overhead_is_no_matter_of_where_one_looks) {
    Rig r;
    r.files["map/game/cave"] += entity("hatch", "idVolume_ShowGui_Leveltransition", at(-500, 0) + kBox + "facingTarget = \"lid\"; targets = { num = 1; item[0] = \"to_town\"; }") +
                                entity("door", "idVolume_ShowGui_Leveltransition", at(-1500, 0) + kBox + "facingTarget = \"handle\"; targets = { num = 1; item[0] = \"to_town\"; }") +
                                entity("lid", "idInfo_Trigger_Facing_Target", "spawnPosition = { x = -508; y = 0; z = 110; }\n") + entity("handle", "idInfo_Trigger_Facing_Target", "spawnPosition = { x = -1530; y = 0; z = 60; }\n") +
                                entity("to_town", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/town/town\";");
    r.story.newGame("game/cave", "mouth");
    CHECK(r.enter());
    for (const float yaw : {0.0f, kPi}) CHECK(transitionAt(*r.world, {-500, 0, 0}, yaw) == r.world->find("hatch")->id);
    CHECK(transitionAt(*r.world, {-1500, 0, 0}, 0) == kNoEntity && transitionAt(*r.world, {-1500, 0, 0}, kPi) == r.world->find("door")->id);
}

TEST(what_lies_elsewhere_leads_out_even_if_only_into_a_town) {
    Rig r;
    r.files["job/jobs/home"] = "{ edit = { acceptedMiniMapTravelEnt = { num = 1; item[0] = \"far_mark\"; } jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/home\"; } } } }";
    r.files["jobnotes/note/home"] = "{ edit = { jobDeclReference = \"jobs/home\"; hudInformation = \"#home\"; } }";
    r.files["map/game/cave"] += entity("out", "idVolume_ShowGui_Leveltransition", at(-500, 0) + kBox + "targets = { num = 1; item[0] = \"to_town\"; }") +
                                entity("to_town", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/waste/town\";");
    r.story.newGame("game/cave", "mouth");
    CHECK(r.enter());
    r.world->applyJob("jobs/home", JobState::Accepted);
    const Objective o = r.story.objective(*r.world);
    CHECK(o.hasPlace && o.entity == r.world->find("out")->id);
}

TEST(the_way_out_on_this_floor_is_nearer_than_one_far_above) {
    Rig r;
    r.files["job/jobs/home"] = "{ edit = { acceptedMiniMapTravelEnt = { num = 1; item[0] = \"far_mark\"; } jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/home\"; } } } }";
    r.files["jobnotes/note/home"] = "{ edit = { jobDeclReference = \"jobs/home\"; hudInformation = \"#home\"; } }";
    r.files["map/game/cave"] += entity("up", "idVolume_ShowGui_Leveltransition", "spawnPosition = { x = -800; y = 0; z = 900; }\n" + kBox + "targets = { num = 1; item[0] = \"to_town\"; }") +
                                entity("level", "idVolume_ShowGui_Leveltransition", at(-1400, 0) + kBox + "targets = { num = 1; item[0] = \"to_town\"; }") +
                                entity("to_town", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/waste/town\";");
    r.story.newGame("game/cave", "mouth");
    CHECK(r.enter());
    r.world->setTransform(r.world->player(), {0, 0, 0}, Axis());
    r.world->applyJob("jobs/home", JobState::Accepted);
    CHECK(r.story.objective(*r.world).entity == r.world->find("level")->id);
}

TEST(a_mark_above_a_way_out_means_that) {
    Rig r;
    r.files["job/jobs/home"] = "{ edit = { acceptedMiniMapTravelEnt = { num = 1; item[0] = \"mark\"; } jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/home\"; } } } }";
    r.files["jobnotes/note/home"] = "{ edit = { jobDeclReference = \"jobs/home\"; hudInformation = \"#home\"; } }";
    for (const char* out : {"out", "other"})
        r.files["map/game/cave"] += entity(out, "idVolume_ShowGui_Leveltransition", at(out[1] == 'u' ? -500 : -1500, 0) + kBox + "targets = { num = 1; item[0] = \"to_town\"; }");
    r.files["map/game/cave"] += entity("mark", "idEntity", "spawnPosition = { x = -450; y = 0; z = 150; }\n") + entity("to_town", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/town/town\";");
    r.story.newGame("game/cave", "mouth");
    CHECK(r.enter());
    r.world->applyJob("jobs/home", JobState::Accepted);
    CHECK(r.story.objective(*r.world).entity == r.world->find("out")->id);
}

TEST(a_place_gives_the_job_it_is_about) {
    Rig r;
    const std::string about = "relevantMaps = { num = 1; item[0] = \"maps/game/cave.map\"; }";
    r.files["job/jobs/loot"] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL\"; " + about + " } }";
    r.files["job/jobs/main"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; " + about + " } }";
    for (const char* job : {"loot", "main"})
        r.files["map/game/cave"] += entity(std::string("give_") + job, "idTarget_Job", at(0, 0) + "action = \"TARGETJOB_ACCEPTED\"; jobDecl = \"jobs/" + job + "\";");
    r.story.newGame("game/cave", "mouth");
    CHECK(r.enter());
    for (int i = 0; i < 3 * kTicksPerSecond; ++i) r.world->step(), r.story.step(*r.world);
    CHECK(r.story.jobs().state("jobs/loot") == JobState::Accepted && r.story.jobs().state("jobs/main") == JobState::None);
}

TEST(the_objective_leads_to_who_helps_with_a_job) {
    Rig r;
    const auto noted = [&](const std::string& job, const std::string& more) {
        r.files["job/jobs/" + job] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/" + job + "\"; } readyJobNotes = { num = 1; item[0] = \"note/done\"; }"
                                     " readyJobNotesRemove = { num = 2; item[0] = \"note/" + job + "\"; item[1] = \"note/late\"; } } " + more + " } }";
        for (const char* n : {job.c_str(), "done", "late"})
            r.files["jobnotes/note/" + std::string(n)] = "{ edit = { jobDeclReference = \"jobs/" + job + "\"; hudInformation = \"#" + n + "\"; } }";
    };
    const auto person = [&](const std::string& name, const std::string& does, const std::string& sells = "") {
        r.files["aiplayerinteraction/talk/" + name] = "{ edit = { interactList = { num = 1; item[0] = { interactName = \"Talk\"; messageVO = \"vo/talk\"; " + does + " } } } }";
        r.files["map/town"] += entity(name, "idAI2", at(300, 300) + "npcName = \"#" + name + "\"; aiEditable = { interactions = { playerInteraction = \"talk/" + name + "\"; " + sells + "} }");
    };
    // Whoever has suits to choose from.
    noted("dress", "completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; } }");
    person("tailor", "oneOffClothesInteraction = { jobToSetReady = \"jobs/dress\"; clothingData = { num = 1; item[0] = { clothing = \"suit/red\"; } } }");
    // Whoever sells what brings the thing, or has the races that pay for it.
    person("smith", "", "conditionalMerchantInventory = { num = 1; item[0] = { merchantInventoryList = { num = 1; item[0] = \"inventory/vehicleupgrades/gun\"; } } } ");
    person("racer", "raceCircuits = { num = 1; item[0] = \"circuit_a\"; }");
    person("elder", "");
    r.files["vehicleupgrade/inventory/vehicleupgrades/gun"] =
        "{ edit = { price = 10; giveItemsOnRecieveWithCount = { num = 1; item[0] = { item = \"inventory/proof\"; count = 1; } } } }";
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.world->applyJob("jobs/dress", JobState::Accepted);
    Objective o = r.story.objective(*r.world);
    CHECK(o.noteKey == "#dress" && o.hasPlace && o.entity == r.world->find("tailor")->id);
    r.world->applyJob("jobs/dress", JobState::Completed);

    noted("arm", "completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"inventory/proof\"; count = 1; } }"
                 " doesFakeJob = true; fakeJobCompleteNPC = \"#elder\"; completeNPCName = \"#ann\";");
    r.world->applyJob("jobs/arm", JobState::Accepted);
    CHECK(r.story.objective(*r.world).entity == r.world->find("smith")->id);
    r.world->jobs().giveNote("note/late");
    CHECK(r.story.objective(*r.world).entity == r.world->find("racer")->id);
    r.story.give("inventory/currency/race_certificates", 10);
    CHECK(r.story.objective(*r.world).entity == r.world->find("smith")->id);
    // Then to the one it sends on to. A note about what is over by then does not count, however late it comes.
    r.world->applyJob("jobs/arm", JobState::ReadyToTurnIn);
    r.world->jobs().giveNote("note/arm");
    r.world->jobs().giveNote("note/late");
    o = r.story.objective(*r.world);
    CHECK(o.noteKey == "#done" && o.entity == r.world->find("elder")->id);
    r.world->jobs().giveNote("note/that_is_not_there");
    CHECK(r.story.objective(*r.world).noteKey == "#done");
    r.world->applyJob("jobs/arm", JobState::Completed);

    // A place that is not here is outside, but not before what somebody here has to give first.
    noted("rent", "completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JOB\"; jobDecl = \"jobs/pay\"; } } acceptedMiniMapTravelEnt = { num = 1; item[0] = \"marker_outside\"; }");
    r.files["job/jobs/pay"] = "{ edit = { completeNPCName = \"#elder\"; } }";
    r.world->applyJob("jobs/rent", JobState::Accepted);
    CHECK(r.story.objective(*r.world).entity == r.world->find("elder")->id);
}

TEST(the_objective_leads_to_the_next_job_not_to_who_gives_the_last) {
    Rig r;
    const auto offers = [&](const std::string& name, const std::string& job, const std::string& more) {
        r.files["job/jobs/" + job] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; completeNPCName = \"#" + name + "\"; " + more + " } }";
        r.files["aiplayerinteraction/talk/" + name] = "{ edit = { interactList = { num = 1; item[0] = { interactName = \"Job\"; interactionJob = \"jobs/" + job + "\"; interactionJobVO = { jobOfferVO = \"vo/offer\"; } } } } }";
        r.files["map/town"] += entity(name, "idAI2", at(300, 300) + "npcName = \"#" + name + "\"; aiEditable = { interactions = { playerInteraction = \"talk/" + name + "\"; } }");
    };
    r.files["job/jobs/trip"] = "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JOB\"; jobDecl = \"jobs/last\"; } } jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/trip\"; } } } }";
    r.files["jobnotes/note/trip"] = "{ edit = { jobDeclReference = \"jobs/trip\"; hudInformation = \"#trip\"; } }";
    offers("bert", "last", "preconditions = { num = 1; item[0] = { precondition = \"JOBPRECONDITION_JOB\"; jobDecl = \"jobs/middle\"; } }");
    offers("cleo", "middle", "");
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.world->applyJob("jobs/trip", JobState::Accepted);
    CHECK(r.story.objective(*r.world).entity == r.world->find("cleo")->id);
    r.world->applyJob("jobs/middle", JobState::Accepted), r.world->applyJob("jobs/middle", JobState::Completed);
    CHECK(r.story.objective(*r.world).entity == r.world->find("bert")->id);
}

TEST(the_objective_leads_from_charge_to_charge_before_what_they_set_off) {
    Rig r;
    r.files["job/jobs/blast"] = "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; } } relevantMaps = { num = 1; item[0] = \"game/cave\"; } jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/one\"; } } } }";
    r.files["jobnotes/note/one"] = "{ edit = { jobDeclReference = \"jobs/blast\"; hudInformation = \"#one\"; } }";
    r.files["jobnotes/note/two"] = "{ edit = { jobDeclReference = \"jobs/blast\"; hudInformation = \"#two\"; removeNote = \"note/one\"; } }";
    r.files["map/game/cave"] += entity("give", "idTarget_GiveJobNote", at(0, 0) + "jobNote = \"note/two\";") + entity("after", "idTrigger", at(-510, 0) + kBox + "targets = { num = 1; item[0] = \"give\"; }") +
                                entity("plunger", "idProp_ExplosivePlunger", at(-2000, 0) + kBox) + entity("charge", "idProp_Explosive", at(-300, 0) + kBox);
    r.story.newGame("game/cave", "mouth");
    CHECK(r.enter());
    r.world->applyJob("jobs/blast", JobState::Accepted);
    CHECK(r.story.objective(*r.world).entity == r.world->find("charge")->id);
    r.world->find("charge")->hidden = true;
    CHECK(r.story.objective(*r.world).entity == r.world->find("after")->id);
}

TEST(the_objective_does_not_go_back_nor_astray) {
    Rig r;
    const auto job = [&](const std::string& name, const std::string& more) {
        r.files["job/jobs/" + name] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/" + name + "\"; } } " + more + " } }";
        r.files["jobnotes/note/" + name] = "{ edit = { jobDeclReference = \"jobs/" + name + "\"; hudInformation = \"#" + name + "\"; } }";
    };
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    // Somebody has said what comes next before the job itself begins: that is not undone by its first note.
    job("races", "completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; } }");
    r.files["jobnotes/note/win"] = "{ edit = { jobDeclReference = \"jobs/races\"; hudInformation = \"#win\"; } }";
    r.world->jobs().giveNote("note/win");
    r.world->applyJob("jobs/races", JobState::Accepted);
    CHECK(r.story.objective(*r.world).noteKey == "#win");
    r.world->applyJob("jobs/races", JobState::Completed);
}

TEST(a_save_between_two_levels) {
    Rig r;
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.world->applyJob(kJob, JobState::Accepted);
    r.steps(1);
    r.story.goTo("game/cave", "mouth");
    r.story.leave(*r.world);
    const std::vector<uint8_t> bytes = r.story.save(7);
    SaveInfo info;
    std::string error, problem;
    CHECK(Story::readInfo(bytes, info, error) && info.map == "game/cave" && info.savedAt == 7);
    Rig b;
    CHECK(b.story.load(bytes, error) && b.enter(&problem) && problem.empty());
    CHECK(length(b.world->get(b.world->player())->origin - Vec3{50, 0, 0}) < 0.01f && b.world->layerOn("lay/cup"));
    CHECK(b.story.jobs().state(kJob) == JobState::Accepted && b.story.count("inventory/coin") == 5);
    // The level that was left is as it was.
    b.story.goTo("town", "spot_b");
    b.story.leave(*b.world);
    CHECK(b.enter(&problem) && problem.empty() && !b.world->layerOn("lay/new"));
}

// What the first version that people played wrote to disk, of the made-up campaign above: the job done in the cave, and not
// yet told to Ann. Never write this anew: whoever has played with that version goes on with such a file.
const char* const kFirstSave =
    "5247535601000000c002000000000000437fd82016db362401000900000067616d652f6361766506000000236665746368777777777777d73fe803000000000000050000006d6f757468777777777777"
    "d73f030000000e000000696e76656e746f72792f636f696e050000000d000000696e76656e746f72792f637570010000000c000000776561706f6e2f6b6e69666501000000010000000a000000737461"
    "74652f62656c6c0300000001000000070000006c61792f6375700000000000000000030000000a0000006a6f62732f6665746368021f0000006a6f62732f737570706f72742f737570706f72745f6761"
    "6d655f7374617274032a0000006a6f62732f77617374656c616e64312f68616761722f68696464656e2f74616c6b5f746f5f64616e5f3101000000000100000004000000746f776ec30000000200af37"
    "2aa756cfaf9e859aba3800000000000000000200000000000000000000000000000001000000070000006c61792f6e657701000000070000006c61792f637570010000000400000000000000015e0000"
    "00000000000000000000000000000000803f0000000000000000000000000000803f0000000000000000000000000000803fffffffff0100000080c1000080c10000000000008041000080410000c042"
    "0000c8420000c8420000000000000100000000000000000000000000000000010000000300000063617203000000010203c3000000020033b5432c54a0b96227394a7700000000000000001400000000"
    "000000000000000000000001000000070000006c61792f63757001000000070000006c61792f637570010000000200000000000000015e000000000000484200000000000000000000803f0000000000"
    "000000000000000000803f0000000000000000000000000000803fffffffff0100000080c1000080c10000000000008041000080410000c0420000c8420000c842000000000000010000000000000000"
    "0000000000000000";

TEST(a_save_of_the_first_version_goes_on) {
    std::vector<uint8_t> file, bytes;
    for (const char* c = kFirstSave; *c; c += 2) file.push_back(uint8_t(std::stoi(std::string(c, 2), nullptr, 16)));
    std::string error;
    CHECK(unpackSave(file, bytes, error));
    Rig r;
    CHECK(r.story.load(bytes, error) && error.empty());
    CHECK(r.story.map() == "game/cave" && r.story.spot() == "mouth");
    CHECK(r.story.jobs().state(kJob) == JobState::ReadyToTurnIn && r.story.gameState("state/bell") == 3);
    CHECK(r.story.count("weapon/knife") == 1 && r.story.count("inventory/cup") == 1 && r.story.count("inventory/coin") == 5);
    CHECK((r.story.extras()["car"] == std::vector<uint8_t>{1, 2, 3}));
    std::string problem;
    CHECK(r.enter(&problem) && problem.empty());
    CHECK(r.world->tick() == 20 && !r.world->find("cup") && r.world->layerOn("lay/cup"));  // as he left it, and not from the start
    r.story.goTo("town", "spot_a");
    r.story.leave(*r.world);
    CHECK(r.enter());
    CHECK(!r.world->find("knife"));
    // Saved by this version now, and nothing is given twice.
    CHECK(r.story.load(r.story.save(*r.world, 2000), error) && r.enter());
    r.look({0, 0, 0}, 0);
    r.steps(1);
    r.people->use(*r.world);
    r.steps(1);
    CHECK(r.story.jobs().state(kJob) == JobState::Completed && r.story.count("inventory/coin") == 15 && r.story.count("inventory/cup") == 0);
}

TEST(damaged_saves_change_nothing) {
    Rig r;
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.world->applyJob(kJob, JobState::Accepted);
    r.steps(3);
    const std::vector<uint8_t> good = r.story.save(*r.world, 77);
    SaveInfo info;
    std::string error;
    CHECK(Story::readInfo(good, info, error) && info.map == "town" && info.jobKey == "#fetch" && info.savedAt == 77);
    Rig q;
    q.story.newGame("town", "spot_b");
    for (size_t n = 0; n < good.size(); ++n) CHECK(!q.story.load({good.begin(), good.begin() + long(n)}, error));
    std::vector<uint8_t> longer = good;
    longer.push_back(0);
    CHECK(!q.story.load(longer, error) && q.story.spot() == "spot_b" && q.story.count("inventory/coin") == 0);
    // The checksum of the file finds these; without it they must do no harm.
    for (size_t i = 0; i < good.size(); ++i) {
        std::vector<uint8_t> bad = good;
        bad[i] ^= uint8_t(1 + i % 255);
        Rig b;
        if (b.story.load(bad, error) && b.files.count("map/" + b.story.map()) && b.enter()) b.steps(2);
    }
    // The level has changed since: it starts afresh, the rest stays.
    Rig c;
    c.files["map/town"] += entity("new", "idInfo", at(1, 1));
    CHECK(c.story.load(good, error));
    std::string problem;
    CHECK(c.enter(&problem) && !problem.empty());
    CHECK(c.story.count("inventory/coin") == 5 && c.world->player() != kNoEntity && c.world->layerOn("lay/cup"));
}

TEST(save_files) {
    const std::string path = "/tmp/rage_story_test_" + std::to_string(getpid()) + ".save";
    const std::vector<uint8_t> one = {1, 2, 3}, two(100000, 7);
    std::vector<uint8_t> got;
    std::string error;
    CHECK(!readSaveFile(path, got, error) && !error.empty());
    CHECK(writeSaveFile(path, one, error) && readSaveFile(path, got, error) && got == one);
    CHECK(writeSaveFile(path, two, error) && readSaveFile(path, got, error) && got == two);
    CHECK(access((path + ".part").c_str(), F_OK) != 0);
    // What is left of a write that was cut short does not matter.
    std::FILE* f = std::fopen((path + ".part").c_str(), "wb");
    CHECK(f);
    if (f) std::fputs("half", f), std::fclose(f);
    CHECK(readSaveFile(path, got, error) && got == two && writeSaveFile(path, one, error) && readSaveFile(path, got, error) && got == one);
    CHECK(!writeSaveFile("/nonexistent/folder/save", one, error) && !error.empty());
    std::remove(path.c_str());

    const std::vector<uint8_t> file = packSave(one);
    for (size_t i = 0; i < file.size(); ++i)
        for (int bit = 0; bit < 8; ++bit) {
            std::vector<uint8_t> bad = file;
            bad[i] ^= uint8_t(1 << bit);
            CHECK(!unpackSave(bad, got, error));
        }
    for (size_t n = 0; n < file.size(); ++n) CHECK(!unpackSave({file.begin(), file.begin() + long(n)}, got, error));
}

// Those after the first count as well, and are paid at once.
TEST(a_bounty_pays_for_every_one) {
    for (const bool again : {true, false}) {
        Rig r;
        r.files["job/jobs/bounty"] = std::string("{ edit = { jobType = \"") + (again ? "JOBTYPE_REPEATING" : "JOBTYPE_OPTIONAL") +
            "\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"inventory/proof\"; removeInventory = true; } }"
            " rewards = { num = 2; item[0] = { reward = \"JOBREWARD_ITEM\"; inventoryDecl = \"inventory/currency/coin\"; count = 10; } item[1] = { reward = \"JOBREWARD_ITEM\"; inventoryDecl = \"inventory/picture\"; } } } }";
        r.story.newGame("town", "spot_a");
        CHECK(r.enter());
        for (const int n : {3, 1}) {
            const int before = r.story.count("inventory/currency/coin"), left = r.story.count("inventory/proof");
            r.world->applyJob("jobs/bounty", JobState::Accepted);
            r.story.give("inventory/proof", n);
            r.steps(20);
            CHECK(r.story.jobs().state("jobs/bounty") == JobState::ReadyToTurnIn);
            r.world->applyJob("jobs/bounty", JobState::Completed);
            r.steps(5);
            CHECK(r.story.count("inventory/currency/coin") - before == (again ? 10 * n : 10));
            CHECK(r.story.count("inventory/proof") == (again ? 0 : left + n - 1));
            if (!again) break;
        }
        CHECK(r.story.count("inventory/picture") == (again ? 2 : 1));
    }
}

TEST(starting_further_on) {
    Rig r;
    r.files["job/jobs/first"] =
        "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JOB_ACCEPTED\"; jobDecl = \"jobs/second\"; } }"
        " acceptRewards = { num = 1; item[0] = { reward = \"JOBREWARD_ITEM\"; inventoryDecl = \"inventory/letter\"; } }"
        " jobLayerInfo = { acceptLayers = { num = 1; item[0] = \"lay/first\"; } } } }";
    r.files["job/jobs/second"] =
        "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"inventory/letter\"; removeInventory = true; } } } }";
    r.files["joblayers/jobs/first"] = "{ edit = { acceptLayers = \"lay/new,Lay/Table\"; completeLayers = \"\"; } }";
    CHECK((layersAfter(r.decls, "jobs/first", JobState::Accepted) == std::set<std::string>{"lay/new", "lay/table"}) && layersAfter(r.decls, "jobs/none", JobState::Accepted).empty());

    r.story.startAt("town", "spot_a", {{"jobs/first", JobState::Accepted}}, {});
    CHECK(r.enter() && r.world->layerOn("lay/first") && r.story.count("inventory/letter") == 1);
    r.steps(20);
    CHECK(r.story.jobs().state("jobs/first") == JobState::Accepted);  // nobody took the second one
    r.world->applyJob("jobs/second", JobState::Accepted);
    r.steps(20);
    CHECK(r.story.jobs().state("jobs/first") == JobState::ReadyToTurnIn);

    r.story.startAt("town", "spot_a", {{"jobs/first", JobState::Completed}, {"jobs/second", JobState::Completed}}, {"lay/table"});
    CHECK(r.enter() && r.world->layerOn("lay/table") && !r.world->layerOn("lay/first"));
    CHECK(r.story.count("inventory/letter") == 0 && r.story.jobs().state("jobs/second") == JobState::Completed);
    r.story.give("inventory/letter", 2);
    CHECK((r.story.releaseItems() == std::map<std::string, int>{{"inventory/letter", 2}}) && r.story.count("inventory/letter") == 0);

    // The points of the real story follow from each other, whatever the decls are.
    std::set<std::string> names;
    for (const StoryStep& s : storySteps()) {
        CHECK(names.insert(s.name).second && startAtStep(r.story, r.decls, s.name) && r.story.map() == s.map && r.story.spot() == s.spot);
        for (const auto& [job, state] : s.jobs) CHECK(r.story.jobs().state(job) == state);
        // The best car can be won to the end, also by whoever begins behind the place where most have it.
        if (s.name == "bridge" || s.name == "bridge_done" || s.name == "prime") {
            const std::vector<std::string> on = r.story.worldOptions().layers.value_or(std::vector<std::string>());
            CHECK(std::count(on.begin(), on.end(), "lay/job/subway/subway_starky") == 1);
        }
    }
    CHECK(!startAtStep(r.story, r.decls, "nowhere") && r.story.jobs().state("jobs/wasteland1/hagar/dans_message") == JobState::Completed);
}

// A job may be ready by itself, after all else of a step. Its pay must not be lost if he saves, or leaves the level, just then.
TEST(what_a_job_pays_is_there_after_a_save_or_a_way_out_in_the_same_moment) {
    for (const bool leaves : {false, true}) {
        Rig r;
        r.files["job/jobs/errand"] =
            "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"inventory/letter\"; count = 1; } }"
            " readyRewards = { num = 1; item[0] = { reward = \"JOBREWARD_ITEM\"; inventoryDecl = \"inventory/coin\"; count = 7; } } } }";
        r.story.newGame("town", "spot_a");
        CHECK(r.enter());
        r.world->applyJob("jobs/errand", JobState::Accepted), r.steps(20);
        const int coins = r.story.count("inventory/coin");
        r.story.give("inventory/letter", 1);
        for (int i = 0; i < 20 && r.story.jobs().state("jobs/errand") != JobState::ReadyToTurnIn; ++i) r.steps(1);
        CHECK(r.story.jobs().state("jobs/errand") == JobState::ReadyToTurnIn && r.story.count("inventory/coin") == coins);
        if (leaves) {
            r.story.goTo("game/cave", "mouth"), r.story.leave(*r.world);
            CHECK(r.enter());
            r.steps(5);
            CHECK(r.story.count("inventory/coin") == coins + 7);
        } else {
            const auto s = r.again();
            s->steps(5), r.steps(5);
            CHECK(s->story.count("inventory/coin") == coins + 7 && r.story.count("inventory/coin") == coins + 7);
        }
    }
}

// Else whoever fails has one more of them with every try, and is asked for only one.
TEST(what_a_job_lends_goes_back_when_it_fails) {
    Rig r;
    r.files["job/jobs/lent"] =
        "{ edit = { acceptRewards = { num = 2; item[0] = { reward = \"JOBREWARD_ITEM\"; inventoryDecl = \"inventory/jobitems/flare\"; count = 2; }"
        " item[1] = { reward = \"JOBREWARD_ITEM\"; inventoryDecl = \"inventory/coin\"; count = 5; } }"
        " readyRewards = { num = 1; item[0] = { reward = \"JOBREWARD_ITEM_REMOVE\"; inventoryDecl = \"inventory/jobitems/flare\"; count = 2; } } } }";
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    const int coins = r.story.count("inventory/coin");
    for (int i = 1; i <= 3; ++i) {
        r.world->applyJob("jobs/lent", JobState::Accepted), r.steps(1);
        CHECK(r.story.count("inventory/jobitems/flare") == 2 && r.story.count("inventory/coin") == coins + 5 * i);
        if (i == 2) r.story.give("inventory/jobitems/flare", -1);  // one is used up
        if (i == 3) break;
        r.world->applyJob("jobs/lent", JobState::Failed), r.steps(1);
        CHECK(r.story.count("inventory/jobitems/flare") == 0 && r.story.count("inventory/coin") == coins + 5 * i);  // the rest is his
    }
    r.world->applyJob("jobs/lent", JobState::ReadyToTurnIn), r.steps(1);
    CHECK(r.story.count("inventory/jobitems/flare") == 0);
}

TEST(a_note_about_a_job_nobody_took) {
    Rig r;
    r.files["job/jobs/one"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 2; item[0] = \"note/one\"; item[1] = \"note/two\"; } } } }";
    r.files["job/jobs/two"] = "{ edit = { } }";
    r.files["jobnotes/note/one"] = "{ edit = { hudInformation = \"#one\"; jobDeclReference = \"jobs/one\"; } }";
    r.files["jobnotes/note/two"] = "{ edit = { hudInformation = \"#two\"; jobDeclReference = \"jobs/two\"; } }";
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.world->applyJob("jobs/one", JobState::Accepted);
    CHECK(r.story.objective(*r.world).noteKey == "#one");
    r.world->applyJob("jobs/two", JobState::Accepted);
    CHECK(r.story.objective(*r.world).noteKey == "#two");
}

TEST(a_job_that_is_only_to_talk) {
    Rig r;
    r.files["job/jobs/see_ann"] = "{ edit = { completeNPCName = \"#ann\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"inventory/letter\"; } } } }";
    r.files["job/jobs/see_bob"] = "{ edit = { completeNPCName = \"#bob\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"inventory/letter\"; } } } }";
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.world->applyJob("jobs/see_ann", JobState::Accepted), r.world->applyJob("jobs/see_bob", JobState::Accepted);
    r.story.give("inventory/letter", 1);
    r.steps(20);
    CHECK(r.story.jobs().state("jobs/see_ann") == JobState::ReadyToTurnIn);
    for (int n = 0; n < 40 && !r.people->offer(); ++n) r.people->use(*r.world), r.steps(20);
    r.people->answer(*r.world, true);
    r.steps(20);
    CHECK(r.story.jobs().state("jobs/see_ann") == JobState::Completed && r.story.jobs().state("jobs/see_bob") == JobState::ReadyToTurnIn);
}

TEST(a_job_that_is_only_to_meet_somebody) {
    Rig r;
    const std::string shown = " completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JUSTDISPLAY\"; } } } }";
    r.files["job/jobs/meet_ann"] = "{ edit = { jobType = \"JOBTYPE_SIMPLE\"; completeNPCName = \"#ann\";" + shown;
    r.files["job/jobs/keep"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; completeNPCName = \"#ann\";" + shown;
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.world->applyJob("jobs/meet_ann", JobState::Accepted), r.world->applyJob("jobs/keep", JobState::Accepted);
    r.steps(60);
    CHECK(r.story.jobs().state("jobs/meet_ann") == JobState::Accepted);  // being greeted is not enough
    for (int n = 0; n < 40 && !r.people->offer(); ++n) r.people->use(*r.world), r.steps(20);
    CHECK(r.story.jobs().state("jobs/meet_ann") == JobState::Completed && r.story.jobs().state("jobs/keep") == JobState::Accepted);
}

TEST(a_job_that_is_over_on_coming_near) {
    Rig r;
    r.files["job/jobs/fetch"].insert(r.files["job/jobs/fetch"].find("jobNameId"), "jobType = \"JOBTYPE_DATAMANAGEMENT\"; giveAndCompleteOnApproach = true; ");
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.look({-500, 0, 0}, 0);
    r.steps(5);
    CHECK(r.story.jobs().state(kJob) == JobState::None);
    r.look({0, 0, 0}, 0);
    r.steps(5);
    CHECK(r.subtitles == std::vector<std::string>{"#vo/hey"} && r.story.jobs().state(kJob) == JobState::Completed);
    CHECK(r.story.count("inventory/coin") == 15);
    r.steps(200);
    CHECK(!r.people->offer() && r.story.count("inventory/coin") == 15);
}

TEST(a_job_that_can_be_done_again) {
    Rig r;
    r.files["job/jobs/fetch"].insert(r.files["job/jobs/fetch"].find("jobNameId"), "jobType = \"JOBTYPE_REPEATING\"; ");
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    for (int round = 1; round <= 3; ++round) {
        CHECK(r.story.jobs().available(kJob, r.story.query()));
        for (int n = 0; n < 40 && !r.people->offer(); ++n) r.people->use(*r.world), r.steps(20);
        r.people->answer(*r.world, true);
        r.steps(200);
        CHECK(r.story.jobs().state(kJob) == JobState::Accepted && !r.story.jobs().available(kJob, r.story.query()));
        r.story.give("inventory/cup", 1);
        r.steps(20);
        CHECK(r.story.jobs().state(kJob) == JobState::ReadyToTurnIn);
        r.people->use(*r.world);
        r.steps(200);
        CHECK(r.story.jobs().state(kJob) == JobState::Completed && r.story.count("inventory/coin") == 15 * round && r.story.count("inventory/cup") == 0);
    }
}

TEST(what_was_not_told_yet_is_told_after_a_load) {
    Rig r;
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.story.takeNotices();
    r.story.receive("inventory/cup", 2);
    auto s = r.again();
    const std::vector<Notice> was = r.story.takeNotices(), now = s->story.takeNotices();
    CHECK(was.size() == 1 && now.size() == 1 && now[0].kind == was[0].kind && now[0].key == was[0].key && now[0].decl == was[0].decl && now[0].count == was[0].count);
    // Once.
    CHECK(s->again()->story.takeNotices().empty() && s->story.extras().count("untold") == 0);
}

TEST(things_can_bring_more_things) {
    Rig r;
    r.files["vehicleupgrade/inventory/vehicleupgrades/gun"] = "{ edit = { displayName = \"#gun\"; giveItemsOnReceive = { num = 1; item[0] = \"inventory/proof\"; }"
                                             " giveItemsOnRecieveWithCount = { num = 1; item[0] = { item = \"ammo/belt\"; count = 800; } } } }";
    r.files["inventoryitem/inventory/loop"] = "{ edit = { giveItemsOnReceive = { num = 1; item[0] = \"inventory/loop\"; } } }";
    r.story.newGame("town", "spot_a");
    r.story.receive("inventory/vehicleupgrades/gun", 1);
    CHECK(r.story.count("inventory/vehicleupgrades/gun") == 1 && r.story.count("inventory/proof") == 1 && r.story.count("ammo/belt") == 800);
    CHECK(r.story.takeNotices().size() == 3);
    r.story.receive("inventory/loop", 1);  // must come to an end
    CHECK(r.story.count("inventory/loop") >= 1);
}

TEST(a_race_pays_for_the_place) {
    Rig r;
    r.files["job/jobs/won"] = r.files["job/jobs/lost"] = "{ edit = { } }";
    r.files["race/races/oval"] =
        "{ edit = { raceCertificateRewards = { certificateType = \"money/race\"; tokenType = \"money/ever\"; firstPlaceCount = 15; secondPlaceCount = 10; thirdPlaceCount = 5; }"
        " raceRewards = { num = 2; item[0] = { conditionType = \"REWARD_CONDITION_WIN\"; prizeType = \"RACE_PRIZE_GIVE_JOB\"; jobDecl = \"jobs/won\"; }"
        " item[1] = { conditionType = \"REWARD_CONDITION_FAILED\"; prizeType = \"RACE_PRIZE_READYTOTURNIN_JOB\"; jobDecl = \"jobs/lost\"; } } } }";
    r.story.newGame("town", "spot_a");
    r.story.raceOver("races/nowhere", 1);
    CHECK(r.story.count("money/race") == 0);
    r.story.raceOver("races/oval", 2);
    CHECK(r.story.count("money/race") == 10 && r.story.count("money/ever") == 10);
    CHECK(r.story.jobs().state("jobs/won") == JobState::None && r.story.jobs().state("jobs/lost") == JobState::ReadyToTurnIn);
    r.story.raceOver("races/oval", 1);
    CHECK(r.story.count("money/race") == 25 && r.story.jobs().state("jobs/won") == JobState::Accepted);
    r.story.raceOver("races/oval", 0), r.story.raceOver("races/oval", 4);
    CHECK(r.story.count("money/race") == 25);
}

TEST(who_has_races_calls_for_them) {
    Rig r;
    r.files["aiplayerinteraction/talk/ann"] = "{ edit = { interactList = { num = 2; item[0] = { interactName = \"Races\"; raceCircuits = { num = 2; item[0] = \"circuit_a\"; item[1] = \"circuit_b\"; } }"
                                              " item[1] = { interactName = \"Later\"; raceCircuits = { num = 1; item[0] = \"circuit_c\"; } isAvailableCondition = { num = 1;"
                                              " item[0] = { condition = \"INTERACTIONCONDITION_JOB\"; jobDecl = \"jobs/fetch\"; } } } } } }";
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    const EntityId ann = r.world->find("ann")->id;
    r.steps(5);
    CHECK(r.people->circuitsOf(*r.world, ann) == (std::vector<std::string>{"circuit_a", "circuit_b"}));
    // She has nothing to say, but can be talked to.
    CHECK(r.people->usable() == ann && r.people->takeRaceCall() == kNoEntity);
    r.people->use(*r.world);
    CHECK(r.people->takeRaceCall() == ann && r.people->takeRaceCall() == kNoEntity && !r.people->offer());
}

TEST(a_visit_leaves_nothing_behind) {
    Rig r;
    const auto cup = [](Rig& rig) {
        const Entity* e = rig.world->find("cup");
        return e && e->present();
    };
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.story.visit("Game/Cave", "", {"lay/cup"}, "town", "spot_b");
    CHECK(r.story.leaving() && !r.story.visiting());
    r.story.leave(*r.world);
    CHECK(r.enter() && r.story.visiting() && r.story.map() == "game/cave" && cup(r));
    CHECK(r.story.take(*r.world, r.world->find("cup")->id));
    // Once what it was for is over, a save goes on at home, with what was won; for him nothing changes.
    {
        r.story.settleVisit(true);
        std::string error;
        Rig later;
        CHECK(later.story.load(r.story.save(*r.world, 5), error) && !later.story.visiting() && later.story.map() == "town" && later.story.spot() == "spot_b");
        CHECK(later.enter() && later.story.count("inventory/cup") == r.story.count("inventory/cup"));
        CHECK(length(later.world->get(later.world->player())->origin - Vec3{900, 0, 0}) < 1);
        CHECK(r.story.visiting() && r.story.settled() && r.story.map() == "game/cave");
        later.story.goTo("game/cave", "mouth");
        later.story.leave(*later.world);
        CHECK(later.enter() && !cup(later));
        r.story.settleVisit(false);
        CHECK(!r.story.settled());
    }
    // It goes on after a restart of the game.
    std::string error;
    Rig again;
    const std::vector<uint8_t> before = r.story.save(5), during = r.story.save(*r.world, 5);
    CHECK(again.story.load(during, error) && again.story.visiting() && again.enter() && !cup(again));
    CHECK(again.story.load(before, error) && again.story.visiting() && again.enter() && cup(again));
    // Wherever something there wants him to go, it is home.
    again.story.goTo("elsewhere", "x");
    again.story.leave(*again.world);
    CHECK(again.story.map() == "town" && again.story.spot() == "spot_b" && !again.story.visiting() && again.enter());
    CHECK(length(again.world->get(again.world->player())->origin - Vec3{900, 0, 0}) < 1);
    again.story.goTo("game/cave", "mouth");
    again.story.leave(*again.world);
    CHECK(again.enter() && !cup(again));
}

TEST(coming_home_from_a_visit_is_no_new_entrance) {
    Rig r;
    r.story.newGame("town", "spot_a");
    bool fresh = false;
    r.story.enter(1, &fresh);
    CHECK(fresh && r.enter());
    r.story.visit("game/cave", "", {}, "town", "spot_b");
    r.story.leave(*r.world);
    r.story.enter(2, &fresh);
    CHECK(!fresh && r.enter());
    r.story.endVisit();
    r.story.leave(*r.world);
    const std::vector<uint8_t> home = r.story.enter(3, &fresh);
    CHECK(!fresh && r.enter() && r.story.map() == "town");
    std::vector<Entrance> all = Story::readEntrances(home);
    CHECK(all.size() == 1 && all[0].map == "town" && all[0].savedAt == 1 && all == r.story.entrances());
    // Through a door it is one.
    r.story.goTo("game/cave", "mouth");
    r.story.leave(*r.world);
    all = Story::readEntrances(r.story.enter(4, &fresh));
    CHECK(fresh && all.size() == 2 && all[0].map == "game/cave" && all[1].savedAt == 1);
    CHECK(Story::readEntrances({1, 2, 3}).empty());
}

TEST(one_suit_of_several_is_free) {
    Rig r;
    r.files["job/jobs/dress"] = "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; } } } }";
    r.files["playerarmor/suit/red"] = "{ edit = { displayName = \"#red\"; } }";
    r.files["playerarmor/suit/blue"] = "{ edit = { displayName = \"#blue\"; } }";
    r.files["aiplayerinteraction/talk/ann"] =
        "{ edit = { approachRadius = 150; departureRadius = 300; interactList = { num = 1; item[0] = { interactName = \"Suits\"; messageVO = \"vo/choose\"; oneOffClothesInteraction = {"
        " jobToSetReady = \"jobs/dress\"; clothingData = { num = 2; item[0] = { clothing = \"suit/red\"; responseVO = \"vo/red\"; } item[1] = { clothing = \"suit/blue\"; responseVO = \"vo/blue\"; } } } } } } }";
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.world->applyJob("jobs/dress", JobState::Accepted);
    const auto next = [&] {
        for (int n = 0; n < 20 && !r.people->offer(); ++n) r.people->use(*r.world), r.steps(20);
        return r.people->offer() ? r.people->offer()->item : std::string();
    };
    CHECK(next() == "suit/red");
    r.people->answer(*r.world, false);
    CHECK(next() == "suit/blue");
    r.people->answer(*r.world, false);
    CHECK(next() == "suit/red" && r.story.count("suit/red") == 0);
    r.people->answer(*r.world, false);
    CHECK(next() == "suit/blue");
    r.people->answer(*r.world, true);
    r.steps(20);
    CHECK(r.story.count("suit/blue") == 1 && r.story.count("suit/red") == 0 && r.story.jobs().state("jobs/dress") == JobState::ReadyToTurnIn);
    CHECK(std::count(r.subtitles.begin(), r.subtitles.end(), "#vo/blue") == 1);
}

TEST(a_job_for_somebody_else_is_not_paid_here) {
    // Ann sends the player to Bob, who has the word of thanks.
    Rig r;
    r.files["job/jobs/parcel"] = "{ edit = { completeNPCName = \"#bob\"; } }";
    const auto talk = [](const std::string& more) {
        return "{ edit = { interactList = { num = 1; item[0] = { interactName = \"Parcel\"; interactionJob = \"jobs/parcel\"; interactionJobVO = { jobInProgressVO = \"vo/go\"; " + more + "} } } } }";
    };
    r.files["aiplayerinteraction/talk/ann"] = talk("");
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.world->applyJob("jobs/parcel", JobState::ReadyToTurnIn);
    for (int n = 0; n < 5; ++n) r.people->use(*r.world), r.steps(20);
    CHECK(r.story.jobs().state("jobs/parcel") == JobState::ReadyToTurnIn && r.subtitles == std::vector<std::string>{"#vo/go"});

    // One who has a line for it does pay, whatever the job says; so does the one it names without a line.
    for (const auto& [more, name] : {std::pair<std::string, std::string>{"jobCompleteVO = \"vo/thanks\"; ", "#ann"}, {"", "#bob"}}) {
        DeclLibrary& d = r.decls;
        Rig other;
        other.files["job/jobs/parcel"] = "{ edit = { completeNPCName = \"#bob\"; } }";
        Interactions all;
        Interaction i;
        i.job = "jobs/parcel", i.progressVo = "vo/go", i.completeVo = more.empty() ? "" : "vo/thanks";
        all.list = {i};
        markElsewhere(all, other.decls, name);
        CHECK(!all.list[0].elsewhere);
        markElsewhere(all, d, "#carl");
        CHECK(all.list[0].elsewhere == more.empty());
    }
}

// They leave when a letter is delivered elsewhere, but not from under a job that somebody has taken from them.
TEST(a_settlement_waits_for_whoever_has_a_job_of_theirs) {
    const std::string letter = "jobs/wasteland1/hagar/dans_message";
    for (const std::string job : {"jobs/wasteland1/outrigger/repair_radio_tower", "jobs/wasteland1/outrigger/signaling_the_guard_tower"})
        for (const JobState far : {JobState::None, JobState::Accepted, JobState::ReadyToTurnIn, JobState::Completed}) {
            Rig r;
            r.files["job/" + letter] = "{ edit = { jobLayerInfo = { acceptLayers = { num = 1; item[0] = \"lay/job/outrigger/l1\"; } completeLayers = { num = 1; item[0] = \"lay/job/outrigger/l2\"; }"
                                       " completeLayersRemove = { num = 1; item[0] = \"lay/job/outrigger/l1\"; } } } }";
            r.files["job/" + job] = "{ edit = { } }";
            r.story.newGame("town", "spot_a");
            CHECK(r.enter());
            const auto on = [&](const char* name) {
                const std::vector<std::string> l = r.story.worldOptions().layers.value_or(std::vector<std::string>());
                return std::find(l.begin(), l.end(), name) != l.end();
            };
            r.world->applyJob(letter, JobState::Accepted);
            if (far != JobState::None) r.world->applyJob(job, far);
            r.steps(2), r.story.goTo("town", "spot_a"), r.story.leave(*r.world);
            CHECK(on("lay/job/outrigger/l1") && !on("lay/job/outrigger/l2"));
            CHECK(r.enter());
            r.world->applyJob(letter, JobState::Completed);
            r.steps(2), r.story.goTo("town", "spot_a"), r.story.leave(*r.world);
            const bool open = far == JobState::Accepted || far == JobState::ReadyToTurnIn;
            CHECK(on("lay/job/outrigger/l1") == open && on("lay/job/outrigger/l2") == !open);
            // Done late, they are gone the next time.
            CHECK(r.enter());
            r.world->applyJob(job, JobState::Completed);
            r.steps(2), r.story.goTo("town", "spot_a"), r.story.leave(*r.world);
            CHECK(!on("lay/job/outrigger/l1") && on("lay/job/outrigger/l2"));
        }
}

// Offered only for a time; but what was won in that time is paid afterwards as well.
TEST(who_was_in_time_is_paid_late) {
    for (const char* type : {"JOBTYPE_OPTIONAL", "JOBTYPE_REQUIRED"}) {
        Rig r;
        r.files["job/jobs/race"] = std::string("{ edit = { jobType = \"") + type + "\"; } }";
        r.files["job/jobs/away"] = "{ edit = { } }";
        r.story.newGame("town", "spot_a");
        CHECK(r.enter());
        Interactions all;
        Interaction i;
        i.name = "race", i.job = "jobs/race", i.offerVo = "vo/offer", i.completeVo = "vo/paid";
        Interaction::Condition gone;
        gone.kind = Interaction::Condition::Kind::Job, gone.decl = "jobs/away";
        i.expired = {gone};
        all.list = {i};
        markElsewhere(all, r.decls, "#ann");
        JobLog& jobs = r.world->jobs();
        const auto what = [&] { return chooseTalk(all, jobs, r.story.query(), {}).what; };
        CHECK(what() == TalkChoice::What::Offer);
        r.world->applyJob("jobs/away", JobState::Completed);
        CHECK(what() == TalkChoice::What::Nothing);
        r.world->applyJob("jobs/race", JobState::ReadyToTurnIn);
        CHECK((what() == TalkChoice::What::Complete) == (std::string(type) == "JOBTYPE_OPTIONAL"));
    }
}

int main() { return check::runAll(); }

TEST(who_listens_to_the_whole_room_hears_the_player_from_afar) {
    Rig r;
    for (const auto& [name, radius] : {std::pair<std::string, std::string>{"near", "150"}, {"far", "30000"}}) {
        r.files["aiplayerinteraction/talk/" + name] = "{ edit = { approachRadius = " + radius + "; interactList = { num = 1; item[0] = { interactName = \"Talk\"; messageVO = \"vo/talk\"; } } } }";
        r.files["map/town"] += entity(name, "idAI2", at(name == "far" ? 2000 : -2000, 2000) + "npcName = \"#x\"; aiEditable = { interactions = { playerInteraction = \"talk/" + name + "\"; } }");
    }
    r.story.newGame("town", "spot_a");
    CHECK(r.enter());
    r.look({1650, 2000, 0}, 0);
    r.steps(2);
    CHECK(r.people->usable() == r.world->find("far")->id);
    r.look({-2350, 2000, 0}, 0);
    r.steps(2);
    CHECK(r.people->usable() == kNoEntity);
}

TEST(long_lines_are_shown_in_pieces) {
    VoiceLine line;
    CHECK(subtitlePart("Hey you.", line, 0) == "Hey you.");
    std::string text;
    for (int i = 0; i < 12; ++i) {
        text += (i ? " " : "") + std::string("This is sentence ") + char('a' + i) + ", and it goes on.";
        for (const char* w : {"This", "is", "sentence", "x", "and", "it", "goes", "on"}) line.words.push_back({float(line.words.size()) * 0.25f + (i >= 6 ? 10.0f : 0.0f), 0.25f, w});
    }
    line.seconds = 34;
    std::vector<std::string> parts;
    std::string all;
    for (float t = 0; t < 36; t += 0.05f)
        if (std::string p = subtitlePart(text, line, t); parts.empty() || parts.back() != p) {
            CHECK(p.size() <= 110 && p.back() == '.');
            all += (parts.empty() ? "" : " ") + p;
            parts.push_back(std::move(p));
        }
    CHECK(all == text && parts.size() == 4);
    // The pause of ten seconds is where it is in the recording.
    CHECK(subtitlePart(text, line, 13) == parts[1] && subtitlePart(text, line, 22.5f) == parts[2]);
    // Without spaces, damaged letters, and one endless word.
    std::string far;
    for (int i = 0; i < 100; ++i) far += i % 20 == 19 ? "\u3002" : "\u3042";
    CHECK(subtitlePart(far, VoiceLine(), 0).size() < 111 * 2);
    CHECK(subtitlePart(std::string(300, '\xf0'), VoiceLine(), 1).size() <= 300);
    CHECK(subtitlePart(std::string(300, 'a'), VoiceLine(), 1) == std::string(300, 'a'));
}
