// What the guns that stand on something have in common: a model with a joint to turn and one to tilt, hit boxes on it,
// and values from the decls that are kept within reason.
#pragma once
#include <string>

#include "engine/game/play/game.h"

namespace rage::game {

inline Mat4 placeOf(const Entity& e) {
    Mat4 m;
    const Vec3 columns[4] = {e.axis.x, e.axis.y, e.axis.z, e.origin};
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 3; ++r) m.m[c * 4 + r] = columns[c][r];
    return m;
}

// A point in the space of something placed without scale.
Vec3 localTo(const Mat4& place, Vec3 p);
// Turns x to `forward` and keeps z as far up as it goes.
Axis axisAlong(Vec3 forward);

// A direction in the space of what it stands on, as a turn to the left and a tilt up.
struct Bearing {
    float yaw = 0, pitch = 0;
};
Bearing bearingOf(Vec3 direction);
inline float turnBetween(float from, float to) { return std::remainder(to - from, 2 * kPi); }
// Closer to `to` by at most `step`.
inline float turnTowards(float from, float to, float step) { return std::remainder(from + clampf(turnBetween(from, to), -step, step), 2 * kPi); }
inline float tiltTowards(float from, float to, float step) { return from + clampf(to - from, -step, step); }

// A number of the decl, kept between two others. What is no number gives the fallback.
float within(const Field& f, const char* key, double fallback, double least, double most);

// A segment against a box in the same space. Starting inside counts as hit at once.
bool crossBox(const Aabb& box, Vec3 a, Vec3 b, float& fraction, Vec3& normal);

// A model that turns. Everything is empty, and drawing does nothing, without one.
struct TurningModel {
    const CharacterModel* model = nullptr;
    int yawJoint = -1, pitchJoint = -1;

    // `clip` may be null: the bind pose.
    void pose(const AnimClip* clip, float frame, Bearing at, std::vector<JointMatrix>& joints) const;
    // In the space of the entity; `otherwise` turns along if there is no such tag.
    Mat4 tag(const std::vector<JointMatrix>& joints, const char* prop, const char* name, Bearing at, Vec3 otherwise) const;
    bool hitBy(const std::vector<JointMatrix>& joints, Vec3 a, Vec3 b, float& fraction, Vec3& normal) const;
    void draw(DynamicFrame& frame, const Mat4& place, const std::vector<JointMatrix>& joints, Vec4 tint) const;
};

}  // namespace rage::game
