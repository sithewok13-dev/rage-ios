#include "engine/game/play/cli/bot.h"

#include "engine/game/play/openers.h"
#include "engine/game/play/projectile.h"
#include "engine/game/story/story.h"
#include "engine/game/world/entities.h"

namespace rage::game {
namespace {
constexpr float kStep = 1.0f / kTicksPerSecond;
float flat(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }
}  // namespace

bool Bot::arrived(Vec3 goal, float within) const {
    const Vec3 d = goal - game_.playerFeet();
    return flat(d) < within && std::fabs(d.z) < 100;
}

Bandit* Bot::nearest(bool seen) const {
    if (habits.runs && !mustFight) return nullptr;
    Bandit* best = nullptr;
    float distance = 1e9f;
    const auto open = [&](Vec3 p) { return game_.solids().sees(game_.playerEye(), p) && game_.solids().shootsPast(game_.playerEye(), p); };
    for (const std::unique_ptr<Bandit>& b : game_.bandits()) {
        const Entity* e = game_.world().get(b->entity());
        // Those flying past on a balloon are not worth the rounds.
        if (!e || !e->present() || b->dead() || !b->quarry() || e->bindParent != kNoEntity) continue;
        const float away = length(b->feet() - game_.playerFeet());
        if (seen && !knows(b->entity())) continue;
        // Rounds are wasted on a shield as long as there is somebody without. Something that bursts is for him first.
        const float d = away + (able && seen && b->behindShield() && !(blast_ && away < 800) ? 5000 : 0) - (able && b->packed() ? 4000 : 0);  // who comes down on a jet pack is an easy one, for a moment
        if (d >= distance || (seen && (away > (closer_ > 0 ? 900 : b->packed() ? 3500 : 2200) || (!open(b->chest()) && !open(b->eye()))))) continue;
        best = b.get(), distance = d;
    }
    return best;
}

const Target* Bot::gun() const {
    if (habits.runs && !mustFight) return nullptr;
    const Target* best = nullptr;
    float distance = 1500;
    for (const Target* t : game_.targets()) {
        const Vec3 at = t->middle(), way = game_.playerEye() - at;
        const float d = length(way);
        if (t->hostile() && d < distance && d > t->radius() && game_.solids().sees(at + way * (t->radius() / d), game_.playerEye())) best = t, distance = d;
    }
    return best;
}

// Of any kind that it takes, not only of the one that was in it last.
int Bot::left(const Inventory::Weapon& w) const {
    WeaponDef d;
    if (!readWeapon(*game_.assets().decls, w.name, d) || d.melee) return 0;
    return w.clip + roundsFor(d, [&](const std::string& a) { return game_.inventory().count(a); });
}

// Damage a second, with some two for each new clip. Most of a shotgun's pellets miss from where one mostly shoots.
static float strength(const WeaponDef& d) {
    const float clip = float(std::max(1, d.clipSize));
    return d.damage * float(std::min(d.pellets, 3)) * clip / (std::max(0.05f, d.interval) * clip + 2);
}

constexpr const char* kEmpGrenade = "throwable/grenade/emp";
constexpr float kBig = 250;  // health that a person would rather not shoot away with bullets

// Of those with a good many rounds the one that does the most, and more than so much; -1: none.
int Bot::strongest(float most) const {
    const std::vector<Inventory::Weapon> all = game_.inventory().weapons();
    int best = -1;
    for (size_t i = 0; i < all.size(); ++i) {
        WeaponDef d;
        if (left(all[i]) < 25 || !readWeapon(*game_.assets().decls, all[i].name, d) || d.melee || !d.hitscan) continue;
        if (const float does = strength(d); does > most) most = does, best = int(i);
    }
    return best;
}

int Bot::launcher(int& rounds) const {
    const std::vector<Inventory::Weapon> all = game_.inventory().weapons();
    for (size_t i = 0; i < all.size(); ++i) {
        WeaponDef d;
        ProjectileDef p;
        if (readWeapon(*game_.assets().decls, all[i].name, d) && !d.hitscan && !d.melee && readProjectile(*game_.assets().decls, d.projectile, p) && p.blast > 0) return rounds = left(all[i]), int(i);
    }
    return -1;
}

bool Bot::rearm(GameInput& in) {
    change_ -= kStep;
    const HudState hud = game_.hud();
    if (habits.firstGun) {
        const std::vector<Inventory::Weapon> all = game_.inventory().weapons();
        for (size_t i = 0; i < all.size(); ++i) {
            WeaponDef d;
            if (!readWeapon(*game_.assets().decls, all[i].name, d) || d.melee) continue;
            if (left(all[i]) <= 0) break;  // then whatever else there is, until he finds rounds for it
            const bool holds = all[i].name == game_.inventory().heldName();
            if (!holds && change_ <= 0) in.weapon = int(i), change_ = 1.5f;
            if (holds && hud.clip + hud.reserve <= 0 && hud.ammoKinds > 1 && change_ <= 0 && left(all[i]) > 0) in.nextAmmo = true, change_ = 1.5f;
            return left(all[i]) > 0;
        }
    }
    if (hud.clip + hud.reserve > 0) {
        // Nobody goes on with a pistol who carries a loaded machine gun. What bursts is taken for its own reasons.
        if (!person_ || change_ > 0 || (better_ -= kStep) > 0) return true;
        better_ = 2;
        if (WeaponDef held; readWeapon(*game_.assets().decls, game_.inventory().heldName(), held) && held.hitscan && !held.melee)
            if (const int best = strongest(1.2f * strength(held)); best >= 0) in.weapon = best, change_ = 1.5f;
        return true;
    }
    // Who knows their guns takes the one that does the most and still has a good many rounds.
    if (able && change_ <= 0) {
        const std::vector<Inventory::Weapon> all = game_.inventory().weapons();
        const int best = strongest(0);
        // The one in hand only wants another kind of round.
        if (best >= 0 && all[size_t(best)].name != game_.inventory().heldName()) return in.weapon = best, change_ = 1.5f, true;
    }
    // Another kind of round for the same one first.
    if (hud.ammoKinds > 1) {
        if (change_ <= 0) in.nextAmmo = true, change_ = 1.5f;
        return true;
    }
    const std::vector<Inventory::Weapon> all = game_.inventory().weapons();
    for (size_t i = 0; i < all.size(); ++i) {
        if (left(all[i]) <= 0) continue;
        if (change_ <= 0) in.weapon = int(i), change_ = 1.5f;
        return true;
    }
    return false;
}

bool Bot::find(float within, const std::vector<Vec3>& except, Vec3& at) const {
    const Vec3 feet = game_.playerFeet();
    float best = within;
    const auto look = [&](Vec3 p) {
        const float d = length(p - feet);
        if (d >= best || std::fabs(p.z - feet.z) > 150) return;
        for (const Vec3& e : except)
            if (length(p - e) < 30) return;
        best = d, at = p;
    };
    for (const Entity& e : game_.world().entities()) {
        const std::string item = e.fields.text("inventoryDecl");
        if (e.present() && (item.rfind("ammo/", 0) == 0 || item.rfind("weapon/", 0) == 0 || item.rfind("throwable/", 0) == 0 || item.rfind("inventory/health", 0) == 0 || (person_ && item.rfind("inventory/ingredients/", 0) == 0))) look(e.origin);
    }
    for (const std::unique_ptr<Bandit>& b : game_.bandits())
        if (const Entity* e = habits.noSearch ? nullptr : game_.world().get(b->entity()); e && e->present() && b->dead() && !b->searched) look(b->feet());
    return best < within;
}

std::vector<Aabb> Bot::dangers() const {
    std::vector<Aabb> out;
    if (!thrifty) return out;
    for (const Entity& e : game_.world().entities())
        if (e.className == "idTrigger_Hurt" && e.present() && e.activatable && e.touchable && e.clip && e.clipBounds.valid() && e.fields.boolean("playerCanActivate", true) && (!e.logic || !e.logic->idle())) out.push_back(e.clipBounds);
    return out;
}

bool Bot::viewpoint(Vec3& at) {
    const Vec3 feet = game_.playerFeet();
    const NavMesh& nav = game_.assets().nav;
    std::vector<Bandit*> foes;
    for (const std::unique_ptr<Bandit>& b : game_.bandits())
        if (const Entity* e = game_.world().get(b->entity()); e && e->present() && !b->dead() && !b->friendly() && length(b->feet() - feet) < 1400) foes.push_back(b.get());
    if (foes.empty() || nav.empty()) return false;
    std::vector<Aabb> obstacles = dangers();
    for (const Aabb& b : game_.solids().obstacles(Mover::Player)) obstacles.push_back(b);
    NavOptions o;
    o.obstacles = obstacles.data(), o.obstacleCount = obstacles.size();
    o.snapDistance = 60;
    NavPath path;
    float best = 1e9f;
    for (const float r : {0.0f, 50.0f, 100.0f, 160.0f, 240.0f, 330.0f, 440.0f, 560.0f, 700.0f}) {
        if (r > best) break;
        for (int k = 0; k < (r > 0 ? 16 : 1); ++k) {
            const float a = float(k) * kPi / 8;
            const Vec3 to = feet + Vec3{std::cos(a), std::sin(a), 0} * r;
            if (r > 0 && (!nav.findPath(feet, to, o, scratch_, path) || !path.complete || path.points.empty())) continue;
            const Vec3 end = r > 0 ? path.points.back().position : feet;
            float way = 0;
            for (size_t i = 1; r > 0 && i < path.points.size(); ++i) way += length(path.points[i].position - path.points[i - 1].position);
            if (way >= best || (r > 0 && flat(end - to) > 40)) continue;
            // The search lets one out of what one stands against, also on the other side.
            TraceHit hit;
            bool barred = false;
            const Vec3 up{0, 0, 40};
            for (size_t i = 1; r > 0 && i < path.points.size() && !barred; ++i) barred = game_.solids().trace(path.points[i - 1].position + up, path.points[i].position + up, kContentsSolid | kContentsPlayerClip, hit);
            if (barred) continue;
            bool any = false;
            for (Bandit* b : foes) any |= game_.solids().sees(end + Vec3{0, 0, 80}, b->eye());
            if (any) best = way, at = end;
        }
    }
    return best < 1e9f;
}

void Bot::keepOut(GameInput& in, const std::vector<Aabb>& of) const {
    const Vec3 feet = game_.playerFeet(), ahead{std::cos(game_.yaw()), std::sin(game_.yaw()), 0}, side{ahead.y, -ahead.x, 0};
    const Vec3 way = ahead * in.forward + side * in.right;
    const auto within = [&](const Aabb& b, Vec3 p) {
        return p.x > b.min.x - 20 && p.x < b.max.x + 20 && p.y > b.min.y - 20 && p.y < b.max.y + 20 && p.z < b.max.z && p.z + 88 > b.min.z;
    };
    // Out of it by the shortest way, whatever it was about to do.
    for (const Aabb& b : of)
        if (able && within(b, feet)) {
            const float out[] = {feet.x - b.min.x, b.max.x - feet.x, feet.y - b.min.y, b.max.y - feet.y};
            const Vec3 ways[] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}};
            const Vec3 go = ways[std::min_element(out, out + 4) - out];
            in.forward = dot(go, ahead), in.right = dot(go, side), in.jump = in.sprint = false;
            return;
        }
    // A jump carries further than one stops.
    for (const Aabb& b : of)
        if (flat(feet - Vec3{clampf(feet.x, b.min.x, b.max.x), clampf(feet.y, b.min.y, b.max.y), 0}) < 100 && feet.z < b.max.z && feet.z + 150 > b.min.z) in.jump = false;
    if (flat(way) < 0.05f) return;
    for (const Aabb& b : of)
        if (!within(b, feet) && (within(b, feet + normalize(way) * 25) || within(b, feet + normalize(way) * 50))) in.forward = in.right = 0;
    // Where no path leads, not over an edge with something deadly at the bottom either.
    if (!able || !noWay_) return;
    for (const float far : {40.0f, 90.0f}) {
        const Vec3 next = feet + normalize(way) * far, from = next + Vec3{0, 0, 40};
        for (const Aabb& b : of) {
            if (next.x < b.min.x || next.x > b.max.x || next.y < b.min.y || next.y > b.max.y || next.z < b.max.z || next.z - b.max.z > 3000) continue;
            TraceHit hit;
            if (!game_.solids().trace(from, Vec3{next.x, next.y, b.max.z}, kContentsSolid | kContentsPlayerClip, hit)) in.forward = in.right = 0, in.jump = false;
        }
    }
}

// The middle of what of somebody's head can be hit from here. False: nothing of it.
bool Bot::headOf(Bandit& b, Vec3& at) const {
    const Vec3 eye = game_.playerEye(), to = b.eye() - eye;
    if (flat(to) < 1) return false;
    const Vec3 side = normalize(Vec3{to.y, -to.x, 0});
    Vec3 sum;
    int n = 0;
    for (int up = -6; up <= 10; ++up)
        for (int across = -6; across <= 6; ++across) {
            const Vec3 p = b.eye() + side * (float(across) * 4) + Vec3{0, 0, float(up) * 4};
            BodyHit hit;
            if (b.hitBy(eye, p + normalize(p - eye) * 40, hit) && hit.box && hit.box->damageGroup == "head") sum = sum + p, ++n;
        }
    if (!n) return false;
    at = sum * (1.0f / float(n));
    return game_.solids().sees(eye, at);
}

bool Bot::carried() {
    const Entity* floor = game_.world().get(game_.solids().under(MotionTuning().capsule, game_.playerFeet()));
    for (int n = 0; n < 8 && floor && floor->bindParent != kNoEntity; ++n) floor = game_.world().get(floor->bindParent);
    const bool same = floor && floor->id == floor_;
    const float by = same ? std::fabs(floor->origin.z - floorAt_) : 0;
    floor_ = floor ? floor->id : kNoEntity, floorAt_ = floor ? floor->origin.z : 0;
    return by > 0.2f;
}

bool Bot::knows(EntityId who) const {
    if (!person_) return true;
    const auto it = noticed_.find(who);
    return it != noticed_.end() && it->second.known(*person_);
}

void Bot::lookAround() {
    if (!person_ || !game_.playerAlive()) return noticed_.clear(), void(hitBy_ = kNoEntity);
    const HudState hud = game_.hud();
    const Vec3 eye = game_.playerEye();
    const bool hit = hud.health < wasWell_ - 0.5f;
    wasWell_ = hud.health;
    float nearestTo = radians(60.0f);
    EntityId from = kNoEntity;
    for (const std::unique_ptr<Bandit>& b : game_.bandits()) {
        const Entity* e = game_.world().get(b->entity());
        if (!e || !e->present() || b->dead() || !b->quarry() || length(b->feet() - eye) > 2200) {
            noticed_.erase(b->entity());
            continue;
        }
        const Vec3 d = b->chest() - eye;
        const float aside = std::remainder(std::atan2(d.y, d.x) - game_.yaw(), 2 * kPi);
        const bool open = game_.solids().sees(eye, b->chest()) || game_.solids().sees(eye, b->eye());
        noticed_[b->entity()].step(*person_, open && std::fabs(aside) < person_->sees, kStep);
        if (const float off = std::fabs(std::remainder(aside - hud.hurtYaw, 2 * kPi)); hit && open && off < nearestTo) nearestTo = off, from = b->entity();
    }
    // The picture says from where it is hit. That takes a moment longer.
    if (from != kNoEntity && hitBy_ == kNoEntity) hitBy_ = from, hitFor_ = 0;
    if (hitBy_ != kNoEntity && (hitFor_ += kStep) > person_->feels) noticed_[hitBy_].since = 0, hitBy_ = kNoEntity;
    lowFor_ = hud.health < person_->healsAt ? lowFor_ + kStep : 0;
    emptyFor_ = hud.clip <= 0 ? emptyFor_ + kStep : 0;
    // Out of habit, with others still there.
    if (hud.kills > std::exchange(kills_, hud.kills) && float(hud.clip) < person_->hastyBelow * float(game_.gun().def().clipSize) && std::uniform_real_distribution<float>(0, 1)(rng_) < person_->hasty) reloads_ = 0.4f;
    reloads_ -= kStep;
}

void Bot::turn(GameInput& in, float yaw, float pitch, float rate) {
    offYaw_ = std::remainder(yaw - game_.yaw(), 2 * kPi), offPitch_ = pitch - game_.pitch();
    if (person_) {
        // Asked for twice in a step, only the last counts; and after a pause the thumb lies still.
        const double now = time();
        if (now == turned_) across_ = acrossWas_, up_ = upWas_;
        else if (now - turned_ > 2.5 * double(kStep)) across_.rest(), up_.rest();
        turned_ = now, acrossWas_ = across_, upWas_ = up_;
        in.yaw = across_.step(*person_, offYaw_, person_->turn, kStep), in.pitch = up_.step(*person_, offPitch_, person_->tilt, kStep);
        return;
    }
    in.yaw = clampf(std::remainder(yaw - game_.yaw(), 2 * kPi), -rate * kStep, rate * kStep);
    in.pitch = clampf(pitch - game_.pitch(), -rate * kStep, rate * kStep);
}

GameInput Bot::reach(Vec3 thing) {
    const Vec3 d = thing - game_.playerEye();
    // From a little further, too, if it is on offer already. Somebody beside it who wants to talk is something else.
    const Entity* offered = flat(d) > 85 && flat(d) < 150 && !game_.hud().prompt.empty() ? game_.world().get(game_.useTarget()) : nullptr;
    const bool at = offered && length((game_.world().promptOf(*offered) ? game_.gripOf(*offered) : offered->origin) - thing) < 5;
    // And what can be used from where nothing gets it closer is close enough.
    const Entity* there = game_.world().get(game_.useTarget());
    const bool held = flat(d) < 150 && stuck_ >= 0.3f && there && length(game_.gripOf(*there) - thing) < 5;
    if (flat(d) > 85 && !at && !held) return toward(thing, false);
    // Below the floor he stands on it is near, too, but the way there is down the stairs.
    if (thing.z < game_.playerFeet().z - 60 && !(there && length(game_.gripOf(*there) - thing) < 5)) return toward(thing, false);
    GameInput in;
    turn(in, std::atan2(d.y, d.x), std::atan2(d.z, flat(d)), 5);
    // Straight above him nobody has to look at it.
    const bool under = flat(d) < 25 && there && length(game_.gripOf(*there) - thing) < 5;
    // The button is for what is on offer, and that may be a gun to sit down at beside the thing.
    const bool gun = there && there->className == "idProp_WeaponStatic" && length(game_.gripOf(*there) - thing) >= 5 && length(there->origin - thing) >= 5;
    if ((under || turnedTo(0.03f)) && !gun) in.use = int(time() * 5) % 2 == 0;
    return in;
}

GameInput Bot::foe(const HudState& hud) {
    // Guesses: two and a half seconds before his eyes until he understands the glow, and shots at the rest half of the time.
    const Vec3 at = hud.foeAt - game_.playerEye();
    const bool green = habits.newcomer && glowSeen_ < 2.5f;
    if (green && hud.foeOpen && std::fabs(std::remainder(std::atan2(at.y, at.x) - game_.view().yaw, 2 * kPi)) < 0.5f) glowSeen_ += kStep;
    if ((!hud.foeOpen && !(green && std::fmod(time(), 5.0) < 2.5)) || hud.clip == 0) {
        if (!foeHome_) foeHome_ = game_.playerFeet();
        const bool left = int(time() / 2.5) % 2 == 0;
        const Vec3 away = hud.foeAt - *foeHome_, side = normalize(Vec3{-away.y, away.x, 0}, {0, 1, 0});
        GameInput in = toward(*foeHome_ + side * (left ? 260.0f : -260.0f), false);
        in.reload |= hud.clip == 0 && int(time() * 4) % 2 == 0;
        return in;
    }
    GameInput in;
    const Vec3 d = at + Vec3{0, 0, green ? 220.0f : 0};
    turn(in, std::atan2(d.y, d.x), std::atan2(d.z, flat(d)), 5);
    trigger_ -= kStep;
    if (turnedTo(0.02f) && trigger_ <= 0) in.fire = true, trigger_ = 0.25f;
    in.heal = hud.health < 45 && int(time() * 4) % 2 == 0;
    return in;
}

constexpr int kKept = 12;  // rounds that are not spent on noise

bool Bot::sightOf(Vec3& thing, Vec3& from) {
    const Vec3 feet = game_.playerFeet();
    const float eye = game_.playerEye().z - feet.z;
    float best = 1e9f;
    Vec3 seen;
    NavOptions o;
    o.maxDrop = 250, o.snapDistance = 40;
    o.obstacles = game_.solids().obstacles(Mover::Player).data(), o.obstacleCount = game_.solids().obstacles(Mover::Player).size();
    const float below = std::min(feet.z - thing.z, -60.0f);  // up on a gallery, say, he is hit from down here
    for (float distance = 150; distance < 900; distance += 50)
        for (int i = 0; i < 32; ++i)
            for (float up : {0.0f, 60.0f, -60.0f, below}) {
                const float a = float(i) * kPi / 16;
                NavPath way;
                if (!game_.assets().nav.findPath(feet, thing + Vec3{std::cos(a) * distance, std::sin(a) * distance, up}, o, scratch_, way) || way.points.empty()) continue;
                const Vec3 p = way.points.back().position;
                float length = 0;
                for (size_t k = 1; k < way.points.size(); ++k) length += rage::length(way.points[k].position - way.points[k - 1].position);
                if (length >= best || rage::length(p - thing) < 120) continue;
                // From somewhat beside it as well, or it is luck to stand right.
                for (float high : {12.0f, 26.0f, 40.0f}) {
                    const Vec3 to = thing + Vec3{0, 0, high}, d = normalize(to - p - Vec3{0, 0, eye}, {1, 0, 0}), aside = Vec3{-d.y, d.x, 0} * 6.0f;
                    bool open = true;
                    for (float side : {0.0f, 1.0f, -1.0f}) open = open && game_.solids().sees(p + Vec3{0, 0, eye} + aside * side, to - d * 14.0f) && game_.solids().shootsPast(p + Vec3{0, 0, eye} + aside * side, to - d * 14.0f);
                    if (open) best = length, from = p, seen = to;
                }
            }
    if (best < 1e9f) thing = seen;
    return best < 1e9f;
}

bool Bot::armed() const {
    const HudState hud = game_.hud();
    if (hud.clip + hud.reserve > 0) return true;
    const std::vector<Inventory::Weapon> all = game_.inventory().weapons();
    return std::any_of(all.begin(), all.end(), [&](const Inventory::Weapon& w) { return left(w) > 0; });
}

bool Bot::lies(Vec3 at) const {
    return std::any_of(game_.world().entities().begin(), game_.world().entities().end(), [&](const Entity& e) { return e.present() && !e.fields.text("inventoryDecl").empty() && length(e.origin - at) < 1; });
}

bool Bot::rounds(const std::vector<Vec3>& except, Vec3& at, float within) {
    std::vector<std::string> fit;
    for (const Inventory::Weapon& w : game_.inventory().weapons()) {
        WeaponDef def;
        if (readWeapon(*game_.assets().decls, w.name, def, w.ammo))
            for (const WeaponDef::Load& l : def.loads) fit.push_back(l.ammo);
    }
    const Vec3 feet = game_.playerFeet();
    NavOptions o;
    o.snapDistance = 90;
    std::vector<Aabb> closed = game_.solids().obstacles(Mover::Player);
    closed.insert(closed.end(), shut_.begin(), shut_.end());
    o.obstacles = closed.data(), o.obstacleCount = closed.size();
    float best = within;
    for (const Entity& e : game_.world().entities()) {
        const std::string item = e.fields.text("inventoryDecl");
        if (!e.present() || length(e.origin - feet) > best || std::none_of(fit.begin(), fit.end(), [&](const std::string& f) { return sameName(f, item); })) continue;
        if (std::any_of(except.begin(), except.end(), [&](Vec3 p) { return length(p - e.origin) < 1; })) continue;
        NavPath way;
        if (!game_.assets().nav.findPath(feet, e.origin, o, scratch_, way) || way.points.empty() || length(way.points.back().position - e.origin) > 110) continue;
        float length = 0;
        for (size_t k = 1; k < way.points.size(); ++k) length += rage::length(way.points[k].position - way.points[k - 1].position);
        if (length < best) best = length, at = e.origin;
    }
    return best < within;
}

const Bandit* Bot::toStrike(const Bandit* except, const std::vector<EntityId>& others) {
    const Bandit* best = nullptr;
    float least = 10000;
    NavOptions o;
    o.snapDistance = 90, o.maxDrop = 250, o.moves |= navMoveBit(NavMove::Door) | navMoveBit(NavMove::Stairs);
    NavPath way;
    for (const std::unique_ptr<Bandit>& b : game_.bandits()) {
        const Entity* e = b.get() == except || b->dead() || b->friendly() ? nullptr : game_.world().get(b->entity());
        if (!e || !e->present() || e->actor->unhurt || std::count(others.begin(), others.end(), e->id) > 0) continue;
        if (!game_.assets().nav.findPath(game_.playerFeet(), b->feet(), o, scratch_, way) || !way.complete) continue;
        if (const float l = way.length(); l < least) least = l, best = b.get();
    }
    return best;
}

GameInput Bot::shootAt(Vec3 thing, Vec3 from) {
    // A step to the side is allowed while there is a bar in the line.
    if (!arrived(from, barred_ > 0 ? 40 : 12)) return barred_ = 0, toward(from);
    GameInput in;
    if (const HudState hud = game_.hud(); hud.clip + hud.reserve == 0) return rearm(in), in;
    const Vec3 d = thing - game_.playerEye();
    turn(in, std::atan2(d.y, d.x), std::atan2(d.z, flat(d)), 5);
    trigger_ -= kStep;
    in.aim = true;
    if (TraceHit hit; barred_ < 6 && game_.solids().trace(game_.playerEye(), thing, kShotContents, hit) && length(hit.position - thing) > 40) {
        barred_ += kStep;
        in.right = std::fmod(barred_, 2.0f) < 1 ? 0.25f : -0.25f;
        return in;
    }
    if (turnedTo(person_ ? 0.012f : 0.005f) && trigger_ <= 0) in.fire = true, trigger_ = 0.4f;
    return in;
}

GameInput Bot::meet(Vec3 head) {
    const Vec3 d = head - game_.playerEye();
    if (flat(d) > 90) return toward(head - Vec3{0, 0, 70}, false);
    GameInput in;
    turn(in, std::atan2(d.y, d.x), std::atan2(d.z, flat(d)), 5);
    return in;
}

GameInput Bot::look(Vec3 at) {
    GameInput in;
    const Vec3 d = at - game_.playerEye();
    turn(in, std::atan2(d.y, d.x), std::atan2(d.z, flat(d)), 5);
    return in;
}

GameInput Bot::straight(Vec3 goal) {
    GameInput in;
    const Vec3 feet = game_.playerFeet(), d = goal - feet;
    turn(in, std::atan2(d.y, d.x), 0, 6);
    const float off = std::remainder(std::atan2(d.y, d.x) - game_.yaw(), 2 * kPi);
    in.forward = std::cos(off), in.right = -std::sin(off), in.sprint = flat(d) > 300;
    if (game_.climbing() && d.z < -20) in.forward = -in.forward, in.right = -in.right;  // down a ladder leads away from it
    watchProgress();
    if (breaks(in, goal)) return in;
    if (const std::string p = game_.hud().prompt; stuck_ > 0.1f && (p == "Open" || p == "Unlock" || p == "Grind the lock open")) in.use = int(time() * 6) % 2 == 0;
    if (stuck_ > 0.4f) in.jump = int(time() * 3) % 2 == 0;
    if (stuck_ > 1.2f) startAround();
    goAround(in);
    duck(in, goal);
    return in;
}

// Past what is in the way, now on one side and now on the other.
// Trembling between two rocks is no progress either.
void Bot::watchProgress() {
    const Vec3 feet = game_.playerFeet();
    // On a ladder one may hang without getting anywhere too; a jump lets go of it.
    if (flat(feet - lastFeet_) > 10 || (game_.climbing() && std::fabs(feet.z - lastFeet_.z) > 10)) lastFeet_ = feet, stuck_ = 0;
    else stuck_ += kStep;
}

bool Bot::breaks(GameInput& in, Vec3 to) {
    if (stuck_ > 0.3f) boards_ = 1.5f;
    if ((boards_ -= kStep) <= 0 || game_.hud().clip <= 0) return false;
    const Vec3 eye = game_.playerEye(), feet = game_.playerFeet(), on = normalize(Vec3{to.x - feet.x, to.y - feet.y, 0}, {1, 0, 0});
    for (const Entity& e : game_.world().entities()) {
        if ((e.className != "idProp_Breakable" && e.className != "idDamageableEntity") || !e.present()) continue;
        Aabb box = game_.solids().boxOf(e.id);
        if (!box.valid()) continue;
        const Vec3 middle = box.center();
        box.min = box.min - Vec3{45, 45, 90}, box.max = box.max + Vec3{45, 45, 0};
        if (!box.overlaps({feet, feet}) || dot(middle - feet, on) <= 0) continue;
        // Not through a grille or a wall.
        TraceHit hit;
        EntityId what = kNoEntity;
        if (game_.solids().trace(eye, middle, kShotContents, hit, &what) && what != e.id) continue;
        const Vec3 d = middle - eye;
        turn(in, std::atan2(d.y, d.x), std::atan2(d.z, flat(d)), 5);
        in.forward = in.right = 0, in.jump = in.sprint = false;
        in.fire = turnedTo(0.03f) && int(time() * 6) % 2 == 0;
        return true;
    }
    return false;
}

void Bot::startAround() {
    ++tries_;
    side_ = -side_, sideways_ = 0.2f + 0.15f * float(tries_ % 5), around_ = sideways_ + 1.2f, stuck_ = 0.5f;
    yaw_ = game_.yaw();
}

void Bot::goAround(GameInput& in) {
    if (around_ <= 0) return;
    around_ -= kStep;
    in.sprint = false, in.yaw = clampf(std::remainder(yaw_ - game_.yaw(), 2 * kPi), person_ ? -person_->turn * kStep : -0.1f, person_ ? person_->turn * kStep : 0.1f);
    // A step back and to the side, then ahead with a jump.
    const bool ahead = around_ < 1.2f;
    in.forward = ahead ? 1.0f : -0.6f, in.right = ahead ? 0 : side_;
    in.jump = ahead && int(time() * 6) % 2 == 0;
    in.crouch = tries_ % 4 >= 2;  // there may be something overhead
    if (around_ <= 0) repath_ = 0, stuck_ = 0.5f;
}

void Bot::duck(GameInput& in, Vec3 to) const {
    const Vec3 feet = game_.playerFeet();
    Vec3 d = to - feet;
    d.z = 0;
    // Nor where it goes up something that one has to jump onto.
    if (length(d) < 1 || game_.climbing() || to.z - feet.z > 22) return;
    d = d * (1 / length(d));
    const auto shut = [&](Vec3 a, Vec3 b) {
        TraceHit hit;
        return game_.solids().trace(a, b, kContentsSolid | kContentsPlayerClip, hit);
    };
    bool low = shut(feet + Vec3{0, 0, 80}, feet + d * 60 + Vec3{0, 0, 80}) && !shut(feet + Vec3{0, 0, 24}, feet + d * 60 + Vec3{0, 0, 24}) && !shut(feet + Vec3{0, 0, 46}, feet + d * 60 + Vec3{0, 0, 46});
    for (const float at : {-20.f, 0.f, 20.f}) low |= shut(feet + d * at + Vec3{0, 0, 40}, feet + d * at + Vec3{0, 0, 86});
    if (low) in.crouch = true, in.jump = in.sprint = false;
}

GameInput Bot::fromStand() {
    GameInput in;
    trigger_ -= kStep;
    if (game_.phase() != Game::Phase::Playing || !game_.playerAlive()) return in;
    const HudState hud = game_.hud();
    in.reload = hud.clip <= 0 && hud.reserve > 0 && !hud.reloading;
    const Bandit* best = nullptr;
    Vec3 at;
    float distance = 1e9f;
    for (const std::unique_ptr<Bandit>& b : game_.bandits()) {
        const Entity* e = game_.world().get(b->entity());
        if (!e || !e->present() || b->dead() || !b->quarry()) continue;
        const float d = length(b->chest() - game_.playerEye());
        if (d >= distance) continue;
        // Nor through a vehicle.
        const auto clear = [&](Vec3 p) {
            float part;
            Vec3 normal;
            for (const Target* t : game_.targets())
                if (length(t->middle() - p) < 400 && t->hitBy(game_.playerEye(), p, part, normal)) return false;
            return game_.solids().sees(game_.playerEye(), p);
        };
        const bool chest = clear(b->chest());
        if (chest || clear(b->eye())) best = b.get(), distance = d, at = chest ? b->chest() : b->eye();
    }
    if (!best) {
        watching_ = 0, repath_ -= kStep;
        // From somewhere else up there somebody may be in sight.
        const Vec3 feet = game_.playerFeet(), up = game_.playerEye() - feet;
        const auto stands = [&](Vec3 p) {
            TraceHit hit;
            const SolidWorld& level = game_.assets().solids;
            return !traceSegment(level.model(), feet + Vec3{0, 0, 40}, p + Vec3{0, 0, 40}, kContentsSolid | kContentsPlayerClip, hit) && traceSegment(level.model(), p + Vec3{0, 0, 40}, p - Vec3{0, 0, 24}, kContentsSolid | kContentsPlayerClip, hit);
        };
        if (repath_ <= 0) {
            repath_ = 1, pathGoal_ = feet;
            for (float far = 40; far <= 280 && !(lengthSq(pathGoal_ - feet) > 0); far += 40)
                for (int k = 0; k < 16 && !(lengthSq(pathGoal_ - feet) > 0); ++k) {
                    const Vec3 way{std::cos(float(k) * kPi / 8), std::sin(float(k) * kPi / 8), 0};
                    bool whole = true;
                    for (float d = 20; d <= far && whole; d += 20) whole = stands(feet + way * d);
                    if (!whole) continue;
                    for (const std::unique_ptr<Bandit>& b : game_.bandits()) {
                        const Entity* e = game_.world().get(b->entity());
                        if (e && e->present() && !b->dead() && b->quarry() && game_.solids().sees(feet + way * far + up, b->chest())) pathGoal_ = feet + way * far;
                    }
                }
        }
        const Vec3 way = pathGoal_ - feet;
        if (flat(way) > 8 && flat(way) < 300) {
            const float off = std::remainder(std::atan2(way.y, way.x) - game_.yaw(), 2 * kPi);
            in.forward = std::cos(off), in.right = -std::sin(off);
        }
        return in;
    }
    // By what shows: the sight sways with the hand.
    const GameView view = game_.view();
    const Vec3 d = at - game_.playerEye();
    const float aside = std::remainder(std::atan2(d.y, d.x) - view.yaw, 2 * kPi), above = std::atan2(d.z, flat(d)) - view.pitch;
    turn(in, game_.yaw() + aside, game_.pitch() + above, 3);
    in.aim = !hud.reloading;
    // As steady as a hand is: within the width of a chest.
    const float off = std::max(std::fabs(aside), std::fabs(above));
    watching_ = off * distance < 14 ? watching_ + kStep : 0;
    if (watching_ > 0.25f && hud.aim > 0.95f && trigger_ <= 0 && hud.clip > 0 && !hud.reloading) in.fire = true, trigger_ = 0.5f;
    return in;
}

int Bot::seenFrom(Vec3 feet, int enough) const {
    int n = 0;
    for (const Target* t : game_.targets()) {
        const Vec3 at = t->middle(), way = feet + Vec3{0, 0, 60} - at;
        const float d = length(way);
        if (t->hostile() && d < 1200 && d > t->radius() && game_.solids().sees(at + way * (t->radius() / d), feet + Vec3{0, 0, 60}) && ++n >= enough) return n;
    }
    for (const std::unique_ptr<Bandit>& b : game_.bandits()) {
        const Entity* e = game_.world().get(b->entity());
        if (!e || !e->present() || b->dead() || b->friendly() || length(b->feet() - feet) > 2500) continue;
        for (const float up : {30.0f, 64.0f})
            if (game_.solids().sees(b->eye(), feet + Vec3{0, 0, up})) {
                if (++n >= enough) return n;
                break;
            }
    }
    return n;
}

void Bot::feel() {
    const float health = game_.hud().health;
    sore_ = std::max(0.0f, sore_ - 12 * kStep) + std::max(0.0f, health_ - health);
    health_ = health;
}

bool Bot::card(Vec3& at, float& far) {
    NavOptions o;
    o.maxDrop = 420, o.snapDistance = 110;
    std::vector<Aabb> closed = game_.solids().obstacles(Mover::Player);
    closed.insert(closed.end(), shut_.begin(), shut_.end());
    o.obstacles = closed.data(), o.obstacleCount = closed.size();
    // Whoever is shown a recipe takes it, even if it lies off the way, and parts close by.
    far = std::max(collects, person_ ? 1500.0f : 0);
    EntityId which = kNoEntity;
    for (const Entity& e : game_.world().entities()) {
        if (!e.present() || length(e.origin - game_.playerFeet()) > far || !((collects > 0 && e.fields.text("inventoryDecl").find("collectorcard") != std::string::npos) || (person_ && (e.fields.text("inventoryDecl").rfind("inventory/recipes/", 0) == 0 || (length(e.origin - game_.playerFeet()) < 500 && e.fields.text("inventoryDecl").rfind("inventory/ingredients/", 0) == 0))))) continue;
        if (const auto went = cards_.find(e.id); went != cards_.end() && went->second >= 3) continue;
        NavPath way;
        if (!game_.assets().nav.findPath(game_.playerFeet(), e.origin, o, scratch_, way) || !way.complete || way.points.empty() || length(way.points.back().position - e.origin) > 110) continue;
        float all = 0;
        for (size_t k = 1; k < way.points.size(); ++k) all += length(way.points[k].position - way.points[k - 1].position);
        if (all < far) far = all, which = e.id, at = e.origin;
    }
    if (which != kNoEntity) ++cards_[which];
    return which != kNoEntity;
}

// Rounds and the like that lie near, when nobody has been about for a while.
bool Bot::gathers(Vec3& at) {
    if (quiet_ < 1.5f) return false;
    if (search_ <= 0) {
        if (searched_.size() > 60) searched_.clear();
        if ((collects > 0 || person_) && (cardLook_ -= 1) <= 0) {
            cardLook_ = 2;
            if (float far = 0; card(thing_, far)) return search_ = 8 + far / 100, forCard_ = true, at = thing_, true;
        }
        forCard_ = false;
        if (!find(450, searched_, thing_)) return quiet_ = 0, false;  // looks again a little later
        search_ = 6, item_ = lies(thing_);
    }
    search_ -= kStep;
    Vec3 still;
    if (forCard_ && search_ > 0 && !noWay_ && lies(thing_)) return at = thing_, true;
    if (forCard_) return search_ = 0, false;
    if (item_ && !lies(thing_)) return search_ = 0, false;  // taken; what lies beside it is next
    if (search_ <= 0 || noWay_ || !find(length(thing_ - game_.playerFeet()) + 1, searched_, still) || length(still - thing_) > 5) return searched_.push_back(thing_), search_ = 0, false;
    return at = thing_, true;
}

bool Bot::turnsAside(Vec3& at) {
    if (!person_) return false;
    if (search_ <= 0) {
        forCard_ = false;
        if ((cardLook_ -= kStep) > 0) return false;
        cardLook_ = 2;
        float far = 0;
        if (!card(thing_, far)) return false;
        search_ = 8 + far / 100, forCard_ = true;
    }
    if (!forCard_) return false;
    search_ -= kStep;
    if (noWay_ || !lies(thing_)) return search_ = 0, false;
    return at = thing_, true;
}

bool Bot::flees() {
    if (habits.stands || (habits.runs && !mustFight)) return false;
    if (!able || hiding_) return able;
    noHide_ -= kStep;
    return noHide_ <= 0 && game_.hud().health <= (person_ ? person_->hidesAt : 55) && seenFrom(game_.playerFeet());
}

bool Bot::hides(GameInput& in) {
    const HudState hud = game_.hud();
    const Vec3 feet = game_.playerFeet();
    const NavMesh& nav = game_.assets().nav;
    noHide_ -= kStep;
    if (nav.empty() || habits.stands || (habits.runs && !mustFight)) return false;
    if (!hiding_) {
        const bool empty = hud.clip <= 0 && hud.reserve > 0 && !person_;
        const float low = person_ ? person_->hidesAt : 55;
        if (noHide_ > 0 || (hud.health > low && (person_ || sore_ < 30) && !empty)) return false;
        const int seen = seenFrom(feet, 2);
        // One alone, when it has only been scratched, is better shot at.
        if (!seen || (seen < 2 && hud.health > 65 && !empty)) return false;
        NavOptions o;
        o.maxDrop = 100, o.snapDistance = 60;
        std::vector<Aabb> shut = dangers();
        for (const Aabb& b : game_.solids().obstacles(Mover::Player)) shut.push_back(b);
        o.obstacles = shut.data(), o.obstacleCount = shut.size();
        float best = 900;
        const auto from = [&](Vec3 p) {  // how far they are from there
            float d = 2000;
            for (const std::unique_ptr<Bandit>& b : game_.bandits()) {
                const Entity* e = game_.world().get(b->entity());
                if (e && e->present() && !b->dead() && !b->friendly()) d = std::min(d, length(b->feet() - p));
            }
            return d;
        };
        const float now = from(feet);
        NavPath way;
        for (const float r : {120.0f, 240.0f, 400.0f, 600.0f})
            for (int k = 0; k < 12; ++k) {
                const float a = float(k) * kPi / 6;
                const NavHit spot = nav.nearest(feet + Vec3{std::cos(a), std::sin(a), 0} * r, 60);
                if (!spot || length(spot.position - feet) >= best || seenFrom(spot.position)) continue;
                if (!nav.findPath(feet, spot.position, o, scratch_, way) || !way.complete) continue;
                float l = 0;
                for (size_t i = 1; i < way.points.size(); ++i) l += length(way.points[i].position - way.points[i - 1].position);
                if (from(spot.position) < now) continue;  // right beside them it would only be found
                if (l < best) best = l, hideAt_ = spot.position, path_ = way, hiding_ = true;
            }
        if (!hiding_) return noHide_ = 2, false;
        next_ = 1, hideFor_ = 25, repath_ = 1e9f;
        game_.log("test player hides with health " + std::to_string(int(hud.health)) + ", " + std::to_string(int(best)) + " away");
    }
    hideFor_ -= kStep;
    const bool there = flat(hideAt_ - feet) < 30;
    in.heal = hud.health < (person_ ? 50 : 70) && int(time() * 4) % 2 == 0;
    in.reload = hud.clip < 20 && hud.reserve > 0 && !hud.reloading;
    // Until it is well again. Whoever has found it is dealt with first.
    const bool found = there && seenFrom(feet);
    if (hideFor_ <= 0 || (hud.health > (person_ ? person_->wellAt : 90) && hud.clip > 0 && !hud.reloading) || found) return game_.log(std::string("test player ") + (found ? "is found" : "comes out") + " with health " + std::to_string(int(hud.health))), hiding_ = false, noHide_ = found ? 7 : 1.5f, sore_ = 0, repath_ = 0, path_.points.clear(), false;
    if (!there) follow(in, hideAt_), in.sprint = true;
    return true;
}

void Bot::learns() {
    if (knowsShields && (blastWait_ -= kStep) <= 0) blastWait_ = 0.5f, blast_ = readiesBlast();
    if (knowsShields || !able) return;
    const bool fell = !game_.playerAlive();
    const Story* s = game_.story();
    const Bandit* by = fell ? game_.banditAt(game_.felledBy()) : nullptr;
    knowsShields = (by && by->bearsShield()) || (s && (s->gameState("hint/own/shield") > 0 || s->gameState("hint/own/shield_again") > 0));
    if (knowsShields) game_.log("test player knows about shields");
}

bool Bot::emptyGuns() const {
    const std::vector<Inventory::Weapon> all = game_.inventory().weapons();
    WeaponDef d;
    return std::none_of(all.begin(), all.end(), [&](const Inventory::Weapon& w) { return left(w) > 0 && readWeapon(*game_.assets().decls, w.name, d) && !d.melee; });
}

// A newcomer who has nothing else to shoot takes a rocket for anybody, from far enough away.
bool Bot::onlyLauncher() const {
    int rounds = 0;
    const std::vector<Inventory::Weapon> all = game_.inventory().weapons();
    WeaponDef d;
    return habits.newcomer && launcher(rounds) >= 0 && rounds > 0 && std::none_of(all.begin(), all.end(), [&](const Inventory::Weapon& w) { return left(w) > 0 && readWeapon(*game_.assets().decls, w.name, d) && d.hitscan && !d.melee; });
}

bool Bot::stepsBack(GameInput& in) {
    backs_ += kStep;
    in.forward = -1, in.right = std::fmod(backs_, 6.0f) < 3 ? 0.7f : -0.7f;  // along a wall, one way and the other
    return true;
}

// A launcher is the thing for a shield, and for somebody big, from where its blast does not reach him.
bool Bot::takesLauncher(GameInput& in, const Bandit& who) {
    const float away = length(who.feet() - game_.playerFeet());
    const Entity* const body = game_.world().get(who.entity());
    const float health = body && body->actor ? body->actor->health : 0;
    const bool shield = knowsShields && who.behindShield(), big = person_ && health > kBig;
    if (change_ > 0 || habits.firstGun) return false;
    if (person_ && !shield && !big && health < kBig / 2) {
        // Not a rocket for each of the small ones.
        int rounds = 0;
        const int bursts = launcher(rounds), gun = bursts >= 0 && game_.inventory().weapons()[size_t(bursts)].name == game_.inventory().heldName() ? strongest(0) : -1;
        if (gun >= 0) return in.weapon = gun, change_ = 1.5f, true;
    }
    if (!shield && !big && onlyLauncher()) return away <= 1500 && (drawsLauncher(in, away) || stepsBack(in));
    return (shield || big) && away <= (shield ? 1200 : 1500) && drawsLauncher(in, away);
}

const Target* Bot::core(const Target* gun) {
    World& w = game_.world();
    if (coresOf_ != w.map()) {
        coresOf_ = w.map(), cores_.clear(), core_.id = kNoEntity;
        std::vector<std::pair<std::string, std::string>> fed;
        for (const Entity& e : w.entities())
            if (e.className == "idTurret") fed.push_back({e.name, e.name});
        for (size_t i = 0; i < fed.size() && fed.size() < 400; ++i)
            for (const Entity& e : w.entities())
                if (e.className == "idRegimeTile" && std::none_of(fed.begin(), fed.end(), [&](const auto& f) { return f.first == e.name; }) && std::any_of(e.targets.begin(), e.targets.end(), [&](const std::string& t) { return sameName(t, fed[i].first); }))
                    fed.push_back({e.name, std::string(fed[i].second)}), cores_.push_back({e.id, fed.back().second});
    }
    if ((coreLook_ -= kStep) > 0 && core_.id == kNoEntity) return nullptr;
    const Entity* const fires = gun ? w.get(gun->entity()) : nullptr;
    coreLook_ = 0.3f, core_.id = kNoEntity;
    float best = 900;
    for (const auto& [id, feeds] : cores_) {
        const Entity* const e = w.get(id);
        if ((fires && fires->name != feeds) || !e || !e->target || !Openers::isLiveCore(w, *e)) continue;
        const Aabb b = e->target->bounds(e->origin, e->axis);
        const Vec3 way = game_.playerEye() - b.center();
        const float d = length(way), r = 0.6f * std::min(b.extent().x, b.extent().y);
        if (d < best && d > r && std::fabs(way.z) < 200 && game_.solids().sees(b.center() + way * (r / d), game_.playerEye())) best = d, core_.id = id, core_.at = b.center(), core_.wide = r;
    }
    return core_.id == kNoEntity ? nullptr : &core_;
}

bool Bot::drawsLauncher(GameInput& in, float away) {
    if (habits.firstGun) return false;
    const std::vector<Inventory::Weapon> all = game_.inventory().weapons();
    for (size_t i = 0; i < all.size(); ++i) {
        WeaponDef d;
        ProjectileDef what;
        if (left(all[i]) <= 0 || all[i].name == game_.inventory().heldName() || !readWeapon(*game_.assets().decls, all[i].name, d) || d.hitscan || d.melee) continue;
        if (readProjectile(*game_.assets().decls, d.projectile, what) && what.blast > 0 && away > 1.5f * what.blastRadius) return in.weapon = int(i), change_ = 1.5f, true;
    }
    return false;
}

// Nothing that goes off later at somebody who will be here by then.
bool Bot::mayThrowAt(const Bandit* who) {
    if (person_ && who && (!who->electric() || savesEmps) && game_.inventory().throwable() == kEmpGrenade) {
        for (const auto& [item, n] : game_.inventory().state().items)
            if (n > 0 && isThrowable(item) && item != kEmpGrenade) return game_.selectThrowable(item) && mayThrowAt(who);
        return false;
    }
    if (!person_ || !who || !who->weapon().melee) return true;
    const auto bursts = [&](const std::string& item) {
        ProjectileDef p;
        return readProjectile(*game_.assets().decls, projectileOf(*game_.assets().decls, item), p) && p.blast > 0;
    };
    if (!bursts(game_.inventory().throwable())) return true;
    for (const auto& [item, n] : game_.inventory().state().items)
        if (n > 0 && isThrowable(item) && !bursts(item)) return game_.selectThrowable(item);
    return false;
}

bool Bot::readiesBlast() {
    DeclLibrary& decls = *game_.assets().decls;
    for (const auto& [item, n] : game_.inventory().state().items) {
        ProjectileDef p;
        if (n > 0 && isThrowable(item) && readProjectile(decls, projectileOf(decls, item), p) && p.blast > 0) return game_.selectThrowable(item);
    }
    return false;
}

// Round him, near enough to be faster than he turns and out of reach of his kicks, until there is something to hit.
bool Bot::outflanks(GameInput& in, const Bandit& who) {
    if (!knowsShields || !who.behindShield() || habits.stands) return false;
    // What bursts gets him from the front.
    if (ProjectileDef what; !game_.gun().def().hitscan && readProjectile(*game_.assets().decls, game_.gun().def().projectile, what) && what.blast > 0) return false;
    // Nor while somebody else has him in sight: whoever goes round the one has the other before him.
    for (const std::unique_ptr<Bandit>& b : game_.bandits())
        if (b.get() != &who && !b->dead() && b->fighting() && !b->friendly() && length(b->feet() - game_.playerFeet()) < 1200 && game_.solids().sees(b->eye(), game_.playerEye())) return false;
    const Vec3 feet = game_.playerFeet(), d = who.feet() - feet;
    const float away = flat(d), off = std::remainder(std::atan2(-d.y, -d.x) - who.yaw(), 2 * kPi);
    // Where he does not get round him in a while he shoots at the shield instead, which breaks in the end.
    // A newcomer does not go on for ever for the sake of a round now and then.
    if (std::fabs(off) > Bandit::kShieldHalf + 0.05f) circled_ = habits.newcomer ? std::max(0.0f, circled_ - kStep) : 0;
    else if ((circled_ += kStep) > kCircles) {
        if (circled_ > 3 * kCircles) circled_ = 0;
        return false;
    }
    // Once there is something to hit he fires, and goes on round him, who turns after him.
    const bool open = std::fabs(off) > Bandit::kShieldHalf + 0.05f;
    in.fire &= open;
    in.throwItem = false;
    if (!open && throw_ <= 0 && away > 200 && away < 800 && watching_ > 0.3f && std::fabs(offYaw_) < 0.06f && blast_) {
        in.aim = false, in.throwItem = true, throw_ = person_ ? person_->throwsEvery : 5, burning_ = 3.3f;
        return true;
    }
    in.aim = in.sprint = false;
    // With something that bursts in hand he keeps off and throws it as soon as he may.
    if (!open && blast_ && burning_ <= 0 && away < 700 && throw_ < 4) return in.forward = away < 260 ? -1.0f : 0.0f, in.right = strafe_ * 0.5f, true;
    // Not into his own grenade.
    if ((burning_ -= kStep) > 0) return in.right = strafe_ * 0.8f, in.forward = away < 330 ? -1.0f : 0.0f, true;
    // Along a way that leads to beside him, but with the eyes on him.
    const NavMesh& nav = game_.assets().nav;
    if ((roundFor_ -= kStep) <= 0 && !nav.empty()) {
        roundFor_ = 0.3f;
        NavOptions o;
        o.snapDistance = 60;
        std::vector<Aabb> shut = dangers();
        for (const Aabb& b : game_.solids().obstacles(Mover::Player)) shut.push_back(b);
        const Vec3 half{80, 80, 0};  // his kicks reach that far
        shut.push_back({who.feet() - half, who.feet() + half + Vec3{0, 0, 90}});
        o.obstacles = shut.data(), o.obstacleCount = shut.size();
        float best = 1e9f, chosen = 0;
        NavPath way;
        round_.points.clear(), roundNext_ = 1;
        for (const float side : {1.7f, -1.7f}) {
            const float a = who.yaw() + side;
            const NavHit to = nav.nearest(who.feet() + Vec3{std::cos(a), std::sin(a), 0} * 165, 60);
            if (!to || !nav.findPath(feet, to.position, o, scratch_, way) || !way.complete) continue;
            float l = 0;
            for (size_t i = 1; i < way.points.size(); ++i) l += length(way.points[i].position - way.points[i - 1].position);
            if (side * roundSide_ < 0) l += 150;  // not to and fro
            if (l < best) best = l, round_ = way, chosen = side;
        }
        roundSide_ = chosen;
    }
    while (roundNext_ < round_.points.size() && flat(round_.points[roundNext_].position - feet) < 25) ++roundNext_;
    if (roundNext_ < round_.points.size()) {
        const Vec3 to = round_.points[roundNext_].position - feet;
        const float a = std::remainder(std::atan2(to.y, to.x) - game_.yaw(), 2 * kPi);
        in.forward = std::cos(a), in.right = -std::sin(a);
    } else if (nav.empty() || !nav.nearest(feet, 60)) {
        // Where there are no paths, as on some bridges, straight to beside him, as far as there is floor and nothing in the way.
        const auto free = [&](Vec3 way) {
            TraceHit hit;
            const Vec3 to = feet + way * 60 + Vec3{0, 0, 40};
            return !game_.solids().trace(feet + Vec3{0, 0, 40}, to, kContentsSolid | kContentsPlayerClip, hit) &&
                   game_.solids().trace(to, to - Vec3{0, 0, 140}, kContentsSolid | kContentsPlayerClip, hit);
        };
        const float turns = off > 0 ? 1.0f : -1.0f;
        for (const float side : {turns, -turns}) {
            // On a circle around him, and nearer meanwhile.
            const Vec3 ahead = normalize(Vec3{d.x, d.y, 0}), across = Vec3{ahead.y, -ahead.x, 0} * -side;
            const Vec3 way = normalize(across + ahead * (away > 220 ? 0.7f : away < 130 ? -0.7f : 0.0f));
            const Vec3 go = free(way) ? way : across;
            if (!free(go)) continue;
            const float a = std::remainder(std::atan2(go.y, go.x) - game_.yaw(), 2 * kPi);
            in.forward = std::cos(a), in.right = -std::sin(a);
            break;
        }
    }
    return true;
}

// On the roof of what somebody sits in, such as a booth that came up under one's feet, he is never seen: down from there.
bool Bot::stepsDown(GameInput& in, Vec3 goal) {
    const Vec3 feet = game_.playerFeet();
    if (down_ <= 0) {
        above_ = flat(goal - feet) < 60 && goal.z < feet.z - 80 ? above_ + kStep : 0;
        if (above_ < 2) return false;
        above_ = 0;
        for (int k = 0; k < 8 && down_ <= 0; ++k) {
            const float a = game_.yaw() + float(k) * kPi / 4;
            const Vec3 off = feet + Vec3{std::cos(a), std::sin(a), 0} * 110, up{0, 0, 40};
            TraceHit hit;
            if (game_.solids().trace(feet + up, off + up, kContentsSolid | kContentsPlayerClip, hit) || !game_.solids().trace(off + up, off - Vec3{0, 0, 300}, kContentsSolid | kContentsPlayerClip, hit)) continue;
            if (hit.position.z < feet.z - 40 && game_.assets().nav.nearest(hit.position, 60)) down_ = 2, downYaw_ = a, downFrom_ = feet.z;
        }
        if (down_ <= 0) return false;
    }
    down_ = feet.z < downFrom_ - 40 ? 0 : down_ - kStep;
    turn(in, downYaw_, 0, 6);
    if (std::fabs(offYaw_) < 0.3f) in.forward = 1;
    path_.points.clear(), repath_ = 0;
    return true;
}

GameInput Bot::toward(Vec3 goal, bool fight) {
    GameInput in;
    const Vec3 feet = game_.playerFeet();
    closer_ -= kStep, trigger_ -= kStep, repath_ -= kStep, strafeFor_ -= kStep;
    if (game_.phase() == Game::Phase::Cinematic || game_.riding()) {
        path_.points.clear();
        return in;
    }
    learns();
    if (!game_.playerAlive()) return hiding_ = viewing_ = false, search_ = 0, noHide_ = 0, health_ = 0, path_.points.clear(), repath_ = 0, in;
    const HudState hud = game_.hud();
    feel();
    if (person_) in.heal = lowFor_ > person_->healsAfter && int(time() * 4) % 2 == 0;
    else in.heal = hud.health < 45 && (!able || hud.health < 25 || !seenFrom(game_.playerFeet())) && int(time() * 4) % 2 == 0;

    const std::vector<Aabb> hot = dangers();
    if (thrifty || able) rearm(in);
    seek_ -= kStep;
    if (able && fight && hides(in)) return keepOut(in, hot), in;
    // Without rounds it is better to keep going.
    Bandit* enemy = fight && (hud.clip + hud.reserve > 0 || (able && habits.newcomer && hud.throwables > 0 && emptyGuns())) ? nearest(true) : nullptr;
    if (enemy && hud.clip + hud.reserve <= 0 && enemy->feet().z - feet.z <= 100) enemy = nullptr;  // that one he can strike
    // With nothing left to fire it hits whoever stands before it.
    if (const Bandit* close = able && fight && !enemy && hud.clip + hud.reserve <= 0 ? nearest(true) : nullptr; close && length(close->feet() - feet) < 95) {
        const Vec3 d = close->chest() - game_.playerEye();
        turn(in, std::atan2(d.y, d.x), std::atan2(d.z, flat(d)), 6);
        in.forward = flat(d) > 50 ? 1.0f : 0.0f;
        if (trigger_ <= 0 && std::fabs(offYaw_) < (person_ ? 0.25f : 0.0999f)) in.melee = true, trigger_ = 0.6f;
        path_.points.clear();
        return in;
    }
    gunFor_ = gunFor_ > 3 ? (gunFor_ > 23 ? 0 : gunFor_ + kStep) : gunFor_;
    const Target* gun = able && gunFor_ <= 3 && fight && !enemy && hud.clip + hud.reserve > 0 ? this->gun() : nullptr;
    // One on a wall that fires at him comes before somebody farther off, or behind a shield.
    if (person_ && enemy && gunFor_ <= 3 && sore_ > 0)
        if (const Target* t = this->gun(); t && (enemy->behindShield() || length(t->middle() - feet) < length(enemy->feet() - feet))) gun = t, enemy = nullptr;
    if (person_ && able && fight && !enemy && hud.clip + hud.reserve > kKept)
        if (const Target* c = core(gun)) gun = c;
    // A bomb that comes nearer is shot before anybody else is.
    if (able && fight && hud.clip + hud.reserve > 0)
        for (const Target* t : game_.targets()) {
            const Entity* const e = game_.world().get(t->entity());
            const Vec3 way = game_.playerEye() - t->middle();
            const float d = length(way);
            if (e && e->className == "idSplineFollower" && d < 1100 && d > t->radius() && (!enemy || d < 1.5f * length(enemy->feet() - feet)) && game_.solids().sees(t->middle() + way * (t->radius() / d), game_.playerEye()) && game_.solids().shootsPast(game_.playerEye(), t->middle() + way * (t->radius() / d)) && (!gun || enemy || d < length(gun->middle() - game_.playerEye()))) gun = t, enemy = nullptr;
        }
    if (enemy || gun) {
        watching_ += kStep;
        if (gun) gunFor_ = person_ && (hud.hitMark > 0 || gun == &core_) ? 0 : gunFor_ + kStep;  // as long as it does something
        // Shots that do nothing for a while: he is too far away.
        vain_ = hud.hitMark > 0 ? 0 : vain_ + kStep;
        if (vain_ > 6) vain_ = 0, closer_ = 8;
        Vec3 at = gun ? gun->middle() : game_.solids().sees(game_.playerEye(), enemy->chest()) && game_.solids().shootsPast(game_.playerEye(), enemy->chest()) ? enemy->chest() : enemy->feet() + (enemy->eye() - enemy->feet()) * 0.88f;
        if (able && enemy && !person_) headOf(*enemy, at);
        const EntityId who = enemy ? enemy->entity() : kNoEntity;
        const bool walks = (sore_ > 0 || !person_) && !habits.stands;  // a person stands still to shoot, unless it hurts
        if (person_) {
            if (std::exchange(aimsAt_, who) != who || watching_ <= kStep) aim_.begin(*person_);
            aim_.step(*person_, walks, kStep, rng_);
        }
        const Vec3 d = at - game_.playerEye();
        turn(in, std::atan2(d.y, d.x) + (person_ ? aim_.yaw() : 0), std::atan2(d.z, flat(d)) + (person_ ? aim_.pitch() : 0), 5);
        const float off = std::fabs(std::remainder(std::atan2(d.y, d.x) - game_.yaw(), 2 * kPi));
        in.aim = length(d) > 300;
        throw_ -= kStep;
        const bool core = gun == &core_;
        // Those he made for the turrets he keeps for them.
        if ((gun ? core || gun->entity() != kNoEntity : enemy->electric() && !savesEmps) && game_.inventory().count(kEmpGrenade) > 0) game_.selectThrowable(kEmpGrenade);
        // With no round left, whoever stands out of reach above him gets what can be thrown, from some way off.
        const bool throwsAll = able && habits.newcomer && enemy && hud.throwables > 0 && enemy->feet().z - game_.playerFeet().z > 100 && emptyGuns();
        if (throwsAll && length(d) < 350) return stepsBack(in), in.fire = false, in;
        if (able && hud.throwables > 0 && throw_ <= 0 && watching_ > 0.3f && off < 0.05f && length(d) > 180 && length(d) < 900 && (mayThrowAt(enemy) || throwsAll)) return in.aim = false, in.throwItem = true, throw_ = person_ ? person_->throwsEvery : 2.5f, in;
        if (able && game_.gun().def().automatic) {
            // Half a second at a time, so that the kick does not carry it away.
            const float wide = std::max(person_ ? person_->fires : 0.04f, 14 / std::max(60.0f, length(d)));
            in.fire = watching_ > 0.3f && off < wide && hud.clip > 0 && !hud.reloading && std::fmod(watching_, 0.75f) < 0.5f;
        } else if (watching_ > 0.3f && off < (person_ ? person_->fires : 0.04f) && trigger_ <= 0 && hud.clip > 0 && !hud.reloading) in.fire = true, trigger_ = 0.32f;
        // What bursts is not for somebody close by, nor for a railing right before him that he only sees past.
        const Target* const aimedGun = gun;
        const WeaponDef& gun = game_.gun().def();
        const auto burstsHere = [&](float radius) {
            const Vec3 eye = game_.playerEye(), way = d * std::min(1.0f, 1.3f * radius / std::max(1.0f, length(d)));
            const float far = length(way), level = std::cos(game_.pitch()) * far;
            // Whom no step back leads away from is shot at from nearer in the end.
            const bool cornered = onlyLauncher() && std::fmod(backs_, 12.0f) > 9;
            return length(d) < (cornered ? 0.7f : 1.3f) * radius || !game_.solids().shootsPast(eye, eye + way) || !game_.solids().shootsPast(eye, eye + Vec3{std::cos(game_.yaw()) * level, std::sin(game_.yaw()) * level, std::sin(game_.pitch()) * far});
        };
        if (ProjectileDef what; !gun.hitscan && readProjectile(*game_.assets().decls, gun.projectile, what) && what.blast > 0 && burstsHere(what.blastRadius)) {
            in.fire = false;
            if (able && onlyLauncher()) return stepsBack(in), in;
            if (change_ <= 0 && hud.ammoKinds > 1) in.nextAmmo = true, change_ = 1.5f;
            else if (change_ <= 0 && !habits.firstGun) in.nextWeapon = true, change_ = 1.5f;
        }
        if (able && enemy && takesLauncher(in, *enemy)) return in;
        if (const Entity* const e = person_ && aimedGun ? game_.world().get(aimedGun->entity()) : nullptr; e && !core && e->className != "idSplineFollower" && change_ <= 0 && length(d) < 1500 && drawsLauncher(in, length(d))) return in;
        if (able && enemy && outflanks(in, *enemy)) {
            in.reload = !in.fire && hud.reserve > 0 && !hud.reloading && 2 * hud.clip < gun.clipSize;
            path_.points.clear();
            return keepOut(in, hot), in;
        }
        if (strafeFor_ <= 0) strafe_ = -strafe_, strafeFor_ = 0.9f;
        in.right = walks ? strafe_ * 0.8f : 0;
        if (length(d) < (able && enemy && enemy->eye().z - enemy->feet().z > 120 ? 450 : 220)) in.forward = -1;  // the large ones reach far
        // Not over an edge.
        const Vec3 side{std::sin(game_.yaw()), -std::cos(game_.yaw()), 0}, ahead{std::cos(game_.yaw()), std::sin(game_.yaw()), 0};
        const auto room = [&](Vec3 way) { return length(game_.assets().nav.walkStraight(feet, feet + way * 45).end - feet) > 30; };
        if (game_.assets().nav.nearest(feet, 20)) {
            if (!room(side * (in.right > 0 ? 1.0f : -1.0f))) in.right = 0;
            if (in.forward < 0 && !room(ahead * -1)) in.forward = 0;
        } else {
            const auto floor = [&](Vec3 way) {
                TraceHit hit;
                const Vec3 to = feet + way * 45 + Vec3{0, 0, 30};
                return game_.solids().trace(to, to - Vec3{0, 0, 130}, kContentsSolid | kContentsPlayerClip, hit);
            };
            if (!floor(side * (in.right > 0 ? 1.0f : -1.0f))) in.right = 0;
            if (in.forward < 0 && !floor(ahead * -1)) in.forward = 0;
        }
        if (habits.stands) in.right = in.forward = 0;
        in.reload = hud.clip <= 0 && hud.reserve > 0 && !hud.reloading;
        if (person_) in.reload = hud.reserve > 0 && !hud.reloading && (emptyFor_ > person_->emptyAfter || reloads_ > 0);
        path_.points.clear();
        keepOut(in, hot);
        return in;
    }
    seesLocked();
    watching_ = 0, quiet_ = nearest(true) ? 0 : quiet_ + kStep;
    if (able && fight && gathers(goal)) fight = false;
    // Behind a fire or bars, but perhaps to be seen from somewhere. First as near as one gets, as some doors open only then.
    if (able && fight && ((noWay_ && next_ >= path_.points.size()) || stuck_ > 1) && seek_ <= 0) {
        seek_ = 2, viewing_ = viewpoint(view_);
        // A shot brings those round who have not noticed anybody. The last rounds are kept: something may have to be shot open.
        if (const Bandit* b = nearest(false); !viewing_ && hud.clip > 0 && hud.clip + hud.reserve > kKept && b && length(b->feet() - feet) < 1400) in.fire = true;
    }
    if (viewing_ && fight) {
        viewFor_ += kStep;
        if (flat(view_ - feet) > 20 && viewFor_ < 6) goal = view_;
        else viewing_ = false, viewFor_ = 0, in.fire = hud.clip > 0 && hud.clip + hud.reserve > kKept;  // the same if he is not to be seen after all
    }
    in.reload = hud.clip <= 6 && hud.reserve > 0 && !hud.reloading;
    if (fight && stepsDown(in, goal)) return in;

    if (repath_ <= 0 || lengthSq(goal - pathGoal_) > 100 * 100) {
        NavOptions o;
        o.maxDrop = 250, o.moves |= navMoveBit(NavMove::Door) | navMoveBit(NavMove::Stairs);
        // Settlers do not step aside, except that one may be the goal.
        std::vector<Aabb> obstacles = hot;
        obstacles.insert(obstacles.end(), shut_.begin(), shut_.end());
        const size_t never = obstacles.size();
        for (const Aabb& b : game_.solids().obstacles(Mover::Player)) obstacles.push_back(b);
        const size_t things = obstacles.size();
        for (const LevelSolids::Body& b : game_.solids().bodies)
            if (flat(b.feet - goal) > 70 && flat(b.feet - feet) > b.radius + 18) obstacles.push_back({b.feet - Vec3{b.radius, b.radius, 0}, b.feet + Vec3{b.radius, b.radius, b.height}});
        o.obstacles = obstacles.data(), o.obstacleCount = obstacles.size();
        o.snapDistance = 160;
        const NavMesh& nav = game_.assets().nav;
        noWay_ = !nav.empty() && !nav.findPath(feet, goal, o, scratch_, path_);
        // Somebody in a doorway may move on.
        if (noWay_ && obstacles.size() > things) o.obstacleCount = things, noWay_ = !nav.findPath(feet, goal, o, scratch_, path_);
        // Some shafts are to be jumped into.
        if (noWay_) o.maxDrop = 420, noWay_ = !nav.findPath(feet, goal, o, scratch_, path_);
        // Some things only go once one has walked up to them.
        if (noWay_ && things > never) o.obstacleCount = never, noWay_ = !nav.findPath(feet, goal, o, scratch_, path_);
        pathGoal_ = goal, next_ = 1, repath_ = 1;
    }
    follow(in, goal);
    keepOut(in, hot);
    return in;
}

// Stands before a locked door and has nothing for it: from then on it is no way anywhere, as long as it stays locked.
void Bot::seesLocked() {
    const bool grinder = game_.inventory().count("inventory/lockgrinder") > 0;
    const auto locked = [&](EntityId id) {
        const Entity* const e = game_.world().get(id);
        DoorLogic* const door = e && e->present() ? doorOf(game_.world().get(id)) : nullptr;
        return !grinder && door && door->locked();
    };
    lockedDoors_.erase(std::remove_if(lockedDoors_.begin(), lockedDoors_.end(), [&](EntityId id) { return !locked(id); }), lockedDoors_.end());
    if (const std::string p = stuck_ > 1.5f && !grinder ? game_.hud().prompt : ""; p == "Locked" || p == "Grind the lock open")
        for (const Entity& e : game_.world().entities())
            if (locked(e.id) && length(game_.solids().boxOf(e.id).center() - game_.playerFeet()) < 150 && std::find(lockedDoors_.begin(), lockedDoors_.end(), e.id) == lockedDoors_.end())
                lockedDoors_.push_back(e.id), repath_ = 0;
    shut_.clear();
    for (const EntityId id : lockedDoors_)
        if (const Aabb box = game_.solids().boxOf(id); box.valid()) shut_.push_back(box);
}

// The way that was found.
void Bot::follow(GameInput& in, Vec3 goal) {
    const Vec3 feet = game_.playerFeet();
    Vec3 to = goal;
    while (next_ < path_.points.size() && flat(path_.points[next_].position - feet) < 22) ++next_;
    if (next_ < path_.points.size()) {
        to = path_.points[next_].position;
        in.jump = path_.points[next_].move == NavMove::BarrierUp && flat(to - feet) < 70;
    }
    const Vec3 d = to - feet;
    if (flat(d) < 6) return;
    const float yaw = std::atan2(d.y, d.x), off = std::remainder(yaw - game_.yaw(), 2 * kPi);
    turn(in, yaw, 0, 6);
    in.forward = std::cos(off), in.right = -std::sin(off);
    in.sprint = flat(goal - feet) > 400;
    // Doors, and whatever else stops it.
    watchProgress();
    if (breaks(in, to)) return;
    if (const std::string p = game_.hud().prompt; stuck_ > 0.1f && (p == "Open" || p == "Unlock" || p == "Grind the lock open")) in.use = int(time() * 6) % 2 == 0;
    if (stuck_ > 0.7f) in.jump = int(time() * 3) % 2 == 0;
    if (stuck_ > 1.4f) startAround();
    goAround(in);
    duck(in, to);
}

}  // namespace rage::game
