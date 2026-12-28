#include "engine/render/wounds.h"

#include <algorithm>
#include <cmath>

namespace rage {

namespace {
constexpr float kLargestWound = 17;
}

float woundAt(Vec3 p, const Vec4* wounds, size_t count) {
    float deep = -1;
    for (size_t i = 0; i < count; ++i) deep = std::max(deep, 1 - length(p - Vec3{wounds[i].x, wounds[i].y, wounds[i].z}) / std::max(wounds[i].w, 0.01f));
    const float ragged = std::sin(p.x * 0.9f + 1.7f * std::sin(p.z * 0.55f)) * std::sin(p.y * 0.8f + p.z * 0.7f) +
                         0.8f * std::sin(p.x * 2.3f + p.z * 1.1f) * std::sin(p.y * 2.1f - p.z * 1.9f);
    return clampf((deep + 0.25f * ragged) * 9, 0, 1);
}

bool showsWound(float wound, int x, int y) {
    static constexpr int kOrder[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    return wound > (float(kOrder[y & 3][x & 3]) + 0.5f) / 16;
}

void addWound(std::vector<Vec4>& wounds, Vec3 at, float radius) {
    if (!isFinite(at) || !(radius > 0)) return;
    radius = std::min(radius, kLargestWound);
    Vec4* nearest = nullptr;
    float d = 0;
    for (Vec4& w : wounds)
        if (const float l = length(at - Vec3{w.x, w.y, w.z}); !nearest || l < d) nearest = &w, d = l;
    if (nearest && (d < nearest->w * 0.5f || wounds.size() >= kMostWounds)) {
        nearest->w = std::min(std::cbrt(nearest->w * nearest->w * nearest->w + radius * radius * radius), kLargestWound);
        return;
    }
    wounds.push_back({at.x, at.y, at.z, radius});
}

}  // namespace rage
