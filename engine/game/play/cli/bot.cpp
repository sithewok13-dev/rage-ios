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
        // Glass and railings: one sees through them and hits nothing.
        const auto open = [&](Vec3 to) {
            TraceHit hit;
            return game_.solids().sees(game_.playerEye(), to) && !game_.solids().trace(game_.playerEye(), to, kShotContents, hit);
        };
        if (d >= distance || (seen && (d > 2200 || (!open(b->chest()) && !open(b->eye()))))) continue;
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

GameInput Bot::foe(const HudState& hud) {
    if (!hud.foeOpen || hud.clip == 0) {
        if (!foeHome_) foeHome_ = game_.playerFeet();
        const bool left = int(game_.seconds() / 2.5) % 2 == 0;
        const Vec3 away = hud.foeAt - *foeHome_, side = normalize(Vec3{-away.y, away.x, 0}, {0, 1, 0});
        GameInput in = toward(*foeHome_ + side * (left ? 260.0f : -260.0f), false);
        in.reload |= hud.clip == 0 && int(game_.seconds() * 4) % 2 == 0;
        return in;
    }
    GameInput in;
    const Vec3 d = hud.foeAt - game_.playerEye();
    turn(in, std::atan2(d.y, d.x), std::atan2(d.z, flat(d)), 5);
    trigger_ -= kStep;
    if (std::fabs(in.yaw) < 0.02f && std::fabs(in.pitch) < 0.02f && trigger_ <= 0) in.fire = true, trigger_ = 0.25f;
    in.heal = hud.health < 45 && int(game_.seconds() * 4) % 2 == 0;
    return in;
}

bool Bot::sightOf(Vec3& thing, Vec3& from) {
    const Vec3 feet = game_.playerFeet();
    const float eye = game_.playerEye().z - feet.z;
    float best = 1e9f;
    Vec3 seen;
    NavOptions o;
    o.maxDrop = 250, o.snapDistance = 40;
    o.obstacles = game_.solids().obstacles(Mover::Player).data(), o.obstacleCount = game_.solids().obstacles(Mover::Player).size();
    for (float distance = 150; distance < 900; distance += 50)
        for (int i = 0; i < 32; ++i)
            for (float up : {0.0f, 60.0f, -60.0f}) {
                const float a = float(i) * kPi / 16;
                NavPath way;
                if (!game_.assets().nav.findPath(feet, thing + Vec3{std::cos(a) * distance, std::sin(a) * distance, up}, o, scratch_, way) || way.points.empty()) continue;
                const Vec3 p = way.points.back().position;
                float length = 0;
                for (size_t k = 1; k < way.points.size(); ++k) length += rage::length(way.points[k].position - way.points[k - 1].position);
                if (length >= best || rage::length(p - thing) < 120) continue;
                // From somewhat beside it as well, or it is luck to stand right.
                for (float high : {12.0f, 26.0f, 40.0f}) {
                    const Vec3 to = thing + Vec3{0, 0, high}, d = normalize(to - p - Vec3{0, 0, eye}, {1, 0, 0}), aside = Vec3{-d.y, d.x, 0} * 6.0f;
                    bool open = true;
                    for (float side : {0.0f, 1.0f, -1.0f}) open = open && game_.solids().sees(p + Vec3{0, 0, eye} + aside * side, to - d * 14.0f);
                    if (open) best = length, from = p, seen = to;
                }
            }
    if (best < 1e9f) thing = seen;
    return best < 1e9f;
}

GameInput Bot::shootAt(Vec3 thing, Vec3 from) {
    if (!arrived(from, 12)) return toward(from);
    GameInput in;
    const Vec3 d = thing - game_.playerEye();
    turn(in, std::atan2(d.y, d.x), std::atan2(d.z, flat(d)), 5);
    trigger_ -= kStep;
    in.aim = true;
    if (std::fabs(in.yaw) < 0.005f && std::fabs(in.pitch) < 0.005f && trigger_ <= 0) in.fire = true, trigger_ = 0.4f;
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

    // Without rounds it is better to keep going.
    Bandit* enemy = fight && hud.clip + hud.reserve > 0 ? nearest(true) : nullptr;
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
