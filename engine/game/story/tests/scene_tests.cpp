// Tests of scenes that settlers act out, of walking, and of how the next objective is found. All data here is made up;
// the names of the fields are those of the maps.
#include "tests/check.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <string>

#include "engine/game/story/people.h"
#include "engine/game/world/entities.h"
#include "engine/game/world/entities_common2.h"

using namespace rage;
using namespace rage::game;
using Kind = SceneStep::Kind;

namespace {

using Files = std::map<std::string, std::string>;

std::string entity(const std::string& name, const std::string& cls, const std::string& edit) {
    return "entity {\nentityDef " + name + " {\ninherit = \"none\"; class = \"" + cls + "\"; expandInheritance = false; edit = {\n" + edit + "\n}\n}\n}\n";
}
std::string at(int x, int y) { return "spawnPosition = { x = " + std::to_string(x) + "; y = " + std::to_string(y) + "; }\n"; }
std::string number(int v) { return v ? "intVal = " + std::to_string(v) + ";" : ""; }
std::string text(const std::string& s) { return "strVal = \"" + s + "\";"; }
std::string line(const std::string& s) { return "declVal = \"" + s + "\";"; }
std::string wide(int v) { const std::string n = std::to_string(v); return "floatVal = { x = " + n + "; y = " + n + "; z = " + n + "; }"; }

struct Do {
    std::string name;
    std::vector<std::string> parms;
};
std::string scene(const std::string& name, const std::string& actor, const std::vector<Do>& steps) {
    std::string s = "targets = { num = 1; item[0] = \"" + actor + "\"; }\nactionScript = { num = " + std::to_string(steps.size()) + ";\n";
    for (size_t i = 0; i < steps.size(); ++i) {
        s += "item[" + std::to_string(i) + "] = { eventName = \"action_" + steps[i].name + "\"; parms = { num = " + std::to_string(steps[i].parms.size()) + ";";
        for (size_t j = 0; j < steps[i].parms.size(); ++j) s += " item[" + std::to_string(j) + "] = { type = 1; " + steps[i].parms[j] + " }";
        s += " } }\n";
    }
    return entity(name, "idTarget_ActionScript", s + "}");
}
std::string counter(const std::string& name) { return entity(name, "idTarget_GameStateIntSet", at(0, 0) + "gameStateDecl = \"" + name + "\"; value = 1;"); }

struct Rig {
    Files files;
    DeclLibrary decls{[this](const std::string& type, const std::string& name, std::string& out) {
        const auto it = files.find(type + "/" + name);
        return it != files.end() && (out = it->second, true);
    }};
    Story story{decls};
    std::unique_ptr<World> world;
    std::unique_ptr<People> people;
    Listener who;
    std::vector<std::string> cues, signals;
    int tasks = 0;
    bool bodies = false;  // without bones, but they have poses
    const AnimatedModel* body = nullptr;  // of "guys/ann.md6"

    explicit Rig(const std::string& map) {
        files["entitydef/none"] = "{ edit = { } }";
        files["map"] = "Version 3\n" + entity("spot", "idPlayerStart", at(0, 0)) + entity("ann", "idAI2", at(100, 0) + "npcName = \"#ann\"; aiEditable = { interactions = { playerInteraction = \"talk/ann\"; } }") + map;
        story.newGame("game/town", "spot");
    }
    bool enter(bool staged = true) {
        world = std::make_unique<World>(decls, story.jobs());
        registerSceneClasses(*world);
        std::string error;
        const auto box = [](const std::string&, ClipVolume& v) { return v.pieces.push_back({{{-50, -50, 0}, {50, 50, 100}}, {}}), true; };
        if (!world->load(files["map"], "game/town", box, story.worldOptions(), error)) return std::printf("%s\n", error.c_str()), false;
        const bool ok = story.entered(*world);
        PeopleSources s;
        s.line = [](const std::string& vo, uint32_t, VoiceLine& out) { return out.textKey = "#" + vo, out.sample = vo, out.seconds = vo == "vo/long" ? 9 : 1, out.visemes.clear(), out.visemes.push_back({0, 1, 0.5f, 2, 1}), true; };
        if (bodies) s.model = [](const std::string&) -> const AnimatedModel* { static const AnimatedModel none; return &none; };
        if (body) s.model = [this](const std::string& def) { return def == "guys/ann.md6" ? body : nullptr; };
        if (bodies || body) s.clip = [](const auto&, const std::string&) { return std::make_shared<const AnimClip>(); };
        people = std::make_unique<People>(s, story, decls);
        if (staged) people->enter(*world);
        look({0, 0, 0});
        return ok;
    }
    void look(Vec3 feet) { who.feet = feet, who.eye = feet + Vec3{0, 0, 70}; }
    void seconds(double t) {
        for (int n = int(t * kTicksPerSecond + 0.5); n > 0; --n) {
            people->step(*world, who);
            world->step();
            const std::vector<Event> events = world->takeEvents();
            for (const Event& e : events)
                if (e.type == Event::Type::Signal) signals.push_back(e.text2);
            story.handle(events);
            for (const SpeechCue& c : people->takeCues())
                if (!c.sample.empty()) cues.push_back(c.sample), tasks += c.task;  // the rest say that somebody is quiet
        }
    }
    void start(const char* name) { world->activate(world->find(name)->id, world->player()); }
    bool set(const std::string& state) const { return story.gameState(state) != 0; }
    Person& ann() { return *people->find(world->find("ann")->id); }
};

}  // namespace

TEST(who_hangs_in_the_air_is_let_down) {
    const auto flat = [](Vec3, float& z) { return z = 96, true; };
    CHECK_NEAR(heightOver(flat, {0, 0, 110}), 14, 1e-4f);
    CHECK(heightOver(flat, {0, 0, 96}) == 0 && heightOver(flat, {0, 0, 90}) == 0 && heightOver(flat, {0, 0, 130}) == 0);
    // Half over an edge the higher side carries him.
    const auto edge = [](Vec3 at, float& z) { return z = at.x > 0 ? 100.0f : 50.0f, true; };
    CHECK_NEAR(heightOver(edge, {-5, 0, 101}), 1, 1e-4f);
    CHECK(heightOver([](Vec3, float&) { return false; }, {0, 0, 5}) == 0);
}

TEST(steps_of_a_scene_are_read) {
    Rig r(scene("play", "ann", {{"IgnorePlayerApproach", {}},
                                {"Wait", {number(500)}},
                                {"Wait", {number(-1)}},
                                {"PlayInteractionVoiceOver", {line("vo/a"), text("$player1"), wide(400), number(0)}},
                                {"SetFocus", {text("lamp"), "", "", "", number(7)}},
                                {"ChangeAnimStateVia", {"", text("web/to"), text("web/by"), ""}},
                                {"MoveToPathPointNoFail", {text("spot"), line("_none")}},
                                {"Juggle", {number(3)}}}));
    CHECK(r.enter());
    const std::vector<SceneStep> s = readScene(r.world->find("play")->fields);
    CHECK(s.size() == 8);
    CHECK(s[0].kind == Kind::Heed && !s[0].flag);
    CHECK(s[1].kind == Kind::Wait && std::fabs(s[1].seconds - 0.5f) < 1e-5f);
    CHECK(s[2].seconds < 0);
    CHECK(s[3].kind == Kind::SayNear && s[3].text == "vo/a" && s[3].entity == "$player1" && s[3].distance == 400 && s[3].flag);
    CHECK(s[4].kind == Kind::Focus && s[4].entity == "lamp" && s[4].flag);
    CHECK(s[5].kind == Kind::Pose && s[5].text == "web/to" && s[5].via == "web/by");
    CHECK(s[6].kind == Kind::MoveTo && s[6].number == 3);
    CHECK(s[7].kind == Kind::Skip && s[7].name == "action_Juggle");
}

TEST(a_scene_goes_through_its_steps) {
    Rig r(counter("half") + counter("end") +
          scene("play", "ann", {{"IgnorePlayerApproach", {}}, {"PlayInteractionVoiceOver", {line("vo/a"), text("$player1"), wide(300), ""}}, {"Wait", {number(500)}}, {"Trigger", {text("half")}},
                                {"Juggle", {}}, {"PlayVoiceOver", {line("vo/b"), number(1)}}, {"Trigger", {text("end")}}, {"NoticePlayerApproach", {}}}));
    CHECK(r.enter());
    r.look({1000, 0, 0});
    r.start("play");
    r.seconds(3);
    CHECK(r.cues.empty() && r.ann().acting());  // she waits for the player to be near
    r.look({250, 0, 0});
    r.seconds(1.3);
    CHECK(r.cues.size() == 1 && r.cues[0] == "vo/a" && !r.set("half"));
    CHECK(r.people->subtitle().text != "" || !r.ann().talking());
    r.seconds(0.4);
    CHECK(r.set("half") && !r.set("end") && r.signals.size() == 1 && r.signals[0] == "action_Juggle");
    r.seconds(1.2);
    CHECK(r.set("end") && !r.ann().acting() && r.cues.back() == "vo/b");
}

// One can talk to her over a counter, from further away than her scene has it.
TEST(who_can_be_talked_to_goes_on_talking) {
    Rig r(counter("end") + scene("play", "ann", {{"PlayInteractionVoiceOver", {line("vo/a"), text("$player1"), wide(128), ""}}, {"Trigger", {text("end")}}}));
    CHECK(r.enter());
    r.look({155, 0, 0});
    r.start("play");
    r.seconds(3);
    CHECK(r.set("end") && !r.ann().acting());
}

TEST(nobody_starts_a_game_of_cards_by_himself) {
    for (const bool ends : {true, false}) {
        Rig r(counter("table") + scene("bye", "ann", {{"NoticePlayerApproach", {}}, {"ForcePlayerInteraction", {""}}}));
        r.files["aiplayerinteraction/talk/ann"] = std::string("{ edit = { interactList = { num = 1; item[0] = { interactName = \"play\"; messageVO = \"vo/a\"; messageTriggerEnt = \"table\"; messageExpiresInteraction = ") + (ends ? "true" : "false") + "; } } } }";
        CHECK(r.enter());
        r.start("bye");
        r.seconds(3);
        CHECK(r.set("table") == ends && !r.ann().acting());
    }
}

TEST(a_scene_goes_on_from_a_save) {
    Rig r(counter("end") + scene("play", "ann", {{"IgnorePlayerApproach", {}}, {"Wait", {number(2000)}}, {"PlayVoiceOver", {line("vo/a"), number(1)}}, {"Trigger", {text("end")}}, {"Wait", {number(-1)}}}));
    CHECK(r.enter());
    r.start("play");
    for (const double t : {1.0, 1.5}) {  // while she waits, and in the middle of the line
        r.seconds(t);
        const std::vector<uint8_t> save = r.story.save(*r.world, 1);
        std::string error;
        CHECK(r.story.load(save, error) && r.enter());
        CHECK(r.story.save(*r.world, 1).size() == save.size());
    }
    CHECK(!r.set("end"));
    r.seconds(1.2);  // the line begins anew
    CHECK(r.set("end") && r.cues.size() == 2);
    // Held where she is, but one can talk to her.
    CHECK(!r.ann().acting());
}

TEST(a_new_scene_takes_over) {
    Rig r(counter("late") + counter("end") + scene("one", "ann", {{"Wait", {number(3000)}}, {"Trigger", {text("late")}}}) + scene("two", "ann", {{"Wait", {number(100)}}, {"Trigger", {text("end")}}}));
    CHECK(r.enter());
    r.start("one");
    r.seconds(1);
    r.start("two");
    r.seconds(5);
    CHECK(r.set("end") && !r.set("late"));
}

TEST(without_a_stage_a_scene_still_triggers) {
    Rig r(counter("end") + scene("play", "ann", {{"PlayVoiceOver", {line("vo/a"), number(1)}}, {"MoveToEntity", {text("spot"), "", wide(10), "", ""}}, {"Wait", {number(300)}}, {"Trigger", {text("end")}}}));
    CHECK(r.enter(false));
    r.start("play");
    r.seconds(4);
    CHECK(r.set("end"));
}

TEST(a_scene_for_whoever_a_spawner_brought) {
    Rig r(counter("end") + entity("hole", "idTarget_Spawn", at(200, 0) + "targets = { num = 1; item[0] = \"bob\"; } entityDefs = { num = 1; item[0] = { name = \"bob\"; text = \"generated/maps/test/bob.decl\"; } }") +
          scene("play", "hole", {{"Trigger", {text("end")}}}));
    r.files["maps/test/bob"] = "{ class = \"idAI2\"; expandInheritance = false; edit = { health = 60; } }";
    CHECK(r.enter());
    r.start("play");
    r.seconds(0.5f);
    CHECK(!r.set("end"));  // nobody yet
    r.start("hole");
    r.seconds(1);
    r.start("play");
    r.seconds(0.5f);
    CHECK(r.set("end"));
}

TEST(damaged_scenes_do_no_harm) {
    Rig r(scene("play", "nobody", {{"Wait", {}}}) + entity("bare", "idTarget_ActionScript", "targets = { num = 1; item[0] = \"ann\"; }") +
          scene("odd", "ann", {{"MoveToEntity", {}}, {"SetFocus", {}}, {"TurnToEntity", {text("gone")}}, {"StartAnim", {text("no/such/pose"), number(1)}}, {"SetStandState", {number(-5)}}, {"Trigger", {}}, {"WaitForEntity", {}}}));
    CHECK(r.enter());
    for (const char* n : {"play", "bare", "odd"}) r.start(n);
    r.seconds(1);
    CHECK(!r.ann().acting());
    SceneLogic* s = sceneOf(r.world->find("odd"));
    CHECK(s && !s->running());
    const std::vector<uint8_t> junk(40, 0xff);
    StateIo io(junk);
    s->state(io);
    CHECK(io.failed());
}

TEST(walking_there) {
    Rig r(counter("end") + entity("door", "idInfo", at(100, 300)) + scene("play", "ann", {{"MoveToEntity", {text("door"), "", wide(20), "", ""}}, {"Trigger", {text("end")}}}));
    CHECK(r.enter());
    r.start("play");
    r.seconds(1);
    CHECK(r.ann().walking() && r.ann().feet().y > 5);
    // The player in her way stops her; she does not walk through him.
    r.look(r.ann().feet() + Vec3{0, 60, 0});
    r.seconds(2);
    CHECK(length(r.ann().feet() - r.who.feet) > 30);
    r.look({0, 0, 0});
    r.seconds(6);
    CHECK(r.set("end") && length(r.ann().feet() - Vec3{100, 300, 0}) < 21);
    CHECK(length(r.world->find("ann")->origin - r.ann().feet()) < 1);
}

// She opens the door on her way, unless it is locked: then the scene goes on all the same.
TEST(walking_through_a_door) {
    for (const bool locked : {false, true}) {
        Rig r(counter("end") + entity("spot2", "idInfo", at(100, 400)) + entity("door", "idDoor_Parametric", at(70, 200) + (locked ? "locked = true;" : "")) + entity("beside", "idDoor_Parametric", at(220, 200)) +
              scene("play", "ann", {{"MoveToEntity", {text("spot2"), "", wide(20), "", ""}}, {"Trigger", {text("end")}}}));
        CHECK(r.enter());
        const DoorLogic* const door = doorOf(r.world->find("door"));
        r.start("play");
        bool through = false;
        for (int i = 0; i < 100 && !through; ++i) {
            r.seconds(0.1f);
            through = r.ann().feet().y > 200;
            if (through) CHECK((door->state() == DoorLogic::State::Open) == !locked);
        }
        CHECK(through && doorOf(r.world->find("beside"))->state() == DoorLogic::State::Closed);
        r.seconds(6);
        CHECK(r.set("end"));
    }
}

TEST(to_idle_takes_its_time) {
    Rig r(counter("half") + counter("end") + scene("play", "ann", {{"PlayVoiceOver", {line("vo/a"), ""}}, {"Idle", {number(2000)}}, {"Trigger", {text("half")}}, {"Idle", {}}, {"Idle", {number(-1)}}, {"Trigger", {text("end")}}}));
    CHECK(r.enter());
    r.start("play");
    r.seconds(1.8);
    CHECK(!r.set("half"));
    r.seconds(0.4);
    CHECK(r.set("half") && r.set("end"));
}

TEST(a_loudspeaker_has_a_subtitle) {
    Rig r(entity("horn", "idSound", at(50, 0) + "waitForTrigger = true; voiceOver = \"vo/horn\"; voiceOverTalkerName = \"#horn\";"));
    CHECK(r.enter());
    r.seconds(0.1);
    CHECK(r.signals.empty());
    r.start("horn");
    r.seconds(0.1);
    CHECK(r.signals.size() == 1 && r.signals[0] == "vo/horn");
    r.people->announce(*r.world, r.world->find("horn")->id);
    CHECK(r.people->subtitle().text == "#vo/horn" && r.people->subtitle().speaker == "#horn");
    r.seconds(1.1);
    CHECK(r.people->subtitle().text.empty());
}

TEST(the_text_of_a_loudspeaker_goes_where_it_is_not_heard) {
    Rig r(entity("horn", "idSound", at(1000, 0) + "waitForTrigger = true; voiceOver = \"vo/horn\"; parms = { maxDistance = 600; }"));
    CHECK(r.enter());
    r.seconds(0.1);
    r.people->announce(*r.world, r.world->find("horn")->id);
    CHECK(r.people->subtitle().text.empty());
    // Out of several one is enough.
    VoiceLine line;
    const EntityId id = r.world->find("horn")->id;
    CHECK(r.people->caption(id, "vo/horn", "", 0, {{{1000, 0, 0}, 600}, {{0, 1000, 0}, 600}}, line) && r.people->subtitle().text.empty());
    CHECK(r.people->caption(id, "vo/horn", "", 0, {{{1000, 0, 0}, 600}, {{0, 500, 0}, 600}}, line) && r.people->subtitle().text == "#vo/horn");
    CHECK(r.people->caption(id, "vo/horn", "", 0, std::vector<Loudspeaker>(), line));
}

TEST(a_loudspeaker_does_not_talk_into_the_pauses_of_somebody) {
    Rig r(entity("horn", "idSound", at(400, 0) + "waitForTrigger = true; voiceOver = \"vo/long\";") + entity("line", "idTarget_PlayVoiceOver", "voiceOver = \"vo/his\";"));
    r.bodies = true;
    CHECK(r.enter());
    r.seconds(0.1);
    r.people->announce(*r.world, r.world->find("horn")->id);
    r.seconds(0.5);
    CHECK(r.people->subtitle().text == "#vo/long");
    r.people->announce(*r.world, r.world->find("line")->id, r.world->find("ann")->id);
    r.seconds(0.1);
    CHECK(r.people->subtitle().text == "#vo/his");
    r.seconds(1.5);  // he is through, and might go on
    CHECK(!r.ann().talking() && r.people->subtitle().text.empty());
    r.seconds(3);
    CHECK(r.people->subtitle().text == "#vo/long");
}

TEST(a_line_that_the_level_gives_to_somebody_is_his) {
    Rig r(entity("line", "idTarget_PlayVoiceOver", "voiceOver = \"vo/his\"; voiceOverTalkerName = \"#radio\"; targets = { num = 1; item[0] = \"ann\"; }"));
    r.bodies = true;
    CHECK(r.enter());
    r.seconds(0.1);
    r.people->announce(*r.world, r.world->find("line")->id, r.world->find("ann")->id);
    CHECK(r.ann().talking() && r.people->subtitle().text == "#vo/his" && r.people->subtitle().speaker == "#ann");
    r.seconds(1.1);
    CHECK(!r.ann().talking() && r.people->subtitle().text.empty() && r.cues.size() == 1 && r.tasks == 1);
    // Without anybody there it is only heard.
    r.people->announce(*r.world, r.world->find("line")->id, r.world->find("line")->id);
    CHECK(!r.ann().talking() && r.people->subtitle().speaker == "#radio");
}

TEST(who_fights_speaks_from_where_he_is) {
    Rig r(entity("bob", "idAI2", at(700, 30) + "npcName = \"#bob\";") + entity("driver", "idAnimated_AnimWeb", at(900, 0) + "subtitleName = \"#dan\";") + entity("line", "idTarget_PlayVoiceOver", at(-3000, 0) + "voiceOver = \"vo/his\"; targets = { num = 1; item[0] = \"bob\"; }"));
    CHECK(r.enter(false));
    const EntityId line = r.world->find("line")->id, bob = r.world->find("bob")->id;
    const auto said = [&](EntityId by) {
        r.people->takeCues();
        r.people->announce(*r.world, line, by);
        const std::vector<SpeechCue> c = r.people->takeCues();
        CHECK(c.size() == 1);
        return c.empty() ? 0.0f : c[0].mouth.x;
    };
    CHECK(said(bob) == 700 && r.people->subtitle().speaker == "#bob");
    // He also moves his mouth, and nobody else does.
    r.seconds(0.5);
    const std::vector<MouthShape> lips = r.people->mouthOf(bob);
    CHECK(lips.size() == 1 && lips[0].shape == 2 && lips[0].weight > 0.9f);
    CHECK(r.people->mouthOf(r.world->find("driver")->id).empty());
    r.seconds(1);
    CHECK(r.people->mouthOf(bob).empty());
    CHECK(said(line) == -3000);
    // Neither does the driver of an airship fight, but he takes his words along.
    const EntityId driver = r.world->find("driver")->id;
    r.people->takeCues();
    r.people->announce(*r.world, line, driver);
    const std::vector<SpeechCue> c = r.people->takeCues();
    CHECK(c.size() == 1 && c[0].mouth.x == 900 && c[0].follows == driver && c[0].speaker == line);
    r.world->find("bob")->actor->dead = true;
    CHECK(said(bob) == -3000);
}

// So much at once is not to be read any more, but all of it is heard.
TEST(of_many_that_talk_at_once_each_is_heard) {
    std::string lines;
    for (int i = 0; i < 12; ++i) lines += entity("line" + std::to_string(i), "idTarget_PlayVoiceOver", at(i, 0) + "voiceOver = \"vo/" + std::to_string(i) + "\";");
    Rig r(lines);
    CHECK(r.enter(false));
    for (int i = 0; i < 12; ++i) r.people->announce(*r.world, r.world->find("line" + std::to_string(i))->id);
    CHECK(r.people->takeCues().size() == 12);
}

namespace {
std::string offer(const std::string& job) {
    return "{ edit = { interactList = { num = 1; item[0] = { interactName = \"it\"; interactionJob = \"" + job + "\"; interactionJobVO = { jobOfferVO = \"vo/offer\"; } } } } }";
}
std::string after(const std::string& job, const std::string& more = {}) {
    return "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; preconditions = { num = " + std::string(job.empty() ? "0" : "1") + "; item[0] = { precondition = \"JOBPRECONDITION_JOB\"; jobDecl = \"" + job + "\"; } } " + more + " } }";
}
std::string settler(const std::string& name, int x) {
    return entity(name, "idAI2", at(x, 0) + "npcName = \"#" + name + "\"; aiEditable = { interactions = { playerInteraction = \"talk/" + name + "\"; } }");
}
}  // namespace

TEST(the_objective_prefers_what_others_wait_for) {
    Rig r(settler("bob", 200) + settler("cat", 300) + settler("dot", 400));
    r.files["aiplayerinteraction/talk/bob"] = offer("jobs/side"), r.files["aiplayerinteraction/talk/cat"] = offer("jobs/main"), r.files["aiplayerinteraction/talk/dot"] = offer("jobs/next");
    r.files["job/jobs/side"] = after(""), r.files["job/jobs/main"] = after(""), r.files["job/jobs/next"] = after("jobs/main");
    CHECK(r.enter());
    const Objective o = r.story.objective(*r.world);
    CHECK(o.job == "jobs/main" && o.personKey == "#cat" && o.hasPlace && o.place.x == 300);
}

// A small job may be taken without a word from anybody: a race against time that nothing else waits for.
TEST(the_objective_does_not_follow_what_is_only_for_fun) {
    Rig r(settler("bob", 200) + settler("cat", 300) + settler("dot", 400) + entity("track", "idInfoPath", at(900, 0)));
    r.files["aiplayerinteraction/talk/bob"] = offer("jobs/fun"), r.files["aiplayerinteraction/talk/cat"] = offer("jobs/main"), r.files["aiplayerinteraction/talk/dot"] = offer("jobs/next");
    r.files["job/jobs/fun"] = "{ edit = { jobType = \"JOBTYPE_SIMPLE\"; completeNPCName = \"#bob\"; acceptedMiniMapTravelEnt = { num = 1; item[0] = \"track\"; } } }";
    r.files["job/jobs/extra"] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL\"; } }";
    r.files["jobnotes/note/extra"] = "{ edit = { jobDeclReference = \"jobs/extra\"; } }";
    r.files["job/jobs/main"] = after(""), r.files["job/jobs/next"] = after("jobs/main");
    CHECK(r.enter());
    r.world->applyJob("jobs/fun", JobState::Accepted);
    Objective o = r.story.objective(*r.world);
    CHECK(o.job == "jobs/main" && o.personKey == "#cat" && o.place.x == 300);
    r.world->applyJob("jobs/extra", JobState::Accepted);
    r.world->jobs().giveNote("note/extra");
    CHECK(r.story.objective(*r.world).job == "jobs/main");
    // With nothing else to do it is as good as any.
    r.world->applyJob("jobs/main", JobState::Completed), r.world->applyJob("jobs/next", JobState::Completed);
    CHECK(r.story.objective(*r.world).job == "jobs/fun");
}

// The way goes to where the next note is given; in the level for a job, that job comes first.
TEST(the_objective_goes_from_note_to_note_where_a_job_belongs) {
    Rig r(settler("bob", 200) + entity("sign", "idTrigger", at(700, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }\ntargets = { num = 1; item[0] = \"second\"; }") + entity("second", "idTarget_GiveJobNote", at(800, 0) + "jobNote = \"note/second\";") +
          entity("third", "idTarget_GiveJobNote", at(1000, 0) + "jobNote = \"note/third\";"));
    r.files["job/jobs/main"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; completeNPCName = \"#bob\"; readyToTurnInMiniMapCompletionEnt = { num = 1; item[0] = \"bob\"; } } }";
    r.files["jobnotes/note/main"] = "{ edit = { jobDeclReference = \"jobs/main\"; } }";
    r.files["jobnotes/note/first"] = "{ edit = { jobDeclReference = \"jobs/extra\"; } }";
    r.files["jobnotes/note/second"] = "{ edit = { jobDeclReference = \"jobs/extra\"; removeNote = \"note/first\"; } }";
    r.files["jobnotes/note/third"] = "{ edit = { jobDeclReference = \"jobs/extra\"; removeNote = \"note/second\"; } }";
    CHECK(r.enter());
    const auto extra = [&](const std::string& map) { return "{ edit = { jobType = \"JOBTYPE_OPTIONAL\"; relevantMaps = { num = 1; item[0] = \"maps/" + map + ".map\"; } } }"; };
    r.files["job/jobs/extra"] = extra(r.world->map());
    r.world->applyJob("jobs/main", JobState::Accepted), r.world->applyJob("jobs/main", JobState::ReadyToTurnIn), r.world->applyJob("jobs/extra", JobState::Accepted);
    r.world->jobs().giveNote("note/main"), r.world->jobs().giveNote("note/first");
    Objective o = r.story.objective(*r.world);
    CHECK(o.job == "jobs/extra" && o.hasPlace && o.place.x == 700);
    r.world->jobs().removeNote("note/first"), r.world->jobs().giveNote("note/second");
    o = r.story.objective(*r.world);
    CHECK(o.job == "jobs/extra" && o.hasPlace && o.place.x == 1000);
    r.world->applyJob("jobs/extra", JobState::ReadyToTurnIn);
    CHECK(r.story.objective(*r.world).job == "jobs/main");
}

// A screen that does nothing yet still is where it goes on.
TEST(the_objective_leads_to_a_screen_that_gives_the_next_note) {
    Rig r(entity("panel", "idGuiEntity", at(700, 0) + "usable = true; initialState = \"INIT_STATE_STANDBY\"; target = \"relay\";") + entity("relay", "idTarget_Count", at(800, 0) + "targets = { num = 1; item[0] = \"second\"; }") +
          entity("second", "idTarget_GiveJobNote", at(900, 0) + "jobNote = \"note/second\";"));
    r.files["jobnotes/note/first"] = "{ edit = { jobDeclReference = \"jobs/extra\"; } }";
    r.files["jobnotes/note/second"] = "{ edit = { jobDeclReference = \"jobs/extra\"; removeNote = \"note/first\"; } }";
    CHECK(r.enter());
    r.files["job/jobs/extra"] = "{ edit = { relevantMaps = { num = 1; item[0] = \"maps/" + r.world->map() + ".map\"; } } }";
    r.world->applyJob("jobs/extra", JobState::Accepted);
    r.world->jobs().giveNote("note/first");
    CHECK(r.story.objective(*r.world).entity == r.world->find("panel")->id);
}

// A job without any note, which is over once he has come to some place.
TEST(the_objective_leads_on_where_the_main_story_waits_for_him) {
    for (const bool main : {true, false}) {
        Rig r(entity("gate", "idTrigger", at(700, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } targets = { num = 1; item[0] = \"over\"; }") +
              entity("over", "idTarget_Job", at(900, 0) + "jobDecl = \"jobs/travel\"; action = \"TARGETJOB_COMPLETED\";"));
        r.files["job/jobs/travel"] = std::string("{ edit = { jobType = \"") + (main ? "JOBTYPE_REQUIRED" : "JOBTYPE_OPTIONAL") + "\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; triggerMessage = \"#str_go\"; } } } }";
        CHECK(r.enter());
        CHECK(!r.story.objective(*r.world).hasPlace);
        r.world->applyJob("jobs/travel", JobState::Accepted);
        const Objective o = r.story.objective(*r.world);
        CHECK(o.hasPlace == main && (!main || (o.entity == r.world->find("gate")->id && o.noteKey == "#str_go")));
    }
}

// Nothing follows the last note of all, but something ends the game.
TEST(the_last_objective_leads_to_what_ends_the_game) {
    Rig r(entity("panel", "idGuiEntity", at(700, 0) + "usable = true; initialState = \"INIT_STATE_STANDBY\"; target = \"relay\";") + entity("relay", "idTarget_Count", at(800, 0) + "targets = { num = 1; item[0] = \"over\"; }") +
          entity("over", "idTarget_CompleteGame", at(900, 0)));
    r.files["jobnotes/note/last"] = "{ edit = { jobDeclReference = \"jobs/extra\"; } }";
    CHECK(r.enter());
    r.files["job/jobs/extra"] = "{ edit = { relevantMaps = { num = 1; item[0] = \"maps/" + r.world->map() + ".map\"; } } }";
    r.world->applyJob("jobs/extra", JobState::Accepted);
    r.world->jobs().giveNote("note/last");
    CHECK(r.story.objective(*r.world).entity == r.world->find("panel")->id);
}

// Or it goes on once somebody has fallen, who may not be there yet.
TEST(the_objective_leads_to_whose_death_gives_the_next_note) {
    for (const bool hidden : {false, true}) {
        Rig r(entity("chief", "idAI2", at(700, 0) + "health = 10; aiEditable = { death = { trigger = \"second\"; } }" + (hidden ? " hide = true;" : "")) + entity("gate", "idTrigger", at(400, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }\ntargets = { num = 1; item[0] = \"chief\"; }") +
              entity("second", "idTarget_GiveJobNote", at(900, 0) + "jobNote = \"note/second\";"));
        r.files["jobnotes/note/first"] = "{ edit = { jobDeclReference = \"jobs/extra\"; } }";
        r.files["jobnotes/note/second"] = "{ edit = { jobDeclReference = \"jobs/extra\"; removeNote = \"note/first\"; } }";
        CHECK(r.enter());
        r.files["job/jobs/extra"] = "{ edit = { relevantMaps = { num = 1; item[0] = \"maps/" + r.world->map() + ".map\"; } } }";
        r.world->applyJob("jobs/extra", JobState::Accepted);
        r.world->jobs().giveNote("note/first");
        const Entity* to = r.world->get(r.story.objective(*r.world).entity);
        CHECK(to && to->name == (r.world->find("chief")->present() ? "chief" : "gate"));
        CHECK(r.world->find("chief")->present() == !hidden);
    }
}

TEST(a_note_without_a_place_may_be_about_one_that_is_known) {
    const std::string note = "jobnote/wl2/distil/5_fill2";
    Rig r(entity("gate", "idTrigger", at(300, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }") + entity("game_target_jobs_givenote_usestil_2", "idTarget_GiveJobNote", at(900, 0) + "jobNote = \"" + note + "\";"));
    r.files["jobnotes/" + note] = "{ edit = { jobDeclReference = \"jobs/extra\"; } }";
    CHECK(r.enter());
    r.files["job/jobs/extra"] = "{ edit = { relevantMaps = { num = 1; item[0] = \"maps/" + r.world->map() + ".map\"; } } }";
    r.world->applyJob("jobs/extra", JobState::Accepted);
    r.world->jobs().giveNote(note);
    CHECK(r.story.objective(*r.world).entity == r.world->find("game_target_jobs_givenote_usestil_2")->id);
}

// The way out for this errand lies at the far end, as the stairs have fallen in. Not for who has come in again by them.
TEST(by_the_far_way_out_only_from_that_side) {
    const auto door = [](const char* name, float x, const char* to) { return entity(name, "idVolume_ShowGui_Leveltransition", at(x, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } targets = { num = 1; item[0] = \"" + to + "\"; }"); };
    const auto level = [](const char* name, const char* map) { return entity(name, "idTarget_LevelTransition", "mapName = \"" + std::string(map) + "\";"); };
    const std::string note = "jobnote/wl1/wspr/rdata/r_return";
    for (const bool far : {true, false}) {
        Rig r(door("front", far ? 3000.0f : 300.0f, "out") + door("volume_showgui_leveltransition_dc_streets", far ? 300.0f : 3000.0f, "on") + level("out", "game/wasteland1/wasteland1") + level("on", "game/wasteland1/deadcity1"));
        r.files["jobnotes/" + note] = "{ edit = { jobDeclReference = \"jobs/extra\"; } }";
        r.files["job/jobs/extra"] = "{ edit = { } }";
        CHECK(r.enter());
        r.world->applyJob("jobs/extra", JobState::Accepted), r.world->applyJob("jobs/extra", JobState::ReadyToTurnIn);
        r.world->jobs().giveNote(note);
        const Entity* to = r.world->get(r.story.objective(*r.world).entity);
        CHECK(to && to->name == (far ? "volume_showgui_leveltransition_dc_streets" : "front"));
    }
}

TEST(what_brings_the_next_note_when_it_is_taken_is_where_the_arrow_leads) {
    Rig r(entity("case", "idProp_Moveable", at(700, 0) + "inventoryDecl = \"inventory/papers\"; targets = { num = 1; item[0] = \"relay\"; }") + entity("relay", "idTarget_Count", at(100, 0) + "targets = { num = 1; item[0] = \"second\"; }") +
          entity("second", "idTarget_GiveJobNote", at(800, 0) + "jobNote = \"note/second\";"));
    r.files["jobnotes/note/first"] = "{ edit = { jobDeclReference = \"jobs/extra\"; } }";
    r.files["jobnotes/note/second"] = "{ edit = { jobDeclReference = \"jobs/extra\"; removeNote = \"note/first\"; } }";
    CHECK(r.enter());
    r.files["job/jobs/extra"] = "{ edit = { relevantMaps = { num = 1; item[0] = \"maps/" + r.world->map() + ".map\"; } } }";
    r.world->applyJob("jobs/extra", JobState::Accepted);
    r.world->jobs().giveNote("note/first");
    CHECK(r.story.objective(*r.world).entity == r.world->find("case")->id);
}

TEST(a_switch_that_a_note_asks_for_comes_first) {
    const std::string note = "jobnote/wl2/power/3_switch";
    Rig r(entity("game_func_mover_3", "idGuiEntity", at(2700, 0) + "usable = true; initialState = \"INIT_STATE_READY\";") + entity("sign", "idTrigger", at(700, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }\ntargets = { num = 1; item[0] = \"second\"; }") +
          entity("second", "idTarget_GiveJobNote", at(800, 0) + "jobNote = \"note/second\";"));
    r.files["jobnotes/" + note] = "{ edit = { jobDeclReference = \"jobs/extra\"; } }";
    r.files["jobnotes/note/second"] = "{ edit = { jobDeclReference = \"jobs/extra\"; removeNote = \"" + note + "\"; } }";
    CHECK(r.enter());
    r.files["job/jobs/extra"] = "{ edit = { relevantMaps = { num = 1; item[0] = \"maps/" + r.world->map() + ".map\"; } } }";
    r.world->applyJob("jobs/extra", JobState::Accepted);
    r.world->jobs().giveNote(note);
    CHECK(r.story.objective(*r.world).entity == r.world->find("game_func_mover_3")->id);
    r.world->find("game_func_mover_3")->hidden = true;
    CHECK(r.story.objective(*r.world).entity == r.world->find("sign")->id);
}

TEST(who_goes_ahead_is_followed_and_then_what_comes_next) {
    const std::string note = "jobnote/wl1/wspr/prison/3_help", guide = "ai_settlers_wellspring_marshall";
    Rig r(settler(guide, 800) + entity("next", "idEntity", at(5000, 0)));
    r.files["jobnotes/" + note] = "{ edit = { jobDeclReference = \"jobs/extra\"; waypointEntOverride = \"next\"; } }";
    r.files["job/jobs/extra"] = "{ edit = { } }";
    CHECK(r.enter());
    r.world->applyJob("jobs/extra", JobState::Accepted);
    r.world->jobs().giveNote(note);
    Entity &who = *r.world->find(guide), &player = *r.world->get(r.world->player());
    if (!who.actor) return;
    const auto goal = [&] { return r.story.objective(*r.world).entity; };
    CHECK(goal() == who.id);
    player.origin = who.origin + Vec3{80, 0, 0};
    CHECK(goal() == r.world->find("next")->id);
    // Having been with him is enough, until he goes on.
    player.origin = who.origin + Vec3{700, 0, 0};
    CHECK(goal() == r.world->find("next")->id);
    // A fight has driven him off meanwhile: back to who waits. The next time he gets further before that.
    player.origin = who.origin + Vec3{1100, 0, 0};
    CHECK(goal() == who.id);
    player.origin = who.origin + Vec3{80, 0, 0};
    CHECK(goal() == r.world->find("next")->id);
    player.origin = who.origin + Vec3{1100, 0, 0};
    CHECK(goal() == r.world->find("next")->id);
    player.origin = who.origin + Vec3{2100, 0, 0};
    CHECK(goal() == who.id);
    who.origin.y += 300;
    CHECK(goal() == who.id);
}

// He waits until those who attack are dead: the way is not on from him, but to them.
TEST(who_goes_ahead_is_not_left_in_a_fight) {
    const std::string note = "jobnote/wl1/wspr/prison/3_help", guide = "ai_settlers_wellspring_marshall";
    Rig r(settler(guide, 800) + settler("one", 1500) + settler("two", 1700) + settler("far", 4000) + entity("next", "idEntity", at(5000, 0)));
    r.files["jobnotes/" + note] = "{ edit = { jobDeclReference = \"jobs/extra\"; waypointEntOverride = \"next\"; } }";
    r.files["job/jobs/extra"] = "{ edit = { } }";
    CHECK(r.enter());
    r.world->applyJob("jobs/extra", JobState::Accepted);
    r.world->jobs().giveNote(note);
    Entity &who = *r.world->find(guide), &player = *r.world->get(r.world->player()), &one = *r.world->find("one"), &two = *r.world->find("two"), &far = *r.world->find("far");
    const EntityId next = r.world->find("next")->id;
    CHECK(who.actor && one.actor && two.actor && far.actor);
    if (!who.actor || !one.actor || !two.actor || !far.actor) return;
    const auto goal = [&] { return r.story.objective(*r.world).entity; };
    r.world->setEnemy(two.id, who.id), r.world->setEnemy(far.id, player.id);
    CHECK(goal() == who.id);  // first to him
    player.origin = who.origin + Vec3{80, 0, 0};
    CHECK(goal() == two.id);
    r.world->setEnemy(one.id, player.id);
    CHECK(goal() == two.id);  // not to and fro
    two.actor->dead = true;
    CHECK(goal() == one.id);
    // Perhaps there is no way to him: then on for a while, and once more to him.
    for (int i = 0; i < 121 * 60; ++i) r.world->step();
    CHECK(goal() == next);
    for (int i = 0; i < 60 * 60; ++i) r.world->step();
    CHECK(goal() == one.id);
    r.world->setEnemy(one.id, kNoEntity);
    CHECK(goal() == next);
}

// What somebody would have gone on to say after a job, had the player stayed.
TEST(the_objective_leads_back_to_who_had_more_to_say) {
    Rig r(settler("bob", 200) + settler("cat", 300));
    r.files["aiplayerinteraction/talk/bob"] = offer("jobs/parts"), r.files["aiplayerinteraction/talk/cat"] = offer("jobs/next");
    r.files["job/jobs/parts"] = after("", "completeNPCName = \"#bob\";");
    r.files["job/jobs/radio"] = "{ edit = { jobType = \"JOBTYPE_SIMPLE\"; preconditions = { num = 1; item[0] = { precondition = \"JOBPRECONDITION_JOB\"; jobDecl = \"jobs/parts\"; } } } }";
    r.files["job/jobs/next"] = after("jobs/radio");
    CHECK(r.enter());
    r.world->applyJob("jobs/parts", JobState::Completed);
    const Objective o = r.story.objective(*r.world);
    CHECK(o.job == "jobs/radio" && o.personKey == "#bob" && o.hasPlace && o.place.x == 200);
}

// A job may be over with another one that nobody offers, because it comes as the reward of a third.
TEST(the_objective_looks_for_who_gives_the_job_before) {
    Rig r(settler("bob", 200) + settler("cat", 300));
    r.files["aiplayerinteraction/talk/bob"] = offer("jobs/side"), r.files["aiplayerinteraction/talk/cat"] = offer("jobs/sponsor");
    r.files["job/jobs/side"] = after("");
    r.files["job/jobs/sponsor"] = "{ edit = { rewards = { num = 1; item[0] = { reward = \"JOBREWARD_JOBACCEPT\"; jobDecl = \"jobs/race\"; } } } }";
    r.files["job/jobs/race"] = "{ edit = { } }";
    r.files["job/jobs/car"] = "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JOB\"; jobDecl = \"jobs/race\"; } } } }";
    r.files["jobnotes/note/car"] = "{ edit = { jobDeclReference = \"jobs/car\"; } }";
    CHECK(r.enter());
    r.world->applyJob("jobs/car", JobState::Accepted);
    r.world->jobs().giveNote("note/car");
    const Objective o = r.story.objective(*r.world);
    CHECK(o.job == "jobs/car" && o.hasPlace && o.place.x == 300);
}

// A contest that was lost is to be had again from the same man, and not the way out.
TEST(the_objective_leads_back_to_who_gives_a_lost_job_again) {
    Rig r(settler("cat", 300));
    r.files["aiplayerinteraction/talk/cat"] = offer("jobs/show");
    r.files["job/jobs/show"] = "{ edit = { } }";
    r.files["job/jobs/sponsor"] = "{ edit = { completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JOB\"; jobDecl = \"jobs/show\"; } } } }";
    r.files["jobnotes/note/sponsor"] = "{ edit = { jobDeclReference = \"jobs/sponsor\"; } }";
    CHECK(r.enter());
    r.world->applyJob("jobs/sponsor", JobState::Accepted);
    r.world->jobs().giveNote("note/sponsor");
    r.world->applyJob("jobs/show", JobState::Accepted);
    r.world->applyJob("jobs/show", JobState::Failed);
    const Objective o = r.story.objective(*r.world);
    CHECK(o.job == "jobs/sponsor" && o.hasPlace && o.place.x == 300);
}

// A race wins a car, a sponsor gives the race, and he wants a show to be won first. Its host comes before the way out, and
// after him the way out, whose level is written in full. Other people's errands do not count.
TEST(the_objective_leads_to_who_takes_part_of_it) {
    Rig r(settler("bob", 200) + settler("cat", 300) + entity("door", "idVolume_ShowGui_Leveltransition", at(900, 0) + "targets = { num = 1; item[0] = \"to_town\"; }") +
          entity("to_town", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/town/town.map\";"));
    r.files["aiplayerinteraction/talk/bob"] = offer("jobs/errand"), r.files["aiplayerinteraction/talk/cat"] = offer("jobs/show");
    const auto over = [](const std::string& job) { return "completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JOB\"; jobDecl = \"" + job + "\"; } }"; };
    r.files["job/jobs/errand"] = r.files["job/jobs/show"] = after("");
    r.files["job/jobs/race"] = "{ edit = { } }";
    r.files["job/jobs/sponsor"] = "{ edit = { " + over("jobs/show") + " rewards = { num = 1; item[0] = { reward = \"JOBREWARD_JOBACCEPT\"; jobDecl = \"jobs/race\"; } } } }";
    r.files["job/jobs/car"] = "{ edit = { " + over("jobs/race") + " acceptedMiniMapTravelEnt = { num = 1; item[0] = \"gate_outside\"; } } }";
    r.files["jobnotes/note/car"] = "{ edit = { jobDeclReference = \"jobs/car\"; } }";
    CHECK(r.enter());
    for (const char* job : {"jobs/errand", "jobs/car", "jobs/sponsor", "jobs/show"}) r.world->applyJob(job, JobState::Accepted);
    r.world->jobs().giveNote("note/car");
    r.world->applyJob("jobs/errand", JobState::ReadyToTurnIn), r.world->applyJob("jobs/show", JobState::ReadyToTurnIn);
    Objective o = r.story.objective(*r.world);
    CHECK(o.job == "jobs/car" && o.hasPlace && o.place.x == 300);
    r.world->applyJob("jobs/show", JobState::Completed);
    o = r.story.objective(*r.world);
    CHECK(o.job == "jobs/car" && o.hasPlace && o.place.x == 900);
    // Where the sponsor's agent is, it is his turn.
    r.files["aiplayerinteraction/talk/dot"] = offer("jobs/sponsor");
    Rig there(settler("dot", 400));
    there.files.insert(r.files.begin(), r.files.end());
    CHECK(there.enter());
    for (const char* job : {"jobs/car", "jobs/sponsor"}) there.world->applyJob(job, JobState::Accepted);
    there.world->jobs().giveNote("note/car");
    there.world->applyJob("jobs/sponsor", JobState::ReadyToTurnIn);
    o = there.story.objective(*there.world);
    CHECK(o.hasPlace && o.place.x == 400);
    // The race itself is on somebody's list.
    Rig track(settler("bob", 200) + settler("eve", 500));
    track.files.insert(r.files.begin(), r.files.end());
    track.files["aiplayerinteraction/talk/eve"] = "{ edit = { interactList = { num = 1; item[0] = { interactName = \"races\"; raceCircuits = { num = 1; item[0] = \"circuits/a\"; } } } } }";
    track.files["racecircuit/circuits/a"] = "{ edit = { circuitRaces = { num = 2; item[0] = \"races/one\"; item[1] = \"races/two\"; } } }";
    track.files["race/races/one"] = "{ edit = { } }";
    track.files["race/races/two"] = "{ edit = { raceRewards = { num = 1; item[0] = { conditionType = \"REWARD_CONDITION_WIN\"; prizeType = \"RACE_PRIZE_READYTOTURNIN_JOB\"; jobDecl = \"jobs/race\"; } } } }";
    CHECK(track.enter());
    for (const char* job : {"jobs/car", "jobs/race"}) track.world->applyJob(job, JobState::Accepted);
    track.world->jobs().giveNote("note/car");
    o = track.story.objective(*track.world);
    CHECK(o.hasPlace && o.place.x == 500);
}

// Of a place of two levels a job may name only the first, though what it wants lies in the second.
TEST(what_a_job_asks_for_may_lie_one_level_further_on) {
    const std::string box = "clipModelInfo = { clipModelName = \"test/box\"; }\n";
    const auto way = [&](const std::string& name, float x, const std::string& map) {
        return entity(name, "idVolume_ShowGui_Leveltransition", at(x, 0) + box + "targets = { num = 1; item[0] = \"to_" + name + "\"; }") + entity("to_" + name, "idTarget_LevelTransition", at(0, 0) + "mapName = \"" + map + "\";");
    };
    Rig r(way("back", 400, "game/hall") + way("on", 900, "game/town2"));
    r.files["job/jobs/fetch"] = "{ edit = { relevantMaps = { num = 1; item[0] = \"maps/game/town.map\"; } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"item/wheel\"; } } } }";
    r.files["jobnotes/note/fetch"] = "{ edit = { jobDeclReference = \"jobs/fetch\"; } }";
    CHECK(r.enter());
    r.world->applyJob("jobs/fetch", JobState::Accepted);
    r.world->jobs().giveNote("note/fetch");
    const Objective o = r.story.objective(*r.world);
    CHECK(o.job == "jobs/fetch" && o.hasPlace && o.place.x == 900);
}

// The town's gate opens once its guard has been talked to; a trader beside it does not have to do with it.
TEST(before_a_shut_gate_the_arrow_leads_to_whoever_has_it_opened) {
    for (const char* const type : {"JOBTYPE_REQUIRED", "JOBTYPE_OPTIONAL"}) {
        const bool guard = std::string(type) == "JOBTYPE_REQUIRED";
        Rig r(entity("gate", "idVolume_ShowGui_Leveltransition", at(900, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } availableJobDecl = \"jobs/open\"; targets = { num = 1; item[0] = \"to_town2\"; }") +
              entity("to_town2", "idTarget_LevelTransition", at(0, 0) + "mapName = \"game/town2\";") + entity("mark", "idEntity", at(890, 0)) + settler("solo", 800));
        r.files["job/jobs/fetch"] = "{ edit = { acceptedMiniMapTravelEnt = { num = 1; item[0] = \"mark\"; } jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/fetch\"; } } } }";
        r.files["jobnotes/note/fetch"] = "{ edit = { jobDeclReference = \"jobs/fetch\"; } }";
        r.files["job/jobs/open"] = "{ edit = { jobType = \"JOBTYPE_SIMPLE\"; } }";
        r.files["job/jobs/ask"] = std::string("{ edit = { jobType = \"") + type + "\"; } }";
        r.files["aiplayerinteraction/talk/solo"] = offer("jobs/ask");
        CHECK(r.enter());
        r.world->applyJob("jobs/fetch", JobState::Accepted);
        r.world->jobs().giveNote("note/fetch");
        Objective o = r.story.objective(*r.world);
        CHECK(o.hasPlace && o.place.x == (guard ? 800 : 900) && (o.personKey == "#solo") == guard);
        r.world->applyJob("jobs/open", JobState::Completed);
        o = r.story.objective(*r.world);
        CHECK(o.hasPlace && o.place.x == 900 && o.personKey != "#solo");
    }
}

TEST(the_objective_finds_what_a_job_asks_for) {
    const std::string box = "clipModelInfo = { clipModelName = \"test/box\"; }\n";
    Rig r(entity("wheel", "idProp2", at(700, 0) + "inventoryDecl = \"item/wheel\";") + entity("gate", "idTrigger", at(900, 0) + box + "triggerFirst = true; targets = { num = 1; item[0] = \"relay\"; }") +
          entity("relay", "idTarget_Count", "targets = { num = 1; item[0] = \"done\"; }") + entity("done", "idTarget_Job", "jobDecl = \"jobs/enter\"; action = \"TARGETJOB_READYTOTURNIN\";") +
          entity("taken", "idTarget_Job", "jobDecl = \"jobs/enter\"; action = \"TARGETJOB_ACCEPTED\";"));
    const auto job = [](const std::string& completion, const std::string& note) {
        return "{ edit = { completion = { num = 1; item[0] = { " + completion + " } } jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"" + note + "\"; } } } }";
    };
    r.files["job/jobs/fetch"] = job("completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"item/wheel\";", "note/fetch");
    r.files["job/jobs/enter"] = job("completion = \"JOBCOMPLETE_TRIGGER\";", "note/enter");
    r.files["jobnotes/note/fetch"] = "{ edit = { jobDeclReference = \"jobs/fetch\"; } }";
    r.files["jobnotes/note/enter"] = "{ edit = { jobDeclReference = \"jobs/enter\"; } }";
    CHECK(r.enter());
    r.world->applyJob("jobs/fetch", JobState::Accepted);
    r.world->jobs().giveNote("note/fetch");
    Objective o = r.story.objective(*r.world);
    CHECK(o.job == "jobs/fetch" && o.hasPlace && o.place.x == 700);
    r.world->jobs().removeNote("note/fetch");
    r.world->applyJob("jobs/enter", JobState::Accepted);
    r.world->jobs().giveNote("note/enter");
    r.world->setHidden(r.world->find("gate")->id, true);
    CHECK(!r.story.objective(*r.world).hasPlace);  // not yet
    r.world->setHidden(r.world->find("gate")->id, false);
    CHECK(!r.story.objective(*r.world).hasPlace);  // something else has to come first
    r.start("gate");
    r.seconds(0.1);
    o = r.story.objective(*r.world);
    CHECK(o.job == "jobs/enter" && o.hasPlace && o.place.x == 900);
}

TEST(what_lies_behind_a_lid_is_the_goal_where_the_job_belongs) {
    for (const bool here : {true, false}) {
        Rig r(entity("ark", "idProp2", at(700, 0) + "inventoryDecl = \"item/ark\"; flags = { hide = true; }"));
        r.files["job/jobs/fetch"] = "{ edit = { relevantMaps = { num = 1; item[0] = \"maps/game/" + std::string(here ? "town" : "attic") +
                                    ".map\"; } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; inventoryDecl = \"item/ark\"; } } } }";
        r.files["jobnotes/note/fetch"] = "{ edit = { jobDeclReference = \"jobs/fetch\"; } }";
        CHECK(r.enter());
        r.world->applyJob("jobs/fetch", JobState::Accepted);
        r.world->jobs().giveNote("note/fetch");
        const Objective o = r.story.objective(*r.world);
        CHECK((o.hasPlace && o.place.x == 700) == here);
    }
}

TEST(the_story_goes_before_an_older_job_from_a_board) {
    for (const std::string type : {"JOBTYPE_REQUIRED", "JOBTYPE_SIMPLE"}) {
        Rig r(entity("gate", "idInfo", at(700, 0)) + entity("cellar", "idInfo", at(-700, 0)));
        r.files["job/jobs/main"] = std::string("{ edit = { jobType = \"") + type + "\"; acceptedMiniMapTravelEnt = { num = 1; item[0] = \"gate\"; } } }";
        r.files["job/jobs/posted"] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL_POSTED\"; jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"note/posted\"; } }"
                                     " acceptedMiniMapTravelEnt = { num = 1; item[0] = \"cellar\"; } } }";
        r.files["jobnotes/note/posted"] = "{ edit = { jobDeclReference = \"jobs/posted\"; } }";
        CHECK(r.enter());
        const auto take = [&](const char* job) { r.world->applyJob(job, JobState::Accepted), r.seconds(0.1); };
        take("jobs/posted");
        CHECK(r.story.objective(*r.world).job == "jobs/posted");
        take("jobs/main");
        CHECK(r.story.objective(*r.world).job == "jobs/main" && r.story.objective(*r.world).place.x == 700);
        // Also when a later step is over before that one.
        r.files["job/jobs/later"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; } }";
        take("jobs/later");
        r.world->applyJob("jobs/later", JobState::Completed), r.seconds(0.1);
        CHECK(r.story.objective(*r.world).job == "jobs/main");
        // Unless he picks it, or takes it only now.
        r.story.follow("jobs/posted");
        CHECK(r.story.objective(*r.world).job == "jobs/posted");
        r.story.follow("");
        r.world->applyJob("jobs/posted", JobState::Failed), take("jobs/posted");
        CHECK(r.story.objective(*r.world).job == "jobs/posted");
    }
}

TEST(the_player_picks_which_job_the_objective_is_about) {
    Rig r(entity("over", "idTarget_Job", "jobDecl = \"jobs/aside\"; action = \"TARGETJOB_COMPLETED\";"));
    for (const std::string name : {"main", "aside", "silent"}) {
        r.files["job/jobs/" + name] = std::string("{ edit = { jobType = \"") + (name == "main" ? "JOBTYPE_REQUIRED" : "JOBTYPE_OPTIONAL") + "\"; } }";
        r.files["jobnotes/note/" + name] = "{ edit = { jobDeclReference = \"jobs/" + name + "\"; noteText = \"#" + name + "\"; } }";
    }
    CHECK(r.enter());
    for (const std::string job : {"jobs/aside", "jobs/silent", "jobs/main"}) r.world->applyJob(job, JobState::Accepted);
    r.world->jobs().giveNote("note/aside"), r.world->jobs().giveNote("note/main");
    CHECK(r.story.objective(*r.world).job == "jobs/main" && r.story.followed().empty());
    CHECK(r.story.canFollow("jobs/aside") && !r.story.canFollow("jobs/silent") && !r.story.canFollow("jobs/none"));
    r.story.follow("jobs/aside");
    CHECK(r.story.objective(*r.world).job == "jobs/aside");
    // It is in the save.
    Story other(r.decls);
    std::string error;
    CHECK(other.load(r.story.save(*r.world, 0), error) && other.followed() == "jobs/aside");
    r.story.follow("");
    CHECK(r.story.objective(*r.world).job == "jobs/main");
    r.story.follow("jobs/aside");
    r.start("over");
    r.seconds(0.1);
    CHECK(r.story.followed().empty() && r.story.objective(*r.world).job == "jobs/main");
}

// All have to fall; they come one after the other, and only once the player gets there.
TEST(the_objective_goes_from_one_that_has_to_fall_to_the_next) {
    std::string all = entity("count", "idTarget_Count", "count = 2; targets = { num = 1; item[0] = \"done\"; }") + entity("done", "idTarget_Job", "jobDecl = \"jobs/drain\"; action = \"TARGETJOB_COMPLETED\";");
    for (const std::string n : {"1", "2"})
        all += entity("mutant" + n, "idAI2", at(n == "1" ? 700 : 1500, 0) + "hide = true; health = 10; aiEditable = { death = { trigger = \"count\"; } }") + entity("show" + n, "idTarget_Show", "targets = { num = 1; item[0] = \"mutant" + n + "\"; }") +
               entity("gate" + n, "idTrigger", at(n == "1" ? 400 : 1200, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } targets = { num = 1; item[0] = \"show" + n + "\"; }");
    // One of the jobs from a board leaves out which level it is about.
    for (const bool says : {true, false}) {
        Rig r(all);
        CHECK(r.enter());
        r.files["job/jobs/drain"] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL_POSTED\"; " + (says ? "relevantMaps = { num = 1; item[0] = \"maps/" + r.world->map() + ".map\"; }" : std::string()) + " completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; triggerMessage = \"#clean\"; } } } }";
        r.world->applyJob("jobs/drain", JobState::Accepted);
        const auto to = [&] {
            const Entity* e = r.world->get(r.story.objective(*r.world).entity);
            return e ? e->name : "";
        };
        for (const std::string n : {"1", "2"}) {
            r.seconds(2.1);
            CHECK(to() == "gate" + n);
            r.world->activateByName("gate" + n, r.world->player());
            r.seconds(2.1);
            CHECK(to() == "mutant" + n);
            r.world->damage(r.world->find("mutant" + n)->id, 1000, r.world->player());
        }
        r.seconds(2.1);
        CHECK(r.world->jobs().state("jobs/drain") == JobState::Completed);
    }
}

// What a board offers may say nothing but where it is.
TEST(a_job_without_a_note_can_be_picked_if_it_has_a_place) {
    for (const bool outside : {false, true}) {
        Rig r((outside ? entity("mouth", "idInfo", at(800, 0)) : std::string()) + entity("gate", "idVolume_ShowGui_Leveltransition", at(300, 0) + "targets = { num = 1; item[0] = \"to_wild\"; }") +
              entity("to_wild", "idTarget_LevelTransition", "mapName = \"game/wild/wild\"; spawnSpot = \"s\";"));
        const std::string rest = " relevantMaps = { num = 1; item[0] = \"maps/game/cellar.map\"; } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; triggerMessage = \"#clean\"; } } } }";
        const std::string place = "acceptedMiniMapTravelEnt = { num = 1; item[0] = \"mouth\"; }";
        r.files["job/jobs/drain"] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL_POSTED\"; " + place + rest;
        r.files["job/jobs/nowhere"] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL_POSTED\";" + rest;
        CHECK(r.enter());
        CHECK(!r.story.canFollow("jobs/drain"));
        for (const std::string job : {"jobs/drain", "jobs/nowhere"}) r.world->applyJob(job, JobState::Accepted);
        CHECK(r.story.canFollow("jobs/drain") && !r.story.canFollow("jobs/nowhere"));
        r.story.follow("jobs/drain");
        const Objective o = r.story.objective(*r.world);
        CHECK(o.job == "jobs/drain" && o.noteKey == "#clean" && o.hasPlace && o.entity == r.world->find(outside ? "mouth" : "gate")->id);
        r.world->applyJob("jobs/drain", JobState::Completed);
        CHECK(r.story.followed().empty());
    }
}

// A flower for somebody, a word with him, a bounty, a challenge: the marks out there are not in the town, who it is about may be.
TEST(a_job_for_somebody_without_a_note_leads_out_and_back_to_him) {
    Rig r(settler("bob", 500) + settler("cid", 600) + entity("sign", "idEntity", at(380, 0)) + entity("back", "idPlayerStart", at(360, 0)) + entity("gate", "idVolume_ShowGui_Leveltransition", at(300, 0) + "clipModelInfo = { clipModelName = \"test/box\"; } targets = { num = 1; item[0] = \"to_wild\"; }") +
          entity("to_wild", "idTarget_LevelTransition", "mapName = \"game/wild/wild\"; spawnSpot = \"s\";"));
    const auto job = [&](const std::string& name, const std::string& type, const std::string& out, const std::string& back, const std::string& who, const std::string& more) {
        const auto marks = [](const char* key, const std::string& m) { return m.empty() ? "" : std::string(key) + " = { num = 1; item[0] = \"" + m + "\"; } "; };
        r.files["job/jobs/" + name] = "{ edit = { jobType = \"JOBTYPE_" + type + "\"; " + marks("acceptedMiniMapTravelEnt", out) + marks("readyToTurnInMiniMapCompletionEnt", back) +
                                      (who.empty() ? "" : "completeNPCName = \"#" + who + "\"; ") + more + "} }";
    };
    const std::string word = "completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JUSTDISPLAY\"; triggerMessage = \"#word\"; } } ";
    job("flower", "OPTIONAL", "meadow", "town", "bob", "");
    job("word", "SIMPLE", "town", "town", "bob", word);
    job("bounty", "REPEATING", "", "town", "bob", "");
    job("wheels", "OPTIONAL", "town", "town", "", "");
    job("race", "OPTIONAL", "town", "town", "", "preconditions = { num = 1; item[0] = { precondition = \"JOBPRECONDITION_JOB\"; jobDecl = \"jobs/wheels\"; jobStatus = \"JOBPRECONDITIONSTATUS_ACCEPTED\"; } } ");
    job("main", "REQUIRED", "town", "town", "bob", "");
    r.files["aiplayerinteraction/talk/cid"] = "{ edit = { interactList = { num = 1; item[0] = { interactName = \"c\"; interactionJob = \"jobs/race\"; } } } }";
    CHECK(r.enter());
    const auto to = [&](const std::string& name) {
        r.story.follow("jobs/" + name);
        const Objective o = r.story.objective(*r.world);
        const Entity* e = r.world->get(o.entity);
        return o.job != "jobs/" + name || !e ? "" : e->name + (o.personKey.empty() ? "" : " " + o.personKey);
    };
    for (const std::string n : {"flower", "word", "bounty", "wheels", "main"}) r.world->applyJob("jobs/" + n, JobState::Accepted);
    CHECK(to("flower") == "gate" && to("word") == "bob #bob" && to("wheels") == "cid #cid");
    CHECK(!r.story.canFollow("jobs/bounty") && !r.story.canFollow("jobs/main"));
    r.world->applyJob("jobs/race", JobState::Accepted);
    CHECK(to("race") == "cid #cid");
    for (const std::string n : {"flower", "bounty"}) {
        r.world->applyJob("jobs/" + n, JobState::ReadyToTurnIn);
        CHECK(to(n) == "bob #bob");
    }
    // The mark at the end of the road hangs above the door.
    r.files["job/jobs/far"] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL\"; acceptedMiniMapTravelEnt = { num = 1; item[0] = \"sign\"; } } }";
    r.world->applyJob("jobs/far", JobState::Accepted);
    CHECK(to("far") == "gate");
    // So does the place where one comes back, a step before it.
    r.files["job/jobs/cellar"] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL_POSTED\"; acceptedMiniMapTravelEnt = { num = 1; item[0] = \"back\"; } } }";
    r.world->applyJob("jobs/cellar", JobState::Accepted);
    CHECK(to("cellar") == "gate");
}

// A race against the clock is over where nobody marked the map: back to whoever it names, or through the door behind which he is.
TEST(a_job_that_is_done_leads_to_whom_it_names_without_a_mark) {
    const auto door = [](const std::string& name, const std::string& map, float x) {
        return entity(name, "idVolume_ShowGui_Leveltransition", at(x, 0) + "targets = { num = 1; item[0] = \"to_" + name + "\"; }") + entity("to_" + name, "idTarget_LevelTransition", "mapName = \"" + map + "\"; spawnSpot = \"s\";");
    };
    for (const bool here : {true, false}) {
        Rig r((here ? settler("bob", 500) : std::string()) + door("wild", "game/wild/wild", 300) + door("inn", "game/wild/inn", 700));
        for (const std::string n : {"wild/inn/lap", "wild/camp/lap"}) r.files["job/jobs/" + n] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL\"; completeNPCName = \"#bob\"; } }";
        r.files["job/jobs/wild/inn/nobody"] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL\"; } }";
        CHECK(r.enter());
        for (const std::string n : {"jobs/wild/inn/lap", "jobs/wild/camp/lap", "jobs/wild/inn/nobody"}) {
            r.world->applyJob(n, JobState::Accepted);
            CHECK(!r.story.canFollow(n));
            r.world->applyJob(n, JobState::ReadyToTurnIn);
        }
        CHECK(!r.story.canFollow("jobs/wild/inn/nobody"));
        const auto to = [&](const std::string& job) {
            r.story.follow(job);
            const Objective o = r.story.objective(*r.world);
            const Entity* e = r.world->get(o.entity);
            return o.job != job || !e || o.personKey != "#bob" ? "" : e->name;
        };
        CHECK(to("jobs/wild/inn/lap") == (here ? "bob" : "inn"));
        CHECK(to("jobs/wild/camp/lap") == (here ? "bob" : "wild"));
        // Where one is put after losing it, there he is, whatever the job is called.
        r.files["job/jobs/wild/camp/show"] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL\"; completeNPCName = \"#bob\"; jobAutoTransitionInfo = { failSpawnInfo = { mapName = \"game/wild/inn.map\"; } } } }";
        r.world->applyJob("jobs/wild/camp/show", JobState::ReadyToTurnIn);
        CHECK(to("jobs/wild/camp/show") == (here ? "bob" : "inn"));
    }
}

// A race that somebody dared him to: who has left it, or lost it, finds the way back to him.
TEST(a_challenge_that_was_not_won_leads_back_to_who_gave_it) {
    for (const std::string more : {"", "jobTimerEvent = \"show/one\"; "}) for (const bool here : {true, false}) {
        Rig r((here ? settler("bob", 500) : std::string()) + entity("inn", "idVolume_ShowGui_Leveltransition", at(700, 0) + "targets = { num = 1; item[0] = \"to_inn\"; }") +
              entity("to_inn", "idTarget_LevelTransition", "mapName = \"game/wild/inn\"; spawnSpot = \"s\";"));
        const std::string job = "jobs/wild/inn/dare";
        r.files["job/" + job] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL\"; completeNPCName = \"#bob\"; " + more + "completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; triggerMessage = \"#win\"; } } } }";
        CHECK(r.enter());
        CHECK(!r.story.canFollow(job));
        r.world->applyJob(job, JobState::Accepted);
        CHECK(r.story.canFollow(job) == more.empty());
        if (!more.empty()) continue;
        r.story.follow(job);
        const Objective o = r.story.objective(*r.world);
        const Entity* const e = r.world->get(o.entity);
        CHECK(o.job == job && o.noteKey == "#win" && e && e->name == (here ? "bob" : "inn") && o.personKey == (here ? "#bob" : ""));
        // Or to where it is played.
        Rig stand(settler("bob", 500) + entity("stand", "idInfo", at(-300, 0) + "completionJob = \"" + job + "\";"));
        stand.files["job/" + job] = r.files["job/" + job];
        CHECK(stand.enter());
        stand.world->applyJob(job, JobState::Accepted), stand.story.follow(job);
        CHECK(stand.story.objective(*stand.world).entity == stand.world->find("stand")->id);
    }
}

// "See what he needs" is over once he has told, but only says so in what he then gives.
TEST(a_job_that_names_nobody_leads_to_who_ends_it) {
    for (const bool offers : {true, false}) {
        Rig r(settler("bob", 500) + entity("out", "idVolume_ShowGui_Leveltransition", at(700, 0) + "targets = { num = 1; item[0] = \"to_wild\"; }") + entity("to_wild", "idTarget_LevelTransition", "mapName = \"game/wild/wild\"; spawnSpot = \"s\";"));
        r.files["job/jobs/see"] = "{ edit = { jobType = \"JOBTYPE_SIMPLE\"; acceptedMiniMapTravelEnt = { num = 1; item[0] = \"mark_outside\"; } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JUSTDISPLAY\"; triggerMessage = \"#see\"; } } } }";
        r.files["job/jobs/first"] = "{ edit = { } }";
        r.files["job/jobs/wheels"] = "{ edit = { preconditions = { num = 1; item[0] = { precondition = \"JOBPRECONDITION_JOB\"; jobDecl = \"jobs/first\"; } } acceptRewards = { num = 1; item[0] = { reward = \"JOBREWARD_JOBCOMPLETION\"; jobDecl = \"jobs/see\"; } } } }";
        r.files["aiplayerinteraction/talk/bob"] = "{ edit = { interactList = { num = 1; item[0] = { interactName = \"b\"; interactionJob = \"jobs/wheels\"; } } } }";
        CHECK(r.enter());
        r.world->applyJob("jobs/see", JobState::Accepted);
        if (offers) r.world->applyJob("jobs/first", JobState::Completed);
        r.story.follow("jobs/see");
        const Objective o = r.story.objective(*r.world);
        const Entity* const e = r.world->get(o.entity);
        CHECK(o.job == "jobs/see" && o.noteKey == "#see" && e && e->name == (offers ? "bob" : "out"));
    }
}

// Behind a door that opens when somebody has said his piece, what was picked from elsewhere has to wait.
TEST(what_opens_the_only_way_out_comes_before_a_job_from_elsewhere) {
    Rig r(settler("bob", 500) + entity("out", "idVolume_ShowGui_Leveltransition", at(700, 0) + "availableJobDecl = \"jobs/next\"; targets = { num = 1; item[0] = \"to_wild\"; }") + entity("to_wild", "idTarget_LevelTransition", "mapName = \"game/wild/wild\"; spawnSpot = \"s\";"));
    r.files["job/jobs/far"] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL\"; acceptedMiniMapTravelEnt = { num = 1; item[0] = \"mark_outside\"; } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; triggerMessage = \"#far\"; } } } }";
    r.files["job/jobs/next"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; } }";
    r.files["aiplayerinteraction/talk/bob"] = "{ edit = { interactList = { num = 1; item[0] = { interactName = \"b\"; interactionJob = \"jobs/next\"; } } } }";
    CHECK(r.enter());
    r.world->applyJob("jobs/far", JobState::Accepted);
    r.story.follow("jobs/far");
    const auto to = [&] {
        const Objective o = r.story.objective(*r.world);
        const Entity* const e = r.world->get(o.entity);
        return e ? e->name : "";
    };
    CHECK(to() == "bob" && r.story.followed() == "jobs/far");
    r.world->applyJob("jobs/next", JobState::Accepted);
    CHECK(to() == "out");
}

// The main story goes on with somebody in another level, and only has a mark there.
TEST(who_is_done_in_a_side_level_is_led_out) {
    for (const std::string type : {"JOBTYPE_OPTIONAL", "JOBTYPE_OPTIONAL_POSTED", "JOBTYPE_REQUIRED"}) {
        Rig r(entity("gate", "idVolume_ShowGui_Leveltransition", at(300, 0) + "targets = { num = 1; item[0] = \"to_wild\"; }") + entity("to_wild", "idTarget_LevelTransition", "mapName = \"game/wild/wild\"; spawnSpot = \"s\";"));
        CHECK(r.enter());
        r.files["job/jobs/far"] = "{ edit = { jobType = \"JOBTYPE_SIMPLE\"; acceptedMiniMapTravelEnt = { num = 1; item[0] = \"elsewhere\"; } } }";
        r.files["job/jobs/bones"] = "{ edit = { jobType = \"" + type + "\"; relevantMaps = { num = 1; item[0] = \"maps/" + r.world->map() + ".map\"; } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; triggerMessage = \"#bones\"; } } } }";
        r.world->applyJob("jobs/far", JobState::Accepted);
        CHECK(!r.story.objective(*r.world).hasPlace);
        r.world->applyJob("jobs/bones", JobState::Accepted);
        CHECK(!r.story.objective(*r.world).hasPlace);
        r.world->applyJob("jobs/bones", JobState::Completed);
        const Objective o = r.story.objective(*r.world);
        CHECK(o.hasPlace == (type != "JOBTYPE_REQUIRED") && (!o.hasPlace || o.entity == r.world->find("gate")->id));
        // Nor does it matter that the main story had something to do here before.
        r.files["job/jobs/before"] = r.files["job/jobs/bones"].replace(r.files["job/jobs/bones"].find(type), type.size(), "JOBTYPE_REQUIRED");
        r.world->applyJob("jobs/before", JobState::Completed);
        CHECK(r.story.objective(*r.world).hasPlace == o.hasPlace);
    }
}

TEST(the_objective_of_the_place_one_is_in_comes_first) {
    Rig r(entity("heap", "idProp_BreakableLoot", at(900, 0) + "targets = { num = 1; item[0] = \"done\"; }") + entity("done", "idTarget_Job", "jobDecl = \"jobs/cellar\"; action = \"TARGETJOB_COMPLETED\";"));
    const auto job = [](const std::string& map) {
        return "{ edit = { jobType = \"JOBTYPE_OPTIONAL\"; relevantMaps = { num = 1; item[0] = \"maps/game/" + map + ".map\"; } completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; triggerMessage = \"#" + map + "\"; } } } }";
    };
    r.files["job/jobs/cellar"] = job("town");
    r.files["job/jobs/attic"] = job("attic");
    r.files["job/jobs/main"] = "{ edit = { } }";
    r.files["jobnotes/note/main"] = "{ edit = { jobDeclReference = \"jobs/main\"; noteText = \"#main\"; } }";
    CHECK(r.enter());
    r.world->applyJob("jobs/main", JobState::Accepted);
    r.world->jobs().giveNote("note/main");
    r.world->applyJob("jobs/attic", JobState::Accepted);
    CHECK(r.story.objective(*r.world).job == "jobs/main");  // that other place is elsewhere
    r.world->applyJob("jobs/cellar", JobState::Accepted);
    const Objective o = r.story.objective(*r.world);
    CHECK(o.job == "jobs/cellar" && o.noteKey == "#town" && o.hasPlace && o.place.x == 900);
    r.world->applyJob("jobs/cellar", JobState::Completed);
    CHECK(r.story.objective(*r.world).job == "jobs/main");
}

TEST(a_job_without_a_note_leads_to_whom_it_names) {
    Rig r(entity("gate", "idEntity", at(700, 0)));
    r.files["job/jobs/main"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; } }";
    r.files["jobnotes/note/main"] = "{ edit = { jobDeclReference = \"jobs/main\"; } }";
    r.files["job/jobs/ann"] = "{ edit = { jobType = \"JOBTYPE_SIMPLE\"; completeNPCName = \"#ann\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JUSTDISPLAY\"; } } acceptedMiniMapTravelEnt = { num = 1; item[0] = \"gate\"; } } }";
    r.files["job/jobs/ben"] = "{ edit = { jobType = \"JOBTYPE_SIMPLE\"; completeNPCName = \"#ben\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JUSTDISPLAY\"; } } acceptedMiniMapTravelEnt = { num = 1; item[0] = \"gate\"; } } }";
    r.files["job/jobs/work"] = "{ edit = { jobType = \"JOBTYPE_OPTIONAL\"; completeNPCName = \"#ann\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_ITEM\"; } } } }";
    r.files["job/jobs/cid"] = "{ edit = { jobType = \"JOBTYPE_SIMPLE\"; completeNPCName = \"#cid\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JUSTDISPLAY\"; } } } }";
    CHECK(r.enter());
    CHECK(!r.story.canFollow("jobs/ann"));  // nobody took it
    for (const std::string job : {"jobs/main", "jobs/ann", "jobs/ben", "jobs/cid", "jobs/work"}) r.world->applyJob(job, JobState::Accepted);
    r.world->jobs().giveNote("note/main");
    CHECK(r.story.objective(*r.world).job == "jobs/main");  // unless it is picked
    CHECK(r.story.canFollow("jobs/ann") && !r.story.canFollow("jobs/work"));
    r.world->applyJob("jobs/work", JobState::ReadyToTurnIn);
    CHECK(r.story.canFollow("jobs/work"));  // done: back to whoever takes it
    r.story.follow("jobs/ann");
    Objective o = r.story.objective(*r.world);
    CHECK(o.job == "jobs/ann" && o.personKey == "#ann" && o.entity == r.world->find("ann")->id);
    // He is elsewhere: to where that is.
    r.story.follow("jobs/ben");
    o = r.story.objective(*r.world);
    CHECK(o.job == "jobs/ben" && o.personKey == "#ben" && o.place.x == 700);
    // Nothing here says where: then the main story again.
    r.story.follow("jobs/cid");
    CHECK(r.story.objective(*r.world).job == "jobs/main");
}

TEST(a_board_offers_one_job_after_the_other) {
    Rig r(entity("board", "idProp_JobPosting", at(100, 0) + "displayName = \"#board\"; jobDeclList = { num = 5; item[0] = \"jobs/a\"; item[1] = \"jobs/later\"; item[2] = \"jobs/B\"; item[3] = \"jobs/shoot\"; item[4] = \"jobs/gone\"; }"));
    r.files["job/jobs/a"] = "{ edit = { jobNameId = \"#a\"; } }";
    r.files["job/jobs/b"] = "{ edit = { jobNameId = \"#b\"; } }";
    r.files["job/jobs/later"] = "{ edit = { preconditions = { num = 1; item[0] = { precondition = \"JOBPRECONDITION_JOB\"; jobDecl = \"jobs/a\"; } } } }";
    r.files["job/jobs/shoot"] = "{ edit = { sniperMission = true; } }";
    CHECK(r.enter());
    const Entity& board = *r.world->find("board");
    const auto read = [&] {
        r.world->use(board.id, r.world->player());
        r.people->readBoard(*r.world, board.id);
        return r.people->offer() ? r.people->offer()->job : "";
    };
    CHECK(r.world->promptOf(board) != nullptr);
    CHECK(read() == "jobs/a" && r.people->offer()->giver == "#board");
    r.people->answer(*r.world, false);
    CHECK(r.people->offer() && r.people->offer()->job == "jobs/b");
    r.people->answer(*r.world, false);
    CHECK(r.people->offer() && r.people->offer()->job == "jobs/shoot");
    r.people->answer(*r.world, false);
    CHECK(!r.people->offer());  // that was all
    CHECK(read() == "jobs/a");
    r.people->answer(*r.world, true);
    CHECK(!r.people->offer() && r.story.jobs().state("jobs/a") == JobState::Accepted);
    CHECK(read() == "jobs/b");
    r.look({900, 0, 0});
    r.seconds(0.1);
    CHECK(!r.people->offer());  // walked off
    CHECK(read() == "jobs/b");
    r.look({0, 0, 0});
    r.people->answer(*r.world, true);
    CHECK(read() == "jobs/shoot");
    r.people->answer(*r.world, true);
    CHECK(r.world->promptOf(board) == nullptr);
}

TEST(the_objective_knows_who_takes_it) {
    Rig r(settler("bob", 200));
    r.files["job/jobs/letter"] = "{ edit = { completeNPCName = \"#bob\"; } }";
    r.files["jobnotes/note/letter"] = "{ edit = { jobDeclReference = \"jobs/letter\"; } }";
    r.files["aiplayerinteraction/talk/bob"] = offer("jobs/other");
    CHECK(r.enter());
    r.world->applyJob("jobs/letter", JobState::ReadyToTurnIn);
    r.world->jobs().giveNote("note/letter");
    const Objective o = r.story.objective(*r.world);
    CHECK(o.hasPlace && o.entity == r.world->find("bob")->id);
}

TEST(some_jobs_are_over_on_the_way_there) {
    Rig r("");
    r.files["aiplayerinteraction/talk/ann"] = "{ edit = { approachRadius = 150; departureRadius = 256; interactList = { num = 2;"
        " item[0] = { interactName = \"first\"; approachVO = \"hey\"; interactionJob = \"jobs/near\"; }"
        " item[1] = { interactName = \"second\"; interactionJob = \"jobs/real\"; interactionJobVO = { jobOfferVO = \"offer\"; } } } } }";
    r.files["job/jobs/near"] = "{ edit = { jobType = \"JOBTYPE_DATAMANAGEMENT\"; giveAndCompleteOnApproach = true; } }";
    r.files["job/jobs/real"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; } }";
    CHECK(r.enter());
    const Objective o = r.story.objective(*r.world);
    CHECK(o.hasPlace && o.job == "jobs/real" && o.place.x == 100);  // it leads there though he says the other thing first
    r.look({-600, 0, 0});
    r.seconds(0.2);
    CHECK(r.story.jobs().state("jobs/near") == JobState::None);
    r.look({0, 0, 0});
    r.seconds(0.2);
    CHECK(r.story.jobs().state("jobs/near") == JobState::Completed);
    CHECK(r.story.jobs().state("jobs/real") == JobState::None);

    // Spoken to from where that is not near enough yet, he says the real thing at once.
    Rig q("");
    q.files.insert(r.files.begin(), r.files.end());
    std::string& talks = q.files["aiplayerinteraction/talk/ann"];
    talks.replace(talks.find("150"), 3, "60"), talks.replace(talks.find("256"), 3, "80");
    CHECK(q.enter());
    q.look({0, 0, 0}), q.seconds(0.2);
    CHECK(q.story.jobs().state("jobs/near") == JobState::None);
    q.people->use(*q.world);
    q.seconds(1.5);
    CHECK(q.story.jobs().state("jobs/near") == JobState::Completed);
    CHECK(q.people->offer() && q.people->offer()->job == "jobs/real");
}

TEST(a_job_of_the_story_without_a_note_leads_on) {
    const std::string ben = settler("ben", 500);
    Rig r(ben);
    // It is ready, and the one who takes it is here; or it is over with another that he has yet to give.
    r.files["job/jobs/bring"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JOB\"; jobDecl = \"jobs/after\"; } } } }";
    r.files["job/jobs/after"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; completeNPCName = \"#ben\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JUSTDISPLAY\"; } } } }";
    CHECK(r.enter());
    CHECK(!r.story.objective(*r.world).hasPlace);
    r.world->applyJob("jobs/bring", JobState::Accepted);
    const Objective o = r.story.objective(*r.world);
    CHECK(o.hasPlace && o.job == "jobs/bring" && o.personKey == "#ben" && o.place.x > 400);
}

// He walked off while somebody talked to him: back there.
TEST(the_objective_leads_back_to_who_waits_for_him) {
    struct Waiter : EntityLogic {
        const char* waits() const override { return "ann"; }
    };
    Rig r(entity("talk", "idTarget_Count", at(0, 0)));
    CHECK(r.enter());
    CHECK(!r.story.objective(*r.world).hasPlace);
    r.world->find("talk")->script = std::make_unique<Waiter>();
    const Objective o = r.story.objective(*r.world);
    CHECK(o.hasPlace && o.personKey == "#ann" && o.entity == r.world->find("ann")->id);
}

// Two who talk to each other, each with steps of his own; the second begins half a second later.
TEST(a_talk_in_passing_has_steps_for_each) {
    const std::string bob = settler("bob", 150);
    Rig r(counter("end") + bob + entity("chat", "idAIInteraction", at(0, 0) + "targets = { num = 3; item[0] = \"ann\"; item[1] = \"bob\"; item[2] = \"nobody\"; }\ninteractionDecl = \"town/chat\";") + entity("lost", "idAIInteraction", at(0, 0) + "targets = { num = 1; item[0] = \"ann\"; }\ninteractionDecl = \"town/none\";"));
    const auto says = [](const std::string& vo) { return "item[0] = { eventName = \"action_PlayVoiceOver\"; parms = { num = 2; item[0] = { type = 4; declVal = \"" + vo + "\"; strVal = \"#who_says_it\"; } item[1] = { type = 1; intVal = 1; } } }"; };
    r.files["aiinteraction/town/chat"] = "{ edit = { events = { num = 3;\n"
        "item[0] = { type = \"IEV_ACTIONSCRIPT\"; actorIndex = 0; actionScript = { num = 1; " + says("vo/a") + " } }\n"
        "item[1] = { type = \"IEV_ACTIONSCRIPT\"; timeMS = 500; actorIndex = 1; actionScript = { num = 2; " + says("vo/b") + " item[1] = { eventName = \"action_Trigger\"; parms = { num = 1; item[0] = { type = 3; strVal = \"end\"; } } } } }\n"
        "item[2] = { type = \"IEV_ACTIONSCRIPT\"; actorIndex = 7; actionScript = { num = 1; " + says("vo/c") + " } } } } }";
    CHECK(r.enter());
    r.start("chat"), r.start("lost");
    r.seconds(0.3);
    CHECK(r.cues == std::vector<std::string>{"vo/a"});
    const std::vector<uint8_t> save = r.story.save(*r.world, 1);
    std::string error;
    CHECK(r.story.load(save, error) && r.enter());
    r.seconds(0.4);  // hers begins anew
    CHECK(r.cues.size() == 3 && r.cues.back() == "vo/b" && !r.set("end"));
    r.seconds(1.2);
    CHECK(r.set("end") && !r.ann().acting());
}

TEST(parts_of_a_figure_come_and_go) {
    const auto shows = [](const std::string& name, const char* mesh, const char* hide) { return entity(name, "idTarget_HideShowMesh", at(0, 0) + "targets = { num = 1; item[0] = \"arm\"; } meshName = \"" + mesh + "\";" + hide); };
    Rig r(entity("arm", "idAnimated_AnimWeb", at(300, 0) + "hideMeshes = { num = 2; item[0] = \"Dart\"; item[1] = \"cup\"; }") + shows("take", "dart", "") + shows("give", "Dart", " hide = false;") + shows("odd", "", ""));
    CHECK(r.enter());
    const auto hidden = [&] { return r.seconds(0.1), hiddenMeshes(*r.world, *r.world->find("arm")); };
    CHECK((hidden() == std::vector<std::string>{"cup", "dart"}));
    r.start("give"), r.start("odd");
    CHECK((hidden() == std::vector<std::string>{"cup"}));
    const std::vector<uint8_t> save = r.story.save(*r.world, 1);
    std::string error;
    CHECK(r.story.load(save, error) && r.enter());
    CHECK((hidden() == std::vector<std::string>{"cup"}));
    r.start("take");
    CHECK((hidden() == std::vector<std::string>{"cup", "dart"}));
    r.start("give");
    CHECK((hidden() == std::vector<std::string>{"cup"}));
}

TEST(the_objective_knows_who_closes_a_job_in_passing) {
    Rig r(settler("bob", 200) + settler("ben", 500));
    r.files["jobnotes/note/back"] = "{ edit = { jobDeclReference = \"jobs/long\"; } }";
    r.files["job/jobs/long"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_JOB\"; jobDecl = \"jobs/part\"; } } acceptedMiniMapTravelEnt = { num = 1; item[0] = \"far_away\"; } } }";
    r.files["job/jobs/part"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; } }";
    r.files["job/jobs/close"] = "{ edit = { jobType = \"JOBTYPE_DATAMANAGEMENT\"; giveAndCompleteOnApproach = true; preconditions = { num = 1; item[0] = { precondition = \"JOBPRECONDITION_JOB\"; jobDecl = \"jobs/part\"; jobStatus = \"JOBPRECONDITIONSTATUS_READYTOTURNIN\"; } }"
        " rewards = { num = 1; item[0] = { reward = \"JOBREWARD_JOBCOMPLETION\"; jobDecl = \"jobs/part\"; } } } }";
    r.files["aiplayerinteraction/talk/ben"] = "{ edit = { approachRadius = 150; departureRadius = 256; interactList = { num = 1; item[0] = { interactName = \"first\"; approachVO = \"hey\"; interactionJob = \"jobs/close\"; } } } }";
    CHECK(r.enter());
    r.world->applyJob("jobs/long", JobState::Accepted), r.world->applyJob("jobs/part", JobState::Accepted);
    r.world->jobs().giveNote("note/back");
    CHECK(!r.story.objective(*r.world).hasPlace);
    r.world->applyJob("jobs/part", JobState::ReadyToTurnIn);
    const Objective o = r.story.objective(*r.world);
    CHECK(o.hasPlace && o.job == "jobs/long" && o.place.x == 500);
}

TEST(who_goes_on_when_the_player_comes_back_is_shown_when_nothing_else_is) {
    Rig r(settler("ben", 500));
    r.files["job/jobs/taken"] = "{ edit = { jobType = \"JOBTYPE_SIMPLE\"; } }";
    r.files["job/jobs/on"] = "{ edit = { jobType = \"JOBTYPE_DATAMANAGEMENT\"; giveAndCompleteOnApproach = true; preconditions = { num = 1; item[0] = { precondition = \"JOBPRECONDITION_JOB\"; jobDecl = \"jobs/taken\"; } } } }";
    r.files["aiplayerinteraction/talk/ben"] = "{ edit = { approachRadius = 150; departureRadius = 256; interactList = { num = 1; item[0] = { interactName = \"first\"; approachVO = \"hey\"; interactionJob = \"jobs/on\"; } } } }";
    CHECK(r.enter());
    CHECK(!r.story.objective(*r.world).hasPlace);
    r.world->applyJob("jobs/taken", JobState::Accepted), r.world->applyJob("jobs/taken", JobState::Completed);
    const Objective o = r.story.objective(*r.world);
    CHECK(o.hasPlace && o.job == "jobs/on" && o.personKey == "#ben" && o.place.x == 500);
    r.world->applyJob("jobs/on", JobState::Accepted), r.world->applyJob("jobs/on", JobState::Completed);
    CHECK(!r.story.objective(*r.world).hasPlace);
}

TEST(a_job_that_does_not_say_where_to_go_leads_to_who_has_the_next_one) {
    Rig r(settler("ann", 200) + settler("ben", 500));
    r.files["job/jobs/travel"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; completion = { num = 1; item[0] = { completion = \"JOBCOMPLETE_TRIGGER\"; } } } }";
    r.files["job/jobs/next"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; preconditions = { num = 1; item[0] = { precondition = \"JOBPRECONDITION_JOB\"; jobDecl = \"jobs/travel\"; } } } }";
    r.files["aiplayerinteraction/talk/ben"] = "{ edit = { approachRadius = 150; departureRadius = 256; interactList = { num = 1; item[0] = { interactName = \"first\"; interactionJob = \"jobs/next\"; } } } }";
    CHECK(r.enter());
    CHECK(!r.story.objective(*r.world).hasPlace);
    r.world->applyJob("jobs/travel", JobState::Accepted);
    const Objective o = r.story.objective(*r.world);
    CHECK(o.hasPlace && o.job == "jobs/travel" && o.personKey == "#ben" && o.place.x == 500);
}

TEST(who_waits_for_the_player_is_shown_when_nothing_else_is) {
    Rig r(settler("ben", 900) + counter("end") + scene("play", "ben", {{"WaitForEntity", {text("$player1"), wide(150)}}, {"Trigger", {text("end")}}}));
    CHECK(r.enter());
    r.seconds(0.1);
    CHECK(!r.story.objective(*r.world).hasPlace);
    r.start("play");
    r.seconds(0.5);
    const Objective o = r.story.objective(*r.world);
    CHECK(o.hasPlace && o.personKey == "#ben" && o.place.x == 900 && !r.set("end"));
    r.look({850, 0, 0});
    r.seconds(0.5);
    CHECK(r.set("end") && !r.story.objective(*r.world).hasPlace);
}

TEST(how_people_sit_and_stand_from_the_start) {
    const auto routine = [](const char* pose) {
        return std::string("spawnSettings = { actionScript = { num = 2; item[0] = { eventName = \"action_SetScriptAbort\"; } item[1] = { eventName = \"action_LoopAnim\"; parms = { num = 1; item[0] = { type = 3; strVal = \"") + pose + "\"; } } } } } ";
    };
    const auto man = [](const char* name, const std::string& more, const char* node = "", const std::string& start = "") {
        const std::string to = *node ? std::string("targets = { num = 1; item[0] = \"") + node + "\"; }" : "";
        return entity(name, "idAI2", at(300, 0) + "aiEditable = { behaviors = { decl = \"behaviors/settlers/calm\"; } " + start + "} aiConstants = { animation = { animWebs = { num = 1; animWebs[0] = \"w\"; } } } " + more + to);
    };
    const auto seat = [](const char* body, const char* state) { return std::string("actorEditable = { bodyState = \"") + body + "\"; sitState = \"" + state + "\"; } "; };
    Rig r(man("crate", seat("POSTURE_SITTING", "SITSTATE_11")) + man("stands", seat("POSTURE_STANDING", "SITSTATE_11")) + man("unknown", seat("POSTURE_SITTING", "SITSTATE_12")) +
          man("odd", seat("POSTURE_SITTING", "SITSTATE_x/y")) + man("told", seat("POSTURE_SITTING", "SITSTATE_11") + "animWebParms = { initialWebNode = \"hands_relaxed/lean\"; } ") +
          man("anyhow", "actorEditable = { bodyState = \"POSTURE_SITTING\"; } ") + man("leans", "actorEditable = { standState = \"STANDSTATE_4\"; } ") + man("other", "actorEditable = { standState = \"STANDSTATE_5\"; } ") +
          man("placed", "", "chair") + man("busy", seat("POSTURE_SITTING", "SITSTATE_11"), "bar") + entity("chair", "idActionNode", at(300, 0) + "sitState = \"SITSTATE_11\";") +
          entity("bar", "idActionNode", at(300, 0) + "anims = { num = 1; item[0] = { animWebNode = \"hands_relaxed/lean\"; } }") +
          man("plays", "", "", routine("play")) + man("lost", seat("POSTURE_SITTING", "SITSTATE_11"), "", routine("nothing")) + man("long", "", "", routine("w/hands_relaxed/lean")) +
          scene("scene", "stands", {{"LoopAnim", {text("play")}}, {"Wait", {number(-1)}}}));
    const auto node = [](const char* name) { return std::string("node \"") + name + "\" { blendTrees { tree { anims { alias {\nname \"" + name + "\"\nwrap WRAP_REPEAT\n} } } } edges { } }\n"; };
    r.files["animweb/w"] = "{ subWebs { subWeb \"hands_relaxed\" {\n" + node("idle") + node("idle4") + node("idle_sit") + node("idle_sit11") + node("lean") + "} subWeb \"hands_actionScript\" {\n" + node("play") + "} } }";
    r.bodies = true;
    CHECK(r.enter());
    r.seconds(0.1);
    const auto pose = [&](const char* name) -> std::string {
        const Entity* e = r.world->find(name);
        const Person* p = e ? r.people->find(e->id) : nullptr;
        return p ? p->pose() : "nobody";
    };
    CHECK(pose("crate") == "hands_relaxed/idle_sit11" && pose("placed") == "hands_relaxed/idle_sit11");
    CHECK(pose("plays") == "hands_actionscript/play" && pose("lost") == "hands_relaxed/idle_sit11" && pose("long") == "hands_relaxed/lean");
    CHECK(pose("stands") == "hands_relaxed/idle" && pose("unknown") == "hands_relaxed/idle" && pose("odd") == "hands_relaxed/idle_sit");
    CHECK(pose("anyhow") == "hands_relaxed/idle_sit" && pose("leans") == "hands_relaxed/idle4" && pose("other") == "hands_relaxed/idle");
    CHECK(pose("told") == "hands_relaxed/lean" && pose("busy") == "hands_relaxed/lean");
    // Scenes name some poses without where they are.
    r.start("scene");
    r.seconds(1);
    CHECK(pose("stands") == "hands_actionscript/play");
    // What a script asks for lasts.
    r.people->sendTo(r.world->find("other")->id, "hands_relaxed/lean");
    r.people->sendTo(r.world->find("leans")->id, "hands_relaxed/nothing");
    r.people->sendTo(r.world->find("chair")->id, "hands_relaxed/lean");
    r.seconds(5);
    CHECK(pose("other") == "hands_relaxed/lean" && pose("leans") == "hands_relaxed/idle4");
}

// What people begin with is read before the game starts, and changes nothing in the level.
TEST(what_people_begin_with_is_read_beforehand) {
    Rig r(entity("ben", "idAI2", at(300, 0) + "aiEditable = { behaviors = { decl = \"behaviors/settlers/calm\"; } } aiConstants = { animation = { animWebs = { num = 1; animWebs[0] = \"w\"; } } } renderModelInfo = { model = \"guys/ben.md6\"; }"));
    r.files["animweb/w"] = "{ subWebs { subWeb \"hands_relaxed\" {\nnode \"idle\" { blendTrees { tree { anims { alias {\nname \"idle\"\nwrap WRAP_REPEAT\n} } } } edges { } }\n} } }";
    r.bodies = true;
    CHECK(r.enter());
    std::set<std::string> clips;
    static const AnimatedModel none;
    PeopleSources s;
    s.model = [](const std::string&) { return &none; };
    s.clip = [&](const auto&, const std::string& name) { clips.insert(name); return std::make_shared<const AnimClip>(); };
    const std::vector<uint8_t> before = r.world->saveState();
    readPeople(*r.world, s, r.decls);
    CHECK(clips.count("idle"));
    CHECK(r.world->saveState() == before);
    r.files.clear();  // the web is there already
    r.seconds(0.1);
    CHECK(r.people->find(r.world->find("ben")->id)->pose() == "hands_relaxed/idle");
    readPeople(*r.world, PeopleSources(), r.decls);  // without anything to read from
}

// A tool is a model without joints, and the body says where it goes.
TEST(people_hold_their_tools) {
    AnimatedModel body;
    body.skeleton.names.push_back("origin"), body.skeleton.parents.push_back(-1);
    body.skeleton.bind.resize(1), body.skeleton.inverseBind.resize(1);
    for (const float side : {-9.f, 9.f}) {
        JointTag t;
        t.prop = "models/Tools/Hammer.lwo", t.name = side < 0 ? "right_hand" : "left_hand", t.joint = "origin", t.offset.translation = {0, side, 40};
        body.def.tags.push_back(t);
    }
    const auto drawn = [&](const std::string& item, const std::string& slot, Vec3& where) {
        Rig r("");
        r.body = &body;
        r.files["inventoryitem/tools/hammer"] = "{ edit = { thirdPersonStatic = \"models/tools/hammer.lwo\"; equipSlot = \"EQUIP_RIGHT_HAND\"; } }";
        r.files["inventoryitem/tools/hammer_left"] = "{ inherit = \"tools/hammer\"; edit = { equipSlot = \"EQUIP_LEFT_HAND\"; } }";
        r.files["inventoryitem/tools/later"] = "{ inherit = \"tools/hammer\"; edit = { initiallyHidden = true; } }";
        std::string& map = r.files["map"];
        map.replace(map.find("npcName"), 0, "renderModelInfo = { model = \"guys/ann.md6\"; } startingInventory = { num = 1; item[0] = { startSlot = \"" + slot + "\"; inventoryDecl = \"" + item + "\"; } }\n");
        CHECK(r.enter());
        r.seconds(0.1);
        DynamicFrame frame;
        r.people->draw(frame, [](const std::string& name) { return name == "guys/ann.md6" ? 1u : name == "models/tools/hammer.lwo" ? 2u : kNone; });
        for (const DynamicInstance& i : frame.world)
            if (i.mesh == 2) return where = {i.transform.m[12], i.transform.m[13], i.transform.m[14]}, true;
        CHECK(!frame.world.empty());
        // Not from within: neither he nor what he holds, until the eye is well outside again.
        const Vec3 feet = r.people->all().front().feet();
        const auto seen = [&](Vec3 from) {
            DynamicFrame f;
            const Vec3 eye = feet + from;
            r.people->draw(f, [](const std::string& name) { return name == "guys/ann.md6" ? 1u : kNone; }, &eye);
            return !f.world.empty();
        };
        CHECK(seen({20, 0, 60}) && !seen({17, 0, 60}) && !seen({20, 0, 60}) && seen({23, 0, 60}) && seen({20, 0, 60}));
        CHECK(seen({0, 0, 90}) && seen({0, 0, -5}));
        return false;
    };
    Vec3 at;
    CHECK(drawn("tools/hammer", "EQUIPPED", at) && std::fabs(at.y + 9) < 0.01f && std::fabs(at.z - 40) < 0.01f);
    CHECK(drawn("tools/hammer_left", "EQUIPPED", at) && std::fabs(at.y - 9) < 0.01f);
    CHECK(!drawn("tools/hammer", "HOLSTERED", at));
    CHECK(!drawn("tools/later", "EQUIPPED", at));
}
