#include "engine/game/world/entities.h"
#include "engine/game/world/script_motion.h"

#include <algorithm>
#include <cmath>

namespace rage::game {
namespace {

using Type = Event::Type;

// Activates the targets and calls the script function, as triggers and relays do.
void fire(World& world, const Entity& self, EntityId activator) {
    world.activateTargets(self, activator);
    const std::string call = self.fields.text("call");
    if (call.empty()) return;
    world.emit(Type::ScriptCall, self.id, activator, call);
    if (Entity* e = world.get(self.id); e && e->script) e->script->called(world, *e, activator);
}

// ---- Triggers.

// idTrigger. Fires when an actor touches it or when it is activated.
class TriggerLogic : public EntityLogic {
public:
    void spawn(World& world, Entity& self) override {
        const Field& f = self.fields;
        armed_ = !f.boolean("triggerFirst");
        once_ = f.boolean("triggerOnce", true);
        wait_ = f.number("wait", 0.5);  // guess, but not 0: some triggers ask for that
        delay_ = f.number("delay");
        byPlayer_ = f.boolean("playerCanActivate", true);
        byAi_ = f.boolean("aiCanActivate");
        byAnyVehicle_ = f.boolean("anyVehicleCanActivate");
        byPlayerVehicle_ = byAnyVehicle_ || f.boolean("playerVehicleCanActivate");
        byName_ = f.text("entityCanActivate");
        world.useClip(self);
    }

    // The first activation of a triggerFirst trigger only makes it respond to touch.
    void activate(World& world, Entity& self, EntityId activator) override {
        if (!armed_)
            armed_ = true;
        else
            tryFire(world, self, activator);
    }

    void touch(World& world, Entity& self, EntityId actor) override {
        const Entity& who = *world.get(actor);
        if (armed_ && !spent_ && accepts(world, who)) tryFire(world, self, actor);
    }

    void timer(World& world, Entity& self, int, EntityId activator) override { go(world, self, activator); }
    void state(StateIo& io) override { io.io(armed_), io.io(spent_), io.io(next_); }
    bool idle() const override { return !armed_ || spent_; }
    // Doctor Kvasir has one trigger for each of his visitor's errands, and their scenes are in layers. That it works
    // again only then is a guess.
    void cameBack(World&, Entity&, bool newTargets) override {
        if (newTargets) spent_ = false;
    }

protected:
    // Asked before the trigger counts as used.
    virtual bool allowed(World&, Entity&) { return true; }
    virtual void go(World& world, Entity& self, EntityId activator) { fire(world, self, activator); }

private:
    bool accepts(const World& world, const Entity& who) const {
        if (!byName_.empty() && sameName(who.name, byName_)) return true;
        switch (who.actor->kind) {
            case ActorKind::Player: return byPlayer_ || (byPlayerVehicle_ && world.playerDriving());
            case ActorKind::Ai: return byAi_;
            case ActorKind::PlayerVehicle: return byPlayerVehicle_;
            case ActorKind::OtherVehicle: return byAnyVehicle_;
        }
        return false;
    }

    void tryFire(World& world, Entity& self, EntityId activator) {
        if (spent_ || world.tick() < next_ || !allowed(world, self)) return;
        spent_ = once_;
        next_ = world.tick() + (wait_ > 0 ? ticksFor(wait_) : 1);
        if (delay_ > 0)
            world.after(self, delay_, 0, activator);
        else
            go(world, self, activator);
    }

    bool armed_ = true, once_ = true, spent_ = false;
    bool byPlayer_ = true, byAi_ = false, byAnyVehicle_ = false, byPlayerVehicle_ = false;
    std::string byName_;
    double wait_ = 0, delay_ = 0;
    uint64_t next_ = 0;
};

// idTrigger_Hurt. The damage decl's playerDamageScale applies to the player.
class HurtTriggerLogic : public TriggerLogic {
    void go(World& world, Entity& self, EntityId activator) override {
        const Field* decl = world.decls().find("damage", self.fields.text("damageDecl"));
        if (decl) {
            const float lo = float(decl->number("edit.minDamage")), hi = float(decl->number("edit.maxDamage", lo));
            const float scale = activator == world.player() ? float(decl->number("edit.playerDamageScale", 1)) : 1;
            world.damage(activator, world.random(lo, std::max(lo, hi)) * scale, self.id);
            // What is struck by it flies; see play/contest_part.cpp.
            if (activator == world.player() && decl->number("edit.knockBack") > 0) world.emit(Event::Type::Signal, self.id, activator, "knock", lowerName(decl->text("edit.damageSound")));
        }
        fire(world, self, activator);
    }
};

// ---- Conditions on the player.

const std::pair<const char*, JobState> kJobStatus[] = {{"JOBSTATUS_NONE", JobState::None},
                                                       {"JOBSTATUS_ACCEPTED", JobState::Accepted},
                                                       {"JOBSTATUS_READYTOTURNIN", JobState::ReadyToTurnIn},
                                                       {"JOBSTATUS_COMPLETED", JobState::Completed},
                                                       {"JOBSTATUS_FAILED", JobState::Failed}};

JobState jobStatus(const Field& f, std::string_view key, JobState fallback) {
    const std::string s = f.text(key);
    for (const auto& [name, state] : kJobStatus)
        if (s == name) return state;
    return fallback;
}

// The required...List fields of the TestPlayerState classes. A job passes when it is accepted at least,
// unless a minimum or maximum says otherwise: the maps write out NONE where it may be untouched. A game
// state passes at 0 (both follow from which values are left out).
bool playerPasses(World& world, const Field& f) {
    for (const Field* j : f.list("requiredJobsList")) {
        const JobState s = world.jobs().state(j->text("job"));
        const JobState lo = jobStatus(*j, "minStatus", JobState::Accepted), hi = jobStatus(*j, "maxStatus", JobState::Completed);
        const bool in = s == JobState::Failed ? lo == JobState::Failed || hi == JobState::Failed : s >= lo && s <= hi;
        if (in == f.boolean("fireOnJobFail")) return false;
    }
    for (const Field* g : f.list("requiredGameStateIntList")) {
        const int have = world.playerQuery().gameStateInt(g->text("gameStateInt")), want = int(g->number("comparisonValue"));
        if (!(g->text("comparison") == "GAMESTATEINT_GREATER_THAN" ? have > want : have == want)) return false;
    }
    const auto items = f.list("requiredItemList");
    if (!items.empty()) {
        const bool any = f.boolean("anyItemActivates");
        const auto has = [&](const Field* i) { return world.playerQuery().itemCount(i->text("requiredItem")) >= int(i->number("requiredCount", 1)); };
        const bool in = any ? std::any_of(items.begin(), items.end(), has) : std::all_of(items.begin(), items.end(), has);
        if (in == f.boolean("fireOnInventoryFail")) return false;
    }
    return true;
}

// Guess: the state it "gives" is set to 1, so that the usual test for 0 fails from then on.
void giveGameState(World& world, const Entity& self) {
    if (const std::string g = lowerName(self.fields.text("givenGameStateInt")); !g.empty())
        world.emit(Type::GameStateSet, self.id, kNoEntity, g, {}, 1);
}

// idTrigger_Facing: also waits until the player looks at a certain place. The level knows which way he is turned but not
// how high he looks; how near the middle of the view it has to be is a guess.
class FacingTriggerLogic : public TriggerLogic {
    bool allowed(World& world, Entity& self) override {
        const Entity *place = world.find(self.fields.text("facingTarget")), *who = world.get(world.player());
        if (!place || !who) return who != nullptr;
        const Vec3 to = place->origin - who->origin;
        const float far = std::sqrt(to.x * to.x + to.y * to.y), radius = float(place->fields.number("radius.value", 32));
        if (far <= std::max(radius, 24.0f)) return true;
        const float off = std::acos(clampf((to.x * who->axis.x.x + to.y * who->axis.x.y) / far, -1, 1));
        return off <= std::max(std::atan2(radius, far), 25 * kPi / 180);
    }
};

// idTrigger_TestPlayerState
class TestPlayerTriggerLogic : public TriggerLogic {
    bool allowed(World& world, Entity& self) override { return playerPasses(world, self.fields); }
    void go(World& world, Entity& self, EntityId activator) override {
        giveGameState(world, self);
        fire(world, self, activator);
    }
};

// idTarget_TestPlayerState
class TestPlayerLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        // Doors to other levels have one in front of them that does not say useOnce = false. A door that works once
        // would shut the player out for good.
        const bool door = std::any_of(self.targets.begin(), self.targets.end(), [&](const std::string& t) {
            const Entity* e = world.find(t);
            return e && e->className == "idTarget_LevelTransition";
        });
        if ((used_ && !door) || !playerPasses(world, self.fields)) return;
        used_ = self.fields.boolean("useOnce", true);
        giveGameState(world, self);
        fire(world, self, activator);
    }
    void state(StateIo& io) override { io.io(used_); }
    // Once in a visit: the gate of Wellspring asks such a one each time that somebody goes in on foot.
    void cameBack(World&, Entity&, bool) override { used_ = false; }
    bool used_ = false;
};

// idTarget_JobTriggered fires by itself when a job reaches a state, when the level starts with the job in
// that state, or on both occasions.
class JobTriggeredLogic : public EntityLogic {
    void start(World& world, Entity& self) override {
        const std::string when = self.fields.text("triggerTime");
        if (when != "JOBTRIGGEREDTIME_BOTH" && when != "JOBTRIGGEREDTIME_MAPLOAD") return;
        if (matches(self, world.jobs().state(self.fields.text("jobDecl")))) go(world, self);
    }
    void jobChanged(World& world, Entity& self, const std::string& job, JobState state) override {
        // Guess: without a time it means at once.
        if (self.fields.text("triggerTime") == "JOBTRIGGEREDTIME_MAPLOAD" || !sameName(self.fields.text("jobDecl"), job)) return;
        if (matches(self, state)) go(world, self);
    }
    static bool matches(const Entity& self, JobState s) {
        const JobState want = jobStatus(self.fields, "jobStatus", JobState::Completed);
        const bool more = self.fields.text("triggerType") == "JOBTRIGGEREDTYPE_GREATER_OR_EQUAL" && s != JobState::Failed;
        return s == want || (more && s > want);
    }
    static void go(World& world, Entity& self) { world.activateTargets(self, world.player()); }
};

// idVolume_ShowGui_Leveltransition: the player uses it to go to another level through its targets.
class TransitionVolumeLogic : public EntityLogic {
    void spawn(World& world, Entity& self) override { world.useClip(self); }
    void use(World& world, Entity& self, EntityId user) override {
        if (!transitionAvailable(world, self)) return;
        if (const std::string s = self.fields.text("useSound"); !s.empty()) world.emit(Type::DoorSound, self.id, user, s);
        world.activateTargets(self, user);
    }
};

// idVolume_ItemGroup fires its targets when the player takes something that lies in it; see World::itemTaken.
class ItemGroupLogic : public EntityLogic {
    void spawn(World& world, Entity& self) override { world.useClip(self); }
    void activate(World& world, Entity& self, EntityId activator) override { world.activateTargets(self, activator); }
};

class GiveItemsLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        for (const Field* i : self.fields.list("itemList"))
            world.emit(Type::ItemGiven, self.id, activator, i->text("item"), {}, clampf(float(i->number("count", 1)), 0, 1e6f));
    }
};

// idTarget_GameStateIntSet. No level writes a value, so it must be the one that ends a test for 0.
class GameStateSetLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        world.emit(Type::GameStateSet, self.id, kNoEntity, lowerName(self.fields.text("gameStateDecl")), {}, float(self.fields.number("value", 1)));
    }
};

class RemoveNoteLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        const std::string note = lowerName(self.fields.text("jobNote"));
        if (world.jobs().removeNote(note)) world.emit(Type::NoteRemoved, self.id, kNoEntity, note);
    }
};

// ---- Targets.

// idTarget_Count, better known as a relay: every `count` activations it fires, once or, with `repeat`,
// again and again.
class CountLogic : public EntityLogic {
    void spawn(World&, Entity& self) override {
        const Field& f = self.fields;
        count_ = int(clampf(float(f.number("count", 1)), 1, 1e6f));
        repeat_ = f.boolean("repeat");
        delay_ = f.number("delay");
        interval_ = f.number("waitInterval");
    }
    void activate(World& world, Entity& self, EntityId activator) override {
        if (done_ || world.tick() < next_ || ++seen_ < count_) return;
        seen_ = 0;
        done_ = !repeat_;
        if (interval_ > 0) next_ = world.tick() + ticksFor(interval_);  // guess: ignored until then
        if (delay_ > 0)
            world.after(self, delay_, 0, activator);
        else
            fire(world, self, activator);
    }
    void timer(World& world, Entity& self, int, EntityId activator) override { fire(world, self, activator); }
    void state(StateIo& io) override { io.io(seen_), io.io(done_), io.io(next_); }

    int count_ = 1, seen_ = 0;
    bool repeat_ = false, done_ = false;
    double delay_ = 0, interval_ = 0;
    uint64_t next_ = 0;
};

// idTarget_Show, idTarget_Hide. Works once unless `reuseable`.
class ShowHideLogic : public EntityLogic {
public:
    explicit ShowHideLogic(bool hide) : hide_(hide) {}

private:
    void activate(World& world, Entity& self, EntityId) override {
        if (used_) return;
        used_ = !self.fields.boolean("reuseable");
        for (const std::string& t : self.targets)
            if (const Entity* e = world.find(t)) world.setHidden(e->id, hide_);
    }
    void state(StateIo& io) override { io.io(used_); }
    bool hide_, used_ = false;
};

class RemoveLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        for (const std::string& t : self.targets)
            if (const Entity* e = world.find(t)) world.remove(e->id);
    }
};

class JobLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        static const std::pair<const char*, JobState> actions[] = {
            {"TARGETJOB_ACCEPTED", JobState::Accepted},
            {"TARGETJOB_READYTOTURNIN", JobState::ReadyToTurnIn},
            {"TARGETJOB_COMPLETED", JobState::Completed},
            {"TARGETJOB_FAILED", JobState::Failed}};
        const std::string action = self.fields.text("action", "TARGETJOB_COMPLETED");
        // Some are only about a job that the player has.
        const JobState now = world.jobs().state(self.fields.text("jobDecl"));
        if (!self.fields.boolean("giveJob", true) && (now == JobState::None || now == JobState::Failed)) return;
        for (const auto& [name, state] : actions)
            if (action == name) world.applyJob(self.fields.text("jobDecl"), state);
    }
};

class GiveNoteLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        const std::string note = lowerName(self.fields.text("jobNote"));
        std::string old;
        if (!world.jobs().giveNote(note, &old)) return;
        if (!old.empty()) world.emit(Type::NoteRemoved, self.id, kNoEntity, old);
        world.emit(Type::NoteGiven, self.id, kNoEntity, note);
    }
};

// idTarget_Teleport moves its targets, or whoever set it off, to itself.
class TeleportLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        std::vector<EntityId> who;
        if (self.fields.boolean("targetActivator")) who.push_back(activator);
        for (const std::string& t : self.targets)
            if (const Entity* e = world.find(t)) who.push_back(e->id);
        for (EntityId id : who) {
            const Entity* e = world.get(id);
            if (!e || !e->active) continue;
            world.setTransform(id, self.origin, self.axis);
            world.emit(Type::Teleported, id, self.id);
        }
    }
};

class LevelTransitionLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        std::string map = self.fields.text("mapName");
        if (map.size() > 4 && sameName(map.substr(map.size() - 4), ".map")) map.resize(map.size() - 4);  // some have it
        world.emit(Type::LevelTransition, self.id, activator, map, self.fields.text("spawnSpot"));
    }
};

class LayerChangeLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        std::vector<std::string> off, on;
        for (const Field* c : self.fields.list("layerChanges"))
            (c->text("action") == "TARGETLAYERCHANGE_DEACTIVATE" ? off : on).push_back(c->text("layerDecl"));
        world.changeLayers(off, on);
    }
};

class LockDoorLogic : public EntityLogic {
public:
    explicit LockDoorLogic(bool lock) : lock_(lock) {}

private:
    void activate(World& world, Entity& self, EntityId) override {
        for (const std::string& t : self.targets) {
            Entity* e = world.find(t);
            if (DoorLogic* d = doorOf(e)) d->setLocked(world, *e, lock_);
            else if (e && e->logic) e->logic->lock(world, *e, lock_);
        }
    }
    bool lock_;
};

// ---- Sound.

// idSound. A looping sound just runs. Others play once, or with `wait` again every wait +- random
// seconds, starting after the first wait so that a level does not open with all of them at once (guess).
// Activating it switches it on or off.
class SoundLogic : public EntityLogic {
    void start(World& world, Entity& self) override {
        if (self.fields.boolean("waitForTrigger")) return;
        if (repeats(self)) {
            on_ = true;
            again(world, self);
        } else {
            play(world, self);
        }
    }
    void activate(World& world, Entity& self, EntityId) override {
        if (!on_) return play(world, self);
        on_ = false;
        ++round_;
        world.emit(Type::SoundStop, self.id);
    }
    void timer(World& world, Entity& self, int round, EntityId) override {
        if (on_ && round == round_) play(world, self);
    }
    void play(World& world, Entity& self) {
        const std::string shader = self.fields.text("soundShader");
        if (shader.empty()) {
            // A voice from somewhere, which is for those who know lines and subtitles.
            if (const std::string line = self.fields.text("voiceOver"); !line.empty()) world.emit(Type::Signal, self.id, kNoEntity, "voice", line);
            return;
        }
        const bool looping = loops(self), repeating = repeats(self);
        world.emit(Type::SoundStart, self.id, kNoEntity, shader, {}, looping ? 1.f : 0.f);
        on_ = looping || repeating;
        if (repeating) again(world, self);
    }
    void again(World& world, Entity& self) {
        const float wait = float(self.fields.number("wait")), spread = float(self.fields.number("random"));
        world.after(self, std::max(0.1f, wait + world.random(-spread, spread)), ++round_, kNoEntity);
    }
    void state(StateIo& io) override { io.io(on_), io.io(round_); }
    void resumed(World& world, Entity& self) override {
        if (on_ && loops(self)) world.emit(Type::SoundStart, self.id, kNoEntity, self.fields.text("soundShader"), {}, 1);
    }
    static bool loops(const Entity& self) {
        return self.fields.text("parms.soundShaderFlags").find("SSF_LOOPING") != std::string::npos;
    }
    static bool repeats(const Entity& self) { return !loops(self) && self.fields.number("wait") > 0; }

    bool on_ = false;
    int round_ = 0;  // tells the current repeat timer from cancelled ones
};

// ---- Bandits, as far as missions care.

class AiLogic : public EntityLogic {
    void spawn(World&, Entity& self) override {
        const Field& f = self.fields;
        Actor& a = self.actor.emplace();
        a.kind = ActorKind::Ai;
        a.maxHealth = float(f.number("maxHealth", 100));
        a.health = float(f.number("health", a.maxHealth));
        a.group = f.text("aiEditable.groupName");
        const Vec3 size = f.vector("clipModelInfo.size", {48, 48, 96});
        a.box = {{-size.x / 2, -size.y / 2, 0}, {size.x / 2, size.y / 2, size.z}};
    }
    void killed(World& world, Entity& self, EntityId attacker) override {
        world.activateByName(self.fields.text("aiEditable.death.trigger"), attacker);
    }
};

// idEncounterGroupMgr: fires targets when an encounter group reaches a condition. Combat stages only
// matter here for the triggers they carry.
class GroupManagerLogic : public EntityLogic {
public:
    void setStage(std::string_view group, std::string_view stage) {
        for (Group& g : groups_) {
            if (!sameName(g.name, group)) continue;
            for (size_t i = 0; i < g.stages.size(); ++i)
                if (sameName(g.stages[i].name, stage)) g.stage = i;
        }
        seen_ = ~0u;
    }

private:
    struct Condition {
        std::string type, op, target;
        int value = 0;
        bool once = true, met = false;
    };
    struct Stage {
        std::string name;
        std::vector<Condition> conditions;
    };
    struct Group {
        std::string name;
        std::vector<Condition> conditions;
        std::vector<Stage> stages;
        size_t stage = 0;
    };

    static std::vector<Condition> read(const Field& f, std::string_view path) {
        std::vector<Condition> out;
        for (const Field* c : f.list(path))
            out.push_back({c->text("type"), c->text("op", "TRIGGEROP_EQUAL"), c->text("target"), int(c->number("value")),
                           c->boolean("triggerOnce", true), false});
        return out;
    }
    void spawn(World& world, Entity& self) override {
        for (const Field* g : self.fields.list("groups")) {
            Group& out = groups_.emplace_back();
            out.name = g->text("groupName");
            out.conditions = read(*g, "triggers");
            for (const Field* s : g->list("combatStages"))
                out.stages.push_back({s->text("name"), read(*s, "stageTriggers")});
        }
        world.think(self, true);
    }
    void tick(World& world, Entity&) override {
        if (seen_ == world.groupVersion()) return;
        seen_ = world.groupVersion();
        for (Group& g : groups_) {
            const World::GroupCount n = world.countGroup(g.name);
            check(world, g.conditions, n);
            if (g.stage < g.stages.size()) check(world, g.stages[g.stage].conditions, n);
        }
    }
    void state(StateIo& io) override {
        for (Group& g : groups_) {
            uint32_t stage = uint32_t(g.stage);
            io.io(stage);
            if (stage > g.stages.size()) return io.fail();
            g.stage = stage;
            for (Condition& c : g.conditions) io.io(c.met);
            for (Stage& s : g.stages)
                for (Condition& c : s.conditions) io.io(c.met);
        }
    }
    static void check(World& world, std::vector<Condition>& conditions, const World::GroupCount& n) {
        for (Condition& c : conditions) {
            // The types about enemies are taken to mean the same as being in combat.
            const int have = c.type == "GROUP_MEMBERS_DEAD" ? n.dead : c.type == "GROUP_MEMBERS_ALIVE" ? n.alive : n.inCombat;
            const bool met = c.op == "TRIGGEROP_GREATER_THAN_EQUAL" ? have >= c.value
                             : c.op == "TRIGGEROP_GREATER_THAN"     ? have > c.value
                             : c.op == "TRIGGEROP_LESS_THAN_EQUAL"  ? have <= c.value
                             : c.op == "TRIGGEROP_LESS_THAN"        ? have < c.value
                                                                    : have == c.value;
            if (met && !c.met) world.activateByName(c.target, world.player());
            c.met = met || (c.met && c.once);
        }
    }

    std::vector<Group> groups_;
    uint32_t seen_ = ~0u;
};

// idTarget_SetGroupCombatStage
class SetCombatStageLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        const std::string group = self.fields.text("groupName"), stage = self.fields.text("combatStage");
        for (const Entity& e : world.entities())
            if (auto* m = e.active ? dynamic_cast<GroupManagerLogic*>(e.logic.get()) : nullptr) m->setStage(group, stage);
        world.emit(Type::Signal, self.id, kNoEntity, "combat stage", stage);
    }
};

// ---- Props that need the host.

// idAnimCamera: the host plays the cinematic and reports its end.
class CameraLogic : public EntityLogic {
    void spawn(World&, Entity& self) override { pauses_ = self.fields.boolean("shouldPauseOnStart"); }
    void activate(World& world, Entity& self, EntityId activator) override {
        if (playing_) {  // one that stood still at its first picture goes on
            if (held_) held_ = false, world.emit(Type::Signal, self.id, activator, "film on");
            return;
        }
        playing_ = true, held_ = pauses_;
        activator_ = activator;
        world.emit(Type::CinematicStarted, self.id, activator, self.fields.text("animationName"));
    }
    void cinematicDone(World& world, Entity& self) override {
        if (!playing_) return;
        playing_ = held_ = false;
        world.activateByName(self.fields.text("triggerWhenDone"), activator_);
        world.activateTargets(self, activator_);
    }
    void state(StateIo& io) override {
        io.io(playing_), io.io(activator_);
        if (pauses_) io.io(held_);
    }
    void resumed(World& world, Entity& self) override {  // from its beginning
        if (playing_) world.emit(Type::CinematicStarted, self.id, activator_, self.fields.text("animationName"));
    }
    bool playing_ = false, pauses_ = false, held_ = false;
    EntityId activator_ = kNoEntity;
};

class ZiplineLogic : public EntityLogic {
    void use(World& world, Entity& self, EntityId user) override {
        world.emit(Type::ZiplineUsed, self.id, user);
        if (self.fields.boolean("triggerTargets")) world.activateTargets(self, user);
    }
};

// Classes that take part only by being pointed at. Listing them keeps them out of Unhandled events.
class InertLogic : public EntityLogic {};

template <class T, class... Args>
World::Factory make(Args... args) {
    return [=] { return std::make_unique<T>(args...); };
}

}  // namespace

bool transitionAvailable(World& world, const Entity& e) {
    if (e.className != "idVolume_ShowGui_Leveltransition" || !e.present()) return false;
    const Field& f = e.fields;
    // Guess: a job named without a status has to be accepted at least.
    if (const std::string job = f.text("availableJobDecl"); !job.empty()) {
        const JobState have = world.jobs().state(job), need = jobStatus(f, "availableJobStatus", JobState::Accepted);
        if (need == JobState::Failed ? have != need : have == JobState::Failed || have < need) return false;
    }
    if (const std::string job = f.text("unAvailableJobDecl"); !job.empty()) {
        const JobState have = world.jobs().state(job);
        if (have != JobState::Failed && have >= jobStatus(f, "unAvailableJobStatus", JobState::Completed)) return false;
    }
    return true;
}

// ---- Mover.

void MoverLogic::state(StateIo& io) {
    io.io(time_), io.io(accelerate_), io.io(decelerate_), io.io(speed_), io.io(from_), io.io(to_);
    io.io(turnFrom_.x), io.io(turnFrom_.y), io.io(turnFrom_.z), io.io(turn_);
    io.io(moveStart_), io.io(moveTicks_), io.io(turnStart_), io.io(turnTicks_);
}

void MoverLogic::spawn(World&, Entity& self) {
    const Field& f = self.fields;
    setTimes(float(f.number("move_time", 1)), float(f.number("acceltime")), float(f.number("deceltime")));
    if (!f.child("move_time")) speed_ = float(f.number("move_speed"));
}

void MoverLogic::setTimes(float move, float accelerate, float decelerate) {
    time_ = std::max(move, 0.f);
    accelerate_ = std::max(accelerate, 0.f);
    decelerate_ = std::max(decelerate, 0.f);
    speed_ = 0;
}

// Part of the way covered: speeds up evenly, holds, slows down evenly.
float MoverLogic::fraction(uint64_t ticks, uint64_t total) const {
    if (ticks >= total) return 1;
    const float t = float(ticks) / float(total), seconds = std::max(float(total) / kTicksPerSecond, 1e-6f);
    float a = accelerate_ / seconds, d = decelerate_ / seconds;
    if (a + d > 1) {
        const float sum = a + d;
        a /= sum;
        d /= sum;
    }
    const float top = 1 / (1 - a / 2 - d / 2);
    if (t < a) return top * t * t / (2 * a);
    if (t > 1 - d) return 1 - top * (1 - t) * (1 - t) / (2 * d);
    return top * (t - a / 2);
}

void MoverLogic::place(World& world, Entity& self, Vec3 origin, const Axis& axis) {
    if (const Entity* p = world.get(self.bindParent))
        world.setTransform(self.id, p->origin + p->axis.toWorld(origin), self.bindTurns ? p->axis * axis : axis);
    else
        world.setTransform(self.id, origin, axis);
}

void MoverLogic::moveTo(World& world, Entity& self, Vec3 position) {
    if (!isFinite(position)) return;
    const Entity* p = world.get(self.bindParent);
    from_ = p ? self.bindOrigin : self.origin;
    to_ = p ? p->axis.toLocal(position - p->origin) : position;
    moveStart_ = world.tick();
    moveTicks_ = ticksFor(speed_ > 0 ? length(to_ - from_) / speed_ : time_);
    world.think(self, true);
    world.emit(Type::MoveStarted, self.id);
}

void MoverLogic::rotateBy(World& world, Entity& self, float pitch, float yaw, float roll) {
    turnFrom_ = world.get(self.bindParent) && self.bindTurns ? self.bindAxis : self.axis;
    turn_ = {pitch, yaw, roll};
    turnStart_ = world.tick();
    turnTicks_ = ticksFor(time_);
    world.think(self, true);
    world.emit(Type::MoveStarted, self.id);
}

void MoverLogic::stop(World& world, Entity& self) {
    moveTicks_ = turnTicks_ = 0;
    world.think(self, false);
}

void MoverLogic::tick(World& world, Entity& self) {
    const bool bound = world.get(self.bindParent) != nullptr;
    Vec3 origin = bound ? self.bindOrigin : self.origin;
    Axis axis = bound && self.bindTurns ? self.bindAxis : self.axis;
    if (moveTicks_) {
        const uint64_t t = world.tick() - moveStart_;
        origin = lerp(from_, to_, fraction(t, moveTicks_));
        if (t >= moveTicks_) origin = to_, moveTicks_ = 0;
    }
    if (turnTicks_) {
        const uint64_t t = world.tick() - turnStart_;
        const Vec3 a = turn_ * fraction(t, turnTicks_);
        // Added to the angles that it has: a roll is one about its own axis. About the vertical that is a plain turn.
        const Vec3 to = anglesOf(turnFrom_) + a;
        axis = a.x == 0 && a.z == 0 ? Axis::fromAngles(0, a.y, 0) * turnFrom_ : Axis::fromAngles(to.x, to.y, to.z);
        if (t >= turnTicks_) turnTicks_ = 0;
    }
    place(world, self, origin, axis);
    if (moving()) return;
    world.think(self, false);
    world.emit(Type::MoveDone, self.id);
}

// ---- Door.

void DoorLogic::state(StateIo& io) {
    io.enumeration(state_, State::Closing);
    io.io(locked_), io.io(angle_), io.io(goal_), io.io(step_);
}

void DoorLogic::spawn(World&, Entity& self) {
    locked_ = self.fields.boolean("locked");
    closed_ = self.axis;
}

void DoorLogic::setLocked(World& world, Entity& self, bool locked) {
    if (locked_ == locked) return;
    locked_ = locked;
    if (locked) return;
    if (const std::string s = self.fields.text("unlock_sound"); !s.empty()) world.emit(Type::DoorSound, self.id, kNoEntity, s);
    if (self.fields.boolean("opensWhenUnlocked")) open(world, self, kNoEntity);
}

// Guess from the name of canLockOnActivate: activation turns the key.
void DoorLogic::activate(World& world, Entity& self, EntityId) {
    if (locked_)
        setLocked(world, self, false);
    else if (self.fields.boolean("canLockOnActivate", true))
        setLocked(world, self, true);
}

void DoorLogic::use(World& world, Entity& self, EntityId user) {
    if (!self.fields.boolean("playerUsable", true)) return;
    if (state_ == State::Open || state_ == State::Opening) {
        if (!self.fields.boolean("forceUnusableWhenOpened")) close(world, self);
    } else if (locked_) {
        if (const std::string s = self.fields.text("locked_sound"); !s.empty()) world.emit(Type::DoorSound, self.id, user, s);
    } else {
        open(world, self, user);
    }
}

void DoorLogic::open(World& world, Entity& self, EntityId by) {
    if (locked_ || state_ == State::Open || state_ == State::Opening) return;
    // Guesses: the leaf reaches along +x, opens 90 degrees at 180 per second, and swings away from the user.
    const float most = float(self.fields.number("max_angle", 90)), speed = float(self.fields.number("angularspeed", 180));
    float side = self.fields.boolean("invertRotationDir") ? -1.f : 1.f;
    if (const Entity* e = world.get(by)) side *= dot(e->origin - self.origin, closed_.y) > 0 ? -1.f : 1.f;
    goal_ = most * side;
    step_ = std::max(speed, 1.f) / kTicksPerSecond;
    state_ = State::Opening;
    world.think(self, true);
    world.emit(Type::MoveStarted, self.id, by);
    if (const std::string s = self.fields.text("start_sound"); !s.empty()) world.emit(Type::DoorSound, self.id, by, s);
    world.activateTargets(self, by);
}

void DoorLogic::close(World& world, Entity& self) {
    if (state_ == State::Closed || state_ == State::Closing) return;
    goal_ = 0;
    state_ = State::Closing;
    world.think(self, true);
    world.emit(Type::MoveStarted, self.id);
}

void DoorLogic::tick(World& world, Entity& self) {
    angle_ = std::fabs(goal_ - angle_) <= step_ ? goal_ : angle_ + (goal_ > angle_ ? step_ : -step_);
    world.setTransform(self.id, self.origin, closed_ * Axis::fromAngles(0, angle_, 0));
    if (angle_ != goal_) return;
    world.think(self, false);
    world.emit(Type::MoveDone, self.id);
    if (state_ == State::Closing) {
        state_ = State::Closed;
        if (const std::string s = self.fields.text("close_sound"); !s.empty()) world.emit(Type::DoorSound, self.id, kNoEntity, s);
    } else {
        state_ = State::Open;
        scheduleClose(world, self);
    }
}

void DoorLogic::scheduleClose(World& world, Entity& self) {
    // 0 means it stays open; 5 is a guess for the others.
    const double wait = self.fields.number("close_time", 5);
    if (wait > 0) world.after(self, wait, 0, kNoEntity);
}

bool DoorLogic::someoneNear(World& world, const Entity& self) const {
    const float range = float(self.fields.number("close_range", 96));  // guess
    if (range <= 0) return false;
    for (const Entity& e : world.entities())
        if (e.present() && e.actor && !e.actor->dead && length(e.origin - self.origin) < range) return true;
    return false;
}

void DoorLogic::timer(World& world, Entity& self, int, EntityId) {
    if (state_ != State::Open) return;
    if (someoneNear(world, self))
        world.after(self, 0.5, 0, kNoEntity);
    else
        close(world, self);
}

MoverLogic* moverOf(Entity* e) { return e && e->active ? dynamic_cast<MoverLogic*>(e->logic.get()) : nullptr; }
DoorLogic* doorOf(Entity* e) { return e && e->active ? dynamic_cast<DoorLogic*>(e->logic.get()) : nullptr; }

void registerMissionClasses(World& w) {
    w.registerClass("idPlayerStart", make<InertLogic>());
    w.registerClass("idTrigger", make<TriggerLogic>());
    w.registerClass("idTrigger_Hurt", make<HurtTriggerLogic>());
    w.registerClass("idTrigger_Facing", make<FacingTriggerLogic>());
    w.registerClass("idTarget_Count", make<CountLogic>());
    w.registerClass("idTarget_Show", make<ShowHideLogic>(false));
    w.registerClass("idTarget_Hide", make<ShowHideLogic>(true));
    w.registerClass("idTarget_Remove", make<RemoveLogic>());
    w.registerClass("idTarget_Job", make<JobLogic>());
    w.registerClass("idTarget_GiveJobNote", make<GiveNoteLogic>());
    w.registerClass("idTarget_Teleport", make<TeleportLogic>());
    w.registerClass("idTarget_LevelTransition", make<LevelTransitionLogic>());
    w.registerClass("idTarget_LayerChange", make<LayerChangeLogic>());
    w.registerClass("idTarget_LockDoor", make<LockDoorLogic>(true));
    w.registerClass("idTarget_UnlockDoor", make<LockDoorLogic>(false));
    w.registerClass("idTarget_SetGroupCombatStage", make<SetCombatStageLogic>());
    w.registerClass("idTarget_JobTriggered", make<JobTriggeredLogic>());
    w.registerClass("idTarget_TestPlayerState", make<TestPlayerLogic>());
    w.registerClass("idTrigger_TestPlayerState", make<TestPlayerTriggerLogic>());
    w.registerClass("idTarget_GiveItems", make<GiveItemsLogic>());
    w.registerClass("idTarget_GameStateIntSet", make<GameStateSetLogic>());
    w.registerClass("idTarget_RemoveJobNote", make<RemoveNoteLogic>());
    w.registerClass("idVolume_ShowGui_Leveltransition", make<TransitionVolumeLogic>());
    w.registerClass("idVolume_ItemGroup", make<ItemGroupLogic>());
    w.registerClass("idMover", make<MoverLogic>());
    w.registerClass("idDoor_Parametric", make<DoorLogic>());
    w.registerClass("idSound", make<SoundLogic>());
    w.registerClass("idAI2", make<AiLogic>());
    w.registerClass("idTurretGunner", make<AiLogic>());
    w.registerClass("idEncounterGroupMgr", make<GroupManagerLogic>());
    w.registerClass("idAnimCamera", make<CameraLogic>());
    w.registerClass("idProp_Zipline", make<ZiplineLogic>());
}

}  // namespace rage::game
