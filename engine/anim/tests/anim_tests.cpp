// Synthetic data only: a made-up three joint skeleton and clips.
#include "tests/check.h"

#include <cstring>
#include <string>

#include "engine/anim/character.h"

using namespace rage;

namespace {

struct Bytes {
    std::vector<uint8_t> b;
    void u8(uint32_t v) { b.push_back(uint8_t(v)); }
    void be16(uint32_t v) { u8(v >> 8), u8(v); }
    void be32(uint32_t v) { be16(v >> 16), be16(v); }
    void f32(float v) {
        uint32_t u;
        std::memcpy(&u, &v, 4);
        be32(u);
    }
    void vec(Vec3 v) { f32(v.x), f32(v.y), f32(v.z); }
    void align() {
        while (b.size() % 16) u8(0);
    }
    void put16(size_t at, uint32_t v) { b[at] = uint8_t(v >> 8), b[at + 1] = uint8_t(v); }
};

// The missing component is the largest one, made positive, as the format needs.
void putQuat(Bytes& out, Quat q) {
    float v[4] = {q.x, q.y, q.z, q.w};
    int m = 3;
    for (int i = 0; i < 4; ++i)
        if (std::fabs(v[i]) > std::fabs(v[m])) m = i;
    const float sign = v[m] < 0 ? -1.0f : 1.0f;
    const int code = 3 - m;
    for (int i = 0; i < 3; ++i) {
        const int c = int(std::lround(v[(m + 1 + i) & 3] * sign * 16384 / 0.70710678f)) + 0x4000;
        out.be16(uint32_t(std::min(c, 0x7fff)) | uint32_t(i < 2 ? (code >> i) & 1 : 0) << 15);
    }
}

// 71 frames in sets of 62, 8 and 1. Joint 0 moves along x, 2 units a frame, with a key at every frame.
// Joint 1 turns about z: keys only at frames 0, 10, 62, 70. Joint 2 has constant values.
constexpr int kFrames = 71;
float turnAt(float f) {  // radians
    return f <= 10 ? f * 0.05f : f <= 62 ? 0.5f + (f - 10) * 0.02f : 1.54f - (f - 62) * 0.1f;
}
const Quat kConstant = axisAngle(normalize(Vec3{1, 2, 3}), 2.5f);  // z is the largest component

std::vector<uint8_t> makeClip(uint32_t flags = 0) {
    Bytes d;
    d.b.resize(144);
    auto header = [&](size_t at, uint32_t v) { d.put16(at, v); };
    header(6, flags), header(8, kFrames), header(10, 30), header(12, 3);
    const size_t masks = d.b.size();
    for (uint32_t m : {4u, 0u, 4u, 2u, 0u, 1u}) d.u8(m);  // constant r s t, animated r s t
    for (size_t i = 0; i < 3; ++i) header(18 + 2 * i, uint32_t(masks + i)), header(34 + 2 * i, uint32_t(masks + 3 + i));
    header(24, uint32_t(masks + 3)), header(40, uint32_t(masks + 6));
    d.align();
    header(26, uint32_t(d.b.size()));
    putQuat(d, kConstant);
    d.align();
    header(28, uint32_t(d.b.size())), header(30, uint32_t(d.b.size()));
    d.vec({7, 8, 9});
    header(32, uint32_t(d.b.size()));
    header(44, 0xbeef);
    const float start[24] = {0, 0, 0, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 140, 0, 0, 0};
    Bytes poses;
    for (float f : start) poses.f32(f);
    std::copy(poses.b.begin(), poses.b.end(), d.b.begin() + 48);
    header(14, uint32_t(d.b.size()));
    for (int f = 0; f < kFrames; ++f) d.u8(f < 62 ? 0 : f < 70 ? 1 : 2);
    if (d.b.size() % 2) d.u8(0);
    const size_t table = d.b.size();
    header(16, uint32_t(table));
    for (int i = 0; i < 4; ++i) d.be16(0);
    d.align();
    const int starts[4] = {0, 62, 70, 71};
    for (int s = 0; s < 3; ++s) {
        const size_t base = d.b.size();
        d.put16(table + 2 * size_t(s), uint32_t(base / 16));
        if (s == 0) header(4, uint32_t(base));
        const int first = starts[s], count = starts[s + 1] - first;
        for (int i = 0; i < 17; ++i) d.be16(0);
        d.be16(uint32_t(first)), d.be16(uint32_t(count));
        for (char c : std::string("_FRAMESET_")) d.u8(uint8_t(c));
        auto offset = [&](size_t field) { d.put16(base + field, uint32_t(d.b.size() - base)); };
        offset(0);
        putQuat(d, axisAngle({0, 0, 1}, turnAt(float(first))));
        d.align();
        offset(2), offset(4);
        d.vec({float(first) * 2, 0, 0});
        d.align();
        offset(6), offset(8);
        if (s == 0) putQuat(d, axisAngle({0, 0, 1}, turnAt(10)));
        d.align();
        offset(10), offset(12);
        for (int f = 1; f < count; ++f) d.vec({float(first + f) * 2, 0, 0});
        d.align();
        offset(14), offset(16);
        const int rowBytes = (count + 7) / 8;
        for (int i = 0; i < rowBytes; ++i) d.u8(s == 0 && i == 1 ? 0x20 : 0);  // frame 10
        offset(18), offset(20);
        for (int i = 0; i < rowBytes; ++i) {
            uint32_t bits = 0;
            for (int k = 0; k < 8; ++k)
                if (i * 8 + k > 0 && i * 8 + k < count) bits |= 0x80u >> k;
            d.u8(bits);
        }
        d.align();
        d.put16(base + 32, uint32_t(d.b.size() - base));
    }
    d.put16(table + 6, uint32_t(d.b.size() / 16));
    d.put16(2, uint32_t(d.b.size()));

    Bytes f;
    f.be32(0x1636414d), f.be32(0), f.be32(0xffffffff);
    f.u8(4), f.u8(0), f.u8(0), f.u8(0);
    for (char c : std::string("test")) f.u8(uint8_t(c));
    for (int v : {-1, -2, -3, 141, 5, 6, -1, -2, -3, 4, 5, 6}) f.be16(uint32_t(v) & 0xffff);
    f.be32(uint32_t(d.b.size()));
    f.b.insert(f.b.end(), d.b.begin(), d.b.end());
    f.be16(0);
    return f.b;
}

Skeleton makeSkeletonOf3() {
    Skeleton s;
    s.names = {"origin", "Arm", "hand"};
    s.parents = {-1, 0, 1};
    s.bind = {{}, {{}, {0, 0, 10}, {1, 1, 1}}, {axisAngle({0, 1, 0}, 0.3f), {5, 0, 0}, {1, 1, 1}}};
    s.inverseBind.resize(3);
    // Inverse of a rotation and a move, through the rigid form.
    RigidTransform at;
    for (size_t i = 0; i < 3; ++i) {
        at = at * RigidTransform{s.bind[i].rotation, s.bind[i].translation};
        s.inverseBind[i] = toMatrix(inverse(at));
    }
    return s;
}

float turnOf(Quat q) { return 2 * std::atan2(q.z, q.w); }

}  // namespace

TEST(quaternions_and_matrices_agree) {
    const Quat a = axisAngle(normalize(Vec3{1, -2, 0.5f}), 1.1f), b = axisAngle({0, 0, 1}, -2.0f);
    const Vec3 v{3, 4, 5};
    const JointPose pa{a, {1, 2, 3}, {1, 1, 1}}, pb{b, {-4, 0, 2}, {2, 2, 2}};
    const Vec3 direct = rotate(a, rotate(b, v * 2) + pb.translation) + pa.translation;
    const Vec3 matrix = transformPoint(toMatrix(pa) * toMatrix(pb), v);
    CHECK_NEAR(length(direct - matrix), 0, 1e-4);
    CHECK_NEAR(length(rotate(a * b, v) - rotate(a, rotate(b, v))), 0, 1e-4);
    const RigidTransform t{a, {1, 2, 3}}, one = t * inverse(t);
    CHECK_NEAR(length(one.translation), 0, 1e-5);
    CHECK_NEAR(std::fabs(one.rotation.w), 1, 1e-5);
    CHECK_NEAR(dot(nlerp(a, Quat{-a.x, -a.y, -a.z, -a.w}, 0.5f), a), 1, 1e-5);  // the short way
    const Mat4 m = toMat4(toMatrix(pa));
    CHECK_NEAR(length(rage::transformPoint(m, v) - transformPoint(toMatrix(pa), v)), 0, 1e-5);
}

TEST(clip_is_sampled_at_and_between_keys) {
    AnimClip clip;
    std::string error;
    CHECK(clip.parse(makeClip(), error));
    CHECK(clip.name() == "test");
    CHECK(clip.frameCount() == kFrames && clip.framesPerSecond() == 30 && !clip.additive());
    CHECK(clip.skeletonChecksum() == 0xbeef);
    CHECK_NEAR(clip.seconds(), 70.0 / 30, 1e-6);
    CHECK_NEAR(clip.bounds().max.x, 141, 0);
    CHECK_NEAR(clip.boundsWithoutMotion().max.x, 4, 0);
    const Skeleton s = makeSkeletonOf3();
    Pose pose;
    for (float f = 0; f <= 70; f += 0.25f) {
        clip.sample(f, s, pose);
        CHECK(pose.size() == 3);
        CHECK_NEAR(pose[0].translation.x, f * 2, 1e-3);
        CHECK_NEAR(turnOf(pose[1].rotation), turnAt(f), 0.02);  // straight blending is not quite even
        CHECK_NEAR(pose[1].translation.z, 10, 0);                // no track: bind pose
        CHECK_NEAR(pose[2].translation.y, 8, 0);
        CHECK_NEAR(std::fabs(dot(pose[2].rotation, kConstant)), 1, 1e-5);
    }
    clip.sample(-5, s, pose);
    CHECK_NEAR(pose[0].translation.x, 0, 0);
    clip.sample(1e9f, s, pose);
    CHECK_NEAR(pose[0].translation.x, 140, 0);
    clip.sample(std::nanf(""), s, pose);
    CHECK_NEAR(pose[0].translation.x, 0, 0);
    CHECK(clip.hasTrack(1) && clip.hasTrack(2) && !clip.hasTrack(3) && !clip.hasTrack(1000));

    AnimClip plus;
    CHECK(plus.parse(makeClip(1), error) && plus.additive());
    plus.sample(0, s, pose);
    CHECK_NEAR(pose[1].translation.z, 0, 0);  // no track: no change
}

TEST(clip_plays_on_smaller_skeletons) {
    AnimClip clip;
    std::string error;
    CHECK(clip.parse(makeClip(), error));
    Skeleton one = makeSkeletonOf3();
    one.names.resize(1), one.parents.resize(1), one.bind.resize(1), one.inverseBind.resize(1);
    Pose pose;
    clip.sample(5, one, pose);
    CHECK(pose.size() == 1);
    CHECK_NEAR(pose[0].translation.x, 10, 1e-4);
}

TEST(root_motion_adds_up_over_a_loop) {
    AnimClip clip;
    std::string error;
    CHECK(clip.parse(makeClip(), error));
    CHECK_NEAR(clip.endRoot().translation.x, 140, 0);
    CHECK_NEAR(rootMotion(clip, 10, 12.5f).translation.x, 5, 1e-3);
    CHECK_NEAR(rootMotion(clip, 65, 5).translation.x, 20, 1e-3);
    ClipPlayer player;
    player.play(std::make_shared<AnimClip>(clip), true);
    float moved = 0;
    for (int i = 0; i < 500; ++i) moved += player.update(1.0f / 60).translation.x;
    CHECK_NEAR(moved, 500 * 0.5 * 2, 0.05);
    CHECK_NEAR(player.update(10).translation.x, 600, 0.05);  // several rounds in one step
    Pose pose;
    player.pose(makeSkeletonOf3(), pose);
    CHECK_NEAR(pose[0].translation.x, 0, 0);
    CHECK(!player.finished());
    player.play(std::make_shared<AnimClip>(clip), false);
    CHECK_NEAR(player.update(100).translation.x, 140, 1e-3);
    CHECK(player.finished());
}

TEST(player_fades_between_clips) {
    AnimClip clip;
    std::string error;
    CHECK(clip.parse(makeClip(), error));
    const Skeleton s = makeSkeletonOf3();
    ClipPlayer player;
    Pose pose;
    player.update(1.0f / 60);
    player.pose(s, pose);  // nothing playing: bind pose
    CHECK_NEAR(pose[2].translation.x, 5, 0);
    player.play(std::make_shared<AnimClip>(clip), true, 0.2f);
    player.pose(s, pose);
    CHECK_NEAR(pose[2].translation.x, 5, 0);
    player.update(0.1f);
    player.pose(s, pose);
    CHECK_NEAR(pose[2].translation.x, 6, 1e-3);
    player.update(0.2f);
    player.pose(s, pose);
    CHECK_NEAR(pose[2].translation.x, 7, 0);
}

// What a hit changes is counted from how that ends, and the root is none of it.
TEST(a_change_ends_where_it_began) {
    AnimClip clip;
    std::string error;
    CHECK(clip.parse(makeClip(), error));
    const Skeleton s = makeSkeletonOf3();
    Pose first, end, change;
    clip.sample(0, s, first), clip.sample(clip.lastFrame(), s, end);
    sampleChange(clip, clip.lastFrame(), s, change);
    for (const JointPose& j : change) CHECK(length(j.translation) < 1e-5f && std::fabs(j.rotation.w) > 0.99999f);
    sampleChange(clip, 0, s, change);
    CHECK(length(change[0].translation) == 0);
    for (size_t i = 1; i < s.size(); ++i) CHECK(length(change[i].translation - (first[i].translation - end[i].translation)) < 1e-5f);
}

TEST(a_twitch_comes_and_goes_without_a_jump) {
    auto plus = std::make_shared<AnimClip>(), whole = std::make_shared<AnimClip>();
    std::string error;
    CHECK(plus->parse(makeClip(1), error) && whole->parse(makeClip(), error));
    const Skeleton s = makeSkeletonOf3();
    const auto off = [&](const Pose& a, const Pose& b) {
        float most = 0;
        for (size_t i = 0; i < a.size(); ++i) most = std::max({most, length(a[i].translation - b[i].translation), 2 * std::acos(std::min(1.0f, std::fabs(dot(a[i].rotation, b[i].rotation))))});
        return most;
    };
    Pose change, all = s.bind;
    sampleChange(*plus, 0, s, change);
    addPose(all, change, 1);
    const float full = off(all, s.bind);
    CHECK(full > 0.01f);
    Twitches t;
    t.hit(nullptr), t.hit(whole), t.step(0.01f);  // neither is one
    Pose last = s.bind;
    t.add(s, last);
    CHECK(off(last, s.bind) == 0 && t.changes() == 0);
    t.hit(plus);
    float most = 0;
    for (int i = 0; i < 400; ++i) {
        if (i == 6) t.hit(plus);
        if (i == 9) t.hit(nullptr);
        t.step(0.005f);
        Pose now = s.bind;
        t.add(s, now);
        CHECK(off(now, last) < 0.3f * full);
        most = std::max(most, off(now, s.bind)), last = now;
    }
    CHECK(most > 0.2f * full && off(last, s.bind) == 0);
    const uint32_t changes = t.changes();
    t.step(0.01f);
    CHECK(t.changes() == changes);
}

// Shots go by the pose, so it must not matter who has asked for it before, or how often.
TEST(the_pose_does_not_depend_on_who_has_looked) {
    AnimClip clip;
    std::string error;
    CHECK(clip.parse(makeClip(), error));
    const auto one = std::make_shared<AnimClip>(clip), two = std::make_shared<AnimClip>(clip);
    const Skeleton s = makeSkeletonOf3();
    ClipPlayer seen, sometimes, never;
    Pose a, b, c;
    uint32_t random = 7;
    float most = 0;
    for (int i = 0; i < 4000; ++i) {
        random = random * 1664525 + 1013904223;
        // Often in the middle of a fade, and at times twice in a step.
        for (uint32_t n = (random >> 8) % 23 == 0 ? 1 + (random >> 16) % 2 : 0; n > 0; --n) {
            const float fade = float((random >> 20) % 4) * 0.1f;
            for (ClipPlayer* p : {&seen, &sometimes, &never}) p->play((random >> 24) % 5 == 0 ? nullptr : n == 1 ? one : two, (random >> 12) % 2 != 0, fade);
        }
        for (ClipPlayer* p : {&seen, &sometimes, &never}) p->update(1.0f / 60);
        seen.pose(s, a), seen.pose(s, a);
        if ((random >> 6) % 7 == 0) sometimes.pose(s, b);
        if (i % 97 != 96) continue;
        // One that has never been asked, and will not have been the next time either.
        ClipPlayer asked = never;
        asked.pose(s, c), sometimes.pose(s, b);
        for (size_t j = 0; j < a.size(); ++j) most = std::max({most, length(a[j].translation - b[j].translation), length(a[j].translation - c[j].translation)});
    }
    CHECK(most == 0);
}

TEST(damaged_clips_are_refused_or_harmless) {
    const std::vector<uint8_t> good = makeClip();
    const Skeleton s = makeSkeletonOf3();
    std::string error;
    Pose pose;
    for (size_t n = 0; n + 2 < good.size(); ++n) {
        AnimClip clip;
        CHECK(!clip.parse(std::vector<uint8_t>(good.begin(), good.begin() + long(n)), error));
        clip.sample(3, s, pose);  // a failed clip must stay safe to use
        clip.root(3);
    }
    uint32_t random = 1;
    for (int i = 0; i < 20000; ++i) {
        std::vector<uint8_t> bad = good;
        for (int k = 0; k < 3; ++k) {
            random = random * 1664525 + 1013904223;
            const size_t at = (random >> 8) % (k ? bad.size() : 200);  // mostly headers
            random = random * 1664525 + 1013904223;
            bad[at] = uint8_t(random >> 16);
        }
        AnimClip clip;
        if (!clip.parse(bad, error)) continue;
        for (float f : {0.0f, 9.5f, 61.5f, 69.9f, 1e6f}) clip.sample(f, s, pose);
        rootMotion(clip, 5, 2);
    }
}

TEST(blending_uses_weights_and_masks) {
    const Skeleton s = makeSkeletonOf3();
    Pose a = s.bind, b = s.bind;
    b[1].translation = {0, 0, 20};
    b[2].rotation = axisAngle({0, 1, 0}, 0.7f);
    Pose p = a;
    blendPose(p, b, 0.5f);
    CHECK_NEAR(p[1].translation.z, 15, 1e-5);
    CHECK_NEAR(2 * std::asin(p[2].rotation.y), 0.5, 1e-4);
    p = a;
    blendPose(p, b, 1, {255, 0, 255});
    CHECK_NEAR(p[1].translation.z, 10, 0);
    CHECK_NEAR(p[2].rotation.y, b[2].rotation.y, 0);
    Pose d(3);
    d[1].translation = {1, 0, 0};
    d[2].rotation = axisAngle({0, 1, 0}, 0.4f);
    p = a;
    addPose(p, d, 0.5f, {0, 255});
    CHECK_NEAR(p[1].translation.x, 0.5, 1e-6);
    CHECK_NEAR(p[2].rotation.y, a[2].rotation.y, 0);  // past the mask
    p = a;
    addPose(p, d, 1);
    CHECK_NEAR(2 * std::asin(p[2].rotation.y), 0.7, 1e-4);
}

TEST(turning_a_chain_turns_its_end) {
    const Skeleton s = makeSkeletonOf3();
    Pose p = s.bind;
    p[0].rotation = axisAngle({1, 0, 0}, 0.4f);
    std::vector<JointMatrix> before, after;
    modelMatrices(s, p, before);
    const Quat turn = axisAngle({0, 0, 1}, 0.8f);
    turnJoints(s, p, {{1, 0.25f}, {2, 0.75f}}, turn);
    modelMatrices(s, p, after);
    const Vec3 forward = transformVector(before[2], {1, 0, 0});
    CHECK_NEAR(length(transformVector(after[2], {1, 0, 0}) - rotate(turn, forward)), 0, 1e-4);
}

TEST(skinning_follows_the_joints) {
    const Skeleton s = makeSkeletonOf3();
    CHECK(s.valid());
    CHECK(s.find("ARM") == 1 && s.find("arms") == -1);
    std::vector<JointMatrix> model, palette;
    modelMatrices(s, s.bind, model);
    skinningPalette(s, model, palette);
    Vertex in[2], out[2];
    in[0].position = {5, 1, 12}, in[0].normal = {0, 0, 1}, in[0].tangent = {1, 0, 0, -1};
    in[1] = in[0];
    const uint16_t joints[4] = {1, 2, 0, 0};
    const float weights[4] = {0.5f, 0.5f, 0, 0}, single[4] = {1, 0, 0, 0};
    const SkinWeights skin[2] = {packWeights(joints, weights), packWeights(joints, single)};
    CHECK(skin[0].weights[0] + skin[0].weights[1] == 255 && skin[1].weights[0] == 255);
    skinVertices(in, skin, 2, palette, out);
    CHECK_NEAR(length(out[0].position - in[0].position), 0, 1e-4);  // the bind pose changes nothing

    Pose p = s.bind;
    p[1].rotation = axisAngle({0, 0, 1}, kPi / 2);  // turns joint 1 and everything on it about its own origin
    modelMatrices(s, p, model);
    skinningPalette(s, model, palette);
    const Aabb box = skinVertices(in, skin, 2, palette, out);
    for (const Vertex& v : out) {
        CHECK_NEAR(length(v.position - Vec3{-1, 5, 12}), 0, 1e-4);
        CHECK_NEAR(v.normal.z, 1, 1e-5);
        CHECK_NEAR(v.tangent.y, 1, 1e-5);
        CHECK_NEAR(v.tangent.w, -1, 0);
    }
    CHECK_NEAR(box.max.y, 5, 1e-4);

    const JointTag tag{"_info", "muzzle", "arm", {axisAngle({0, 0, 1}, kPi / 2), {2, 0, 0}}};
    const RigidTransform at = tagTransform(tag, s, model);
    CHECK_NEAR(length(at.translation - Vec3{0, 2, 10}), 0, 1e-4);
    CHECK_NEAR(length(rotate(at.rotation, {1, 0, 0}) - Vec3{-1, 0, 0}), 0, 1e-4);
}

TEST(md6def_is_read_and_inherited) {
    // One statement per line, as in the game's files.
    auto lines = [](std::string text) {
        for (char& c : text)
            if (c == ';') c = '\n';
        return text;
    };
    const std::string parentText = lines(
        "{;init {;mesh \"a.md6mesh\";offset ( 1 -2 3 );};"
        "jointGroups {;damageGroup \"Head\" {;head;neck;};"
        "hitTestGroup \"neck\" {;neck {;offset ( 2 0 7 );radius 7;surfType Fabric;};};"
        "headTrackingGroup \"aim\" {;hand {;weight 0.75;};missing {;weight 1;};arm {;weight 0.25;};};};"
        "events {;anim \"x/walk.md6anim\" {;"
        "event \"ae_late\" {;frame 9;row 1;locked 0;sound \"s/step\";};event \"ae_first\" {;frame 0;};};"
        "anim \"x/run.md6anim\" {;event \"ae_run\" {;frame 1;};};};"
        "aliases {;alias {;name \"walk\";anim \"x/walk.md6anim\";anim \"x/walk2.md6anim\";};"
        "alias {;name \"run\";anim \"x/run.md6anim\";};};"
        "props {;prop \"gun.md6\" {;tag \"right_hand\" {;trans ( 4 0 -1 );rot ( 0 0 0 0 );parent \"weapon_right\";};};};}");
    const std::string childText = lines(
        "{;init {;inherit \"parent.md6\";};events {;anim \"X/Walk.md6anim\" {;};};"
        "aliases {;alias {;name \"RUN\";anim \"y/run.md6anim\";};};}");
    Md6Def parent, child;
    std::string error;
    CHECK(parseMd6Def(parentText, parent, error));
    CHECK(parseMd6Def(childText, child, error));
    CHECK(child.inherit == "parent.md6" && child.mesh.empty());
    inheritMd6Def(child, parent);
    CHECK(child.mesh == "a.md6mesh");
    CHECK_NEAR(child.offset.y, -2, 0);
    CHECK(child.alias("walk") && child.alias("walk")->anims.size() == 2);
    CHECK(child.alias("run") && child.alias("run")->anims.size() == 1 && child.alias("run")->anims[0] == "y/run.md6anim");
    CHECK(child.eventsOf("x/walk.md6anim") && child.eventsOf("x/walk.md6anim")->events.empty());
    CHECK(child.eventsOf("x/run.md6anim") && !child.eventsOf("x/none.md6anim"));
    const JointTag* tag = child.tag("GUN.md6", "");
    CHECK(tag && tag->joint == "weapon_right" && tag->name == "right_hand");
    if (tag) CHECK_NEAR(tag->offset.rotation.w, 1, 0);  // zero means no turn
    const JointGroup* neck = child.group("hittestgroup", "neck");
    CHECK(neck && neck->members.size() == 1 && neck->members[0].surfaceType == "Fabric");
    if (neck) CHECK_NEAR(neck->members[0].radius + neck->members[0].offset.z, 14, 0);
    CHECK(child.group("damageGroup", "head") && child.group("damageGroup", "head")->members.size() == 2);
    const JointGroup* aim = child.group("headTrackingGroup", "aim");
    const std::vector<JointShare> shares = aim ? jointShares(*aim, makeSkeletonOf3()) : std::vector<JointShare>();
    CHECK(shares.size() == 2 && shares[0].joint == 1 && shares[1].weight == 0.75f);

    const AnimEvents& walk = *parent.eventsOf("x/walk.md6anim");
    CHECK(walk.events.size() == 2 && walk.events[0].type == "ae_first");
    CHECK(walk.events[1].parameters.size() == 1 && walk.events[1].parameters[0].second == "s/step");
    CHECK(eventsBetween(walk, 0, 9).size() == 1);
    CHECK(eventsBetween(walk, 9, 9.5f).size() == 1);
    CHECK(eventsBetween(walk, 8, 1).size() == 2);  // wrapped
    CHECK(eventsBetween(walk, 3, 3).empty());
    CHECK(!parseMd6Def("{ init { mesh \"open", parent, error));
}

TEST(skins_replace_materials) {
    std::vector<Skin> skins;
    std::string error;
    CHECK(parseSkins("{\n one { \"m/a\" \"m/b\"\n \"m/c\" \"m/d\" }\n two { \"m/a\" \"m/e\" }\n}", skins, error));
    CHECK(skins.size() == 2);
    if (skins.size() == 2) {
        CHECK(skins[0].replace("M/A") == "m/b" && skins[0].replace("m/c") == "m/d" && skins[0].replace("m/x") == "m/x");
        CHECK(skins[1].name == "two" && skins[1].replace("m/a") == "m/e");
    }
}

int main() { return check::runAll(); }

// A pipe that leans back by sixty degrees: what it blows goes backwards and up.
TEST(what_is_on_a_joint_is_turned_as_the_makers_wrote_it) {
    Md6Def def;
    std::string error;
    CHECK(parseMd6Def("{\nprops {\nprop \"_info\" {\ntag \"exhaust\" {\ntrans ( -57 0 20 )\nrot ( 0 0.5 0 0.8660254 )\nparent \"origin\"\n}\n}\n}\n}", def, error));
    const JointTag* const t = def.tag("_info", "exhaust");
    CHECK(t);
    if (!t) return;
    const Vec3 up = rotate(t->offset.rotation, {0, 0, 1});
    CHECK_NEAR(double(up.x), -0.866, 1e-3);
    CHECK_NEAR(double(up.z), 0.5, 1e-3);
}

// Many characters have most of their events from the same parent: once in memory.
TEST(what_is_inherited_is_shared) {
    Md6Def parent, one, other;
    std::string error;
    CHECK(parseMd6Def("{\ninit {\nmesh \"a\"\n}\naliases {\nalias {\nname \"walk\"\nanim \"walk1\"\n}\nalias {\nname \"run\"\nanim \"run1\"\n}\n}\n}", parent, error));
    one.aliases.push_back({"run", {"run2"}});
    inheritMd6Def(one, parent), inheritMd6Def(other, parent);
    CHECK(one.aliases.size() == 2 && other.aliases.size() == 2);
    CHECK(one.alias("walk") == parent.alias("walk") && other.alias("walk") == parent.alias("walk"));
    CHECK(one.alias("run")->anims[0] == "run2" && other.alias("RUN")->anims[0] == "run1");
    const Md6Def copy = one;
    CHECK(copy.alias("run") == one.alias("run"));
}
