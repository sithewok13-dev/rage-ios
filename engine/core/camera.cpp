#include "engine/core/camera.h"

namespace rage {

namespace {
// Penetration left alone by push-out must exceed that left by sweeps, or a capsule at rest
// would be nudged every frame and creep down slopes.
constexpr float kPushTolerance = 0.003f;    // fraction of the radius
constexpr float kSweepTolerance = 0.0005f;  // fraction of the radius
}  // namespace

CameraTuning CameraTuning::forUnits(float u) {
    CameraTuning t;
    for (float* f : {&t.capsule.radius, &t.capsule.height, &t.eyeHeight, &t.stepHeight, &t.walkSpeed,
                     &t.flySpeed, &t.gravity, &t.jumpHeight, &t.nearPlane})
        *f *= u;
    return t;
}

void CameraController::reset(Vec3 feet, float yaw, float pitch, const CameraTuning& tuning, Mode mode) {
    tuning_ = tuning;
    mode_ = mode;
    feet_ = spawn_ = feet;
    yaw_ = spawnYaw_ = yaw;
    pitch_ = spawnPitch_ = pitch;
    velocity_ = {};
    eyeOffset_ = 0;
    grounded_ = false;
}

void CameraController::setMode(Mode m) {
    if (m == mode_) return;
    mode_ = m;
    velocity_ = {};
    eyeOffset_ = 0;
    grounded_ = false;
}

void CameraController::update(float dt, const MoveInput& in, const TriangleBvh* world) {
    yaw_ = std::remainder(yaw_ + in.yaw, 2 * kPi);
    pitch_ = clampf(pitch_ + in.pitch, -1.55f, 1.55f);
    dt = clampf(dt, 0, 0.1f);
    if (dt <= 0) return;

    bool canWalk = mode_ == Mode::Walk && world && !world->empty();
    if (!canWalk) {
        Vec3 wish = forwardFromAngles(yaw_, pitch_) * in.forward + rightFromYaw(yaw_) * in.right +
                    Vec3{0, 0, in.up};
        float l = length(wish);
        if (l > 1) wish = wish * (1 / l);
        float speed = (mode_ == Mode::Walk ? tuning_.walkSpeed : tuning_.flySpeed) *
                      (in.fast ? tuning_.fastFactor : 1);
        velocity_ = lerp(velocity_, wish * speed, 1 - std::exp(-12 * dt));
        feet_ += velocity_ * dt;
        return;
    }

    int steps = std::max(1, int(std::ceil(dt * 60 - 0.01f)));
    for (int i = 0; i < steps; ++i) walkStep(dt / steps, in, *world);
    eyeOffset_ *= std::exp(-14 * dt);

    float fallLimit = world->bounds().min.z - 20 * tuning_.capsule.height;
    if (feet_.z < fallLimit || !isFinite(feet_))
        reset(spawn_, spawnYaw_, spawnPitch_, tuning_, mode_);
}

void CameraController::walkStep(float dt, const MoveInput& in, const TriangleBvh& world) {
    const CameraTuning& t = tuning_;
    Vec3 wish = forwardFromAngles(yaw_, 0) * in.forward + rightFromYaw(yaw_) * in.right;
    float l = length(wish);
    if (l > 1) wish = wish * (1 / l);
    wish = wish * (t.walkSpeed * (in.fast ? t.fastFactor : 1));
    float blend = 1 - std::exp(-(grounded_ ? 14.0f : 2.5f) * dt);
    velocity_.x += (wish.x - velocity_.x) * blend;
    velocity_.y += (wish.y - velocity_.y) * blend;

    if (grounded_ && in.jump) {
        velocity_.z = std::sqrt(2 * t.gravity * t.jumpHeight);
        grounded_ = false;
    }

    if (!grounded_) {
        velocity_.z -= t.gravity * dt;
        feet_ = slide(world, feet_, velocity_ * dt, false, &velocity_);
        if (velocity_.z <= 0.05f * t.walkSpeed &&
            hasWalkableSupport(world, t.capsule, feet_, 0.02f * t.capsule.radius, t.minGroundZ)) {
            grounded_ = true;
            velocity_.z = 0;
        }
        return;
    }

    velocity_.z = 0;
    Vec3 delta = velocity_ * dt, start = feet_, next = feet_;
    float want = length(delta);
    if (want > 1e-5f * t.capsule.radius) {
        next = slide(world, start, delta, true, nullptr);
        Vec3 dir = delta * (1 / want);
        if (dot(next - start, dir) < 0.98f * want) {
            // Blocked: try again from step height, then settle back onto whatever is there.
            Vec3 raised = sweepVertical(world, start, t.stepHeight, nullptr);
            Vec3 over = slide(world, raised, delta, true, nullptr);
            bool hit = false;
            Vec3 landed = sweepVertical(world, over, -(over.z - start.z) - 0.01f * t.stepHeight, &hit);
            if (hit && dot(landed - start, dir) > dot(next - start, dir) + 0.01f * want &&
                hasWalkableSupport(world, t.capsule, landed, 0.02f * t.capsule.radius, t.minGroundZ))
                next = landed;
        }
    }
    // Stay glued to the floor going down steps and ramps.
    bool hit = false;
    Vec3 settled = sweepVertical(world, next, -t.stepHeight, &hit);
    if (hit && hasWalkableSupport(world, t.capsule, settled, 0.02f * t.capsule.radius, t.minGroundZ)) {
        next = settled;
    } else {
        grounded_ = false;
    }
    float rise = next.z - start.z;
    if (std::fabs(rise) > std::max(1.2f * want, 0.02f * t.capsule.height))
        eyeOffset_ = clampf(eyeOffset_ - rise, -t.stepHeight, t.stepHeight);
    feet_ = next;
}

Vec3 CameraController::slide(const TriangleBvh& world, Vec3 p, Vec3 delta, bool onGround,
                             Vec3* velocity) const {
    const Capsule& c = tuning_.capsule;
    float stepLength = c.radius * 0.4f;
    int steps = std::max(1, int(std::ceil(std::min(length(delta) / stepLength, 1000.0f))));
    Vec3 d = delta * (1.0f / steps);
    for (int i = 0; i < steps; ++i) {
        Vec3 before = p;
        p += d;
        Contact k;
        int iter = 0;
        for (; iter < 8 && deepestContact(world, c, p, kPushTolerance * c.radius, k); ++iter) {
            Vec3 n = k.normal;
            float depth = k.depth;
            // Too steep to stand on: act as a wall so walking cannot climb it, and in the air
            // drop any push into it so that only gravity decides which way to slide.
            if (n.z > 0 && k.faceNormal.z < tuning_.minGroundZ) {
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
        if (iter == 8 && deepestContact(world, c, p, 0.1f * c.radius, k) &&
            !deepestContact(world, c, before, 0.1f * c.radius, k))
            return before;
    }
    return p;
}

Vec3 CameraController::sweepVertical(const TriangleBvh& world, Vec3 p, float dz, bool* hit) const {
    const Capsule& c = tuning_.capsule;
    float tol = kSweepTolerance * c.radius;
    if (hit) *hit = false;
    // Contacts that oppose the motion only, so that touching a wall does not stop it.
    auto blocked = [&](float z) {
        Contact k;
        bool found = false;
        Vec3 q = p + Vec3{0, 0, z};
        if (!deepestContact(world, c, q, tol, k)) return false;
        found = k.normal.z * dz < -0.02f * std::fabs(dz);
        if (found || k.depth > kPushTolerance * c.radius * 2) return true;
        // The deepest contact is a wall graze; retry with a slightly thinner capsule.
        Capsule thin = c;
        thin.radius -= kPushTolerance * c.radius * 2;
        thin.height -= kPushTolerance * c.radius * 4;
        return deepestContact(world, thin, q + Vec3{0, 0, kPushTolerance * c.radius * 2}, 0, k);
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
