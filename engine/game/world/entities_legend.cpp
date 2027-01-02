#include <algorithm>

#include "engine/game/world/entities.h"
#include "engine/game/world/legend.h"

namespace rage::game {
namespace {

using Type = Event::Type;

constexpr double kLongestClock = 24 * 3600;

// idTarget_BombTimer: the first activation starts its clock, the next one stops it. When it has run out it sets off what
// says that all is lost.
class ClockLogic : public EntityLogic {
public:
    double left(const World& world) const { return runs_ && ends_ > world.tick() ? double(ends_ - world.tick()) / kTicksPerSecond : 0; }

private:
    void activate(World& world, Entity& self, EntityId) override {
        if (runs_) return runs_ = false, world.emit(Type::Signal, self.id, kNoEntity, "legend clock");
        const double seconds = std::clamp(self.fields.number("timerLength") / 1000, 0.0, kLongestClock);
        if (!(seconds > 0)) return;
        runs_ = true, ends_ = world.tick() + uint64_t(seconds * kTicksPerSecond);
        world.after(self, seconds, ++turn_, kNoEntity);
        world.emit(Type::Signal, self.id, kNoEntity, "legend clock", {}, float(seconds));
    }
    void timer(World& world, Entity& self, int token, EntityId) override {
        if (!runs_ || token != turn_) return;
        runs_ = false;
        world.emit(Type::Signal, self.id, kNoEntity, "legend clock");
        if (const std::string what = self.fields.text("failTarget"); !what.empty()) world.activateByName(what, world.player());
    }
    void state(StateIo& io) override { io.io(runs_), io.io(turn_), io.io(ends_); }

    bool runs_ = false;
    int turn_ = 0;
    uint64_t ends_ = 0;
};

// idTarget_GameChallengeGameOver
class OverLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        world.emit(Type::Signal, self.id, kNoEntity, "legend over", {}, self.fields.boolean("failure") ? 0.0f : 1.0f);
    }
};

// idInfoPointOfInterest: off at first, and every activation switches it over.
class PlaceOfInterestLogic : public EntityLogic {
public:
    bool on() const { return on_; }

private:
    void activate(World& world, Entity& self, EntityId) override {
        on_ = !on_;
        world.emit(Type::Signal, self.id, kNoEntity, "legend place", {}, on_ ? 1.0f : 0.0f);
    }
    void state(StateIo& io) override { io.io(on_); }
    bool on_ = false;
};

// idLoot_ItemCase: a box of ammunition on a wall. Guess: each gives what is in it once.
class CaseLogic : public EntityLogic {
    void spawn(World& world, Entity& self) override { world.useClip(self); }
    const char* prompt(World&, const Entity&) override { return empty_ ? nullptr : "Take ammunition"; }
    void use(World& world, Entity& self, EntityId user) override {
        if (std::exchange(empty_, true)) return;
        if (const std::string s = self.fields.text("useSound"); !s.empty()) world.emit(Type::DoorSound, self.id, user, s);
        for (const Field* i : self.fields.list("caseContents"))
            world.emit(Type::ItemGiven, self.id, user, i->text("itemDecl"), {}, float(std::clamp(i->number("count", 1), 0.0, 1e6)));
    }
    void state(StateIo& io) override { io.io(empty_); }
    bool empty_ = false;
};

template <class T>
World::Factory make() {
    return [] { return std::make_unique<T>(); };
}

}  // namespace

bool isLegendMap(std::string_view map) {
    constexpr std::string_view kFolder = "game/online/", kEnd = "_coop";
    return map.size() > kFolder.size() + kEnd.size() && sameName(map.substr(0, kFolder.size()), kFolder) && sameName(map.substr(map.size() - kEnd.size()), kEnd);
}

void registerLegendClasses(World& w) {
    // It wants all players who are left in it at once. He is all of them.
    w.registerClass("idTrigger_Multiplayer", make<TriggerLogic>());
    w.registerClass("idTarget_BombTimer", make<ClockLogic>());
    w.registerClass("idTarget_GameChallengeGameOver", make<OverLogic>());
    w.registerClass("idInfoPointOfInterest", make<PlaceOfInterestLogic>());
    w.registerClass("idLoot_ItemCase", make<CaseLogic>());
}

bool legendPlaceOn(const Entity& e) {
    const auto* const p = dynamic_cast<const PlaceOfInterestLogic*>(e.logic.get());
    return p && p->on();
}

double legendClock(const World& world, const Entity& e) {
    const auto* const c = dynamic_cast<const ClockLogic*>(e.logic.get());
    return c ? c->left(world) : 0;
}

}  // namespace rage::game
