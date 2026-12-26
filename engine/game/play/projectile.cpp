#include "engine/game/play/projectile.h"

#include "engine/game/play/game.h"
#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kMostOnFoot = 65;  // health, for a missile and its blast together; chosen, the data say 100 and more
constexpr float kGravity = 1066;       // as for people
constexpr float kPlayerWidth = 18;     // thrown things hit the player within this
constexpr float kSteer = 3.2f;         // radians per second that a wingstick turns; more the longer it flies
constexpr float kOutward = 1100;       // it turns back after this far if it finds nothing
constexpr float kCatch = 55;
constexpr float kBreaks = 0.4f;        // the chance that it does not survive hitting somebody
constexpr uint64_t kSounds = 1ull << 42;  // owners of their sounds, besides entities

const Field* edit(DeclLibrary& decls, std::string_view type, const std::string& name) {
    const Field* d = name.empty() ? nullptr : decls.find(type, name);
    return d ? d->find("edit") : nullptr;
}

// Turns a direction towards another by at most this angle.
Vec3 steer(Vec3 d, Vec3 to, float angle) {
    const float c = clampf(dot(d, to), -1, 1), whole = std::acos(c);
    if (whole <= angle) return to;
    Vec3 side = to - d * c;
    if (lengthSq(side) < 1e-6f) side = {-d.y, d.x, 0};
    side = normalize(side, {0, 0, 1});
    return normalize(d * std::cos(angle) + side * std::sin(angle));
}

}  // namespace

std::string projectileOf(DeclLibrary& decls, const std::string& throwable) {
    const Field* t = edit(decls, "throwable", throwable);
    return t ? t->text("projectileDecl") : "";
}

bool readProjectile(DeclLibrary& decls, const std::string& name, ProjectileDef& out) {
    out = ProjectileDef();
    out.name = lowerName(name);
    const Field* p = edit(decls, "projectile", name);
    if (!p || p->boolean("hitscan", true)) return false;
    const Field* info = p->find("notHitscanInfo");
    const Field none;
    if (!info) info = &none;
    out.range = std::max(64.0f, float(p->number("maxRange", out.range)));
    out.speed = std::max(50.0f, float(info->number("speed", out.speed)));
    out.gravity = info->boolean("physicsProperties.noGravity") ? 0 : kGravity;
    out.bounce = clampf(float(info->number("physicsProperties.bounciness", out.bounce)), 0, 0.9f);
    out.flySound = info->text("flySound");
    out.breakSound = info->text("explodeSound");
    out.model = p->text("clientModelName");
    if (info->find("wingstickInfo")) out.kind = ProjectileDef::Kind::Wingstick;
    // Many inherit an empty one: without a fuse it is no grenade.
    if (const Field* g = info->find("grenadeInfo"); g && g->number("maxDetonationDelay", 3000) > 0) {
        out.kind = ProjectileDef::Kind::Grenade;
        out.fuse = std::max(0.2f, float(g->number("maxDetonationDelay", 3000)) / 1000);
        out.speed = std::max(50.0f, float(g->number("maxSpeed", 1500)));
        out.bounceSound = g->text("bounceSound");
    }
    out.damageDecl = p->text("damageDecl"), out.blastDecl = p->text("splashDamageDecl");
    if (edit(decls, "damage", p->text("damageDecl"))) {
        const Harm h = readHarm(decls, p->text("damageDecl"));
        out.damage = h.damage, out.harm = h.kinds;
    }
    if (const Field* d = edit(decls, "damage", p->text("splashDamageDecl"))) {
        out.blast = float(d->number("maxDamage")), out.blastRadius = clampf(float(d->number("radius")), 0, 4000);
        out.blastOnPlayer = float(d->number("playerDamageScale", 1));
        out.blastHarm = readHarm(decls, p->text("splashDamageDecl")).kinds;
        out.sparesFriends = d->boolean("ignoreFriendlyFire");
        out.emp = lowerName(d->text("damageTypes")).find("damagetype_emp") != std::string::npos;
    }
    // Some have one damage for whom they hit and all around: the fire of the jet pack.
    if (const Field* d = edit(decls, "damage", p->text("damageDecl")); d && out.blast <= 0 && d->number("radius") >= 100) {
        out.blast = out.damage, out.damage = 0, out.blastRadius = clampf(float(d->number("radius")), 0, 4000);
        out.blastOnPlayer = float(d->number("playerDamageScale", 1));
    }
    // Some have one damage for whom they hit and all around: the fire of the jet pack.
    if (const Field* d = edit(decls, "damage", p->text("damageDecl")); d && out.blast <= 0 && d->number("radius") >= 100) {
        out.blast = out.damage, out.damage = 0, out.blastRadius = clampf(float(d->number("radius")), 0, 4000);
        out.blastOnPlayer = float(d->number("playerDamageScale", 1));
    }
    if (const Field* e = edit(decls, "entitydef", info->text("entityDef"))) {
        out.model = e->text("renderModelInfo.model", out.model);
        if (info->boolean("isRetrievable", true)) out.item = lowerName(e->text("inventoryItem"));
        out.catchSound = e->text("returnSound");
        out.turn = {float(e->number("rotationOffset.pitch")), float(e->number("rotationOffset.yaw")), float(e->number("rotationOffset.roll"))};
    }
    if (const Field* t = edit(decls, "projectileimpacteffect", p->text("impactEffectTable"))) out.fleshSound = t->text("fleshEffect.sndImpact");
    return true;
}

Vec3 lobVelocity(Vec3 from, Vec3 to, float gravity, float seconds) {
    const float t = std::max(0.05f, seconds);
    return (to - from) * (1 / t) + Vec3{0, 0, 0.5f * gravity * t};
}

Projectile::Projectile(const ProjectileDef& def, EntityId thrower, Vec3 from, Vec3 velocity, EntityId target)
    : def_(def), thrower_(thrower), target_(target), at_(from), before_(from), velocity_(velocity) {}

bool Projectile::gone(Game& game) {
    if (humming_) game.silence(sound_);
    return false;
}

bool Projectile::step(Game& game, float dt) {
    if (!humming_) {
        humming_ = true;
        sound_ = kSounds + game.nextSoundOwner();
        game.sound(def_.flySound, at_, sound_);
    }
    before_ = at_;
    age_ += dt;
    switch (def_.kind) {
    case ProjectileDef::Kind::Wingstick: return stepWingstick(game, dt);
    case ProjectileDef::Kind::Grenade: return stepGrenade(game, dt);
    case ProjectileDef::Kind::Dart: break;
    }
    return stepDart(game, dt);
}

bool Projectile::stepWingstick(Game& game, float dt) {
    spin_ += 18 * dt;
    const bool mine = thrower_ == game.world().player();
    float speed = std::max(50.0f, length(velocity_));
    Vec3 dir = velocity_ * (1 / speed);
    if (!returning_ && flown_ > std::min(def_.range, kOutward)) returning_ = true;
    if (returning_) {
        const Entity* home = game.world().get(thrower_);
        if (!home || age_ > 8) return game.sound(def_.breakSound, at_), gone(game);
        const Vec3 to = (mine ? game.playerEye() - Vec3{0, 0, 16} : home->origin + Vec3{0, 0, 60}) - at_;
        if (length(to) < kCatch) {
            if (mine) game.caught(def_);
            return gone(game);
        }
        // Tighter the closer it is, or it would circle. Round to the side, not over its head or into the ground.
        Vec3 way = normalize(to);
        if (dot(way, dir) < -0.2f) way = normalize(Vec3{-dir.y, dir.x, 0} * (dir.x * way.y - dir.y * way.x < 0 ? -1.0f : 1.0f), way);
        dir = steer(dir, way, (kSteer * 1.6f + 400 / std::max(100.0f, length(to)) * 4) * dt);
    } else if (target_ != kNoEntity) {
        Bandit* b = game.banditAt(target_);
        if (b && !b->dead()) dir = steer(dir, normalize(b->chest() - at_, dir), (kSteer + 4 * age_) * dt);
        else if (const Game::Dummy* d = b ? nullptr : game.dummyOf(target_)) dir = steer(dir, normalize(d->at - at_, dir), (kSteer + 4 * age_) * dt);
        else target_ = kNoEntity;
    }
    velocity_ = dir * speed;
    const Vec3 from = at_, to = at_ + velocity_ * dt;
    TraceHit wall;
    const bool stopped = game.solids().trace(at_, to, kShotContents, wall);
    const Vec3 end = stopped ? wall.position : to;
    BodyHit body;
    Bandit* who = game.bodyOn(at_, end, body, struck_);
    if (!who)
        for (const Game::Dummy& d : game.dummies) {
            const Vec3 along = end - at_;
            const float t = clampf(dot(d.at - at_, along) / std::max(1e-6f, lengthSq(along)), 0, 1);
            if (!mine || length(at_ + along * t - d.at) > d.radius) continue;
            at_ = at_ + along * t;
            game.world().emit(Event::Type::Signal, d.entity, thrower_, "dummy hit");
            return game.sound(def_.breakSound, at_), gone(game);
        }
    // Its blades are wide.
    if (!who && !returning_ && target_ != kNoEntity)
        if (Bandit* b = game.banditAt(target_); b && !b->dead() && length(b->chest() - end) < 26) who = b, body.fraction = 1;
    if (who) {
        struck_ = who->entity();
        const Vec3 at = lerp(at_, end, body.fraction);
        if (!def_.fleshSound.empty()) game.sound(def_.fleshSound, at);
        game.strikeBody(*who, body.box, def_.damage, at, dir, thrower_);
        if (game.random(0, 1) < kBreaks) return at_ = at, game.sound(def_.breakSound, at), gone(game);
        returning_ = true, target_ = kNoEntity;
    } else if (stopped) {
        at_ = end;
        game.strikeThings(from, end, def_.damage, def_.damageDecl, thrower_);
        game.impact(wall);
        game.sound(def_.breakSound, at_);
        return gone(game);
    }
    flown_ += length(end - at_);
    at_ = end;
    return true;
}

bool Projectile::stepGrenade(Game& game, float dt) {
    if (age_ >= def_.fuse) {
        game.explode(def_, at_, thrower_);
        return gone(game);
    }
    if (resting_) return true;
    spin_ += 9 * dt;
    velocity_.z -= def_.gravity * dt;
    float left = 1;
    // A corner takes more than one bounce in a step.
    for (int i = 0; i < 3 && left > 0.01f; ++i) {
        const Vec3 to = at_ + velocity_ * (dt * left);
        TraceHit hit;
        if (!game.solids().trace(at_, to, kShotContents, hit)) {
            at_ = to;
            break;
        }
        const float whole = length(to - at_), done = length(hit.position - at_);
        if (dot(velocity_, hit.normal) > 0) hit.normal = hit.normal * -1.f;  // surfaces count from both sides
        left *= whole > 0 ? 1 - clampf(done / whole, 0, 1) : 0;
        at_ = hit.position + hit.normal * 0.5f;
        const float into = dot(velocity_, hit.normal);
        const Vec3 along = velocity_ - hit.normal * into;
        velocity_ = along * 0.75f - hit.normal * (into * def_.bounce);
        if (into < -120) game.sound(def_.bounceSound, at_);
        if (hit.normal.z > 0.7f && length(velocity_) < 60) {
            resting_ = true;
            break;
        }
    }
    return true;
}

bool Projectile::stepDart(Game& game, float dt) {
    spin_ += 14 * dt;
    velocity_.z -= def_.gravity * dt;
    const Vec3 to = at_ + velocity_ * dt;
    TraceHit wall;
    const bool stopped = game.solids().trace(at_, to, kShotContents, wall);
    const Vec3 end = stopped ? wall.position : to;
    const Vec3 dir = normalize(velocity_, {1, 0, 0});
    if (thrower_ != game.world().player() && game.playerOn(at_, end, kPlayerWidth)) {
        game.sound(def_.fleshSound, end);
        // Rockets are made for vehicles. Of one that hits somebody on foot and bursts there a healthy player gets away.
        const float blast = def_.blast * def_.blastOnPlayer;
        game.hurtPlayer(def_.blast > 0 && !game.driving() ? std::min(def_.damage, std::max(0.0f, kMostOnFoot - blast)) : def_.damage, at_ - dir * 200, thrower_);
        if (def_.blast > 0) game.explode(def_, at_, thrower_);
        return gone(game);
    }
    if (thrower_ == game.world().player()) {
        BodyHit body;
        if (Bandit* who = game.bodyOn(at_, end, body, kNoEntity)) {
            game.strikeBody(*who, body.box, def_.damage, lerp(at_, end, body.fraction), dir, thrower_);
            if (def_.blast > 0) game.explode(def_, at_, thrower_);
            return gone(game);
        }
        float along = 1;
        if (GamePart* p = game.partOn(at_, end, along)) {
            const Vec3 at = lerp(at_, end, along);
            p->struck(game, at, dir, def_.damage, thrower_);
            if (def_.blast > 0) game.explode(def_, at - dir * 6, thrower_);
            return gone(game);
        }
    }
    game.strikeThings(at_, end, def_.damage, def_.damageDecl, thrower_);
    flown_ += length(end - at_);
    at_ = end;
    if (stopped && def_.blast > 0) game.explode(def_, end + wall.normal * 6, thrower_);
    else if (stopped) game.impact(wall);
    return stopped || flown_ > def_.range ? gone(game) : true;
}

void Projectile::draw(DynamicFrame& frame, const GameAssets& assets, float ahead) const {
    const auto it = assets.props.find(lowerName(def_.model));
    if (it == assets.props.end() || it->second == kNone) return;
    const float yaw = std::atan2(velocity_.y, velocity_.x) * 180 / kPi;
    const float slope = -std::atan2(velocity_.z, length(Vec3{velocity_.x, velocity_.y, 0})) * 180 / kPi;
    const float spin = spin_ * 180 / kPi;
    Axis a;
    // A wingstick lies flat and whirls; the others turn over as they fly.
    if (def_.kind == ProjectileDef::Kind::Wingstick) a = Axis::fromAngles(slope, yaw, 12) * Axis::fromAngles(0, spin, 0);
    else a = Axis::fromAngles(slope + (resting_ ? 0 : spin), yaw, 0) * Axis::fromAngles(def_.turn.x, def_.turn.y, def_.turn.z);
    const Vec3 at = lerp(before_, at_, ahead);
    Mat4 m;
    const Vec3 axes[3] = {a.x, a.y, a.z};
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r) m.at(r, c) = axes[c][r];
    for (int r = 0; r < 3; ++r) m.at(r, 3) = at[r];
    frame.add(it->second, m);
}

}  // namespace rage::game
