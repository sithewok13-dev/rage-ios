#include "engine/game/play/gun_fitting.h"

namespace rage::game {

Vec3 localTo(const Mat4& m, Vec3 p) {
    const Vec3 d = p - Vec3{m.m[12], m.m[13], m.m[14]};
    return {dot(d, {m.m[0], m.m[1], m.m[2]}), dot(d, {m.m[4], m.m[5], m.m[6]}), dot(d, {m.m[8], m.m[9], m.m[10]})};
}

Axis axisAlong(Vec3 forward) {
    Axis a;
    a.x = normalize(forward, {1, 0, 0});
    a.y = normalize(cross(std::fabs(a.x.z) < 0.95f ? Vec3{0, 0, 1} : Vec3{0, 1, 0}, a.x));
    a.z = cross(a.x, a.y);
    return a;
}

Bearing bearingOf(Vec3 d) {
    const float flat = std::sqrt(d.x * d.x + d.y * d.y);
    return {flat > 1e-6f ? std::atan2(d.y, d.x) : 0, std::atan2(d.z, flat)};
}

float within(const Field& f, const char* key, double fallback, double least, double most) {
    const double v = f.number(key, fallback);
    return float(std::isfinite(v) ? std::clamp(v, least, most) : fallback);
}

bool crossBox(const Aabb& box, Vec3 a, Vec3 b, float& fraction, Vec3& normal) {
    if (!box.valid()) return false;
    const Vec3 d = b - a;
    float enter = 0, leave = 1;
    Vec3 n = normalize(-d, {0, 0, 1});
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(d[i]) < 1e-9f) {
            if (a[i] < box.min[i] || a[i] > box.max[i]) return false;
            continue;
        }
        const float t0 = (box.min[i] - a[i]) / d[i], t1 = (box.max[i] - a[i]) / d[i];
        if (std::min(t0, t1) > enter) {
            enter = std::min(t0, t1);
            n = {};
            n[i] = d[i] > 0 ? -1.0f : 1.0f;
        }
        leave = std::min(leave, std::max(t0, t1));
        if (enter > leave) return false;
    }
    fraction = enter, normal = n;
    return true;
}

void TurningModel::pose(const AnimClip* clip, float frame, Bearing at, std::vector<JointMatrix>& joints) const {
    joints.clear();
    if (!model) return;
    const Skeleton& s = model->model.skeleton;
    Pose p = s.bind;
    if (clip) clip->sample(frame, s, p);
    // The tilt first: the turn carries it along.
    if (pitchJoint >= 0) turnJoints(s, p, {{pitchJoint, 1}}, axisAngle({0, 1, 0}, -at.pitch));
    if (yawJoint >= 0) turnJoints(s, p, {{yawJoint, 1}}, axisAngle({0, 0, 1}, at.yaw));
    modelMatrices(s, p, joints);
}

Mat4 TurningModel::tag(const std::vector<JointMatrix>& joints, const char* prop, const char* name, Bearing at, Vec3 otherwise) const {
    if (model && !joints.empty())
        if (const JointTag* t = model->model.def.tag(prop, name)) return toMat4(toMatrix(tagTransform(*t, model->model.skeleton, joints)));
    return Mat4::rotationZ(at.yaw) * Mat4::translation(otherwise);
}

bool TurningModel::hitBy(const std::vector<JointMatrix>& joints, Vec3 a, Vec3 b, float& fraction, Vec3& normal) const {
    if (!model || joints.empty() || model->hitBoxes.empty()) return false;
    BodyHit hit;
    if (!hitBody(model->hitBoxes, joints, a, b, hit)) return false;
    fraction = hit.fraction, normal = normalize(a - b, {0, 0, 1});
    return true;
}

void TurningModel::draw(DynamicFrame& frame, const Mat4& place, const std::vector<JointMatrix>& joints, Vec4 tint) const {
    if (!model || model->mesh == kNone || joints.empty()) return;
    std::vector<JointMatrix> palette;
    skinningPalette(model->model.skeleton, joints, palette);
    DynamicInstance& i = frame.add(model->mesh, place);
    i.tint = tint;
    frame.pose(i, palette.data(), palette.size());
}

}  // namespace rage::game
