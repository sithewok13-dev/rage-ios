#include "engine/game/play/bandit.h"

#include "engine/game/play/game.h"
#include "engine/game/world/entities.h"

namespace rage::game {
namespace {

// Nothing in the data gives these in a form that is understood; they are chosen by how it plays.
constexpr float kSightRange = 2000, kSightHalfAngle = 1.2f;  // before it is alarmed
constexpr float kShoutRange = 700;                            // companions within this come too
constexpr float kPistolRange = 850, kRifleRange = 1200;       // opens fire within these
constexpr float kTooClose = 130;
constexpr float kStrikeRange = 78, kStrikeReach = 105;
constexpr float kLoseAfter = 9;                               // seconds without seeing the player
constexpr float kWalk = 88, kRun = 230;
constexpr float kBestSpread = 3.0f, kFirstSpread = 7.0f;      // degrees, after and before taking aim
constexpr const char* kVoice = "vo/ai/ghost/";

// Entities name a clip by its place, ".../pipe_relaxed/idle", the models by alias, "pipe/relaxed/idle".
std::string aliasOf(const std::string& name) {
    const size_t last = name.rfind('/');
    if (last == std::string::npos || last == 0) return {};
    const size_t folder = name.rfind('/', last - 1);
    if (folder == std::string::npos) return {};
    std::string set = name.substr(folder + 1, last - folder - 1);
    std::replace(set.begin(), set.end(), '_', '/');
    return set + name.substr(last);
}

float yawTo(Vec3 from, Vec3 to) { return std::atan2(to.y - from.y, to.x - from.x); }
float flat(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

}  // namespace

const char* stateName(Bandit::State s) {
    static const char* names[] = {"idle", "enter", "notice", "chase", "shoot", "strike", "search", "dead"};
    return names[size_t(s)];
}

Bandit::Bandit(Game& game, const Entity& e) : entity_(e.id) {
    const GameAssets& assets = game.assets();
    model_ = assets.model(e.fields.text("renderModelInfo.model"));
    for (const Field* item : e.fields.list("startingInventory")) {
        const std::string name = item->text("inventoryDecl");
        if (name.compare(0, 7, "weapon/") == 0 && readWeapon(*assets.decls, name, weapon_)) break;
    }
    clip_ = weapon_.clipSize;
    gun_ = assets.model(weapon_.worldModel);
    if (model_) hand_ = model_->model.def.tag(weapon_.worldModel, "right_hand");
    for (const Field* g : e.fields.list("actorEditable.damageGroups"))
        damageScales_[lowerName(g->text("groupName"))] = float(g->number("damageScale", 1));
    // A routine is an action script; the clips it loops are all that matters here. They are named by state,
    // ".../pipe_relaxed/idle", while the model calls that one "pipe/relaxed/idle".
    for (const Field* a : e.fields.list("aiEditable.spawnSettings.actionScript")) {
        if (a->text("eventName") != "action_LoopAnim") continue;
        for (const Field* p : a->list("parms")) {
            const std::string name = p->text("strVal");
            const std::string alias = aliasOf(name);
            if (!alias.empty()) routine_ = alias;
        }
    }
    // The order that starts it off says what the mission wants of it.
    alertAtOnce_ = !e.fields.text("aiEditable.spawnSettings.initialState").empty();
    const std::string entrance = e.fields.text("aiEditable.spawnSettings.entranceAnimPath");
    if (!entrance.empty()) {
        // Ways into the level are among the traversals.
        entrance_ = aliasOf(entrance);
        if (!clip(game, entrance_)) entrance_ = weapon_.animPrefix + "/traversal/" + entrance.substr(entrance.rfind('/') + 1);
        if (!clip(game, entrance_)) entrance_.clear();
    }
    turret_ = e.fields.boolean("aiEditable.movement.turretMode");
    returns_ = e.fields.boolean("aiEditable.spawnSettings.returnToSpawnPos", true);
    group_ = e.fields.text("aiEditable.groupName");

    const Vec3 size = e.fields.vector("clipModelInfo.size", {48, 48, 96});
    tuning_.capsule.radius = clampf(std::min(size.x, size.y) * 0.4f, 4, 64);
    tuning_.capsule.height = clampf(size.z * 0.85f, 2 * tuning_.capsule.radius, 200);
    whole_ = tuning_.capsule;
    tuning_.stepHeight = 20;
    tuning_.gravity = 1066;
    tuning_.walkSpeed = kWalk;
    eyeHeight_ = e.fields.vector("actorConstants.perception.eyeOffset", {0, 0, 90}).z;
    maxSpeed_ = float(e.fields.number("aiConstants.movement.moveSpeed.maxRange", 260));
    turnRate_ = radians(float(e.fields.number("aiConstants.movement.bodyTurnRate.maxRange", 360)));
    home_ = motion_.feet = before_ = e.origin;
    homeYaw_ = yaw_ = yawBefore_ = std::atan2(e.axis.x.y, e.axis.x.x);
    health_ = e.actor ? e.actor->maxHealth : 100;
    senseWait_ = game.random(0, 0.15f);
    voiceWait_ = game.random(4, 20);

    // Follow the chain of path nodes that its first target starts.
    if (!e.targets.empty()) {
        std::set<EntityId> seen;
        const Entity* at = game.world().find(e.targets[0]);
        while (at && at->className.find("Path") != std::string::npos && seen.insert(at->id).second) {
            patrol_.push_back(at->id);
            at = at->targets.empty() ? nullptr : game.world().find(at->targets[0]);
        }
    }
    enter(game, State::Idle);
}

std::shared_ptr<const AnimClip> Bandit::clip(const Game& game, const std::string& alias, size_t variation) const {
    return model_ && game.assets().anims ? game.assets().anims(model_->model.def, alias, variation) : nullptr;
}

void Bandit::play(Game& game, const std::string& alias, bool loop, float fade) {
    if (alias_ == alias && loop) return;
    std::shared_ptr<const AnimClip> c = clip(game, alias, loop ? 0 : size_t(game.rng()() % 7));
    if (!c && loop) c = clip(game, weapon_.animPrefix + "/combat/idle");
    alias_ = alias;
    player_.speed = 1;
    player_.play(std::move(c), loop, fade);
}

void Bandit::say(Game& game, const char* what, float chance) {
    if (chance < 1 && game.random(0, 1) > chance) return;
    game.voice(std::string(kVoice) + what, eye(), uint64_t(entity_));
}

void Bandit::enter(Game& game, State s) {
    if (state_ == State::Dead) return;
    if (state_ == State::Enter && s != State::Enter) game.silence(uint64_t(entity_));  // the zipline's hum
    state_ = s;
    inState_ = 0;
    path_.points.clear();
    repath_ = 0;
    wish_ = {};
    game.world().setInCombat(entity_, fighting());
    if (s == State::Shoot) burst_ = 0, pause_ = game.random(0.1f, 0.5f), strafeWait_ = game.random(1, 2.5f);
    if (s == State::Strike) struck_ = false, strikeFor_ = 0;
    if (s == State::Search) say(game, "enemy_lost");
}

void Bandit::show(Game& game) {
    // Those the mission sends in the middle of a fight come for the player.
    const Entity* e = game.world().get(entity_);
    if (e) motion_.feet = before_ = e->origin, home_ = e->origin;
    if (alertAtOnce_) {
        lastKnown_ = game.playerFeet();
        sinceSeen_ = 0;
        enter(game, entrance_.empty() ? State::Chase : State::Enter);
        if (state_ == State::Enter) alias_ = entrance_, player_.speed = 1, player_.play(clip(game, entrance_), false, 0);
    }
}

void Bandit::calm(Game& game) {
    if (dead()) return;
    notice_ = 0, sees_ = false, sinceSeen_ = 1e9f, clip_ = weapon_.clipSize, reload_ = 0, burst_ = 0;
    const Entity* e = game.world().get(entity_);
    motion_ = CharacterMotion();
    motion_.feet = before_ = e && e->bindParent != kNoEntity ? e->origin : home_;
    yaw_ = yawBefore_ = homeYaw_;
    patrolAt_ = 0;
    tuning_.capsule = whole_, squeeze_ = 0;
    enter(game, State::Idle);
}

void Bandit::hear(Game& game, Vec3 where) {
    if (dead() || fighting()) return;
    lastKnown_ = where;
    sinceSeen_ = 0;
    enter(game, State::Notice);
}

void Bandit::perceive(Game& game, float dt) {
    sinceSeen_ += dt;
    senseWait_ -= dt;
    if (senseWait_ > 0) return;
    senseWait_ += 0.15f;
    sees_ = false;
    if (!game.playerAlive() || game.phase() == Game::Phase::Cinematic) return;
    const Vec3 target = game.playerEye(), from = eye(), d = target - from;
    const float distance = length(d), range = kSightRange * (game.playerCrouching() && !fighting() ? 0.55f : 1);
    if (distance > range && !fighting()) return;
    const bool alarmed = fighting() || state_ == State::Search;
    if (!alarmed && distance > 70 && std::fabs(std::remainder(yawTo(from, target) - yaw_, 2 * kPi)) > kSightHalfAngle) return;
    const Vec3 middle = game.playerFeet() + (target - game.playerFeet()) * 0.6f;
    if (!game.solids().sees(from, target) && !game.solids().sees(from, middle)) {
        notice_ = std::max(0.0f, notice_ - 0.1f);
        return;
    }
    if (!alarmed) {
        // The further away, the longer it takes.
        notice_ += 0.15f / clampf(distance / 1100, 0.15f, 1.6f);
        if (notice_ < 1) return;
    }
    const bool news = !fighting();
    sees_ = true;
    sinceSeen_ = 0;
    lastKnown_ = game.playerFeet();
    if (news) {
        say(game, state_ == State::Search ? "enemy_resighted" : "enemy_sighted");
        enter(game, State::Notice);
        game.noise(eye(), kShoutRange, this);
    }
}

void Bandit::turnTo(float yaw, float dt) {
    const float d = std::remainder(yaw - yaw_, 2 * kPi);
    yaw_ = std::remainder(yaw_ + clampf(d, -turnRate_ * dt, turnRate_ * dt), 2 * kPi);
}

void Bandit::follow(Game& game, float dt, Vec3 goal, float speed) {
    const NavMesh& nav = game.assets().nav;
    const Vec3 feet = motion_.feet;
    repath_ -= dt;
    if (!nav.empty() && (path_.points.empty() ? repath_ <= 0 : (repath_ <= 0 && lengthSq(goal - pathGoal_) > 40 * 40) || repath_ < -3)) {
        thread_local NavScratch scratch;
        NavOptions options;
        options.maxDrop = 320;  // the mission has them jump down into halls
        options.obstacles = game.solids().obstacles().data();
        options.obstacleCount = game.solids().obstacles().size();
        nav.findPath(feet, goal, options, scratch, path_);
        pathGoal_ = goal;
        next_ = 1;
        repath_ = game.random(0.35f, 0.55f);
    }
    Vec3 to = goal;
    if (!path_.points.empty()) {
        while (next_ < path_.points.size()) {
            const Vec3 d = path_.points[next_].position - feet;
            if (flat(d) > (next_ + 1 == path_.points.size() ? 8.0f : 20.0f) || std::fabs(d.z) > 90) break;
            ++next_;
        }
        if (next_ >= path_.points.size()) return;
        to = path_.points[next_].position;
        if (path_.points[next_].move == NavMove::BarrierUp && motion_.grounded && to.z > feet.z + tuning_.stepHeight && flat(to - feet) < 60)
            motion_.velocity.z = std::sqrt(2 * tuning_.gravity * (to.z - feet.z + 14)), motion_.grounded = false;
    } else if (!nav.empty()) {
        return;  // no way there from here
    }
    const Vec3 d{to.x - feet.x, to.y - feet.y, 0};
    const float l = length(d);
    if (l < 2) return;
    wish_ = d * (std::min(speed, l / dt * 0.5f) / l);
    // Getting nowhere: open a door that is in the way, or try another line.
    if (actual_ < 0.2f * speed) stuck_ += dt;
    else stuck_ = std::max(0.0f, stuck_ - 2 * dt);
    if (stuck_ > 0.3f)
        for (const Entity& e : game.world().entities())
            if (e.className == "idDoor_Parametric" && e.present() && lengthSq(e.origin - feet) < 120 * 120)
                if (DoorLogic* door = doorOf(game.world().get(e.id)); door && !door->locked() && door->state() == DoorLogic::State::Closed)
                    game.world().use(e.id, entity_);
    if (stuck_ > 0.5f && squeeze_ <= 0) squeeze_ = 1.5f;  // the way may lead through a gap that is too tight for it
    if (stuck_ > 0.8f) {
        const float side = game.random(-1, 1) < 0 ? -1.0f : 1.0f;
        wish_ = Vec3{-d.y, d.x, 0} * (side * speed / l);
        if (stuck_ > 1.1f) stuck_ = 0, repath_ = 0, path_.points.clear();
    }
}

void Bandit::fire(Game& game) {
    const Vec3 from = eye(), target = game.playerFeet() + (game.playerEye() - game.playerFeet()) * 0.75f;
    float spread = kBestSpread + (kFirstSpread - kBestSpread) * std::exp(-aimTime_ / 0.8f);
    spread += 3.0f * clampf(flat(game.playerVelocity()) / 300, 0, 1);
    if (flat(motion_.velocity) > 20) spread += 1.5f;
    const Vec3 dir = spreadDirection(normalize(target - from), radians(spread), game.rng());
    const Vec3 end = from + dir * weapon_.range;
    TraceHit hit;
    const bool wall = game.solids().trace(from, end, kShotContents, hit);
    const Vec3 stop = wall ? hit.position : end, at = muzzle();
    // The player is an upright capsule.
    const float reach = length(stop - from);
    const Vec3 low = game.playerFeet() + Vec3{0, 0, 14}, high = game.playerEye();
    float best = 1e9f, along = 0;
    for (int i = 0; i <= 8; ++i) {
        const Vec3 p = lerp(low, high, float(i) / 8);
        const float t = clampf(dot(p - from, dir), 0, reach), d = length(from + dir * t - p);
        if (d < best) best = d, along = t;
    }
    --clip_;
    kick_ = 1;
    game.flash(at, weapon_.automatic ? 26.0f : 20.0f);
    game.sound(clip_ == 0 && !weapon_.lastShotSound.empty() ? weapon_.lastShotSound : weapon_.shotSound, at, uint64_t(entity_));
    if (best < 15 && game.playerAlive()) {
        game.tracer(at, from + dir * along);
        game.hurtPlayer(weapon_.damage, from, entity_);
    } else {
        game.tracer(at, stop);
        if (wall) game.impact(hit);
    }
}

void Bandit::shoot(Game& game, float dt) {
    const float yaw = yawTo(motion_.feet, lastKnown_);
    turnTo(yaw, dt);
    aimTime_ = sees_ ? aimTime_ + dt : 0;
    const float distance = length(game.playerFeet() - motion_.feet);

    // Steps to a side now and then, and away from someone who is too close.
    strafeWait_ -= dt;
    if (strafeWait_ <= 0 && strafe_ == 0) {
        strafe_ = game.random(-1, 1) < 0 ? -1.0f : 1.0f;
        strafeWait_ = game.random(0.5f, 1.1f);
        const Vec3 side = Vec3{-std::sin(yaw_), std::cos(yaw_), 0} * strafe_;
        if (!game.assets().nav.empty() && !game.assets().nav.walkStraight(motion_.feet, motion_.feet + side * 90).reached) strafe_ = 0;
    } else if (strafeWait_ <= 0) {
        strafe_ = 0;
        strafeWait_ = game.random(1.2f, 3.5f);
    }
    if (strafe_ != 0) wish_ = Vec3{-std::sin(yaw_), std::cos(yaw_), 0} * (strafe_ * kWalk);
    if (distance < kTooClose) {
        const Vec3 back = Vec3{std::cos(yaw_), std::sin(yaw_), 0} * -1.0f;
        if (game.assets().nav.empty() || game.assets().nav.walkStraight(motion_.feet, motion_.feet + back * 60).reached) wish_ = back * kWalk;
    }

    if (reload_ > 0) return;
    if (clip_ <= 0) {
        reload_ = 1.5f;
        play(game, weapon_.animPrefix + "/combat/reloadclip", false);
        if (player_.clip()) reload_ = clampf(player_.clip()->seconds(), 0.8f, 4);
        say(game, "reloading", 0.5f);
        return;
    }
    pause_ -= dt;
    burst_ -= dt;
    if (pause_ > 0 || !sees_ || std::fabs(std::remainder(yaw - yaw_, 2 * kPi)) > 0.25f) return;
    if (burst_ <= -weapon_.pauseMax) burst_ = game.random(weapon_.burstMin, weapon_.burstMax);  // the next burst
    fire(game);
    if (weapon_.automatic) pause_ = burst_ > 0 ? weapon_.interval : weapon_.pauseMax * game.random(0.8f, 1.3f);
    else pause_ = std::max(weapon_.interval, game.random(weapon_.pauseMin, weapon_.pauseMax)) + (burst_ > 0 ? 0 : game.random(0.4f, 1.5f));
    if (burst_ <= 0) burst_ = -1e9f;
}

void Bandit::strike(Game& game, float dt) {
    turnTo(yawTo(motion_.feet, game.playerFeet()), dt * 0.6f);
    if (strikeFor_ == 0) {
        play(game, weapon_.animPrefix + "/combat/meleeforward", false, 0.1f);
        say(game, "charging", 0.3f);
    }
    strikeFor_ += dt;
    bool hit = false;
    if (player_.clip()) {
        const AnimEvents* list = model_->model.def.eventsOf(player_.clip()->name());
        bool any = false;
        if (list)
            for (const AnimEvent& e : list->events) any |= e.type == "ae_startMeleeTraceTag";
        if (any)
            for (const AnimEvent* e : eventsBetween(*list, player_.previousFrame(), player_.frame())) hit |= e->type == "ae_startMeleeTraceTag";
        else hit = !struck_ && strikeFor_ > 0.4f * player_.clip()->seconds();
    } else {
        hit = !struck_ && strikeFor_ > 0.3f;
    }
    if (hit && !struck_) {
        const Vec3 d = game.playerFeet() - motion_.feet;
        const bool ahead = std::cos(std::remainder(yawTo({}, d) - yaw_, 2 * kPi)) > 0.5f;
        if (flat(d) < kStrikeReach && std::fabs(d.z) < 70 && ahead && game.playerAlive()) {
            struck_ = true;
            game.hurtPlayer(weapon_.damage, eye(), entity_);
        }
    }
    if (player_.clip() ? player_.finished() : strikeFor_ > 1) enter(game, State::Chase);
}

void Bandit::think(Game& game, float dt) {
    const Vec3 player = game.playerFeet();
    const float distance = length(player - motion_.feet);
    const bool alive = game.playerAlive();
    const float range = weapon_.automatic ? kRifleRange : kPistolRange;
    if (fighting() && !alive) return enter(game, State::Search);
    switch (state_) {
    case State::Idle: {
        if (patrol_.empty()) {
            if (returns_ && flat(home_ - motion_.feet) > 40) return follow(game, dt, home_, kWalk);
            turnTo(homeYaw_, dt * 0.4f);
            break;
        }
        const Entity* node = game.world().get(patrol_[patrolAt_]);
        if (patrolWait_ > 0) {
            patrolWait_ -= dt;
        } else if (node && flat(node->origin - motion_.feet) > 24 && inState_ < 40) {
            follow(game, dt, node->origin, kWalk);
        } else {
            patrolAt_ = (patrolAt_ + 1) % patrol_.size();
            patrolWait_ = game.random(1, 4);
            inState_ = 0;
        }
        if (voiceWait_ <= 0) {
            say(game, "relaxed_chatter", 0.4f);
            voiceWait_ = game.random(12, 30);
        }
        break;
    }
    case State::Notice:
        turnTo(yawTo(motion_.feet, lastKnown_), dt);
        if (inState_ > (weapon_.melee ? 0.25f : 0.45f)) enter(game, State::Chase);
        break;
    case State::Chase:
        if (weapon_.melee) {
            if (sees_ && distance < kStrikeRange && std::fabs(player.z - motion_.feet.z) < 60) return enter(game, State::Strike);
        } else if (sees_ && distance < range) {
            return enter(game, State::Shoot);
        }
        // For a moment after losing sight it still guesses right where the player went.
        if (sinceSeen_ < 2) lastKnown_ = player;
        if (sinceSeen_ > kLoseAfter || (sinceSeen_ > 3 && flat(lastKnown_ - motion_.feet) < 60)) return enter(game, State::Search);
        follow(game, dt, lastKnown_, std::min(kRun, maxSpeed_));
        if (voiceWait_ <= 0) {
            say(game, "taunt_chatter", 0.5f);
            voiceWait_ = game.random(6, 14);
        }
        break;
    case State::Shoot:
        if (!sees_ && sinceSeen_ > 0.8f && reload_ <= 0) return enter(game, State::Chase);
        if (distance > range * 1.2f && reload_ <= 0) return enter(game, State::Chase);
        shoot(game, dt);
        break;
    case State::Strike: strike(game, dt); break;
    case State::Search:
        if (inState_ < 6) {
            turnTo(yaw_ + std::sin(inState_ * 1.1f), dt * 0.4f);
        } else {
            enter(game, State::Idle);
            notice_ = 0.5f;
        }
        break;
    case State::Enter:
    case State::Dead: break;
    }
}

void Bandit::animate(Game& game, float dt) {
    const std::string& p = weapon_.animPrefix;
    const Vec3 v{motion_.velocity.x, motion_.velocity.y, 0};
    const float speed = length(v);
    if (state_ != State::Dead && state_ != State::Strike && state_ != State::Enter && reload_ <= 0) {
        if (speed > 25 && motion_.grounded) {
            const float a = std::remainder(std::atan2(v.y, v.x) - yaw_, 2 * kPi);
            const char* way = std::fabs(a) < 0.8f ? "forward" : std::fabs(a) > 2.35f ? "back" : a > 0 ? "left" : "right";
            const bool relaxed = state_ == State::Idle && speed < 130;
            play(game, p + (relaxed ? "/relaxed/walk" : speed < 130 ? "/combat/walk" : "/combat/run") + way, true);
            // Keep the feet in step with the ground.
            if (const AnimClip* c = player_.clip(); c && c->seconds() > 0) {
                const float natural = flat(c->endRoot().translation) / c->seconds();
                player_.speed = natural > 10 ? clampf(speed / natural, 0.5f, 2) : 1;
            }
        } else if (state_ == State::Idle) {
            play(game, routine_.empty() ? p + "/relaxed/idle" : routine_, true, 0.3f);
        } else {
            play(game, p + "/combat/idle", true);
        }
    }
    const RigidTransform moved = player_.update(dt);
    if (state_ == State::Enter) {
        // On a line or a ledge, where nothing is in the way.
        motion_.feet += transformVector(Mat4::rotationZ(yaw_), moved.translation);
    } else if (state_ == State::Dead && player_.clip()) {
        // The body goes where the animation throws it.
        const float c = std::cos(yaw_), s = std::sin(yaw_);
        const Vec3 d{moved.translation.x * c - moved.translation.y * s, moved.translation.x * s + moved.translation.y * c, 0};
        const LevelSolids::Query solid(game.solids(), Mover::Character, entity_);
        motion_.feet = slideCapsule(solid, tuning_.capsule, motion_.feet, d, true, tuning_.minGroundZ, nullptr);
    }
    if (pain_) {
        painFrame_ += dt * float(std::max(1, pain_->framesPerSecond()));
        if (painFrame_ > pain_->lastFrame()) pain_ = nullptr;
    }
    kick_ = std::max(0.0f, kick_ - 8 * dt);
    const bool aiming = state_ == State::Shoot || state_ == State::Notice;
    const Vec3 to = game.playerEye() - eye();
    const float pitch = aiming ? clampf(std::atan2(to.z, flat(to)), -0.9f, 0.9f) : 0;
    aimPitch_ += (pitch - aimPitch_) * (1 - std::exp(-8 * dt));
    events(game);
    posed_ = false;
}

void Bandit::events(Game& game) {
    if (!player_.clip()) return;
    const AnimEvents* list = model_->model.def.eventsOf(player_.clip()->name());
    if (!list) return;
    for (const AnimEvent* e : eventsBetween(*list, player_.previousFrame(), player_.frame())) {
        const bool foot = e->type == "ae_leftFoot" || e->type == "ae_rightFoot";
        if (foot) {
            const Entity* self = game.world().get(entity_);
            if (motion_.grounded && self) game.sound(self->fields.text("actorConstants.actorSounds.sndFootsteps"), motion_.feet);
        } else if (e->type.compare(0, 8, "ae_sound") == 0 && e->parameters.size() == 1) {
            game.sound(e->parameters[0].second, chest(), uint64_t(entity_));
        }
    }
}

void Bandit::step(Game& game, float dt) {
    before_ = motion_.feet;
    yawBefore_ = yaw_;
    if (dead()) {
        inState_ += dt;
        checkFloor(game);
        const bool resting = player_.finished() && motion_.grounded && inState_ > 1;
        if (resting) return;
        tuning_.capsule.height = 2 * tuning_.capsule.radius;
        motion_.step(dt, {}, 0, tuning_, LevelSolids::Query(game.solids(), Mover::Character, entity_));
        animate(game, dt);
        return;
    }
    inState_ += dt;
    voiceWait_ -= dt;
    wish_ = {};
    const Entity* self = game.world().get(entity_);
    const bool carried = self && self->bindParent != kNoEntity;
    if (carried) motion_.feet = self->origin, motion_.velocity = {}, motion_.grounded = true;
    if (state_ == State::Enter) {
        animate(game, dt);
        if (player_.finished()) motion_.velocity = {}, motion_.grounded = false, enter(game, State::Chase);
        game.world().setTransform(entity_, motion_.feet, Axis::fromAngles(0, yaw_ * 180 / kPi, 0));
        return;
    }
    perceive(game, dt);
    if (reload_ > 0) {
        reload_ -= dt;
        if (reload_ <= 0) reload_ = 0, clip_ = weapon_.clipSize, alias_.clear();
    }
    think(game, dt);
    if (state_ == State::Chase || (state_ == State::Idle && lengthSq(wish_) > 1)) {
        if (lengthSq(wish_) > 1) turnTo(std::atan2(wish_.y, wish_.x), dt);
        else turnTo(yawTo(motion_.feet, lastKnown_), dt);
    }
    if (turret_) wish_ = {};
    // Standing on the spot costs next to nothing.
    squeeze(game, dt);
    if (!carried) checkFloor(game);
    if (!carried && (lengthSq(wish_) > 0 || !motion_.grounded || lengthSq(motion_.velocity) > 1))
        motion_.step(dt, wish_, 0, tuning_, LevelSolids::Query(game.solids(), Mover::Character, entity_));
    motion_.settle(dt);
    actual_ = flat(motion_.feet - before_) / dt;
    animate(game, dt);
    game.world().setTransform(entity_, motion_.feet, Axis::fromAngles(0, yaw_ * 180 / kPi, 0));
}

// Navigation lets characters through some gaps that their capsules do not fit. Being thin for a moment helps,
// and lasts until there is room again.
void Bandit::squeeze(Game& game, float dt) {
    if (squeeze_ > 0) {
        squeeze_ -= dt;
        tuning_.capsule.radius = 0.4f * whole_.radius, tuning_.capsule.height = 0.6f * whole_.height;
    } else if (tuning_.capsule.radius < whole_.radius) {
        Contact c;
        const LevelSolids::Query solid(game.solids(), Mover::Character, entity_);
        if (!solid.deepest(whole_, motion_.feet, 0.15f * whole_.radius, c)) tuning_.capsule = whole_;
    }
}

// What one stands on can go away.
void Bandit::checkFloor(Game& game) {
    if (!motion_.grounded || --floorWait_ > 0) return;
    floorWait_ = 6;
    const LevelSolids::Query solid(game.solids(), Mover::Character, entity_);
    if (!solid.support(tuning_.capsule, motion_.feet, 0.1f * tuning_.capsule.radius, tuning_.minGroundZ)) motion_.grounded = false;
}

void Bandit::hurt(Game& game, const HitBox* where, Vec3 from) {
    if (dead()) return;
    const bool front = std::cos(std::remainder(yawTo(motion_.feet, from) - yaw_, 2 * kPi)) >= 0;
    if (where && !where->painGroup.empty()) {
        pain_ = clip(game, weapon_.animPrefix + "/pain/twitch/" + (front ? "front/" : "back/") + where->painGroup, size_t(game.rng()() % 3));
        if (pain_ && !pain_->additive()) pain_ = nullptr;
        painFrame_ = 0;
    }
    aimTime_ = 0;
    pause_ = std::max(pause_, 0.35f);
    say(game, "pain", 0.7f);
    if (!fighting()) {
        lastKnown_ = game.playerFeet();
        sinceSeen_ = 0;
        enter(game, State::Notice);
        game.noise(eye(), kShoutRange, this);
    }
}

void Bandit::die(Game& game, Vec3 from) {
    if (dead()) return;
    const float a = std::remainder(yawTo(motion_.feet, from) - yaw_, 2 * kPi);
    const char* side = std::fabs(a) < 0.8f ? "front" : std::fabs(a) > 2.35f ? "back" : a > 0 ? "left" : "right";
    enter(game, State::Dead);
    say(game, "death");
    if (!model_) return;
    // Any that fits the side; if there is none, any at all.
    std::vector<const DeathClip*> fits;
    for (const DeathClip& d : model_->deaths)
        if (d.side == side) fits.push_back(&d);
    if (fits.empty())
        for (const DeathClip& d : model_->deaths) fits.push_back(&d);
    pain_ = nullptr;
    if (!fits.empty()) play(game, fits[game.rng()() % fits.size()]->alias, false, 0.12f);
}

float Bandit::damageScale(const HitBox* where) const {
    const auto it = where ? damageScales_.find(where->damageGroup) : damageScales_.end();
    return it == damageScales_.end() ? 1 : it->second;
}

Mat4 Bandit::placement(float ahead) const {
    const float yaw = yawBefore_ + std::remainder(yaw_ - yawBefore_, 2 * kPi) * ahead;
    return Mat4::translation(lerp(before_, motion_.feet, ahead) + Vec3{0, 0, motion_.stepOffset}) * Mat4::rotationZ(yaw);
}

void Bandit::pose() {
    if (posed_ || !model_) return;
    posed_ = true;
    const Skeleton& skeleton = model_->model.skeleton;
    player_.pose(skeleton, pose_);
    if (pain_) {
        Pose twitch;
        pain_->sample(painFrame_, skeleton, twitch);
        addPose(pose_, twitch, 1);
    }
    const float up = aimPitch_ + 0.12f * kick_;
    if (state_ != State::Dead && std::fabs(up) > 0.01f && !model_->aim.empty())
        turnJoints(skeleton, pose_, model_->aim, axisAngle({0, 1, 0}, -up));
    modelMatrices(skeleton, pose_, joints_);
    skinningPalette(skeleton, joints_, palette_);
    if (gun_ && hand_) {
        // The gun does not move in itself.
        std::vector<JointMatrix> own;
        modelMatrices(gun_->model.skeleton, gun_->model.skeleton.bind, own);
        skinningPalette(gun_->model.skeleton, own, gunPalette_);
    }
}

bool Bandit::hitBy(Vec3 a, Vec3 b, BodyHit& hit) {
    const Vec3 middle = motion_.feet + Vec3{0, 0, 45}, d = b - a;
    const float t = clampf(dot(middle - a, d) / std::max(1e-6f, lengthSq(d)), 0, 1);
    if (lengthSq(a + d * t - middle) > 95 * 95) return false;
    if (!model_ || model_->hitBoxes.empty()) {
        // No model: a cylinder will do.
        const Vec3 p = a + d * t;
        if (flat(p - middle) > tuning_.capsule.radius || std::fabs(p.z - middle.z) > 45) return false;
        hit.fraction = t, hit.box = nullptr;
        return true;
    }
    pose();
    const float c = std::cos(yaw_), s = std::sin(yaw_);
    auto local = [&](Vec3 p) {
        p -= motion_.feet;
        return Vec3{p.x * c + p.y * s, -p.x * s + p.y * c, p.z};
    };
    return hitBody(model_->hitBoxes, joints_, local(a), local(b), hit);
}

Vec3 Bandit::muzzle() {
    const float c = std::cos(yaw_), s = std::sin(yaw_);
    Vec3 p{24, -6, eyeHeight_ * 0.75f};
    if (model_ && hand_) {
        pose();
        RigidTransform at = tagTransform(*hand_, model_->model.skeleton, joints_);
        if (gun_)
            if (const JointTag* tag = gun_->model.def.tag("_info", "muzzle")) {
                std::vector<JointMatrix> own;
                modelMatrices(gun_->model.skeleton, gun_->model.skeleton.bind, own);
                at = at * tagTransform(*tag, gun_->model.skeleton, own);
            }
        p = at.translation;
    }
    return motion_.feet + Vec3{p.x * c - p.y * s, p.x * s + p.y * c, p.z};
}

void Bandit::draw(DynamicFrame& frame, float ahead) {
    if (!model_ || model_->mesh == kNone) return;
    pose();
    const Mat4 at = placement(ahead);
    DynamicInstance& body = frame.add(model_->mesh, at);
    frame.pose(body, palette_.data(), palette_.size());
    if (gun_ && hand_ && gun_->mesh != kNone) {
        DynamicInstance& gun = frame.add(gun_->mesh, at * toMat4(toMatrix(tagTransform(*hand_, model_->model.skeleton, joints_))));
        frame.pose(gun, gunPalette_.data(), gunPalette_.size());
    }
}

}  // namespace rage::game
