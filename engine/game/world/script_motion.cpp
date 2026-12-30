#include "engine/game/world/script_motion.h"

#include <algorithm>
#include <cmath>

namespace rage::game {
namespace {

constexpr float kDegrees = 180 / kPi;

Axis localAxis(World& world, const Entity& e) { return world.get(e.bindParent) && e.bindTurns ? e.bindAxis : e.axis; }
Vec3 localOrigin(World& world, const Entity& e) { return world.get(e.bindParent) ? e.bindOrigin : e.origin; }

Vec3 toLocal(World& world, EntityId parent, Vec3 at) {
    const Entity* p = world.get(parent);
    return p ? p->axis.toLocal(at - p->origin) : at;
}
Vec3 toWorld(World& world, EntityId parent, Vec3 at) {
    const Entity* p = world.get(parent);
    return p ? p->origin + p->axis.toWorld(at) : at;
}

bool alike(const Axis& a, const Axis& b) { return lengthSq(a.x - b.x) + lengthSq(a.y - b.y) + lengthSq(a.z - b.z) < 1e-4f; }

}  // namespace

Vec3 anglesOf(const Axis& a) {
    const float across = std::sqrt(a.x.x * a.x.x + a.x.y * a.x.y);
    Vec3 v;
    v.x = std::atan2(-a.x.z, across) * kDegrees;
    if (across > 1e-4f) v.y = std::atan2(a.x.y, a.x.x) * kDegrees, v.z = std::atan2(a.y.z, a.z.z) * kDegrees;
    else v.y = std::atan2(-a.y.x, a.y.y) * kDegrees;
    return v;
}

float easedPart(float t, float total, float accelerate, float decelerate) {
    if (!(total > 0) || t >= total) return 1;
    if (t <= 0) return 0;
    float a = accelerate / total, d = decelerate / total;
    t /= total;
    if (a + d > 1) {
        const float sum = a + d;
        a /= sum, d /= sum;
    }
    const float top = 1 / (1 - a / 2 - d / 2);
    if (t < a) return top * t * t / (2 * a);
    if (t > 1 - d) return 1 - top * (1 - t) * (1 - t) / (2 * d);
    return top * (t - a / 2);
}

MovePhase movePhase(uint64_t ticks, uint64_t total, float accelerate, float decelerate) {
    ticks = std::min(ticks, total);
    // Both get shorter where there is no time for them.
    const float per = float(kTicksPerSecond), share = per * std::min(1.0f, float(total) / std::max(1.0f, (accelerate + decelerate) * per));
    if (float(ticks) < accelerate * share) return MovePhase::SpeedingUp;
    return float(total - ticks) < decelerate * share ? MovePhase::SlowingDown : MovePhase::Steady;
}

// All of them are cubic and begin and end at their first and last point.
std::vector<Vec3> splinePoints(const Entity& spline) {
    std::vector<Vec3> c;
    for (const Field* p : spline.fields.list("controlPoints")) c.push_back({float(p->number("x")), float(p->number("y")), float(p->number("z"))});
    if (c.size() < 4) return c;
    const size_t spans = c.size() - 3;
    const auto knot = [&](int i) { return float(std::max(0, std::min(int(spans), i - 3))); };
    std::vector<Vec3> out;
    for (size_t s = 0; s < spans; ++s)
        for (int k = 0; k < 16; ++k) {
            const float t = float(s) + float(k) / 16;
            Vec3 d[4] = {c[s], c[s + 1], c[s + 2], c[s + 3]};
            for (int r = 1; r <= 3; ++r)
                for (int j = 3; j >= r; --j) {
                    const float a = knot(j + int(s)), b = knot(j + 1 + int(s) + 3 - r);
                    d[j] = lerp(d[j - 1], d[j], b > a ? (t - a) / (b - a) : 0);
                }
            out.push_back(d[3]);
        }
    out.push_back(c.back());
    return out;
}

void ScriptMotion::begin(const Entity& self) {
    const Field& f = self.fields;
    time = std::max(0.f, float(f.number("move_time", 1)));
    accelerate = std::max(0.f, float(f.number("acceltime"))), decelerate = std::max(0.f, float(f.number("deceltime")));
    speed = f.child("move_time") ? 0 : std::max(0.f, float(f.number("move_speed")));
}

void ScriptMotion::moveTo(World& world, Entity& self, Vec3 position) {
    if (!isFinite(position)) return;
    from_ = localOrigin(world, self), to_ = toLocal(world, self.bindParent, position);
    way_ = Way::Line;
    moveStart_ = world.tick();
    moveTicks_ = ticksFor(std::min(3600.f, speed > 0 ? length(to_ - from_) / speed : time));
    moveUp_ = accelerate, moveDown_ = decelerate;
    world.emit(Event::Type::MoveStarted, self.id);
}

bool ScriptMotion::follow(World& world, Entity& self, const Entity& spline) {
    points_ = splinePoints(spline);
    if (points_.size() < 2) return points_.clear(), false;
    lengths_.clear();
    // Sent along the same path again from its end, it begins where it began. Else it would be off by the whole path.
    const bool again = spline_ == spline.id && way_ == Way::None && lengthSq(localOrigin(world, self) - toLocal(world, self.bindParent, points_.back()) - from_) < 1;
    spline_ = spline.id;
    if (!again) from_ = localOrigin(world, self) - toLocal(world, self.bindParent, points_[0]);
    // A loop that starts over goes on where it is, not a little further off each time.
    if (lengthSq(from_) < 1) from_ = {};
    float whole = 0;
    for (size_t i = 1; i < points_.size(); ++i) whole += length(points_[i] - points_[i - 1]);
    way_ = Way::Spline;
    moveStart_ = world.tick();
    moveTicks_ = ticksFor(std::min(3600.f, speed > 0 ? whole / speed : time));
    moveUp_ = accelerate, moveDown_ = decelerate;
    world.emit(Event::Type::MoveStarted, self.id);
    return true;
}

Vec3 ScriptMotion::angles(World& world, const Entity& self) {
    const Axis have = localAxis(world, self);
    if (!alike(have, Axis::fromAngles(now_.x, now_.y, now_.z))) now_ = anglesOf(have);
    return now_;
}

void ScriptMotion::startTurn(World& world, Entity& self, Turn turn, Vec3 change) {
    if (!isFinite(change)) return;
    turnFrom_ = angles(world, self);
    for (int i = 0; i < 3; ++i) turnFrom_[i] = std::fmod(turnFrom_[i], 360.f);
    change_ = change;
    turn_ = turn;
    turnStart_ = world.tick();
    turnTicks_ = ticksFor(std::min(3600.f, time));
    turnUp_ = accelerate, turnDown_ = decelerate;
    if (turn == Turn::Once) world.emit(Event::Type::MoveStarted, self.id);
}

void ScriptMotion::turnBy(World& world, Entity& self, Vec3 change) { startTurn(world, self, Turn::Once, change); }

void ScriptMotion::turnTo(World& world, Entity& self, int axis, float angle, bool up) {
    if (axis < 0 || axis > 2) return;
    const float have = angles(world, self)[axis];
    float way = std::fmod(up ? angle - have : have - angle, 360.f);
    if (way < 0) way += 360;
    if (way > 359.99f || way < 0.01f) way = 0;
    Vec3 change;
    change[axis] = up ? way : -way;
    startTurn(world, self, Turn::Once, change);
}

void ScriptMotion::turnTo(World& world, Entity& self, Vec3 to) {
    if (!isFinite(to)) return;
    const Vec3 have = angles(world, self);
    Vec3 change;
    for (int i = 0; i < 3; ++i) change[i] = std::remainder(to[i] - have[i], 360.f);
    startTurn(world, self, Turn::Once, change);
}

void ScriptMotion::spin(World& world, Entity& self, Vec3 perSecond) {
    if (decelerate > 0) return startTurn(world, self, Turn::Once, perSecond * std::max(0.f, time - (std::min(accelerate, time) + std::min(decelerate, time)) / 2));
    startTurn(world, self, Turn::Endless, perSecond);
}

void ScriptMotion::sway(World& world, Entity& self, float speed, float phase, Vec3 depth) {
    if (!std::isfinite(speed) || !std::isfinite(phase) || !isFinite(depth)) return;
    startTurn(world, self, Turn::Sway, depth);
    turnUp_ = clampf(speed, -60, 60), turnDown_ = std::fmod(phase, 2 * kPi);
}

void ScriptMotion::bob(World& world, Entity& self, float speed, float phase, Vec3 depth) {
    if (!std::isfinite(speed) || !std::isfinite(phase) || !isFinite(depth)) return;
    // Told so again it goes on about the same place.
    if (way_ != Way::Bob) from_ = localOrigin(world, self);
    to_ = depth;
    way_ = Way::Bob;
    moveStart_ = world.tick();
    moveUp_ = clampf(speed, -60, 60), moveDown_ = std::fmod(phase, 2 * kPi);
}

Vec3 ScriptMotion::turned(float t) const {
    switch (turn_) {
    case Turn::Once: return change_ * easedPart(t * kTicksPerSecond, float(turnTicks_), turnUp_ * kTicksPerSecond, turnDown_ * kTicksPerSecond);
    case Turn::Endless: return change_ * (t < turnUp_ ? t * t / (2 * turnUp_) : t - turnUp_ / 2);
    case Turn::Sway: return change_ * std::sin(std::fmod(turnUp_ * t, 2 * kPi) + turnDown_);
    case Turn::None: break;
    }
    return {};
}

MovePhase ScriptMotion::phase(const World& world) const {
    if (way_ == Way::Line || way_ == Way::Spline) return movePhase(world.tick() - moveStart_, moveTicks_, moveUp_, moveDown_);
    if (turn_ == Turn::Once) return movePhase(world.tick() - turnStart_, turnTicks_, turnUp_, turnDown_);
    if (turn_ == Turn::Endless) return float(world.tick() - turnStart_) < turnUp_ * float(kTicksPerSecond) ? MovePhase::SpeedingUp : MovePhase::Steady;
    return MovePhase::Still;
}

void ScriptMotion::setAngles(World& world, Entity& self, Vec3 a) {
    if (!isFinite(a)) return;
    turn_ = Turn::None;
    now_ = a;
    place(world, self, localOrigin(world, self), Axis::fromAngles(a.x, a.y, a.z));
}

void ScriptMotion::rebase(World& world, const Entity& self, EntityId parent) {
    if (way_ == Way::Bob) {
        from_ = toLocal(world, parent, toWorld(world, self.bindParent, from_));
    } else if (way_ == Way::Line) {
        from_ = toLocal(world, parent, toWorld(world, self.bindParent, from_));
        to_ = toLocal(world, parent, toWorld(world, self.bindParent, to_));
    } else if (way_ == Way::Spline) {
        way_ = Way::None;
    }
    if (turn_ == Turn::None) return;
    // Its angles as the new parent sees them; the change stays as it is.
    const Entity* p = world.get(parent);
    const Axis& a = self.axis;
    now_ = anglesOf(p ? Axis{p->axis.toLocal(a.x), p->axis.toLocal(a.y), p->axis.toLocal(a.z)} : a);
    const float t = float(world.tick() - turnStart_) / kTicksPerSecond;
    turnFrom_ = now_ - turned(t);
}

void ScriptMotion::place(World& world, Entity& self, Vec3 origin, const Axis& axis) {
    if (const Entity* p = world.get(self.bindParent)) world.setTransform(self.id, p->origin + p->axis.toWorld(origin), self.bindTurns ? p->axis * axis : axis);
    else world.setTransform(self.id, origin, axis);
}

void ScriptMotion::tick(World& world, Entity& self) {
    if (way_ == Way::None && turn_ == Turn::None) return;
    const bool ended = busy();
    Vec3 origin = localOrigin(world, self);
    Axis axis = localAxis(world, self);
    if (way_ == Way::Bob) {
        const double t = double(world.tick() - moveStart_) / kTicksPerSecond;
        origin = from_ + to_ * float(std::sin(double(moveUp_) * t + double(moveDown_)));
    } else if (way_ != Way::None) {
        const uint64_t t = world.tick() - moveStart_;
        const float part = easedPart(float(t), float(moveTicks_), moveUp_ * kTicksPerSecond, moveDown_ * kTicksPerSecond);
        if (way_ == Way::Line) {
            origin = t >= moveTicks_ ? to_ : lerp(from_, to_, part);
        } else {
            if (points_.empty())
                if (const Entity* s = world.get(spline_)) points_ = splinePoints(*s);
            if (lengths_.size() != points_.size()) {
                lengths_.assign(points_.size(), 0);
                for (size_t i = 1; i < points_.size(); ++i) lengths_[i] = lengths_[i - 1] + length(points_[i] - points_[i - 1]);
            }
            if (points_.size() < 2) {
                way_ = Way::None;
            } else {
                const float at = lengths_.back() * part;
                const size_t i = std::min(points_.size() - 1, std::max<size_t>(1, size_t(std::lower_bound(lengths_.begin(), lengths_.end(), at) - lengths_.begin())));
                const float gap = lengths_[i] - lengths_[i - 1];
                origin = toLocal(world, self.bindParent, lerp(points_[i - 1], points_[i], gap > 0 ? clampf((at - lengths_[i - 1]) / gap, 0, 1) : 1)) + from_;
            }
        }
        if (t >= moveTicks_) way_ = Way::None;
    }
    if (turn_ != Turn::None) {
        const uint64_t ticks = world.tick() - turnStart_;
        const float t = float(double(ticks) / kTicksPerSecond);
        now_ = turnFrom_ + turned(t);
        if (turn_ == Turn::Once) {
            if (ticks >= turnTicks_) now_ = turnFrom_ + change_, turn_ = Turn::None;
        } else if (turn_ == Turn::Endless) {
            // Large numbers would make it jerk.
            if (t > turnUp_ + 60) {
                for (int i = 0; i < 3; ++i) turnFrom_[i] = std::fmod(now_[i], 360.f);
                now_ = turnFrom_, turnStart_ = world.tick(), turnUp_ = 0;
            }
        }
        axis = Axis::fromAngles(now_.x, now_.y, now_.z);
    }
    place(world, self, origin, axis);
    if (ended && !busy()) world.emit(Event::Type::MoveDone, self.id);
}

void ScriptMotion::state(StateIo& io) {
    io.io(time), io.io(accelerate), io.io(decelerate), io.io(speed);
    io.enumeration(way_, Way::Bob), io.enumeration(turn_, Turn::Sway);
    io.io(from_), io.io(to_), io.io(spline_), io.io(moveStart_), io.io(moveTicks_), io.io(turnStart_), io.io(turnTicks_);
    io.io(moveUp_), io.io(moveDown_), io.io(turnUp_), io.io(turnDown_), io.io(turnFrom_), io.io(change_), io.io(now_);
    if (io.reading()) points_.clear(), lengths_.clear();
}

}  // namespace rage::game
