// Nobody may be stuck for good. Some things have to be shot, such as gas behind a grille or the core of a field, and the
// way back may be shut by then. Who comes there without a round, and has nothing to throw, is led to rounds that still
// lie about; and if there are none within reach, some that the level had put there lie there once more. Fights are made
// no easier by that: it is only while the arrow leads to such a thing, and while there is nothing at all to shoot with.
#include <algorithm>

#include "engine/game/play/game.h"
#include "engine/game/play/openers.h"

namespace rage::game {
namespace {

constexpr float kAtHand = 90;     // from there to a thing, to take it or to strike it
constexpr float kHighUp = 110;    // the same, above or below the floor
constexpr size_t kLookedAt = 24;  // of the things that lie about, the nearest

bool forHand(const std::string& item) { return item.compare(0, 5, "ammo/") == 0 && item.compare(0, 8, "ammo/ai/") != 0 && item.compare(0, 13, "ammo/vehicle/") != 0; }

}  // namespace

// On the floor, and not through anything that is solid for the player.
bool Game::walksUpTo(Vec3 there, float& far) {
    NavOptions o;
    o.snapDistance = 100, o.moves |= navMoveBit(NavMove::Door) | navMoveBit(NavMove::Stairs);
    std::vector<Aabb> boxes = solids_->obstacles(Mover::Player);
    // Without those that the player touches, or no way would lead out of them.
    const Aabb body{motion_.feet - Vec3{20, 20, 0}, motion_.feet + Vec3{20, 20, 80}};
    boxes.erase(std::remove_if(boxes.begin(), boxes.end(), [&](const Aabb& b) { return b.overlaps(body); }), boxes.end());
    o.obstacles = boxes.data(), o.obstacleCount = boxes.size();
    NavPath path;
    NavScratch scratch;
    assets_.nav.findPath(motion_.feet, there, o, scratch, path);
    if (path.points.empty()) return false;
    std::vector<Vec3> line{motion_.feet};
    for (const auto& p : path.points) line.push_back(p.position);
    const Vec3 d = there - line.back();
    if (std::hypot(d.x, d.y) > kAtHand || std::fabs(d.z) > kHighUp || plunges(line) || throughWall(line)) return false;
    TraceHit hit;
    const Vec3 eye = line.back() + Vec3{0, 0, 60};
    if (solids_->trace(eye, there + normalize(eye - there) * 24, kContentsSolid, hit)) return false;
    far = 0;
    for (size_t i = 1; i < line.size(); ++i) far += length(line[i] - line[i - 1]);
    return true;
}

EntityId Game::lastRounds(const Entity& target) {
    // Some mind only one kind of shot.
    const bool picky = Openers::isTarget(*world_, target);
    std::vector<std::string> kinds = picky ? target.fields.names("alternativeDamageDefs") : std::vector<std::string>();
    if (const std::string one = picky ? target.fields.text("damageDef") : ""; !one.empty()) kinds.push_back(one);
    std::vector<std::string> fit;
    for (const Inventory::Weapon& w : inventory_.weapons()) {
        WeaponDef gun, def;
        if (!readArm(w.name, gun, w.ammo) || gun.melee) continue;
        for (const WeaponDef::Load& l : gun.loads) {
            if (l.clipSize <= 0 || !readArm(w.name, def, l.ammo)) continue;
            ProjectileDef flies;
            const std::string damage = !def.projectile.empty() && readProjectile(*assets_.decls, def.projectile, flies) ? flies.damageDecl : def.damageDecl;
            if (!kinds.empty() && std::none_of(kinds.begin(), kinds.end(), [&](const std::string& k) { return sameName(k, damage); })) continue;
            if (inventory_.count(l.ammo) + (sameName(l.ammo, w.ammo) ? w.clip : 0) > 0) return kNoEntity;
            fit.push_back(lowerName(l.ammo));
        }
    }
    if (fit.empty() || (kinds.empty() && !inventory_.throwable().empty())) return kNoEntity;
    const auto fits = [&](const std::string& item) { return std::find(fit.begin(), fit.end(), lowerName(item)) != fit.end(); };
    const auto itemOf = [&](EntityId id) -> Pickup* {
        for (Pickup& p : pickups_)
            if (p.entity == id) return &p;
        return nullptr;
    };
    // The ones found before, for as long as they lie there.
    if (const Entity* e = world_->get(lastRounds_); e && e->present())
        if (Pickup* p = itemOf(e->id)) {
            if (!fits(p->item)) p->item = fit.front();
            return e->id;
        }
    lastRounds_ = kNoEntity;
    float far = 0;
    if (Openers::shot(target) && walksUpTo(target.clipBounds.valid() ? target.clipBounds.center() : target.origin, far)) return kNoEntity;  // a blow does it
    // What lies there first, then what has lain there, and at last such as are for a gun that he does not have.
    for (const int round : {0, 1, 2}) {
        std::vector<std::pair<float, EntityId>> all;
        for (const Entity& e : world_->entities()) {
            const std::string item = e.fields.text("inventoryDecl");
            if (item.empty() || e.actor || !forHand(item) || e.hidden || (round < 2 && !fits(item)) || (round == 0 && !e.active) || (round == 1 && !e.removed)) continue;
            if (!e.active && (!world_->canBringBack(e.id) || !e.targets.empty())) continue;
            all.push_back({length(e.origin - motion_.feet), e.id});
        }
        std::sort(all.begin(), all.end());
        if (all.size() > kLookedAt) all.resize(kLookedAt);
        float least = 1e30f;
        for (const auto& [straight, id] : all)
            if (straight < least && walksUpTo(world_->get(id)->origin, far) && far < least) least = far, lastRounds_ = id;
        if (lastRounds_ == kNoEntity) continue;
        if (!world_->get(lastRounds_)->active) {
            pickups_.erase(std::remove_if(pickups_.begin(), pickups_.end(), [&](const Pickup& p) { return p.entity == lastRounds_; }), pickups_.end());
            world_->bringBack(lastRounds_);
            log("rounds lie there again: " + world_->get(lastRounds_)->name);
        }
        return lastRounds_;
    }
    return kNoEntity;
}

}  // namespace rage::game
