// The part of Bandit that carries out what its kind decides (see fighter_kind.h), and what its armour and shield do.
#include "engine/game/play/bandit.h"

#include "engine/game/play/game.h"

namespace rage::game {
namespace {

constexpr float kGiveUp = 9;      // seconds without a sight of the enemy, as for any bandit

float yawTo(Vec3 from, Vec3 to) { return std::atan2(to.y - from.y, to.x - from.x); }
float flat(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

}  // namespace

void Bandit::becomeKind(Game& game, const Entity& e) {
    armour_.read(e.fields);
    if (!model_) return;
    kind_ = makeKind(*game.assets().decls, e.fields, weapon_, [this, &game](const std::string& alias) {
        const std::shared_ptr<const AnimClip> c = clip(game, alias);
        return c && c->seconds() >= 0.1f ? c->seconds() : 0.0f;
    });
    if (const Field* pack = game.assets().decls->find("inventoryitem", "inventory/ai/regime/jetpack")) packMesh_ = lowerName(pack->text("edit.thirdPersonStatic"));
    shieldMesh_ = lowerName(e.fields.text("aiEditable.attachment.name"));
    // Machines and giants have their eyes anywhere. The middle of the trunk is what one aims at.
    if (kind_ && (eyeHeight_ < 50 || eyeHeight_ > 110)) {
        player_.play(clip(game, named(game, "combat/idle")), true, 0);
        pose();
        float sum = 0, n = 0;
        for (const HitBox& h : model_->hitBoxes)
            if (h.damageGroup.compare(0, 5, "torso") == 0 && size_t(h.joint) < joints_.size()) sum += transformPoint(joints_[size_t(h.joint)], (h.box.min + h.box.max) * 0.5f).z, n += 1;
        if (n > 0) middle_ = clampf(sum / n / eyeHeight_, 0.3f, 3);
        posed_ = false;
    }
    armour_.carried = !shieldMesh_.empty();
    if (!shieldMesh_.empty()) shieldTag_ = model_->model.def.tag(shieldMesh_, "left_hand");
    if (!kind_) return;
    // Chosen by measurement: whoever knows it and runs round one with a shield gets past it, whoever stands before it mostly loses.
    if (game.skill() < kHard) kind_->eases = 2;
    // The jet's fire says 400 units, less than the weapon wants to be used from.
    if (hasMissile_) missile_.range = std::max(missile_.range, 1.5f * std::min(weapon_.range, 4096.0f));
    // And the rocket of the boss would leave nobody alive. Two in a row may.
    if (hasMissile_ && missile_.blast * missile_.blastOnPlayer > 35) missile_.blastOnPlayer = 35 / missile_.blast;
    if (kind_->turnRate > 0) turnRate_ = kind_->turnRate;
    traits_.takesCover = kind_->takesCover;
    walks_ = clip(game, weapon_.animPrefix + "/combat/runforward") == nullptr && clip(game, "combat/runforward") == nullptr;
}

// True if the kind took this step.
bool Bandit::ownWay(Game& game, float dt) {
    if (!kind_ || (state_ != State::Chase && state_ != State::Shoot && state_ != State::Own)) return false;
    const Vec3 enemy = foe_.feet, d = enemy - motion_.feet;
    KindSight s;
    s.dt = dt, s.distance = flat(d), s.angle = std::remainder(yawTo({}, d) - yaw_, 2 * kPi), s.rise = d.z;
    s.sees = sees_, s.unseen = sinceSeen_, s.health = health_ > 0 ? game.world().get(entity_)->actor->health / health_ : 1;
    s.shots = std::exchange(shotsNow_, 0);
    const bool acts = state_ == State::Own && order_.what == KindOrder::Do::Perform;
    s.done = acts && !order_.loop && (player_.clip() ? player_.finished() : inState_ > 1);
    // Asked for only now and then: the answer changes slowly.
    if ((straightWait_ -= dt) <= 0) {
        straightWait_ = 0.2f;
        straight_ = sees_ && (game.assets().nav.empty() || game.assets().nav.walkStraight(motion_.feet, enemy).reached);
    }
    s.straight = straight_;
    const KindOrder& o = kind_->decide(s, game.rng());
    aimTime_ = sees_ ? aimTime_ + dt : 0;
    if (kind_->turnRate > 0) turnRate_ = kind_->turnRate;
    order_ = o;
    if (kind_->renews > 0) armour_.setShield(kind_->renews * armour_.shieldMost()), kind_->renews = 0;
    if (o.what == KindOrder::Do::AsUsual) {
        if (state_ == State::Own) enter(game, State::Chase);
        return false;
    }
    // What it was at when something else came between begins anew: its clip is not running any more.
    if (state_ != State::Own) enter(game, State::Own), performed_ = o.serial - 1;
    if (o.what == KindOrder::Do::Perform) {
        if (o.serial != performed_) {
            performed_ = o.serial, struck_ = false, strikeFor_ = 0;
            alias_.clear();
            play(game, o.clip, o.loop, 0.15f);
            game.log("does " + o.clip + " " + game.world().get(entity_)->name);
        }
        strikeFor_ += dt;
        turnTo(yawTo(motion_.feet, enemy), dt * o.turn);
        if (o.blow > 0) ownBlow(game, o);
    } else {
        // Out of sight for long: it goes to look, as the others.
        if (sinceSeen_ > kGiveUp || (sinceSeen_ > 3 && flat(lastKnown_ - motion_.feet) < 60)) return kind_->calm(), enter(game, State::Search), true;
        if (sinceSeen_ < 2) lastKnown_ = enemy;
        const Vec3 ahead{std::cos(yaw_), std::sin(yaw_), 0};
        const auto step = [&](Vec3 way, float speed) {
            if (game.assets().nav.empty() || game.assets().nav.walkStraight(motion_.feet, motion_.feet + way * 70).reached) wish_ = way * speed;
        };
        const float slow = walks_ ? 100.0f : 88.0f, fast = walks_ ? 115.0f : std::min(maxSpeed_, 230.0f);
        switch (o.what) {
        case KindOrder::Do::Approach: follow(game, dt, lastKnown_, o.speed > 0 ? o.speed : fast); break;
        case KindOrder::Do::BackOff: step(ahead * -1.0f, slow); break;
        case KindOrder::Do::Circle: step(Vec3{-ahead.y, ahead.x, 0} * float(o.side), slow); break;
        default: break;
        }
        if (o.what == KindOrder::Do::Stand && o.spin != 0) yaw_ = std::remainder(yaw_ + o.spin * dt, 2 * kPi);
        // Faces the enemy whenever it sees them, and else where it goes.
        if (sees_ || lengthSq(wish_) < 1) turnTo(yawTo(motion_.feet, lastKnown_), dt * (sees_ && o.what == KindOrder::Do::Stand ? o.turn : 1));
        else turnTo(std::atan2(wish_.y, wish_.x), dt);
    }
    const Vec3 chest = foe_.feet + (foe_.eye - foe_.feet) * 0.7f;
    aimAt_ = o.late <= 0 || lengthSq(chest - aimAt_) > 400 * 400 ? chest : lerp(aimAt_, chest, 1 - std::exp(-dt / o.late));
    if (o.fire) {
        if (hasMissile_ && missile_.kind == ProjectileDef::Kind::Grenade) lob(game, o.spread);
        else if (o.plain) fire(game, o.spread), firing_ = 0.6f;
        else volley(game, eye(), aimAt_, o.spread), firing_ = 0.6f;
        clip_ = std::max(clip_, 1);  // these never have to load
    }
    return true;
}

// Throws in an arc to where the enemy stands, to burst a moment after it lands: time to run.
void Bandit::lob(Game& game, float spread) {
    const Vec3 from = muzzle(), way = foe_.feet - from;
    const float distance = length(way), seconds = clampf(distance / std::max(300.0f, missile_.speed), 0.5f, 1.8f), off = std::tan(radians(spread)) * distance;
    ProjectileDef what = missile_;
    what.fuse = seconds + 0.45f;
    game.sound(weapon_.shotSound, from, uint64_t(entity_));
    game.flash(from, 30);
    game.launch(what, entity_, from, lobVelocity(from, foe_.feet + Vec3{game.random(-off, off), game.random(-off, off), 8}, missile_.gravity, seconds));
}

// Hits with what the clip marks as dangerous.
void Bandit::ownBlow(Game& game, const KindOrder& o) {
    if (struck_ || !player_.clip()) return;
    const AnimEvents* list = model_->model.def.eventsOf(player_.clip()->name());
    const float now = player_.frame();
    bool swings = false, marked = false;
    for (const AnimEvent& e : list ? list->events : std::vector<AnimEvent>()) {
        if (e.type.compare(0, 18, "ae_startMeleeTrace") != 0 && e.type != "ae_meleePunch" && e.type != "ae_meleeKick") continue;
        marked = true;
        float until = float(e.frame) + 4;
        for (const AnimEvent& end : list->events)
            if (end.type == "ae_endMeleeTrace" && end.frame > e.frame) {
                until = float(end.frame);
                break;
            }
        swings |= now >= float(e.frame) && now <= until;
    }
    if (!marked) swings = strikeFor_ > 0.4f * player_.clip()->seconds() && strikeFor_ < 0.6f * player_.clip()->seconds();
    if (!swings) return;
    const Vec3 d = foe_.feet - motion_.feet;
    const float reach = (o.reach > 0 ? o.reach : 60) + tuning_.capsule.radius + 25, off = std::remainder(yawTo({}, d) - yaw_, 2 * kPi);
    // Left, right and behind are the clip's own business.
    const float middle = o.clip.find("left") != std::string::npos ? 1.4f : o.clip.find("right") != std::string::npos ? -1.4f : o.clip.find("back") != std::string::npos ? kPi : 0;
    if (flat(d) > reach || std::fabs(d.z) > 80 || std::fabs(std::remainder(off - middle, 2 * kPi)) > 1.1f || !foe_.alive) return;
    struck_ = true;
    wound(game, o.blow, eye());
}

// What is left of a hit after shield and armour; `stopped` if that is little.
float Bandit::takes(Game& game, const HitBox* where, float damage, Vec3 from, bool blast, bool& stopped) {
    stopped = heldOff_ = false;
    if (dead()) return damage;
    const float off = std::remainder(yawTo(motion_.feet, from) - yaw_, 2 * kPi);
    Armour::Blow b;
    // The rounds made for it are said to be twice as good against armour; the data has no number for it.
    const float bite = struckBy & kHarmPiercing ? 2 : 1;
    std::vector<const Armour::Zone*> broken;
    // The fuel on the back reaches around the shoulders, box by box. Only from behind is it a target.
    const std::string group = !where ? std::string() : where->damageGroup == "tank" && std::fabs(off) < 1.2f ? "torso_high" : where->damageGroup;
    if (armour_.carried && kind_ && kind_->shielded && armour_.shield() > 0 && std::fabs(off) < kShieldHalf) b = armour_.block(damage), heldOff_ = true;
    else if (blast) b = armour_.blast(damage, broken, bite);
    else b = armour_.hit(group, damage, bite);
    if (b.broke) broken.push_back(b.broke);
    for (const Armour::Zone* z : broken) game.log("armour of " + z->group + " off " + game.world().get(entity_)->name);
    if (b.shieldBroke) {
        game.log("shield down " + game.world().get(entity_)->name);
        if (kind_) kind_->shieldBroke();
    }
    // A blast in front of the shield leaves him whole but throws him all the same: there are clips for it from all sides.
    const float felt = blast && heldOff_ ? damage : b.damage;
    felt_ = health_ > 0 ? b.damage / health_ : 0;
    if (kind_ && fighting() && health_ > 0) kind_->hurt(felt / health_, std::cos(off) >= 0, where ? where->painGroup : std::string(), blast);
    stopped = b.stopped;
    return b.damage;
}

void Bandit::shortOut(Game& game) {
    if (dead() || !kind_ || !kind_->shielded || armour_.shield() <= 0) return;
    armour_.setShield(0);
    kind_->shieldBroke();
    game.log("shield down " + game.world().get(entity_)->name);
}

uint64_t Bandit::bareParts() {
    if (bareVersion_ != armour_.version()) {
        bareVersion_ = armour_.version(), bare_ = 0;
        const auto& parts = model_->model.parts;
        for (size_t i = 0; i + 1 < 64 && i < parts.size(); ++i)
            if (armour_.bare(parts[i].surface)) bare_ |= uint64_t(2) << i;
    }
    return bare_;
}

void Bandit::drawShield(DynamicFrame& frame, const Game& game, const Mat4& at) {
    if (pack_)
        if (const auto it = game.assets().props.find(packMesh_); it != game.assets().props.end() && it->second != kNone)
            if (const JointTag* tag = model_->model.def.tag(packMesh_, "torso")) frame.add(it->second, at * toMat4(toMatrix(tagTransform(*tag, model_->model.skeleton, joints_))));
    if (!shieldTag_ || !kind_ || !kind_->shielded || !fighting() || dead()) return;
    const auto it = game.assets().props.find(shieldMesh_);
    if (it == game.assets().props.end() || it->second == kNone) return;
    frame.add(it->second, at * toMat4(toMatrix(tagTransform(*shieldTag_, model_->model.skeleton, joints_))));
}

}  // namespace rage::game
