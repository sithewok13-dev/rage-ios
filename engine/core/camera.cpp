#include "engine/core/camera.h"

namespace rage {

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
    motion_ = {};
    motion_.feet = spawn_ = feet;
    yaw_ = spawnYaw_ = yaw;
    pitch_ = spawnPitch_ = pitch;
}

void CameraController::setMode(Mode m) {
    if (m == mode_) return;
    mode_ = m;
    Vec3 feet = motion_.feet;
    motion_ = {};
    motion_.feet = feet;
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
        motion_.velocity = lerp(motion_.velocity, wish * speed, 1 - std::exp(-12 * dt));
        motion_.feet += motion_.velocity * dt;
        return;
    }

    int steps = std::max(1, int(std::ceil(dt * 60 - 0.01f)));
    const BvhQuery solid(*world);
    for (int i = 0; i < steps; ++i) walkStep(dt / steps, in, solid);
    motion_.settle(dt);

    float fallLimit = world->bounds().min.z - 20 * tuning_.capsule.height;
    if (motion_.feet.z < fallLimit || !isFinite(motion_.feet))
        reset(spawn_, spawnYaw_, spawnPitch_, tuning_, mode_);
}

void CameraController::walkStep(float dt, const MoveInput& in, const SolidQuery& world) {
    const CameraTuning& t = tuning_;
    Vec3 wish = forwardFromAngles(yaw_, 0) * in.forward + rightFromYaw(yaw_) * in.right;
    float l = length(wish);
    if (l > 1) wish = wish * (1 / l);
    wish = wish * (t.walkSpeed * (in.fast ? t.fastFactor : 1));
    MotionTuning m{t.capsule, t.stepHeight, t.minGroundZ, t.gravity, t.walkSpeed};
    motion_.step(dt, wish, in.jump ? std::sqrt(2 * t.gravity * t.jumpHeight) : 0, m, world);
}

}  // namespace rage
