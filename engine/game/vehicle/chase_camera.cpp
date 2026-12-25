#include "engine/game/vehicle/chase_camera.h"

namespace rage::game {
namespace {

constexpr float kRoof = 260;  // above the vehicle

float turnBetween(float from, float to) { return std::remainder(to - from, 2 * kPi); }
float ease(float seconds, float time) { return 1 - std::exp(-seconds / time); }

}  // namespace

void ChaseCamera::reset(const Vehicle& v) {
    turned_ = pitched_ = 0, idle_ = 1e9f;
    yaw_ = v.yaw();
    height_ = v.position().z;
    now_ = before_ = make(v, true);
}

void ChaseCamera::step(const Vehicle& v, Vec2 look) {
    constexpr float dt = Vehicle::kStep;
    before_ = now_;
    if (look.x != 0 || look.y != 0) {
        turned_ = std::remainder(turned_ + look.x, 2 * kPi);
        pitched_ = clampf(pitched_ + look.y, -0.5f, 0.7f);
        idle_ = 0;
    } else {
        idle_ += dt;
    }
    // Back behind the vehicle some time after the last look around, if it goes anywhere.
    if (idle_ > 1.2f && std::fabs(v.speed()) > 120) {
        const float back = 1 - ease(dt, 0.45f);
        turned_ *= back, pitched_ *= back;
    }
    // Slides make the nose point elsewhere than where it goes. Look between the two, and not backwards in reverse.
    float goal = v.yaw();
    const Vec3 way = v.velocity();
    if (v.speed() > 250) goal += clampf(turnBetween(goal, std::atan2(way.y, way.x)), -0.6f, 0.6f) * 0.5f;
    yaw_ = std::remainder(yaw_ + turnBetween(yaw_, goal) * ease(dt, 0.28f - 0.12f * clampf(v.speedFraction(), 0, 1)), 2 * kPi);
    // Small bumps do not shake the picture.
    const float z = v.position().z;
    height_ += (z - height_) * ease(dt, 0.09f);
    height_ = clampf(height_, z - 40, z + 40);
    now_ = make(v, false);
}

CameraView ChaseCamera::make(const Vehicle& v, bool jump) {
    const VehicleSpec::Camera& c = v.spec().camera;
    const VehicleGround& ground = v.ground();
    const float fast = clampf(v.speedFraction(), 0, 1.4f);
    CameraView out;
    out.yaw = std::remainder(yaw_ + turned_, 2 * kPi);
    out.pitch = clampf(-radians(c.pitch) + pitched_, -1.2f, 0.6f);
    out.fovY = radians(62) + radians(9) * clampf(fast, 0, 1) + (v.boosting() ? radians(5) : 0);
    if (!jump) out.fovY = now_.fovY + (out.fovY - now_.fovY) * ease(Vehicle::kStep, 0.25f);

    const Vec3 base = v.position(), ahead = forwardFromAngles(out.yaw, out.pitch);
    const Vec3 right = rightFromYaw(out.yaw), up = cross(right, ahead);
    // Everything starts from the middle of the body, which is always on the right side of the ground.
    TraceHit hit;
    const Vec3 inside = v.middle();
    Vec3 pivot = Vec3{base.x, base.y, height_} + Vec3{0, 0, c.height * 0.72f};
    if (ground.trace(inside, pivot, hit, contents)) pivot = lerp(inside, pivot, std::max(0.0f, hit.fraction - 0.15f));

    float wish = c.minRange + (c.maxRange - c.minRange) * clampf(fast, 0, 1.2f);
    // Under a roof there are beams and lifts that nothing collides with: stay close and low.
    const float roof = ground.trace(pivot, pivot + Vec3{0, 0, kRoof}, hit, contents) ? 1.0f : 0.0f;
    roofed_ = jump ? roof : roofed_ + (roof - roofed_) * ease(Vehicle::kStep, 0.4f);
    wish += (std::min(wish, c.minRange * 0.55f) - wish) * roofed_;
    const float rise = 0.12f * (1 - roofed_);
    // A little higher than straight behind, more so when the ground rises there.
    float best = -1, bestLift = 0;
    for (const float lift : {0.0f, 0.18f, 0.4f}) {
        const Vec3 back = normalize(-ahead + Vec3{0, 0, rise + lift});
        float clear = 1;
        for (const Vec2 k : {Vec2{0, 0}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}}) {
            const Vec3 corner = right * (k.x * nearClearance) + up * (k.y * nearClearance);
            if (ground.trace(pivot, pivot + corner, hit, contents)) {
                clear = std::min(clear, 0.05f);
                continue;
            }
            const Vec3 to = pivot + corner + back * (wish + nearClearance);
            if (ground.trace(pivot + corner, to, hit, contents)) clear = std::min(clear, std::max(0.0f, hit.fraction - nearClearance / wish));
        }
        if (clear > best + 0.12f) best = clear, bestLift = lift;
        if (best > 0.95f) break;
    }
    const Vec3 back = normalize(-ahead + Vec3{0, 0, rise + bestLift});
    const float room = wish * std::max(best, 0.05f);
    // In at once, out slowly.
    range_ = jump || room < range_ ? room : range_ + (room - range_) * ease(Vehicle::kStep, 0.35f);
    out.eye = pivot + back * range_;
    // Moving to a higher place eases in, as far as that is clear.
    if (!jump) {
        const Vec3 moved = v.position() - v.pose(0).translation;
        const Vec3 last = now_.eye + moved, soft = lerp(last, out.eye, ease(Vehicle::kStep, 0.07f));
        if (length(out.eye - last) < 120 && !ground.trace(inside, pivot, hit, contents) && !ground.trace(pivot, soft, hit, contents)) out.eye = soft;
    }
    // The last word: push out of anything within the near plane's reach.
    std::vector<SphereContact> found;
    for (int i = 0; i < 4; ++i) {
        found.clear();
        ground.contacts(out.eye, nearClearance, found, contents);
        const SphereContact* worst = nullptr;
        for (const SphereContact& f : found)
            if (f.depth > 0.5f && (!worst || f.depth > worst->depth)) worst = &f;
        if (!worst) break;
        const Vec3 to = out.eye + worst->normal * worst->depth;
        if (ground.trace(pivot, to, hit, contents)) {
            out.eye = lerp(pivot, out.eye, 0.8f);
            continue;
        }
        out.eye = to;
    }
    if (ground.trace(pivot, out.eye, hit, contents)) out.eye = lerp(pivot, out.eye, std::max(0.0f, hit.fraction - 0.1f));
    // Between things that push it to and fro: closer until there is room.
    for (int i = 0; i < 5; ++i) {
        found.clear();
        ground.contacts(out.eye, nearClearance, found, contents);
        float deepest = 0;
        for (const SphereContact& f : found) deepest = std::max(deepest, f.depth);
        if (deepest < nearClearance * 0.6f) break;
        out.eye = lerp(pivot, out.eye, 0.7f);
    }
    if (bestLift > 0) {
        // Look a little down from up there, so that the vehicle stays in the picture.
        const Vec3 at = pivot - out.eye;
        const float down = std::atan2(at.z, std::max(1.0f, length(Vec3{at.x, at.y, 0})));
        out.pitch = std::min(out.pitch, out.pitch * 0.5f + down * 0.5f);
        if (!jump) out.pitch = now_.pitch + (out.pitch - now_.pitch) * ease(Vehicle::kStep, 0.15f);
    } else if (!jump) {
        out.pitch = now_.pitch + (out.pitch - now_.pitch) * ease(Vehicle::kStep, 0.08f);
    }
    return out;
}

CameraView ChaseCamera::view(float alpha) const {
    CameraView v = now_;
    v.eye = lerp(before_.eye, now_.eye, alpha);
    v.yaw = before_.yaw + turnBetween(before_.yaw, now_.yaw) * alpha;
    v.pitch = before_.pitch + (now_.pitch - before_.pitch) * alpha;
    v.fovY = before_.fovY + (now_.fovY - before_.fovY) * alpha;
    return v;
}

}  // namespace rage::game
