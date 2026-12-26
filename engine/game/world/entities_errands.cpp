// Script objects of the errands that begin in Wellspring: Dan's crossbow, the machine in the feltrite crater, and
// Doctor Kvasir's house. As in entities_script.cpp, the names of entities are those that the scripts name themselves.
#include "engine/game/world/entities.h"
#include "engine/game/world/script_acts.h"

namespace rage::game {
namespace {

// A list of acts that begins when the entity is set off, once.
class OnceLogic : public SequenceLogic {
public:
    using SequenceLogic::SequenceLogic;
    void activate(World& world, Entity& self, EntityId) override {
        if (done_) return;
        done_ = true;
        play(world, self);
    }
    void state(StateIo& io) override { io.io(done_); }

private:
    bool done_ = false;
};

// feltriteSample: it is down in the machine until that has brought it up. Taking it brings the last of those who guard it.
class SampleLogic : public EntityLogic {
    bool idle() const override { return !up_; }
    void activate(World&, Entity&, EntityId) override { up_ = true; }
    void state(StateIo& io) override { io.io(up_); }
    bool up_ = false;
    void use(World& world, Entity&, EntityId user) override { world.activateByName("msf_triggers_trigger_8", user); }
};

// leverPanel: a lever that is dead until it is switched on (leverToggle).
class LeverLogic : public SequenceLogic {
public:
    LeverLogic()
        : SequenceLogic({{0, Act::Fire, "msf_target_relay_spawn_backup_vehicle"},
                         {0, Act::Sound, ".fm_lever", "maps/bash_tv/slot_lever_pull"},
                         {0, Act::Turn, ".fm_lever", "", 0.5f, 0, 0, -51, 0.5f},
                         {0.5f, Act::Remove, "msf_target_relay_spawn_backup_vehicle"},
                         {0.5f, Act::Sound, "", "object_event/electrical/sparks/s1"},
                         {0.5f, Act::Show, ".e_Light"},
                         {0.5f, Act::Targets, ""}}) {}
    void spawn(World&, Entity& self) override { dead_ = self.fields.boolean("scriptObject.bDisabled"); }
    const char* prompt(World&, const Entity&) override { return dead_ ? nullptr : "Pull the lever"; }
    void use(World& world, Entity& self, EntityId) override {
        if (dead_) return;
        dead_ = true;
        play(world, self);
    }
    void toggle() { dead_ = !dead_; }
    void state(StateIo& io) override { io.io(dead_); }

private:
    bool dead_ = false;
};

class LeverToggleLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        if (Entity* e = world.find(self.fields.text("scriptObject.fm_lever")))
            if (auto* lever = dynamic_cast<LeverLogic*>(e->script.get())) lever->toggle();
    }
};

// feltriteDigger: the tube comes up out of the ground, its two doors turn aside, and the holder inside opens. The
// blasts of steam come one at a time, in an order of their own.
Acts digger() {
    const char* const tube = "msf_func_mover_exterior_tube";
    const char* const low = "msf_func_mover_interior_bottom_tube";
    const char* const high = "msf_func_mover_interior_top_tube";
    constexpr float up = 6, doors = up + 3.5f, holder = doors + 1, second = holder + 3.2f, still = second + 3, end = still + 5;
    return {{0, Act::Fire, "msf_speaker_tube_rotate"},
            {0, Act::Move, tube, "", up, 0, 0, 0, 0.2f, 1, {0, 0, 128}},
            {0, Act::Turn, tube, "", up, 0, 600, 0, 0.2f, 1},
            {2, Act::Fire, "msf_func_emitter_exterior_steam_shot_1"},
            {2, Act::Fire, "msf_speaker_steam_blast_1"},
            {4.2f, Act::Fire, "msf_func_emitter_exterior_steam_shot_3"},
            {4.2f, Act::Fire, "msf_speaker_steam_blast_3"},
            {6.5f, Act::Fire, "msf_func_emitter_exterior_steam_shot_2"},
            {6.5f, Act::Fire, "msf_speaker_steam_blast_2"},
            {doors - 0.5f, Act::Fire, "msf_func_emitter_interior_steam_open_1"},
            {doors, Act::Fire, "msf_speaker_steam_blast_4"},
            {doors, Act::Fire, "msf_speaker_steam_loop"},
            {doors, Act::Sound, low, "maps/bash_tv/a1lift_3s_slats"},
            {doors, Act::Turn, "msf_func_mover_left_door", "", 3, 0, -59, 0, 0, 1},
            {doors, Act::Turn, "msf_func_mover_right_door", "", 3, 0, 59, 0, 0, 1},
            {holder, Act::Move, low, "", 3, 0, 0, 0, 0.05f, 0.05f, {0, 0, -7}},
            {holder, Act::Move, high, "", 3, 0, 0, 0, 0.05f, 0.05f, {0, 0, 7}},
            {holder, Act::Turn, low, "", 3, 0, 720, 0, 0.05f, 0.05f},
            {holder, Act::Turn, high, "", 3, 0, -720, 0, 0.05f, 0.05f},
            {holder, Act::Sound, low, "maps/bash_tv/adoor_open_3s"},
            {holder + 3, Act::Fire, "msf_func_emitter_interior_steam_constant_1"},
            {second, Act::Move, low, "", 3, 0, 0, 0, 0.05f, 0.05f, {0, 0, -7}},
            {second, Act::Move, high, "", 3, 0, 0, 0, 0.05f, 0.05f, {0, 0, 7}},
            {second, Act::Turn, low, "", 3, 0, 180, 0, 0.05f, 0.05f},
            {second, Act::Turn, high, "", 3, 0, -180, 0, 0.05f, 0.05f},
            {second, Act::Sound, low, "maps/bash_tv/adoor_open_3s"},
            {still, Act::Fire, "msf_func_emitter_interior_steam_open_1"},
            {still, Act::Fire, "prop_pickup_jobitems_feltrite_sample_2"},
            {end, Act::Fire, "msf_func_emitter_interior_steam_constant_1"},
            {end, Act::Fire, "msf_speaker_steam_loop"}};
}

// dan_pickup_repeat: he points at the crossbow, and again and again, until it is taken.
class AskForCrossbowLogic : public EntityLogic {
    void called(World& world, Entity& self, EntityId) override { world.afterScript(self, 4, 0, kNoEntity); }
    void timer(World& world, Entity& self, int, EntityId) override {
        if (world.playerQuery().gameStateInt("gamestateint/wasteland1/dan/crossbow") >= 1) return;
        world.activateByName("target_actionscript_repeat_crossbow", world.player());
        world.afterScript(self, 10, 0, kNoEntity);
    }
};

const char* const kSampleJob = "jobs/wasteland1/wellspring/feltritesample";
const char* const kKvasirOpen = "jobs/wasteland1/hidden/kvasir_entrance_open";

// mover_kvasir_intercom: the doctor sends everybody away who has nothing for him. For the sample he lets the bridge
// of balloons down.
class IntercomLogic : public SequenceLogic {
public:
    const char* prompt(World& world, const Entity&) override { return busy_ || world.jobs().state(kKvasirOpen) == JobState::Completed ? nullptr : "Talk"; }
    void use(World& world, Entity& self, EntityId) override {
        if (!prompt(world, self)) return;
        busy_ = true;
        welcome_ = underWay(world, kSampleJob);
        if (welcome_) world.applyJob(kKvasirOpen, JobState::Completed);
        else if (world.jobs().state(kSampleJob) != JobState::Completed) ++calls_;
        acts_ = acts();
        play(world, self);
    }
    void timer(World& world, Entity& self, int n, EntityId activator) override {
        if (size_t(n) + 1 == acts_.size()) busy_ = false;
        else SequenceLogic::timer(world, self, n, activator);
    }
    void state(StateIo& io) override {
        io.io(busy_), io.io(welcome_), io.io(calls_);
        if (io.reading()) acts_ = acts();
    }

private:
    // The last one only says when he can be called again.
    Acts acts() const {
        const auto line = [](const char* n) { return std::string("wasteland1/wellspring/kvasir/meeting/") + n; };
        const char* const squelch = "object_event/radio/squelch_s1";
        if (welcome_)
            return {{0, Act::Sound, "", squelch}, {0.25f, Act::Say, "", line("triggered_03")}, {0.25f, Act::Fire, "target_relay_startbridge"}, {0.25f, Act::Fire, "target_jobs_givenote_kvs_bridge"},
                    {13.25f, Act::Fire, "speaker_bridge_rotors"}, {13.25f, Act::Show, "bridge_collision"}, {27.25f, Act::Say, "", line("triggered_04")},
                    {27.25f, Act::Fire, "target_jobs_givenote_kvasirelevator"}, {38.25f, Act::Sound, ""}};
        if (calls_ == 1) return {{0, Act::Sound, "", squelch}, {0.25f, Act::Say, "", line("triggered_01")}, {7.25f, Act::Sound, ""}};
        if (calls_ == 3) return {{0, Act::Say, "", line("triggered_02")}, {10, Act::Sound, ""}};
        return {{0, Act::Sound, "", squelch}, {1, Act::Sound, ""}};
    }
    bool busy_ = false, welcome_ = false;
    int calls_ = 0;
};

// feltrite_down and the like: a place on the doctor's table. It waits until he asks, then the player puts there what he
// brought, and that sets off `scene`.
class TableLogic : public EntityLogic {
public:
    TableLogic(const char* scene, const char* asked, const char* put) : scene_(scene), asked_(asked), put_(put) {}
    void start(World& world, Entity& self) override { world.setHidden(self.id, true); }
    const char* prompt(World&, const Entity&) override { return open_ ? "Put it down" : nullptr; }
    void activate(World& world, Entity& self, EntityId) override {
        open_ = true;
        world.setHidden(self.id, false);
        world.activateByName(asked_, world.player());
    }
    void use(World& world, Entity& self, EntityId) override {
        if (!open_) return;
        open_ = false;
        world.activateByName(scene_, world.player());
        world.activateByName(put_, world.player());
        world.setHidden(self.id, true);
    }
    void state(StateIo& io) override { io.io(open_); }

private:
    const char *scene_, *asked_, *put_;
    bool open_ = false;
};

// idTownGarageCamera: the screen of a town's garage, from where one drives out. There is no such screen here, so to go in
// is to drive out. Who comes into the town by car starts there too; that must not send him back.
class TownGarageLogic : public EntityLogic {
public:
    void start(World& world, Entity&) override { since_ = world.tick(); }
    void resumed(World& world, Entity&) override { since_ = world.tick(); }
    void activate(World& world, Entity& self, EntityId activator) override {
        const std::string map = self.fields.text("wastelandExitMap");
        if (activator == world.player() && world.tick() > since_ + 5 && !map.empty()) world.emit(Event::Type::LevelTransition, self.id, activator, map, self.fields.text("wastelandExitLocation"));
    }

private:
    uint64_t since_ = 0;
};

// What the host may do for a moment in a scene: "fade out", "fade in".
class SignalLogic : public EntityLogic {
public:
    explicit SignalLogic(const char* what) : what_(what) {}
    void called(World& world, Entity& self, EntityId) override { world.emit(Event::Type::Signal, self.id, world.player(), what_); }

private:
    const char* what_;
};

// finished_feltrite_sample, finished_rcbombbase: the Mayor and the Sheriff each send the player to the other, and who
// of them is second knows of the well.
class BothDoneLogic : public EntityLogic {
public:
    BothDoneLogic(const char* job, const char* well, const char* door, const char* other) : job_(job), well_(well), door_(door), other_(other) {}
    void called(World& world, Entity& self, EntityId) override {
        if (world.jobs().state(job_) != JobState::Completed) return world.activateByName(other_, world.player());
        world.activateByName(well_, world.player());
        if (Entity* e = world.find(door_))
            if (DoorLogic* d = doorOf(e)) d->setLocked(world, *e, true);
        world.afterScript(self, 11, 0, kNoEntity);
    }
    void timer(World& world, Entity&, int, EntityId) override { world.applyJob("jobs/wasteland1/wellspring/talk_to_wellmaster", JobState::Accepted); }

private:
    const char *job_, *well_, *door_, *other_;
};

template <class T, class... Args>
World::Factory make(Args... args) {
    return [=] { return std::make_unique<T>(args...); };
}

}  // namespace

void registerErrandScripts(World& w) {
    w.registerClass("idTownGarageCamera", make<TownGarageLogic>());
    w.registerScript("dan_pickup_repeat", make<AskForCrossbowLogic>());
    w.registerScript("feltriteSample", make<SampleLogic>());
    w.registerScript("leverPanel", make<LeverLogic>());
    w.registerScript("leverToggle", make<LeverToggleLogic>());
    w.registerScript("feltriteDigger", make<OnceLogic>(digger()));
    w.registerScript("ms_trailer_hatch", make<OnceLogic>(Acts{{0, Act::Turn, "", "", 0.5f, 0, 0, -112.93f, 0.2f},
                                                              {0.53f, Act::Turn, "", "", 0.2f, 0, 0, 20, 0.1f, 0.1f},
                                                              {1.1f, Act::Turn, "", "", 0.1f, 0, 0, 6, 0.05f, 0.05f},
                                                              {1.25f, Act::Turn, "", "", 0.15f, 0, 0, 6, 0.15f}}));
    w.registerScript("mover_kvasir_intercom", make<IntercomLogic>());
    w.registerScript("feltrite_down", make<TableLogic>("target_actionscript_introvo", "target_jobs_givenote_give", "target_jobs_givenote_analyze"));
    w.registerScript("feltrite_down_2", make<TableLogic>("kvasir_deadlydelivery_actionscript2", "", ""));
    w.registerScript("fade_out", make<SignalLogic>("fade out"));
    w.registerScript("fade_in", make<SignalLogic>("fade in"));
    const char* const bombs = "jobs/wasteland1/wellspring/destroyrcbombcaches";
    w.registerScript("finished_feltrite_sample", make<BothDoneLogic>(bombs, "mayor_start_hijacked_well", "door_industrial_sherrif_open", "mayor_go_see_sherrif"));
    w.registerScript("finished_rcbombbase", make<BothDoneLogic>(kSampleJob, "sherrif_start_hijacked_well", "door_industrial_2", "sherrif_go_see_mayor"));
}

}  // namespace rage::game
