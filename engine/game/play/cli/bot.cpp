#include "engine/game/play/cli/bot.h"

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
    Bandit* best = nullptr;
    float distance = 1e9f;
    for (const std::unique_ptr<Bandit>& b : game_.bandits()) {
        const Entity* e = game_.world().get(b->entity());
        // Those flying past on a balloon are not worth the rounds.
        if (!e || !e->present() || b->dead() || e->bindParent != kNoEntity) continue;
        const float d = length(b->feet() - game_.playerFeet());
        if (d >= distance || (seen && (d > 2200 || (!game_.solids().sees(game_.playerEye(), b->chest()) && !game_.solids().sees(game_.playerEye(), b->eye()))))) continue;
        best = b.get(), distance = d;
    }
    return best;
}

void Bot::turn(GameInput& in, float yaw, float pitch, float rate) {
    in.yaw = clampf(std::remainder(yaw - game_.yaw(), 2 * kPi), -rate * kStep, rate * kStep);
    in.pitch = clampf(pitch - game_.pitch(), -rate * kStep, rate * kStep);
}

GameInput Bot::toward(Vec3 goal, bool fight) {
    GameInput in;
    const Vec3 feet = game_.playerFeet();
    trigger_ -= kStep, repath_ -= kStep, strafeFor_ -= kStep;
    if (game_.phase() == Game::Phase::Cinematic || game_.riding()) {
        path_.points.clear();
        return in;
    }
    if (!game_.playerAlive()) return in;
    const HudState hud = game_.hud();
    in.heal = hud.health < 45 && int(game_.seconds() * 4) % 2 == 0;

    Bandit* enemy = fight ? nearest(true) : nullptr;
    if (enemy) {
        watching_ += kStep;
        const Vec3 at = game_.solids().sees(game_.playerEye(), enemy->chest()) ? enemy->chest() : enemy->feet() + (enemy->eye() - enemy->feet()) * 0.88f;
        const Vec3 d = at - game_.playerEye();
        turn(in, std::atan2(d.y, d.x), std::atan2(d.z, flat(d)), 5);
        const float off = std::fabs(std::remainder(std::atan2(d.y, d.x) - game_.yaw(), 2 * kPi));
        in.aim = length(d) > 300;
        if (watching_ > 0.3f && off < 0.04f && trigger_ <= 0) in.fire = true, trigger_ = 0.32f;
        if (strafeFor_ <= 0) strafe_ = -strafe_, strafeFor_ = 0.9f;
        in.right = strafe_ * 0.8f;
        if (length(d) < 220) in.forward = -1;
        path_.points.clear();
        return in;
    }
    watching_ = 0;
    in.reload = hud.clip <= 6 && hud.reserve > 0 && !hud.reloading;

    if (repath_ <= 0 || lengthSq(goal - pathGoal_) > 100 * 100) {
        NavOptions o;
        o.maxDrop = 250;
        o.obstacles = game_.solids().obstacles().data(), o.obstacleCount = game_.solids().obstacles().size();
        o.snapDistance = 160;
        noWay_ = !game_.assets().nav.empty() && !game_.assets().nav.findPath(feet, goal, o, scratch_, path_);
        pathGoal_ = goal, next_ = 1, repath_ = 1;
    }
    Vec3 to = goal;
    while (next_ < path_.points.size() && flat(path_.points[next_].position - feet) < 22) ++next_;
    if (next_ < path_.points.size()) {
        to = path_.points[next_].position;
        in.jump = path_.points[next_].move == NavMove::BarrierUp && flat(to - feet) < 70;
    }
    const Vec3 d = to - feet;
    if (flat(d) < 6) return in;
    const float yaw = std::atan2(d.y, d.x), off = std::remainder(yaw - game_.yaw(), 2 * kPi);
    turn(in, yaw, 0, 6);
    in.forward = std::cos(off), in.right = -std::sin(off);
    in.sprint = flat(goal - feet) > 400;
    // Doors, and whatever else stops it.
    if (flat(feet - lastFeet_) < 0.6f) stuck_ += kStep;
    else stuck_ = std::max(0.0f, stuck_ - 2 * kStep);
    lastFeet_ = feet;
    if (game_.useTarget() != kNoEntity && stuck_ > 0.1f) in.use = int(game_.seconds() * 6) % 2 == 0;
    if (stuck_ > 0.7f) in.jump = int(game_.seconds() * 3) % 2 == 0;
    if (stuck_ > 1.4f) in.right = int(game_.seconds()) % 2 ? 1.0f : -1.0f, repath_ = 0;
    return in;
}

}  // namespace rage::game
