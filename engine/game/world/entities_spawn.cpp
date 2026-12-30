// Classes that bring enemies into the level during play, with World::spawn, and what stands in their way.
#include "engine/game/world/entities_spawn.h"

#include <algorithm>

#include "engine/game/world/entities.h"

namespace rage::game {
namespace {

constexpr double kLook = 0.25;       // seconds between two looks at whether there is room
constexpr int kPatience = 48;        // looks, after which somebody in the way no longer counts
constexpr int kMostFighting = 12;    // guess: how many may fight at a time before the next has to wait
constexpr float kNotInFrontOf = 160; // units from the player that a safe spawn keeps
constexpr float kNotInSight = 590;   // the same where he could see it: 15 m, a guess
constexpr float kSameFloor = 100;    // units up or down

// A list of names, or an empty one that hides what is inherited.
Field listOf(const std::string& key, const std::vector<std::string>& names) {
    Field out;
    out.key = key, out.block = true;
    const auto add = [&](std::string k, std::string value) {
        Field& f = out.children.emplace_back();
        f.key = std::move(k), f.value = std::move(value);
    };
    add("num", std::to_string(names.size()));
    for (size_t i = 0; i < names.size(); ++i) add("item[" + std::to_string(i) + "]", names[i]), out.children.back().quoted = true;
    return out;
}

// The block at `path` of `root`, made if it is not there.
Field& blockAt(Field& root, std::string_view path) {
    root.block = true;
    Field* at = &root;
    while (!path.empty()) {
        const size_t dot = path.find('.');
        const std::string key(path.substr(0, dot));
        Field* next = at->child(key);
        if (!next) next = &at->children.emplace_back(), next->key = key, next->block = true;
        at = next;
        path = dot == std::string_view::npos ? std::string_view() : path.substr(dot + 1);
    }
    return *at;
}

void put(Field& root, std::string_view block, const std::string& key, const std::string& value) {
    Field& f = blockAt(root, block).children.emplace_back();
    f.key = key, f.value = value, f.quoted = true;
}

// idTarget_Spawn: each activation brings one more of those its targets name. `entityDefs` has the pattern for each
// name, a file of the map. No level writes a maxCount of 1, and many write 0, so 1 is what it is without:
// a spawner works once unless it says otherwise, and 0 has no limit.
class SpawnLogic : public EntityLogic {
public:
    EntityId last = kNoEntity;
    int made() const { return made_; }

    EntityId bring(World& world, Entity& self, Vec3 origin, const Axis& axis) {
        const std::vector<std::string> names = self.fields.names("targets");
        const std::vector<const Field*> defs = self.fields.list("entityDefs");
        if (defs.empty()) return kNoEntity;
        // Several names: one of them, by chance.
        const size_t n = names.empty() ? defs.size() : names.size();
        const size_t pick = n > 1 ? std::min(n - 1, size_t(world.random(0, float(n)))) : 0;
        const Field* def = names.empty() ? defs[pick] : nullptr;
        for (const Field* d : defs)
            if (!names.empty() && sameName(d->text("name"), names[pick])) def = d;
        const EntityId made = def ? world.spawn(def->text("text"), origin, axis, def->text("name"), changes(world, self, def->text("text"))) : kNoEntity;
        if (made != kNoEntity) last = made, ++made_;
        return made;
    }

private:
    void spawn(World&, Entity& self) override {
        const Field& f = self.fields;
        most_ = int(clampf(float(f.number("spawnEditable.maxCount", 1)), 0, 1e6f));
        // Thousands are milliseconds, the rest seconds.
        const auto span = [&](const char* key) {
            const double v = f.number(key);
            return v >= 100 ? v / 1000 : std::max(0.0, v);
        };
        const double a = span("spawnEditable.minSpawnInterval"), b = span("spawnEditable.maxSpawnInterval");
        shortest_ = std::min(a, b), longest_ = std::min(600.0, std::max(a, b));
        shortest_ = std::min(shortest_, longest_);
    }
    void activate(World& world, Entity& self, EntityId) override {
        if (most_ > 0 && made_ + waiting_ >= most_) return;
        if (waiting_ >= 8) return;
        if (++waiting_ == 1) looks_ = 0, look(world, self);
    }
    void timer(World& world, Entity& self, int, EntityId) override { look(world, self); }

    void look(World& world, Entity& self) {
        if (waiting_ <= 0) return;
        const bool early = world.tick() < next_;
        const Entity* at = &self;
        if (const std::string spot = self.fields.text("spawnEditable.spawnAt"); !spot.empty())
            if (const Entity* e = world.find(spot)) at = e;
        if (self.fields.list("entityDefs").empty()) return waiting_ = 0, void();
        if (!early && !roomAt(world, self, at->origin)) ++looks_;
        else if (!early) {
            const EntityId made = bring(world, self, at->origin, at->axis);
            --waiting_, looks_ = 0;
            if (made == kNoEntity) return waiting_ = 0, void();
            next_ = world.tick() + (longest_ > 0 ? ticksFor(world.random(float(shortest_), float(longest_))) : 0);
        }
        if (waiting_ > 0) world.after(self, kLook, 0, kNoEntity);
    }

    // Whether someone can appear there now.
    bool roomAt(World& world, const Entity& self, Vec3 at) const {
        int fighting = 0;
        bool blocked = false;
        const Aabb box{at + Vec3{-24, -24, 0}, at + Vec3{24, 24, 90}};
        for (const Entity& e : world.entities()) {
            if (!e.actor || !e.present() || e.actor->dead) continue;
            const Actor& a = *e.actor;
            fighting += a.kind == ActorKind::Ai && a.inCombat;
            blocked |= box.overlaps({a.box.min + e.origin, a.box.max + e.origin});
            blocked |= a.kind == ActorKind::Player && tooNear(world, self, e.origin, at);
        }
        return fighting < kMostFighting && (!blocked || looks_ >= kPatience);
    }

    // Nobody comes out of nothing beside the player. The levels ask for that with a flag. Where they do not, only who would
    // stand at his back waits: before his eyes it is a scene, whose script goes on at once, and from another floor he climbs up.
    static bool tooNear(const World& world, const Entity& self, Vec3 player, Vec3 at) {
        const float away = lengthSq(player - at);
        if (self.fields.boolean("spawnEditable.safeSpawnFlag")) return away < kNotInFrontOf * kNotInFrontOf || (away < kNotInSight * kNotInSight && world.playerSight(at) != World::Sight::None);
        return away < kNotInFrontOf * kNotInFrontOf && std::fabs(player.z - at.z) < kSameFloor && world.playerSight(at) == World::Sight::Aside;
    }

    // What this spawner wants different from the pattern.
    static Field changes(World& world, const Entity& self, const std::string& pattern) {
        Field over;
        over.block = true;
        static const Field none;
        const Field* s = self.fields.child("spawnEditable");
        if (!s || !s->block) s = &none;
        // The targets of a pattern, such as its patrol, are for those who ask for them.
        const std::vector<std::string> more = s->names("additionalTargets");
        const Field* def = world.decls().entityDef(pattern);
        std::vector<std::string> all;
        if (def && s->boolean("copyTargets")) all = def->names("edit.targets");
        all.insert(all.end(), more.begin(), more.end());
        over.children.push_back(listOf("targets", all));
        if (const std::string g = s->text("groupName"); !g.empty()) put(over, "aiEditable", "groupName", g);
        if (const std::string d = s->text("deathTrigger"); !d.empty()) put(over, "aiEditable.death", "trigger", d);
        if (const Field* a = s->child("actionScript"); a && a->block) blockAt(over, "aiEditable.spawnSettings").children.push_back(*a);
        if (const std::string c = s->text("combatHintClass"); !c.empty()) put(over, "aiEditable.behaviors", "combatHintClass", c);
        return over;
    }

    void state(StateIo& io) override {
        io.io(made_), io.io(waiting_), io.io(looks_), io.io(next_), io.io(last);
        if (io.reading() && (made_ < 0 || waiting_ < 0 || waiting_ > 8 || looks_ < 0)) io.fail();
    }

    int most_ = 1, made_ = 0, waiting_ = 0, looks_ = 0;
    double shortest_ = 0, longest_ = 0;
    uint64_t next_ = 0;
};

// idTarget_Spawn_Target only marks a place.
class SpotLogic : public EntityLogic {};

// idAASObstacle: a place that characters go round, while it is on. Path finding takes those that are present.
class PathObstacleLogic : public EntityLogic {
    void spawn(World&, Entity& self) override { self.hidden = !self.fields.boolean("startOn"); }
    void activate(World& world, Entity& self, EntityId) override { world.setHidden(self.id, !self.hidden); }
};

}  // namespace

EntityId lastSpawned(World& world, EntityId spawner) {
    const Entity* e = world.get(spawner);
    const SpawnLogic* s = e && e->active ? dynamic_cast<const SpawnLogic*>(e->logic.get()) : nullptr;
    return s && world.get(s->last) && world.get(s->last)->active ? s->last : kNoEntity;
}

EntityId spawnFrom(World& world, EntityId spawner, Vec3 origin, const Axis& axis) {
    Entity* e = world.get(spawner);
    SpawnLogic* s = e && e->active ? dynamic_cast<SpawnLogic*>(e->logic.get()) : nullptr;
    return s ? s->bring(world, *e, origin, axis) : kNoEntity;
}

int spawnedBy(World& world, EntityId spawner) {
    const Entity* e = world.get(spawner);
    const SpawnLogic* s = e && e->active ? dynamic_cast<const SpawnLogic*>(e->logic.get()) : nullptr;
    return s ? s->made() : 0;
}

void registerSpawnClasses(World& w) {
    w.registerClass("idTarget_Spawn", [] { return std::make_unique<SpawnLogic>(); });
    w.registerClass("idTarget_Spawn_Target", [] { return std::make_unique<SpotLogic>(); });
    w.registerClass("idAASObstacle", [] { return std::make_unique<PathObstacleLogic>(); });
}

}  // namespace rage::game
