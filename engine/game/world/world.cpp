#include "engine/game/world/world.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "engine/formats/level.h"
#include "engine/game/world/contest.h"
#include "engine/game/world/legend.h"
#include "engine/game/world/script_machine.h"

namespace rage::game {
namespace {

// Activations handled in one step before the rest waits for the next, and how many may wait. Only a
// level with a loop of relays gets there.
constexpr size_t kMaxDeliveries = 20000;
constexpr size_t kMaxQueue = 60000;
constexpr int kMaxBindDepth = 32;
// Limits on a saved state, far above what play reaches.
constexpr int32_t kMaxBuried = 1 << 20;
constexpr size_t kMaxEvents = 60000;
constexpr uint16_t kStateVersion = 4;  // 1 had no entities made during play, 2 did not know of the dead that are gone, 3 of events. Written only if there are some
constexpr size_t kMaxMade = 4096;
constexpr size_t kMaxEntities = 1u << 20;
constexpr uint64_t kMaxTick = 1ull << 40;
constexpr uint64_t kMaxDraws = 1u << 28;  // about a second to run through
constexpr uint64_t kFreshSeed = 1u << 22;  // after so many the next numbers begin anew, so that a save has no more than these to run through
const Aabb kPlayerBox{{-16, -16, 0}, {16, 16, 96}};

Axis axisFrom(const LevelEntity& e) {
    const auto& a = e.axis;
    return {{a[0][0], a[0][1], a[0][2]}, {a[1][0], a[1][1], a[1][2]}, {a[2][0], a[2][1], a[2][2]}};
}

Aabb moved(const Aabb& b, Vec3 by) { return {b.min + by, b.max + by}; }

void axisState(StateIo& io, Axis& a) { io.io(a.x), io.io(a.y), io.io(a.z); }

void fieldState(StateIo& io, Field& f, int depth = 0) {
    if (depth > 64) return io.fail();
    io.io(f.key), io.io(f.type), io.io(f.value), io.io(f.quoted), io.io(f.block), io.io(f.replaces);
    f.children.resize(io.count(f.children.size(), 19));
    for (Field& c : f.children) fieldState(io, c, depth + 1);
}

}  // namespace

uint64_t ticksFor(double seconds) {
    if (!(seconds > 0)) return 1;
    // The small allowance keeps 0.1 s, stored as 0.1000000015, at 6 steps.
    return uint64_t(std::max(1.0, std::ceil(std::min(seconds, 1e9) * kTicksPerSecond - 1e-3)));
}

Axis Axis::fromAngles(float pitch, float yaw, float roll) {
    const float cp = std::cos(radians(pitch)), sp = std::sin(radians(pitch));
    const float cy = std::cos(radians(yaw)), sy = std::sin(radians(yaw));
    const float cr = std::cos(radians(roll)), sr = std::sin(radians(roll));
    const Axis aroundZ{{cy, sy, 0}, {-sy, cy, 0}, {0, 0, 1}};
    const Axis aroundY{{cp, 0, -sp}, {0, 1, 0}, {sp, 0, cp}};
    const Axis aroundX{{1, 0, 0}, {0, cr, sr}, {0, -sr, cr}};
    return aroundZ * (aroundY * aroundX);
}

Axis operator*(const Axis& parent, const Axis& child) {
    return {parent.toWorld(child.x), parent.toWorld(child.y), parent.toWorld(child.z)};
}

Aabb ClipVolume::bounds(Vec3 origin, const Axis& axis) const {
    Aabb out;
    for (const Convex& c : pieces) {
        if (!c.bounds.valid()) continue;
        for (int i = 0; i < 8; ++i)
            out.add(origin + axis.toWorld({i & 1 ? c.bounds.max.x : c.bounds.min.x, i & 2 ? c.bounds.max.y : c.bounds.min.y,
                                           i & 4 ? c.bounds.max.z : c.bounds.min.z}));
    }
    return out;
}

bool ClipVolume::touches(Vec3 origin, const Axis& axis, const Aabb& box) const {
    // Work in the volume's space: the box becomes a centre and three half-axes.
    const Vec3 center = axis.toLocal(box.center() - origin), e = box.extent();
    const Vec3 half[3] = {axis.toLocal({e.x, 0, 0}), axis.toLocal({0, e.y, 0}), axis.toLocal({0, 0, e.z})};
    auto outside = [&](Vec3 n, float d) {
        const float reach = std::fabs(dot(n, half[0])) + std::fabs(dot(n, half[1])) + std::fabs(dot(n, half[2]));
        return dot(n, center) + d > reach;
    };
    for (const Convex& c : pieces) {
        if (!c.bounds.valid()) continue;
        bool hit = true;
        for (int i = 0; i < 3 && hit; ++i) {
            Vec3 n;
            n[i] = 1;
            hit = !outside(n, -c.bounds.max[i]) && !outside(-n, c.bounds.min[i]);
        }
        for (size_t i = 0; i < c.planes.size() && hit; ++i) hit = !outside(c.planes[i].n, c.planes[i].d);
        if (hit) return true;
    }
    return false;
}

bool ClipVolume::crosses(Vec3 origin, const Axis& axis, Vec3 a, Vec3 b) const {
    const Vec3 from = axis.toLocal(a - origin), way = axis.toLocal(b - a);
    for (const Convex& c : pieces) {
        if (!c.bounds.valid()) continue;
        float in = 0, out = 1;
        const auto cut = [&](Vec3 n, float d) {  // keeps what is behind the plane
            const float at = dot(n, from) + d, speed = dot(n, way);
            if (std::fabs(speed) < 1e-9f) {
                if (at > 0) out = -1;
            } else if (speed > 0) {
                out = std::min(out, -at / speed);
            } else {
                in = std::max(in, -at / speed);
            }
        };
        for (int i = 0; i < 3; ++i) {
            Vec3 n;
            n[i] = 1;
            cut(n, -c.bounds.max[i]), cut(-n, c.bounds.min[i]);
        }
        for (const Plane& p : c.planes) cut(p.n, p.d);
        if (in <= out) return true;
    }
    return false;
}

const char* eventName(Event::Type t) {
    static const char* const names[] = {
        "Activated", "Unhandled", "Shown", "Hidden", "Removed", "Spawned", "Teleported", "Damaged", "Died",
        "JobChanged", "JobReward", "NoteGiven", "NoteRemoved", "LayerOn", "LayerOff", "LayersPending", "SoundStart",
        "SoundStop", "DoorSound", "MoveStarted", "MoveDone", "ScriptCall", "ScriptTrigger", "LevelTransition",
        "CinematicStarted", "ItemGiven", "GameStateSet", "ZiplineUsed", "Signal"};
    static_assert(sizeof(names) / sizeof(names[0]) == size_t(Event::Type::Signal) + 1);
    return size_t(t) < sizeof(names) / sizeof(names[0]) ? names[size_t(t)] : "?";
}

World::World(DeclLibrary& decls, JobLog& jobs) : decls_(decls), jobs_(jobs) {
    registerMissionClasses(*this);
    registerScriptObjects(*this);
    registerEffectClasses(*this);
    registerSpawnClasses(*this);
    registerContestClasses(*this);
    registerLegendClasses(*this);
    registerWellClasses(*this);
    registerInteractClasses(*this);
    registerRcBaseClasses(*this);
    registerEncounterClasses(*this);
    registerRegimeClasses(*this);
    registerCommonClasses(*this);
    registerSubwayTownClasses(*this);
    registerResistanceClasses(*this);
    registerMutantCaveClasses(*this);
}

// Whether an event matters to whoever loads before anybody has dealt with it: a reward would never be given. The others
// are for the ears and eyes, or show in the entities themselves.
static bool outlasts(Event::Type t) {
    switch (t) {
    case Event::Type::Died:
    case Event::Type::JobChanged:
    case Event::Type::JobReward:
    case Event::Type::NoteGiven:
    case Event::Type::NoteRemoved:
    case Event::Type::ScriptCall:
    case Event::Type::LevelTransition:
    case Event::Type::CinematicStarted:
    case Event::Type::ItemGiven:
    case Event::Type::GameStateSet:
    case Event::Type::Signal: return true;
    default: return false;
    }
}

// What saveState() writes, taken apart.
struct World::SavedState {
    uint32_t seed = 1;
    uint64_t level = 0, draws = 0, tick = 0, order = 0;
    std::set<std::string> layers, nextLayers;
    std::vector<EntityId> removed;  // sorted
    std::vector<std::pair<EntityId, std::vector<uint8_t>>> changed;
    std::optional<std::vector<uint8_t>> player;
    struct SavedMade {
        bool removed = false;  // then there is nothing else; it only keeps the others' ids
        Made from;
        std::vector<uint8_t> bytes;
    };
    std::vector<SavedMade> made;
    std::vector<EntityId> thinkers;
    struct SavedTimer {
        uint64_t tick, order;
        EntityId entity;
        int token;
        EntityId activator;
    };
    std::vector<SavedTimer> timers;
    std::vector<std::pair<EntityId, EntityId>> queue;
    std::vector<std::pair<std::string, int32_t>> buried;
    std::vector<Event> events;  // that nobody has dealt with yet

    bool state(StateIo& io, size_t entities);
    bool wasThere(const Entity& e) const {
        return !std::binary_search(removed.begin(), removed.end(), e.id) &&
               (e.layers.empty() || std::any_of(e.layers.begin(), e.layers.end(), [&](const std::string& l) { return layers.count(lowerName(l)); }));
    }
};

// `entities` counts the ones of the level file; the player's id follows.
bool World::SavedState::state(StateIo& io, size_t entities) {
    uint16_t version = io.reading() || !events.empty() ? kStateVersion : 3;
    io.io(version);
    if (version < 1 || version > kStateVersion) io.fail();
    io.io(level), io.io(seed), io.io(draws), io.io(tick), io.io(order);
    if (tick > kMaxTick || order > kMaxTick) io.fail();
    // Saves have been written with more than that, by a level that never stopped asking. They are good but for the numbers to come.
    if (draws > kMaxDraws) draws = 0;
    io.io(layers), io.io(nextLayers);
    auto id = [&](EntityId& e) {  // of a level entity
        io.io(e);
        if (e < 0 || size_t(e) >= entities) io.fail();
    };
    auto anyId = [&](EntityId& e) {  // also the player, one made during play or none
        io.io(e);
        if (e < kNoEntity || (e > 0 && size_t(e) > entities + made.size())) io.fail();
    };
    auto someId = [&](EntityId& e) {
        anyId(e);
        if (e == kNoEntity) io.fail();
    };
    removed.resize(io.count(removed.size(), 4));
    for (EntityId& e : removed) id(e);
    if (!std::is_sorted(removed.begin(), removed.end())) io.fail();
    changed.resize(io.count(changed.size(), 8));
    for (auto& [e, bytes] : changed) id(e), io.io(bytes);
    bool there = player.has_value();
    io.io(there);
    if (there) {
        if (!player) player.emplace();
        io.io(*player);
    }
    if (version >= 2) {
        made.resize(io.count(made.size(), 1));
        if (made.size() > kMaxMade) io.fail();
        for (SavedMade& m : made) {
            io.io(m.removed);
            if (m.removed || io.failed()) continue;
            io.io(m.from.def), io.io(m.from.name), fieldState(io, m.from.over), io.io(m.from.origin), axisState(io, m.from.axis), io.io(m.bytes);
        }
    }
    thinkers.resize(io.count(thinkers.size(), 4));
    for (EntityId& e : thinkers) someId(e);
    timers.resize(io.count(timers.size(), 28));
    for (SavedTimer& t : timers) io.io(t.tick), io.io(t.order), someId(t.entity), io.io(t.token), anyId(t.activator);
    queue.resize(io.count(queue.size(), 8));
    for (auto& [target, activator] : queue) anyId(target), anyId(activator);
    if (version >= 3) {
        buried.resize(io.count(buried.size(), 5));
        for (auto& [group, n] : buried) {
            io.io(group), io.io(n);
            if (n < 0 || n > kMaxBuried) io.fail();
        }
    }
    if (version >= 4) {
        events.resize(io.count(events.size(), 29));
        for (Event& e : events) {
            io.enumeration(e.type, Event::Type::Signal);
            io.io(e.tick), anyId(e.entity), anyId(e.other), io.io(e.text), io.io(e.text2), io.io(e.value);
        }
        if (events.size() > kMaxEvents) io.fail();
    }
    if (queue.size() > kMaxQueue || (io.reading() && io.left())) io.fail();
    return !io.failed();
}

void World::entityState(StateIo& io, Entity& e) {
    io.io(e.hidden), io.io(e.origin), io.io(e.axis.x), io.io(e.axis.y), io.io(e.axis.z);
    io.io(e.bindParent);
    if (e.bindParent != kNoEntity) io.io(e.bindOrigin), io.io(e.bindAxis.x), io.io(e.bindAxis.y), io.io(e.bindAxis.z), io.io(e.bindTurns);
    bool actor = e.actor.has_value();
    io.io(actor);
    if (io.reading() && actor != e.actor.has_value()) return io.fail();  // its class changed
    if (e.actor) {
        Actor& a = *e.actor;
        io.enumeration(a.kind, ActorKind::OtherVehicle);
        io.io(a.box.min), io.io(a.box.max), io.io(a.health), io.io(a.maxHealth), io.io(a.dead), io.io(a.inCombat), io.io(a.group);
    }
    // One that was saved when its class or script had no behaviour yet starts with that as it is. Then nothing is left but
    // the flags below, less than the behaviour itself would have written.
    const auto had = [&](auto& behaviour) {
        if (!io.reading() || io.left() > (e.actor ? 3 : 2)) return true;
        StateIo own;
        behaviour.state(own);
        return own.bytes().size() < io.left();
    };
    if (e.logic && had(*e.logic)) e.logic->state(io);
    if (e.script && had(*e.script)) e.script->state(io);
    if (!io.reading() || io.left()) io.io(e.activatable);
    // Of an actor in an older save only the second is there.
    if (!io.reading() || io.left() > (e.actor ? 1 : 0)) io.io(e.touchable);
    if (e.actor && (!io.reading() || io.left())) io.io(e.actor->unhurt);
    if (io.reading()) e.loose = false;
    if (io.reading() ? io.left() > 0 : e.loose) io.io(e.loose);  // seldom, so that the others are as they were
}

uint64_t World::levelHash() const {
    uint64_t h = hashBytes(map_.data(), map_.size());
    for (size_t i = 0; i < mapEntities_; ++i) {
        const Entity& e = entities_[i];
        h = hashBytes(e.name.c_str(), e.name.size() + 1, h);
        h = hashBytes(e.className.c_str(), e.className.size() + 1, h);
    }
    return h;
}

std::vector<uint8_t> World::saveState() const {
    StateIo one;
    auto bytesOf = [&one](const Entity& e) -> const std::vector<uint8_t>& {
        one.bytes().clear();
        entityState(one, const_cast<Entity&>(e));  // writing changes nothing
        return one.bytes();
    };
    SavedState s;
    s.seed = options_.seed;
    s.level = levelHash();
    s.draws = draws_, s.tick = tick_, s.order = order_;
    s.layers = layers_, s.nextLayers = nextLayers_;
    for (size_t i = 0; i < mapEntities_; ++i) {
        const Entity& e = entities_[i];
        if (e.removed) s.removed.push_back(e.id);
        if (!e.active) continue;
        const std::vector<uint8_t>& bytes = bytesOf(e);
        if (hashBytes(bytes.data(), bytes.size()) != e.fresh) s.changed.emplace_back(e.id, bytes);
    }
    if (player_ != kNoEntity) s.player = bytesOf(entities_[size_t(player_)]);
    for (size_t k = 0; k < made_.size(); ++k) {
        const Entity& e = entities_[mapEntities_ + 1 + k];
        SavedState::SavedMade& m = s.made.emplace_back();
        m.removed = !e.active;
        if (e.active) m.from = made_[k], m.bytes = bytesOf(e);
    }
    for (EntityId id : thinkers_)
        if (entities_[size_t(id)].active && entities_[size_t(id)].thinking) s.thinkers.push_back(id);
    for (auto timers = timers_; !timers.empty(); timers.pop()) {
        const Timer& t = timers.top();
        const Entity& e = entities_[size_t(t.entity)];
        if (e.active && e.life == t.life) s.timers.push_back({t.tick, t.order, t.entity, t.token, t.activator});
    }
    for (const Activation& a : queue_) s.queue.emplace_back(a.target, a.activator);
    s.buried.assign(buried_.begin(), buried_.end());
    for (size_t i = 0; i < events_.size() && s.events.size() < kMaxEvents; ++i)
        if (outlasts(events_[i].type) && (i < repeated_.first || i >= repeated_.second)) s.events.push_back(events_[i]);
    StateIo io;
    s.state(io, mapEntities_);
    return std::move(io.bytes());
}

// Puts the saved state on a level that begin() has set up with it.
bool World::restore(const SavedState& saved, std::string& problem) {
    const bool resume = options_.resume;
    if (resume && saved.player) {
        const Entity* p = get(player_);
        if (!p) return problem = "the player is missing", false;
    }
    std::vector<char> kept(entities_.size(), 0);
    for (size_t i = 0; i < mapEntities_; ++i) kept[i] = entities_[i].active && saved.wasThere(entities_[i]);
    if (resume && player_ != kNoEntity) kept[size_t(player_)] = 1;
    for (size_t k = 0; k < saved.made.size(); ++k) kept[mapEntities_ + 1 + k] = entities_[mapEntities_ + 1 + k].active;

    // Take back what start() did for those that go on instead.
    events_.erase(std::remove_if(events_.begin(), events_.end(), [&](const Event& e) { return e.entity >= 0 && kept[size_t(e.entity)]; }),
                  events_.end());
    decltype(timers_) timers;
    for (; !timers_.empty(); timers_.pop())
        if (!kept[size_t(timers_.top().entity)]) timers.push(timers_.top());
    for (const SavedState::SavedTimer& t : saved.timers)
        if (kept[size_t(t.entity)]) timers.push({t.tick, t.order, t.entity, entities_[size_t(t.entity)].life, t.token, t.activator});
    timers_ = std::move(timers);
    std::vector<EntityId> thinkers;
    for (EntityId id : saved.thinkers)
        if (kept[size_t(id)]) thinkers.push_back(id);
    for (EntityId id : thinkers_)
        // The level itself goes on too if it had nothing to run yet when this was saved.
        if (!kept[size_t(id)] || (entities_[size_t(id)].className == "idWorldspawn" && std::find(thinkers.begin(), thinkers.end(), id) == thinkers.end())) thinkers.push_back(id);
    for (EntityId id : thinkers_) entities_[size_t(id)].thinking = false;
    for (EntityId id : thinkers) entities_[size_t(id)].thinking = true;
    thinkers_ = std::move(thinkers);
    if (resume) queue_.clear();  // otherwise it holds what start() noticed about the time away
    for (const auto& [target, activator] : saved.queue)
        if (target >= 0 && size_t(target) < entities_.size() && kept[size_t(target)]) queue_.push_back({target, activator});

    auto apply = [&](Entity& e, const std::vector<uint8_t>& bytes) {
        detach(e);
        StateIo io(bytes);
        entityState(io, e);
        if (io.failed() || io.left()) return false;
        return e.bindParent == kNoEntity || (e.bindParent >= 0 && size_t(e.bindParent) < entities_.size() && e.bindParent != e.id);
    };
    for (const auto& [id, bytes] : saved.changed)
        if (kept[size_t(id)] && !apply(entities_[size_t(id)], bytes))
            return problem = "the saved state of " + entities_[size_t(id)].name + " is not usable", false;
    if (resume && saved.player && !apply(entities_[size_t(player_)], *saved.player))
        return problem = "the saved state of the player is not usable", false;
    for (size_t k = 0; k < saved.made.size(); ++k)
        if (Entity& e = entities_[mapEntities_ + 1 + k]; e.active && !apply(e, saved.made[k].bytes))
            return problem = "the saved state of " + e.name + " is not usable", false;
    // Parents again, now that all of them are known.
    std::vector<EntityId> again;
    for (const auto& change : saved.changed)
        if (kept[size_t(change.first)]) again.push_back(change.first);
    if (resume && saved.player) again.push_back(player_);
    for (size_t k = 0; k < saved.made.size(); ++k)
        if (kept[mapEntities_ + 1 + k]) again.push_back(EntityId(mapEntities_ + 1 + k));
    for (EntityId id : again) {
        Entity& e = entities_[size_t(id)];
        Entity* p = get(e.bindParent);
        if (p && p->active)
            p->children.push_back(id);
        else
            e.bindParent = kNoEntity;
    }
    for (EntityId id : again) {
        int depth = 0;
        for (const Entity* p = get(id); p; p = get(p->bindParent))
            if (++depth > kMaxBindDepth) return problem = "entities are bound in a circle", false;
        Entity& e = entities_[size_t(id)];
        if (e.clip) e.clipBounds = e.clip->bounds(e.origin, e.axis);
    }

    buried_.clear();
    for (const auto& [group, n] : saved.buried) buried_[group] = n;
    rng_.seed(saved.seed);
    rng_.discard(saved.draws);
    options_.seed = saved.seed;
    draws_ = saved.draws;
    order_ = std::max(order_, saved.order);
    if (resume) order_ = saved.order, nextLayers_ = saved.nextLayers;
    ++groupVersion_;
    for (size_t i = 0; i < kept.size(); ++i)
        if (Entity& e = entities_[i]; kept[i]) {
            if (e.logic) e.logic->resumed(*this, e);
            if (e.script) e.script->resumed(*this, e);
        }
    if (resume) {
        // What had happened comes first. Some of it has just been said again.
        const auto again = [&](const Event& e) {
            const auto same = [&](const Event& o) { return o.type == e.type && o.entity == e.entity && o.other == e.other && o.text == e.text && o.text2 == e.text2; };
            return (e.entity != kNoEntity && (e.entity < 0 || size_t(e.entity) >= kept.size() || !kept[size_t(e.entity)])) || std::any_of(events_.begin(), events_.end(), same);
        };
        std::vector<Event> before = saved.events;
        before.erase(std::remove_if(before.begin(), before.end(), again), before.end());
        events_.insert(events_.begin(), before.begin(), before.end());
        repeated_ = {before.size(), events_.size()};
        return true;
    }
    for (size_t i = 0; i < mapEntities_; ++i) {
        Entity& e = entities_[i];
        if (!kept[i] || !e.logic) continue;
        const bool came = std::any_of(e.targets.begin(), e.targets.end(), [&](const std::string& t) {
            const Entity* to = find(t);
            return to && to->active && !kept[size_t(to->id)];
        });
        e.logic->cameBack(*this, e, came);
    }
    return true;
}

bool World::load(std::string_view text, const std::string& map, const ClipSource& clips, WorldOptions options,
                 std::string& error) {
    options_ = std::move(options);
    clips_ = clips;
    map_ = map;
    clipCache_.clear();
    stateProblem_.clear();
    renewed_ = false;
    const std::vector<uint8_t>* state = std::exchange(options_.state, nullptr);
    if (!state) return options_.resume = false, begin(text, nullptr, error);

    // begin() reads the entities, so the saved state is checked against them in there.
    StateIo io(*state);
    SavedState saved;
    const WorldOptions asked = options_;
    if (!saved.state(io, kMaxEntities)) {
        stateProblem_ = "the saved state is damaged";
    } else if (!begin(text, &saved, error)) {
        return false;
    } else if (renewed_ || (stateProblem_.empty() && restore(saved, stateProblem_))) {
        return true;
    }
    options_ = asked;
    options_.resume = false;
    const std::string problem = stateProblem_;
    const bool ok = begin(text, nullptr, error);
    stateProblem_ = problem;
    return ok;
}

// Whether a job brings something here that was not there the last time: one from a board, or any other that is not of the
// story and has things of its own in place of earlier ones. A level's script asks which are on when it begins, and only then.
bool World::postedAnew(const std::set<std::string>& before) const {
    const auto used = [&](const std::string& layer) {
        const auto same = [&](const std::string& x) { return sameName(x, layer); };
        return std::any_of(entities_.begin(), entities_.end(), [&](const Entity& e) { return std::any_of(e.layers.begin(), e.layers.end(), same); });
    };
    const auto puts = [&](const Field& job) {
        const std::string type = job.text("edit.jobType");
        const std::vector<std::string> away = job.names("edit.jobLayerInfo.acceptLayersRemove");
        return type == "JOBTYPE_OPTIONAL_POSTED" || (type == "JOBTYPE_OPTIONAL" && std::any_of(away.begin(), away.end(), used));
    };
    // Unless something else is under way in this level, which would be lost.
    for (const auto& [name, state] : jobs_.states()) {
        const Field* job = state == JobState::Accepted ? decls_.find("job", name) : nullptr;
        if (!job || puts(*job)) continue;
        for (const std::string& map : job->names("edit.relevantMaps"))
            if (sameMap(map, map_)) return false;
    }
    for (const auto& [name, state] : jobs_.states()) {
        const Field* job = state == JobState::Accepted ? decls_.find("job", name) : nullptr;
        if (!job || !puts(*job)) continue;
        for (const std::string& l : job->names("edit.jobLayerInfo.acceptLayers")) {
            const auto same = [&](const std::string& x) { return sameName(x, l); };
            if (!before.count(lowerName(l)) && std::any_of(options_.layers->begin(), options_.layers->end(), same) && used(l)) return true;
        }
    }
    return false;
}

// Reads the entities and brings in the ones whose layers are on.
bool World::begin(std::string_view text, const SavedState* saved, std::string& error) {
    entities_.clear();
    byName_.clear();
    classes_.clear(), doors_.clear(), sorted_ = doorsAmong_ = 0;
    made_.clear();
    passages_.clear();
    scripted_.clear();
    thinkers_.clear();
    touchable_.clear();
    strikeable_.clear();
    view_.reset();
    actors_.clear();
    buried_.clear();
    dangling_.clear();
    layers_.clear();
    timers_ = {};
    queue_.clear();
    events_.clear(), repeated_ = {};
    rng_.seed(options_.seed);
    draws_ = 0;
    tick_ = saved ? saved->tick : options_.clock;
    order_ = saved ? saved->order : 0;
    groupVersion_ = 0;
    player_ = kNoEntity;
    mapEntities_ = 0;

    EntityFile file;
    std::string message;
    const bool ok = parseEntities(text, file, message, [&](const LevelEntity& le, const DeclNode* edit) {
        Entity& e = entities_.emplace_back();
        e.id = EntityId(entities_.size() - 1);
        e.name = le.name;
        e.className = le.className;
        e.def = le.inherit;
        e.layers = le.layers;
        e.fields = decls_.withInherited(le.inherit, fieldsFrom(edit));
        e.origin = {le.position[0], le.position[1], le.position[2]};
        e.axis = axisFrom(le);
        byName_.try_emplace(lowerName(le.name), e.id);
    });
    if (!ok) {
        entities_.clear();
        byName_.clear();
        classes_.clear(), doors_.clear(), sorted_ = doorsAmong_ = 0;
        error = message;
        return false;
    }
    mapEntities_ = entities_.size();
    // What was done there for another job would be in the way: waves that have come, things that are used up.
    if (saved && !options_.resume && options_.layers && postedAnew(saved->layers)) renewed_ = true, saved = nullptr, tick_ = options_.clock, order_ = 0;
    if (saved) {
        // Every id in it is below kMaxEntities; the hash covers the number of entities too.
        const auto beyond = [&](EntityId id) { return size_t(id) >= mapEntities_; };
        const auto farBeyond = [&](EntityId id) { return size_t(id) > mapEntities_ + saved->made.size(); };
        if (saved->level != levelHash() || std::any_of(saved->removed.begin(), saved->removed.end(), beyond) ||
            std::any_of(saved->changed.begin(), saved->changed.end(), [&](const auto& c) { return beyond(c.first); }) ||
            std::any_of(saved->thinkers.begin(), saved->thinkers.end(), farBeyond) ||
            std::any_of(saved->timers.begin(), saved->timers.end(), [&](const auto& t) { return farBeyond(t.entity); })) {
            stateProblem_ = "the level is not the one that was saved";
            return true;
        }
        for (EntityId id : saved->removed) entities_[size_t(id)].removed = true;
    }
    if (saved && options_.resume) {
        layers_ = saved->layers;
        jobs_.mendNotes(map_);
    } else {
        for (const std::string& l : options_.layers ? *options_.layers : file.initialLayers) layers_.insert(lowerName(l));
        jobs_.enterMap(map_, renewed_);
    }
    nextLayers_ = layers_;

    std::vector<EntityId> first;
    for (Entity& e : entities_) {
        for (const std::string& t : e.fields.names("targets"))
            if (!byName_.count(lowerName(t))) dangling_.push_back(e.name + " -> " + t);
        if (!e.removed && layerWants(e)) first.push_back(e.id);
    }
    if (saved && ((options_.resume && saved->player) || !saved->made.empty())) {
        addPlayer();
        // Coming back, it only keeps its place until spawnPlayer().
        if (!options_.resume || !saved->player) get(player_)->active = false, get(player_)->removed = true;
        for (const SavedState::SavedMade& m : saved->made)
            if (!make(m.from)) entities_.back().removed = true;
            else first.push_back(entities_.back().id);
    }
    bringIn(first);
    events_.erase(std::remove_if(events_.begin(), events_.end(), [](const Event& e) { return e.type == Event::Type::Spawned; }),
                  events_.end());
    return true;
}

bool World::layerOn(std::string_view layer) const { return layers_.count(lowerName(layer)) != 0; }

bool World::layerWants(const Entity& e) const {
    return e.layers.empty() ||
           std::any_of(e.layers.begin(), e.layers.end(), [&](const std::string& l) { return layerOn(l); });
}

void World::bringIn(const std::vector<EntityId>& ids) {
    for (EntityId id : ids) {
        Entity& e = *get(id);
        e.active = true;
        e.thinking = false;
        // Things that come and go have a field of their own for it, besides the flag that all have.
        e.hidden = e.fields.boolean("flags.hide") || e.fields.boolean("hide");
        e.activatable = e.fields.boolean("flags.isActivatable", true);
        e.touchable = true;
        e.loose = false;
        e.targets = e.fields.names("targets");
        e.actor.reset();
        e.clip.reset();
        e.target.reset();
        const Axis unit;
        // A cut-out piece of the terrain is drawn and solid where it was modelled.
        if (size_t(id) < mapEntities_) e.origin = e.fields.find("megaModelSpawnPosition") ? Vec3() : e.fields.vector("spawnPosition");
        if (size_t(id) < mapEntities_) {  // others are where they were made
            const Field* m = e.fields.find("spawnOrientation.mat");
            e.axis = m ? Axis{m->vector("mat[0]", unit.x), m->vector("mat[1]", unit.y), m->vector("mat[2]", unit.z)} : unit;
        }
        const auto f = factories_.find(e.className);
        e.logic = f == factories_.end() ? nullptr : f->second();
        if (e.logic) e.logic->spawn(*this, e);
        const std::string object = e.fields.text("scriptObject.type"), type = object.empty() ? e.fields.text("call") : object;
        auto s = type.empty() ? scripts_.end() : scripts_.find(lowerName(map_.substr(map_.rfind('/') + 1) + "/" + type));
        if (s == scripts_.end() && !type.empty()) s = scripts_.find(lowerName(type));
        e.script = s == scripts_.end() ? nullptr : s->second();
        if (e.script) e.script->spawn(*this, e), scripted_.insert(id);
        if (e.actor) actors_.insert(id);
        emit(Event::Type::Spawned, id);
    }
    // Any entity may have been waiting for a parent among the new ones.
    for (Entity& e : entities_) {
        if (!e.active || e.loose || e.bindParent != kNoEntity) continue;
        const std::string parent = e.fields.text("bindInfo.bindParent");
        if (parent.empty()) continue;
        const Entity* p = find(parent);
        if (!p) continue;
        e.bindTurns = e.fields.boolean("bindInfo.bindOrientated", true);
        bind(e.id, p->id);
    }
    for (EntityId id : ids) {
        Entity& e = *get(id);
        if (e.logic && e.active) e.logic->start(*this, e);
        if (e.script && e.active) e.script->start(*this, e);
    }
    for (EntityId id : ids) {
        StateIo io;
        entityState(io, *get(id));
        get(id)->fresh = hashBytes(io.bytes().data(), io.bytes().size());
    }
    ++groupVersion_;
}

void World::detach(Entity& e) {
    if (Entity* p = get(e.bindParent)) p->children.erase(std::remove(p->children.begin(), p->children.end(), e.id), p->children.end());
    e.bindParent = kNoEntity;
}

void World::takeOut(Entity& e) {
    e.active = false;
    ++e.life;
    detach(e);
    for (EntityId c : e.children) entities_[size_t(c)].bindParent = kNoEntity;
    e.children.clear();
    if (e.actor) ++groupVersion_;
    emit(Event::Type::Removed, e.id);
}

void World::addPlayer() {
    if (player_ != kNoEntity) {
        get(player_)->active = true, get(player_)->removed = false;
        return;
    }
    Entity& e = entities_.emplace_back();
    e.id = player_ = EntityId(entities_.size() - 1);
    e.name = "player1";  // what scripts call it
    e.className = "idPlayer";
    e.active = true;
    e.fields.block = true;
    e.actor.emplace();
    e.actor->kind = ActorKind::Player;
    e.actor->box = kPlayerBox;
    byName_.try_emplace(e.name, e.id);
    actors_.insert(e.id);
}

EntityId World::spawnPlayer(std::string_view start) {
    const Entity* at = nullptr;
    if (!start.empty()) {
        at = find(start);
        // Some transitions name a place without the number at its end.
        if (!at) at = find(std::string(start) + "_1");
        if (at && at->className != "idPlayerStart") at = nullptr;
    } else {
        // The one for arriving on foot if there is one, as defaultPlayerStart() chooses.
        for (const Entity& e : entities_) {
            if (!e.active || e.className != "idPlayerStart") continue;
            const std::string n = lowerName(e.name);
            const bool walkIn = n.find("fromwasteland") != std::string::npos || n.find("from_wasteland") != std::string::npos;
            if (!at || walkIn) at = &e;
            if (walkIn) break;
        }
    }
    if (!at) return kNoEntity;
    const EntityId startId = at->id;
    addPlayer();
    setTransform(player_, get(startId)->origin, get(startId)->axis);
    emit(Event::Type::Teleported, player_, startId);
    // A gate that arriving opens would close if it still stood open from the way there.
    const auto open = [&](const Entity* gate) {
        const ScriptValue closed = gate ? scriptMember(*this, gate->id, "doorIsClosed") : ScriptValue();
        return closed.kind != ScriptValue::Kind::None && !closed.truth();
    };
    for (const std::string& name : std::vector<std::string>(get(startId)->targets)) {
        const Entity* t = find(name);
        if (t && (open(t) || std::any_of(t->targets.begin(), t->targets.end(), [&](const std::string& n) { return open(find(n)); }))) continue;
        activateByName(name, player_);
    }
    return player_;
}

// ---- Time.

void World::step() {
    ++tick_;
    while (!timers_.empty() && timers_.top().tick <= tick_) {
        const Timer t = timers_.top();
        timers_.pop();
        Entity& e = *get(t.entity);
        if (!e.active || e.life != t.life) continue;
        if (EntityLogic* l = (t.token & kScriptToken ? e.script : e.logic).get()) l->timer(*this, e, t.token & ~kScriptToken, t.activator);
    }
    for (size_t i = 0; i < thinkers_.size(); ++i) {  // may grow meanwhile
        Entity& e = *get(thinkers_[i]);
        if (e.active && e.thinking && e.logic) e.logic->tick(*this, e);
    }
    thinkers_.erase(std::remove_if(thinkers_.begin(), thinkers_.end(),
                                   [&](EntityId id) {
                                       Entity& e = *get(id);
                                       if (e.active && e.thinking) return false;
                                       e.thinking = false;
                                       return true;
                                   }),
                    thinkers_.end());
    for (EntityId id : scripted_)
        if (Entity& e = *get(id); e.active && e.script) e.script->tick(*this, e);
    touchTriggers();
    deliver();
}

void World::think(Entity& e, bool on) {
    if (on && std::find(thinkers_.begin(), thinkers_.end(), e.id) == thinkers_.end()) thinkers_.push_back(e.id);
    e.thinking = on;
}

void World::after(const Entity& e, double seconds, int token, EntityId activator) {
    timers_.push({tick_ + ticksFor(seconds), order_++, e.id, e.life, token, activator});
}

void World::touchTriggers() {
    for (EntityId a : actors_) {
        Aabb box;
        const auto there = [&] {
            const Entity& actor = *get(a);
            if (!actor.present() || !actor.actor || actor.actor->dead) return false;
            box = moved(actor.actor->box, actor.origin);
            return true;
        };
        if (!there()) continue;
        for (EntityId t : touchable_) {
            Entity& e = *get(t);
            if (!e.clipBounds.overlaps(box) || !e.present() || !e.activatable || !e.touchable || !e.clip || (!e.logic && !e.script)) continue;
            if (!e.clip->touches(e.origin, e.axis, box)) continue;
            if (e.logic) e.logic->touch(*this, e, a);
            if (e.script) e.script->touch(*this, e, a);
            if (!there()) break;  // whatever that did to it
        }
    }
}

void World::passes(EntityId who, const Aabb& box) {
    for (EntityId t : touchable_) {
        const Entity* const by = get(who);
        Entity& e = *get(t);
        if (!by || !by->present()) return;
        if (!e.clipBounds.overlaps(box) || !e.present() || !e.activatable || !e.touchable || !e.clip || !e.logic || !sameName(e.fields.text("entityCanActivate"), by->name)) continue;
        if (e.clip->touches(e.origin, e.axis, box)) e.logic->touch(*this, e, who);
    }
}

// ---- Activation.

void World::activate(EntityId target, EntityId activator) {
    if (get(target) && queue_.size() < kMaxQueue) queue_.push_back({target, activator});
}

void World::activateByName(std::string_view name, EntityId activator) {
    if (const Entity* e = find(name)) activate(e->id, activator);
}

void World::activateTargets(const Entity& source, EntityId activator) {
    for (const std::string& t : source.targets) activateByName(t, activator);
}

void World::deliver() {
    for (size_t n = 0; n < kMaxDeliveries && !queue_.empty(); ++n) {
        const Activation a = queue_.front();
        queue_.pop_front();
        Entity& e = *get(a.target);
        if (!e.active || !e.activatable) continue;
        if (options_.trace) emit(Event::Type::Activated, e.id, a.activator);
        if (e.logic)
            e.logic->activate(*this, e, a.activator);
        else if (!e.script)
            emit(Event::Type::Unhandled, e.id, a.activator, e.className);
        if (e.script) e.script->activate(*this, e, a.activator);
        if (const std::string script = e.fields.text("scriptObject.type"); !script.empty())
            emit(Event::Type::ScriptTrigger, e.id, a.activator, script);
    }
}

// ---- Entities.

Entity* World::find(std::string_view name) {
    const auto it = byName_.find(lowerName(name));
    if (it == byName_.end()) return nullptr;
    Entity& e = entities_[size_t(it->second)];
    return e.active ? &e : nullptr;
}

void World::setHidden(EntityId id, bool hidden) {
    Entity* e = get(id);
    if (!e || !e->active || e->hidden == hidden) return;
    e->hidden = hidden;
    emit(hidden ? Event::Type::Hidden : Event::Type::Shown, id);
}

bool World::canBringBack(EntityId id) const {
    return id != kNoEntity && size_t(id) < mapEntities_ && id != player_ && entities_[size_t(id)].removed && layerWants(entities_[size_t(id)]);
}

void World::bringBack(EntityId id) {
    if (!canBringBack(id)) return;
    entities_[size_t(id)].removed = false;
    bringIn({id});
}

void World::remove(EntityId id) {
    Entity* e = get(id);
    if (!e || !e->active || id == player_) return;
    if (e->actor && e->actor->dead && !e->actor->group.empty()) {
        int32_t& n = buried_[lowerName(e->actor->group)];
        n = std::min(n + 1, kMaxBuried);
    }
    e->removed = true;
    takeOut(*e);
}

// Appends the entity of `from`; not in the level yet. False, with an entity that is none, if its def is missing.
bool World::make(const Made& from) {
    made_.push_back(from);
    Entity& e = entities_.emplace_back();
    e.id = EntityId(entities_.size() - 1);
    const Field* def = decls_.entityDef(from.def);
    if (!def) return false;
    e.def = from.def, e.name = from.name, e.className = def->text("class");
    if (const Field* edit = def->child("edit")) e.fields = *edit;
    Field over = from.over;
    e.fields.block = over.block = true;
    inheritFields(e.fields, over);
    e.origin = from.origin, e.axis = from.axis;
    byName_.try_emplace(lowerName(e.name), e.id);
    return true;
}

EntityId World::spawn(std::string_view def, Vec3 origin, const Axis& axis, std::string_view name, const Field& over) {
    if (player() == kNoEntity || made_.size() >= kMaxMade || !isFinite(origin) || !decls_.entityDef(def)) return kNoEntity;
    Made from{std::string(def), std::string(name.empty() ? def.substr(def.rfind('/') + 1) : name), over, origin, axis};
    if (const size_t dot = from.name.rfind(".decl"); dot != std::string::npos) from.name.erase(dot);
    if (byName_.count(lowerName(from.name)))
        for (size_t n = made_.size() + 1;; ++n)
            if (const std::string numbered = from.name + "_" + std::to_string(n); !byName_.count(lowerName(numbered))) {
                from.name = numbered;
                break;
            }
    make(from);
    const EntityId id = entities_.back().id;
    bringIn({id});
    // The files of the maps hide it, as a pattern for others.
    if (Entity& e = *get(id); e.active) e.hidden = false;
    return id;
}

void World::changeLayers(const std::vector<std::string>& off, const std::vector<std::string>& on) {
    const std::set<std::string> before = layers_;
    for (const std::string& l : off) layers_.erase(lowerName(l)), nextLayers_.erase(lowerName(l));
    for (const std::string& l : on) layers_.insert(lowerName(l)), nextLayers_.insert(lowerName(l));
    for (const std::string& l : before)
        if (!layers_.count(l)) emit(Event::Type::LayerOff, kNoEntity, kNoEntity, l);
    for (const std::string& l : layers_)
        if (!before.count(l)) emit(Event::Type::LayerOn, kNoEntity, kNoEntity, l);
    std::vector<EntityId> in;
    for (Entity& e : entities_) {
        if (e.removed || e.active == layerWants(e)) continue;
        if (e.active)
            takeOut(e);
        else
            in.push_back(e.id);
    }
    bringIn(in);
}

std::shared_ptr<const ClipVolume> World::volume(const std::string& name) {
    if (name.empty()) return nullptr;
    const auto [it, fresh] = clipCache_.try_emplace(name);
    if (fresh && clips_) {
        auto volume = std::make_shared<ClipVolume>();
        if (clips_(name, *volume)) it->second = std::move(volume);
    }
    return it->second;
}

void World::useClip(Entity& e) {
    std::shared_ptr<const ClipVolume> v = volume(lowerName(e.fields.text("clipModelInfo.clipModelName")));
    if (!v) return;
    e.clip = std::move(v);
    e.clipBounds = e.clip->bounds(e.origin, e.axis);
    touchable_.insert(e.id);
}

// The kind of model that falls to pieces: "breakable/….break".
static bool fallsApart(const std::string& model) {
    constexpr std::string_view kEnd = ".break";
    return model.size() > kEnd.size() && model.compare(model.size() - kEnd.size(), kEnd.size(), kEnd) == 0;
}

void World::useStrikes(Entity& e, const Aabb& fallback) {
    const Field& f = e.fields;
    e.target.reset();
    const Vec3 size = f.vector("clipModelInfo.size");
    if (size.x > 0 && size.y > 0 && size.z > 0) {
        auto v = std::make_shared<ClipVolume>();
        v->pieces.push_back({{{-size.x / 2, -size.y / 2, 0}, {size.x / 2, size.y / 2, size.z}}, {}});
        e.target = std::move(v);
    }
    for (const char* name : {"clipModelInfo.clipModelName", "renderModelInfo.model"})
        if (const std::string model = lowerName(f.text(name)); !e.target && (e.className == "idDamageableEntity" || !fallsApart(model))) e.target = volume(model);
    if (!e.target) {
        auto v = std::make_shared<ClipVolume>();
        v->pieces.push_back({fallback, {}});
        e.target = std::move(v);
    }
    strikeable_.insert(e.id);
}

void World::setTransform(EntityId id, Vec3 origin, const Axis& axis) {
    Entity* e = get(id);
    if (!e || !isFinite(origin)) return;
    e->origin = origin;
    e->axis = axis;
    if (const Entity* p = get(e->bindParent)) {
        e->bindOrigin = p->axis.toLocal(origin - p->origin);
        e->bindAxis = {p->axis.toLocal(axis.x), p->axis.toLocal(axis.y), p->axis.toLocal(axis.z)};
    }
    if (e->clip) e->clipBounds = e->clip->bounds(origin, axis);
    moveChildren(*e, 0);
}

void World::moveChildren(Entity& e, int depth) {
    if (depth > kMaxBindDepth) return;
    for (EntityId id : e.children) {
        Entity& c = entities_[size_t(id)];
        c.origin = e.origin + e.axis.toWorld(c.bindOrigin);
        if (c.bindTurns) c.axis = e.axis * c.bindAxis;
        if (c.clip) c.clipBounds = c.clip->bounds(c.origin, c.axis);
        moveChildren(c, depth + 1);
    }
}

bool World::bind(EntityId child, EntityId parent) {
    Entity *c = get(child), *p = get(parent);
    if (!c || !p) return false;
    for (const Entity* a = p; a; a = get(a->bindParent))
        if (a == c) return false;
    detach(*c);
    c->bindParent = parent;
    p->children.push_back(child);
    setTransform(child, c->origin, c->axis);  // works out the offset
    return true;
}

void World::unbind(EntityId child) {
    if (Entity* c = get(child)) detach(*c), c->loose = true;
}

// ---- Actors.

void World::damage(EntityId id, float amount, EntityId attacker) {
    Entity* e = get(id);
    if (!e || !e->present() || !e->actor || e->actor->dead || e->actor->unhurt || !(amount > 0)) return;
    e->actor->health -= amount;
    emit(Event::Type::Damaged, id, attacker, {}, {}, amount);
    if (e->actor->health > 0) return;
    e->actor->dead = true;
    ++groupVersion_;
    emit(Event::Type::Died, id, attacker);
    if (e->logic) e->logic->killed(*this, *e, attacker);
    if (e->script) e->script->killed(*this, *e, attacker);
}

bool World::strike(EntityId id, const Strike& strike) {
    Entity* e = get(id);
    if (!e || !e->present() || !e->target || !(strike.amount > 0)) return false;
    bool minded = e->logic && e->logic->struck(*this, *e, strike);
    if (e->active && e->script) minded |= e->script->struck(*this, *e, strike);
    return minded;
}

bool World::strikeAlong(Vec3 a, Vec3 b, const Strike& s) {
    if (!isFinite(a) || !isFinite(b)) return false;
    // Everything is found before anything happens: one that breaks may bring in others.
    std::vector<EntityId> met;
    for (EntityId id : strikeable_) {
        const Entity& e = entities_[size_t(id)];
        if (e.present() && e.target && e.target->crosses(e.origin, e.axis, a, b)) met.push_back(id);
    }
    bool minded = false;
    for (EntityId id : met) minded |= strike(id, s);
    return minded;
}

std::vector<EntityId> World::strikeablesNear(Vec3 at, float distance) const {
    std::vector<EntityId> out;
    for (EntityId id : strikeable_) {
        const Entity& e = entities_[size_t(id)];
        if (!e.present() || !e.target) continue;
        const Aabb b = e.target->bounds(e.origin, e.axis);
        if (!b.valid()) continue;
        const Vec3 nearest{clampf(at.x, b.min.x, b.max.x), clampf(at.y, b.min.y, b.max.y), clampf(at.z, b.min.z, b.max.z)};
        if (length(nearest - at) < distance) out.push_back(id);
    }
    return out;
}

std::pair<Vec3, Vec3> World::playerView() const {
    if (view_) return *view_;
    if (player_ == kNoEntity) return {{}, {1, 0, 0}};
    const Entity& p = entities_[size_t(player_)];
    return {p.origin + Vec3{0, 0, 84}, p.axis.x};
}

void World::setInCombat(EntityId id, bool inCombat) {
    Entity* e = get(id);
    if (!e || !e->actor || e->actor->inCombat == inCombat) return;
    e->actor->inCombat = inCombat;
    ++groupVersion_;
}

void World::setEnemy(EntityId id, EntityId enemy) {
    Entity* e = get(id);
    if (!e || !e->actor || e->actor->enemy == enemy) return;
    e->actor->enemy = enemy;
    ++groupVersion_;
}

World::GroupCount World::countGroup(std::string_view group) const {
    GroupCount n;
    if (const auto gone = buried_.find(lowerName(group)); gone != buried_.end()) n.dead = gone->second;
    for (EntityId id : actors_) {
        const Entity& e = entities_[size_t(id)];
        if (!e.active || !e.actor || !sameName(e.actor->group, group)) continue;
        if (e.actor->dead) {
            ++n.dead;
        } else {
            ++n.alive;
            if (e.hidden) continue;
            const bool fights = e.actor->inCombat, knows = e.actor->enemy != kNoEntity;
            n.inCombat += fights;
            n.withEnemy += fights || knows;
            n.withPlayer += knows ? e.actor->enemy == player_ : fights;
        }
    }
    return n;
}

void World::use(EntityId id, EntityId user) {
    Entity* e = get(id);
    if (!e || !e->present()) return;
    if (e->logic) e->logic->use(*this, *e, user);
    if (e->script) e->script->use(*this, *e, user);
}

// What has a class once keeps it, and none is ever taken out of the list.
void World::sort() const {
    for (; sorted_ < entities_.size(); ++sorted_) classes_[entities_[sorted_].className].push_back(EntityId(sorted_));
}

const std::vector<EntityId>& World::ofClass(const std::string& className) const {
    static const std::vector<EntityId> none;
    sort();
    const auto it = classes_.find(className);
    return it == classes_.end() ? none : it->second;
}

const std::vector<EntityId>& World::doors() const {
    if (std::exchange(doorsAmong_, entities_.size()) == entities_.size()) return doors_;
    sort(), doors_.clear();
    // By the name, as all of them have it: to make one of each class just to look at it would do things in the game.
    for (const auto& [name, ids] : classes_)
        if (name.compare(0, 6, "idDoor") == 0) doors_.insert(doors_.end(), ids.begin(), ids.end());
    std::sort(doors_.begin(), doors_.end());
    return doors_;
}

const char* World::promptOf(const Entity& e) {
    if (!e.present()) return nullptr;
    const char* p = e.script ? e.script->prompt(*this, e) : nullptr;
    return p || !e.logic ? p : e.logic->prompt(*this, e);
}

void World::finishCinematic(EntityId id) {
    Entity* e = get(id);
    if (e && e->active && e->logic) e->logic->cinematicDone(*this, *e);
}

// ---- Jobs and events.

void World::applyJob(std::string_view job, JobState state) {
    const std::vector<JobChange> changes = jobs_.setState(job, state, map_);
    for (const JobChange& c : changes) {
        emit(Event::Type::JobChanged, kNoEntity, kNoEntity, c.job, jobStateName(c.state), float(c.state));
        for (const std::string& n : c.notesRemoved) emit(Event::Type::NoteRemoved, kNoEntity, kNoEntity, n);
        for (const std::string& n : c.notesAdded) emit(Event::Type::NoteGiven, kNoEntity, kNoEntity, n);
        for (const JobReward& r : c.rewards)
            emit(Event::Type::JobReward, kNoEntity, kNoEntity, r.kind, r.decl, float(r.count));
    }
    // Layers of the jobs it set off come before its own: that is how the game's own tables of the layers
    // after each job (joblayers decls) come out.
    std::set<std::string> next = nextLayers_;
    for (auto c = changes.rbegin(); c != changes.rend(); ++c) {
        for (const std::string& l : c->layersOff) next.erase(lowerName(l));
        for (const std::string& l : c->layersOn) next.insert(lowerName(l));
    }
    if (next != nextLayers_) {
        if (options_.jobLayersNow) {
            const std::vector<std::string> off(nextLayers_.begin(), nextLayers_.end()), on(next.begin(), next.end());
            changeLayers(off, on);
        } else {
            nextLayers_ = std::move(next);
            emit(Event::Type::LayersPending, kNoEntity);
        }
    }
    for (const JobChange& c : changes)
        for (size_t i = 0; i < entities_.size(); ++i) {
            Entity& e = entities_[i];
            if (e.active && e.logic) e.logic->jobChanged(*this, e, c.job, c.state);
            if (e.active && e.script) e.script->jobChanged(*this, e, c.job, c.state);
        }
}

std::vector<EntityId> World::itemsWith(EntityId id) {
    std::vector<EntityId> out;
    const Entity* const item = get(id);
    if (!item || !item->present()) return out;
    for (EntityId t : touchable_) {
        const Entity& e = *get(t);
        const auto holds = [&](const Entity& i) { return e.clip->touches(e.origin, e.axis, {i.origin, i.origin}); };
        if (!e.present() || !e.clip || e.className != "idVolume_ItemGroup" || !holds(*item)) continue;
        std::vector<std::string> gone;
        for (const std::string& name : e.targets)
            if (const Entity* const change = find(name); change && change->className == "idTarget_LayerChange")
                for (const Field* l : change->fields.list("layerChanges"))
                    if (l->text("action") == "TARGETLAYERCHANGE_DEACTIVATE") gone.push_back(lowerName(l->text("layerDecl")));
        const auto goes = [&](const Entity& i) {
            return !i.layers.empty() && std::all_of(i.layers.begin(), i.layers.end(), [&](const std::string& l) { return std::find(gone.begin(), gone.end(), lowerName(l)) != gone.end(); });
        };
        for (const Entity& i : entities_)
            if (goes(i) && i.id != id && i.present() && (i.className == "idProp_Loot" || !i.fields.text("inventoryDecl").empty()) && holds(i) && std::find(out.begin(), out.end(), i.id) == out.end()) out.push_back(i.id);
    }
    return out;
}

bool World::takingCounts(EntityId id) {
    const Entity* const item = get(id);
    if (!item) return false;
    if (item->script || item->fields.boolean("triggerTargets")) return true;
    return std::any_of(touchable_.begin(), touchable_.end(), [&](EntityId t) {
        const Entity& e = *get(t);
        return e.className == "idVolume_ItemGroup" && e.present() && e.clip && e.clip->touches(e.origin, e.axis, {item->origin, item->origin});
    });
}

void World::itemTaken(EntityId id) {
    const Entity* item = get(id);
    if (!item || !item->active) return;
    const Vec3 at = item->origin;
    if (item->script) get(id)->script->use(*this, *get(id), player_);
    if (item->fields.boolean("triggerTargets")) activateTargets(*item, player_);
    remove(id);
    for (EntityId t : touchable_) {
        Entity& e = *get(t);
        if (!e.present() || !e.clip || e.className != "idVolume_ItemGroup" || !e.clip->touches(e.origin, e.axis, {at, at})) continue;
        // What comes of it is about the gun, if there is one: not before he has it.
        const bool gun = std::any_of(entities_.begin(), entities_.end(), [&](const Entity& i) {
            if (!i.present()) return false;
            const std::string what = lowerName(i.fields.text("inventoryDecl"));
            return what.compare(0, 7, "weapon/") == 0 && e.clip->touches(e.origin, e.axis, {i.origin, i.origin}) && playerQuery().itemCount(what) == 0;
        });
        if (!gun) activate(t, player_);
    }
}

void World::emit(Event::Type type, EntityId entity, EntityId other, std::string text, std::string text2, float value) {
    events_.push_back({type, tick_, entity, other, std::move(text), std::move(text2), value});
}

float World::random(float lo, float hi) {
    if (draws_ >= kFreshSeed) rng_.seed(options_.seed = uint32_t(rng_())), draws_ = 0;
    ++draws_;
    return lo + (hi - lo) * (float(rng_() >> 8) / float(1u << 24));  // the same on every platform
}

}  // namespace rage::game
