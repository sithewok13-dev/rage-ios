#include "engine/game/vehicle/vehicle_combat.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace rage::game {
namespace {

// Ours.
constexpr float kPieceReach = 34;     // armour takes what hits this close to it
constexpr float kBounce = 0.25f, kRub = 0.15f;

const Field* edit(DeclLibrary& decls, const char* type, const std::string& name) {
    const Field* d = name.empty() ? nullptr : decls.find(type, name);
    return d ? d->child("edit") : nullptr;
}
float within(const Field& f, const char* path, float fallback, float least, float most) {
    const double v = f.number(path, fallback);
    return v >= double(least) && v <= double(most) ? float(v) : fallback;
}
bool isModel(const std::string& s, const char* end) { return s.size() > 4 && lowerName(s).compare(s.size() - 4, 4, end) == 0; }

}  // namespace

bool readVehicleWeapon(DeclLibrary& decls, const std::string& name, VehicleWeaponDef& out) {
    out = VehicleWeaponDef();
    out.name = lowerName(name);
    const Field* w = edit(decls, "vehicleweapon", name);
    if (!w) return false;
    out.missile = w->text("vehicleWeaponType") == "VEHICLEWEAPON_MISSILE";
    out.slot = int(within(*w, "weaponSlot", 1, 0, 16));
    out.ammo = lowerName(w->text("initialAmmoDecl"));
    for (const Field* c : w->list("validAmmoClips"))
        if (sameName(c->text("validAmmoDecl"), out.ammo)) out.clipSize = int(within(*c, "clipSize", 0, 0, 1e5f));
    out.interval = std::max(0.02f, (within(*w, "firingInterval", 100, 0, 60000) + within(*w, "addedFiringInterval", 0, 0, 60000)) / 1000);
    out.reload = within(*w, "reloadInterval", 0, 0, 60000) / 1000;
    if (out.reload <= 0) out.clipSize = 0;
    out.range = within(*w, "maxRange", out.range, 1, 1e6f);
    out.lockSeconds = within(*w, "lockTime", 0, 0, 30);
    out.unlockYaw = radians(within(*w, "unlockYaw", 45, 0, 180));
    out.swing = radians(within(*w, "aiMaxAngles.yaw", within(*w, "maxAngles.yaw", 30, 0, 360), 0, 360));
    if (w->number("minAngles.yaw") <= -180) out.swing = kPi;  // it goes all the way round
    out.minPitch = radians(within(*w, "minAngles.pitch", -15, -89, 0)), out.maxPitch = radians(within(*w, "maxAngles.pitch", 15, 0, 89));
    const auto span = [&](const char* least, const char* most, float& a, float& b) {
        const float x = within(*w, least, a, 0.02f, 60), y = within(*w, most, std::max(b, x), 0.02f, 60);
        a = std::min(x, y), b = std::max(x, y);
    };
    span("aiMinDelayTimeSecs", "aiMaxDelayTimeSecs", out.waitMin, out.waitMax);
    span("aiMinFireTimeSecs", "aiMaxFireTimeSecs", out.fireMin, out.fireMax);
    out.model = w->text("handsModelMD6");
    if (out.model.empty()) out.model = w->text("thirdPersonStatic");
    // The one that is called yaw is the joint of the barrels, "pitch".
    out.pitchJoint = w->text("pitchJointName", w->text("yawJointName")), out.spinJoint = w->text("spinJointName");
    out.fireLoop = w->text("beginFireSound"), out.fireEnd = w->text("endFireSound"), out.drySound = w->text("dryFireSound");
    out.acquiring = w->text("acquiringSound"), out.locked = w->text("lockedSound");

    const Field* ammo = edit(decls, "ammo", out.ammo);
    if (!ammo) return false;
    out.displayName = ammo->text("displayName");
    out.projectile = ammo->text("projectileDecl");
    const Field* p = edit(decls, "projectile", out.projectile);
    if (!p) return false;
    out.spread = radians(within(*p, "spread", 0, 0, 45));
    out.fireSound = p->text("fireSound");
    if (!p->boolean("hitscan", true)) {
        out.missile = true;
        out.speed = within(*p, "notHitscanInfo.speed", out.speed, 100, 20000);
        out.explodeSound = p->text("notHitscanInfo.explodeSound"), out.flySound = p->text("notHitscanInfo.flySound");
        out.missileModel = p->text("clientModelName"), out.missileFx = lowerName(p->text("fxDecl"));
    } else {
        out.missile = false;
    }
    if (const Field* d = edit(decls, "damage", p->text("damageDecl"))) {
        out.damage = within(*d, "maxDamage", 0, 0, 1e6f);
        out.damageLeast = std::min(out.damage, within(*d, "minDamage", out.damage, 0, 1e6f));
    }
    if (const Field* d = edit(decls, "damage", p->text("splashDamageDecl")))
        out.blast = within(*d, "maxDamage", 0, 0, 1e6f), out.blastRadius = within(*d, "radius", 0, 0, 5000);
    return out.damage > 0 || out.blast > 0;
}

std::vector<std::string> startingWeapons(DeclLibrary& decls, const std::string& entityDef) {
    const Field* def = edit(decls, "entitydef", entityDef);
    return def ? def->names("startingWeapons") : std::vector<std::string>();
}

bool isUpgradeFor(const std::string& upgrade, const std::string& key) {
    const std::string u = lowerName(upgrade), k = lowerName(key);
    if (u.compare(0, 26, "inventory/vehicleupgrades/") != 0) return false;
    const size_t slash = k.rfind('/');
    const std::string last = slash == std::string::npos ? k : k.substr(slash + 1);
    return !last.empty() && u.find("/" + last + "/", 25) != std::string::npos;
}

std::vector<std::string> weaponsOfUpgrade(DeclLibrary& decls, const std::string& upgrade) {
    std::vector<std::string> out;
    if (const Field* u = edit(decls, "vehicleupgrade", upgrade))
        for (std::string& n : u->names("appendDecl"))
            if (lowerName(n).compare(0, 15, "weapon/vehicle/") == 0) out.push_back(std::move(n));
    return out;
}

// ---- The trigger.

void VehicleTrigger::reset(const std::vector<const VehicleWeaponDef*>& weapons) {
    *this = VehicleTrigger();
    weapons_ = weapons;
}

void VehicleTrigger::rest(float dt) {
    firing_ = held_ = false;
    wait_ = std::max(0.0f, wait_ - dt);
    if (reload_ > 0 && (reload_ -= dt) <= 1e-4f) reload_ = 0, fired_ = 0;
}

VehicleTrigger::Result VehicleTrigger::step(float dt, bool pull, int rounds) {
    Result r;
    if (weapons_.empty()) return r;
    // What is left of a step goes to the next shot, or every gun would be as slow as whole steps are.
    wait_ = wait_ > 0 ? wait_ - dt : 0;
    if (std::fabs(wait_) < 1e-4f) wait_ = 0;
    if (reload_ > 0 && (reload_ -= dt) <= 1e-4f) reload_ = 0, fired_ = 0;
    const VehicleWeaponDef& w = *weapons_[size_t(next_)];
    const int n = int(weapons_.size());
    if (pull && rounds == 0) r.dry = !held_ || firing_;
    if (pull && rounds != 0 && wait_ <= 0 && reload_ <= 0) {
        r.weapon = next_;
        next_ = (next_ + 1) % n;
        wait_ += w.interval;
        if (w.clipSize > 0 && ++fired_ >= w.clipSize * n) reload_ = w.reload, r.reloading = true;
    }
    const bool now = pull && rounds != 0 && (r.weapon >= 0 || (firing_ && reload_ <= 0));
    r.began = now && !firing_, r.ended = firing_ && !now;
    firing_ = now, held_ = pull;
    return r;
}

// ---- The hull.

void VehicleHull::wear(size_t i, float damage, std::vector<Piece>* lost) {
    Piece& p = pieces[i];
    if ((p.left -= damage) > 0) return;
    if (p.part >= 0) gone.push_back(p.part);
    if (lost) lost->push_back(p);
    pieces.erase(pieces.begin() + std::ptrdiff_t(i));
}

void VehicleHull::repair() {
    health = maxHealth, gone.clear();
    if (!whole.empty()) pieces = whole;
}

void VehicleHull::strip(std::vector<Piece>* lost) {
    while (!pieces.empty()) wear(pieces.size() - 1, pieces.back().left, lost);
}

float VehicleHull::armour() const {
    float sum = 0;
    for (const Piece& p : pieces) sum += p.left;
    return sum;
}

float VehicleHull::fullArmour() const {
    float sum = 0;
    for (const Piece& p : whole) sum += p.left;
    return sum;
}

void VehicleHull::hit(Vec3 at, float damage, std::vector<Piece>* lost) {
    if (!(damage > 0)) return;
    size_t best = pieces.size();
    float near = kPieceReach;
    bool last = true;
    for (size_t i = 0; i < pieces.size(); ++i)
        if (const float d = length(pieces[i].at - at); d < kPieceReach && (pieces[i].last == last ? d < near : last)) near = d, best = i, last = pieces[i].last;
    if (best < pieces.size()) {
        const float taken = std::min(pieces[best].left, damage);
        damage -= taken;
        wear(best, taken, lost);
    }
    health = std::max(0.0f, health - damage);
}

void VehicleHull::blast(float damage, std::vector<Piece>* lost) {
    if (!(damage > 0)) return;
    // Half of it goes into the armour as long as there is some.
    const float each = pieces.empty() ? 0 : damage * 0.5f / float(pieces.size());
    if (each > 0) damage *= 0.5f;
    for (size_t i = pieces.size(); i-- > 0;) wear(i, each, lost);
    health = std::max(0.0f, health - damage);
}

VehicleHull readHull(DeclLibrary& decls, const VehicleSpec& spec, const Md6Def& model, const Skeleton& skeleton) {
    VehicleHull h;
    const Field* def = edit(decls, "entitydef", spec.hullDef.empty() ? spec.entityDef : spec.hullDef);
    h.maxHealth = def ? within(*def, "health", 1000, 1, 1e6f) : 1000;
    h.health = h.maxHealth;
    std::vector<JointMatrix> rest;
    if (skeleton.valid()) modelMatrices(skeleton, skeleton.bind, rest);
    for (const std::string& name : spec.worn.empty() ? wornBy(decls, spec.entityDef) : spec.worn) {
        const Field* a = edit(decls, "vehiclearmor", name);
        VehicleHull::Piece p;
        p.item = lowerName(name);
        p.model = a ? a->text("thirdPersonStatic") : "";
        if (p.model.empty()) continue;
        // The same spikes are on four wheels, each with a tag of its own.
        const std::string own = a->text("vehicleJointName");
        const JointTag* t = nullptr;
        for (const JointTag& one : model.tags)
            if (sameName(one.prop, p.model) && (!t || (!own.empty() && sameName(one.joint, own) && !sameName(t->joint, own)))) t = &one;
        const int joint = t ? skeleton.find(t->joint) : -1;
        if (joint < 0 || size_t(joint) >= rest.size()) continue;
        p.joint = t->joint, p.offset = t->offset, p.part = own.empty() ? -1 : skeleton.find(own);
        const JointMatrix m = rest[size_t(joint)] * toMatrix(t->offset);
        p.at = {m.m[3], m.m[7], m.m[11]};
        p.left = within(*a, "count", 100, 0, 1e5f), p.scale = within(*a, "damageScale", 1, 0, 100);
        p.last = a->boolean("damageItemLast"), p.spike = a->boolean("isSpike");
        // The smaller of the two grills has no number, though it is said to hammer others to pieces: twice is ours.
        if (p.item == spec.grill && p.scale <= 1) p.scale = 2;
        if (p.left > 0) h.pieces.push_back(std::move(p));
    }
    h.whole = h.pieces;
    return h;
}

std::vector<std::string> armourModels(DeclLibrary& decls, const VehicleSpec& spec) {
    std::vector<std::string> out;
    for (const std::string& name : spec.worn.empty() ? wornBy(decls, spec.entityDef) : spec.worn)
        if (const Field* a = edit(decls, "vehiclearmor", name))
            if (std::string m = a->text("thirdPersonStatic"); isModel(m, ".lwo")) out.push_back(std::move(m));
    return out;
}

std::vector<KillReward> killRewards(DeclLibrary& decls, const std::string& entityDef) {
    std::vector<KillReward> out;
    if (const Field* def = edit(decls, "entitydef", entityDef))
        for (const Field* r : def->list("playerRewardsForKilling"))
            if (std::string item = r->text("reward"); !item.empty()) out.push_back({std::move(item), r->text("job"), int(within(*r, "count", 1, 1, 10000))});
    return out;
}

// ---- Contact.

Vec3 toLocal(const Vehicle& v, Vec3 p) {
    const RigidTransform t = v.pose();
    return rotate(conjugate(t.rotation), p - t.translation);
}

namespace {
// The body with its wheels.
Aabb boxOf(const Vehicle& v) {
    Aabb b = v.spec().box;
    for (const WheelSpec& w : v.spec().wheels) b.add(w.hub - Vec3{w.radius, 5, w.radius}), b.add(w.hub + Vec3{w.radius, 5, w.radius});
    return b;
}
}  // namespace

bool segmentHits(const Vehicle& v, Vec3 a, Vec3 b, float& along, float margin) {
    const Aabb box = boxOf(v);
    const Vec3 from = toLocal(v, a), way = toLocal(v, b) - from;
    float enter = 0, leave = 1;
    for (int i = 0; i < 3; ++i) {
        const float lo = box.min[i] - margin - from[i], hi = box.max[i] + margin - from[i], d = way[i];
        if (std::fabs(d) < 1e-6f) {
            if (lo > 0 || hi < 0) return false;
            continue;
        }
        enter = std::max(enter, std::min(lo / d, hi / d)), leave = std::min(leave, std::max(lo / d, hi / d));
    }
    if (!(enter <= leave)) return false;
    along = enter;
    return true;
}

float distanceTo(const Vehicle& v, Vec3 p) {
    const Aabb box = boxOf(v);
    const Vec3 l = toLocal(v, p);
    Vec3 d;
    for (int i = 0; i < 3; ++i) d[i] = std::max({box.min[i] - l[i], 0.0f, l[i] - box.max[i]});
    return length(d);
}

namespace {

constexpr float kInto = 12;       // so far the bodies may reach into each other before the boxes count and not the balls
constexpr float kApartMost = 12;  // of a step, for whoever has come to stand in another one

// How far the boxes of the two reach into each other, seen from above, and the way out for `a`. 0: not at all, or one is on top.
float overlap(const Vehicle& a, const Vehicle& b, Vec3& out) {
    Vec3 corners[2][8], axes[4];
    const Vehicle* const both[] = {&a, &b};
    for (int k = 0; k < 2; ++k) {
        const Aabb& box = both[k]->spec().box;
        const RigidTransform at = both[k]->pose();
        for (int i = 0; i < 8; ++i)
            corners[k][i] = at.translation + rotate(at.rotation, {i & 1 ? box.max.x : box.min.x, i & 2 ? box.max.y : box.min.y, i & 4 ? box.max.z : box.min.z});
        const Vec3 ahead = rotate(at.rotation, {1, 0, 0});
        const Vec3 flat = normalize(Vec3{ahead.x, ahead.y, 0}, {1, 0, 0});
        axes[2 * k] = flat, axes[2 * k + 1] = {-flat.y, flat.x, 0};
    }
    // How far `a` would have to go along an axis, or back, to be clear of `b`.
    const auto along = [&](Vec3 axis, float& forth, float& back) {
        float lo[2] = {FLT_MAX, FLT_MAX}, hi[2] = {-FLT_MAX, -FLT_MAX};
        for (int k = 0; k < 2; ++k)
            for (const Vec3& c : corners[k]) lo[k] = std::min(lo[k], dot(c, axis)), hi[k] = std::max(hi[k], dot(c, axis));
        forth = hi[1] - lo[0], back = hi[0] - lo[1];
    };
    float forth, back, least = FLT_MAX;
    along({0, 0, 1}, forth, back);
    if (std::min(forth, back) < kInto) return 0;
    for (const Vec3& axis : axes) {
        along(axis, forth, back);
        if (std::min(forth, back) <= 0) return 0;
        if (forth < least) least = forth, out = axis;
        if (back < least) least = back, out = axis * -1.0f;
    }
    return least;
}

}  // namespace

bool collide(Vehicle& a, Vehicle& b, float massA, float massB, Collision& out) {
    const Vec3 between = a.middle() - b.middle();
    if (lengthSq(between) > 400 * 400) return false;
    float deepest = 0;
    Vec3 normal, at;
    std::vector<Vehicle::Ball> mine = a.body(), other = b.body();
    for (const Vehicle::Ball& p : mine)
        for (const Vehicle::Ball& q : other) {
            const Vec3 d = p.at - q.at;
            const float l = length(d), depth = p.radius + q.radius - l;
            if (depth <= deepest) continue;
            deepest = depth;
            normal = normalize(d, normalize(between, {0, 0, 1}));
            at = q.at + normal * (q.radius - depth * 0.5f);
        }
    // There is room between the balls of a large one, and from in there they push to all sides at once.
    Vec3 clear;
    if (const float into = overlap(a, b, clear); into > kInto) {
        const float want = std::min(into - kInto, kApartMost), have = deepest * dot(normal, clear);
        if (have < want || dot(normal, clear) < 0.7f) deepest = std::max(want, have), normal = clear, at = (a.middle() + b.middle()) * 0.5f;
    }
    if (deepest <= 0) return false;
    // They slide along each other more than they climb.
    normal = normalize(Vec3{normal.x, normal.y, normal.z * 0.35f}, normal);
    massA = clampf(massA, 0.001f, 1000), massB = clampf(massB, 0.001f, 1000);
    const float share = massB / (massA + massB);
    a.nudge(normal * (deepest * share)), b.nudge(normal * (-deepest * (1 - share)));
    const Vec3 v = a.velocityAt(at) - b.velocityAt(at);
    const float closing = -dot(v, normal);
    out = {std::max(0.0f, closing), at, normal};
    if (closing <= 0) return true;
    const auto apart = [&](Vec3 way) { return 1 / (1 / (massA * a.massAt(at, way)) + 1 / (massB * b.massAt(at, way))); };
    Vec3 push = normal * (closing * (1 + kBounce) * apart(normal));
    if (const Vec3 rub = v + normal * closing; lengthSq(rub) > 1) {
        const Vec3 way = normalize(rub);
        push += way * -std::min(length(rub) * apart(way), kRub * length(push));
    }
    a.shove(at, push * (1 / massA)), b.shove(at, push * (-1 / massB));
    return true;
}

}  // namespace rage::game
