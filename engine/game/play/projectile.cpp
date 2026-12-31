#include "engine/game/play/deeds.h"
#include "engine/game/play/projectile.h"

#include "engine/game/play/game.h"
#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kOffPeople = 0.1f;     // of its speed, for a grenade that hits somebody. Guess
constexpr float kMostOnFoot = 65;  // health, for a missile and its blast together; chosen, the data say 100 and more
constexpr float kGravity = 1066;       // as for people
constexpr float kPlayerWidth = 18;     // thrown things hit the player within this
constexpr float kSteer = 3.2f;         // radians per second that a wingstick turns; more the longer it flies
constexpr float kOutward = 1100;       // it turns back after this far if it is after nobody
constexpr float kCatch = 55;
constexpr float kBreaks = 0.4f;        // the chance that it does not survive hitting somebody
constexpr float kBoltBreaks = 0.17f;   // a guess where the data does not say; about five of six can be had again
constexpr float kThrown = 0.15f, kFullThrust = 1.2f;  // a missile's share of its speed before its motor, and the seconds that takes to give all
constexpr float kBoltStays = 90;       // seconds
constexpr float kPullOut = 62;         // how close one has to be to a bolt to have it back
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

std::string projectileOf(DeclLibrary& decls, const std::string& throwable, bool engineer) {
    const Field* t = edit(decls, "throwable", throwable);
    if (const std::string better = t && engineer ? t->text("boostProjectileDecl") : ""; !better.empty())
        if (edit(decls, "projectile", better)) return better;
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
    const Field* const thing = edit(decls, "entitydef", info->text("entityDef"));
    const std::string body = thing ? lowerName(decls.find("entitydef", info->text("entityDef"))->text("class")) : "";
    const std::string client = lowerName(p->text("clientType")), fx = lowerName(p->text("fxDecl"));
    out.fxDecl = fx;
    if (info->find("wingstickInfo") || body.find("projectile_wingstick") != std::string::npos) out.kind = ProjectileDef::Kind::Wingstick;
    out.sticks = body.find("projectile_arrow") != std::string::npos;
    out.controls = body.find("arrowcontrol") != std::string::npos;
    const bool rocket = body.find("projectile_rocket") != std::string::npos || body.find("projectile_homing") != std::string::npos;
    const bool plasma = body.find("projectile_bfg") != std::string::npos || fx.find("plasma") != std::string::npos || fx.find("pulse") != std::string::npos;
    out.straight = out.sticks || rocket || plasma || client.find("rocket") != std::string::npos;
    // Every bullet inherits one of these; only with a delay does it mean something.
    const Field* const g = info->find("grenadeInfo");
    const bool waits = g && g->number("maxDetonationDelay", 3000) > 0;
    if (waits && out.sticks) {
        out.delayed = true;
        out.fuse = std::max(0.2f, float(g->number("maxDetonationDelay", 3000)) / 1000);
    } else if (waits) {
        out.kind = ProjectileDef::Kind::Grenade;
        out.fuse = std::max(0.2f, float(g->number("maxDetonationDelay", 3000)) / 1000);
        out.speed = std::max(50.0f, float(g->number("maxSpeed", 1500)));
        out.fuseLeast = clampf(float(g->number("minDetonationDelay", 3000)) / 1000, 0.05f, out.fuse), out.speedLeast = clampf(float(g->number("minSpeed", double(out.speed))), 0, out.speed);
        out.bounceSound = g->text("bounceSound");
    }
    out.damageDecl = p->text("damageDecl"), out.blastDecl = p->text("splashDamageDecl");
    if (const Field* d = edit(decls, "damage", p->text("damageDecl"))) {
        out.onVehicles = clampf(float(d->number("vehicleDamageScale", 1)), 0, 1000);
        const Harm h = readHarm(decls, p->text("damageDecl"));
        out.damage = h.damage, out.harm = h.kinds;
    }
    if (const Field* d = edit(decls, "damage", p->text("splashDamageDecl"))) {
        out.blast = float(d->number("maxDamage")), out.blastRadius = clampf(float(d->number("radius")), 0, 4000);
        out.blastOnPlayer = float(d->number("playerDamageScale", 1));
        out.blastHarm = readHarm(decls, p->text("splashDamageDecl")).kinds;
        out.sparesFriends = d->boolean("ignoreFriendlyFire");
    }
    // Some have one damage for whom they hit and all around: the fire of the jet pack.
    if (const Field* d = edit(decls, "damage", p->text("damageDecl")); d && p->text("splashDamageDecl").empty() && d->number("radius") >= 100) {
        out.blast = out.damage, out.damage = 0, out.blastRadius = clampf(float(d->number("radius")), 0, 4000);
        out.blastOnPlayer = float(d->number("playerDamageScale", 1));
        out.blastHarm = out.harm, out.blastDecl = out.damageDecl;
    }
    if (const std::string shock = p->text("electricDamageDecl"); !shock.empty()) out.shock = readHarm(decls, shock);
    if (plasma) out.trail = ProjectileDef::Trail::Plasma, out.light = out.blastRadius > 0 ? Vec4{0.45f, 1, 0.75f, 0.9f} : Vec4{0.35f, 0.75f, 1, 0.9f}, out.lightSize = out.blastRadius > 0 ? 34 : 12;
    else if (rocket) out.trail = ProjectileDef::Trail::Smoke, out.light = {1, 0.7f, 0.3f, 0.9f}, out.lightSize = 16;
    else if (out.sticks && out.delayed) out.trail = ProjectileDef::Trail::Fuse, out.light = {1, 0.75f, 0.35f, 0.9f}, out.lightSize = 5;
    else if (out.sticks && (out.harm & kHarmElectric)) out.trail = ProjectileDef::Trail::Spark, out.light = {0.4f, 0.65f, 1, 0.9f}, out.lightSize = 9;
    else if (out.controls) out.light = {0.6f, 1, 0.3f, 0.8f}, out.lightSize = 6;
    if (out.blastHarm == (kHarmEmp | kHarmStuns) || out.blastHarm == kHarmEmp) out.light = {0.35f, 0.6f, 1, 0.8f}, out.lightSize = 7;
    if (info->boolean("useLocking")) out.turnRate = radians(180.0f);
    out.thrustAfter = clampf(float(info->number("thrustDelay")) / 1000, 0, 5);
    if (const Field* e = thing) {
        if (out.turnRate > 0) {
            out.turnRate = radians(clampf(float(e->number("maxTurnRadius", 180)), 1, 720));
            out.proximity = clampf(float(e->number("proximityExplosion")), 0, 1000);
        }
        if (out.sticks) out.breaks = clampf(float(e->number("breakChance", kBoltBreaks * 100)) / 100, 0, 1);
        out.children = std::clamp(int(e->number("numSubMunitions")), 0, 12);
        if (const std::vector<std::string> parts = e->names("subMunitionProjectileList"); !parts.empty()) out.child = lowerName(parts[0]);
        out.stickSound = e->text("empStuckToSound"), out.findSound = e->text("empMoveToSound");
        if (!out.findSound.empty()) out.finds = 220;
        out.victims = std::clamp(int(e->number("maxNumTargets", 1)), 1, 8);
        if (const Field* s = e->find("renderModelInfo.scale")) out.scale = clampf(float(s->number("x", 1)), 0.01f, 20);
        out.model = e->text("renderModelInfo.model", out.model);
        if (info->boolean("isRetrievable", true)) out.item = lowerName(e->text("inventoryItem"));
        out.catchSound = e->text("returnSound");
        out.turn = {float(e->number("rotationOffset.pitch")), float(e->number("rotationOffset.yaw")), float(e->number("rotationOffset.roll"))};
    }
    out.impactTable = lowerName(p->text("impactEffectTable"));
    if (const Field* t = edit(decls, "projectileimpacteffect", p->text("impactEffectTable"))) out.fleshSound = t->text("fleshEffect.sndImpact");
    return true;
}

Vec3 lobVelocity(Vec3 from, Vec3 to, float gravity, float seconds) {
    const float t = std::max(0.05f, seconds);
    return (to - from) * (1 / t) + Vec3{0, 0, 0.5f * gravity * t};
}

Projectile::Projectile(const ProjectileDef& def, EntityId thrower, Vec3 from, Vec3 velocity, EntityId target, bool atHead)
    : def_(def), thrower_(thrower), target_(target), at_(from), before_(from), velocity_(velocity), atHead_(atHead) {}

bool Projectile::gone(Game& game) {
    if (humming_) game.silence(sound_);
    return false;
}

bool Projectile::step(Game& game, float dt) {
    const uint32_t before = game.struck();
    const bool on = fly(game, dt);
    // However many it hits, it is one shot.
    if (counts_ && game.struck() != before) counts_ = false, game.countHit();
    return on;
}

bool Projectile::fly(Game& game, float dt) {
    if (!humming_) {
        humming_ = true;
        sound_ = kSounds + game.nextSoundOwner();
        game.sound(def_.flySound, at_, sound_);
        if (target_ != kNoEntity && def_.turnRate > 0) game.sound(def_.findSound, at_, sound_);
    }
    before_ = at_;
    age_ += dt;
    ++steps_;
    if (stuck_) return stepStuck(game, dt);
    switch (def_.kind) {
    case ProjectileDef::Kind::Wingstick: return stepWingstick(game, dt);
    case ProjectileDef::Kind::Grenade: return stepGrenade(game, dt);
    case ProjectileDef::Kind::Dart: break;
    }
    return stepDart(game, dt);
}

Vec3 wingstickWay(Game& game, const ProjectileDef& def, Vec3 from, Vec3 look, Vec3 goal) {
    const Vec3 right = normalize(Vec3{look.y, -look.x, 0}, {0, -1, 0});
    constexpr float dt = 1.0f / 30;
    const auto curve = [&](float side) { return normalize(look + right * side + Vec3{0, 0, 0.03f}); };
    for (const Vec3 start : {curve(-0.18f), curve(0.18f), look, normalize(goal - from, look)}) {
        Vec3 at = from, dir = start;
        // As it will fly, see below, if the goal stays where it is; not once around him.
        for (float age = 0; age * def.speed < std::min(def.range, length(goal - from) * 1.4f); age += dt) {
            dir = steer(dir, normalize(goal - at, dir), (kSteer + 4 * age) * dt);
            const Vec3 to = at + dir * (def.speed * dt);
            TraceHit wall;
            const Vec3 along = to - at;
            const bool near = length(at + along * clampf(dot(goal - at, along) / std::max(1e-6f, lengthSq(along)), 0, 1) - goal) < 20;
            if (!near && game.solids().trace(at, to, kShotContents, wall)) break;
            if (near) return start;
            at = to;
        }
    }
    return curve(-0.18f);
}

namespace {

// One step on the way home. Tighter the closer it is, or it would circle. Round to the side, not over its head or into
// the ground. `side`: -1 to the right, 1 to the left, 0 the shorter way.
Vec3 homeward(Vec3 dir, Vec3 to, float side, float dt) {
    Vec3 way = normalize(to);
    if (dot(way, dir) < -0.2f) {
        if (side == 0) side = dir.x * way.y - dir.y * way.x < 0 ? -1.0f : 1.0f;
        way = normalize(Vec3{-dir.y, dir.x, 0} * side, way);
    }
    return steer(dir, way, (kSteer * 1.6f + 400 / std::max(100.0f, length(to)) * 4) * dt);
}

}  // namespace

// Turns for home, on the side where nothing is in the way. `off`: it has hit somebody and may as well fly off him.
void Projectile::turnBack(Game& game, Vec3 home, Vec3& dir, bool off) {
    returning_ = true;
    constexpr float dt = 1.0f / kTicksPerSecond;  // just as it will fly, or it grazes a wall after all
    const float speed = std::max(50.0f, length(velocity_));
    const auto clear = [&](Vec3 way, float side) {
        Vec3 at = at_;
        for (float t = 0; t < 4; t += dt) {
            if (length(home - at) < kCatch) return true;
            way = homeward(way, home - at, side, dt);
            const Vec3 to = at + way * (speed * dt);
            TraceHit wall;
            if (game.solids().trace(at, to, kShotContents, wall)) return false;
            at = to;
        }
        return false;
    };
    const float shorter = dir.x * (home.y - at_.y) - dir.y * (home.x - at_.x) < 0 ? -1.0f : 1.0f;
    for (const float side : {shorter, -shorter})
        if (clear(dir, side)) return void(side_ = side);
    side_ = 0;
    if (!off) return;
    const Vec3 straight = normalize(home - at_, dir), flat{-straight.y, straight.x, 0};
    for (const float side : {-0.35f, 0.35f, 0.0f})
        if (const Vec3 way = normalize(straight + flat * side); clear(way, 0)) return void(dir = way);
}

bool Projectile::stepWingstick(Game& game, float dt) {
    spin_ += 18 * dt;
    const bool mine = thrower_ == game.world().player();
    float speed = std::max(50.0f, length(velocity_));
    Vec3 dir = velocity_ * (1 / speed);
    const Entity* const owner = game.world().get(thrower_);
    const Vec3 home = mine ? game.playerEye() - Vec3{0, 0, 16} : owner ? owner->origin + Vec3{0, 0, 60} : at_;
    if (!returning_ && flown_ > (target_ != kNoEntity ? def_.range : std::min(def_.range, kOutward))) turnBack(game, home, dir, false);
    if (returning_) {
        if (!owner || age_ > 8) return game.sound(def_.breakSound, at_), gone(game);
        const Vec3 to = home - at_;
        if (length(to) < kCatch) {
            if (mine) game.caught(def_);
            return gone(game);
        }
        dir = homeward(dir, to, side_, dt);
    } else if (target_ != kNoEntity) {
        Bandit* b = game.banditAt(target_);
        if (b && !b->dead()) dir = steer(dir, normalize((atHead_ ? b->head() : b->chest()) - at_, dir), (kSteer + 4 * age_) * dt);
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
        if (Bandit* b = game.banditAt(target_); b && !b->dead() && length((atHead_ ? b->head() : b->chest()) - end) < (atHead_ ? 18 : 26))
        {
            // They meet what is there on the way to his middle: without a place it would count as a blast on all of him.
            const Vec3 way = b->chest() - end;
            BodyHit near;
            who = b, body.fraction = 1, body.box = atHead_ ? b->headBox() : game.bodyOn(end, end + way * 1.2f, near, kNoEntity) == b && near.box != b->headBox() ? near.box : b->trunkBox();
        }
    Game::TargetHit met;
    Target* const machine = mine && !returning_ ? game.targetOn(at_, end, met) : nullptr;
    if (machine && (!who || met.fraction < body.fraction)) {
        at_ = lerp(at_, end, met.fraction);
        game.strikeTarget(*machine, {def_.damage, def_.harm}, at_, dir, thrower_);
        game.sound(def_.breakSound, at_);
        return gone(game);
    }
    if (who) {
        struck_ = who->entity();
        const Vec3 at = lerp(at_, end, body.fraction);
        if (!def_.fleshSound.empty()) game.sound(def_.fleshSound, at);
        const Means means(game, thrower_ == game.world().player() ? def_.name : "");
        game.strikeBody(*who, body.box, def_.damage, at, dir, thrower_, def_.harm, def_.damageDecl);
        target_ = kNoEntity, atHead_ = false;
        victims_.push_back(struck_);
        if (int(victims_.size()) < def_.victims) {
            // On to the next enemy close by that it has not hit yet.
            float best = 700;
            for (const auto& b : game.bandits()) {
                const Entity* e = game.world().get(b->entity());
                const float d = length(b->chest() - at);
                if (!e || !e->present() || b->dead() || !b->quarry() || std::count(victims_.begin(), victims_.end(), b->entity()) || d > best || !game.solids().sees(at, b->chest())) continue;
                best = d, target_ = b->entity();
            }
            flown_ = 0, age_ = std::max(age_, 0.6f);
        }
        if (target_ == kNoEntity) {
            if (game.random(0, 1) < kBreaks) return at_ = at, game.sound(def_.breakSound, at), gone(game);
            // Before what is behind him gets in the way.
            at_ = at;
            turnBack(game, home, dir, true);
            velocity_ = dir * speed;
            return true;
        }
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
    if (def_.finds > 0 && age_ > 0.25f && target_ == kNoEntity && steps_ % 6 == 0)
        for (const Target* t : game.targets())
            if (t->hostile() && length(t->middle() - at_) < def_.finds + t->radius() && game.solids().sees(at_, t->middle() + normalize(at_ - t->middle()) * t->radius())) {
                target_ = t->entity(), resting_ = false;
                game.sound(def_.findSound, at_);
                break;
            }
    if (target_ != kNoEntity && def_.finds > 0) {
        const Target* what = nullptr;
        for (const Target* t : game.targets())
            if (t->entity() == target_) what = t;
        if (!what) {
            target_ = kNoEntity;
        } else {
            const Vec3 to = what->middle() - at_;
            const float l = length(to), way = 600 * dt;
            if (l - what->radius() * 0.6f <= way) {
                game.sound(def_.stickSound, at_);
                stick(game, at_, target_);
                return true;
            }
            velocity_ = to * (600 / l);
            at_ += to * (way / l);
            return true;
        }
    }
    if (resting_) return true;
    spin_ += 9 * dt;
    velocity_.z -= def_.gravity * dt;
    float left = 1;
    // A corner takes more than one bounce in a step.
    for (int i = 0; i < 3 && left > 0.01f; ++i) {
        const Vec3 to = at_ + velocity_ * (dt * left);
        TraceHit hit;
        const bool wall = game.solids().trace(at_, to, kShotContents, hit);
        // The data has a harm for whom it hits: so it does not fly through people, but falls down before them.
        if (BodyHit body; thrower_ == game.world().player() && struck_ == kNoEntity)
            if (const Bandit* const who = game.bodyOn(at_, wall ? hit.position : to, body, thrower_)) {
                struck_ = who->entity();
                at_ = lerp(at_, wall ? hit.position : to, body.fraction * 0.9f);
                velocity_ = {velocity_.x * -kOffPeople, velocity_.y * -kOffPeople, std::min(velocity_.z, 0.0f)};
                game.sound(def_.bounceSound, at_);
                break;
            }
        if (!wall) {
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

void Projectile::trail(Game& game) {
    const Vec3 dir = normalize(velocity_, {1, 0, 0});
    switch (def_.trail) {
    case ProjectileDef::Trail::Smoke:
        if (game.trails().knows(game.assets().effectDecls, game.assets().particles, def_.fxDecl)) break;  // see stepDart
        if (steps_ % 2 == 0) game.puff(at_ - dir * 14, Vec3{game.looks(-6, 6), game.looks(-6, 6), game.looks(4, 16)}, 22, {0.75f, 0.73f, 0.7f, 0.35f}, 0.7f);
        break;
    case ProjectileDef::Trail::Fuse:
        if (steps_ % 3 == 0) game.glow(at_ - dir * 8 + Vec3{game.looks(-2, 2), game.looks(-2, 2), game.looks(-1, 3)}, 4, {1, 0.7f, 0.3f, 0.9f}, 0.12f);
        break;
    case ProjectileDef::Trail::Spark:
        if (steps_ % 3 == 0) game.glow(at_ - dir * game.looks(0, 30), 7, {0.4f, 0.65f, 1, 0.6f}, 0.15f);
        break;
    case ProjectileDef::Trail::Plasma:
        if (steps_ % 3 == 0) game.glow(at_ - dir * 6, def_.lightSize * 0.7f, {def_.light.x, def_.light.y, def_.light.z, 0.4f}, 0.22f);
        break;
    case ProjectileDef::Trail::None: break;
    }
}

bool Projectile::follow(Game& game, float dt) {
    if (def_.turnRate <= 0) return false;
    if (def_.thrustAfter > 0) {
        // Thrown out of the tube, and only then the motor starts. Slow as it is, it comes about in little room.
        const float now = length(velocity_), up = clampf((age_ - def_.thrustAfter) / kFullThrust, 0, 1);
        if (now > 0) velocity_ = velocity_ * (def_.speed * (kThrown + (1 - kThrown) * up * up) / now);
    }
    if (target_ == kNoEntity) return false;
    const std::vector<Game::Mark> all = game.prey(true);
    const auto what = std::find_if(all.begin(), all.end(), [&](const Game::Mark& m) { return m.entity == target_; });
    if (what == all.end()) return target_ = kNoEntity, false;
    const Vec3 to = what->at - at_;
    const float l = length(to), speed = length(velocity_), near = std::min(def_.proximity, what->size + 60);
    // Past it, or as close as it gets.
    if (l < near && l > closest_) return true;
    closest_ = std::min(closest_, l);
    velocity_ = steer(velocity_ * (1 / std::max(1.0f, speed)), normalize(to, {1, 0, 0}), def_.turnRate * dt) * speed;
    return false;
}

void Projectile::stick(Game& game, Vec3 at, EntityId in) {
    if (humming_ && !def_.delayed) game.silence(sound_);
    stuck_ = true;
    at_ = at, age_ = def_.kind == ProjectileDef::Kind::Grenade ? age_ : 0;
    in_ = in;
    if (const Entity* e = in == kNoEntity ? nullptr : game.world().get(in)) {
        inAt_ = e->axis.toLocal(at - e->origin), inWay_ = e->axis.toLocal(normalize(velocity_, {1, 0, 0}));
    } else {
        in_ = kNoEntity;
    }
}

bool Projectile::stepStuck(Game& game, float dt) {
    if (in_ != kNoEntity) {
        const Entity* e = game.world().get(in_);
        if (e && e->present()) at_ = e->origin + e->axis.toWorld(inAt_), velocity_ = e->axis.toWorld(inWay_) * 100;
        else in_ = kNoEntity;
    }
    if (def_.delayed || def_.kind == ProjectileDef::Kind::Grenade) {
        trail(game);
        if (age_ < def_.fuse) return true;
        game.explode(def_, at_, thrower_);
        return gone(game);
    }
    (void)dt;
    if (age_ > kBoltStays) return gone(game);
    // Whoever shot it has it back.
    if (thrower_ == game.world().player() && !def_.item.empty() && age_ > 0.5f && steps_ % 8 == 0 && game.playerAlive()) {
        const Vec3 feet = game.playerFeet(), near{feet.x, feet.y, clampf(at_.z, feet.z, game.playerEye().z)};
        if (length(at_ - near) < kPullOut) return game.caught(def_), gone(game);
    }
    return true;
}

bool Projectile::stepDart(Game& game, float dt) {
    const Bandit* by = game.banditAt(thrower_);
    const bool mine = thrower_ == game.world().player() || (by && by->friendly()), blasts = def_.blastRadius > 0 && (def_.blast > 0 || (def_.blastHarm & kHarmStuns)) && !def_.controls;
    spin_ += 14 * dt;
    velocity_.z -= def_.gravity * dt;
    if (follow(game, dt)) return game.explode(def_, at_, thrower_), gone(game);
    trail(game);
    const Vec3 to = at_ + velocity_ * dt;
    TraceHit wall;
    EntityId wallOf = kNoEntity;
    const bool stopped = game.solids().trace(at_, to, kShotContents, wall, &wallOf);
    const Vec3 end = stopped ? wall.position : to;
    const Vec3 dir = normalize(velocity_, {1, 0, 0});
    if (!mine && game.playerOn(at_, end, kPlayerWidth)) {
        game.sound(def_.fleshSound, end);
        // Rockets are made for vehicles. Of one that hits somebody on foot and bursts there a healthy player gets away.
        const float burst = def_.blast * def_.blastOnPlayer;
        game.hurtPlayer(def_.blast > 0 && !game.driving() ? std::min(def_.damage, std::max(0.0f, kMostOnFoot - burst)) : def_.damage, at_ - dir * 200, thrower_, def_.damageDecl);
        if (blasts && def_.delayed) return stick(game, end, game.world().player()), true;
        if (blasts) game.explode(def_, at_, thrower_);
        return gone(game);
    }
    if (mine) {
        BodyHit body;
        Game::TargetHit met;
        Bandit* who = game.bodyOn(at_, end, body, thrower_);
        Target* what = game.targetOn(at_, end, met);
        if (who && what && body.fraction < met.fraction) what = nullptr;
        else if (what) who = nullptr;
        if (who || what) {
            const Vec3 at = lerp(at_, end, who ? body.fraction : met.fraction);
            const EntityId in = who ? who->entity() : what->entity();
            if (who && def_.controls && game.control(*who)) return gone(game);
            game.sound(def_.fleshSound, at);
            const Means means(game, thrower_ == game.world().player() ? def_.name : "");
            if (who) game.strikeBody(*who, body.box, def_.damage, at, dir, thrower_, def_.harm, def_.damageDecl);
            else game.strikeTarget(*what, {def_.damage, def_.harm}, at, dir, thrower_);
            if (blasts && def_.delayed) return stick(game, at, in), true;
            if (blasts) game.explode(def_, at - dir * 8, thrower_);
            return gone(game);
        }
        float along = 1;
        if (GamePart* p = game.partOn(at_, end, along)) {
            const Vec3 at = lerp(at_, end, along);
            p->struck(game, at, dir, def_.damage * (p->hasVehicles() ? def_.onVehicles : 1), thrower_);
            if (def_.blast > 0) game.explode(def_, at - dir * 6, thrower_);
            return gone(game);
        }
    }
    game.strikeThings(at_, end, def_.damage, def_.damageDecl, thrower_);
    flown_ += length(end - at_);
    if (smokes()) game.trails().moved(def_.fxDecl, way_, at_, end, dt, game.looks(0, 1));
    at_ = end;
    if (stopped) {
        if (dot(dir, wall.normal) > 0) wall.normal = wall.normal * -1.f;
        if (def_.sticks) game.impact(wall, true, false), game.sound("projectile/impacts/crossbow_bolt/default", end);
        if (def_.delayed) return stick(game, end - dir * 2, wallOf), true;
        if (def_.shock.kinds) game.electrify(def_, end, thrower_);
        const bool stays = def_.sticks && !def_.item.empty() && !(def_.blast > 0);
        if (blasts) {
            game.explode(def_, end + wall.normal * 6, thrower_);
            if (!stays) return gone(game);  // of an electric one the bolt is left
        }
        if (!def_.sticks) game.impact(wall, false, true, def_.impactTable);
        else if (!def_.item.empty() && game.random(0, 1) >= def_.breaks) return stick(game, end - dir * 2, wallOf), true;
        return gone(game);
    }
    return flown_ > def_.range ? gone(game) : true;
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
    else a = Axis::fromAngles(slope + (resting_ || stuck_ || def_.straight ? 0 : spin), yaw, 0) * Axis::fromAngles(def_.turn.x, def_.turn.y, def_.turn.z);
    const Vec3 at = lerp(before_, at_, ahead);
    Mat4 m;
    const Vec3 axes[3] = {a.x, a.y, a.z};
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r) m.at(r, c) = axes[c][r] * def_.scale;
    for (int r = 0; r < 3; ++r) m.at(r, 3) = at[r];
    frame.add(it->second, m);
}

}  // namespace rage::game
