#include "engine/game/world/entities_rcbase.h"

#include <algorithm>
#include <cmath>

namespace rage::game {
namespace {

using Type = Event::Type;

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

// idTarget_PlayVideo: the host is told which.
class VideoLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId by) override {
        if (self.targets.empty()) world.emit(Type::Signal, self.id, by, "video", self.fields.text("videoFile"));
        for (const std::string& t : self.targets)
            if (const Entity* e = world.find(t)) world.emit(Type::Signal, e->id, by, "video", self.fields.text("videoFile"));
    }
};

}  // namespace

void JointDoorLogic::swing(World&, Entity&, EntityId) { goal_ = 1, step_ = 1 / (seconds_ * kTicksPerSecond); }

const char* JointDoorLogic::prompt(World&, const Entity& self) {
    if (!self.fields.boolean("playerUsable", true)) return nullptr;
    if (state() == State::Closed) return locked() ? "Locked" : "Open";
    return state() == State::Open && !self.fields.boolean("forceUnusableWhenOpened") && self.fields.boolean("playerCanClose", true) ? "Close" : nullptr;
}

void JointDoorLogic::use(World& world, Entity& self, EntityId user) {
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
    w.registerClass("idDoor_Animated", [] { return std::make_unique<JointDoorLogic>(); });
    w.registerClass("idTrigger_RcBombcar_Damage", [] { return std::make_unique<CacheLogic>(); });
    w.registerClass("idTarget_PlayVideo", [] { return std::make_unique<VideoLogic>(); });
}

}  // namespace rage::game
