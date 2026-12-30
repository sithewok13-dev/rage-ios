// A dead body as a handful of balls that hang together. It takes over where a death animation leaves off, so that
// nobody hangs in the air, lies half in a wall or keeps standing. Simple on purpose: about 20 balls, with
// lengths and a few limits between them, which come to rest within a few seconds and then cost nothing.
//
//   if (doll.start(skeleton, joints, velocities)) ...
//   doll.step(dt, solids);              // each step until resting()
//   doll.pose(joints);                  // the joints in the world
#pragma once
#include <functional>
#include <vector>

#include "engine/anim/pose.h"
#include "engine/game/play/solids.h"

namespace rage::game {

class Ragdoll {
public:
    // Whether a skeleton has the joints this needs. They are named alike in all people and mutants.
    static bool fits(const Skeleton& skeleton);

    // `joints` in world space. `speed` gives the velocity of a joint, `inside` is a point of the body that is not in a
    // wall. False if the skeleton does not fit or a number is not finite; nothing changes then.
    bool start(const Skeleton& skeleton, const std::vector<JointMatrix>& joints, const std::function<Vec3(int joint)>& speed, Vec3 inside, const LevelSolids& solids);
    void step(float dt, const LevelSolids& solids);
    void push(Vec3 velocity);  // all of it

    bool active() const { return !balls_.empty(); }
    bool resting() const { return resting_; }
    // What a resting body lies on can go away.
    bool supported(const LevelSolids& solids) const;
    void wake() { resting_ = false, quiet_ = age_ = stays_ = 0, around_.clear(), stood_.clear(); }

    void pose(std::vector<JointMatrix>& joints) const;
    Vec3 middle() const { return active() ? balls_[0].at : Vec3{}; }
    float lowest() const;  // height of the body's lowest point

    struct Ball {
        Vec3 at, before;
        float radius = 4, mass = 1;
        bool touches = false;
    };
    const std::vector<Ball>& balls() const { return balls_; }

private:
    struct Link {
        int a, b;
        float least, most;  // distances; equal for bones
    };
    // A rigid piece of the body: it follows ball `from`, points to `to`, and turns about that way with `side`.
    struct Bone {
        int from, to, sideA, sideB, parent;
        Vec3 origin, way, side;  // at the start
        Quat turn;
    };
    void collide(size_t ball, const LevelSolids& solids, bool rub);
    void turnBones();

    std::vector<Ball> balls_;
    std::vector<Link> links_;
    std::vector<Bone> bones_;
    std::vector<int> owner_;            // bone by joint
    std::vector<JointMatrix> started_;  // the joints at the start
    // What is round each ball, kept as long as it stays near there; none while it rests.
    std::vector<LevelSolids::Around> around_;
    const LevelSolids* of_ = nullptr;
    std::vector<uint32_t> things_;  // of this step, in this box
    Aabb thingsIn_;
    std::vector<Vec3> stood_;  // where the balls were `stays_` seconds ago, and have not got away from since
    float quiet_ = 0, age_ = 0, stays_ = 0;
    bool resting_ = false;
};

}  // namespace rage::game
