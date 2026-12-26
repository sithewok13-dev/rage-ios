// Tests of scenes that settlers act out, of walking, and of how the next objective is found. All data here is made up;
// the names of the fields are those of the maps.
#include "tests/check.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <string>

#include "engine/game/story/people.h"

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
        s.line = [](const std::string& vo, uint32_t, VoiceLine& out) { return out.textKey = "#" + vo, out.sample = vo, out.seconds = 1, true; };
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
                if (!c.sample.empty()) cues.push_back(c.sample);  // the rest say that somebody is quiet
        }
    }
    void start(const char* name) { world->activate(world->find(name)->id, world->player()); }
    bool set(const std::string& state) const { return story.gameState(state) != 0; }
    Person& ann() { return *people->find(world->find("ann")->id); }
};

}  // namespace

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
