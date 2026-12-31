#include <atomic>
#include <cstring>
#include <random>
#include <stdexcept>

#include "engine/core/memory.h"
#include "engine/core/bc_decode.h"
#include "engine/core/bvh.h"
#include "engine/core/collision.h"
#include "engine/core/threads.h"
#include "engine/core/touch_input.h"
#include "tests/check.h"

using namespace rage;

TEST(too_little_memory_is_a_failure_like_others) {
    std::string error;
    bool gone = false;
    struct Half {
        bool& gone;
        ~Half() { gone = true; }
    };
    CHECK(!withMemory([&]() -> bool { Half h{gone}; throw std::bad_alloc(); }, error) && error == kNoMemory && gone);
    CHECK(!withMemory([&] { return error = std::bad_alloc().what(), false; }, error) && error == kNoMemory);
    error = "none";
    CHECK(withMemory([] { return true; }, error) && error == "none");
    CHECK(!withMemory([&] { return error = "its own", false; }, error) && error == "its own");
}

TEST(what_goes_wrong_in_a_thread_is_told_where_it_was_called) {
    for (const size_t threads : {0, 1, 2, 4}) {
        // All of it is done, whoever does it.
        std::atomic<int> next{0}, sum{0}, calls{0};
        together(threads, [&] {
            ++calls;
            for (int i; (i = next++) < 1000;) sum += i;
        });
        CHECK(sum == 499500 && calls == int(std::max<size_t>(1, threads)));
        // One of them has no memory, or all: that is a failure like any other, once the others are done.
        for (const bool all : {false, true}) {
            std::atomic<size_t> begun{0}, over{0};
            std::string error;
            CHECK(!withMemory([&] {
                together(threads, [&] {
                    struct Over {
                        std::atomic<size_t>& n;
                        ~Over() { ++n; }
                    } o{over};
                    if (++begun == std::max<size_t>(1, threads) || all) throw std::bad_alloc();
                });
                return true;
            }, error) && error == kNoMemory);
            CHECK(over == std::max<size_t>(1, threads));
        }
    }
}

TEST(view_and_projection_conventions) {
    Mat4 view = viewFromAngles({1, 2, 3}, 0, 0);  // looking along +X
    Vec3 p = transformPoint(view, {11, 2, 3});
    CHECK_NEAR(p.z, -10, 1e-5);
    CHECK_NEAR(transformPoint(view, {11, 1, 3}).x, 1, 1e-5);  // -Y is to the right
    CHECK_NEAR(transformPoint(view, {11, 2, 4}).y, 1, 1e-5);  // +Z is up
    Mat4 proj = perspectiveReversedInfinite(radians(90), 1, 0.5f);
    Vec4 nearPoint = proj * Vec4{0, 0, -0.5f, 1}, far = proj * Vec4{0, 0, -1e6f, 1};
    CHECK_NEAR(nearPoint.z / nearPoint.w, 1, 1e-6);
    CHECK(far.z / far.w > 0 && far.z / far.w < 1e-5f);
    Vec3 left = forwardFromAngles(radians(90), 0);  // positive yaw turns towards +Y
    CHECK_NEAR(left.y, 1, 1e-6);
    CHECK_NEAR(forwardFromAngles(0, radians(90)).z, 1, 1e-6);
}

TEST(frustum_keeps_visible_and_drops_hidden) {
    Mat4 vp = perspectiveReversedInfinite(radians(60), 1.5f, 0.1f) * viewFromAngles({0, 0, 0}, 0, 0);
    Frustum f = Frustum::fromViewProjection(vp);
    auto box = [](Vec3 c, float r) {
        Aabb b;
        b.add(c - Vec3{r, r, r}), b.add(c + Vec3{r, r, r});
        return b;
    };
    CHECK(f.intersects(box({10, 0, 0}, 1)));
    CHECK(f.intersects(box({1e6f, 0, 0}, 1)));
    CHECK(f.intersects(box({0, 0, 0}, 1)));
    CHECK(!f.intersects(box({-10, 0, 0}, 1)));
    CHECK(!f.intersects(box({10, 30, 0}, 1)));
    CHECK(!f.intersects(box({10, 0, -30}, 1)));
    // No false negatives: anything containing a point that projects on screen must be kept.
    std::mt19937 rng(1);
    std::uniform_real_distribution<float> d(-20, 20);
    for (int i = 0; i < 5000; ++i) {
        Vec3 p{d(rng), d(rng), d(rng)};
        Vec4 c = vp * Vec4{p.x, p.y, p.z, 1};
        bool visible = c.w > 0.1f && std::fabs(c.x) < c.w && std::fabs(c.y) < c.w;
        if (visible) CHECK(f.intersects(box(p + Vec3{0.3f, -0.2f, 0.1f}, 0.5f)));
    }
}

TEST(normal_matrix_handles_scale_and_mirror) {
    Mat4 m = Mat4::rotationZ(0.7f) * Mat4::scale({-2, 0.5f, 3});
    NormalMatrix n = normalMatrix(m);
    CHECK(n.determinant < 0);
    Vec3 t{1, 1, 0}, normal = normalize(Vec3{1, -1, 0});
    CHECK_NEAR(dot(normalize(n * normal), normalize(transformVector(m, t))), 0, 1e-6);
    CHECK(dot(n * normal, transformVector(m, normal)) > 0);
}

static void randomSoup(std::vector<Vec3>& v, std::vector<uint32_t>& idx, int count, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> p(-20, 20), e(-1.5f, 1.5f);
    for (int i = 0; i < count; ++i) {
        Vec3 c{p(rng), p(rng), p(rng) * 0.2f};
        for (int k = 0; k < 3; ++k) {
            idx.push_back(uint32_t(v.size()));
            v.push_back(c + Vec3{e(rng), e(rng), e(rng)});
        }
    }
}

TEST(bvh_matches_brute_force) {
    std::vector<Vec3> v;
    std::vector<uint32_t> idx;
    randomSoup(v, idx, 3000, 7);
    TriangleBvh bvh;
    bvh.build(v, idx);
    CHECK(bvh.triangleCount() == 3000);
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> d(-20, 20), u(-1, 1);
    for (int i = 0; i < 300; ++i) {
        Vec3 o{d(rng), d(rng), d(rng) * 0.3f}, dir = normalize(Vec3{u(rng), u(rng), u(rng)}, {1, 0, 0});
        if (i % 10 == 0) dir = {0, 0, -1};  // axis aligned
        float best = 100;
        bool any = false;
        for (uint32_t t = 0; t < bvh.triangleCount(); ++t) {
            Vec3 q[3];
            bvh.triangle(t, q);
            TriangleBvh one;
            // Independent test: plane hit, then same-side checks.
            Vec3 n = cross(q[1] - q[0], q[2] - q[0]);
            float dn = dot(n, dir);
            if (dn == 0) continue;
            float s = dot(n, q[0] - o) / dn;
            if (s < 0 || s >= best) continue;
            Vec3 x = o + dir * s;
            bool in = true;
            for (int k = 0; k < 3; ++k) in &= dot(n, cross(q[(k + 1) % 3] - q[k], x - q[k])) >= 0;
            if (in) best = s, any = true;
        }
        RayHit hit;
        bool got = bvh.raycast(o, dir, 100, &hit);
        CHECK(got == any);
        if (got && any) CHECK_NEAR(hit.distance, best, 1e-3);

        Aabb box;
        box.add(o), box.add(o + Vec3{2, 2, 2});
        size_t found = 0, expect = 0;
        bvh.query(box, [&](uint32_t) { ++found; });
        for (uint32_t t = 0; t < bvh.triangleCount(); ++t) {
            Vec3 q[3];
            bvh.triangle(t, q);
            Aabb b;
            b.add(q[0]), b.add(q[1]), b.add(q[2]);
            expect += b.overlaps(box);
        }
        CHECK(found == expect);
    }
}

TEST(bvh_survives_bad_input) {
    TriangleBvh b;
    b.build({}, {});
    CHECK(b.empty() && !b.raycast({0, 0, 0}, {0, 0, 1}, 10));
    b.build({{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {NAN, 0, 0}}, {0, 1, 2, 0, 0, 1, 0, 1, 9, 0, 1, 3, 1, 2});
    CHECK(b.triangleCount() == 1);
    // Thousands of identical triangles cannot be separated; the depth must stay bounded.
    std::vector<uint32_t> same;
    for (int i = 0; i < 5000; ++i) same.insert(same.end(), {0, 1, 2});
    b.build({{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, same);
    CHECK(b.raycast({0.2f, 0.2f, 1}, {0, 0, -1}, 10));
    // Exponentially spaced triangles make very lopsided splits.
    std::vector<Vec3> v;
    same.clear();
    for (int i = 0; i < 120; ++i) {
        float x = std::ldexp(1.0f, i - 60);
        for (Vec3 p : {Vec3{x, 0, 0}, Vec3{x, x, 0}, Vec3{x, 0, x}}) same.push_back(uint32_t(v.size())), v.push_back(p);
    }
    b.build(v, same);
    size_t n = 0;
    b.query(b.bounds(), [&](uint32_t) { ++n; });
    CHECK(n == b.triangleCount());
}

TEST(segment_triangle_distance_matches_sampling) {
    std::mt19937 rng(5);
    std::uniform_real_distribution<float> d(-2, 2);
    auto r = [&] { return Vec3{d(rng), d(rng), d(rng)}; };
    for (int i = 0; i < 200; ++i) {
        Vec3 p = r(), q = r(), a = r(), b = r(), c = r(), s, t;
        float got = std::sqrt(closestSegmentTriangle(p, q, a, b, c, s, t));
        CHECK_NEAR(length(s - t), got, 1e-4);
        float best = 1e9f;
        for (int x = 0; x <= 40; ++x)
            for (int y = 0; y <= 40; ++y)
                for (int z = 0; z + y <= 40; ++z)
                    best = std::min(best, length(lerp(p, q, x / 40.0f) - (a + (b - a) * (y / 40.0f) + (c - a) * (z / 40.0f))));
        CHECK(got <= best + 1e-4f);
        CHECK(got >= best - 0.16f);  // sampling resolution
    }
}

TEST(bc_blocks_decode_to_known_values) {
    uint8_t out[64];
    // Pure red and blue end points, indices 0 1 2 3 along each row.
    const uint8_t four[8] = {0x00, 0xF8, 0x1F, 0x00, 0xE4, 0xE4, 0xE4, 0xE4};
    decodeBC1(four, out);
    const uint8_t row[16] = {255, 0, 0, 255, 0, 0, 255, 255, 170, 0, 85, 255, 85, 0, 170, 255};
    for (int y = 0; y < 4; ++y) CHECK(!std::memcmp(out + y * 16, row, 16));
    // Swapped end points select three colours plus transparent black.
    const uint8_t three[8] = {0x1F, 0x00, 0x00, 0xF8, 0xE4, 0xE4, 0xE4, 0xE4};
    decodeBC1(three, out);
    CHECK(out[8] == 127 && out[10] == 127 && out[11] == 255);
    CHECK(out[12] == 0 && out[15] == 0);
    // BC2/BC3 ignore that rule for colour and carry their own alpha.
    uint8_t b2[16] = {0x10, 0x32, 0x54, 0x76, 0x98, 0xBA, 0xDC, 0xFE};
    std::memcpy(b2 + 8, three, 8);
    decodeBC2(b2, out);
    for (int i = 0; i < 16; ++i) CHECK(out[i * 4 + 3] == i * 17);
    CHECK(out[12] == 170 && out[14] == 85);
    // Alpha 200..60, first eight pixels use indices 0..7.
    uint8_t b3[16] = {200, 60, 0x88, 0xC6, 0xFA, 0, 0, 0};
    decodeBC3(b3, out);
    const int ramp[8] = {200, 60, 180, 160, 140, 120, 100, 80};
    for (int i = 0; i < 8; ++i) CHECK(out[i * 4 + 3] == ramp[i]);
    // Six-value mode ends with 0 and 255.
    uint8_t b5[16] = {60, 200, 0x88, 0xC6, 0xFA, 0, 0, 0, 200, 60, 0x88, 0xC6, 0xFA, 0, 0, 0};
    decodeBC5(b5, out);
    CHECK(out[0] == 60 && out[4] == 200 && out[8] == 88 && out[24] == 0 && out[28] == 255);
    CHECK(out[1] == 200 && out[9] == 180 && out[2] == 0 && out[3] == 255);
    decodeBC4(b5, out);
    CHECK(out[8] == 88 && out[9] == 88 && out[10] == 88 && out[11] == 255);
}

TEST(bc1_encoder_round_trips) {
    uint8_t px[64], block[8], out[64];
    for (int i = 0; i < 16; ++i) {
        px[i * 4] = uint8_t(40 + i * 8), px[i * 4 + 1] = uint8_t(60 + i * 8), px[i * 4 + 2] = uint8_t(20 + i * 8), px[i * 4 + 3] = 255;
    }
    encodeBC1(px, block);
    decodeBC1(block, out);
    for (int i = 0; i < 64; ++i) CHECK_NEAR(out[i], px[i], 26);
    std::memset(px, 255, 64);
    encodeBC1(px, block);
    decodeBC1(block, out);
    CHECK(!std::memcmp(px, out, 64));
}

// A groove along one side of a block, whose slopes lie on both sides of what the flat rest has.
TEST(bc1_encoder_for_slopes_keeps_what_is_flat) {
    uint8_t px[64], block[8], out[64];
    for (int i = 0; i < 16; ++i) {
        const uint8_t c[4] = {uint8_t(i < 2 ? 40 : i < 4 ? 230 : 128), uint8_t(i % 4 == 0 && i < 4 ? 220 : 128), 160, 90};
        std::memcpy(px + i * 4, c, 4);
    }
    const auto worst = [&] {
        decodeBC1(block, out);
        int most = 0;
        for (int i = 16; i < 64; ++i)
            if (i % 4 != 3) most = std::max(most, std::abs(out[i] - px[i]));
        return most;
    };
    encodeBC1(px, block);
    CHECK(worst() > 12);
    encodeBC1Leaning(px, block);
    CHECK(worst() <= 5);
    for (int i = 0; i < 16; ++i) std::memcpy(px + i * 4, px + 60, 4);
    encodeBC1Leaning(px, block);
    CHECK(worst() <= 5);
}

TEST(touch_swipes) {
    TouchInput t;
    t.setViewSize(800, 400);
    t.began(1, {100, 300}), t.began(2, {700, 200});
    CHECK(t.bothDown() && !t.oneDown());
    t.moved(1, {105, 280}), CHECK(t.takeSwipe(0) == 0);  // not far enough yet
    t.moved(1, {105, 240}), t.moved(2, {640, 210});
    CHECK(t.takeSwipe(0) == 1 && t.takeSwipe(1) == 4 && t.takeSwipe(1) == 0);
    t.moved(1, {105, 340}), CHECK(t.takeSwipe(0) == 0);  // once for each touch
    t.ended(1), CHECK(!t.bothDown() && t.oneDown());
    t.began(3, {100, 100}), t.moved(3, {140, 140}), CHECK(t.takeSwipe(0) == 0);  // in between
    t.moved(3, {150, 200}), CHECK(t.takeSwipe(0) == 3);
    t.forgetSwipes();  // and from here on anew
    t.moved(3, {210, 200}), CHECK(t.takeSwipe(0) == 2);
    CHECK(fourWay({0.9f, 0.1f}, 0.6f) == 2 && fourWay({0.3f, 0.1f}, 0.6f) == 0);
}

TEST(touch_controls) {
    TouchInput t;
    t.setViewSize(800, 400);
    t.began(1, {100, 300});
    CHECK_NEAR(length(t.move()), 0, 0);
    t.moved(1, {100, 240});  // up the screen is forward
    CHECK_NEAR(t.move().y, 1, 1e-5);
    CHECK_NEAR(t.move().x, 0, 1e-5);
    t.began(2, {600, 200});  // second finger looks while the first moves
    t.moved(2, {590, 220});
    Vec2 look = t.takeLook();
    CHECK(look.x > 0 && look.y < 0);  // drag left turns left, drag down looks down
    CHECK_NEAR(length(t.takeLook()), 0, 0);
    t.moved(2, {100, 200});  // a look finger may cross the middle
    CHECK_NEAR(t.move().y, 1, 1e-5);
    t.began(3, {50, 50});  // a third finger is ignored
    t.moved(3, {150, 50});
    CHECK_NEAR(t.move().x, 0, 1e-5);
    t.moved(1, {100, 0});    // far overshoot drags the base along...
    t.moved(1, {100, 120});  // ...so coming back reverses promptly
    CHECK(t.move().y < 0);
    t.ended(1);
    CHECK(!t.stickActive() && length(t.move()) == 0);
    t.cancelAll();
    CHECK_NEAR(length(t.takeLook()), 0, 0);
    CHECK_NEAR(length(applyDeadZone({0.05f, 0.05f}, 0.12f)), 0, 0);
    CHECK_NEAR(length(applyDeadZone({1, 1}, 0.12f)), 1, 1e-6);
}
