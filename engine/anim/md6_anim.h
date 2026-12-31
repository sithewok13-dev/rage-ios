// Animation clips (.bmd6anim) and the skeletons they play on.
//
// A clip stores, per joint, either nothing (the joint stays in the bind pose), one constant value or
// a list of keys. Keys are linearly interpolated. A clip stays compressed in memory, a few KB each, and is
// sampled straight from that form at any fractional frame.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "engine/anim/pose.h"

namespace rage {

struct SkinnedModel;

class AnimClip {
public:
    // False on malformed data; the clip is then empty and harmless to use. Checks every offset, so that
    // sampling need not.
    bool parse(const std::vector<uint8_t>& file, std::string& error);

    const std::string& name() const { return name_; }  // "md6/.../idle.md6anim"
    int frameCount() const { return frames_; }
    int framesPerSecond() const { return fps_; }       // 30 in all clips seen
    // The last frame is the end of the movement; in loops it equals the first one, apart from root motion.
    float lastFrame() const { return frames_ > 0 ? float(frames_ - 1) : 0.0f; }
    float seconds() const { return fps_ ? lastFrame() / float(fps_) : 0; }

    // The clip holds differences to put on another pose with addPose, not a pose.
    bool additive() const { return (flags_ & 1) != 0; }
    uint16_t flags() const { return flags_; }  // the other bits are not understood
    uint16_t skeletonChecksum() const { return checksum_; }
    // Per-joint weights stored with some clips, for blending. Usually empty.
    const std::vector<uint8_t>& jointWeights() const { return weights_; }
    bool hasTrack(size_t joint) const;  // false: the clip says nothing about this joint

    // Whole-unit bounds of the character over the clip: with root motion, and relative to the root.
    const Aabb& bounds() const { return bounds_; }
    const Aabb& boundsWithoutMotion() const { return localBounds_; }

    // frame is clamped to 0..lastFrame(). Fills the whole pose: joints without a track get the bind
    // pose, or no change if the clip is additive.
    void sample(float frame, const Skeleton& skeleton, Pose& pose) const;
    // Joint 0 only, which carries the root motion. In moving clips it starts at the origin.
    RigidTransform root(float frame) const;
    // The same at the last frame, stored apart in the file.
    const RigidTransform& endRoot() const { return endRoot_; }

private:
    bool read(const std::vector<uint8_t>& file, std::string& error);

    enum Channel { Rotation, Scale, Translation, ChannelCount };
    struct Track {
        std::vector<uint8_t> constantJoints, animatedJoints;
        size_t constantData = 0;
    };
    struct FrameSet {
        int start = 0, count = 0;
        size_t first[ChannelCount], keys[ChannelCount], bits[ChannelCount];  // absolute offsets
    };

    template <class Fn>
    void readChannel(Channel c, float frame, Fn&& fn) const;

    std::vector<uint8_t> data_;
    std::string name_;
    int frames_ = 0, fps_ = 0;
    uint16_t flags_ = 0, checksum_ = 0;
    std::vector<uint8_t> weights_;
    Aabb bounds_, localBounds_;
    RigidTransform endRoot_;
    Track tracks_[ChannelCount];
    std::vector<FrameSet> sets_;
};

// Root movement when playing from one frame to a later one, in the character's own space at `from`:
// new placement = placement * rootMotion(...). If `to` < `from` the clip has wrapped round once.
RigidTransform rootMotion(const AnimClip& clip, float from, float to);
// What an additive clip changes, for addPose, counted from how it ends: some were made against another pose than the one they are
// added to, and he would not come back out of them. The root stays where it is.
void sampleChange(const AnimClip& clip, float frame, const Skeleton& skeleton, Pose& change);
// Puts joint 0 of a sampled pose back where the clip starts, so that the character stays where it is placed.
void removeRootMotion(const AnimClip& clip, Pose& pose);

// Builds the skeleton of a .bmd6model from the file and the model parsed from it.
bool makeSkeleton(const std::vector<uint8_t>& file, const SkinnedModel& model, Skeleton& out, std::string& error);

}  // namespace rage
