#include "engine/game/world/world.h"

#include <algorithm>
#include <cmath>

#include "engine/formats/level.h"

namespace rage::game {
namespace {

// Activations handled in one step before the rest waits for the next, and how many may wait. Only a
// level with a loop of relays gets there.
constexpr size_t kMaxDeliveries = 20000;
constexpr size_t kMaxQueue = 60000;
constexpr int kMaxBindDepth = 32;
const Aabb kPlayerBox{{-16, -16, 0}, {16, 16, 96}};

Axis axisFrom(const LevelEntity& e) {
    const auto& a = e.axis;
    return {{a[0][0], a[0][1], a[0][2]}, {a[1][0], a[1][1], a[1][2]}, {a[2][0], a[2][1], a[2][2]}};
}

Aabb moved(const Aabb& b, Vec3 by) { return {b.min + by, b.max + by}; }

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

const char* eventName(Event::Type t) {
    static const char* const names[] = {
        "Activated", "Unhandled", "Shown", "Hidden", "Removed", "Spawned", "Teleported", "Damaged", "Died",
        "JobChanged", "JobReward", "NoteGiven", "NoteRemoved", "LayerOn", "LayerOff", "LayersPending", "SoundStart",
        "SoundStop", "DoorSound", "MoveStarted", "MoveDone", "ScriptCall", "ScriptTrigger", "LevelTransition",
        "CinematicStarted", "ZiplineUsed"};
    static_assert(sizeof(names) / sizeof(names[0]) == size_t(Event::Type::ZiplineUsed) + 1);
    return size_t(t) < sizeof(names) / sizeof(names[0]) ? names[size_t(t)] : "?";
}

World::World(DeclLibrary& decls, JobLog& jobs) : decls_(decls), jobs_(jobs) { registerMissionClasses(*this); }

bool World::load(std::string_view text, const std::string& map, const ClipSource& clips, WorldOptions options,
                 std::string& error) {
    options_ = std::move(options);
    clips_ = clips;
    map_ = map;
    clipCache_.clear();
    entities_.clear();
    byName_.clear();
    thinkers_.clear();
    touchable_.clear();
    actors_.clear();
    dangling_.clear();
    layers_.clear();
    timers_ = {};
    queue_.clear();
    events_.clear();
    rng_.seed(options_.seed);
    tick_ = order_ = 0;
    groupVersion_ = 0;
    player_ = kNoEntity;

    EntityFile file;
    std::string message;
    const bool ok = parseEntities(text, file, message, [&](const LevelEntity& le, const DeclNode* edit) {
        Entity& e = entities_.emplace_back();
        e.id = EntityId(entities_.size() - 1);
        e.name = le.name;
        e.className = le.className;
        e.layers = le.layers;
        e.fields = decls_.withInherited(le.inherit, fieldsFrom(edit));
        e.origin = {le.position[0], le.position[1], le.position[2]};
        e.axis = axisFrom(le);
        byName_.try_emplace(lowerName(le.name), e.id);
    });
    if (!ok) {
        entities_.clear();
        byName_.clear();
        error = message;
        return false;
    }
    for (const std::string& l : options_.layers ? *options_.layers : file.initialLayers) layers_.insert(lowerName(l));
    nextLayers_ = layers_;
    jobs_.enterMap(map_);

    std::vector<EntityId> first;
    for (Entity& e : entities_) {
        for (const std::string& t : e.fields.names("targets"))
            if (!byName_.count(lowerName(t))) dangling_.push_back(e.name + " -> " + t);
        if (layerWants(e)) first.push_back(e.id);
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
        e.hidden = e.fields.boolean("flags.hide");
        e.targets = e.fields.names("targets");
        e.actor.reset();
        e.clip.reset();
        const Vec3 at = e.fields.vector("spawnPosition");
        e.origin = at;
        const Axis unit;
        if (const Field* m = e.fields.find("spawnOrientation.mat"))
            e.axis = {m->vector("mat[0]", unit.x), m->vector("mat[1]", unit.y), m->vector("mat[2]", unit.z)};
        else
            e.axis = unit;
        const auto f = factories_.find(e.className);
        e.logic = f == factories_.end() ? nullptr : f->second();
        if (e.logic) e.logic->spawn(*this, e);
        if (e.actor) actors_.insert(id);
        emit(Event::Type::Spawned, id);
    }
    // Any entity may have been waiting for a parent among the new ones.
    for (Entity& e : entities_) {
        if (!e.active || e.bindParent != kNoEntity) continue;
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
    }
    ++groupVersion_;
}

void World::takeOut(Entity& e) {
    e.active = false;
    ++e.life;
    if (Entity* p = get(e.bindParent)) p->children.erase(std::remove(p->children.begin(), p->children.end(), e.id), p->children.end());
    e.bindParent = kNoEntity;
    for (EntityId c : e.children) entities_[size_t(c)].bindParent = kNoEntity;
    e.children.clear();
    if (e.actor) ++groupVersion_;
    emit(Event::Type::Removed, e.id);
}

EntityId World::spawnPlayer(std::string_view start) {
    const Entity* at = nullptr;
    if (!start.empty()) {
        at = find(start);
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
    if (player_ == kNoEntity) {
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
    setTransform(player_, get(startId)->origin, get(startId)->axis);
    emit(Event::Type::Teleported, player_, startId);
    activateTargets(*get(startId), player_);
    return player_;
}

// ---- Time.

void World::step() {
    ++tick_;
    while (!timers_.empty() && timers_.top().tick <= tick_) {
        const Timer t = timers_.top();
        timers_.pop();
        Entity& e = *get(t.entity);
        if (e.active && e.life == t.life && e.logic) e.logic->timer(*this, e, t.token, t.activator);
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
        for (EntityId t : touchable_) {
            const Entity& actor = *get(a);
            Entity& e = *get(t);
            if (!actor.present() || !actor.actor || actor.actor->dead) break;
            if (!e.present() || !e.clip || !e.logic) continue;
            const Aabb box = moved(actor.actor->box, actor.origin);
            if (e.clipBounds.overlaps(box) && e.clip->touches(e.origin, e.axis, box)) e.logic->touch(*this, e, a);
        }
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
        if (!e.active || !e.fields.boolean("flags.isActivatable", true)) continue;
        if (options_.trace) emit(Event::Type::Activated, e.id, a.activator);
        if (e.logic)
            e.logic->activate(*this, e, a.activator);
        else
            emit(Event::Type::Unhandled, e.id, a.activator, e.className);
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

void World::remove(EntityId id) {
    Entity* e = get(id);
    if (!e || !e->active || id == player_) return;
    e->removed = true;
    takeOut(*e);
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

void World::useClip(Entity& e) {
    const std::string name = lowerName(e.fields.text("clipModelInfo.clipModelName"));
    if (name.empty()) return;
    const auto [it, fresh] = clipCache_.try_emplace(name);
    if (fresh && clips_) {
        auto volume = std::make_shared<ClipVolume>();
        if (clips_(name, *volume)) it->second = std::move(volume);
    }
    if (!it->second) return;
    e.clip = it->second;
    e.clipBounds = e.clip->bounds(e.origin, e.axis);
    touchable_.insert(e.id);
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
    if (Entity* old = get(c->bindParent))
        old->children.erase(std::remove(old->children.begin(), old->children.end(), child), old->children.end());
    c->bindParent = parent;
    p->children.push_back(child);
    setTransform(child, c->origin, c->axis);  // works out the offset
    return true;
}

// ---- Actors.

void World::damage(EntityId id, float amount, EntityId attacker) {
    Entity* e = get(id);
    if (!e || !e->present() || !e->actor || e->actor->dead || !(amount > 0)) return;
    e->actor->health -= amount;
    emit(Event::Type::Damaged, id, attacker, {}, {}, amount);
    if (e->actor->health > 0) return;
    e->actor->dead = true;
    ++groupVersion_;
    emit(Event::Type::Died, id, attacker);
    if (e->logic) e->logic->killed(*this, *e, attacker);
}

void World::setInCombat(EntityId id, bool inCombat) {
    Entity* e = get(id);
    if (!e || !e->actor || e->actor->inCombat == inCombat) return;
    e->actor->inCombat = inCombat;
    ++groupVersion_;
}

World::GroupCount World::countGroup(std::string_view group) const {
    GroupCount n;
    for (EntityId id : actors_) {
        const Entity& e = entities_[size_t(id)];
        if (!e.active || !e.actor || !sameName(e.actor->group, group)) continue;
        if (e.actor->dead) {
            ++n.dead;
        } else {
            ++n.alive;
            n.inCombat += e.actor->inCombat && !e.hidden;
        }
    }
    return n;
}

void World::use(EntityId id, EntityId user) {
    Entity* e = get(id);
    if (e && e->present() && e->logic) e->logic->use(*this, *e, user);
}

void World::finishCinematic(EntityId id) {
    Entity* e = get(id);
    if (e && e->active && e->logic) e->logic->cinematicDone(*this, *e);
}

// ---- Jobs and events.

void World::applyJob(std::string_view job, JobState state) {
    for (const JobChange& c : jobs_.setState(job, state, map_)) {
        emit(Event::Type::JobChanged, kNoEntity, kNoEntity, c.job, jobStateName(c.state), float(c.state));
        for (const std::string& n : c.notesRemoved) emit(Event::Type::NoteRemoved, kNoEntity, kNoEntity, n);
        for (const std::string& n : c.notesAdded) emit(Event::Type::NoteGiven, kNoEntity, kNoEntity, n);
        for (const JobReward& r : c.rewards)
            emit(Event::Type::JobReward, kNoEntity, kNoEntity, r.kind, r.decl, float(r.count));
        if (options_.jobLayersNow) {
            changeLayers(c.layersOff, c.layersOn);
            continue;
        }
        const std::set<std::string> before = nextLayers_;
        for (const std::string& l : c.layersOff) nextLayers_.erase(lowerName(l));
        for (const std::string& l : c.layersOn) nextLayers_.insert(lowerName(l));
        if (before != nextLayers_) emit(Event::Type::LayersPending, kNoEntity);
    }
}

void World::emit(Event::Type type, EntityId entity, EntityId other, std::string text, std::string text2, float value) {
    events_.push_back({type, tick_, entity, other, std::move(text), std::move(text2), value});
}

float World::random(float lo, float hi) {
    return lo + (hi - lo) * (float(rng_() >> 8) / float(1u << 24));  // the same on every platform
}

}  // namespace rage::game
