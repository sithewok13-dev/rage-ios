#include "engine/game/world/encounters.h"

#include "engine/game/world/entities.h"

#include <algorithm>

namespace rage::game {
namespace {

// Times are in milliseconds, but a few were written in seconds.
float span(const Field& f, std::string_view path, float fallback) {
    const double v = f.number(path, -1);
    return v < 0 ? fallback : float(v < 100 ? v : v / 1000);
}

struct Condition {
    std::string type, op, target;
    int value = 0;
    bool once = true, met = false;

    bool holds(const World::GroupCount& n) const {
        const int have = type == "GROUP_MEMBERS_DEAD"      ? n.dead
                         : type == "GROUP_MEMBERS_ALIVE"   ? n.alive
                         : type == "HAS_ENEMY"             ? int(n.withEnemy > 0)  // yes or no, not a number
                         : type == "NUM_WITH_ENEMY"        ? n.withEnemy
                         : type == "NUM_WITH_PLAYER_ENEMY" ? n.withPlayer
                                                           : n.inCombat;
        return op == "TRIGGEROP_GREATER_THAN_EQUAL" ? have >= value
               : op == "TRIGGEROP_GREATER_THAN"     ? have > value
               : op == "TRIGGEROP_LESS_THAN_EQUAL"  ? have <= value
               : op == "TRIGGEROP_LESS_THAN"        ? have < value
                                                    : have == value;
    }
};

std::vector<Condition> conditions(const Field& f, std::string_view path) {
    std::vector<Condition> out;
    for (const Field* c : f.list(path))
        out.push_back({c->text("type"), c->text("op", "TRIGGEROP_EQUAL"), c->text("target"), int(c->number("value")),
                       c->boolean("triggerOnce", true), false});
    return out;
}

CombatOrders::Alert alertOf(const std::string& s) {
    return s == "COMBAT" ? CombatOrders::Alert::Combat : s == "SEARCH" ? CombatOrders::Alert::Search : CombatOrders::Alert::None;
}

CombatHint hintOf(const Entity& e) {
    CombatHint h;
    const Field& f = e.fields;
    const std::string kind = f.text("combatHintType"), only = f.text("hintClass");
    h.kind = kind == "COMBAT_HINT_ASSAULT_POINT"    ? CombatHint::Kind::Assault
             : kind == "COMBAT_HINT_FLANK_POINT"    ? CombatHint::Kind::Flank
             : kind == "COMBAT_HINT_GRENADE_POINT"  ? CombatHint::Kind::Grenade
             : kind == "COMBAT_HINT_RECHARGE_POINT" ? CombatHint::Kind::Recharge
                                                    : CombatHint::Kind::Defend;
    if (only.size() == 7 && only.compare(0, 6, "CLASS_") == 0) h.only = only[6];
    h.entity = e.id, h.origin = e.origin;
    h.radius = std::clamp(float(f.number("primitive.radius", h.radius)), 16.0f, 4096.0f);
    h.height = std::max(0.0f, float(f.number("primitive.height")));
    h.delay = span(f, "delay", 0);
    return h;
}

class GroupManagerLogic : public EntityLogic {
public:
    void setStage(std::string_view group, std::string_view stage) {
        for (Group& g : groups_) {
            if (!sameName(g.orders.group, group)) continue;
            for (size_t i = 0; i < g.stages.size(); ++i)
                if (sameName(g.stages[i].name, stage)) g.stage = i, g.current = false;
        }
        seen_ = ~0u;
    }
    const CombatOrders* orders(World& world, std::string_view group) {
        for (Group& g : groups_)
            if (sameName(g.orders.group, group)) return bring(world, g), &g.orders;
        return nullptr;
    }

private:
    struct Stage {
        std::string name, hints, fakeEnemy;
        StageType type = StageType::Default;
        std::vector<CombatRole> roles;
        std::vector<Condition> conditions, breach;
        bool stay = false;
    };
    struct Group {
        std::vector<Condition> conditions;
        std::vector<Stage> stages;
        size_t stage = 0;
        CombatOrders orders;
        bool current = false;
        uint32_t counted = ~0u;
        uint64_t looked = 0;
        int quiet = 0, fallen = 0;  // seconds since nobody is left, and how many had died
        int still = 0, lost = 0;    // the same, with some of them hidden
    };
    static constexpr int kQuiet = 8;   // longer than there is between two of a wave
    static constexpr int kStill = 20, kStillLong = 60;  // he looks about first, and may find the way himself

    void spawn(World& world, Entity& self) override {
        for (const Field* f : self.fields.list("groups")) {
            Group& g = groups_.emplace_back();
            CombatOrders& o = g.orders;
            o.group = f->text("groupName");
            g.conditions = conditions(*f, "triggers");
            for (const Field* s : f->list("combatStages")) g.stages.push_back(stageOf(*s));
            const double first = f->number("initialCombatStage");
            if (first > 0 && first < double(g.stages.size())) g.stage = size_t(first);
            o.maxFirers = int(f->number("maxSimultaneousFirers", -1));
            o.grenadeInterval = span(*f, "minGrenadeRethrowTime", 0);
            // 9999 stands for never, a number of rush units as high for always. Only small ones are taken here: what
            // the large ones do was not found out.
            const double units = f->number("nonGroupRushUnits", -1), time = f->number("groupRushTime", -1);
            o.rushUnits = units >= 0 && units <= 5 ? int(units) : -1;
            o.rushTime = time > 0 && time < 9999 ? float(time) : -1;
            o.noRageMembers = int(f->number("noRageMemberCount"));
            o.surround = f->boolean("goodWillSettings.surroundTrigger", true);
            o.perfectAim = f->boolean("goodWillSettings.perfectAim", true);
            o.coverFire = f->boolean("goodWillSettings.allFireFromCover", true);
            o.holdTrigger = f->boolean("goodWillSettings.maxHoldTrigger", true);
            o.searchHints = f->names("searchHintGroups");
            o.leader = f->text("leader");
            o.onSpawn = alertOf(f->text("spawnState.state"));
            o.together = alertOf(f->text("ownGroupAlertState.state"));
        }
        world.think(self, true);
    }
    static Stage stageOf(const Field& s) {
        Stage out;
        out.name = s.text("name"), out.hints = s.text("hintGroup"), out.fakeEnemy = s.text("fakeEnemy");
        const std::string type = s.text("stageType");
        out.type = type == "COMBAT_STAGE_FALLBACK"      ? StageType::Fallback
                   : type == "COMBAT_STAGE_RETREAT"     ? StageType::Retreat
                   : type == "COMBAT_STAGE_NO_GOODWILL" ? StageType::NoGoodwill
                                                        : StageType::Default;
        for (const std::string& r : s.names("rolePriorityList"))
            out.roles.push_back(r == "ROLE_ASSAULT"  ? CombatRole::Assault
                                : r == "ROLE_FLANK"  ? CombatRole::Flank
                                : r == "ROLE_CHARGE" ? CombatRole::Charge
                                                     : CombatRole::Defend);
        out.conditions = conditions(s, "stageTriggers"), out.breach = conditions(s, "assaultBreachRules");
        out.stay = s.boolean("stayInCombat");
        return out;
    }
    void tick(World& world, Entity&) override {
        if (world.tick() % kTicksPerSecond == 0)
            for (Group& g : groups_) fillUp(world, g), showRest(world, g);
        if (seen_ == world.groupVersion()) return;
        seen_ = world.groupVersion();
        for (Group& g : groups_) {
            const World::GroupCount n = world.countGroup(g.orders.group);
            check(world, g.conditions, n);
            if (g.stage < g.stages.size()) check(world, g.stages[g.stage].conditions, n);
        }
    }
    // A wave comes out of doors chosen by chance, and a door that is still busy with the last one lets nobody out. Then
    // the number that opens the way on would never be reached: whoever is missing comes later.
    static void fillUp(World& world, Group& g) {
        const World::GroupCount n = world.countGroup(g.orders.group);
        const Condition *last = nullptr, *next = nullptr;
        for (const Condition& c : g.conditions) {
            if (c.type != "GROUP_MEMBERS_DEAD" || c.op != "TRIGGEROP_GREATER_THAN_EQUAL") continue;
            if (c.value <= n.dead ? !last || c.value > last->value : !next || c.value < next->value) (c.value <= n.dead ? last : next) = &c;
        }
        const Entity* const wave = last && next && n.alive == 0 ? world.find(last->target) : nullptr;
        if (!wave || wave->className != "idTarget_Count_Random" || wave->targets.empty() || last->value + wave->fields.number("numToActivate", 1) < next->value || n.dead != g.fallen) {
            g.quiet = 0, g.fallen = n.dead;
            return;
        }
        if (++g.quiet < kQuiet) return;
        g.quiet = 0;
        world.activateByName(wave->targets[std::min(wave->targets.size() - 1, size_t(world.random(0, float(wave->targets.size()))))], world.player());
    }
    // Some of a group stand hidden until a trigger shows them, and that one sleeps until another has been crossed. Whoever
    // comes another way, down from a gallery say, crosses only the second. With the rest of the group dead, and the way
    // shut until more of them are, he would be shut in for good: then the hidden ones come all the same.
    static void showRest(World& world, Group& g) {
        const int dead = world.countGroup(g.orders.group).dead;
        int next = 0;
        for (const Condition& c : g.conditions)
            if (c.type == "GROUP_MEMBERS_DEAD" && c.op == "TRIGGEROP_GREATER_THAN_EQUAL" && c.value > dead && (next == 0 || c.value < next)) next = c.value;
        std::vector<const Entity*> hidden;
        bool alone = dead > 0 && next > 0;
        if (alone)
            for (const Entity& e : world.entities()) {
                if (!e.active || !e.actor || e.actor->dead || !sameName(e.actor->group, g.orders.group)) continue;
                if (!e.hidden) alone = false;
                hidden.push_back(&e);
            }
        if (!alone || dead + int(hidden.size()) < next || dead != g.lost) {
            g.still = 0, g.lost = dead;
            return;
        }
        if (++g.still % kStill != 0) return;
        std::vector<EntityId> shows;
        for (const Entity& e : world.entities())
            if (e.active && e.className == "idTarget_Show" && std::any_of(hidden.begin(), hidden.end(), [&](const Entity* h) { return aims(e, *h); }) && passedBy(world, e, g.still >= kStillLong)) shows.push_back(e.id);
        for (EntityId id : shows) world.activate(id, world.player());
    }
    static bool aims(const Entity& e, const Entity& at) {
        return std::any_of(e.targets.begin(), e.targets.end(), [&](const std::string& t) { return sameName(t, at.name); });
    }
    // Whether what sets this off, over any number of relays, is a trigger that still sleeps, and none that could be walked into.
    // Later also one that has been woken since: he may have leapt over it.
    static bool passedBy(const World& world, const Entity& target, bool woken) {
        std::vector<const Entity*> from{&target};
        bool asleep = false;
        for (size_t i = 0; i < from.size(); ++i)
            for (const Entity& e : world.entities()) {
                if (!e.active || !aims(e, *from[i]) || std::find(from.begin(), from.end(), &e) != from.end()) continue;
                if (const auto* t = dynamic_cast<const TriggerLogic*>(e.logic.get())) {
                    const bool leapt = woken && t->awake() && e.fields.boolean("triggerFirst");
                    if (t->awake() && !leapt) return false;
                    asleep |= t->asleep() || leapt;
                } else {
                    from.push_back(&e);
                }
            }
        return asleep;
    }
    // The bytes are those of the first version: the stage, then what each condition has fired.
    void state(StateIo& io) override {
        for (Group& g : groups_) {
            uint32_t stage = uint32_t(g.stage);
            io.io(stage);
            if (stage > g.stages.size()) return io.fail();
            if (g.stage != stage) g.stage = stage, g.current = false;
            for (Condition& c : g.conditions) io.io(c.met);
            for (Stage& s : g.stages)
                for (Condition& c : s.conditions) io.io(c.met);
        }
    }
    static void check(World& world, std::vector<Condition>& list, const World::GroupCount& n) {
        for (Condition& c : list) {
            const bool met = c.holds(n);
            if (met && !c.met) world.activateByName(c.target, world.player());
            c.met = met || (c.met && c.once);
        }
    }

    // Fills in what the stage says, and looks again now and then which of the hints are there: they come and go with
    // layers, and may be bound to something that moves.
    void bring(World& world, Group& g) {
        CombatOrders& o = g.orders;
        const Stage* s = g.stage < g.stages.size() ? &g.stages[g.stage] : nullptr;
        const uint64_t now = world.tick() / kTicksPerSecond + 1;
        if (!g.current || now != g.looked) {
            std::vector<CombatHint> hints;
            const Entity* list = s && !s->hints.empty() ? world.find(s->hints) : nullptr;
            if (list)
                for (const std::string& name : list->targets)
                    if (const Entity* e = world.find(name); e && e->className == "idAICombatHint") hints.push_back(hintOf(*e));
            const bool same = hints.size() == o.hints.size() &&
                              std::equal(hints.begin(), hints.end(), o.hints.begin(), [](const CombatHint& a, const CombatHint& b) {
                                  return a.entity == b.entity && length(a.origin - b.origin) < 16;
                              });
            if (!g.current || !same) {
                ++o.version;
                o.hints = std::move(hints);
                o.stage = s ? s->name : std::string(), o.type = s ? s->type : StageType::Default;
                o.roles = s ? s->roles : std::vector<CombatRole>();
                o.fakeEnemy = s ? s->fakeEnemy : std::string(), o.stayInCombat = s && s->stay;
                g.counted = ~0u;
            }
            g.current = true, g.looked = now;
        }
        if (g.counted == world.groupVersion()) return;
        g.counted = world.groupVersion();
        const World::GroupCount n = world.countGroup(o.group);
        o.breached = s && std::any_of(s->breach.begin(), s->breach.end(), [&](const Condition& c) { return c.holds(n); });
    }

    std::vector<Group> groups_;
    uint32_t seen_ = ~0u;
};

// idTarget_SetGroupCombatStage
class SetCombatStageLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        const float wait = span(self.fields, "delay", 0);
        if (wait > 0)
            world.after(self, wait, 0, activator);
        else
            go(world, self);
    }
    void timer(World& world, Entity& self, int, EntityId) override { go(world, self); }
    static void go(World& world, const Entity& self) {
        const std::string group = self.fields.text("groupName"), stage = self.fields.text("combatStage");
        for (const Entity& e : world.entities())
            if (auto* m = e.active ? dynamic_cast<GroupManagerLogic*>(e.logic.get()) : nullptr) m->setStage(group, stage);
    }
};

// idTarget_GroupExpression: asks once, each time it is activated, and sets off the target of everything that is so.
class GroupExpressionLogic : public EntityLogic {
    void spawn(World&, Entity& self) override { list_ = conditions(self.fields, "expressions"); }
    void activate(World& world, Entity& self, EntityId activator) override {
        const World::GroupCount n = world.countGroup(self.fields.text("groupName"));
        for (const Condition& c : list_)
            if (c.holds(n)) world.activateByName(c.target, activator);
    }
    std::vector<Condition> list_;
};

template <class T>
World::Factory make() {
    return [] { return std::make_unique<T>(); };
}

}  // namespace

const CombatOrders* EncounterBoard::orders(World& world, std::string_view group) {
    if (group.empty()) return nullptr;
    if (const uint64_t now = world.tick() / 30; now != looked_) {
        looked_ = now;
        managers_.clear();
        for (const Entity& e : world.entities())
            if (e.active && dynamic_cast<GroupManagerLogic*>(e.logic.get())) managers_.push_back(e.id);
    }
    const CombatOrders* found = nullptr;
    for (const EntityId id : managers_) {
        Entity* e = world.get(id);
        auto* m = e && e->active ? dynamic_cast<GroupManagerLogic*>(e->logic.get()) : nullptr;
        // A group can be listed twice, once only to count: the one with stages says more.
        if (const CombatOrders* o = m ? m->orders(world, group) : nullptr)
            if (!found || (found->hints.empty() && found->roles.empty())) found = o;
    }
    return found;
}

// Also idTarget_SetGroupCombatStage and idTarget_GroupExpression.
void registerEncounterClasses(World& world) {
    world.registerClass("idEncounterGroupMgr", make<GroupManagerLogic>());
    world.registerClass("idTarget_SetGroupCombatStage", make<SetCombatStageLogic>());
    world.registerClass("idTarget_GroupExpression", make<GroupExpressionLogic>());
}

}  // namespace rage::game
