#include "engine/game/story/mouth.h"

#include <algorithm>

namespace rage::game {

std::vector<MouthShape> mouthAt(const VoiceLine& line, float seconds) {
    std::vector<MouthShape> out;
    for (const VoiceLine::Viseme& v : line.visemes) {
        if (v.start > seconds) break;
        const float t = seconds - v.start;
        if (t >= v.seconds || v.shape < 0) continue;
        const float in = std::min(v.fadeIn, v.seconds);
        const float w = v.weight * (t < in ? t / in : (v.seconds - t) / std::max(1e-3f, v.seconds - in));
        if (w > 0) out.push_back({v.shape, w});
    }
    return out;
}

void Mouth::take(const Skeleton& skeleton, std::vector<std::shared_ptr<const AnimClip>> shapes) {
    shapes_ = std::move(shapes);
    joints_.assign(skeleton.size(), 0);
    for (const auto& s : shapes_)
        for (size_t j = 0; s && j < joints_.size(); ++j)
            if (s->hasTrack(j)) joints_[j] = uint8_t(maskWeight(skeleton.groups[Skeleton::Mouth], j) * 255 + 0.5f);
    if (std::none_of(shapes_.begin(), shapes_.end(), [](const auto& s) { return s != nullptr; })) shapes_.clear();
}

void Mouth::apply(const Skeleton& skeleton, const std::vector<MouthShape>& now, Pose& pose) const {
    Pose mouth, one;
    float total = 0;
    for (const MouthShape& s : now) {
        if (size_t(s.shape) >= shapes_.size() || !shapes_[size_t(s.shape)]) continue;
        shapes_[size_t(s.shape)]->sample(0, skeleton, one);
        total += s.weight;
        if (mouth.empty())
            mouth = one;
        else
            blendPose(mouth, one, s.weight / total);
    }
    if (!mouth.empty()) blendPose(pose, mouth, std::min(total, 1.0f), joints_);
}

}  // namespace rage::game
