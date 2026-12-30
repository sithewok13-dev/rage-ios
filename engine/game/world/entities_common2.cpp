// Signals from here, see entities_effects.cpp:
//   "break"                     a thing breaks; text2 = its breakable decl or its kind of debris
//   "bolt on", "bolt off"       lightning; text2 = the system
//   "health on", "health off"   an idTarget_ShowTargetHealth
//   "mission failed"            the level is to begin again from where it was saved last
//   "game complete"             the story is over
//   "leave"                     back to the main menu
#include "engine/game/world/entities_common2.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "engine/game/world/entities.h"

namespace rage::game {
namespace {

using Type = Event::Type;

// idTrigger_Facing: also wants the player to look at a target, which is as big as its radius.
class FacingTriggerLogic : public TriggerLogic {
    static constexpr float kRadius = 64;  // guess, where a target has none

    bool allowed(World& world, Entity& self) override {
        const Entity* t = world.find(self.fields.text("facingTarget"));
        if (!t) return false;
        const float radius = std::max(1.f, float(t->fields.number("radius.value", kRadius)));
        auto [eye, look] = world.playerView();
        Vec3 way = t->origin - eye;
        if (!t->fields.boolean("doVerticleTest", true)) way.z = look.z = 0;
        look = normalize(look);
        const float ahead = dot(way, look);
        if (length(way) <= radius) return true;
        return ahead > 0 && length(way - look * ahead) <= radius;
    }
};

// idTrigger_TakeDamage: goes off when the right kind of damage has been done to its volume. Touching it does nothing.
class DamageTriggerLogic : public TriggerLogic {
    void spawn(World& world, Entity& self) override {
        TriggerLogic::spawn(world, self);
        world.useStrikes(self);
        health_ = float(self.fields.number("health"));
    }
    void touch(World&, Entity&, EntityId) override {}
    bool struck(World& world, Entity& self, const Strike& s) override {
        const Field& f = self.fields;
        if (idle() || !self.activatable || !self.touchable || !wants(f, s.damage)) return false;
        const Entity* by = world.get(s.by);
        const bool ai = by && by->actor && by->actor->kind == ActorKind::Ai, turret = by && by->className == "idTurret";
        if ((ai && !f.boolean("aiCanActivate")) || (turret && !f.boolean("turretCanActivate"))) return false;
        health_ -= s.amount;
        if (health_ > 0) return true;
        health_ = float(f.number("health"));
        // Scripts ask whether it was this one that set them off.
        tryFire(world, self, f.boolean("passAttackerToActivatedTargets") ? s.by : self.id);
        return true;
    }
    static bool wants(const Field& f, const std::string& damage) {
        const std::string one = f.text("damageDef");
        const std::vector<std::string> others = f.names("alternativeDamageDefs");
        if (one.empty() && others.empty()) return true;
        return sameName(one, damage) || std::any_of(others.begin(), others.end(), [&](const std::string& o) { return sameName(o, damage); });
    }
    void state(StateIo& io) override {
        TriggerLogic::state(io);
        if (!io.reading() || io.left() > 2) io.io(health_);  // older saves have none
    }
    float health_ = 0;
};

// idTarget_Count_Random: like a relay, but only some of its targets have their turn, each time others. They can come one
// by one.
class RandomRelayLogic : public EntityLogic {
    static constexpr int kGo = 1 << 20;  // above any target; not negative, which would be a timer of the script

    void activate(World& world, Entity& self, EntityId activator) override {
        const Field& f = self.fields;
        if (done_ || ++seen_ < int(clampf(float(f.number("count", 1)), 1, 1e6f))) return;
        seen_ = 0;
        done_ = !f.boolean("repeat");
        if (const double delay = f.number("delay"); delay > 0) world.after(self, delay, kGo, activator);
        else go(world, self, activator);
    }
    void timer(World& world, Entity& self, int token, EntityId activator) override {
        if (token == kGo) go(world, self, activator);
        else if (size_t(token) < self.targets.size()) world.activateByName(self.targets[size_t(token)], activator);
    }
    void go(World& world, Entity& self, EntityId activator) {
        const Field& f = self.fields;
        std::vector<int> left;
        for (size_t i = 0; i < self.targets.size(); ++i)
            if (world.find(self.targets[i])) left.push_back(int(i));
        const int n = int(clampf(float(f.number("numToActivate", 1)), 0, 1000));
        const bool slowly = f.boolean("incrementalActivate");
        const float lo = std::max(0.f, float(f.number("incrementalDelayMin"))), hi = std::max(lo, float(f.number("incrementalDelayMax", lo)));
        double at = 0;
        for (int i = 0; i < n && !left.empty(); ++i) {
            const size_t k = std::min(left.size() - 1, size_t(world.random(0, float(left.size()))));
            const int which = left[k];
            left.erase(left.begin() + std::ptrdiff_t(k));
            if (slowly && i > 0) world.after(self, at += world.random(lo, hi), which, activator);
            else world.activateByName(self.targets[size_t(which)], activator);
        }
        if (const std::string call = f.text("call"); !call.empty()) {
            world.emit(Type::ScriptCall, self.id, activator, call);
            if (self.script) self.script->called(world, self, activator);
        }
    }
    void state(StateIo& io) override { io.io(seen_), io.io(done_); }
    int seen_ = 0;
    bool done_ = false;
};

// idVolume: a place that others ask about, see actorsIn.
class VolumeLogic : public EntityLogic {
    void spawn(World& world, Entity& self) override { world.useClip(self); }
};

class GiveItemLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        if (const std::string item = self.fields.text("item"); !item.empty())
            world.emit(Type::ItemGiven, self.id, activator, item, {}, clampf(float(self.fields.number("count", 1)), 0, 1e6f));
    }
};

// Tells the host, and that is all.
class SignalLogic : public EntityLogic {
public:
    explicit SignalLogic(const char* what) : what_(what) {}

private:
    void activate(World& world, Entity& self, EntityId activator) override { world.emit(Type::Signal, self.id, activator, what_); }
    const char* what_;
};

// idTarget_PlayVoiceOver: whoever hears of it takes the line from its fields. `other` is the first of its targets who is
// there to say it.
class VoiceLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        const std::string line = self.fields.text("voiceOver");
        if (line.empty()) return;
        EntityId speaker = kNoEntity;
        for (const std::string& t : self.targets)
            if (const Entity* e = world.find(t); e && speaker == kNoEntity && !(e->actor && e->actor->dead)) speaker = e->id;
        if (speaker != kNoEntity || self.targets.empty()) world.emit(Type::Signal, self.id, speaker, "voice", line);
    }
};

template <class T, class... Args>
World::Factory make(Args... args) {
    return [=] { return std::make_unique<T>(args...); };
}

}  // namespace

void blast(World& world, Vec3 at, const std::string& damage, EntityId by, float radius, EntityId except, bool sparesFriends) {
    const Field* d = damage.empty() ? nullptr : world.decls().find("damage", damage);
    if (!d) return;
    const float most = float(d->number("edit.maxDamage", d->number("edit.minDamage"))), onPlayer = float(d->number("edit.playerDamageScale", 1));
    if (!(radius > 0)) radius = clampf(float(d->number("edit.radius")), 0, 4000);
    if (!(most > 0) || !(radius > 0)) return;
    std::vector<std::pair<EntityId, float>> hit;
    for (const Entity& e : world.entities()) {
        if (!e.present() || !e.actor || e.actor->dead || e.id == except || (sparesFriends && world.spared(e.id, by))) continue;
        const float far = length((e.actor->box.min + e.actor->box.max) * 0.5f + e.origin - at);
        if (far < radius) hit.emplace_back(e.id, most * (1 - far / radius) * (e.id == world.player() ? onPlayer : 1));
    }
    for (const auto& [id, amount] : hit) world.damage(id, amount, by);
    for (const EntityId id : world.strikeablesNear(at, radius)) {
        if (id == except) continue;
        const Aabb b = world.get(id)->target->bounds(world.get(id)->origin, world.get(id)->axis);
        const Vec3 near{clampf(at.x, b.min.x, b.max.x), clampf(at.y, b.min.y, b.max.y), clampf(at.z, b.min.z, b.max.z)};
        world.strike(id, {most * (1 - length(near - at) / radius), damage, by});
    }
}

void MeshSwitchLogic::activate(World& world, Entity&, EntityId) {
    int32_t last = 0;
    for (const Entity& e : world.entities())
        if (const auto* s = e.className == "idTarget_HideShowMesh" ? dynamic_cast<const MeshSwitchLogic*>(e.logic.get()) : nullptr) last = std::max(last, s->turn_);
    if (last < 1 << 30) turn_ = last + 1;
}

std::vector<std::string> hiddenMeshes(const World& world, const Entity& figure) {
    std::set<std::string> hidden;
    for (const std::string& m : figure.fields.names("hideMeshes")) hidden.insert(lowerName(m));
    std::vector<std::pair<int32_t, const Entity*>> switched;
    for (const Entity& e : world.entities()) {
        const auto* s = e.className == "idTarget_HideShowMesh" ? dynamic_cast<const MeshSwitchLogic*>(e.logic.get()) : nullptr;
        if (s && s->turn() > 0 && std::any_of(e.targets.begin(), e.targets.end(), [&](const std::string& t) { return sameName(t, figure.name); })) switched.emplace_back(s->turn(), &e);
    }
    std::sort(switched.begin(), switched.end());  // what came last is how it is
    for (const auto& [turn, e] : switched) {
        const std::string mesh = lowerName(e->fields.text("meshName"));
        if (e->fields.boolean("hide", true)) hidden.insert(mesh);
        else hidden.erase(mesh);
    }
    hidden.erase("");
    return {hidden.begin(), hidden.end()};
}

std::vector<std::string> orderedTriggers(const Entity& e) {
    std::vector<std::string> out;
    if (e.className != "idTarget_ActionScript") return out;
    for (const Field* step : e.fields.list("actionScript")) {
        const std::vector<const Field*> parms = step->text("eventName") == "action_Trigger" ? step->list("parms") : std::vector<const Field*>();
        if (std::string to = parms.empty() ? "" : parms[0]->text("strVal"); !to.empty()) out.push_back(to[0] == '$' ? to.substr(1) : to);
    }
    return out;
}

std::vector<EntityId> actorsIn(World& world, const Entity& volume) {
    std::vector<EntityId> in;
    if (!volume.active || !volume.clip) return in;
    for (const Entity& e : world.entities()) {
        if (!e.present() || !e.actor) continue;
        const Aabb box{e.actor->box.min + e.origin, e.actor->box.max + e.origin};
        if (volume.clipBounds.overlaps(box) && volume.clip->touches(volume.origin, volume.axis, box)) in.push_back(e.id);
    }
    return in;
}

int removeAiIn(World& world, const Entity& volume) {
    int n = 0;
    for (const EntityId id : actorsIn(world, volume))
        if (world.get(id)->actor->kind == ActorKind::Ai) world.remove(id), ++n;
    return n;
}

// ---- Things that break.

void BreakableLogic::spawn(World& world, Entity& self) {
    health_ = float(self.fields.number("health", 10));  // guess for crates, which do not say
    world.useStrikes(self);
}

bool BreakableLogic::struck(World& world, Entity& self, const Strike& s) {
    if (going_ || broken_) return false;
    // Those that ignore a kind of damage ignore every kind that there is.
    if (!self.fields.text("ignoreDamageType").empty()) return false;
    health_ -= s.amount;
    // A moment later: that is how one barrel sets off the next.
    if (health_ <= 0) go(world, self, 0.08, s.by);
    return true;
}

void BreakableLogic::activate(World& world, Entity& self, EntityId activator) {
    if (self.fields.boolean("breakFromTrigger", true)) go(world, self, 0, activator);
}

void BreakableLogic::go(World& world, Entity& self, double delay, EntityId by) {
    if (going_ || broken_) return;
    going_ = true;
    world.after(self, delay, 0, by);
}

void BreakableLogic::timer(World& world, Entity& self, int, EntityId by) {
    if (broken_) return;
    broken_ = true;
    const Field& f = self.fields;
    std::string sound;
    for (const char* key : {"sound_break", "sndBreak", "soundExplosion"})
        if (sound.empty()) sound = f.text(key);
    if (!sound.empty()) world.emit(Type::DoorSound, self.id, by, sound);
    world.emit(Type::Signal, self.id, by, "break", f.text("breakable", f.text("breakableDebris")));
    world.setHidden(self.id, true);
    if (f.boolean("explodes")) blast(world, self.origin + Vec3{0, 0, 16}, f.text("explodeDamage"), by, 0, self.id, true);
    if (const std::string left = f.text("entityToSpawnOnBreak"); !left.empty()) world.spawn(left, self.origin, self.axis);
    fire(world, self, by);
}

// ---- Lightning.

BoltLogic* boltOf(Entity* e) { return e && e->active ? dynamic_cast<BoltLogic*>(e->logic.get()) : nullptr; }

void BoltLogic::spawn(World&, Entity& self) { on_ = !self.fields.boolean("startOff"); }

void BoltLogic::activate(World& world, Entity& self, EntityId) { setPower(world, self, !on_); }

void BoltLogic::setPower(World& world, Entity& self, bool on) {
    if (on_ == on) return;
    on_ = on;
    world.emit(Type::Signal, self.id, kNoEntity, on ? "bolt on" : "bolt off", self.fields.text("electricBoltSystem"));
    if (const std::string s = self.fields.text(on ? "sndPowerUp" : "sndPowerDown"); !s.empty()) world.emit(Type::DoorSound, self.id, kNoEntity, s);
}

// ---- Somebody's health.

void TargetHealthLogic::activate(World& world, Entity& self, EntityId activator) {
    on_ = !on_;
    world.emit(Type::Signal, self.id, activator, on_ ? "health on" : "health off");
}

std::vector<EntityId> TargetHealthLogic::tracked(World& world, const Entity& self) const {
    std::vector<EntityId> out;
    if (!on_) return out;
    for (const std::string& t : self.fields.names("trackedTargets"))
        if (const Entity* e = world.find(t); e && e->present() && e->actor && !e->actor->dead) out.push_back(e->id);
    return out;
}

void registerCommonClasses(World& w) {
    w.registerClass("idTrigger_Facing", make<FacingTriggerLogic>());
    w.registerClass("idTrigger_TakeDamage", make<DamageTriggerLogic>());
    w.registerClass("idTarget_Count_Random", make<RandomRelayLogic>());
    w.registerClass("idVolume", make<VolumeLogic>());
    w.registerClass("idTarget_GiveItem", make<GiveItemLogic>());
    w.registerClass("idElectricBoltEmitter", make<BoltLogic>());
    w.registerClass("idTarget_ShowTargetHealth", make<TargetHealthLogic>());
    w.registerClass("idTarget_HideShowMesh", make<MeshSwitchLogic>());
    w.registerClass("idTarget_PlayVoiceOver", make<VoiceLogic>());
    w.registerClass("idTarget_RestartMapForMissionFailure", make<SignalLogic>("mission failed"));
    w.registerClass("idTarget_CompleteGame", make<SignalLogic>("game complete"));
    w.registerClass("idTarget_Disconnect", make<SignalLogic>("leave"));
    // Where to look; it only has to be there.
    w.registerClass("idInfo_Trigger_Facing_Target", make<EntityLogic>());
    for (const char* name : {"idProp_Breakable", "idDamageableEntity", "idBreakable"}) w.registerClass(name, make<BreakableLogic>());
}

}  // namespace rage::game
