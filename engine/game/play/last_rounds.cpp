// Nobody may be stuck for good. Some things have to be shot, such as gas behind a grille or the core of a field, and the
// way back may be shut by then. Who comes there without a round, and has nothing to throw, is led to rounds that still
// lie about; and if there are none within reach, some that the level had put there lie there once more. If he gets to none
// of those either, he finds a magazine on himself. The same goes for the bomb car that alone blows up a store of bombs: his may be shot,
// and the one that lay about have gone off in a fight. And to the tool for a lock on the only way
// on, whose parts he may have sold or made something else of. Fights are made no easier by that: it is only while the arrow leads to such a thing, and while there is nothing at all to shoot with.
#include <algorithm>

#include "engine/game/play/game.h"
#include "engine/game/play/openers.h"
#include "engine/game/town/crafting.h"
#include "engine/game/town/town_part.h"

namespace rage::game {
namespace {

constexpr float kAtHand = 90;     // from there to a thing, to take it or to strike it
constexpr float kHighUp = 110;    // the same, above or below the floor
constexpr double kAnew = 3;        // seconds until it is looked for again
constexpr double kOutOfReach = 120;  // seconds until something out of reach may be offered again: a gate may have opened
constexpr float kWithoutCar = 10;    // seconds before a store without a bomb car until one is looked for. A guess
constexpr const char* kBombCars[] = {"vehicle/rcbombcontroller", "vehicle/rcbombcontroller_upgrade"};
constexpr float kWithoutGrinder = 40, kAtLock = 250, kLeftLock = 1000;  // seconds beside a lock without the tool for it; units. Guesses
constexpr size_t kLookedAt = 24;  // of the things that lie about, the nearest

bool forHand(const std::string& item) { return item.compare(0, 5, "ammo/") == 0 && item.compare(0, 8, "ammo/ai/") != 0 && item.compare(0, 13, "ammo/vehicle/") != 0; }
bool isBombCar(const std::string& item) { return lowerName(item).compare(0, 24, "vehicle/rcbombcontroller") == 0; }
// Went to pieces, but still belongs to the level.
bool isBroken(const Entity& e) { return e.active && e.hidden && e.className == "idProp_Breakable"; }

}  // namespace

// On the floor, and not through anything that is solid for the player or shut just now, unless he has the tool for its lock.
bool Game::walksUpTo(Vec3 there, float& far) {
    NavOptions o;
    o.snapDistance = 100, o.moves |= navMoveBit(NavMove::Door) | navMoveBit(NavMove::Stairs);
    std::vector<Aabb> boxes = solids_->obstacles(Mover::Player);
    // Without those that the player touches, or no way would lead out of them.
    const Aabb body{motion_.feet - Vec3{20, 20, 0}, motion_.feet + Vec3{20, 20, 80}};
    boxes.erase(std::remove_if(boxes.begin(), boxes.end(), [&](const Aabb& b) { return b.overlaps(body); }), boxes.end());
    Locks locks = locksOnTheWay();
    std::map<EntityId, bool> grinds;  // a door may have several pieces
    for (size_t i = locks.shut.size(); i-- > 0;) {
        const Entity* const door = world_->get(locks.doors[i]);
        const auto [it, fresh] = grinds.try_emplace(locks.doors[i], false);
        if (fresh) it->second = door && door->className == "idDoor_Parametric" && lockOn(*door) != kNoEntity;
        if (it->second) locks.shut.erase(locks.shut.begin() + std::ptrdiff_t(i)), locks.doors.erase(locks.doors.begin() + std::ptrdiff_t(i));
    }
    for (const FloorWay::Shut& s : locks.shut) boxes.push_back(s.box);
    for (const auto& k : locks.keys) boxes.push_back(k.first);
    o.obstacles = boxes.data(), o.obstacleCount = boxes.size();
    NavPath path;
    NavScratch scratch;
    assets_.nav.findPath(motion_.feet, there, o, scratch, path);
    if (path.points.empty()) return false;
    std::vector<Vec3> line{motion_.feet};
    for (const auto& p : path.points) line.push_back(p.position);
    const Vec3 d = there - line.back();
    if (std::hypot(d.x, d.y) > kAtHand || std::fabs(d.z) > kHighUp || plunges(line) || throughWall(line) || locks.on(line, false) || locks.keyFor(line) != kNoEntity) return false;
    TraceHit hit;
    const Vec3 eye = line.back() + Vec3{0, 0, 60};
    if (solids_->trace(eye, there + normalize(eye - there) * 24, kContentsSolid, hit)) return false;
    far = 0;
    for (size_t i = 1; i < line.size(); ++i) far += length(line[i] - line[i - 1]);
    return true;
}

bool Game::outOfReach(EntityId rounds) const {
    const auto it = outOfReach_.find(rounds);
    return it != outOfReach_.end() && seconds() < it->second;
}

// They may lie behind something shut all the same. What the arrow leads to for one certain switch is not asked about
// before: a lever on the way may open it.
void Game::getsToRounds(const Entity& rounds) {
    constexpr double kGivesUp = 45;
    const float left = guide_.known() ? guide_.length() : length(rounds.origin - motion_.feet);
    if (std::exchange(roundsAt_, rounds.id) != rounds.id || left < roundsLeft_ - 30) return void((roundsLeft_ = left, roundsNearer_ = seconds()));
    if (seconds() - roundsNearer_ < kGivesUp) return;
    // Not whoever only has to grind open the lock before him.
    const Locks locks = locksOnTheWay();
    const std::vector<Vec3>& line = guide_.line();
    for (size_t i = 0; i < locks.shut.size(); ++i)
        for (size_t k = 1; k < line.size(); ++k)
            if (FloorWay::crosses(line[k - 1], line[k], locks.shut[i].box))
                if (const Entity* const door = world_->get(locks.doors[i]); door && door->className == "idDoor_Parametric" && lockOn(*door) != kNoEntity) return void(roundsNearer_ = seconds());
    log("never gets to these rounds: " + rounds.name);
    outOfReach_[rounds.id] = seconds() + kOutOfReach, roundsAt_ = kNoEntity;
    if (lastRounds_ == rounds.id) lastRounds_ = kNoEntity;
}

// A pulse grenade does nothing to people. It counts while a machine is near, or somebody in powered armour.
bool Game::throwsHarm() const {
    constexpr float kNear = 2000;  // a guess
    const auto near = [&](Vec3 at) { return length(at - motion_.feet) < kNear; };
    for (const auto& [item, n] : inventory_.state().items) {
        ProjectileDef p;
        if (n <= 0 || !isThrowable(item)) continue;
        // What is not known to be harmless counts.
        const bool pulse = readProjectile(*assets_.decls, projectileOf(*assets_.decls, item), p) && p.blast > 0 && (p.blastHarm & kHarmEmp) && !(p.blastHarm & kHarmHealth);
        if (!pulse) return true;
        for (const auto& b : bandits_)
            if (const Entity* e = b->electric() && !b->dead() && !b->friendly() ? world_->get(b->entity()) : nullptr; e && e->present() && near(b->feet())) return true;
        for (const Target* t : targets_)
            if (t->electric() && t->hostile() && near(t->middle())) return true;
    }
    return false;
}

bool Game::lastMagazine() {
    keepCount();  // the gun in the hand counts its rounds itself
    if (throwsHarm()) return false;
    std::string item;
    int clip = 0;
    for (const Inventory::Weapon& w : inventory_.weapons()) {
        WeaponDef gun;
        if (!readArm(w.name, gun, w.ammo) || gun.melee) continue;
        if (w.clip > 0) return false;
        for (const WeaponDef::Load& l : gun.loads) {
            if (inventory_.count(l.ammo) > 0) return false;
            if (item.empty() && l.clipSize > 0) item = l.ammo, clip = l.clipSize;
        }
    }
    if (item.empty()) return false;
    give(item, clip);
    log("nothing left to shoot with: a last magazine");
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
            if (!fits(p->item) && !isBombCar(p->item)) p->item = fit.front();
            if (fits(p->item)) return e->id;
        }
    lastRounds_ = kNoEntity;
    // Once it is over without any it starts again after a while: he may stand elsewhere by then.
    if (sought_.target != target.id || sought_.fit != fit || (sought_.over && seconds() - sought_.since > kAnew)) {
        sought_ = {};
        sought_.target = target.id, sought_.fit = std::move(fit), sought_.over = false;
    }
    sought_.asked = seconds();
    return kNoEntity;
}

bool Game::hasBombCar() const {
    if (seated()) return true;  // the one that he steers is in the bag no more
    return std::any_of(std::begin(kBombCars), std::end(kBombCars), [&](const char* c) { return inventory_.count(c) > 0; });
}

// `store` is blown up by nothing else. Every half second while the arrow leads there.
EntityId Game::lastBombCar(const Entity& store) {
    if (hasBombCar()) return noBombCar_ = 0, kNoEntity;
    if (const Entity* e = world_->get(lastRounds_); e && e->present())
        for (const Pickup& p : pickups_)
            if (p.entity == e->id && isBombCar(p.item)) return e->id;
    if (!playerAlive() || !playerGrounded() || (noBombCar_ += 0.5f) < kWithoutCar) return kNoEntity;
    const Workbench bench(*assets_.decls, purseOf(*this));
    for (const Recipe& r : bench.recipes())
        if (isBombCar(r.makes) && bench.times(r) > 0) {
            if (warned_.insert("bomb car").second) news("Bomb car needed", "Make one at the workbench in your inventory.", 7);
            return kNoEntity;
        }
    lastRounds_ = kNoEntity;
    if (sought_.target != store.id || (sought_.over && seconds() - sought_.since > kAnew)) {
        sought_ = {};
        sought_.target = store.id, sought_.fit.assign(std::begin(kBombCars), std::end(kBombCars)), sought_.over = false, sought_.car = true;
    }
    sought_.asked = seconds();
    return kNoEntity;
}

// Every half second.
void Game::lastGrinder() {
    // The arrow may turn to and fro before a lock that he cannot open, so that is remembered while he stays about.
    // It leads to the lock itself or to the door that this holds.
    const auto leadsTo = [&](EntityId id) {
        const Entity* const e = wayAsked_ ? world_->get(id) : nullptr;
        if (!e || !e->present()) return kNoEntity;
        return e->className == "idProp_LockGrinder" ? e->id : Openers::lockOn(*world_, *e, [](const std::string&) { return true; });
    };
    EntityId id = leadsTo(wayOpener_);
    if (id == kNoEntity) id = leadsTo(wayDoor_);
    if (id != kNoEntity && id != grindsAt_) grindsAt_ = id, noGrinder_ = 0;
    const Entity* const lock = world_->get(grindsAt_);
    const float far = lock ? length(lock->origin - motion_.feet) : kLeftLock;
    if (far >= kLeftLock || !lock->present() || !world_->promptOf(*lock)) return void((grindsAt_ = kNoEntity, noGrinder_ = 0));
    const std::string tool = lowerName(lock->fields.text("requiredInvDecl", "inventory/lockgrinder"));
    if (inventory_.count(tool) > 0 || canMake(*this, tool)) return void(noGrinder_ = 0);
    if (far > kAtLock || !playerAlive() || driving() || (noGrinder_ += 0.5f) < kWithoutGrinder) return;
    noGrinder_ = 0, give(tool, 1);
    log("no tool for the lock on the way: a last one");
    news("One more lock grinder", "There was one left in your bag.", 6);
}

void Game::seekRounds() {
    RoundsSought& s = sought_;
    if (s.over) return;
    if (s.car && hasBombCar()) return void(s = {});
    if (seconds() - s.asked > kAnew) return void(s = {});  // the arrow leads elsewhere, or he has some again
    const auto done = [&] { s.over = true, s.since = seconds(); };
    float far = 0;
    if (s.round < 0) {
        const Entity* target = world_->get(s.target);
        if (!target || !target->present()) return done();
        s.round = 0;
        if (s.car || !Openers::shot(*target)) return lineUpRounds();
        if (walksUpTo(target->clipBounds.valid() ? target->clipBounds.center() : target->origin, far)) return done();  // a blow does it
        return lineUpRounds();
    }
    while (!s.left.empty()) {
        const auto [straight, id] = s.left.back();
        s.left.pop_back();
        const Entity* e = world_->get(id);
        if (!e || straight >= s.least || outOfReach(id)) continue;
        if (walksUpTo(e->origin, far) && far < s.least) s.least = far, s.best = id;
        return;
    }
    if (s.best == kNoEntity) {
        if (++s.round <= (s.car ? 1 : 2)) return lineUpRounds();
        if (s.car) {
            give(s.fit.front(), 1), noBombCar_ = 0;
            log("no bomb car within reach: a last one");
            news("One more bomb car", "There was one left in your bag.", 6);
            return done();
        }
        // Nothing that he could get to: then a last magazine turns up in his pockets.
        for (const Inventory::Weapon& w : inventory_.weapons()) {
            WeaponDef gun;
            if (s.fit.empty() || !readArm(w.name, gun, s.fit.front()) || gun.melee || gun.clipSize <= 0 || std::none_of(gun.loads.begin(), gun.loads.end(), [&](const WeaponDef::Load& l) { return sameName(l.ammo, s.fit.front()); })) continue;
            give(s.fit.front(), gun.clipSize);
            log("no rounds within reach: a last magazine");
            break;
        }
        return done();
    }
    lastRounds_ = s.best;
    if (s.car) news("Bomb car needed", "One lies where the arrow leads.", 7);
    if (isBroken(*world_->get(lastRounds_))) world_->remove(lastRounds_);
    if (!world_->get(lastRounds_)->active) {
        pickups_.erase(std::remove_if(pickups_.begin(), pickups_.end(), [&](const Pickup& p) { return p.entity == lastRounds_; }), pickups_.end());
        world_->bringBack(lastRounds_);
        log("rounds lie there again: " + world_->get(lastRounds_)->name);
    }
    done();
}

// What lies there first, then what has lain there, and at last such as are for a gun that he does not have.
void Game::lineUpRounds() {
    RoundsSought& s = sought_;
    for (const Entity& e : world_->entities()) {
        const std::string item = e.fields.text("inventoryDecl");
        if (s.car) {
            const bool broken = isBroken(e);
            if (!isBombCar(item) || e.actor || (s.round == 0 ? !e.present() : !broken && !e.removed) || (!e.present() && !e.targets.empty())) continue;
            if (!broken && !e.active && !world_->canBringBack(e.id)) continue;
            s.left.push_back({length(e.origin - motion_.feet), e.id});
            continue;
        }
        if (item.empty() || e.actor || !forHand(item) || e.hidden || (s.round < 2 && std::find(s.fit.begin(), s.fit.end(), lowerName(item)) == s.fit.end()) || (s.round == 0 && !e.active) || (s.round == 1 && !e.removed)) continue;
        if (!e.active && (!world_->canBringBack(e.id) || !e.targets.empty())) continue;
        s.left.push_back({length(e.origin - motion_.feet), e.id});
    }
    std::sort(s.left.begin(), s.left.end());
    if (s.left.size() > kLookedAt) s.left.resize(kLookedAt);
    std::reverse(s.left.begin(), s.left.end());
}

}  // namespace rage::game
