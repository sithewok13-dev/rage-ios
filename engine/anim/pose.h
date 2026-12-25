// Skeletons, poses, blending and skinning. Nothing here knows about a file format.
//
// A Pose holds one transform per joint, relative to its parent. The usual order of work for a frame:
//   clip.sample(frame, skeleton, pose);              // md6_anim.h; blend and layer as needed
//   modelMatrices(skeleton, pose, model);            // joint to model space; tags hang off these
//   skinningPalette(skeleton, model, palette);       // for the GPU, or for skinVertices
#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "engine/core/math.h"
#include "engine/scene/scene.h"

namespace rage {

struct Quat {
    float x = 0, y = 0, z = 0, w = 1;
};
Quat operator*(Quat a, Quat b);  // b first, then a
inline Quat conjugate(Quat q) { return {-q.x, -q.y, -q.z, q.w}; }
inline float dot(Quat a, Quat b) { return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w; }
Quat normalize(Quat q);  // identity when q is zero
Vec3 rotate(Quat q, Vec3 v);
Quat nlerp(Quat a, Quat b, float t);  // the short way round
Quat axisAngle(Vec3 unitAxis, float radians);

struct JointPose {
    Quat rotation;
    Vec3 translation;
    Vec3 scale{1, 1, 1};
};
using Pose = std::vector<JointPose>;

// A rotation followed by a move. Used for tags and for root motion.
struct RigidTransform {
    Quat rotation;
    Vec3 translation;
};
RigidTransform operator*(const RigidTransform& a, const RigidTransform& b);  // b first, then a
RigidTransform inverse(const RigidTransform& t);

// An affine transform as three rows, the layout for the GPU: 48 bytes, and with float4 rows[3]
// in the shader position = (dot(rows[0], p), dot(rows[1], p), dot(rows[2], p)) for p.w = 1.
struct JointMatrix {
    float m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
};
JointMatrix operator*(const JointMatrix& a, const JointMatrix& b);
JointMatrix toMatrix(const JointPose& p);
JointMatrix toMatrix(const RigidTransform& t);
Mat4 toMat4(const JointMatrix& a);
inline Vec3 transformPoint(const JointMatrix& a, Vec3 p) {
    return {a.m[0] * p.x + a.m[1] * p.y + a.m[2] * p.z + a.m[3], a.m[4] * p.x + a.m[5] * p.y + a.m[6] * p.z + a.m[7],
            a.m[8] * p.x + a.m[9] * p.y + a.m[10] * p.z + a.m[11]};
}
inline Vec3 transformVector(const JointMatrix& a, Vec3 v) {
    return {a.m[0] * v.x + a.m[1] * v.y + a.m[2] * v.z, a.m[4] * v.x + a.m[5] * v.y + a.m[6] * v.z,
            a.m[8] * v.x + a.m[9] * v.y + a.m[10] * v.z};
}

struct Skeleton {
    // Joint sets stored with every skeleton. Names are descriptions, taken from which joints are in them.
    enum Group { All, All2, Lower, Upper, HeadAndNeck, Face, Mouth, Eyelids, GroupCount };

    std::vector<std::string> names;
    std::vector<int32_t> parents;  // -1, or less than the joint's own index
    Pose bind;
    std::vector<JointMatrix> inverseBind;  // model space to joint space in the bind pose
    uint16_t checksum = 0;                 // matches AnimClip::skeletonChecksum() of the clips made for it
    std::vector<int16_t> nameIds;          // the same for equal joint names in all skeletons
    std::vector<uint8_t> groups[GroupCount];  // one weight per joint, 0..255; may be empty

    size_t size() const { return parents.size(); }
    int find(std::string_view name) const;  // ignores ASCII case; -1 when absent
    // Parents before children, all arrays of the same length.
    bool valid() const;
};

// Weight of joint i in `mask`, 0..1. An empty mask means every joint; joints past its end have none.
inline float maskWeight(const std::vector<uint8_t>& mask, size_t joint) {
    return mask.empty() ? 1.0f : joint < mask.size() ? float(mask[joint]) * (1.0f / 255.0f) : 0.0f;
}

// Moves `pose` towards `other` by weight 0..1, per joint scaled by `mask`.
void blendPose(Pose& pose, const Pose& other, float weight, const std::vector<uint8_t>& mask = {});
// Puts the difference of an additive clip on top of `pose`.
void addPose(Pose& pose, const Pose& difference, float weight, const std::vector<uint8_t>& mask = {});

// Turns joints by `turn`, given in model space, each by its share of it. Used to aim or look somewhere: the
// shares along a chain such as the spine should add up to 1. List parents before children.
struct JointShare {
    int joint = -1;
    float weight = 0;
};
void turnJoints(const Skeleton& skeleton, Pose& pose, const std::vector<JointShare>& joints, Quat turn);

// Joint to model space. `pose` must have skeleton.size() joints.
void modelMatrices(const Skeleton& skeleton, const Pose& pose, std::vector<JointMatrix>& model);
void skinningPalette(const Skeleton& skeleton, const std::vector<JointMatrix>& model, std::vector<JointMatrix>& palette);

// Second vertex stream next to Vertex. Weights sum to 255; unused slots have joint 0 and weight 0.
struct SkinWeights {
    uint8_t joints[4] = {};
    uint8_t weights[4] = {255, 0, 0, 0};
};
static_assert(sizeof(SkinWeights) == 8, "SkinWeights is uploaded to the GPU as is");
constexpr size_t kMaxSkinJoints = 256;
SkinWeights packWeights(const uint16_t joints[4], const float weights[4]);

// Writes the deformed vertices to `out`, which has room for `count`. Joints outside the palette use
// the identity. Returns the bounds of the result.
Aabb skinVertices(const Vertex* bind, const SkinWeights* skin, size_t count, const std::vector<JointMatrix>& palette,
                  Vertex* out);

}  // namespace rage
