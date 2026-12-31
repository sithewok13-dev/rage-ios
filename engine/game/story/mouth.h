// The mouth of whoever speaks: which shapes a line has at a moment, and how they go over what the body does.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

#include "engine/anim/character.h"
#include "engine/game/story/voice_line.h"

namespace rage::game {

struct MouthShape {
    int shape = 0;  // as VoiceLine::Viseme::shape
    float weight = 0;
};
std::vector<MouthShape> mouthAt(const VoiceLine& line, float seconds);

class Mouth {
public:
    // The clips of all shapes in their order; those that this body does not have are null.
    void take(const Skeleton& skeleton, std::vector<std::shared_ptr<const AnimClip>> shapes);
    bool empty() const { return shapes_.empty(); }
    // Mixes them by their strength; what is left to 1 stays as the pose has it.
    void apply(const Skeleton& skeleton, const std::vector<MouthShape>& now, Pose& pose) const;

private:
    std::vector<std::shared_ptr<const AnimClip>> shapes_;
    std::vector<uint8_t> joints_;  // that they move
};

}  // namespace rage::game
