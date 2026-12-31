// Feet that stay where they were set down. A clip was made for one way at one speed on the flat; whoever goes otherwise, turns,
// slows down or changes to another clip would slide over the ground with it. While a foot carries, its leg is bent so that it
// stays; as soon as the clip lifts it, it is where the clip has it again. Who only stands takes a small step when his feet are
// too far from where they belong. It moves legs and nothing else.
#pragma once
#include <functional>
#include <map>
#include <unordered_map>
#include <vector>

#include "engine/anim/md6_anim.h"
#include "engine/anim/pose.h"

namespace rage {

// Which joints the legs are.
struct Legs {
    struct Leg {
        int hip = -1, knee = -1, ankle = -1, toe = -1;
    };
    Leg leg[2];
    float toeHeight[2] = {0, 0};  // when they stand
    bool whole = false;
};
Legs findLegs(const Skeleton& skeleton);

// Whether a foot is set down at a frame of a clip; worked out when first asked for. Not for several threads at once.
class FootSteps {
public:
    struct Down {
        bool foot[2] = {false, false};
    };
    const Legs& legs(const Skeleton& skeleton);
    // The clip and the skeleton have to live on.
    Down at(const AnimClip& clip, const Skeleton& skeleton, float frame);

private:
    std::map<const Skeleton*, Legs> legs_;
    std::map<std::pair<const Skeleton*, const AnimClip*>, std::vector<uint8_t>> known_;
};

class FootHold {
public:
    struct Place {
        Vec3 feet;
        float yaw = 0;
    };
    // `now` is where he has come to. `carried` is what moved him without any step of his own, as a lift does. `pose` makes the pose without
    // this and is asked for only when a foot comes down or goes up. `stands`: he is not going anywhere.
    void step(const Legs& legs, const Skeleton& skeleton, FootSteps::Down down, bool stands, Place now, Vec3 carried, float dt, const std::function<void(Pose&)>& pose);
    // Lets go, gently.
    void letGo(float dt);
    void reset() { *this = {}; }
    void apply(const Legs& legs, const Skeleton& skeleton, Pose& pose, Place now) const;
    bool any() const { return foot_[0].what != What::Free || foot_[1].what != What::Free; }
    uint32_t changes() const { return changes_; }

private:
    enum class What : uint8_t { Free, Down, Leaves };
    struct Foot {
        What what = What::Free;
        Vec3 at;        // of the toe in the world, while it is down
        float yaw = 0;  // where it points
        Vec3 off;       // what it is off by when it leaves, in the world
        float turn = 0;
        float age = 0;
        bool steps = false;  // by itself
    };
    struct Own {
        Vec3 toe;
        float yaw = 0;
    };
    static Own own(const Legs::Leg& leg, const std::vector<JointMatrix>& joints, Place now);
    void leave(Foot& f, const Own& o, bool steps) const;

    Foot foot_[2];
    Vec3 last_;
    float lastYaw_ = 0, still_ = 0;
    int wait_ = 0;
    uint32_t changes_ = 0;
    bool begun_ = false;
};

}  // namespace rage
