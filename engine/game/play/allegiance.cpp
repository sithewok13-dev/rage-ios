#include "engine/game/play/allegiance.h"

namespace rage::game {
namespace {

// Tells of each of its targets, or of itself when it is not about anybody.
class SignalLogic : public EntityLogic {
public:
    explicit SignalLogic(const char* what) : what_(what) {}
    void activate(World& world, Entity& self, EntityId) override { world.emit(Event::Type::Signal, self.id, kNoEntity, what_); }

private:
    const char* what_;
};

class AiEventLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        world.emit(Event::Type::Signal, self.id, activator, "aiEvent", self.fields.text("eventType"), std::max(0.0f, float(self.fields.number("eventRadius", 1024))));
    }
};

class GroupMessageLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        if (self.fields.text("message", "AIGROUPMSG_ADD_ENEMY") == "AIGROUPMSG_ADD_ENEMY")
            world.emit(Event::Type::Signal, self.id, activator, "groupMessage", self.fields.text("groupName"));
    }
};

class SpotLogic : public EntityLogic {};

}  // namespace

void Allegiance::classes(World& world) {
    world.registerClass("idTarget_SwapFaction", [] { return std::make_unique<SignalLogic>("swapFaction"); });
    world.registerClass("idTarget_ClearFakeEnemy", [] { return std::make_unique<SignalLogic>("clearFakeEnemy"); });
    world.registerClass("idTarget_FakeEnemy", [] { return std::make_unique<SpotLogic>(); });
    world.registerClass("idTarget_AIEvent", [] { return std::make_unique<AiEventLogic>(); });
    world.registerClass("idTarget_GroupMessage", [] { return std::make_unique<GroupMessageLogic>(); });
}

void Allegiance::event(World& world, const Event& e) {
    if (e.type != Event::Type::Signal || (e.text != "swapFaction" && e.text != "clearFakeEnemy")) return;
    const Entity* self = world.get(e.entity);
    if (!self) return;
    for (const std::string& name : self->targets) {
        const Entity* who = world.find(name);
        if (!who || !who->actor) continue;
        if (e.text == "clearFakeEnemy") {
            cleared_[who->id] = stages_[who->id];
        } else {
            const Field* to = self->fields.find("targetFaction");
            Field as;
            if (to) as.children.push_back(*to), as.children.back().key = "faction";
            if (!as.text("faction.myFaction").empty()) swap(who->id, Factions::sideOf(as));
        }
    }
}

const Side& Allegiance::side(World& world, EntityId who) {
    if (const auto it = swapped_.find(who); it != swapped_.end()) return it->second;
    if (const auto it = sides_.find(who); it != sides_.end()) return it->second;
    static const Side nobody{"faction/neutral", {}};
    const Entity* e = world.get(who);
    if (!e) return nobody;
    const bool ours = who == world.player() || (e->actor && (e->actor->kind == ActorKind::Player || e->actor->kind == ActorKind::PlayerVehicle));
    return sides_[who] = ours ? Factions::player() : Factions::sideOf(e->fields);
}

void Allegiance::swap(EntityId who, const Side& to) {
    if (who == kNoEntity || to.faction.empty()) return;
    swapped_[who] = to;
    ++version_;
}

std::optional<Vec3> Allegiance::fakeEnemy(World& world, EntityId who, const CombatOrders* orders) {
    if (!orders) return {};
    stages_[who] = orders->stage;
    if (orders->fakeEnemy.empty()) return {};
    if (const auto it = cleared_.find(who); it != cleared_.end()) {
        if (it->second == orders->stage) return {};
        cleared_.erase(it);  // a new stage, a new order
    }
    const Entity* spot = world.find(orders->fakeEnemy);
    if (!spot) return {};
    // One that says whom it stands for is only fired at by their enemies.
    if (!spot->fields.text("faction.myFaction").empty() && factions_.friends(side(world, who), Factions::sideOf(spot->fields))) return {};
    return spot->origin;
}

void Allegiance::state(StateIo& io) {
    auto attitudes = [&](Side& s) {
        io.io(s.faction);
        const size_t n = io.count(s.own.size(), 5);
        if (io.reading()) s.own.assign(n, {});
        for (auto& [other, what] : s.own) {
            int8_t v = int8_t(what);
            io.io(other), io.io(v);
            if (v < int8_t(Attitude::Hate) || v > int8_t(Attitude::Love)) return io.fail();
            what = Attitude(v);
        }
    };
    auto table = [&](auto& map, auto&& value) {
        const size_t n = io.count(map.size(), 8);
        if (!io.reading()) {
            for (auto& [id, v] : map) {
                EntityId key = id;
                io.io(key), value(v);
            }
            return;
        }
        std::remove_reference_t<decltype(map)> got;
        for (size_t i = 0; i < n && !io.failed(); ++i) {
            EntityId key = kNoEntity;
            io.io(key), value(got[key]);
        }
        if (!io.failed()) map = std::move(got);
    };
    table(swapped_, attitudes);
    table(cleared_, [&](std::string& s) { io.io(s); });
    if (io.reading()) ++version_;
}

}  // namespace rage::game
