// What is left out because walls hide it.
#include <algorithm>
#include <cmath>
#include <random>

#include "engine/render/occlusion.h"
#include "engine/render/preview/software_renderer.h"
#include "engine/render/wall_switch.h"
#include "tests/check.h"

using namespace rage;

namespace {

uint32_t box(Scene& s, Vec3 half, uint32_t material, uint32_t parts = 1) {  // `parts`: along each edge
    Mesh m;
    m.name = "box";
    for (int side = 0; side < 6; ++side) {
        Vec3 n, u;
        const int axis = side / 2, next = (axis + 1) % 3;
        const float sign = side & 1 ? -1.0f : 1.0f;
        (&n.x)[axis] = sign, (&u.x)[next] = 1;
        const Vec3 v = cross(n, u);
        const uint32_t first = uint32_t(m.vertices.size());
        for (uint32_t y = 0; y <= parts; ++y)
            for (uint32_t x = 0; x <= parts; ++x) {
                const float a = float(x) / float(parts) * 2 - 1, b = float(y) / float(parts) * 2 - 1;
                const Vec3 p = n + u * a + v * b;
                Vertex q;
                q.position = {p.x * half.x, p.y * half.y, p.z * half.z}, q.normal = n, q.tangent = {u.x, u.y, u.z, 1};
                m.vertices.push_back(q);
            }
        for (uint32_t y = 0; y < parts; ++y)
            for (uint32_t x = 0; x < parts; ++x) {
                const uint32_t i = first + y * (parts + 1) + x;
                for (uint32_t k : {i, i + 1, i + parts + 1, i + parts + 1, i + 1, i + parts + 2}) m.indices.push_back(k);
            }
    }
    Submesh u;
    u.indexCount = uint32_t(m.indices.size()), u.material = material;
    m.submeshes.push_back(u);
    s.meshes.push_back(m);
    return uint32_t(s.meshes.size() - 1);
}

void put(Scene& s, uint32_t mesh, Vec3 at) { s.instances.push_back({mesh, Mat4::translation(at)}); }

Scene empty() {
    Scene s;
    for (int i = 0; i < 4; ++i) {
        Material m;
        m.name = "m", m.unlit = true, m.baseColor = {i == 1 ? 1.0f : 0.2f, i == 2 ? 1.0f : 0.3f, 0.5f, 1};
        s.materials.push_back(m);
    }
    s.materials[2].alphaMode = AlphaMode::Blend, s.materials[2].baseColor.w = 0.5f;
    return s;
}

void finish(Scene& s) {
    std::string error;
    finalize(s);
    CHECK(validate(s, &error));
}

struct View {
    Mat4 vp;
    Vec3 eye;
};
View from(Vec3 eye, float yaw, float pitch = 0) {
    RenderParams p;
    return {perspectiveReversedInfinite(p.fovY, 16.0f / 9, p.nearPlane) * viewFromAngles(eye, radians(yaw), radians(pitch)), eye};
}

Aabb around(Vec3 at, float half) {
    Aabb b;
    b.add(at - Vec3{half, half, half}), b.add(at + Vec3{half, half, half});
    return b;
}

}  // namespace

TEST(a_wall_hides_what_is_behind_it) {
    Scene s = empty();
    put(s, box(s, {0.2f, 4, 4}, 0, 4), {10, 0, 0});
    finish(s);
    DrawList list;
    list.build(s);
    Occluders o;
    CHECK(!o.hidden(around({20, 0, 0}, 1)));  // nothing drawn yet
    o.build(s, list);
    CHECK(o.triangles() == 64);  // the sides are too narrow
    const View v = from({0, 0, 0}, 0);
    o.draw(v.vp, v.eye, 0.1f);
    CHECK(o.drawn() == 32);
    CHECK(o.hidden(around({20, 0, 0}, 1)));
    CHECK(!o.hidden(around({5, 0, 0}, 1)));    // before it
    CHECK(!o.hidden(around({10, 0, 0}, 1)));   // through it
    CHECK(!o.hidden(around({20, 8, 0}, 1)));   // looks out at the side
    CHECK(!o.hidden(around({20, 0, 40}, 1)));  // above
    CHECK(!o.hidden(around({0, 0, 0}, 1)));    // around the eye
    CHECK(!o.hidden(Aabb()));
    // From the other side and from inside.
    const View back = from({20, 0, 0}, 180), inside = from({10, 0, 0}, 0);
    o.draw(back.vp, back.eye, 0.1f);
    CHECK(o.hidden(around({0, 0, 0}, 1)) && !o.hidden(around({15, 0, 0}, 1)));
    o.draw(inside.vp, inside.eye, 0.1f);
    CHECK(!o.hidden(around({20, 0, 0}, 1)));
}

TEST(what_can_be_looked_through_hides_nothing) {
    for (int kind = 0; kind < 5; ++kind) {
        Scene s = empty();
        Material& m = s.materials[1];
        if (kind == 1) m.alphaMode = AlphaMode::Blend;
        if (kind == 2) m.alphaMode = AlphaMode::Mask;
        if (kind == 3) m.sky = true;
        if (kind == 4) m.water = 1;
        put(s, box(s, {0.2f, 4, 4}, 1), {10, 0, 0});
        finish(s);
        DrawList list;
        list.build(s);
        Occluders o;
        o.build(s, list);
        const View v = from({0, 0, 0}, 0);
        o.draw(v.vp, v.eye, 0.1f);
        CHECK(o.hidden(around({20, 0, 0}, 1)) == (kind == 0));
    }
}

TEST(a_wall_hides_only_as_long_as_it_is_there) {
    Scene s = empty();
    put(s, box(s, {0.2f, 4, 4}, 0), {10, 0, 0});
    finish(s);
    s.meshes[0].submeshes[0].drawDistance = 15;
    DrawList list;
    list.build(s);
    Occluders o;
    o.build(s, list);
    const View near = from({0, 0, 0}, 0), far = from({-10, 0, 0}, 0);
    o.draw(near.vp, near.eye, 0.1f);
    CHECK(o.hidden(around({20, 0, 0}, 1)));
    o.draw(far.vp, far.eye, 0.1f);
    CHECK(!o.hidden(around({20, 0, 0}, 1)));
}

TEST(only_the_largest_walls_of_very_many_are_taken) {
    Scene s = empty();
    const uint32_t small = box(s, {1, 1, 1}, 0), large = box(s, {5, 5, 5}, 0);
    for (int i = 0; i < 50; ++i) put(s, i < 40 ? small : large, {float(i) * 20, 0, 0});
    finish(s);
    DrawList list;
    list.build(s);
    Occluders all, some;
    all.build(s, list), some.build(s, list, 0.5f, 200, 1);
    CHECK(all.triangles() == 600 && some.triangles() == 120);
}

// The proof: rooms and rubble at random, and never one pixel that is another with what is hidden left out.
TEST(leaving_out_what_walls_hide_changes_no_picture) {
    std::mt19937 random(5);
    const auto number = [&](float a, float b) { return a + (b - a) * float(random() % 100000) / 100000; };
    size_t before = 0, after = 0;
    for (int round = 0; round < 6; ++round) {
        // Gentle hills seen from low above the ground: past the top several pieces of it follow each other within a pixel.
        const bool hills = round >= 4;
        const auto height = [&](float x, float y) { return hills ? 1.2f * std::sin(x * 0.12f + float(round)) * std::cos(y * 0.1f) - 1 : number(-1.5f, -0.5f); };
        Scene s = empty();
        std::vector<uint32_t> walls, things;
        for (int i = 0; i < 6; ++i) walls.push_back(box(s, {number(0.1f, 6), number(0.1f, 6), number(1, 5)}, 0, 1 + random() % 5));
        for (int i = 0; i < 4; ++i) things.push_back(box(s, {number(0.05f, 0.5f), number(0.05f, 0.5f), number(0.0f, 0.3f)}, 1 + uint32_t(i) % 3));
        const uint32_t plate = box(s, {1, 1, 0.01f}, 1);
        // Uneven ground, which hides what lies behind its own rises.
        Mesh ground;
        ground.name = "ground";
        for (int y = 0; y <= 40; ++y)
            for (int x = 0; x <= 40; ++x) {
                Vertex v;
                v.position = {float(x - 20) * 2, float(y - 20) * 2, 0}, v.position.z = height(v.position.x, v.position.y), v.normal = {0, 0, 1}, v.tangent = {1, 0, 0, 1};
                ground.vertices.push_back(v);
                const uint32_t i = uint32_t(y * 41 + x);
                if (x < 40 && y < 40)
                    for (uint32_t k : {i, i + 1, i + 41, i + 41, i + 1, i + 42}) ground.indices.push_back(k);
            }
        Submesh u;
        u.indexCount = uint32_t(ground.indices.size()), u.material = 3;
        ground.submeshes.push_back(u);
        s.meshes.push_back(ground);
        put(s, uint32_t(s.meshes.size() - 1), {0, 0, 0});
        for (int i = 0; i < (hills ? 3 : 40); ++i) put(s, walls[random() % walls.size()], {number(-40, 40), number(-40, 40), number(-2, 3)});
        for (int i = 0; i < 900; ++i) put(s, things[random() % things.size()], {number(-40, 40), number(-40, 40), number(-1.4f, 1)});
        finish(s);
        DynamicFrame moving;
        for (int i = 0; i < 300; ++i) {
            DynamicInstance d;
            Vec3 at{number(-40, 40), number(-40, 40), number(-1.4f, 1)};
            if (hills) at.z = height(at.x, at.y) + 0.03f;
            d.mesh = hills ? plate : things[random() % things.size()], d.transform = Mat4::translation(at);
            moving.world.push_back(d);
        }
        DrawList list;
        list.build(s);
        Occluders o;
        o.build(s, list);
        for (int view = 0; view < (hills ? 60 : 12); ++view) {
            RenderParams p;
            p.width = 480, p.height = 270, p.minSize = 0, p.dynamic = &moving;
            p.eye = {number(-30, 30), number(-30, 30), number(-0.4f, 3)};
            if (hills) p.eye.z = height(p.eye.x, p.eye.y) + number(0.3f, 1.5f);
            p.view = viewFromAngles(p.eye, radians(number(0, 360)), radians(number(-20, 10)));
            RenderStats a, b;
            const Image whole = renderSoftware(s, p, &a);
            p.walls = &o, o.wake();
            const Image less = renderSoftware(s, p, &b);
            CHECK(whole.rgba == less.rgba);
            if (!hills) before += a.drawCalls, after += b.drawCalls;
        }
    }
    CHECK(after < before * 3 / 4);
}

TEST(the_quicker_way_with_walls_is_found_by_trying) {
    const auto run = [](WallSwitch& w, float with, float without, float gpu, int frames) {
        int on = 0;
        for (int i = 0; i < frames; ++i) on += w.on(), w.add(w.on() ? with : without, gpu, 1 / 60.0f);
        return on;
    };
    WallSwitch w;
    CHECK(run(w, 10, 5, 10, 600) == 600);  // in time: nothing is tried
    CHECK(run(w, 20, 17, 25, 600) == 600);  // the GPU is late as well
    WallSwitch dear, cheap;
    run(dear, 20, 17, 5, 240);
    CHECK(!dear.trying() && !dear.on());
    run(cheap, 20, 24, 5, 240);
    CHECK(!cheap.trying() && cheap.on());
    run(dear, 20, 17, 25, 60);  // now the GPU needs it
    CHECK(dear.on());
    // Later it is looked at again.
    WallSwitch later;
    run(later, 20, 17, 5, 240);
    CHECK(!later.on());
    run(later, 10, 9, 5, 1500);
    CHECK(later.on());
    later.add(NAN, NAN, NAN), later.add(20, NAN, 1);
    CHECK(later.on());
}
