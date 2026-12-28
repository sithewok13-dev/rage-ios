#include "engine/game/play/tumble.h"

#include <algorithm>
#include <cmath>

namespace rage::game {

float Tumbling::out(Vec3 way) const {
    if (!(lengthSq(half) > 0)) return radius;
    return std::max(radius, std::fabs(dot(axis.x, way)) * half.x + std::fabs(dot(axis.y, way)) * half.y + std::fabs(dot(axis.z, way)) * half.z);
}

// It falls over onto its broadest side.
void Tumbling::lieDown(float dt) {
    constexpr float kFast = 7;  // radians per second
    const Vec3& thin = half.x <= half.y && half.x <= half.z ? axis.x : half.y <= half.z ? axis.y : axis.z;
    const Vec3 to = dot(thin, up) < 0 ? -up : up;
    const float angle = std::acos(clampf(dot(thin, to), -1, 1)), now = std::min(angle, kFast * dt);
    const Vec3 about = normalize(cross(thin, to), {1, 0, 0});
    const auto turned = [&](Vec3 v) { return v * std::cos(now) + cross(about, v) * std::sin(now) + about * (dot(about, v) * (1 - std::cos(now))); };
    if (lies = angle < 0.01f; !lies) axis = {turned(axis.x), turned(axis.y), turned(axis.z)};
    at = floor + up * out(up);
}

bool Tumbling::step(const LevelSolids& solids, float dt, TraceHit& hit) {
    before = at;
    if (rests && !lies && lengthSq(half) > 0) lieDown(dt);
    if (rests) return false;
    speed.z -= gravity * dt;
    const Vec3 way = speed * dt, to = at + way;
    // Some floors only stop who walks on them.
    if (solids.trace(at, to + normalize(way) * out(normalize(way)), kShotContents | kContentsPlayerClip, hit)) {
        const float into = dot(speed, hit.normal);
        at = hit.position + hit.normal * out(hit.normal);
        speed = (speed - hit.normal * into) * slides - hit.normal * (into * bounce);
        spin = spin * -0.6f;
        rests = hit.normal.z > 0.6f && length(speed) < 45;
        floor = hit.position, up = hit.normal;
        return true;
    }
    at = to;
    Axis a = axis * Axis::fromAngles(spin.y * dt, spin.z * dt, spin.x * dt);
    a.x = normalize(a.x, {1, 0, 0}), a.y = normalize(a.y - a.x * dot(a.x, a.y), {0, 1, 0}), a.z = cross(a.x, a.y);
    axis = a;
    return false;
}

Mat4 Tumbling::place(float ahead, float size) const {
    Mat4 m;
    const Vec3 columns[4] = {axis.x * size, axis.y * size, axis.z * size, lerp(before, at, ahead)};
    for (int i = 0; i < 4; ++i) m.m[i * 4] = columns[i].x, m.m[i * 4 + 1] = columns[i].y, m.m[i * 4 + 2] = columns[i].z;
    return m;
}

}  // namespace rage::game
