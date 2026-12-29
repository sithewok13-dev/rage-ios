// What the hand-written scripts have in common: lists of things that happen one after the other. Only for the
// entities_....cpp files.
#pragma once
#include <vector>

#include "engine/game/world/entities.h"

namespace rage::game {

// The text of the signal that a charge has been laid; its value is the seconds until it goes off.
inline constexpr const char* kChargeLaid = "charge laid";

// One thing that a script does, some time after it was called.
struct Act {
    enum What : uint8_t { Show, Hide, Remove, Fire, Targets, Sound, Open, Turn, Give, Move, Say, Line, Lock, Unlock, Flare };
    float at = 0;
    What what = Fire;
    std::string on = {};    // an entity; ".x": the one that scriptObject.x names; empty: the one with the script
    std::string text = {};  // the sound; for Give the item is `on`. A Line is said with its text shown, see opening_part.cpp
    float seconds = 0;   // for Turn, as are the rest: degrees
    float pitch = 0, yaw = 0, roll = 0;
    float accelerate = 0, decelerate = 0;
    Vec3 by = {};  // for Move
};
using Acts = std::vector<Act>;

inline void perform(World& world, Entity& self, const Act& a) {
    if (a.what == Act::Give) return world.emit(Event::Type::ItemGiven, self.id, world.player(), a.on, {}, 1);
    Entity* e = a.on.empty() ? &self : world.find(a.on[0] == '.' ? self.fields.text("scriptObject" + a.on) : a.on);
    if (!e) return;
    switch (a.what) {
        case Act::Show: world.setHidden(e->id, false); break;
        case Act::Hide: world.setHidden(e->id, true); break;
        case Act::Remove: world.remove(e->id); break;
        case Act::Fire: world.activate(e->id, world.player()); break;
        case Act::Targets: world.activateTargets(*e, world.player()); break;
        case Act::Sound: world.emit(Event::Type::DoorSound, e->id, world.player(), a.text); break;
        case Act::Open:
            if (DoorLogic* d = doorOf(e)) d->setLocked(world, *e, false), d->open(world, *e, world.player());
            break;
        case Act::Turn:
            if (MoverLogic* m = moverOf(e)) m->setTimes(a.seconds, a.accelerate, a.decelerate), m->rotateBy(world, *e, a.pitch, a.yaw, a.roll);
            break;
        case Act::Move:
            if (MoverLogic* m = moverOf(e)) m->setTimes(a.seconds, a.accelerate, a.decelerate), m->moveTo(world, *e, e->origin + a.by);
            break;
        case Act::Say: world.emit(Event::Type::Signal, e->id, world.player(), "voice", a.text); break;
        case Act::Line: world.emit(Event::Type::Signal, e->id, world.player(), "line", a.text); break;
        case Act::Flare: world.emit(Event::Type::Signal, e->id, world.player(), "flare"); break;  // what glows gets brighter, then dark
        case Act::Lock:
        case Act::Unlock:
            if (DoorLogic* d = doorOf(e)) d->setLocked(world, *e, a.what == Act::Lock);
            else if (e->logic) e->logic->lock(world, *e, a.what == Act::Lock);
            break;
        case Act::Give: break;
    }
}

// A list of acts, played from its start when the function is called. Timers carry it, so that it goes on after loading.
class SequenceLogic : public EntityLogic {
public:
    SequenceLogic() = default;
    explicit SequenceLogic(Acts acts) : acts_(std::move(acts)) {}
    void called(World& world, Entity& self, EntityId) override { play(world, self); }
    void timer(World& world, Entity& self, int n, EntityId) override {
        if (n >= 0 && size_t(n) < acts_.size()) perform(world, self, acts_[size_t(n)]);
    }

protected:
    void play(World& world, Entity& self) {
        for (size_t i = 0; i < acts_.size() && self.active; ++i) {
            if (acts_[i].at > 0) world.afterScript(self, acts_[i].at, int(i), world.player());
            else perform(world, self, acts_[i]);
        }
    }
    Acts acts_;
};

inline bool underWay(World& world, const char* job) { return world.jobs().state(job) == JobState::Accepted; }

// entities_errands.cpp
void registerErrandScripts(World& world);
// entities_deadcity.cpp
void registerDeadCityScripts(World& world);

}  // namespace rage::game
