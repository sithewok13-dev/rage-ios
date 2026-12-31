// What the mission tells an enemy to do: walk there, wait, play this, set that off. See story/action_script.h for the
// steps and order_part.cpp for where they come from.
//
// A list says at its beginning whether a fight may end it and often allows it again at its end. Most that say nothing
// end with the enemy going for the player. So (a guess that fits all the lists of the game): unless it is allowed
// outright, a fight ends nothing but the last step, when that one goes on for ever.
#include "engine/game/play/bandit.h"
#include "engine/game/play/game.h"

namespace rage::game {
namespace {

using Kind = SceneStep::Kind;

constexpr float kWalk = 88, kSprint = 280;
constexpr float kThere = 28;      // close enough
constexpr float kLongest = 20;    // guess, seconds: no clip that a step waits for is longer
constexpr float kSettle = 0.3f;   // seconds in which the last bit of a way is made up for
constexpr float kStep = 20;       // a clip that ends this much higher or lower goes over an edge
constexpr float kCarries = 24;    // units a clip has to move somebody to count as a way over things

// ai/bandits/body/rifle_relaxed/idle: "rifle/relaxed/idle" to the animations.
std::string aliasOf(const std::string& node) {
    const size_t last = node.rfind('/');
    if (last == std::string::npos) return node;
    const size_t folder = last == 0 ? std::string::npos : node.rfind('/', last - 1);
    std::string set = node.substr(folder == std::string::npos ? 0 : folder + 1, last - (folder == std::string::npos ? 0 : folder + 1));
    std::replace(set.begin(), set.end(), '_', '/');
    return set + node.substr(last);
}
float flat(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }
// The lists write $player1, the scripts hand over the name of the entity.
bool isPlayer(const std::string& name) { return name.compare(0, 7, "$player") == 0 || name == "player1"; }

}  // namespace

bool Bandit::heeds(Game& game, State s) {
    if (s == State::Idle || s == State::Dead || s == State::Traverse || s == State::Enter) return true;
    if (!mayEnd()) return told_.knows = true, false;
    release(game);
    return true;
}

void Bandit::release(Game& game) {
    if (!told_.on) return;
    const bool knows = told_.knows;
    told_ = {};
    path_.points.clear(), repath_ = 0;
    // Where it was sent is where it stays.
    home_ = motion_.feet, homeYaw_ = yaw_;
    alias_.clear();
    if (dead() || !knows) return;
    lastKnown_ = foe_.isPlayer ? game.playerFeet() : foe_.feet, sinceSeen_ = 0;
    if (state_ == State::Traverse) way_.after = State::Chase;
    if (state_ == State::Idle) enter(game, State::Chase);
}

void Bandit::listen(Game& game) {
    told_ = {};
    told_.knows = fighting();
    told_.on = true;
    state_ = State::Idle, inState_ = 0;
    path_.points.clear(), repath_ = 0;
    game.world().setInCombat(entity_, false);
}

void Bandit::Acting::io(StateIo& io) {
    io.io(clip), io.io(then), io.io(begun), io.io(seconds), io.io(way), io.io(from), io.io(yaw);
    if (!io.reading()) return;
    for (const float f : {seconds, from.x, from.y, from.z, yaw})
        if (!std::isfinite(f) || std::fabs(f) > 1e6f) return io.fail();
}

Bandit::Acting Bandit::acting() const {
    Acting a;
    if (dead() || !told_.on) return a;
    if (told_.way && state_ == State::Traverse && !way_.clips.empty()) {
        a.clip = way_.clips[0], a.begun = told_.begun, a.way = true, a.from = told_.from, a.yaw = told_.fromYaw;
    } else if (state_ == State::Idle && !told_.clip.empty() && !told_.loop && !told_.played && alias_ == told_.clip && player_.clip()) {
        a.clip = told_.clip, a.then = told_.then, a.begun = told_.begun;
        a.seconds = player_.frame() / float(std::max(1, player_.clip()->framesPerSecond()));
    }
    return a;
}

// Before anybody tells him anything: the step that he is at is told anew, and finds him at it.
bool Bandit::actsOn(Game& game, const Acting& a) {
    if (a.clip.empty() || dead() || sits_ || !clip(game, a.clip)) return false;
    if (!told_.on) listen(game);
    told_.begun = a.begun;
    if (a.way) {
        motion_.feet = before_ = a.from, yaw_ = yawBefore_ = a.yaw;
        if (!startWay(game, State::Traverse, {a.clip}, a.from, a.yaw, nullptr)) return false;
        way_.after = State::Idle, told_.way = true, told_.from = a.from, told_.fromYaw = a.yaw;
        return true;
    }
    told_.clip = a.clip, told_.then = a.then;
    play(game, a.clip, false, 0);
    player_.update(std::max(0.0f, a.seconds));  // without what it did until then
    return true;
}

bool Bandit::obey(Game& game, const SceneStep& s, float t) {
    if (dead() || sits_) return true;
    if (state_ == State::Enter || game.phase() == Game::Phase::Cinematic) return false;  // on the point of coming in
    if (!told_.on) listen(game);
    const auto at = [&](const std::string& name) -> const Entity* { return isPlayer(name) ? game.world().get(game.world().player()) : name.empty() ? nullptr : game.world().find(name); };
    told_.rests = (s.kind == Kind::Loop && s.seconds < 0);
    // The way in that he has just come by is a step of his list as well.
    if (s.kind == Kind::Play && !cameBy_.empty() && sameName(s.text, cameBy_)) return cameBy_.clear(), true;
    switch (s.kind) {
    case Kind::Abort:
        told_.fights = s.flag ? Told::Fights::Yes : Told::Fights::No;
        if (s.flag && told_.knows) release(game);
        return true;
    case Kind::Gait:
        told_.gait = s.number;
        return true;
    case Kind::Ready:
        told_.ready = s.number != 0;
        return true;
    case Kind::Know:
        if (s.entity.empty() || isPlayer(s.entity)) {
            told_.knows = true;
        } else if (const Entity* e = at(s.entity); e && (goesFor(e->id), game.hostile(entity_, e->id))) {  // the level may make them enemies later
            foe_.id = e->id, foe_.machine = nullptr, foe_.isPlayer = false, foe_.alive = true, foe_.feet = e->origin;
            told_.knows = true;
        }
        // When that one is dead the player is next. Back at its post it would keep a level that waits for its end.
        if (told_.knows && !friendly_ && !turret_) sent_ = true;
        // To look for somebody is all it is to do from now on. So it is once a fight may end this.
        if ((s.flag || told_.fights == Told::Fights::Yes) && told_.knows) release(game);
        return true;
    case Kind::Harm:
        if (Entity* self = game.world().get(entity_); self && self->actor) self->actor->unhurt = !s.flag;
        return true;
    case Kind::Arms:
        unarmed_ = !s.flag;
        return true;
    case Kind::Fire:
        told_.trigger = s.flag;
        if (s.flag) pause_ = 0;
        return true;
    case Kind::Focus:
        told_.focus = s.entity;
        return true;
    case Kind::Say:
    case Kind::SayNear: {
        const Entity* to = s.kind == Kind::SayNear && s.distance > 0 ? at(s.entity) : nullptr;
        if (to && length(to->origin - motion_.feet) > s.distance) return false;
        if (t <= 0 || !telling_) {
            telling_ = true;
            // Nothing that he shouts in a fight cuts it short.
            const float length = game.tell(s.text, eye(), uint64_t(entity_), false, s.speaker);
            speaking_ = game.seconds() + double(length > 0 ? length : 2), speakingPriority_ = 1000;
        }
        if (s.flag && speaking_ > game.seconds()) return false;
        telling_ = false;
        return true;
    }
    case Kind::Loop:
    case Kind::Play:
    case Kind::Pose: {
        // An earlier step began it.
        const bool begun = s.kind == Kind::Play && told_.begun == s.text && !s.text.empty();
        if (t <= 0 && !begun) {
            // The animation web knows which clip a node is; most have an alias of the same name besides.
            const auto find = [&](std::string node) {
                std::replace(node.begin(), node.end(), ':', '/');  // some are written so: "hands_actionScript:paint"
                std::string alias = aliasOf(node);
                if (!alias.empty() && !clip(game, alias) && moves_) alias = moves_->clipOf(node);
                return alias;
            };
            const std::string alias = find(s.text), via = find(s.via);
            const bool by = !via.empty() && clip(game, via), known = !alias.empty() && clip(game, alias);
            told_.going = false;
            if (!by && !known) {
                if (!s.text.empty() && game.assets().anims) game.log("scene: no animation " + s.text);
                return s.kind != Kind::Loop || s.seconds == 0;
            }
            told_.clip = by ? via : alias, told_.then = by ? alias : "", told_.loop = !by && s.kind != Kind::Play, told_.played = false;
            told_.begun = s.kind != Kind::Loop && !by && !s.flag ? s.text : "", told_.way = false;
            // Over a rail, up to a roof, down into a hole: nothing is in the way of that.
            // So does a pose that leads up or down, a ride on a rope; others that move are walks to go on with.
            const std::shared_ptr<const AnimClip> c = s.kind != Kind::Loop && !by ? clip(game, alias) : nullptr;
            const Vec3 far = c ? c->endRoot().translation : Vec3{};
            if (!turret_ && (s.kind == Kind::Play ? length(far) > kCarries : std::fabs(far.z) > kStep) && startWay(game, State::Traverse, {alias}, motion_.feet + told_.off, yaw_ + told_.turn, nullptr)) {
                way_.after = State::Idle;
                told_.from = way_.place, told_.fromYaw = way_.yaw;
                told_.settle = told_.turn = 0, told_.off = {};
                told_.way = true, told_.clip.clear();
                if (const Entity* self = game.world().get(entity_)) game.log("acts " + self->name + " " + s.text.substr(s.text.rfind('/') + 1));
            }
        }
        if (told_.way && s.kind != Kind::Loop) {
            if (state_ == State::Traverse && s.flag) return t > kLongest;
            if (state_ != State::Traverse) told_.way = false, told_.played = true, homeYaw_ = yaw_;
            if (s.flag) told_.begun.clear();
            return true;
        }
        if (begun && s.flag && (told_.played || t > kLongest)) return told_.begun.clear(), true;
        if (s.kind == Kind::Loop) return s.seconds >= 0 && t >= s.seconds;
        if (s.kind == Kind::Pose) return told_.then.empty() || t > kLongest;
        return !s.flag || told_.played || t > kLongest;
    }
    case Kind::TurnTo: {
        const Entity* e = s.spot ? nullptr : at(s.entity);
        if (!e && !s.spot) return true;
        const Vec3 d = (s.spot ? s.at : e->origin) - motion_.feet;
        if (flat(d) < 1) return true;
        homeYaw_ = std::remainder(std::atan2(d.y, d.x) + float(s.number) * kPi / 180, 2 * kPi);
        told_.focus.clear();
        return std::fabs(std::remainder(homeYaw_ - yaw_, 2 * kPi)) < 0.08f || t > 3;
    }
    case Kind::MoveTo: {
        const Entity* e = s.spot ? nullptr : at(s.entity);
        if (!e && !s.spot) return true;
        const Vec3 to = s.spot ? s.at : e->origin;
        const float left = flat(to - motion_.feet), close = std::max(s.distance, kThere);
        if (t <= 0 || !told_.going) {
            told_.going = true, told_.must = s.number & 2, told_.ahead = told_.held = 0, told_.under = 0, told_.expected = left / kWalk;
            told_.clip.clear(), told_.then.clear(), told_.settle = told_.turn = 0;
            path_.points.clear(), repath_ = 0;
            // Nobody walks while something carries him.
            if (const Entity* self = game.world().get(entity_); self && self->bindParent != kNoEntity && left > close) game.world().unbind(entity_);
        }
        told_.goal = to;
        const bool there = left <= close && std::fabs(to.z - motion_.feet.z) < 100;
        if (!there && told_.under < told_.expected * 1.5f + 6) return false;
        if (state_ == State::Traverse) return false;
        told_.going = false, told_.held = 0, wish_ = {};
        if (!there) {
            game.log("scene: no way to " + (e ? e->name : std::string("a point")) + (s.number & 2 ? "; put there" : ""));
            if ((s.number & 2) && (s.spot || !isPlayer(s.entity))) motion_.feet = before_ = standing(game, to), motion_.velocity = {};
        }
        if (s.number & 1 && e) homeYaw_ = std::atan2(e->axis.x.y, e->axis.x.x);
        else homeYaw_ = lengthSq(s.face) > 0 ? std::atan2(s.face.y, s.face.x) : yaw_;
        // The clip that comes next may lead from exactly there to something else.
        if ((s.number & 1 && e) || (s.spot && lengthSq(s.face) > 0)) {
            told_.settle = kSettle, told_.turn = std::remainder(homeYaw_ - yaw_, 2 * kPi);
            motion_.velocity.x = motion_.velocity.y = 0;
            told_.off = there && close <= kThere ? Vec3{to.x - motion_.feet.x, to.y - motion_.feet.y, 0} : Vec3{};
        }
        return true;
    }
    case Kind::Near: {
        const Entity* e = at(s.entity);
        if (!e) return true;
        if (s.distance > 0) return length(e->origin - motion_.feet) <= s.distance;
        const Vec3 p = game.playerFeet();
        return !e->clip || e->clip->touches(e->origin, e->axis, {p + Vec3{-16, -16, 0}, p + Vec3{16, 16, 88}});
    }
    case Kind::Idle:
        told_.clip.clear(), told_.then.clear();
        return true;
    default: return true;
    }
}

void Bandit::serve(Game& game, float dt) {
    if (told_.going) {
        const float speed = std::min(maxSpeed_, told_.gait == 3 ? kSprint : told_.gait == 2 || (told_.gait == 0 && told_.knows) ? run_ : kWalk);
        told_.under += dt;
        const bool near = flat(told_.goal - motion_.feet) < 60;
        // The path data end at some edges, such as that of a lift, or where one steps down to a stand. From there straight on
        // for a while: asked for a path at once, they would only lead back to that end.
        told_.ahead -= dt;
        if (!near && told_.ahead <= 0) follow(game, dt, told_.goal, speed);
        const bool off = near || told_.ahead > 0 || path_.points.empty() || next_ >= path_.points.size();
        if (state_ == State::Idle && lengthSq(wish_) < 1 && flat(told_.goal - motion_.feet) > 4 && off) {
            wish_ = normalize(Vec3{told_.goal.x - motion_.feet.x, told_.goal.y - motion_.feet.y, 0}) * std::min(speed, flat(told_.goal - motion_.feet) / dt * 0.5f);
            if (!near && told_.ahead <= 0) told_.ahead = 1.5f;
        }
        if (told_.must && off && lengthSq(wish_) > 1 && (passes() || actual_ < 5)) told_.held += dt;
        return;
    }
    if (told_.settle > 0) {
        const float part = std::min(1.0f, dt / told_.settle);
        const LevelSolids::Query solid(game.solids(), Mover::Character, entity_);
        motion_.feet = slideCapsule(solid, tuning_.capsule, motion_.feet, told_.off * part, true, tuning_.minGroundZ, nullptr);
        yaw_ = std::remainder(yaw_ + told_.turn * part, 2 * kPi);
        told_.off = told_.off * (1 - part), told_.turn *= 1 - part, told_.settle -= dt;
        return;
    }
    const bool player = isPlayer(told_.focus);
    const Entity* e = player || told_.focus.empty() ? nullptr : game.world().find(told_.focus);
    if (told_.clip.empty() || told_.loop) turnTo(player ? std::atan2(game.playerFeet().y - motion_.feet.y, game.playerFeet().x - motion_.feet.x)
                                                 : e    ? std::atan2(e->origin.y - motion_.feet.y, e->origin.x - motion_.feet.x)
                                                        : homeYaw_,
                                                dt);
    if (!told_.trigger || weapon_.melee || (!player && !e)) return;
    if ((pause_ -= dt) > 0) return;
    pause_ = std::max(0.05f, weapon_.interval) + (pause_ > -dt ? pause_ : 0);
    if (!weapon_.automatic) told_.trigger = false;
    clip_ = std::max(clip_, 2);
    volley(game, eye(), player ? game.playerFeet() + (game.playerEye() - game.playerFeet()) * 0.75f : e->origin, 2);
}

// True: it plays what it was told to, and not what its movement asks for.
bool Bandit::orderedClip(Game& game, bool moves) {
    if (told_.clip.empty()) {
        if (moves || !told_.ready) return false;
        play(game, named(game, "combat/idle"), true);
        return true;
    }
    if (!told_.loop && alias_ == told_.clip && player_.finished()) {
        if (told_.then.empty()) {
            told_.played = true;  // stays as it ends, until there is something else to do
            return true;
        }
        told_.clip = std::exchange(told_.then, ""), told_.loop = true;
    }
    if (told_.played) return true;
    if (alias_ != told_.clip) play(game, told_.clip, told_.loop, told_.loop ? 0.3f : 0.15f);
    return true;
}

// Where one has to aim. Somebody who squats is not where the chest of somebody who stands would be.
void Bandit::feelTrunk() {
    const std::string& does = told_.on ? told_.clip : routine_;
    if (state_ != State::Idle || does.empty() || alias_ != does || !model_) return void(trunk_.reset());
    if (trunk_ && --trunkWait_ > 0) return;
    trunkWait_ = 6;
    pose();
    Vec3 sum;
    float n = 0;
    for (const HitBox& h : model_->hitBoxes)
        if (h.damageGroup.compare(0, 5, "torso") == 0 && size_t(h.joint) < joints_.size()) sum += transformPoint(joints_[size_t(h.joint)], (h.box.min + h.box.max) * 0.5f), n += 1;
    if (n <= 0) return void(trunk_.reset());
    const Vec3 p = sum * (1 / n);
    const float c = std::cos(yaw_), s = std::sin(yaw_);
    trunk_ = motion_.feet + Vec3{p.x * c - p.y * s, p.x * s + p.y * c, p.z};
}

void Bandit::orderedMotion(const RigidTransform& moved, Game& game) {
    if (told_.clip.empty() || told_.loop || told_.played || !player_.clip()) return;
    const float c = std::cos(yaw_ + told_.turn), s = std::sin(yaw_ + told_.turn);
    const Vec3 m = moved.translation;
    Vec3 d{m.x * c - m.y * s, m.x * s + m.y * c, 0};
    const Quat& q = moved.rotation;
    yaw_ = std::remainder(yaw_ + std::atan2(2 * (q.w * q.z + q.x * q.y), 1 - 2 * (q.y * q.y + q.z * q.z)), 2 * kPi);
    homeYaw_ = yaw_ + told_.turn;
    if (std::fabs(player_.clip()->endRoot().translation.z) > kStep) {
        // Down from somewhere or up a ladder: nothing is in the way of that.
        d.z = m.z;
        motion_.feet += d, motion_.velocity = {}, motion_.grounded = false;
        return;
    }
    // The level counts on it getting where the clip leads. Pushed aside by the player it would miss that, or walk into
    // what the clip goes past. So it keeps to its line, and whoever is in the way gives way.
    const LevelSolids::Query solid(game.solids(), Mover::Character, entity_, true, false);
    motion_.feet = slideCapsule(solid, tuning_.capsule, motion_.feet, d, true, tuning_.minGroundZ, nullptr);
}

}  // namespace rage::game
