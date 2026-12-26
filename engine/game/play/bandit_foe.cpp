// Whom a Bandit fights, when that is not the player: settlers who fight beside him, and bandits who go for those.
// And what one does when a scene of the level sends him somewhere; see ally_part.cpp for the scenes.
#include <cfloat>

#include "engine/game/play/game.h"

namespace rage::game {
namespace {

constexpr float kSees = 2200;          // units
constexpr float kWithoutPlayer = 5000;  // farther than that from the player nobody begins a fight of his own
constexpr float kRatherPlayer = 0.7f;  // a bandit goes for a settler only if he is that much closer than the player
constexpr float kRatherSame = 0.6f;    // and stays with whom he has unless another is that much closer
constexpr float kArrived = 26, kPostReached = 60;
constexpr float kLongest = 8;          // seconds for a clip that never ends

float flat(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

Entity* entityNamed(World& world, const std::string& name) {
    if (name.compare(0, 7, "$player") == 0) return world.get(world.player());
    return name.empty() ? nullptr : world.find(name);
}

}  // namespace

// ---- The foe.

Bandit* Bandit::foe(Game& game) const { return foe_ == kNoEntity ? nullptr : game.banditAt(foe_); }
Vec3 Bandit::foeFeet(Game& game) const {
    const Bandit* b = foe(game);
    return b ? b->feet() : friendly_ ? lastKnown_ : game.playerFeet();
}
Vec3 Bandit::foeEye(Game& game) const {
    const Bandit* b = foe(game);
    return b ? b->eye() : friendly_ ? lastKnown_ + Vec3{0, 0, eyeHeight_} : game.playerEye();
}
Vec3 Bandit::foeVelocity(Game& game) const {
    const Bandit* b = foe(game);
    return b ? b->motion_.velocity : friendly_ ? Vec3{} : game.playerVelocity();
}
bool Bandit::foeAlive(Game& game) const {
    const Bandit* b = foe(game);
    return b ? !b->dead() : !friendly_ && game.playerAlive();
}
bool Bandit::foeOn(Game& game, Vec3 a, Vec3 b, float width, float* along) const {
    Bandit* who = foe(game);
    if (!who) return !friendly_ && game.playerOn(a, b, width, along);
    BodyHit hit;
    if (who->dead() || !who->hitBy(a, b, hit)) return false;
    if (along) *along = hit.fraction * length(b - a);
    return true;
}
void Bandit::hurtFoe(Game& game, float amount, Vec3 from) {
    if (Bandit* who = foe(game)) game.strikeBody(*who, nullptr, amount, who->chest(), normalize(who->chest() - from), entity_);
    else if (!friendly_) game.hurtPlayer(amount, from, entity_);
}

bool Bandit::threatens(const Game& game) const {
    if (friendly_ || !fighting() || sinceSeen_ >= 3) return false;
    return foe_ == kNoEntity || length(motion_.feet - game.playerFeet()) < kSees;
}

void Bandit::pickFoe(Game& game) {
    if (length(motion_.feet - game.playerFeet()) > kWithoutPlayer) {
        foe_ = kNoEntity;
        return;
    }
    Bandit* best = nullptr;
    float least = FLT_MAX;
    for (const std::unique_ptr<Bandit>& b : game.bandits()) {
        if (b->friendly_ == friendly_ || b->dead()) continue;
        const Entity* e = game.world().get(b->entity_);
        if (!e || !e->present()) continue;
        const float away = length(b->chest() - eye()) * (b->entity_ == foe_ ? kRatherSame : 1);
        if (away > kSees || away >= least || !game.solids().sees(eye(), b->chest())) continue;
        least = away, best = b.get();
    }
    if (!friendly_ && best && game.playerAlive() && kRatherPlayer * length(game.playerEye() - eye()) < least && game.solids().sees(eye(), game.playerEye())) best = nullptr;
    if (best) foe_ = best->entity_;
    else if (const Bandit* b = foe(game); !b || b->dead() || !friendly_) foe_ = kNoEntity;
}

// ---- Orders.

void Bandit::post(Game& game, Vec3 at, float yaw) {
    home_ = at, homeYaw_ = yaw, guards_ = returns_ = true;
    if (dead() || flat(at - motion_.feet) < kPostReached) return;
    order_ = {};
    order_.what = Order::What::Go, order_.to = at, order_.yaw = yaw, order_.turn = true, order_.once = true;
    if (state_ != State::React && state_ != State::Traverse && state_ != State::Enter) enter(game, State::Idle);
}

void Bandit::letGo() {
    if (order_.what == Order::What::None) return;
    if (order_.clip) alias_.clear();
    const bool sent = order_.once;
    order_ = {};
    // Wherever the scene left him is where he belongs from now on.
    if (!returns_ || (friendly_ && !sent)) home_ = motion_.feet, homeYaw_ = yaw_;
}

// Does what he was told. False: he is free to think for himself.
bool Bandit::obey(Game& game, float dt) {
    if (order_.what == Order::What::None) return false;
    if (order_.abort && fighting()) return letGo(), false;
    if (order_.what == Order::What::Go) {
        const Vec3 d = order_.to - motion_.feet;
        if (flat(d) < (order_.once ? kPostReached : kArrived) && std::fabs(d.z) < 70) {
            if (order_.once) return letGo(), false;
            order_.what = Order::What::Stay;
        } else {
            follow(game, dt, order_.to, run_);
        }
        return true;
    }
    const Entity* at = order_.focus == kNoEntity ? nullptr : game.world().get(order_.focus);
    if (at) turnTo(std::atan2(at->origin.y - motion_.feet.y, at->origin.x - motion_.feet.x), dt);
    else if (order_.turn) turnTo(order_.yaw, dt);
    return true;
}

bool Bandit::act(Game& game, const SceneStep& s, float t) {
    using Kind = SceneStep::Kind;
    World& world = game.world();
    if (order_.what == Order::What::None || order_.once) {
        order_ = {};
        order_.what = Order::What::Stay;
        if (!fighting()) enter(game, State::Idle);
    }
    const auto stand = [&] {
        if (order_.clip) alias_.clear();
        order_.clip = order_.endless = false;
        if (state_ != State::Idle && state_ != State::Traverse && state_ != State::Enter) enter(game, State::Idle);
    };
    switch (s.kind) {
    case Kind::Abort: order_.abort = s.flag; return true;
    case Kind::Focus: {
        const Entity* e = entityNamed(world, s.entity);
        order_.focus = e ? e->id : kNoEntity;
        return true;
    }
    case Kind::Loop:
    case Kind::Play:
    case Kind::Pose: {
        if (t <= 0) {
            stand();
            const std::string& node = s.kind == Kind::Pose && !s.via.empty() ? s.via : s.text;
            const std::string name = game.people() ? game.people()->clipOfNode(node, "ai/bandits/" + weapon_.animPrefix + "/combined") : node;
            const std::shared_ptr<const AnimClip> c = clip(game, name);
            if (!c || c->seconds() < 0.1f) return true;
            order_.what = Order::What::Stay, order_.clip = true, order_.endless = s.kind == Kind::Loop && s.seconds <= 0;
            // Nobody goes on painting with an enemy in front of him.
            if (order_.endless && !friendly_) order_.abort = true;
            alias_.clear();
            play(game, name, s.kind == Kind::Loop, 0.15f);
            return order_.endless;
        }
        if (s.kind == Kind::Loop) return t >= s.seconds;
        if (!player_.finished() && t < kLongest) return false;
        order_.clip = false, alias_.clear();
        return true;
    }
    case Kind::TurnTo: {
        const Entity* e = entityNamed(world, s.entity);
        if (!e) return true;
        order_.focus = kNoEntity, order_.turn = true;
        order_.yaw = std::atan2(e->origin.y - motion_.feet.y, e->origin.x - motion_.feet.x);
        return std::fabs(std::remainder(order_.yaw - yaw_, 2 * kPi)) < 0.1f || t > 2;
    }
    case Kind::MoveTo:
    case Kind::GoTo: {
        const Entity* e = s.kind == Kind::MoveTo ? entityNamed(world, s.entity) : nullptr;
        if (s.kind == Kind::MoveTo && !e) return true;
        const Vec3 to = e ? e->origin : s.at;
        if (t <= 0) {
            stand();
            order_.what = Order::What::Go, order_.to = to;
            order_.turn = s.number & 1;
            if (e) order_.yaw = std::atan2(e->axis.x.y, e->axis.x.x);
            else order_.yaw = std::atan2(s.face.y, s.face.x);
            order_.late = 1.6f * length(to - motion_.feet) / std::max(60.0f, run_) + 6;
            return false;
        }
        if (order_.what == Order::What::Stay) return true;
        if (t < order_.late) return false;
        order_.what = Order::What::Stay;
        if (s.number & 2) motion_ = CharacterMotion(), motion_.feet = before_ = to;
        return true;
    }
    case Kind::Near: {
        const Entity* e = entityNamed(world, s.entity);
        return !e || s.distance <= 0 || length(e->origin - motion_.feet) <= s.distance || t > 60;
    }
    case Kind::Idle: stand(); return true;
    case Kind::Enemy: {
        const Entity* e = entityNamed(world, s.entity);
        letGo();
        if (!e || e->id == entity_) return true;
        if (friendly_ == (e->id == world.player())) return true;
        foe_ = e->id == world.player() || !game.banditAt(e->id) ? kNoEntity : e->id;
        lastKnown_ = e->origin, sinceSeen_ = 0;
        if (!fighting()) enter(game, State::Chase);
        return true;
    }
    default: return true;
    }
}

}  // namespace rage::game
