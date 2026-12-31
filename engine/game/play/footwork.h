// The feet of somebody who walks or stands, by what he does and not by what he wants. It is only seen: where he goes, looks and
// aims stays as it is. Who stands leaves his feet where they are while the rest of him turns, until they have to come after
// with a step; who walks sets them the way he goes, wherever he looks.
#pragma once
#include <memory>

#include "engine/anim/character.h"

namespace rage::game {

class Footwork {
public:
    enum class Way : uint8_t { Forward, Left, Back, Right };
    static const char* nameOf(Way way);  // "forward"

    // `moved` in this step, for which he turned by `turned` to `yaw`.
    void step(Vec3 moved, float yaw, float turned, float dt);
    void rest(float dt);  // his whole body does something else: the feet come back under him
    void reset() { *this = {}; }

    bool goes() const { return goes_; }
    float speed() const { return speed_; }  // over the ground
    bool fast(float from) const { return speed_ > (runs_ ? 0.88f : 1.12f) * from; }  // stays so for a little below that
    void runs(bool on) { runs_ = on; }
    Way way() const { return way_; }
    float twist() const { return twist_; }  // of the legs against the body, radians to the left

    // Whether the feet have to come after: below 0 to the right, above to the left; 0: not yet.
    int due() const;
    // They do so with a clip of a turn, of which these are the frames.
    void bring(const AnimClip& clip, float before, float now);

private:
    static constexpr float kMostStill = 0.6f, kMostTwist = 1.2f;  // radians
    Vec3 velocity_;
    bool goes_ = false, runs_ = false;
    Way way_ = Way::Forward;
    float speed_ = 0, twist_ = 0, still_ = 0, other_ = 0;
};

// Where in `to` the feet are as they are at `frame` of `from`, by the events of their steps. 0 where that cannot be told.
float inStep(const Md6Def& def, const AnimClip& from, float frame, const AnimClip& to);

// Turns what is below the spine, and the spine back again.
void twistLegs(const Skeleton& skeleton, Pose& pose, float twist);

}  // namespace rage::game
