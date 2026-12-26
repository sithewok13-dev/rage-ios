#include <algorithm>
#include <cmath>
#include <cfloat>

#include "engine/game/world/contest.h"

namespace rage::game {
namespace {

using Type = Event::Type;

// Says that it was set off; the host does the rest.
class SayLogic : public EntityLogic {
public:
    explicit SayLogic(const char* what) : what_(what) {}
    void activate(World& w, Entity& self, EntityId by) override {
        w.emit(Type::Signal, self.id, by, what_, self.fields.text("specialCase"), float(self.fields.number("cashAmount")));
    }

private:
    const char* what_;
};

// Nothing happens here with these: moving pictures on screens, volumes for the sound and the light.
class NothingLogic : public EntityLogic {};

// idTrigger_TakeDamage. Fires when it is shot, or when something sets it off.
class ShotTriggerLogic : public EntityLogic {
public:
    void spawn(World& w, Entity& self) override {
        armed_ = !self.fields.boolean("triggerFirst");
        w.useClip(self);
    }
    void activate(World& w, Entity& self, EntityId by) override {
        if (armed_) return strike(w, self, by);
        armed_ = true;
    }
    void strike(World& w, Entity& self, EntityId by) {
        if (idle() || w.tick() < next_) return;
        spent_ = self.fields.boolean("triggerOnce", true);
        next_ = w.tick() + ticksFor(std::max(0.05, self.fields.number("wait", 0.5)));
        w.activateTargets(self, by);
        const std::string call = self.fields.text("call");
        if (call.empty()) return;
        w.emit(Type::ScriptCall, self.id, by, call);
        if (self.script) self.script->called(w, self, by);
    }
    bool idle() const override { return !armed_ || spent_; }
    void state(StateIo& io) override { io.io(armed_), io.io(spent_), io.io(next_); }

private:
    bool armed_ = true, spent_ = false;
    uint64_t next_ = 0;
};

ShotTriggerLogic* shotLogic(Entity* e) { return e && e->present() && e->activatable ? dynamic_cast<ShotTriggerLogic*>(e->logic.get()) : nullptr; }

template <class T, class... A>
World::Factory make(A... a) {
    return [=] { return std::make_unique<T>(a...); };
}

}  // namespace

float volumeOnWay(const ClipVolume& volume, Vec3 origin, const Axis& axis, Vec3 a, Vec3 b) {
    const Vec3 from = axis.toLocal(a - origin), way = axis.toLocal(b - a);
    float best = 2;
    for (const ClipVolume::Convex& c : volume.pieces) {
        float in = 0, out = 1;
        const auto cut = [&](Vec3 n, float d) {
            const float at = dot(n, from) + d, by = dot(n, way);
            if (std::fabs(by) < 1e-6f) {
                if (at > 0) out = -1;
            } else if (by < 0) {
                in = std::max(in, -at / by);
            } else {
                out = std::min(out, -at / by);
            }
        };
        for (const ClipVolume::Plane& p : c.planes) cut(p.n, p.d);
        for (const Vec3 n : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}}) cut(n, -dot(n, c.bounds.max)), cut(n * -1.0f, dot(n, c.bounds.min));
        if (in <= out) best = std::min(best, in);
    }
    return best;
}

EntityId shotTrigger(World& w, Vec3 a, Vec3 b, float& along) {
    EntityId hit = kNoEntity;
    along = 2;
    for (const Entity& e : w.entities()) {
        if (e.className != "idTrigger_TakeDamage" || !e.clip) continue;
        const ShotTriggerLogic* logic = shotLogic(w.get(e.id));
        if (!logic || logic->idle()) continue;
        if (const float at = volumeOnWay(*e.clip, e.origin, e.axis, a, b); at <= 1 && at < along) along = at, hit = e.id;
    }
    return hit;
}

void strikeTrigger(World& w, EntityId id, EntityId by) {
    if (ShotTriggerLogic* t = shotLogic(w.get(id))) t->strike(w, *w.get(id), by);
}

void blastTriggers(World& w, Vec3 at, float radius, EntityId by) {
    std::vector<EntityId> hit;
    for (const Entity& e : w.entities()) {
        if (e.className != "idTrigger_TakeDamage" || !e.clip) continue;
        const Vec3 near{clampf(at.x, e.clipBounds.min.x, e.clipBounds.max.x), clampf(at.y, e.clipBounds.min.y, e.clipBounds.max.y), clampf(at.z, e.clipBounds.min.z, e.clipBounds.max.z)};
        if (length(near - at) <= radius) hit.push_back(e.id);
    }
    for (EntityId id : hit) strikeTrigger(w, id, by);
}

void registerContestClasses(World& w) {
    w.registerClass("idTarget_JobTimerStart", make<SayLogic>("contest start"));
    w.registerClass("idTarget_JobTimerStop", make<SayLogic>("contest stop"));
    w.registerClass("idTarget_JobTimerIncrementScore", make<SayLogic>("contest score"));
    w.registerClass("idTarget_JobTimerGiveMoney", make<SayLogic>("contest money"));
    w.registerClass("idTrigger_TakeDamage", make<ShotTriggerLogic>());
    for (const char* name : {"idBashTVEncounter", "idTarget_PlayVideo", "idVolume"}) w.registerClass(name, make<NothingLogic>());
}

}  // namespace rage::game
