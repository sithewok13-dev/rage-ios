// How a fighter stands, walks and turns: which clip, how fast, and what becomes of the feet. See footwork.h.
#include <algorithm>
#include <cmath>

#include "engine/game/play/bandit.h"
#include "engine/game/play/game.h"

namespace rage::game {

namespace {

constexpr float kRuns = 130;  // units per second

float flat(Vec3 v) { return length(Vec3{v.x, v.y, 0}); }

}  // namespace

void Bandit::walkClip(Game& game, const std::string& alias, float fade) {
    if (alias_ == alias) return;
    const AnimClip* const was = walking_ == player_.clip() ? walking_ : nullptr;
    const float frame = player_.frame();
    std::shared_ptr<const AnimClip> c = clip(game, alias);
    if (!c) return play(game, alias, true, fade);
    const float from = was && model_ ? inStep(model_->model.def, *was, frame, *c) : 0;
    alias_ = alias, walking_ = c.get();
    player_.play(std::move(c), true, fade);
    player_.seek(from);
}

// Where one piece ends the next one begins. By itself most of them would jump from its end to its beginning.
void Bandit::runOn(Game& game) {
    if (running_.size() < 2 || walking_ == nullptr || walking_ != player_.clip() || player_.frame() >= player_.previousFrame() || alias_ != named(game, running_[piece_])) return;
    piece_ = (piece_ + 1) % running_.size();
    std::shared_ptr<const AnimClip> c = clip(game, named(game, running_[piece_]));
    if (!c) return;
    const float on = player_.frame();
    alias_ = named(game, running_[piece_]), walking_ = c.get();
    player_.play(std::move(c), true, 0), player_.seek(on);
}

// The legs go on under a clip that has none of its own to go with, as while he loads his gun.
void Bandit::walkUnder(Game& game, float dt) {
    const bool on = reload_ > 0 && feet_.goes();
    under_ = clampf(under_ + (on ? dt : -dt) / 0.2f, 0, 1);
    if (!on) return;
    const std::string& alias = named(game, std::string("combat/walk") + Footwork::nameOf(feet_.way()));
    std::shared_ptr<const AnimClip> c = clip(game, alias);
    if (!c) return void(under_ = 0);
    if (c.get() != stride_.clip()) {
        const float from = stride_.clip() && model_ ? inStep(model_->model.def, *stride_.clip(), stride_.frame(), *c) : 0;
        stride_.play(c, true, 0.2f), stride_.seek(from);
    }
    const float natural = flat(c->endRoot().translation) / std::max(0.1f, c->seconds());
    stride_.speed = natural > 10 ? clampf(feet_.speed() / natural, 0.35f, 2) : 1;
    stride_.update(dt);
}

void Bandit::gait(Game& game, bool busy, float dt) {
    const float turned = std::remainder(yaw_ - yawBefore_, 2 * kPi);
    if (busy) return feet_.rest(dt), under_ = 0, turning_ = nullptr, void();
    const Entity* const self = game.world().get(entity_);
    feet_.step(self && self->bindParent != kNoEntity ? Vec3{} : motion_.feet - before_, yaw_, turned, dt);
    walkUnder(game, dt);
    if (reload_ > 0) return void(turning_ = nullptr);
    const bool goes = feet_.goes();
    if (told_.on && orderedClip(game, goes)) {
        turning_ = nullptr;
        if (!goes) feet_.rest(dt);
        return;
    }
    if (goes) {
        turning_ = nullptr;
        const float speed = feet_.speed();
        std::string way = Footwork::nameOf(feet_.way());
        const bool relaxed = state_ == State::Idle && speed < kRuns && !told_.ready, fast = feet_.fast(kRuns) && !relaxed;
        feet_.runs(fast);
        const auto pick = [&]() -> std::string {
            if (state_ == State::Own && !order_.gait.empty()) return order_.gait + (!fast || order_.low ? "/walk" : "/run") + way;
            if (limps_ && !relaxed && speed >= 100 && way == "forward") return limping_;
            if (mutant_ && fast && !walks_ && way == "forward") return named(game, running_[piece_]);
            return named(game, std::string(relaxed ? "relaxed/walk" : !fast || walks_ ? "combat/walk" : "combat/run") + way);
        };
        walkClip(game, pick(), 0.2f);
        // Keep the feet in step with the ground.
        if (const AnimClip* c = player_.clip(); c && c->seconds() > 0) {
            const float natural = flat(c->endRoot().translation) / c->seconds();
            player_.speed = natural > 10 ? clampf(speed / natural, 0.35f, 2) : 1;
        }
        return;
    }
    const bool spins = state_ == State::Own && order_.what == KindOrder::Do::Stand && order_.spin != 0 && !order_.spinClip.empty();
    if (spins || (state_ == State::Idle && !routine_.empty())) feet_.rest(dt), turning_ = nullptr;
    if (state_ == State::Idle && !routine_.empty()) return play(game, routine_, true, 0.3f);
    if (spins) return play(game, order_.spinClip, true);
    if (turning_ && turning_ == player_.clip() && !player_.finished()) return;  // brought on in animate(), once it has gone on
    const bool stowed = state_ == State::Idle && stowed_ && clip(game, "hands/relaxed/idle"), own = state_ == State::Own && !order_.gait.empty();
    const std::string how = stowed ? "hands/relaxed" : own ? order_.gait : state_ == State::Idle ? "relaxed" : "combat";
    if (const int due = feet_.due(); due != 0) {
        const std::string turn = std::string("/turn90") + (due > 0 ? "left" : "right");
        if (std::shared_ptr<const AnimClip> c = clip(game, stowed || own ? how + turn : named(game, how + turn)); c && c->lastFrame() > 2) {
            turning_ = c.get(), alias_ = how + turn;
            player_.play(std::move(c), false, 0.12f);
            return;
        }
        feet_.rest(dt);
    }
    turning_ = nullptr;
    play(game, stowed || own ? how + "/idle" : named(game, how + "/idle"), true, state_ == State::Idle ? 0.3f : 0.2f);
}

// A turn is over before he is ahead of his feet again.
void Bandit::bringFeet() {
    if (!turning_ || turning_ != player_.clip()) return;
    feet_.bring(*turning_, player_.previousFrame(), player_.frame());
    player_.speed = clampf(std::fabs(turning_->seconds()) / 0.7f * (0.7f + std::fabs(feet_.twist())), 1, 3);
}

void Bandit::legPose(Pose& pose) {
    const Skeleton& skeleton = model_->model.skeleton;
    player_.pose(skeleton, pose);
    if (under_ > 0 && stride_.clip()) {
        Pose legs;
        stride_.pose(skeleton, legs);
        blendPose(pose, legs, under_, skeleton.groups[Skeleton::Lower]);
    }
    if (state_ != State::Dead && std::fabs(feet_.twist()) > 0.01f) twistLegs(skeleton, pose, feet_.twist());
}

void Bandit::holdFeet(Game& game, const Entity* self, float dt) {
    if (!model_) return;
    const Skeleton& skeleton = model_->model.skeleton;
    const auto pose = [this](Pose& p) { legPose(p); };
    if (!player_.clip() || !stands() || turret_ || dead() || doll_.active()) return stance_.letGo(model_->steps.legs(skeleton), skeleton, {motion_.feet, yaw_}, dt, pose);
    const ClipPlayer& legs = under_ > 0.5f && stride_.clip() ? stride_ : player_;
    const bool stands = !feet_.goes() && legs.looping();
    const Vec3 carried = self && self->bindParent != kNoEntity ? motion_.feet - before_ : Vec3{};
    stance_.step(model_->steps.legs(skeleton), skeleton, model_->steps.at(*legs.clip(), skeleton, legs.frame()), stands, {motion_.feet + Vec3{0, 0, motion_.stepOffset}, yaw_}, carried, dt, pose,
                 [&game](Vec3 at, float& height) { return game.groundUnder(at, height); });
}

}  // namespace rage::game
