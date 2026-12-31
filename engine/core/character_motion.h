// Walking, jumping and falling for anything shaped like an upright capsule: the player, the free camera
// and characters. It slides along walls, climbs steps and stays on ramps.
#pragma once
#include "engine/core/collision.h"

namespace rage {

// What a character can run into. Several solid things can be behind one of these.
class SolidQuery {
public:
    virtual ~SolidQuery() = default;
    // The deepest contact deeper than `tolerance`; see deepestContact in collision.h.
    virtual bool deepest(const Capsule& c, Vec3 feet, float tolerance, Contact& out) const = 0;
    // Whether something within `reach` can be stood on; see hasWalkableSupport.
    virtual bool support(const Capsule& c, Vec3 feet, float reach, float minZ) const = 0;
    // Whether what holds him there only stands out from the side of something that is no floor, such as a rib of a door.
    virtual bool jutsOut(const Capsule&, Vec3, float, float) const { return false; }
};

class BvhQuery : public SolidQuery {
public:
    explicit BvhQuery(const TriangleBvh& world) : world_(world) {}
    bool deepest(const Capsule& c, Vec3 feet, float tolerance, Contact& out) const override {
        return deepestContact(world_, c, feet, tolerance, out);
    }
    bool support(const Capsule& c, Vec3 feet, float reach, float minZ) const override {
        return hasWalkableSupport(world_, c, feet, reach, minZ);
    }

private:
    const TriangleBvh& world_;
};

struct MotionTuning {
    Capsule capsule;
    float stepHeight = 0.45f;
    float minGroundZ = 0.7f;  // cosine of the steepest walkable slope
    float gravity = 15;
    float walkSpeed = 4;      // only for judging what counts as standing still vertically
};

struct CharacterMotion {
    Vec3 feet, velocity;
    bool grounded = false;
    int touching = 0;      // steps in a row that were spent in the air but on something to stand on
    int hanging = 0;       // steps in a row that falling went nowhere: wedged between things too steep to stand on
    float stepOffset = 0;  // add to the eye height: hides the pop when climbing a step; fades with settle()

    // Whether there is something to jump off.
    bool canJump() const { return grounded || hanging > 3; }
    // Moves one short step, at most about 1/60 s. `wish` is the horizontal velocity to aim for and
    // `jumpSpeed` the upward speed to leave the ground with, 0 for no jump.
    void step(float dt, Vec3 wish, float jumpSpeed, const MotionTuning& t, const SolidQuery& world);
    void settle(float dt) { stepOffset *= std::exp(-14 * dt); }
};

// Moves a capsule by `delta`, sliding along what it meets. `velocity`, if any, loses what goes into walls.
Vec3 slideCapsule(const SolidQuery& world, const Capsule& c, Vec3 feet, Vec3 delta, bool onGround, float minGroundZ,
                  Vec3* velocity);
// Moves straight up or down until something is in the way.
Vec3 sweepVertical(const SolidQuery& world, const Capsule& c, Vec3 feet, float dz, bool* hit);

}  // namespace rage
