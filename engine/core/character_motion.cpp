#include "engine/core/character_motion.h"

namespace rage {

namespace {
// Penetration left alone by push-out must exceed that left by sweeps, or a capsule at rest
// would be nudged every frame and creep down slopes.
constexpr float kPushTolerance = 0.003f;    // fraction of the radius
constexpr float kSweepTolerance = 0.0005f;  // fraction of the radius
constexpr int kScrambles = 12;            // steps that he hangs in a crack before he climbs out
constexpr float kScrambleHeight = 2.3f;   // steps of the stairs: about a jump
}  // namespace

void CharacterMotion::step(float dt, Vec3 wish, float jumpSpeed, const MotionTuning& t, const SolidQuery& world) {
    float blend = 1 - std::exp(-(grounded ? 14.0f : 2.5f) * dt);
    velocity.x += (wish.x - velocity.x) * blend;
    velocity.y += (wish.y - velocity.y) * blend;

    if (canJump() && jumpSpeed > 0) {
        velocity.z = jumpSpeed;
        touching = hanging = 0;
        grounded = false;
    }
    // Wedged in a crack, he climbs out where he wants to walk.
    if (hanging > kScrambles && length(Vec3{wish.x, wish.y, 0}) > 0.3f * t.walkSpeed) {
        velocity = {wish.x, wish.y, std::sqrt(2 * t.gravity * kScrambleHeight * t.stepHeight)};
        hanging = 0;
    }

    if (!grounded) {
        velocity.z -= t.gravity * dt;
        const Vec3 before = feet;
        feet = slideCapsule(world, t.capsule, feet, velocity * dt, false, t.minGroundZ, &velocity);
        // Sliding up a slope keeps the speed upward for as long as one goes on, so staying in touch counts too.
        touching = world.support(t.capsule, feet, 0.02f * t.capsule.radius, t.minGroundZ) ? touching + 1 : 0;
        if (touching > 0 && (velocity.z <= 0.05f * t.walkSpeed || touching > 3)) {
            grounded = true;
            velocity.z = 0;
        }
        // At the top of a jump this holds for two steps at most.
        hanging = !grounded && std::fabs(feet.z - before.z) < 0.4f * t.gravity * dt * dt ? hanging + 1 : 0;
        return;
    }
    touching = hanging = 0;

    velocity.z = 0;
    Vec3 delta = velocity * dt, start = feet, next = feet;
    float want = length(delta);
    if (want > 1e-5f * t.capsule.radius) {
        next = slideCapsule(world, t.capsule, start, delta, true, t.minGroundZ, nullptr);
        Vec3 dir = delta * (1 / want);
        if (dot(next - start, dir) < 0.98f * want) {
            // Blocked: try again from step height, then settle back onto whatever is there.
            Vec3 raised = sweepVertical(world, t.capsule, start, t.stepHeight, nullptr);
            Vec3 over = slideCapsule(world, t.capsule, raised, delta, true, t.minGroundZ, nullptr);
            bool hit = false;
            Vec3 landed = sweepVertical(world, t.capsule, over, -(over.z - start.z) - 0.01f * t.stepHeight, &hit);
            if (hit && dot(landed - start, dir) > dot(next - start, dir) + 0.01f * want &&
                world.support(t.capsule, landed, 0.02f * t.capsule.radius, t.minGroundZ)) {
                // Up on a rib of a shut door there is no room to stand: he would tremble there and slip off again.
                // A threshold is another matter, as the way goes on behind it.
                const auto goesOn = [&] {
                    const float further = 0.8f * t.capsule.radius;
                    return dot(slideCapsule(world, t.capsule, raised, dir * further, true, t.minGroundZ, nullptr) - raised, dir) > 0.7f * further;
                };
                if (!world.jutsOut(t.capsule, landed, 0.02f * t.capsule.radius, t.minGroundZ) || goesOn()) next = landed;
            }
        }
    }
    // Stay glued to the floor going down steps and ramps.
    bool hit = false;
    Vec3 settled = sweepVertical(world, t.capsule, next, -t.stepHeight, &hit);
    if (hit && world.support(t.capsule, settled, 0.02f * t.capsule.radius, t.minGroundZ)) {
        next = settled;
    } else {
        grounded = false;
    }
    float rise = next.z - start.z;
    if (std::fabs(rise) > std::max(1.2f * want, 0.02f * t.capsule.height))
        stepOffset = clampf(stepOffset - rise, -t.stepHeight, t.stepHeight);
    feet = next;
}

Vec3 slideCapsule(const SolidQuery& world, const Capsule& c, Vec3 p, Vec3 delta, bool onGround, float minGroundZ,
                  Vec3* velocity) {
    float stepLength = c.radius * 0.4f;
    int steps = std::max(1, int(std::ceil(std::min(length(delta) / stepLength, 1000.0f))));
    Vec3 d = delta * (1.0f / steps);
    for (int i = 0; i < steps; ++i) {
        Vec3 before = p;
        p += d;
        Contact k;
        int iter = 0;
        for (; iter < 8 && world.deepest(c, p, kPushTolerance * c.radius, k); ++iter) {
            Vec3 n = k.normal;
            float depth = k.depth;
            // Too steep to stand on: act as a wall so walking cannot climb it, and in the air
            // drop any push into it so that only gravity decides which way to slide.
            if (n.z > 0 && k.faceNormal.z < minGroundZ) {
                Vec3 flat = normalize(Vec3{n.x, n.y, 0});
                float along = dot(flat, n);
                if (onGround && along > 0.1f) depth /= along, n = flat;
                if (dot(d, flat) < 0) d -= flat * dot(d, flat);
                if (velocity && dot(*velocity, flat) < 0) *velocity -= flat * dot(*velocity, flat);
            }
            p += n * depth;
            float into = dot(d, n);
            if (into < 0) d -= n * into;
            if (velocity && dot(*velocity, n) < 0) *velocity -= n * dot(*velocity, n);
        }
        // Wedged between surfaces: stay put rather than be squeezed through one of them.
        // Nor may he come out behind it: being pushed off costs little more than the way that led into it.
        const bool far = iter > 0 && length(p - before) > 2 * length(d) + 0.7f * c.radius;
        if ((far || (iter == 8 && world.deepest(c, p, 0.1f * c.radius, k))) && !world.deepest(c, before, 0.1f * c.radius, k)) return before;
    }
    return p;
}

Vec3 sweepVertical(const SolidQuery& world, const Capsule& c, Vec3 p, float dz, bool* hit) {
    float tol = kSweepTolerance * c.radius;
    if (hit) *hit = false;
    // Contacts that oppose the motion only, so that touching a wall does not stop it.
    auto blocked = [&](float z) {
        Contact k;
        bool found = false;
        Vec3 q = p + Vec3{0, 0, z};
        if (!world.deepest(c, q, tol, k)) return false;
        found = k.normal.z * dz < -0.02f * std::fabs(dz);
        if (found || k.depth > kPushTolerance * c.radius * 2) return true;
        // The deepest contact is a wall graze; retry with a slightly thinner capsule.
        Capsule thin = c;
        thin.radius -= kPushTolerance * c.radius * 2;
        thin.height -= kPushTolerance * c.radius * 4;
        return world.deepest(thin, q + Vec3{0, 0, kPushTolerance * c.radius * 2}, 0, k);
    };
    if (blocked(0)) {
        if (hit) *hit = true;
        return p;
    }
    int steps = std::max(1, int(std::ceil(std::fabs(dz) / (c.radius * 0.4f))));
    float good = 0;
    for (int i = 1; i <= steps; ++i) {
        float z = dz * i / steps;
        if (!blocked(z)) {
            good = z;
            continue;
        }
        float bad = z;
        for (int k = 0; k < 14; ++k) {
            float mid = 0.5f * (good + bad);
            (blocked(mid) ? bad : good) = mid;
        }
        if (hit) *hit = true;
        break;
    }
    return p + Vec3{0, 0, good};
}

}  // namespace rage
