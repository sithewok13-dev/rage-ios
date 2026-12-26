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
        if (!e || !e->present() || b->dead() || !b->quarry() || e->bindParent != kNoEntity) continue;
        const float d = length(b->feet() - game_.playerFeet());
        if (d >= distance || (seen && (d > (closer_ > 0 ? 900 : 2200) || (!game_.solids().sees(game_.playerEye(), b->chest()) && !game_.solids().sees(game_.playerEye(), b->eye()))))) continue;
        best = b.get(), distance = d;
    }
    return best;
}

void Bot::turn(GameInput& in, float yaw, float pitch, float rate) {
    in.yaw = clampf(std::remainder(yaw - game_.yaw(), 2 * kPi), -rate * kStep, rate * kStep);
    in.pitch = clampf(pitch - game_.pitch(), -rate * kStep, rate * kStep);
}

GameInput Bot::reach(Vec3 thing) {
    const Vec3 d = thing - game_.playerEye();
    if (flat(d) > 85) return toward(thing, false);
    GameInput in;
    turn(in, std::atan2(d.y, d.x), std::atan2(d.z, flat(d)), 5);
    if (std::fabs(in.yaw) < 0.03f && std::fabs(in.pitch) < 0.03f) in.use = int(game_.seconds() * 5) % 2 == 0;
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
    watchProgress();
    if (stuck_ > 0.1f && game_.hud().prompt == "Open") in.use = int(game_.seconds() * 6) % 2 == 0;
    if (stuck_ > 0.4f) in.jump = int(game_.seconds() * 3) % 2 == 0;
    if (stuck_ > 1.2f) startAround();
    goAround(in);
    return in;
}

// Past what is in the way, now on one side and now on the other.
// Trembling between two rocks is no progress either.
void Bot::watchProgress() {
    const Vec3 feet = game_.playerFeet();
    if (flat(feet - lastFeet_) > 10 || game_.climbing()) lastFeet_ = feet, stuck_ = 0;
    else stuck_ += kStep;
}

void Bot::startAround() {
    ++tries_;
    side_ = -side_, sideways_ = 0.2f + 0.15f * float(tries_ % 5), around_ = sideways_ + 1.2f, stuck_ = 0.5f;
    yaw_ = game_.yaw();
}

void Bot::goAround(GameInput& in) {
    if (around_ <= 0) return;
    around_ -= kStep;
    in.sprint = false, in.yaw = clampf(std::remainder(yaw_ - game_.yaw(), 2 * kPi), -0.1f, 0.1f);
    // A step back and to the side, then ahead with a jump.
    const bool ahead = around_ < 1.2f;
    in.forward = ahead ? 1.0f : -0.6f, in.right = ahead ? 0 : side_;
    in.jump = ahead && int(game_.seconds() * 6) % 2 == 0;
    in.crouch = tries_ % 4 >= 2;  // there may be something overhead
    if (around_ <= 0) repath_ = 0, stuck_ = 0.5f;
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
        const bool chest = game_.solids().sees(game_.playerEye(), b->chest());
        if (chest || game_.solids().sees(game_.playerEye(), b->eye())) best = b.get(), distance = d, at = chest ? b->chest() : b->eye();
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
    const Vec3 d = at - game_.playerEye();
    turn(in, std::atan2(d.y, d.x), std::atan2(d.z, flat(d)), 3);
    in.aim = !hud.reloading;
    // As steady as a hand is: within the width of a chest.
    const float off = std::max(std::fabs(std::remainder(std::atan2(d.y, d.x) - game_.yaw(), 2 * kPi)), std::fabs(std::atan2(d.z, flat(d)) - game_.pitch()));
    watching_ = off * distance < 14 ? watching_ + kStep : 0;
    if (watching_ > 0.25f && hud.aim > 0.95f && trigger_ <= 0 && hud.clip > 0 && !hud.reloading) in.fire = true, trigger_ = 0.5f;
    return in;
}

GameInput Bot::toward(Vec3 goal, bool fight) {
    GameInput in;
    const Vec3 feet = game_.playerFeet();
    closer_ -= kStep, trigger_ -= kStep, repath_ -= kStep, strafeFor_ -= kStep;
    if (game_.phase() == Game::Phase::Cinematic || game_.riding()) {
        path_.points.clear();
        return in;
    }
    if (!game_.playerAlive()) return in;
    const HudState hud = game_.hud();
    in.heal = hud.health < 45 && int(game_.seconds() * 4) % 2 == 0;

    // Without rounds it is better to keep going.
    Bandit* enemy = fight && hud.clip + hud.reserve > 0 ? nearest(true) : nullptr;
    if (enemy) {
        watching_ += kStep;
        // Shots that do nothing for a while: he is too far away.
        vain_ = hud.hitMark > 0 ? 0 : vain_ + kStep;
        if (vain_ > 6) vain_ = 0, closer_ = 8;
        const Vec3 at = game_.solids().sees(game_.playerEye(), enemy->chest()) ? enemy->chest() : enemy->feet() + (enemy->eye() - enemy->feet()) * 0.88f;
        const Vec3 d = at - game_.playerEye();
        turn(in, std::atan2(d.y, d.x), std::atan2(d.z, flat(d)), 5);
        const float off = std::fabs(std::remainder(std::atan2(d.y, d.x) - game_.yaw(), 2 * kPi));
        in.aim = length(d) > 300;
        if (watching_ > 0.3f && off < 0.04f && trigger_ <= 0 && hud.clip > 0 && !hud.reloading) in.fire = true, trigger_ = 0.32f;
        if (strafeFor_ <= 0) strafe_ = -strafe_, strafeFor_ = 0.9f;
        in.right = strafe_ * 0.8f;
        if (length(d) < 220) in.forward = -1;
        // Not over an edge.
        const Vec3 side{std::sin(game_.yaw()), -std::cos(game_.yaw()), 0}, ahead{std::cos(game_.yaw()), std::sin(game_.yaw()), 0};
        const auto room = [&](Vec3 way) { return length(game_.assets().nav.walkStraight(feet, feet + way * 45).end - feet) > 30; };
        if (game_.assets().nav.nearest(feet, 20)) {
            if (!room(side * (in.right > 0 ? 1.0f : -1.0f))) in.right = 0;
            if (in.forward < 0 && !room(ahead * -1)) in.forward = 0;
        }
        in.reload = hud.clip <= 0 && hud.reserve > 0 && !hud.reloading;
        path_.points.clear();
        return in;
    }
    watching_ = 0;
    in.reload = hud.clip <= 6 && hud.reserve > 0 && !hud.reloading;

    if (repath_ <= 0 || lengthSq(goal - pathGoal_) > 100 * 100) {
        NavOptions o;
        o.maxDrop = 250, o.moves |= navMoveBit(NavMove::Door);
        // Settlers do not step aside, except that one may be the goal.
        std::vector<Aabb> obstacles = game_.solids().obstacles(Mover::Player);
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
        if (noWay_ && things) o.obstacleCount = 0, noWay_ = !nav.findPath(feet, goal, o, scratch_, path_);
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
    watchProgress();
    if (stuck_ > 0.1f && game_.hud().prompt == "Open") in.use = int(game_.seconds() * 6) % 2 == 0;
    if (stuck_ > 0.7f) in.jump = int(game_.seconds() * 3) % 2 == 0;
    if (stuck_ > 1.4f) startAround();
    goAround(in);
    return in;
}

}  // namespace rage::game
