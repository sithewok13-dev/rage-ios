#include "engine/anim/md6_anim.h"

#include <algorithm>
#include <cstring>

#include "engine/formats/bmodel.h"

// File layout. Big-endian except the string length; "blob" offsets count from the start of the blob.
//   u32 0x1636414d; u32 time; u32 -1; u32le length; name; s16 bounds[2][6]; u32 blobSize; blob; u16 0
// Blob header:
//    0 u32 blobSize       4 u16 first frame set   6 u16 flags      8 u16 frames   10 u16 frames/s
//   12 u16 frame sets    14 u16 set number per frame (bytes)      16 u16 set offsets / 16 (u16, one extra)
//   18 u16 joint masks of constant rotations, 20 scales, 22 translations, 24 end of them
//   26 u16 constant rotations, 28 scales, 30 translations, 32 end of them
//   34 u16 joint masks of animated rotations, 36 scales, 38 translations, 40 end of them
//   42 u16 ?             44 u16 skeleton checksum   46 u16 joint weights, or 0
//   48 f32 quaternion, scale[4], translation[4]: start transform; 96: the same for joint 0 at the last frame
// Masks have one bit per joint, lowest bit first. Data follows in joint order.
// Frame set: 19 u16, then the text "_FRAMESET_"; offsets count from the start of the set:
//    0 first values: rotation, scale, translation, end    8 keys: the same    16 key bits: the same
//   24 first values of the next set                      32 size, first frame, frame count
// Key bits have one row of whole bytes per animated joint; the HIGHEST bit of the first byte is the set's
// first frame. A set bit means a key at that frame. The first value belongs to the set's first frame.
// Rotations are 3 u16: 15 bits per component, and the top bits of the first two tell which is missing.

namespace rage {
namespace {

constexpr uint32_t kMagic = 0x1636414d;  // "6AM", version 0x16
constexpr size_t kBlobHeader = 144, kSetHeader = 48;
constexpr size_t kValueSize[3] = {6, 12, 12};
constexpr int kMaxSetFrames = 64;

uint32_t be16(const uint8_t* p) { return uint32_t(p[0]) << 8 | p[1]; }
uint32_t be32(const uint8_t* p) { return be16(p) << 16 | be16(p + 2); }
float bef(const uint8_t* p) {
    const uint32_t v = be32(p);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}
int popcount(uint64_t v) { return __builtin_popcountll(v); }

Quat readQuat(const uint8_t* p) {
    const uint32_t v[3] = {be16(p), be16(p + 2), be16(p + 4)};
    float q[4];
    const int missing = 3 - int((v[0] >> 15) | (v[1] >> 15) << 1);
    float sum = 0;
    for (int i = 0; i < 3; ++i) {
        const float c = float(int(v[i] & 0x7fff) - 0x4000) * (0.70710678118654752f / 16384.0f);
        q[(missing + 1 + i) & 3] = c;
        sum += c * c;
    }
    q[missing] = std::sqrt(std::max(0.0f, 1.0f - sum));
    return normalize(Quat{q[0], q[1], q[2], q[3]});
}
Vec3 readVec3(const uint8_t* p) { return {bef(p), bef(p + 4), bef(p + 8)}; }

// The row of key bits as a number whose highest bit is the set's first frame.
uint64_t readRow(const uint8_t* p, size_t bytes) {
    uint64_t v = 0;
    for (size_t i = 0; i < bytes; ++i) v |= uint64_t(p[i]) << (56 - 8 * i);
    return v;
}

bool fail(std::string& error, const char* what) {
    error = std::string("animation: ") + what;
    return false;
}

}  // namespace

bool AnimClip::parse(const std::vector<uint8_t>& file, std::string& error) {
    *this = AnimClip();
    AnimClip clip;
    if (!clip.read(file, error)) return false;
    *this = std::move(clip);
    return true;
}

bool AnimClip::read(const std::vector<uint8_t>& file, std::string& error) {
    if (file.size() < 16 || be32(file.data()) != kMagic) return fail(error, "not a bmd6anim file");
    const uint8_t* f = file.data();
    const size_t nameLength = size_t(f[12]) | size_t(f[13]) << 8 | size_t(f[14]) << 16 | size_t(f[15]) << 24;
    if (nameLength > file.size() - 16 || file.size() - 16 - nameLength < 28 + kBlobHeader)
        return fail(error, "truncated header");
    name_.assign(reinterpret_cast<const char*>(f + 16), nameLength);
    size_t at = 16 + nameLength;
    for (Aabb* box : {&bounds_, &localBounds_}) {
        float v[6];
        for (float& x : v) x = float(int16_t(be16(f + at))), at += 2;
        *box = {{v[0], v[1], v[2]}, {v[3], v[4], v[5]}};
    }
    const size_t size = be32(f + at);
    at += 4;
    if (size < kBlobHeader || size > file.size() - at) return fail(error, "truncated data");
    data_.assign(f + at, f + at + size);
    const uint8_t* d = data_.data();
    auto field = [&](size_t offset) { return size_t(be16(d + offset)); };
    auto inside = [&](size_t offset, size_t n) { return offset <= size && n <= size - offset; };

    flags_ = uint16_t(field(6));
    frames_ = int(field(8));
    fps_ = int(field(10));
    const size_t setCount = field(12);
    checksum_ = uint16_t(field(44));
    if (be32(d) != size || frames_ < 1 || fps_ < 1 || setCount < 1) return fail(error, "bad header");

    endRoot_.rotation = normalize(Quat{bef(d + 96), bef(d + 100), bef(d + 104), bef(d + 108)});
    endRoot_.translation = readVec3(d + 128);
    if (!isFinite(endRoot_.translation) || !std::isfinite(dot(endRoot_.rotation, endRoot_.rotation)))
        return fail(error, "bad root motion");

    // Joint masks and constant values.
    const size_t maskBytes = field(20) - field(18);
    if (field(20) < field(18) || maskBytes > kMaxSkinJoints / 8) return fail(error, "bad joint masks");
    for (int c = 0; c < ChannelCount; ++c) {
        Track& t = tracks_[c];
        const size_t constant = field(18 + 2 * size_t(c)), animated = field(34 + 2 * size_t(c));
        if (!inside(constant, maskBytes) || !inside(animated, maskBytes)) return fail(error, "joint masks out of range");
        for (size_t j = 0; j < maskBytes * 8; ++j) {
            if (d[constant + j / 8] >> (j % 8) & 1) t.constantJoints.push_back(uint8_t(j));
            if (d[animated + j / 8] >> (j % 8) & 1) t.animatedJoints.push_back(uint8_t(j));
        }
        t.constantData = field(26 + 2 * size_t(c));
        if (!inside(t.constantData, t.constantJoints.size() * kValueSize[c])) return fail(error, "constants out of range");
    }
    if (const size_t weights = field(46)) {
        if (!inside(weights, maskBytes * 8)) return fail(error, "joint weights out of range");
        weights_.assign(d + weights, d + weights + maskBytes * 8);
    }

    // Frame sets.
    const size_t table = field(16);
    if (!inside(table, setCount * 2)) return fail(error, "frame set table out of range");
    int start = 0;
    for (size_t s = 0; s < setCount; ++s) {
        const size_t base = field(table + 2 * s) * 16;
        if (!inside(base, kSetHeader)) return fail(error, "frame set out of range");
        FrameSet set;
        set.start = start;
        set.count = int(field(base + 36));
        if (int(field(base + 34)) != start || set.count < 1 || set.count > kMaxSetFrames || set.count > frames_ - start)
            return fail(error, "bad frame set");
        start += set.count;
        const size_t rowBytes = size_t(set.count + 7) / 8;
        for (size_t c = 0; c < ChannelCount; ++c) {
            const size_t joints = tracks_[c].animatedJoints.size();
            set.first[c] = base + field(base + 2 * c);
            set.keys[c] = base + field(base + 8 + 2 * c);
            set.bits[c] = base + field(base + 16 + 2 * c);
            if (!inside(set.first[c], joints * kValueSize[c]) || !inside(set.bits[c], joints * rowBytes))
                return fail(error, "frame set data out of range");
            size_t keys = 0;
            for (size_t j = 0; j < joints; ++j) {
                const uint64_t row = readRow(d + set.bits[c] + j * rowBytes, rowBytes);
                if (set.count < 64 && (row << set.count) != 0) return fail(error, "key past the end of its frame set");
                keys += size_t(popcount(row));
            }
            if (!inside(set.keys[c], keys * kValueSize[c])) return fail(error, "keys out of range");
        }
        sets_.push_back(set);
    }
    if (start != frames_) return fail(error, "frame sets do not add up");

    // Translations and scales are plain floats: refuse infinities and NaN once instead of at every use.
    for (int c : {int(Scale), int(Translation)}) {
        auto finite = [&](size_t offset, size_t n) {
            for (size_t i = 0; i < n * 3; ++i)
                if (!std::isfinite(bef(d + offset + i * 4))) return false;
            return true;
        };
        bool ok = finite(tracks_[c].constantData, tracks_[c].constantJoints.size());
        for (const FrameSet& set : sets_) {
            const size_t joints = tracks_[c].animatedJoints.size(), rowBytes = size_t(set.count + 7) / 8;
            size_t keys = 0;
            for (size_t j = 0; j < joints; ++j) keys += size_t(popcount(readRow(d + set.bits[c] + j * rowBytes, rowBytes)));
            ok = ok && finite(set.first[c], joints) && finite(set.keys[c], keys);
        }
        if (!ok) return fail(error, "value is not a number");
    }
    return true;
}

bool AnimClip::hasTrack(size_t joint) const {
    for (const Track& t : tracks_)
        for (const auto* list : {&t.constantJoints, &t.animatedJoints})
            if (joint < 256 && std::binary_search(list->begin(), list->end(), uint8_t(joint))) return true;
    return false;
}

// Calls fn(joint, a, b, t) for every stored value of a channel, in joint order; the value is a blended
// to b by t. fn returns false to stop.
template <class Fn>
void AnimClip::readChannel(Channel c, float frame, Fn&& fn) const {
    const Track& track = tracks_[c];
    const uint8_t* d = data_.data();
    const size_t stride = kValueSize[c];
    for (size_t i = 0; i < track.constantJoints.size(); ++i) {
        const uint8_t* v = d + track.constantData + i * stride;
        if (!fn(track.constantJoints[i], v, v, 0.0f)) break;
    }
    if (track.animatedJoints.empty()) return;

    frame = frame > 0 ? std::min(frame, lastFrame()) : 0.0f;  // also turns NaN into 0
    size_t s = 0;
    while (s + 1 < sets_.size() && sets_[s + 1].start <= int(frame)) ++s;
    const FrameSet& set = sets_[s];
    const float local = frame - float(set.start);
    const int whole = int(local);
    const size_t rowBytes = size_t(set.count + 7) / 8;
    const uint64_t upTo = ~uint64_t(0) << (63 - whole);  // this frame and earlier ones
    const uint8_t* keys = d + set.keys[c];
    for (size_t i = 0; i < track.animatedJoints.size(); ++i) {
        const uint64_t row = readRow(d + set.bits[c] + i * rowBytes, rowBytes);
        const uint64_t before = row & upTo, after = row & ~upTo;
        const int index = popcount(before);
        const uint8_t* a = index ? keys + size_t(index - 1) * stride : d + set.first[c] + i * stride;
        const int aFrame = before ? 63 - __builtin_ctzll(before) : 0;
        const uint8_t* b = a;
        int bFrame = aFrame + 1;
        if (after) {
            b = keys + size_t(index) * stride;
            bFrame = __builtin_clzll(after);
        } else if (s + 1 < sets_.size()) {
            b = d + sets_[s + 1].first[c] + i * stride;
            bFrame = set.count;
        }
        const float t = b == a ? 0.0f : (local - float(aFrame)) / float(bFrame - aFrame);
        if (!fn(track.animatedJoints[i], a, b, t)) break;
        keys += size_t(popcount(row)) * stride;
    }
}

void AnimClip::sample(float frame, const Skeleton& skeleton, Pose& pose) const {
    if (additive())
        pose.assign(skeleton.size(), JointPose());
    else
        pose = skeleton.bind;
    const size_t n = pose.size();
    if (sets_.empty()) return;
    readChannel(Rotation, frame, [&](size_t j, const uint8_t* a, const uint8_t* b, float t) {
        if (j < n) pose[j].rotation = t > 0 ? nlerp(readQuat(a), readQuat(b), t) : readQuat(a);
        return j < n;
    });
    auto vec = [](const uint8_t* a, const uint8_t* b, float t) {
        return t > 0 ? lerp(readVec3(a), readVec3(b), t) : readVec3(a);
    };
    readChannel(Scale, frame, [&](size_t j, const uint8_t* a, const uint8_t* b, float t) {
        if (j < n) pose[j].scale = vec(a, b, t);
        return j < n;
    });
    readChannel(Translation, frame, [&](size_t j, const uint8_t* a, const uint8_t* b, float t) {
        if (j < n) pose[j].translation = vec(a, b, t);
        return j < n;
    });
}

RigidTransform AnimClip::root(float frame) const {
    RigidTransform r = endRoot_;  // right for a root that has no track
    if (sets_.empty()) return r;
    readChannel(Rotation, frame, [&](size_t j, const uint8_t* a, const uint8_t* b, float t) {
        if (j == 0) r.rotation = nlerp(readQuat(a), readQuat(b), t);
        return false;
    });
    readChannel(Translation, frame, [&](size_t j, const uint8_t* a, const uint8_t* b, float t) {
        if (j == 0) r.translation = lerp(readVec3(a), readVec3(b), t);
        return false;
    });
    return r;
}

RigidTransform rootMotion(const AnimClip& clip, float from, float to) {
    const RigidTransform a = clip.root(from), b = clip.root(to);
    if (to >= from) return inverse(a) * b;
    return inverse(a) * clip.root(clip.lastFrame()) * inverse(clip.root(0)) * b;
}

void sampleChange(const AnimClip& clip, float frame, const Skeleton& skeleton, Pose& change) {
    Pose end;
    clip.sample(frame, skeleton, change);
    clip.sample(clip.lastFrame(), skeleton, end);
    for (size_t i = 0; i < change.size(); ++i) change[i].rotation = normalize(conjugate(end[i].rotation) * change[i].rotation), change[i].translation -= end[i].translation;
    if (!change.empty()) change[0] = {};
}

void removeRootMotion(const AnimClip& clip, Pose& pose) {
    if (pose.empty() || clip.additive()) return;
    const RigidTransform start = clip.root(0);
    pose[0].rotation = start.rotation;
    pose[0].translation = start.translation;
}

bool makeSkeleton(const std::vector<uint8_t>& file, const SkinnedModel& model, Skeleton& out, std::string& error) {
    out = Skeleton();
    const size_t n = model.joints.size();
    if (n > kMaxSkinJoints) return error = "skeleton: too many joints", false;
    for (const SkinnedJoint& j : model.joints) {
        out.names.push_back(j.name);
        out.parents.push_back(j.parent);
        out.bind.push_back({normalize(Quat{j.rotation[0], j.rotation[1], j.rotation[2], j.rotation[3]}),
                            {j.translation[0], j.translation[1], j.translation[2]},
                            {j.scale[0], j.scale[1], j.scale[2]}});
        JointMatrix m;
        std::copy(j.inverseBind, j.inverseBind + 12, m.m);
        out.inverseBind.push_back(m);
    }
    // The rest is not part of SkinnedModel. The skeleton blob starts after a 43 byte header, with a u16
    // table: size, joints, 0, checksum, pose, parents, name numbers, then eight byte arrays of joint weights.
    constexpr size_t kBlob = 45;
    if (file.size() < kBlob + 48) return error = "skeleton: truncated", false;
    const uint8_t* b = file.data() + kBlob;
    const size_t size = be16(b);
    if (size > file.size() - kBlob || size < 48 || be16(b + 2) != n) return error = "skeleton: does not match the model", false;
    out.checksum = uint16_t(be16(b + 6));
    const size_t ids = be16(b + 12);
    if (ids + n * 2 > size) return error = "skeleton: bad layout", false;
    for (size_t i = 0; i < n; ++i) out.nameIds.push_back(int16_t(be16(b + ids + i * 2)));
    for (size_t g = 0; g < Skeleton::GroupCount; ++g) {
        const size_t at = be16(b + 14 + g * 2);
        if (at + n <= size) out.groups[g].assign(b + at, b + at + n);  // small skeletons leave some out
    }
    if (!out.valid()) return error = "skeleton: bad hierarchy", false;
    return true;
}

}  // namespace rage
