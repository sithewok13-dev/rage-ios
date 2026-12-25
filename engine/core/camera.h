// First-person camera: free flight (no collision) or walking with a capsule.
#pragma once
#include "engine/core/collision.h"

namespace rage {

struct MoveInput {
    float forward = 0, right = 0, up = 0;  // -1..1; `up` is used by flight only
    float yaw = 0, pitch = 0;              // look deltas for this frame, radians; +yaw turns left
    bool jump = false;                     // walking: jump as soon as the ground allows it
    bool fast = false;
};

struct CameraTuning {
    Capsule capsule;
    float eyeHeight = 1.65f;
    float stepHeight = 0.45f;
    float minGroundZ = 0.7f;  // cosine of the steepest walkable slope (about 45 degrees)
    float walkSpeed = 4.0f, flySpeed = 8.0f, fastFactor = 2.5f;
    float gravity = 15.0f, jumpHeight = 0.9f;
    float nearPlane = 0.05f;
    // Defaults are metres; this scales every length for levels in other units.
    static CameraTuning forUnits(float unitsPerMeter);
};

class CameraController {
public:
    enum class Mode { Walk, Fly };

    void reset(Vec3 feet, float yaw, float pitch, const CameraTuning& tuning, Mode mode = Mode::Walk);
    // `world` may be null or empty: walking then behaves like flight at walking speed.
    void update(float dt, const MoveInput& in, const TriangleBvh* world);
    void setMode(Mode m);

    Mode mode() const { return mode_; }
    bool grounded() const { return grounded_; }
    Vec3 feet() const { return feet_; }
    Vec3 eye() const { return feet_ + Vec3{0, 0, tuning_.eyeHeight + eyeOffset_}; }
    Vec3 velocity() const { return velocity_; }
    float yaw() const { return yaw_; }
    float pitch() const { return pitch_; }
    const CameraTuning& tuning() const { return tuning_; }
    Mat4 view() const { return viewFromAngles(eye(), yaw_, pitch_); }

private:
    void walkStep(float dt, const MoveInput& in, const TriangleBvh& world);
    Vec3 slide(const TriangleBvh& world, Vec3 p, Vec3 delta, bool onGround, Vec3* velocity) const;
    Vec3 sweepVertical(const TriangleBvh& world, Vec3 p, float dz, bool* hit) const;

    CameraTuning tuning_;
    Mode mode_ = Mode::Walk;
    Vec3 feet_, spawn_, velocity_;
    float spawnYaw_ = 0, spawnPitch_ = 0;
    float yaw_ = 0, pitch_ = 0;
    float eyeOffset_ = 0;  // hides the pop when the capsule climbs a step
    bool grounded_ = false;
};

}  // namespace rage
