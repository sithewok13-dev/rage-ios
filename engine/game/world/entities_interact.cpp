// Things that the player uses by hand where he finds them: levers, and heaps with something in them.
#include <algorithm>
#include <map>

#include "engine/game/world/entities.h"
#include "engine/game/world/job_board.h"

namespace rage::game {
namespace {

using Type = Event::Type;

// idAnimatedInteractable. The only one there is, a lever, can be pulled down and not up again. Signal "use" tells whoever
// draws it.
class LeverLogic : public EntityLogic {
    bool ready(const Entity& self) const { return !used_ || !self.fields.text("offAnim").empty(); }
    const char* prompt(World&, const Entity& self) override { return ready(self) ? "Pull the lever" : nullptr; }
    void use(World& world, Entity& self, EntityId user) override {
        if (!ready(self)) return;
        used_ = true;
        world.emit(Type::Signal, self.id, user, "use", lowerName(self.fields.text("onAnim")));
        world.activateTargets(self, user);
    }
    void state(StateIo& io) override { io.io(used_); }
    void resumed(World& world, Entity& self) override {
        if (used_) world.emit(Type::Signal, self.id, kNoEntity, "used", lowerName(self.fields.text("onAnim")));
    }
    bool used_ = false;
};

// idProp_BreakableLoot: a heap that falls apart when it is searched. randomLootQuantity draws from randomLootPool.
class HeapLogic : public EntityLogic {
    bool open(World& world, const Entity& self) const {
        const std::string job = self.fields.text("inventoryDef.requiredJobDecl"), item = self.fields.text("inventoryDef.requiredInvDecl");
        if (!job.empty() && world.jobs().state(job) != JobState::Accepted) return false;
        return item.empty() || world.playerQuery().itemCount(item) > 0;
    }
    const char* prompt(World& world, const Entity& self) override { return open(world, self) ? "Search" : nullptr; }
    void use(World& world, Entity& self, EntityId user) override {
        if (!open(world, self)) return;
        const std::vector<std::string> pool = self.fields.names("inventoryDef.randomLootPool");
        const int most = pool.empty() ? 0 : int(clampf(float(self.fields.number("inventoryDef.randomLootQuantity", 1)), 0, 100));
        std::map<std::string, int> found;
        for (int i = 0; i < most; ++i) ++found[pool[std::min(pool.size() - 1, size_t(world.random(0, float(pool.size()))))]];
        for (const auto& [item, n] : found) world.emit(Type::ItemGiven, self.id, user, item, {}, float(n));
        if (const std::string s = self.fields.text("effectsDef.soundBreak"); !s.empty()) world.emit(Type::DoorSound, self.id, user, s);
        world.activateTargets(self, user);
        world.remove(self.id);
    }
};

// idProp_JobPosting. Signal "board" asks the host to show what is on it.
class BoardLogic : public EntityLogic {
    const char* prompt(World& world, const Entity& self) override { return jobsOnBoard(world, self).empty() ? nullptr : "Read the job board"; }
    void use(World& world, Entity& self, EntityId user) override {
        if (!jobsOnBoard(world, self).empty()) world.emit(Type::Signal, self.id, user, "board");
    }
};

class NothingLogic : public EntityLogic {};

// How far those in it see and hear. Some count only once they were made activatable.
class PerceptionLogic : public EntityLogic {
    void spawn(World& world, Entity& self) override {
        world.useClip(self);
        if (!self.fields.boolean("startEnabled", true)) self.activatable = false;
    }
};

}  // namespace

void registerInteractClasses(World& w) {
    w.registerClass("idAnimatedInteractable", [] { return std::make_unique<LeverLogic>(); });
    w.registerClass("idProp_BreakableLoot", [] { return std::make_unique<HeapLogic>(); });
    w.registerClass("idProp_JobPosting", [] { return std::make_unique<BoardLogic>(); });
    w.registerClass("idPerceptionVolume", [] { return std::make_unique<PerceptionLogic>(); });
    // What is on the player's glasses, and what others look at.
    for (const char* name : {"idVolume_PlayerViewEffect", "idInfo_Trigger_Facing_Target"})
        w.registerClass(name, [] { return std::make_unique<NothingLogic>(); });
}

}  // namespace rage::game
