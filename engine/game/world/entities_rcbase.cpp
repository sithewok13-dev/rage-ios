#include "engine/game/world/entities_rcbase.h"

#include <algorithm>
#include <cmath>

namespace rage::game {
namespace {

using Type = Event::Type;

constexpr float kLockedBy = 100;  // guess: a padlock belongs to the closest locked door within this distance

// Distance from a point to a box.
float distanceTo(const Aabb& b, Vec3 p) {
    const Vec3 near{clampf(p.x, b.min.x, b.max.x), clampf(p.y, b.min.y, b.max.y), clampf(p.z, b.min.z, b.max.z)};
    return length(near - p);
}

class CacheLogic : public EntityLogic {
public:
    void spawn(World& world, Entity& self) override { world.useClip(self); }
    void activate(World& world, Entity& self, EntityId by) override {
        if (blown_) return;
        blown_ = true;
        if (const std::string from = self.fields.text("cinimaticViewPoint"); !from.empty()) world.emit(Type::Signal, self.id, by, "watch", from);
        world.activateTargets(self, by);
    }
    bool idle() const override { return true; }  // walking into it does nothing
    void state(StateIo& io) override { io.io(blown_); }

private:
    bool blown_ = false;
};

// idProp_LockGrinder. The grinder eats through it while the player steps back. No field names the door it is on.
class PadlockLogic : public EntityLogic {
    const char* prompt(World& world, const Entity& self) override {
        if (grinding_) return nullptr;
        return has(world, self) ? "Use the lock grinder" : "Needs a lock grinder";
    }
    void use(World& world, Entity& self, EntityId user) override {
        if (grinding_) return;
        if (!has(world, self)) return world.emit(Type::Signal, self.id, user, "tutorial", self.fields.text("failTutorial"));
        grinding_ = true;
        world.emit(Type::Signal, self.id, user, "spend", tool(self), 1);
        world.emit(Type::Signal, self.id, user, "grind");
        world.after(self, clampf(float(self.fields.number("removeDelay", 4)), 0, 60), 0, user);
    }
    void timer(World& world, Entity& self, int, EntityId user) override {
        if (const std::string s = self.fields.text("sound_break"); !s.empty() && s != "NULL") world.emit(Type::DoorSound, self.id, user, s);
        world.activateTargets(self, user);
        Entity* door = nullptr;
        float best = kLockedBy;
        for (const Entity& e : world.entities()) {
            const DoorLogic* d = e.present() ? doorOf(world.get(e.id)) : nullptr;
            const Vec3 off = e.origin - self.origin;
            const float away = std::sqrt(off.x * off.x + off.y * off.y);  // a lock hangs higher than a door's origin
            if (d && d->locked() && away < best && std::fabs(off.z) < 160) best = away, door = world.get(e.id);
        }
        if (door) doorOf(door)->setLocked(world, *door, false);
        world.remove(self.id);
    }
    void state(StateIo& io) override { io.io(grinding_); }

    static std::string tool(const Entity& self) { return self.fields.text("requiredInvDecl", "inventory/lockgrinder"); }
    static bool has(World& world, const Entity& self) { return world.playerQuery().itemCount(tool(self)) > 0; }
    bool grinding_ = false;
};

// Tells the host what to do with each target: Signal `what`, with the target and the text of a field.
class OrderLogic : public EntityLogic {
public:
    OrderLogic(const char* what, const char* field) : what_(what), field_(field) {}
    void activate(World& world, Entity& self, EntityId by) override {
        if (self.targets.empty()) world.emit(Type::Signal, self.id, by, what_, self.fields.text(field_));
        for (const std::string& t : self.targets)
            if (const Entity* e = world.find(t)) world.emit(Type::Signal, e->id, by, what_, self.fields.text(field_));
    }

private:
    const char *what_, *field_;
};

// Whoever drives it tells the level when it is gone, by damage(); see play/rcbase_part.cpp.
class VehicleAiLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId by) override { world.emit(Type::Signal, self.id, by, "vehicle", "ACTIVATE"); }
};

}  // namespace

void AnimatedDoorLogic::swing(World&, Entity&, EntityId) { goal_ = 1, step_ = 1 / (seconds_ * kTicksPerSecond); }

const char* AnimatedDoorLogic::prompt(World&, const Entity& self) {
    if (!self.fields.boolean("playerUsable", true)) return nullptr;
    if (state() == State::Closed) return locked() ? "Locked" : "Open";
    return state() == State::Open && !self.fields.boolean("forceUnusableWhenOpened") && self.fields.boolean("playerCanClose", true) ? "Close" : nullptr;
}

void AnimatedDoorLogic::use(World& world, Entity& self, EntityId user) {
    const char* can = prompt(world, self);
    if (!can) return;
    if (const std::string key = self.fields.text("requiredKey"); locked() && !key.empty() && world.playerQuery().itemCount(key) > 0) setLocked(world, self, false);
    if (state() == State::Open) close(world, self);
    else DoorLogic::use(world, self, user);
}

int bombCarWentOff(World& world, Vec3 at, float radius, EntityId by) {
    std::vector<EntityId> met;
    for (const Entity& e : world.entities())
        if (e.className == "idTrigger_RcBombcar_Damage" && e.present() && e.activatable && (e.clip ? distanceTo(e.clipBounds, at) : length(e.origin - at)) <= radius) met.push_back(e.id);
    for (EntityId id : met) world.activate(id, by);
    return int(met.size());
}

void registerRcBaseClasses(World& w) {
    w.registerClass("idDoor_Animated", [] { return std::make_unique<AnimatedDoorLogic>(); });
    w.registerClass("idTrigger_RcBombcar_Damage", [] { return std::make_unique<CacheLogic>(); });
    w.registerClass("idProp_LockGrinder", [] { return std::make_unique<PadlockLogic>(); });
    w.registerClass("idVehicleAI", [] { return std::make_unique<VehicleAiLogic>(); });
    w.registerClass("idTarget_VehicleAi", [] { return std::make_unique<OrderLogic>("vehicle", "state"); });
    w.registerClass("idTarget_PlayVideo", [] { return std::make_unique<OrderLogic>("video", "videoFile"); });
}

}  // namespace rage::game
