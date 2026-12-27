#include "engine/game/play/tumble.h"

namespace rage::game {

bool Tumbling::step(const LevelSolids& solids, float dt, TraceHit& hit) {
    before = at;
    if (rests) return false;
    speed.z -= gravity * dt;
    const Vec3 way = speed * dt, to = at + way;
    // Some floors only stop who walks on them.
    if (solids.trace(at, to + normalize(way) * radius, kShotContents | kContentsPlayerClip, hit)) {
        const float into = dot(speed, hit.normal);
        at = hit.position + hit.normal * radius;
        speed = (speed - hit.normal * into) * slides - hit.normal * (into * bounce);
        spin = spin * -0.6f;
        rests = hit.normal.z > 0.6f && length(speed) < 45;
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
