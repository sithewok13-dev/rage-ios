// Tests of the headless world. All levels and decls here are made up.
#include "engine/game/world/tests/world_rig.h"

using namespace rage;
using namespace rage::game;
using namespace rage::game::test;

TEST(fields_keep_types_and_lists) {
    const Field f = parseFields(
        "\"idDeclThing\" \"*\" thing = \"NULL\"; \"int\" count = 3; flags = { \"bool\" hide = true; }\n"
        "list = { num = 2; item[1] = \"b\"; item[0] = \"a\"; item[2] = \"c\"; } open = { item[0] = x; item[1] = y; item[3] = z; }\n"
        "model = ! { name = \"m\"; } pos = { y = -2.5; }");
    CHECK(f.child("thing")->type == "idDeclThing*");
    CHECK(f.text("thing", "fallback").empty());
    CHECK(f.text("absent", "fallback") == "fallback");
    CHECK(f.number("COUNT") == 3);
    CHECK(f.boolean("flags.hide"));
    CHECK((f.names("list") == std::vector<std::string>{"a", "b"}));
    CHECK((f.names("open") == std::vector<std::string>{"x", "y"}));
    CHECK(f.child("model")->replaces);
    CHECK(f.vector("pos", {7, 8, 9}).x == 7 && f.vector("pos").y == -2.5f);
}

TEST(inherit_merges_blocks_and_cuts_lists) {
    Field base = parseFields("\"int\" a = 1; b = { x = 1; y = 2; } l = { num = 3; item[0] = p; item[1] = q; item[2] = r; } m = { k = 1; }");
    inheritFields(base, parseFields("a = 5; b = { y = 3; z = 4; } l = { num = 2; item[1] = s; } m = ! { j = 2; } n = new;"));
    CHECK(base.number("a") == 5 && base.child("a")->type == "int");
    CHECK(base.number("b.x") == 1 && base.number("b.y") == 3 && base.number("b.z") == 4);
    CHECK((base.names("l") == std::vector<std::string>{"p", "s"}));
    CHECK(!base.find("l.item[2]"));
    CHECK(!base.find("m.k") && base.number("m.j") == 2);
    CHECK(base.text("n") == "new");
}

TEST(decl_library_follows_inherit) {
    Rig r;
    r.files["entitydef/a/base"] = "{ class = \"idA\"; edit = { x = 1; y = 1; } }";
    r.files["entitydef/a/mid"] = "{ inherit = \"A/Base\"; edit = { y = 2; } }";
    r.files["entitydef/loop1"] = "{ inherit = \"loop2\"; edit = { one = 1; } }";
    r.files["entitydef/loop2"] = "{ inherit = \"loop1\"; edit = { two = 2; } }";
    r.files["entitydef/bad"] = "{ edit = { ";
    const Field* d = r.decls.find("entityDef", "a/MID");
    CHECK(d && d->text("class") == "idA" && d->number("edit.x") == 1 && d->number("edit.y") == 2);
    CHECK(d == r.decls.find("entitydef", "a/mid"));
    const Field* l = r.decls.find("entitydef", "loop1");
    CHECK(l && l->number("edit.one") == 1 && l->number("edit.two") == 2);
    CHECK(!r.decls.find("entitydef", "bad"));
    CHECK(!r.decls.find("entitydef", "missing"));
    CHECK(r.decls.problems().size() == 3);
    const Field e = r.decls.withInherited("a/mid", parseFields("x = 9;"));
    CHECK(e.number("x") == 9 && e.number("y") == 2);
}

TEST(relays_count_delay_and_repeat) {
    Rig r;
    CHECK(r.load(entity("three", "idTarget_Count", "count = 3; call = \"three\";") +
                 entity("late", "idTarget_Count", "count = 1; delay = 0.5; call = \"late\";") +
                 entity("again", "idTarget_Count", "count = 2; repeat = true; call = \"again\";") +
                 entity("rare", "idTarget_Count", "count = 1; repeat = true; waitInterval = 1; call = \"rare\";")));
    for (int i = 0; i < 6; ++i) {
        for (const char* n : {"THREE", "late", "again", "rare"}) r.world.activateByName(n, kNoEntity);
        r.world.step();
    }
    r.take();
    CHECK(r.count(Type::ScriptCall, "three") == 1);
    CHECK(r.count(Type::ScriptCall, "late") == 0);
    CHECK(r.count(Type::ScriptCall, "again") == 3);
    CHECK(r.count(Type::ScriptCall, "rare") == 1);
    r.steps(24);  // tick 30: asked on tick 1, due on 31
    r.take();
    CHECK(r.seen.empty());
    r.steps(1);
    r.take();
    CHECK(r.count(Type::ScriptCall, "late") == 1);
    r.steps(60);
    r.world.activateByName("rare", kNoEntity);
    r.world.activateByName("late", kNoEntity);
    r.steps(60);
    r.take();
    CHECK(r.count(Type::ScriptCall, "rare") == 1 && r.count(Type::ScriptCall, "late") == 0);
}

TEST(relay_loop_does_not_hang) {
    Rig r;
    CHECK(r.load(entity("a", "idTarget_Count", "repeat = true;" + targets({"b", "b"})) +
                 entity("b", "idTarget_Count", "repeat = true;" + targets({"a", "a"}))));
    r.world.activateByName("a", kNoEntity);
    r.steps(5);
    CHECK(r.world.tick() == 5);
}

TEST(triggers_touch_arm_and_filter) {
    Rig r;
    CHECK(r.load(entity("once", "idTrigger", at(0, 0, 0) + kBox + "call = \"once\";") +
                 entity("many", "idTrigger", at(1000, 0, 0) + kBox + "triggerOnce = false; wait = 0.1; call = \"many\";") +
                 entity("inert", "idTrigger", at(2000, 0, 0) + kBox + "triggerFirst = true; call = \"inert\";") +
                 entity("forai", "idTrigger", at(3000, 0, 0) + kBox + "playerCanActivate = false; aiCanActivate = true; call = \"ai\";") +
                 entity("named", "idTrigger", at(3000, 0, 0) + kBox + "playerCanActivate = false; entityCanActivate = \"guy\"; call = \"named\";") +
                 entity("covered", "idTrigger", at(4000, 0, 0) + kBox + "flags = { hide = true; } call = \"covered\";") +
                 entity("guy", "idAI2", at(-3000, 0, 0))));
    const EntityId p = r.world.spawnPlayer();
    CHECK(p != kNoEntity && r.world.get(p)->origin.x == 5000);
    r.put(66.5f);  // the player's box is 32 wide, the trigger's 100
    r.steps(2);
    r.take();
    CHECK(r.count(Type::ScriptCall) == 0);
    r.put(65);
    r.steps(10);
    r.put(1000);
    r.steps(13);
    r.put(2000);
    r.steps(2);
    r.put(3000);
    r.steps(2);
    r.put(4000);
    r.steps(2);
    r.take();
    CHECK(r.count(Type::ScriptCall, "once") == 1);
    CHECK(r.count(Type::ScriptCall, "many") == 3);
    CHECK(r.count(Type::ScriptCall, "inert") == 0 && r.count(Type::ScriptCall, "ai") == 0 && r.count(Type::ScriptCall, "covered") == 0);
    r.put(2000);
    r.world.activateByName("inert", p);  // only arms it
    r.world.setHidden(r.world.find("covered")->id, false);
    r.steps(1);
    r.take();
    CHECK(r.count(Type::ScriptCall, "inert") == 0);
    r.world.setTransform(r.world.find("guy")->id, {3000, 0, 0}, Axis());
    r.steps(1);
    r.take();
    CHECK(r.count(Type::ScriptCall, "inert") == 1);
    CHECK(r.count(Type::ScriptCall, "ai") == 1 && r.count(Type::ScriptCall, "named") == 1);
    for (const Event& e : r.seen)
        if (e.type == Type::ScriptCall) CHECK(e.other == (e.text == "inert" ? p : r.world.find("guy")->id));
}

TEST(who_has_no_body_sets_off_what_names_him) {
    Rig r;
    CHECK(r.load(entity("named", "idTrigger", kBox + "playerCanActivate = false; entityCanActivate = \"Guy\"; call = \"named\";") + entity("any", "idTrigger", kBox + "aiCanActivate = true; call = \"any\";") +
                 entity("guy", "idPath_Corner", at(-3000, 0, 0)) + entity("other", "idPath_Corner", at(-3000, 0, 0))));
    const Aabb here{{-20, -20, -20}, {20, 20, 20}};
    r.world.passes(r.world.find("other")->id, here);
    r.world.passes(r.world.find("guy")->id, {{900, 0, 0}, {940, 40, 40}});
    r.steps(1);
    r.take();
    CHECK(r.count(Type::ScriptCall) == 0);
    r.world.passes(r.world.find("guy")->id, here);
    r.world.passes(r.world.find("guy")->id, here);
    r.steps(1);
    r.take();
    CHECK(r.count(Type::ScriptCall, "named") == 1 && r.count(Type::ScriptCall) == 1);
}

TEST(clip_volume_follows_rotation) {
    ClipVolume v;
    v.pieces.push_back({{{0, -1, 0}, {100, 1, 10}}, {}});
    const Aabb box{{-1, -1, -1}, {1, 1, 1}};
    auto touches = [&](const Axis& a, Vec3 p) { return v.touches({10, 0, 0}, a, {box.min + p, box.max + p}); };
    CHECK(touches(Axis(), {60, 0, 5}) && !touches(Axis(), {60, 5, 5}));
    const Axis left = Axis::fromAngles(0, 90, 0);
    CHECK(touches(left, {10, 60, 5}) && !touches(left, {60, 0, 5}));
    // A wedge: the plane x + y <= 100 cuts the box in half.
    ClipVolume w;
    const float s = std::sqrt(0.5f);
    w.pieces.push_back({{{0, 0, 0}, {100, 100, 10}}, {{{s, s, 0}, -100 * s}}});
    CHECK(w.touches({}, Axis(), {{40, 40, 0}, {45, 45, 5}}) && !w.touches({}, Axis(), {{70, 70, 0}, {75, 75, 5}}));
    CHECK(!ClipVolume().touches({}, Axis(), box));
}

TEST(show_hide_remove_teleport) {
    Rig r;
    CHECK(r.load(entity("thing", "idStaticEntity", "flags = { hide = true; }") + entity("show", "idTarget_Show", targets({"thing"})) +
                 entity("hide", "idTarget_Hide", "reuseable = true;" + targets({"THING"})) +
                 entity("remove", "idTarget_Remove", targets({"thing", "nobody"})) +
                 entity("tele", "idTarget_Teleport", "targetActivator = true;" + at(1, 2, 3) + targets({"thing"})) +
                 entity("off", "idTarget_Hide", "flags = { isActivatable = false; }" + targets({"tele"})) +
                 entity("wall", "idDynamicEntity", "hide = true;")));  // the maps write it like this, too
    CHECK(r.world.find("wall")->hidden);
    const EntityId p = r.world.spawnPlayer();
    const EntityId thing = r.world.find("thing")->id;
    auto go = [&](const char* n) {
        r.world.activateByName(n, p);
        r.steps(1);
    };
    CHECK(r.world.danglingTargets().size() == 1);
    CHECK(r.world.get(thing)->hidden);
    go("show");
    CHECK(!r.world.get(thing)->hidden);
    go("hide");
    go("show");  // used up
    CHECK(r.world.get(thing)->hidden);
    go("tele");
    CHECK(r.world.get(thing)->origin.z == 3 && r.world.get(p)->origin.y == 2);
    go("off");
    CHECK(!r.world.find("tele")->hidden);
    go("remove");
    CHECK(!r.world.find("thing") && r.world.get(thing)->removed);
    r.world.damage(thing, 10, p);
    r.take();
    CHECK(r.count(Type::Removed) == 1 && r.count(Type::Teleported) == 3);
}

TEST(layers_bring_entities_in_and_out) {
    Rig r;
    CHECK(r.load(entity("w", "idWorldspawn", "initialLayers = { num = 1; item[0] = \"lay/a\"; }") +
                 entity("in_a", "idTarget_Count", "count = 2; call = \"a\"; delay = 0.2;", "lay/a") + entity("in_b", "idInfo", "", "lay/b") +
                 "entity { layers { \"lay/a\" \"lay/b\" } entityDef both { class = \"idInfo\"; edit = { } } }\n" +
                 entity("swap", "idTarget_LayerChange",
                        "layerChanges = { num = 2; item[0] = { layerDecl = \"lay/a\"; action = \"TARGETLAYERCHANGE_DEACTIVATE\"; }"
                        " item[1] = { layerDecl = \"lay/b\"; action = \"TARGETLAYERCHANGE_ACTIVATE\"; } }")));
    CHECK(r.world.find("in_a") && r.world.find("both") && !r.world.find("in_b"));
    r.world.activateByName("in_a", kNoEntity);
    r.world.activateByName("in_a", kNoEntity);
    r.world.activateByName("swap", kNoEntity);
    r.steps(60);
    r.take();
    CHECK(!r.world.find("in_a") && r.world.find("both") && r.world.find("in_b"));
    CHECK(r.count(Type::ScriptCall) == 0);  // its delay ended with it
    CHECK(r.count(Type::LayerOn, "lay/b") == 1 && r.count(Type::LayerOff, "lay/a") == 1);
    CHECK(r.count(Type::Spawned) == 1 && r.count(Type::Removed) == 1);
    r.world.changeLayers({}, {"LAY/A"});
    CHECK(r.world.find("in_a"));
    CHECK(r.world.nextLayers().size() == 2);

    WorldOptions o;
    o.layers = std::vector<std::string>{"lay/b"};
    CHECK(r.load(entity("w", "idWorldspawn", "initialLayers = { num = 1; item[0] = \"lay/a\"; }") + entity("in_b", "idInfo", "", "lay/b"), o));
    CHECK(r.world.find("in_b") && !r.world.layerOn("lay/a"));
}

TEST(the_newest_note_of_a_new_job_is_its_own) {
    Rig r;
    r.files["job/j/two"] = "{ edit = { jobNoteInfo = { acceptJobNotes = { num = 3; item[0] = \"n/own\"; item[1] = \"n/old\"; item[2] = \"n/none\"; } } } }";
    r.files["jobnotes/n/own"] = "{ edit = { jobDeclReference = \"j/two\"; } }";
    r.files["jobnotes/n/old"] = "{ edit = { jobDeclReference = \"j/one\"; } }";
    r.files["job/j/one"] = "{ edit = { } }";
    CHECK(r.load(""));
    r.jobs.setState("j/one", JobState::Accepted, "game/test");
    const auto changes = r.jobs.setState("j/two", JobState::Accepted, "game/test");
    CHECK((r.jobs.notes() == std::vector<std::string>{"n/old", "n/own", "n/none"}) && changes.size() == 1 && changes[0].notesAdded == r.jobs.notes());
}

TEST(jobs_move_forward_with_notes_layers_and_rewards) {
    Rig r;
    r.files["job/j/one"] =
        "{ edit = { jobNameId = \"#name\"; relevantMaps = { num = 1; item[0] = \"maps/game/test.map\"; }"
        " acceptRewards = { num = 2; item[0] = { reward = \"JOBREWARD_ITEM\"; inventoryDecl = \"cash\"; count = 5; }"
        " item[1] = { reward = \"JOBREWARD_JOBCOMPLETION\"; jobDecl = \"j/before\"; } }"
        " rewards = { num = 1; item[0] = { reward = \"JOBREWARD_JOBACCEPT\"; jobDecl = \"j/next\"; } }"
        " jobLayerInfo = { acceptLayers = { num = 1; item[0] = \"lay/x\"; } readyLayersRemove = { num = 1; item[0] = \"lay/x\"; } }"
        " jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"n/go\"; } relevantMapNotesRemove = { num = 1; item[0] = \"n/go\"; }"
        " relevantMapNotes = { num = 1; item[0] = \"n/fight\"; } readyJobNotes = { num = 1; item[0] = \"n/back\"; }"
        " readyJobNotesRemove = { num = 2; item[0] = \"n/fight\"; item[1] = \"n/leave\"; } } } }";
    r.files["job/j/before"] = "{ edit = { rewards = { num = 1; item[0] = { reward = \"JOBREWARD_JOBCOMPLETION\"; jobDecl = \"j/one\"; } } } }";
    r.files["jobnotes/n/leave"] = "{ edit = { jobDeclReference = \"j/one\"; hudInformation = \"#leave\"; removeNote = \"n/fight\"; } }";

    JobLog& log = r.jobs;
    auto changes = log.setState("J/One", JobState::Accepted, "game/elsewhere");
    CHECK(!changes.empty() && changes[0].job == "j/one" && changes[0].layersOn == std::vector<std::string>{"lay/x"});
    CHECK(changes[0].rewards.size() == 1 && changes[0].rewards[0].decl == "cash" && changes[0].rewards[0].count == 5);
    // j/before completes j/one in turn: the circle ends there.
    CHECK(log.state("j/before") == JobState::Completed && log.state("j/one") == JobState::Completed);

    r.files["job/j/before"] = "{ edit = { } }";
    Rig q;
    q.files = r.files;
    CHECK(q.load(""));
    changes = q.jobs.setState("j/one", JobState::Accepted, "game/test");
    CHECK((q.jobs.notes() == std::vector<std::string>{"n/fight"}));
    CHECK(changes[0].notesAdded == std::vector<std::string>{"n/fight"} && changes[0].notesRemoved.empty());
    CHECK(q.jobs.setState("j/one", JobState::Accepted, "game/test").empty());
    std::string old;
    CHECK(q.jobs.giveNote("N/Leave", &old) && old == "n/fight");
    CHECK(!q.jobs.giveNote("n/leave"));
    CHECK(q.jobs.noteText("n/leave") == "#leave" && q.jobs.jobName("j/one") == "#name");
    changes = q.jobs.setState("j/one", JobState::ReadyToTurnIn, "game/test");
    CHECK((q.jobs.notes() == std::vector<std::string>{"n/back"}));
    CHECK(q.jobs.setState("j/one", JobState::Accepted, "game/test").empty());
    changes = q.jobs.setState("j/one", JobState::Completed, "game/test");
    CHECK(changes.size() == 2 && q.jobs.state("j/next") == JobState::Accepted);
    CHECK(!q.jobs.giveNote("n/leave"));  // over
    CHECK(q.jobs.setState("j/one", JobState::Failed, "game/test").empty());
    q.jobs.setState("j/next", JobState::Failed, "game/test");
    CHECK(!q.jobs.setState("j/next", JobState::Accepted, "game/test").empty());

    // Entering the job's map swaps its notes.
    Rig s;
    s.files = r.files;
    s.jobs.setState("j/one", JobState::Accepted, "game/elsewhere");
    CHECK((s.jobs.notes() == std::vector<std::string>{"n/go"}));
    CHECK(s.load(""));
    CHECK((s.jobs.notes() == std::vector<std::string>{"n/fight"}));

    // Whoever comes back is not told again what is done, however long ago; a save may still have both.
    s.files["jobnotes/n/further"] = "{ edit = { jobDeclReference = \"j/one\"; removeNote = \"n/leave\"; } }";
    CHECK(s.jobs.giveNote("n/leave") && s.jobs.giveNote("n/further"));
    s.jobs.enterMap("game/test");
    CHECK((s.jobs.notes() == std::vector<std::string>{"n/further"}));
    s.jobs.restore(s.jobs.states(), {"n/further", "n/fight"});
    s.jobs.enterMap("game/elsewhere");
    CHECK(s.jobs.notes().size() == 2);
    s.jobs.enterMap("game/test");
    CHECK((s.jobs.notes() == std::vector<std::string>{"n/further"}));
    // Or goes on from a save in there.
    s.jobs.restore(s.jobs.states(), {"n/further", "n/fight"});
    s.jobs.mendNotes("game/elsewhere");
    CHECK(s.jobs.notes().size() == 2);
    s.jobs.mendNotes("game/test");
    CHECK((s.jobs.notes() == std::vector<std::string>{"n/further"}));
    // Unless it is all to be done again.
    s.jobs.enterMap("game/test", true);
    CHECK((s.jobs.notes() == std::vector<std::string>{"n/fight"}));
    // Notes that take each other's place in turn.
    s.files["jobnotes/n/fight"] = "{ edit = { jobDeclReference = \"j/one\"; removeNote = \"n/x\"; } }";
    s.files["jobnotes/n/x"] = "{ edit = { removeNote = \"n/fight\"; } }";
    s.jobs.enterMap("game/test");
    CHECK((s.jobs.notes() == std::vector<std::string>{"n/fight"}));
}

TEST(a_whole_mission) {
    // Kill two of three guards, then leave through a door that opens only then.
    const std::string guard = "health = 30; aiEditable = { groupName = \"yard\"; death = { trigger = \"cleared\"; } }";
    const std::string level =
        entity("begin", "idPlayerStart", at(-500, 0, 0) + targets({"accept"})) +
        entity("accept", "idTarget_Job", "jobDecl = \"m\"; action = \"TARGETJOB_ACCEPTED\";") +
        entity("ready", "idTarget_Job", "jobDecl = \"m\"; action = \"TARGETJOB_READYTOTURNIN\";", "lay/fight") +
        entity("w", "idWorldspawn", "initialLayers = { num = 1; item[0] = \"lay/fight\"; }") +
        entity("reveal", "idTrigger", at(0, 0, 0) + kBox + targets({"show"})) +
        entity("show", "idTarget_Show", targets({"g1", "g2"})) + entity("g1", "idAI2", guard + "flags = { hide = true; }") +
        entity("g2", "idAI2", guard + "flags = { hide = true; }") + entity("g3", "idAI2", guard + "flags = { hide = true; }") +
        entity("cleared", "idTarget_Count", "count = 2;" + targets({"exit", "note"})) +
        entity("note", "idTarget_GiveJobNote", "jobNote = \"leave\";") +
        entity("manager", "idEncounterGroupMgr",
               "groups = { num = 1; item[0] = { groupName = \"yard\"; triggers = { num = 1; item[0] = { value = 1; type = \"GROUP_MEMBERS_DEAD\";"
               " op = \"TRIGGEROP_GREATER_THAN_EQUAL\"; target = \"first_blood\"; } } } }") +
        entity("first_blood", "idTarget_Count", "repeat = true; call = \"blood\";") +
        entity("exit", "idTrigger", at(1000, 0, 0) + kBox + "triggerFirst = true;" + targets({"ready"}));
    for (const bool now : {false, true}) {
        Rig r;
        r.files["job/m"] = "{ edit = { jobLayerInfo = { readyLayersRemove = { num = 1; item[0] = \"lay/fight\"; } } } }";
        WorldOptions o;
        o.jobLayersNow = now;
        CHECK(r.load(level, o));
        CHECK(r.world.spawnPlayer("nowhere") == kNoEntity);
        const EntityId p = r.world.spawnPlayer("begin");
        r.steps(1);
        CHECK(r.jobs.state("m") == JobState::Accepted);
        const EntityId g1 = r.world.find("g1")->id, g2 = r.world.find("g2")->id, g3 = r.world.find("g3")->id;
        r.world.damage(g1, 1000, p);
        CHECK(!r.world.get(g1)->actor->dead);  // hidden
        r.put(1000);
        r.steps(3);
        CHECK(r.jobs.state("m") == JobState::Accepted);
        r.put(0);
        r.steps(2);
        CHECK(!r.world.get(g1)->hidden && r.world.get(g3)->hidden);
        r.world.damage(g1, 29, p);
        CHECK(!r.world.get(g1)->actor->dead);
        r.world.damage(g1, 1, p);
        r.world.damage(g1, 50, p);  // already dead
        r.put(1000);
        r.steps(3);
        CHECK(r.jobs.state("m") == JobState::Accepted && r.jobs.notes().empty());
        r.world.damage(g2, 30, p);
        r.steps(3);
        CHECK(r.jobs.state("m") == JobState::ReadyToTurnIn);
        CHECK(r.jobs.notes() == std::vector<std::string>{"leave"});
        r.take();
        CHECK(r.count(Type::Died) == 2 && r.count(Type::ScriptCall, "blood") == 1);
        CHECK(r.count(Type::LayersPending) == (now ? 0 : 1));
        CHECK((r.world.find("ready") == nullptr) == now && r.world.nextLayers().empty());
    }
}

TEST(bound_entities_follow_movers) {
    Rig r;
    CHECK(r.load(entity("child", "idTrigger", at(10, 0, 0) + kBox + "bindInfo = { bindParent = \"mover\"; }") +
                 entity("mover", "idMover", "bindInfo = { bindParent = \"child\"; } move_time = 1; acceltime = 0.5; deceltime = 0.5;") +
                 entity("stiff", "idInfo", at(0, 10, 0) + "bindInfo = { bindParent = \"mover\"; bindOrientated = false; }")));
    Entity* mover = r.world.find("mover");
    const Entity* child = r.world.find("child");
    const Entity* stiff = r.world.find("stiff");
    CHECK(child->bindParent == mover->id && mover->bindParent == kNoEntity);  // the loop is refused
    MoverLogic* m = moverOf(mover);
    CHECK(m && !moverOf(r.world.find("child")));
    m->moveTo(r.world, *mover, {100, 0, 0});
    r.steps(15);
    CHECK_NEAR(mover->origin.x, 12.5, 0.01);  // speeding up over the first half
    r.steps(15);
    CHECK_NEAR(mover->origin.x, 50, 0.01);
    CHECK_NEAR(child->origin.x, 60, 0.01);
    CHECK_NEAR(child->clipBounds.min.x, 10, 0.01);
    r.steps(30);
    CHECK(mover->origin.x == 100 && !m->moving());
    r.steps(5);
    r.take();
    CHECK(r.count(Type::MoveDone) == 1);
    m->setTimes(0.5f, 0, 0);
    m->rotateBy(r.world, *mover, 0, 90, 0);
    r.steps(30);
    CHECK_NEAR(child->origin.x, 100, 0.01);
    CHECK_NEAR(child->origin.y, 10, 0.01);
    CHECK_NEAR(child->axis.x.y, 1, 0.001);
    CHECK_NEAR(stiff->origin.x, 90, 0.01);
    CHECK_NEAR(stiff->axis.x.x, 1, 0.001);
    r.world.remove(mover->id);
    CHECK(child->bindParent == kNoEntity && !moverOf(mover));
}

TEST(doors_lock_swing_and_close) {
    Rig r;
    CHECK(r.load(entity("door", "idDoor_Parametric", "locked = true; locked_sound = \"rattle\"; close_time = 1; close_range = 0;") +
                 entity("key", "idTarget_UnlockDoor", targets({"door"}))));
    const EntityId p = r.world.spawnPlayer();
    r.put(30, 50);
    Entity* door = r.world.find("door");
    const DoorLogic* d = doorOf(door);
    r.world.use(door->id, p);
    r.steps(1);
    r.take();
    CHECK(d->state() == DoorLogic::State::Closed && r.count(Type::DoorSound, "rattle") == 1);
    r.world.activateByName("key", p);
    r.steps(1);
    CHECK(!d->locked());
    r.world.use(door->id, p);
    r.steps(60);
    CHECK(d->state() == DoorLogic::State::Open);
    CHECK_NEAR(d->angle(), -90, 0.01);  // away from the player, who stands on the +y side
    CHECK_NEAR(door->axis.x.y, -1, 0.001);
    r.steps(120);
    CHECK(d->state() == DoorLogic::State::Closed && d->angle() == 0);
}

TEST(sounds_wait_loop_and_toggle) {
    Rig r;
    const std::string loop = "parms = { soundShaderFlags = \"SSF_OMNIDIRECTIONAL SSF_LOOPING\"; }";
    CHECK(r.load(entity("hum", "idSound", "soundShader = \"hum\";" + loop) + entity("bird", "idSound", "soundShader = \"bird\"; wait = 1; random = 0.5;") +
                 entity("bell", "idSound", "soundShader = \"bell\"; waitForTrigger = true;")));
    r.take();
    CHECK(r.count(Type::SoundStart, "hum") == 1 && r.count(Type::SoundStart) == 1);
    r.steps(600);
    r.take();
    CHECK(r.count(Type::SoundStart, "bird") >= 7 && r.count(Type::SoundStart, "bird") <= 19 && r.count(Type::SoundStart, "bell") == 0);
    for (const char* n : {"hum", "bird", "bell", "bell"}) r.world.activateByName(n, kNoEntity);
    r.steps(300);
    r.take();
    CHECK(r.count(Type::SoundStop) == 2 && r.count(Type::SoundStart) == 2 && r.count(Type::SoundStart, "bell") == 2);
}

TEST(hurt_trigger_and_cinematic) {
    Rig r;
    r.files["damage/acid"] = "{ edit = { minDamage = 40; maxDamage = 40; playerDamageScale = 0.5; } }";
    CHECK(r.load(entity("pool", "idTrigger_Hurt", at(0, 0, 0) + kBox + "damageDecl = \"acid\"; triggerOnce = false; wait = 0.5;") +
                 entity("cam", "idAnimCamera", "animationName = \"intro\"; triggerWhenDone = \"after\";") +
                 entity("after", "idTarget_Count", "call = \"after\";")));
    const EntityId p = r.world.spawnPlayer();
    r.put(1000);
    r.world.activateByName("pool", p);  // by a switch elsewhere
    r.steps(5);
    CHECK(r.world.get(p)->actor->health == 100);
    r.put(0);
    r.steps(31);
    CHECK(r.world.get(p)->actor->health == 60);
    r.world.activateByName("cam", p);
    r.steps(1);
    r.world.finishCinematic(r.world.find("cam")->id);
    r.world.finishCinematic(r.world.find("cam")->id);
    r.steps(1);
    r.take();
    CHECK(r.count(Type::CinematicStarted, "intro") == 1 && r.count(Type::ScriptCall, "after") == 1);
    r.steps(200);
    CHECK(r.world.get(p)->actor->dead);
}

TEST(nobody_gives_jobs_left_over_from_a_demo) {
    Rig r;
    r.files["job/j/demo"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; testOrDemoJob = true; } }";
    r.files["job/j/real"] = "{ edit = { jobType = \"JOBTYPE_REQUIRED\"; } }";
    const PlayerQuery nothing;
    CHECK(!r.jobs.available("j/demo", nothing) && r.jobs.available("j/real", nothing));
    // A save that has one gets rid of it.
    r.jobs.restore({{"j/demo", JobState::Accepted}, {"j/gone", JobState::Accepted}, {"j/real", JobState::Accepted}}, {});
    CHECK(r.jobs.state("j/demo") == JobState::None && r.jobs.state("j/real") == JobState::Accepted && r.jobs.state("j/gone") == JobState::Accepted);
}

TEST(jobs_pass_through_the_states_they_skip) {
    Rig r;
    r.files["job/j/main"] =
        "{ edit = { acceptRewards = { num = 1; item[0] = { reward = \"JOBREWARD_JOBCOMPLETION\"; jobDecl = \"j/base\"; } }"
        " jobLayerInfo = { acceptLayersRemove = { num = 1; item[0] = \"lay/intro\"; } } } }";
    r.files["job/j/base"] =
        "{ edit = { acceptRewards = { num = 1; item[0] = { reward = \"JOBREWARD_ITEM\"; inventoryDecl = \"map\"; } }"
        " jobNoteInfo = { acceptJobNotes = { num = 1; item[0] = \"n/a\"; } completeJobNotesRemove = { num = 1; item[0] = \"n/a\"; } }"
        " jobLayerInfo = { acceptLayers = { num = 3; item[0] = \"lay/intro\"; item[1] = \"lay/base\"; item[2] = \"lay/early\"; }"
        " readyLayersRemove = { num = 1; item[0] = \"lay/early\"; } } } }";
    r.files["job/j/after"] =
        "{ edit = { preconditions = { num = 2; item[0] = { precondition = \"JOBPRECONDITION_JOB\"; jobDecl = \"j/main\"; jobStatus = \"JOBPRECONDITIONSTATUS_ACCEPTED\"; }"
        " item[1] = { precondition = \"JOBPRECONDITION_ITEM\"; inventoryDecl = \"map\"; } }"
        " acceptRewards = { num = 1; item[0] = { reward = \"JOBREWARD_JOBREMOVE\"; jobDecl = \"j/main\"; } } } }";
    PlayerQuery nothing, map;
    map.items = [](const std::string& i) { return int(i == "map"); };
    CHECK(!r.jobs.available("j/after", map) && !r.jobs.available("j/none", map) && r.jobs.available("j/main", nothing));
    r.jobs.close({"j/main"});
    CHECK(!r.jobs.available("J/Main", nothing));
    r.jobs.close({});
    CHECK(r.load(entity("in_early", "idInfo", "", "lay/early")));
    r.world.applyJob("j/main", JobState::Accepted);
    r.take();
    CHECK(r.jobs.state("j/base") == JobState::Completed && r.jobs.notes().empty());
    CHECK(r.count(Type::JobReward, "JOBREWARD_ITEM") == 1 && r.count(Type::NoteGiven) == 0);
    CHECK((r.world.nextLayers() == std::set<std::string>{"lay/base"}));
    CHECK(!r.jobs.available("j/after", nothing) && r.jobs.available("j/after", map) && !r.jobs.available("j/main", map));
    r.world.applyJob("j/after", JobState::Accepted);
    CHECK(r.jobs.state("j/main") == JobState::None);
}

// Some doors to other levels ask about the player first and do not say how often they work. Nobody may be shut out.
TEST(doors_that_ask_first_open_again) {
    Rig r;
    CHECK(r.load(entity("door", "idVolume_ShowGui_Leveltransition", at(0, 0, 0) + kBox + targets({"ask", "once"})) + entity("ask", "idTarget_TestPlayerState", "call = \"asked\"; " + targets({"leave"})) +
                 entity("once", "idTarget_TestPlayerState", "call = \"once\"; " + targets({"thing"})) + entity("thing", "idTarget_Count", "") +
                 entity("leave", "idTarget_LevelTransition", "mapName = \"game/b\"; spawnSpot = \"in\";")));
    r.world.spawnPlayer();
    for (int i = 0; i < 3; ++i) {
        r.world.use(r.world.find("door")->id, r.world.player());
        r.steps(1);
        r.take();
        CHECK(r.count(Type::LevelTransition, "game/b") == 1 && r.count(Type::ScriptCall, "once") == (i == 0));
    }
}

TEST(conditions_on_the_player) {
    Rig r;
    r.files["job/j/a"] = r.files["job/j/b"] = "{ edit = { } }";
    int items = 0, game = 0;
    r.world.setPlayerQuery({[&](const std::string&) { return items; }, [&](const std::string&) { return game; }});
    const std::string is = "requiredJobsList = { num = 1; item[0] = { job = \"j/a\"; ";
    auto test = [&](const char* name, const std::string& f) {
        return entity(name, "idTarget_TestPlayerState", "useOnce = false; call = \"" + std::string(name) + "\"; " + f);
    };
    CHECK(r.load(test("taken", is + "} }") + test("until", is + "maxStatus = \"JOBSTATUS_ACCEPTED\"; } }") +
                 test("free", is + "minStatus = \"JOBSTATUS_NONE\"; maxStatus = \"JOBSTATUS_ACCEPTED\"; } }") +
                 test("not", is + "} } fireOnJobFail = true;") + test("item", "requiredItemList = { num = 1; item[0] = { requiredItem = \"x\"; requiredCount = 2; } }") +
                 test("state", "requiredGameStateIntList = { num = 1; item[0] = { gameStateInt = \"g\"; } } givenGameStateInt = \"g\";") +
                 entity("soon", "idTarget_JobTriggered", "jobDecl = \"j/a\"; jobStatus = \"JOBSTATUS_ACCEPTED\"; " + targets({"hit"})) +
                 entity("load", "idTarget_JobTriggered", "jobDecl = \"j/a\"; jobStatus = \"JOBSTATUS_ACCEPTED\"; triggerTime = \"JOBTRIGGEREDTIME_MAPLOAD\"; " + targets({"hit"})) +
                 entity("hit", "idTarget_Count", "repeat = true; call = \"hit\";") +
                 entity("give", "idTarget_GiveItems", "itemList = { num = 1; item[0] = { item = \"cash\"; count = 7; } }") +
                 entity("set", "idTarget_GameStateIntSet", "gameStateDecl = \"G/One\";") +
                 entity("way", "idVolume_ShowGui_Leveltransition", at(0, 0, 0) + kBox + "availableJobDecl = \"j/a\"; availableJobStatus = \"JOBSTATUS_READYTOTURNIN\"; useSound = \"creak\"; " + targets({"leave"})) +
                 entity("gate", "idVolume_ShowGui_Leveltransition", at(0, 0, 0) + kBox + "availableJobDecl = \"j/a\"; availableJobStatus = \"JOBSTATUS_FAILED\"; " + targets({"leave"})) +
                 entity("leave", "idTarget_LevelTransition", "mapName = \"game/b\"; spawnSpot = \"in\";") +
                 entity("shelf", "idVolume_ItemGroup", at(0, 0, 0) + kBox + targets({"hit"})) + entity("gun", "idProp_Moveable", at(10, 0, 50)) +
                 entity("trap", "idProp_Moveable", at(900, 0, 50) + "triggerTargets = true; " + targets({"hit"})) +
                 entity("far", "idProp_Moveable", at(500, 0, 50)) + entity("bat", "idTrigger_TestPlayerState", at(0, 0, 0) + kBox + "triggerOnce = true; call = \"bat\"; " + is + "} }")));
    r.world.spawnPlayer();
    auto fired = [&](const char* name) {
        r.world.activateByName(name, r.world.player());
        r.steps(1);
        r.take();
        return r.count(Type::ScriptCall, name) == 1;
    };
    CHECK(!transitionAvailable(r.world, *r.world.find("gate")));
    CHECK(!fired("taken") && !fired("until") && fired("free") && fired("not") && !fired("item") && fired("state"));
    CHECK(r.count(Type::GameStateSet, "g") == 1);
    items = 2, game = 1;
    CHECK(fired("item") && !fired("state"));
    r.put(0);
    r.steps(2);
    r.take();
    CHECK(r.count(Type::ScriptCall, "bat") == 0);
    r.world.applyJob("j/a", JobState::Accepted);
    r.steps(2);
    r.take();
    CHECK(r.count(Type::ScriptCall, "bat") == 1 && r.count(Type::ScriptCall, "hit") == 1);
    CHECK(fired("taken") && fired("until") && !fired("not"));
    const EntityId way = r.world.find("way")->id;
    CHECK(!transitionAvailable(r.world, *r.world.get(way)) && transitionAvailable(r.world, *r.world.find("gate")));
    r.world.use(way, r.world.player());
    r.steps(1);
    r.take();
    CHECK(r.count(Type::LevelTransition) == 0);
    r.world.applyJob("j/a", JobState::ReadyToTurnIn);
    CHECK(!fired("until") && transitionAvailable(r.world, *r.world.get(way)));
    r.world.use(way, r.world.player());
    r.steps(1);
    r.take();
    CHECK(r.count(Type::LevelTransition, "game/b") == 1 && r.count(Type::DoorSound, "creak") == 1);
    r.world.activateByName("give", r.world.player());
    r.world.activateByName("set", r.world.player());
    r.world.itemTaken(r.world.find("far")->id);
    r.steps(1);
    r.take();
    CHECK(r.count(Type::ItemGiven, "cash") == 1 && r.count(Type::GameStateSet, "g/one") == 1 && r.count(Type::ScriptCall, "hit") == 0);
    r.world.itemTaken(r.world.find("gun")->id);
    r.steps(1);
    r.take();
    CHECK(r.count(Type::ScriptCall, "hit") == 1 && !r.world.find("gun"));
    r.world.itemTaken(r.world.find("trap")->id);
    r.steps(1);
    r.take();
    CHECK(r.count(Type::ScriptCall, "hit") == 1 && !r.world.find("trap"));

    // One that waits for the level to start.
    Rig q;
    q.files = r.files;
    q.jobs.setState("j/a", JobState::Accepted, "");
    CHECK(q.load(entity("load", "idTarget_JobTriggered", "jobDecl = \"j/a\"; jobStatus = \"JOBSTATUS_ACCEPTED\"; triggerTime = \"JOBTRIGGEREDTIME_MAPLOAD\"; " + targets({"hit"})) +
                 entity("hit", "idTarget_Count", "call = \"hit\";")));
    q.steps(1);
    q.take();
    CHECK(q.count(Type::ScriptCall, "hit") == 1);
}

namespace {
// A level with something of every kind that keeps state.
std::string busyLevel() {
    const std::string guard = "health = 30; aiEditable = { groupName = \"yard\"; death = { trigger = \"count\"; } }";
    return entity("trig", "idTrigger", at(0, 0, 0) + kBox + "triggerOnce = false; wait = 0.2; delay = 0.3; " + targets({"count"})) +
           entity("count", "idTarget_Count", "count = 3; repeat = true; delay = 0.7; call = \"count\"; " + targets({"hide"})) +
           entity("hide", "idTarget_Hide", targets({"box"})) + entity("box", "idInfo", "") +
           entity("bird", "idSound", "soundShader = \"bird\"; wait = 0.5; random = 0.4;") +
           entity("hum", "idSound", "soundShader = \"hum\"; parms = { soundShaderFlags = \"SSF_LOOPING\"; }") +
           entity("horn", "idSound", "soundShader = \"horn\"; waitForTrigger = true; parms = { soundShaderFlags = \"SSF_LOOPING\"; }") +
           entity("pool", "idTrigger_Hurt", at(300, 0, 0) + kBox + "damageDecl = \"acid\"; triggerOnce = false; wait = 0.1;") +
           entity("lift", "idMover", at(0, 500, 0) + "move_time = 2; acceltime = 0.5;") + entity("rail", "idInfo", at(0, 520, 40) + "bindInfo = { bindParent = \"lift\"; }") +
           entity("door", "idDoor_Parametric", at(0, 900, 0) + "close_time = 1;") + entity("cam", "idAnimCamera", "animationName = \"intro\"; triggerWhenDone = \"count\";") +
           entity("ann", "idAI2", at(900, 0, 0) + guard) + entity("bob", "idAI2", at(950, 0, 0) + guard, "lay/bob") + entity("cat", "idInfo", "", "lay/cat") +
           entity("junk", "idInfo", "") + entity("mgr", "idEncounterGroupMgr", "groups = { num = 1; item[0] = { groupName = \"yard\"; triggers = { num = 1; item[0] = {"
           " type = \"GROUP_MEMBERS_DEAD\"; target = \"count\"; value = 1; op = \"TRIGGEROP_GREATER_THAN_EQUAL\"; } } } }");
}
// The same events, without looking at the ticks.
std::string story(const std::vector<Event>& events) {
    std::string s;
    for (const Event& e : events) s += std::string(eventName(e.type)) + " " + std::to_string(e.tick) + " " + std::to_string(e.entity) + " " + std::to_string(e.other) + " " + e.text + "\n";
    return s;
}
void disturb(Rig& r, int n) {
    World& w = r.world;
    if (n == 20) r.put(0);
    if (n == 40) moverOf(w.find("lift"))->moveTo(w, *w.find("lift"), {0, 500, 300}), w.use(w.find("door")->id, w.player());
    if (n == 60) w.damage(w.find("ann")->id, 50, w.player()), w.activateByName("cam", w.player()), w.activateByName("horn", kNoEntity);
    if (n == 80) w.remove(w.find("junk")->id), r.put(300), w.bind(w.find("box")->id, w.find("lift")->id);
    if (n == 100) w.changeLayers({}, {"lay/bob"}), w.setHidden(w.find("bob")->id, true);
    if (n == 130) w.finishCinematic(w.find("cam")->id), r.put(0);
}
}  // namespace

// Dan's table: the rounds beside the gun are not what the goal is about.
TEST(a_group_with_a_gun_in_it_waits_for_the_gun) {
    for (const int kind : {0, 1, 2}) {  // the rounds first; the gun first; he has such a gun
        Rig r;
        r.world.setPlayerQuery({[&](const std::string& item) { return kind == 2 && item == "weapon/pistol" ? 1 : 0; }, [](const std::string&) { return 0; }});
        CHECK(r.load(entity("table", "idVolume_ItemGroup", at(0, 0, 0) + kBox + targets({"hit"})) + entity("hit", "idTarget_Count", "call = \"hit\";") +
                     entity("gun", "idProp_Moveable", at(10, 0, 50) + "inventoryDecl = \"weapon/Pistol\";") + entity("rounds", "idProp_Moveable", at(-10, 0, 50) + "inventoryDecl = \"ammo/pistol\";")));
        r.world.spawnPlayer();
        r.world.itemTaken(r.world.find(kind == 1 ? "gun" : "rounds")->id);
        r.steps(1);
        r.take();
        CHECK(r.count(Type::ScriptCall, "hit") == (kind == 0 ? 0 : 1));
        if (kind == 0) r.world.itemTaken(r.world.find("gun")->id);
        r.steps(1);
        r.take();
        CHECK(r.count(Type::ScriptCall, "hit") == (kind == 0 ? 1 : 0));
    }
}

TEST(the_dead_of_a_group_count_when_their_bodies_are_gone) {
    const std::string guard = "aiEditable = { groupName = \"Yard\"; }";
    const std::string level = entity("ann", "idAI2", guard) + entity("bob", "idAI2", guard) + entity("cat", "idAI2", guard) +
                              entity("all", "idTarget_Count", "count = 1; call = \"all\";") +
                              entity("mgr", "idEncounterGroupMgr", "groups = { num = 1; item[0] = { groupName = \"yard\"; triggers = { num = 1; item[0] = {"
                                     " type = \"GROUP_MEMBERS_DEAD\"; target = \"all\"; value = 2; op = \"TRIGGEROP_GREATER_THAN_EQUAL\"; } } } }");
    Rig a;
    CHECK(a.load(level));
    a.world.spawnPlayer();
    a.world.remove(a.world.find("cat")->id);  // alive: does not count
    a.world.damage(a.world.find("ann")->id, 1000, a.world.player());
    a.world.step();
    a.world.remove(a.world.find("ann")->id);
    a.world.step();
    CHECK(a.world.countGroup("yard").dead == 1 && a.world.countGroup("yard").alive == 1);
    CHECK(a.world.countGroup("other").dead == 0);
    a.take();

    const std::vector<uint8_t> state = a.world.saveState();
    Rig b;
    WorldOptions o;
    o.state = &state;
    o.resume = true;
    CHECK(b.load(level, o) && b.world.stateProblem().empty());
    CHECK(b.world.saveState() == state && b.world.countGroup("yard").dead == 1);
    b.take();
    b.world.damage(b.world.find("bob")->id, 1000, b.world.player());
    b.world.step(), b.world.step();
    b.take();
    CHECK(b.count(Type::ScriptCall, "all") == 1);

    // Version 2 ended where the list of them now follows.
    Rig c;
    CHECK(c.load(level));
    c.world.spawnPlayer();
    c.world.step();
    std::vector<uint8_t> old = c.world.saveState();
    CHECK(old.size() > 6 && old[0] == 3 && old[1] == 0);
    old[0] = 2, old.resize(old.size() - 4);
    Rig d;
    o.state = &old;
    CHECK(d.load(level, o) && d.world.stateProblem().empty() && d.world.countGroup("yard").alive == 3);
}

// What happened after the last step is dealt with in the next one. Whoever loads in between would never get it.
TEST(what_nobody_has_dealt_with_yet_is_saved_too) {
    const std::map<std::string, std::string> decls = {{"job/jobs/pays", "{ edit = { readyRewards = { num = 1; item[0] = { reward = \"JOBREWARD_ITEM\"; inventoryDecl = \"inventory/coin\"; count = 7; } } } }"}};
    const std::string level = entity("spot", "idPlayerStart", at(0, 0, 0)) + entity("ann", "idAI2", at(0, 99, 0));
    Rig a;
    a.files = decls;
    CHECK(a.load(level));
    a.world.spawnPlayer(), a.world.step(), a.world.takeEvents();
    a.world.applyJob("jobs/pays", JobState::Accepted), a.world.step(), a.world.takeEvents();
    CHECK(a.world.saveState()[0] == 3);  // as before, when there is nothing
    a.world.applyJob("jobs/pays", JobState::ReadyToTurnIn);
    a.world.damage(a.world.find("ann")->id, 1000, a.world.player());
    const std::vector<uint8_t> state = a.world.saveState();
    WorldOptions o;
    o.state = &state, o.resume = true;
    Rig b;
    b.files = decls;
    CHECK(b.load(level, o) && b.world.stateProblem().empty() && b.world.saveState() == state);
    b.take();
    CHECK(b.count(Type::JobReward, "JOBREWARD_ITEM") == 1 && b.count(Type::JobChanged, "jobs/pays") == 1 && b.count(Type::Died) == 1 && b.count(Type::Damaged) == 0);
    // Not for whoever comes back to the level: he has it, see Story::settle.
    o.resume = false;
    Rig c;
    c.files = decls;
    CHECK(c.load(level, o) && c.world.stateProblem().empty());
    c.take();
    CHECK(c.count(Type::JobReward) == 0);
    // Cut off or changed anywhere it must not crash.
    o.resume = true;
    for (size_t n = 0; n < state.size(); ++n) {
        std::vector<uint8_t> bad(state.begin(), state.begin() + long(n));
        o.state = &bad;
        Rig d;
        CHECK(d.load(level, o) && !d.world.stateProblem().empty());
        bad = state, bad[n] ^= 0xff;
        Rig e;
        CHECK(e.load(level, o));
    }
}

TEST(a_saved_world_goes_on_as_it_would_have) {
    const std::map<std::string, std::string> decls = {{"entitydef/none", "{ edit = { } }"}, {"damage/acid", "{ edit = { minDamage = 1; maxDamage = 3; } }"}};
    for (int at : {0, 1, 35, 41, 65, 90, 120, 170}) {
        Rig a;
        a.files = decls;
        CHECK(a.load(busyLevel()));
        a.world.spawnPlayer();
        for (int n = 0; n < at; ++n) disturb(a, n), a.world.step();
        a.world.takeEvents();
        const std::vector<uint8_t> state = a.world.saveState();

        Rig b;
        b.files = decls;
        WorldOptions o;
        o.state = &state;
        o.resume = true;
        o.seed = 99;  // the saved one counts
        CHECK(b.load(busyLevel(), o) && b.world.stateProblem().empty());
        CHECK(b.world.saveState() == state);
        b.take();
        // Only what is still running is announced again.
        CHECK(b.count(Type::SoundStart, "hum") == 1 && b.count(Type::SoundStart, "horn") == (at > 60) && b.count(Type::CinematicStarted) == (at > 60 && at <= 130));
        for (int n = at; n < 300; ++n) {
            disturb(a, n), a.world.step();
            disturb(b, n), b.world.step();
        }
        CHECK(story(a.world.takeEvents()) == story(b.world.takeEvents()));
        CHECK(a.world.saveState() == b.world.saveState());
        if (at == 170) CHECK(!b.world.find("junk") && b.world.find("ann")->actor->dead && b.world.get(b.world.find("box")->bindParent)->name == "lift");
    }
}

// Whatever a level asks for in hours, a save of it is one that can be gone on with.
TEST(a_save_has_few_random_numbers_to_run_through) {
    constexpr size_t kAt = 2 + 8 + 4;  // behind the version, the level and the seed
    const std::string level = entity("start", "idPlayerStart", "");
    Rig a;
    CHECK(a.load(level));
    a.world.spawnPlayer();
    for (int n = 0; n < 5000000; ++n) a.world.random(0, 1);
    std::vector<uint8_t> state = a.world.saveState();
    uint64_t draws = 0;
    for (size_t i = 0; i < 8; ++i) draws |= uint64_t(state[kAt + i]) << (8 * i);
    CHECK(draws > 0 && draws < 5000000);
    WorldOptions o;
    o.state = &state, o.resume = true;
    Rig b;
    CHECK(b.load(level, o) && b.world.stateProblem().empty());
    for (int n = 0; n < 20; ++n) CHECK(a.world.random(0, 1) == b.world.random(0, 1));
    // One from before, with ever so many.
    draws = 1ull << 33;
    for (size_t i = 0; i < 8; ++i) state[kAt + i] = uint8_t(draws >> (8 * i));
    Rig c;
    CHECK(c.load(level, o) && c.world.stateProblem().empty());
}

// A class that nothing knew when the game was saved.
TEST(a_save_from_before_a_class_had_a_behaviour_loads) {
    struct Six : EntityLogic {
        uint32_t n = 5;
        bool a = true, b = true;
        void state(StateIo& io) override { io.io(n), io.io(a), io.io(b); }
    };
    const std::string level = entity("thing", "idLater", "") + entity("start", "idPlayerStart", "");
    Rig a;
    CHECK(a.load(level));
    a.world.spawnPlayer();
    a.world.find("thing")->hidden = true;
    a.world.find("thing")->activatable = false;
    const std::vector<uint8_t> state = a.world.saveState();
    for (const bool again : {false, true}) {
        Rig b;
        b.world.registerClass("idLater", [] { return std::make_unique<Six>(); });
        WorldOptions o;
        const std::vector<uint8_t> from = again ? b.load(level, [&] { WorldOptions first; first.state = &state, first.resume = true; return first; }()) ? b.world.saveState() : std::vector<uint8_t>() : state;
        o.state = &from, o.resume = true;
        CHECK(b.load(level, o) && b.world.stateProblem().empty());
        const Entity* thing = b.world.find("thing");
        CHECK(thing->hidden && !thing->activatable && static_cast<Six*>(thing->logic.get())->n == 5);
    }
}

TEST(coming_back_to_a_level) {
    Rig r;
    CHECK(r.load(busyLevel()));
    r.world.spawnPlayer();
    for (int n = 0; n < 200; ++n) disturb(r, n), r.world.step();
    const std::vector<uint8_t> state = r.world.saveState();
    CHECK(state.size() < 4000);
    // Meanwhile Bob has left and there is a cat.
    WorldOptions o;
    o.state = &state;
    o.layers = std::vector<std::string>{"lay/cat"};
    CHECK(r.load(busyLevel(), o) && r.world.stateProblem().empty());
    CHECK(r.world.player() == kNoEntity && !r.world.find("junk") && !r.world.find("bob") && r.world.find("cat"));
    CHECK(r.world.find("ann")->actor->dead && r.world.tick() == 200 && (r.world.nextLayers() == std::set<std::string>{"lay/cat"}));
    CHECK(r.world.spawnPlayer() != kNoEntity);
    r.steps(300);

    // Someone else's state, and one that is cut off or changed, start the level afresh.
    const auto usable = [&](const std::vector<uint8_t>& s, const std::string& level) {
        WorldOptions bad;
        bad.state = &s;
        bad.resume = true;
        CHECK(r.load(level, bad));
        if (r.world.stateProblem().empty()) return true;
        CHECK(r.world.find("junk") && r.world.tick() == 0 && r.world.player() == kNoEntity);
        return false;
    };
    CHECK(usable(state, busyLevel()) && !usable(state, busyLevel() + entity("more", "idInfo", "")));
    for (size_t n = 0; n < state.size(); n += 7) CHECK(!usable({state.begin(), state.begin() + long(n)}, busyLevel()));
    for (size_t n = 0; n < state.size(); n += 3) {
        std::vector<uint8_t> s = state;
        s[n] ^= uint8_t(1 + n * 37);
        usable(s, busyLevel());  // may pass; must not crash
        r.world.spawnPlayer();
        r.steps(3);
    }
}

TEST(damaged_levels_are_refused) {
    const std::string good = "Version 3\n" + entity("a", "idTrigger", at(1, 2, 3) + kBox + targets({"a", "b"}), "lay/x") +
                             entity("b", "idEncounterGroupMgr", "groups = { num = 99999999999; item[0] = { triggers = { num = -4; } } }") +
                             entity("c", "idTarget_Count", "count = nan; delay = 1e300; repeat = maybe;");
    Rig r;
    int loaded = 0;
    for (size_t n = 0; n <= good.size(); ++n) {
        std::string error;
        if (!r.world.load(good.substr(0, n), "m", {}, {}, error)) {
            CHECK(!error.empty() && r.world.entities().empty());
            continue;
        }
        ++loaded;
        r.world.spawnPlayer();
        for (const char* e : {"a", "b", "c"}) r.world.activateByName(e, kNoEntity);
        r.world.step();
    }
    CHECK(loaded >= 1 && loaded < 20);
}

namespace {
// Counts what happens to it, sets off its targets a second after it was activated, and can be used after that.
struct Bomb : EntityLogic {
    int steps = 0, touched = 0, called_ = 0;
    bool ready = false;
    void activate(World& w, Entity& e, EntityId by) override { w.afterScript(e, 1, 7, by); }
    void timer(World& w, Entity& e, int token, EntityId by) override {
        CHECK(token == 7);
        ready = true;
        w.activateTargets(e, by);
    }
    const char* prompt(World&, const Entity&) override { return ready ? "Arm" : nullptr; }
    void use(World& w, Entity& e, EntityId by) override { w.emit(Type::Signal, e.id, by, "armed", "", 3); }
    void called(World&, Entity&, EntityId) override { ++called_; }
    void tick(World&, Entity&) override { ++steps; }
    void state(StateIo& io) override { io.io(steps), io.io(called_), io.io(ready); }
};
Bomb* bomb(Rig& r, const char* name) { return static_cast<Bomb*>(r.world.find(name)->script.get()); }
}  // namespace

TEST(script_objects_and_functions) {
    const std::string level = entity("mover", "idMover", at(0, 0, 0) + "scriptObject = { type = \"Bomb\"; } " + targets({"after"})) + entity("after", "idTarget_Count", "call = \"other\";") +
                              entity("relay", "idTarget_Count", "count = 2; call = \"set_bomb\";") + entity("plain", "idMover", "");
    Rig r;
    r.world.registerScript("bomb", [] { return std::make_unique<Bomb>(); });
    r.world.registerScript("set_bomb", [] { return std::make_unique<Bomb>(); });
    CHECK(r.load(level));
    r.world.spawnPlayer();
    CHECK(bomb(r, "mover") && bomb(r, "relay") && !r.world.find("plain")->script && !r.world.find("after")->script);
    CHECK(moverOf(r.world.find("mover")));  // the class still does its part
    r.world.activateByName("mover", r.world.player());
    r.world.activateByName("relay", r.world.player());
    r.steps(30);
    CHECK(bomb(r, "relay")->called_ == 0);
    r.world.activateByName("relay", r.world.player());
    r.steps(5);
    CHECK(bomb(r, "relay")->called_ == 1 && bomb(r, "mover")->steps == 35 && !r.world.promptOf(*r.world.find("mover")));

    const std::vector<uint8_t> state = r.world.saveState();
    WorldOptions o;
    o.state = &state;
    o.resume = true;
    CHECK(r.load(level, o) && r.world.stateProblem().empty());
    CHECK(bomb(r, "relay")->called_ == 1 && bomb(r, "mover")->steps == 35);
    r.world.takeEvents();
    r.steps(30);
    r.take();
    CHECK(r.count(Type::ScriptCall, "other") == 1 && std::string(r.world.promptOf(*r.world.find("mover"))) == "Arm" && !r.world.promptOf(*r.world.find("plain")));
    r.world.use(r.world.find("mover")->id, r.world.player());
    r.take();
    CHECK(r.count(Type::Signal, "armed") == 1);
}

TEST(entities_by_class_and_doors) {
    Rig r;
    r.files["entitydef/late"] = "{ class = \"idDoor_Parametric\"; edit = { } }";
    CHECK(r.load(entity("b", "idDoor_Parametric", "") + entity("lamp", "idTarget_Count", "") + entity("a", "idDoor_Animated", "") + entity("c", "idDoor_Parametric", "")));
    r.world.spawnPlayer();
    const auto id = [&](const char* name) { return r.world.find(name)->id; };
    CHECK((r.world.ofClass("idDoor_Parametric") == std::vector<EntityId>{id("b"), id("c")}) && r.world.ofClass("idNone").empty());
    CHECK((r.world.doors() == std::vector<EntityId>{id("b"), id("a"), id("c")}));
    // One that comes later, and another level.
    const EntityId late = r.world.spawn("late", {}, Axis());
    CHECK((r.world.doors() == std::vector<EntityId>{id("b"), id("a"), id("c"), late}) && r.world.ofClass("idDoor_Parametric").back() == late);
    CHECK(r.load(entity("lamp", "idTarget_Count", "")) && r.world.doors().empty() && r.world.ofClass("idTarget_Count").size() == 1);
    CHECK(sameName("", "") && sameName("aB", "Ab") && !sameName("ab", "ac") && !sameName("ab", "bb") && NameHash()("Key") == NameHash()("kEY"));
}

TEST(somebody_comes_during_play) {
    const auto rig = [] {
        auto r = std::make_unique<Rig>();
        r->files["entitydef/ai/raider"] = "{ class = \"idAI2\"; edit = { health = 60; aiEditable = { groupName = \"gang\"; } } }";
        // As the maps write what their spawners make: a file for each kind, hidden.
        r->files["maps/game/test/raider_1"] = "{ inherit = \"ai/raider\"; edit = { health = 40; flags = { hide = true; } spawnPosition = { x = 77; } } }";
        return r;
    };
    const std::string level = entity("bell", "idTarget_Count", "call = \"bell\";");
    const std::string file = "generated/maps/game/test/raider_1.decl";
    auto r = rig();
    CHECK(r->load(level));
    CHECK(r->world.spawn("ai/raider", {}, Axis()) == kNoEntity);  // too early
    r->world.spawnPlayer();
    CHECK(r->world.spawn("ai/nobody", {}, Axis()) == kNoEntity);
    r->take();
    const EntityId one = r->world.spawn(file, {100, 20, 3}, Axis::fromAngles(0, 90, 0));
    const EntityId two = r->world.spawn("ai/raider", {200, 0, 0}, Axis(), "raider_1", parseFields("aiEditable = { death = { trigger = \"bell\"; } }"));
    r->take();
    CHECK(one > r->world.player() && two == one + 1 && r->count(Type::Spawned) == 2);
    const Entity *a = r->world.get(one), *b = r->world.get(two);
    CHECK(a->present() && a->name == "raider_1" && a->className == "idAI2" && a->def == file && a->actor && a->fields.number("health") == 40);
    CHECK(length(a->origin - Vec3{100, 20, 3}) < 0.01f && std::fabs(a->axis.x.y - 1) < 0.01f);
    CHECK(b->present() && b->name != "raider_1" && r->world.find(b->name) == b && b->fields.number("health") == 60);
    r->world.setTransform(one, {150, 0, 0}, Axis());
    r->world.damage(two, 1000, r->world.player());
    r->steps(2);
    r->take();
    CHECK(b->actor->dead && r->count(Type::ScriptCall, "bell") == 1);
    r->world.remove(r->world.spawn("ai/raider", {}, Axis(), "gone"));
    const std::vector<uint8_t> state = r->world.saveState();
    const std::string second = b->name;

    for (const bool resume : {true, false}) {
        auto q = rig();
        WorldOptions o;
        o.state = &state;
        o.resume = resume;
        CHECK(q->load(level, o) && q->world.stateProblem().empty());
        if (!resume) CHECK(q->world.player() == kNoEntity && q->world.spawnPlayer() != kNoEntity);
        const Entity *c = q->world.find("raider_1"), *d = q->world.find(second);
        CHECK(c && c->id == one && c->present() && !c->actor->dead && std::fabs(c->origin.x - 150) < 0.01f && c->fields.number("health") == 40);
        CHECK(d && d->id == two && d->actor->dead && !q->world.find("gone"));
        if (resume) CHECK(q->world.saveState() == state);
        CHECK(q->world.spawn("ai/raider", {}, Axis()) == two + 2);
        q->steps(3);
    }
    // Damaged ones may pass; they must not crash.
    for (size_t n = 0; n < state.size(); ++n) {
        std::vector<uint8_t> bad = state;
        bad[n] ^= uint8_t(1 + n * 37);
        WorldOptions o;
        o.state = &bad;
        o.resume = n % 2;
        auto q = rig();
        CHECK(q->load(level, o));
        q->world.spawnPlayer();
        q->steps(2);
    }
}

int main() { return check::runAll(); }

TEST(who_was_let_go_stays_so) {
    const std::string level = entity("cart", "idMover", "") + entity("rider", "idInfo", at(10, 0, 0) + "bindInfo = { bindParent = \"cart\"; }") + entity("late", "idInfo", "flags = { hide = true; }") +
                              entity("spawner", "idTarget_Spawn", targets({"late"}));
    Rig r;
    CHECK(r.load(level));
    CHECK(r.world.find("rider")->bindParent == r.world.find("cart")->id);
    r.world.unbind(r.world.find("rider")->id);
    r.world.activateByName("spawner", r.world.player());
    r.steps(3);
    CHECK(r.world.find("rider")->bindParent == kNoEntity);
    const std::vector<uint8_t> state = r.world.saveState();
    Rig later;
    WorldOptions o;
    o.state = &state, o.resume = true;
    CHECK(later.load(level, o) && later.world.stateProblem().empty());
    later.world.activateByName("spawner", later.world.player());
    later.steps(3);
    CHECK(later.world.find("rider")->bindParent == kNoEntity && later.world.find("rider")->loose);
}

TEST(a_piece_of_terrain_is_where_it_was_modelled) {
    const std::string text = entity("rock", "idStaticEntity", at(900, 800, 700) + "megaModelSpawnPosition = { x = 900; y = 800; z = 700; }") + entity("crate", "idStaticEntity", at(900, 800, 700));
    Rig r;
    CHECK(r.load(text));
    CHECK(length(r.world.find("rock")->origin) == 0 && r.world.find("crate")->origin.x == 900);
}
