#include "engine/anim/pose.h"

#include <algorithm>

namespace rage {
namespace {

char lower(char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; }

}  // namespace

Quat operator*(Quat a, Quat b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

Quat normalize(Quat q) {
    const float l = std::sqrt(dot(q, q));
    if (!(l > 1e-20f)) return {};
    const float s = 1.0f / l;
    return {q.x * s, q.y * s, q.z * s, q.w * s};
}

Vec3 rotate(Quat q, Vec3 v) {
    const Vec3 u{q.x, q.y, q.z};
    const Vec3 t = cross(u, v) * 2.0f;
    return v + t * q.w + cross(u, t);
}

Quat nlerp(Quat a, Quat b, float t) {
    const float s = dot(a, b) < 0 ? -t : t, r = 1 - t;
    return normalize(Quat{a.x * r + b.x * s, a.y * r + b.y * s, a.z * r + b.z * s, a.w * r + b.w * s});
}

Quat axisAngle(Vec3 axis, float radians) {
    const float s = std::sin(radians * 0.5f);
    return {axis.x * s, axis.y * s, axis.z * s, std::cos(radians * 0.5f)};
}

RigidTransform operator*(const RigidTransform& a, const RigidTransform& b) {
    return {normalize(a.rotation * b.rotation), a.translation + rotate(a.rotation, b.translation)};
}

RigidTransform inverse(const RigidTransform& t) {
    const Quat q = conjugate(t.rotation);
    return {q, -rotate(q, t.translation)};
}

JointMatrix operator*(const JointMatrix& a, const JointMatrix& b) {
    JointMatrix r;
    for (int i = 0; i < 3; ++i) {
        const float* row = a.m + i * 4;
        for (int c = 0; c < 4; ++c)
            r.m[i * 4 + c] = row[0] * b.m[c] + row[1] * b.m[4 + c] + row[2] * b.m[8 + c] + (c == 3 ? row[3] : 0.0f);
    }
    return r;
}

JointMatrix toMatrix(const JointPose& p) {
    const Quat q = p.rotation;
    const float x2 = q.x + q.x, y2 = q.y + q.y, z2 = q.z + q.z;
    const float xx = q.x * x2, yy = q.y * y2, zz = q.z * z2, xy = q.x * y2, xz = q.x * z2, yz = q.y * z2;
    const float wx = q.w * x2, wy = q.w * y2, wz = q.w * z2;
    const Vec3 s = p.scale, t = p.translation;
    return {{(1 - yy - zz) * s.x, (xy - wz) * s.y, (xz + wy) * s.z, t.x,  //
             (xy + wz) * s.x, (1 - xx - zz) * s.y, (yz - wx) * s.z, t.y,  //
             (xz - wy) * s.x, (yz + wx) * s.y, (1 - xx - yy) * s.z, t.z}};
}

JointMatrix toMatrix(const RigidTransform& t) { return toMatrix(JointPose{t.rotation, t.translation, {1, 1, 1}}); }

Mat4 toMat4(const JointMatrix& a) {
    Mat4 r;
    for (int i = 0; i < 3; ++i)
        for (int c = 0; c < 4; ++c) r.at(i, c) = a.m[i * 4 + c];
    return r;
}

int Skeleton::find(std::string_view name) const {
    for (size_t i = 0; i < names.size(); ++i)
        if (names[i].size() == name.size() &&
            std::equal(name.begin(), name.end(), names[i].begin(), [](char a, char b) { return lower(a) == lower(b); }))
            return int(i);
    return -1;
}

bool Skeleton::valid() const {
    const size_t n = size();
    if (n > kMaxSkinJoints || names.size() != n || bind.size() != n || inverseBind.size() != n) return false;
    for (size_t i = 0; i < n; ++i)
        if (parents[i] < -1 || parents[i] >= int32_t(i)) return false;
    return true;
}

void blendPose(Pose& pose, const Pose& other, float weight, const std::vector<uint8_t>& mask) {
    for (size_t i = 0, n = std::min(pose.size(), other.size()); i < n; ++i) {
        const float w = weight * maskWeight(mask, i);
        if (w <= 0) continue;
        JointPose& p = pose[i];
        const JointPose& q = other[i];
        if (w >= 1) {
            p = q;
            continue;
        }
        p.rotation = nlerp(p.rotation, q.rotation, w);
        p.translation = lerp(p.translation, q.translation, w);
        p.scale = lerp(p.scale, q.scale, w);
    }
}

void addPose(Pose& pose, const Pose& difference, float weight, const std::vector<uint8_t>& mask) {
    for (size_t i = 0, n = std::min(pose.size(), difference.size()); i < n; ++i) {
        const float w = weight * maskWeight(mask, i);
        if (w <= 0) continue;
        JointPose& p = pose[i];
        const JointPose& d = difference[i];
        p.rotation = normalize(p.rotation * (w == 1 ? d.rotation : nlerp({}, d.rotation, w)));
        p.translation += d.translation * w;
        p.scale = p.scale * lerp(Vec3{1, 1, 1}, d.scale, w);
    }
}

void turnJoints(const Skeleton& skeleton, Pose& pose, const std::vector<JointShare>& joints, Quat turn) {
    if (pose.size() != skeleton.size()) return;
    if (turn.w < 0) turn = {-turn.x, -turn.y, -turn.z, -turn.w};
    const Vec3 v{turn.x, turn.y, turn.z};
    const float angle = 2 * std::atan2(length(v), turn.w);
    const Vec3 axis = normalize(v);
    for (const JointShare& j : joints) {
        if (j.joint < 0 || size_t(j.joint) >= pose.size() || j.weight == 0) continue;
        Quat parent;
        for (int p = skeleton.parents[size_t(j.joint)]; p >= 0; p = skeleton.parents[size_t(p)])
            parent = pose[size_t(p)].rotation * parent;
        Quat& r = pose[size_t(j.joint)].rotation;
        r = normalize(conjugate(parent) * axisAngle(axis, angle * j.weight) * parent * r);
    }
}

void modelMatrices(const Skeleton& skeleton, const Pose& pose, std::vector<JointMatrix>& model) {
    const size_t n = std::min(skeleton.size(), pose.size());
    model.assign(skeleton.size(), JointMatrix());
    for (size_t i = 0; i < n; ++i) {
        const int32_t parent = skeleton.parents[i];
        model[i] = parent < 0 ? toMatrix(pose[i]) : model[size_t(parent)] * toMatrix(pose[i]);
    }
}

void skinningPalette(const Skeleton& skeleton, const std::vector<JointMatrix>& model, std::vector<JointMatrix>& palette) {
    const size_t n = std::min(skeleton.inverseBind.size(), model.size());
    palette.resize(n);
    for (size_t i = 0; i < n; ++i) palette[i] = model[i] * skeleton.inverseBind[i];
}

SkinWeights packWeights(const uint16_t joints[4], const float weights[4]) {
    SkinWeights r;
    int sum = 0, largest = 0;
    for (int i = 0; i < 4; ++i) {
        const int w = int(clampf(weights[i], 0, 1) * 255.0f + 0.5f);
        r.weights[i] = uint8_t(w);
        r.joints[i] = w ? uint8_t(std::min<int>(joints[i], 255)) : 0;
        sum += w;
        if (w > r.weights[largest]) largest = i;
    }
    // Rounding moves the sum by one or two; the largest weight absorbs it.
    r.weights[largest] = uint8_t(clampf(float(r.weights[largest] + 255 - sum), 0, 255));
    if (sum == 0) r.joints[largest] = uint8_t(std::min<int>(joints[largest], 255));
    return r;
}

Aabb skinVertices(const Vertex* bind, const SkinWeights* skin, size_t count, const std::vector<JointMatrix>& palette,
                  Vertex* out) {
    static const JointMatrix identity;
    Aabb bounds;
    for (size_t v = 0; v < count; ++v) {
        const SkinWeights& s = skin[v];
        auto joint = [&](int i) -> const JointMatrix& {
            return s.joints[i] < palette.size() ? palette[s.joints[i]] : identity;
        };
        JointMatrix blended;
        const JointMatrix* m = &blended;
        if (s.weights[0] == 255) {
            m = &joint(0);
        } else {
            for (float& f : blended.m) f = 0;
            for (int i = 0; i < 4; ++i) {
                if (!s.weights[i]) continue;
                const float w = float(s.weights[i]) * (1.0f / 255.0f);
                const float* from = joint(i).m;
                for (int k = 0; k < 12; ++k) blended.m[k] += from[k] * w;
            }
        }
        const Vertex& in = bind[v];
        Vertex& o = out[v];
        const Vec3 t{in.tangent.x, in.tangent.y, in.tangent.z};
        const Vec3 position = transformPoint(*m, in.position);
        const Vec3 normal = normalize(transformVector(*m, in.normal), in.normal);
        const Vec3 tangent = normalize(transformVector(*m, t), t);
        o = in;
        o.position = position;
        o.normal = normal;
        o.tangent = {tangent.x, tangent.y, tangent.z, in.tangent.w};
        bounds.add(position);
    }
    return bounds;
}

}  // namespace rage
