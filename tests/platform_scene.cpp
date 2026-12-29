#include <algorithm>
#include <cstring>
#include <stdexcept>

#include "engine/core/camera.h"
#include "engine/render/preview/software_renderer.h"
#include "engine/scene/level_provider.h"
#include "engine/scene/test_level.h"
#include "tests/check.h"

using namespace rage;

static const Scene& level() {
    static const Scene s = makeTestLevel();
    return s;
}
static const TriangleBvh& world() {
    static const TriangleBvh b = [] {
        TriangleBvh w;
        w.build(level().collision.vertices, level().collision.indices);
        return w;
    }();
    return b;
}

struct Walker {
    CameraController c;
    float dt = 1 / 60.0f, maxJump = 0, deepest = 0;
    Walker(Vec3 feet, float yawDeg, float units = 1) {
        c.reset(feet, radians(yawDeg), 0, CameraTuning::forUnits(units));
    }
    void go(float seconds, float forward = 1, const TriangleBvh& w = world(), float right = 0) {
        MoveInput in;
        in.forward = forward, in.right = right;
        for (int i = 0; i < int(seconds / dt); ++i) {
            c.update(dt, in, &w);
            Contact k;
            if (deepestContact(w, c.tuning().capsule, c.feet(), 0, k)) deepest = std::max(deepest, k.depth);
        }
    }
};

TEST(test_level_is_valid_and_deterministic) {
    std::string e;
    CHECK(validate(level(), &e));
    if (!e.empty()) std::printf("%s\n", e.c_str());
    Scene again = makeTestLevel();
    CHECK(again.meshes.size() == level().meshes.size());
    for (size_t i = 0; i < again.meshes.size(); ++i)
        CHECK(!std::memcmp(again.meshes[i].vertices.data(), level().meshes[i].vertices.data(),
                           again.meshes[i].vertices.size() * sizeof(Vertex)));
    for (const Mesh& m : level().meshes)
        for (size_t i = 0; i < m.indices.size(); i += 3) {
            const Vertex &a = m.vertices[m.indices[i]], &b = m.vertices[m.indices[i + 1]], &c = m.vertices[m.indices[i + 2]];
            Vec3 n = cross(b.position - a.position, c.position - a.position);
            CHECK(dot(n, a.normal) > 0);  // winding agrees with normals
            CHECK_NEAR(length(a.normal), 1, 1e-4);
            const auto sways = [&](const Submesh& u) { return i >= u.firstIndex && i < u.firstIndex + u.indexCount && level().materials[u.material].sways > 0; };
            if (std::any_of(m.submeshes.begin(), m.submeshes.end(), sways)) continue;
            // Tangent frame agrees with the UVs.
            Vec2 du = b.uv - a.uv, dv = c.uv - a.uv;
            Vec3 e1 = b.position - a.position, e2 = c.position - a.position;
            float det = du.x * dv.y - du.y * dv.x;
            CHECK(det != 0);
            Vec3 dpdu = (e1 * dv.y - e2 * du.y) * (1 / det), dpdv = (e2 * du.x - e1 * dv.x) * (1 / det);
            Vec3 t{a.tangent.x, a.tangent.y, a.tangent.z};
            CHECK(dot(dpdu, t) > 0.9f * length(dpdu));
            CHECK(dot(dpdv, cross(a.normal, t) * a.tangent.w) > 0.9f * length(dpdv));
        }
}

TEST(validate_reports_each_kind_of_damage) {
    auto broken = [](auto&& damage) {
        Scene s = level();
        damage(s);
        std::string e;
        bool ok = validate(s, &e);
        return !ok && !e.empty();
    };
    CHECK(broken([](Scene& s) { s.meshes[0].indices[5] = 1u << 30; }));
    CHECK(broken([](Scene& s) { s.meshes[0].submeshes[0].material = 99; }));
    CHECK(broken([](Scene& s) { s.meshes[0].submeshes[0].indexCount += 1; }));
    CHECK(broken([](Scene& s) { s.meshes[0].submeshes.back().firstIndex = 0xfffffff0u; }));
    CHECK(broken([](Scene& s) { s.meshes[0].submeshes[0].bounds = Aabb(); }));
    CHECK(broken([](Scene& s) { s.materials[0].albedoTexture = 50; }));
    CHECK(broken([](Scene& s) { s.materials[0].virtualTexture = 7; }));
    CHECK(broken([](Scene& s) { s.textures[0].data.pop_back(); }));
    CHECK(broken([](Scene& s) { s.textures[0].mips[1].width = 7; }));
    CHECK(broken([](Scene& s) { s.textures[0].mips[0].offset = SIZE_MAX - 4; }));
    CHECK(broken([](Scene& s) { s.instances[0].mesh = 1000; }));
    CHECK(broken([](Scene& s) { s.instances[0].transform.m[3] = NAN; }));
    CHECK(broken([](Scene& s) { s.collision.indices[0] = 1u << 30; }));
    CHECK(broken([](Scene& s) { s.unitsPerMeter = 0; }));
}

TEST(textures_lay_out_and_decode) {
    Texture t;
    t.format = TextureFormat::BC3, t.width = 13, t.height = 5;
    CHECK(fullMipCount(13, 5) == 4);
    t.data.resize(layoutMips(t, 4));
    CHECK(t.mips[0].size == 4 * 2 * 16 && t.mips[3].width == 1 && t.mips[3].height == 1 && t.mips[3].size == 16);
    CHECK(decodeMip(t, 0).size() == 13 * 5 * 4);
    // Black and white average to mid grey in linear light, i.e. 188 in sRGB.
    Texture g = makeTextureRGBA8("g", 2, 1, {0, 0, 0, 255, 255, 255, 255, 255});
    CHECK(g.mips.size() == 2);
    CHECK_NEAR(g.data[g.mips[1].offset], 188, 1);
}

TEST(level_registry_guards_against_bad_readers) {
    struct Bad : LevelProvider {
        std::vector<LevelInfo> list(const std::string&, std::string*) override { return {{"throw", "A"}, {"bad", "B"}, {"good", "C"}}; }
        bool load(const std::string&, const std::string& id, const LoadOptions&, Scene& out, std::string&) override {
            if (id == "throw") throw std::runtime_error("damaged file");
            out = level();
            for (auto& m : out.meshes)
                for (auto& u : m.submeshes) u.bounds = Aabb();  // finalize() must restore these
            if (id == "bad") out.meshes[0].indices[0] = 1u << 30;
            return true;
        }
    };
    LevelRegistry r;
    r.add(std::make_unique<Bad>());
    auto l = r.list("x");
    CHECK(l.size() == 3);
    Scene s;
    std::string e;
    CHECK(!LevelRegistry::load(l[0], "x", {}, s, e) && e == "damaged file");
    CHECK(!LevelRegistry::load(l[1], "x", {}, s, e) && !e.empty());
    e.clear();
    CHECK(LevelRegistry::load(l[2], "x", {}, s, e) && e.empty());
}

TEST(walk_from_spawn_through_the_whole_level) {
    Walker w(level().spawn.position, 0);
    w.go(0.5f, 0);
    CHECK(w.c.grounded());
    CHECK_NEAR(w.c.feet().z, 0, 0.01);
    w.go(6);  // through the door, up eight steps, into room 2, stopped by its far wall or the glass
    CHECK(w.c.feet().x > 21);
    CHECK_NEAR(w.c.feet().z, 1.6, 0.02);
    CHECK(w.c.grounded());
    // To the north opening and down the ramp.
    Walker r({26, 5, 1.65f}, 90);
    r.go(1);
    CHECK(r.c.grounded());
    r.go(1.6f);
    CHECK(r.c.grounded());  // stays glued to the ramp instead of hopping
    CHECK(r.c.feet().z > 0.1f && r.c.feet().z < 1.5f);
    r.go(2);
    CHECK_NEAR(r.c.feet().z, 0, 0.02);
    CHECK(r.c.feet().y > 19);
    CHECK(w.deepest < 0.02f && r.deepest < 0.02f);
}

TEST(walking_speed_is_kept_on_stairs_and_ramps) {
    Walker flat({2, 5, 0.01f}, 0), stairs({13.2f, 5, 0.01f}, 0), ramp({26, 20, 0.01f}, -90);
    for (Walker* w : {&flat, &stairs, &ramp}) w->go(0.5f, 0);
    Vec3 a = flat.c.feet(), b = stairs.c.feet(), c = ramp.c.feet();
    for (Walker* w : {&flat, &stairs, &ramp}) w->go(1.5f);
    float d0 = flat.c.feet().x - a.x, d1 = stairs.c.feet().x - b.x, d2 = c.y - ramp.c.feet().y;
    CHECK(d0 > 5);
    CHECK_NEAR(d1, d0, 0.15 * d0);
    CHECK_NEAR(d2, d0, 0.10 * d0);
    CHECK(ramp.c.feet().z > 0.5f);
}

TEST(steep_slope_and_walls_block) {
    Walker s({16.5f, 25, 0.01f}, 90);  // towards the 56 degree slope
    s.go(4);
    CHECK(s.c.feet().z < 0.3f);
    CHECK(s.c.feet().y < 28.3f);
    CHECK(s.c.grounded());
    MoveInput hop;  // sprinting and hopping must not get up there either
    hop.forward = 1, hop.fast = hop.jump = true;
    float highest = 0;
    for (int i = 0; i < 1200; ++i) s.c.update(1 / 60.0f, hop, &world()), highest = std::max(highest, s.c.feet().z);
    CHECK(highest < 1.6f);
    // Corner: pushing diagonally into two walls must not leak through or jitter.
    Walker k({2, 2, 0.01f}, 225);
    k.go(3);
    Vec3 p = k.c.feet();
    CHECK(p.x > 0.33f && p.y > 0.33f && p.x < 0.4f && p.y < 0.4f);
    k.go(1);
    CHECK(length(k.c.feet() - p) < 0.01f);
    // Glancing contact slides along the wall.
    Walker g({3, 1, 0.01f}, -30);
    g.go(1.5f);
    CHECK(g.c.feet().x > 6);
}

TEST(standing_still_does_not_creep) {
    Walker r({26, 14, 1.5f}, 0);
    r.go(1, 0);
    CHECK(r.c.grounded());
    Vec3 p = r.c.feet();
    r.go(10, 0);
    CHECK(length(r.c.feet() - p) < 0.002f);
}

TEST(jump_reaches_the_configured_height) {
    Walker j({2, 5, 0.01f}, 0);
    j.go(0.5f, 0);
    MoveInput in;
    in.jump = true;
    j.c.update(j.dt, in, &world());
    CHECK(!j.c.grounded());
    float top = 0;
    in.jump = false;
    for (int i = 0; i < 90; ++i) j.c.update(j.dt, in, &world()), top = std::max(top, j.c.feet().z);
    CHECK_NEAR(top, 0.9, 0.12);
    CHECK(j.c.grounded());
    CHECK_NEAR(j.c.feet().z, 0, 0.01);
}

TEST(long_random_walk_never_escapes) {
    // Every heading from many places, at low and high frame rates, with sprinting and jumps.
    const Vec3 starts[] = {{2, 5, 0.05f}, {16, 5, 1.2f}, {26, 7, 1.65f}, {26, 14, 1.2f}, {21, 20, 0.05f}, {33, 24, 0.05f}};
    unsigned seed = 1;
    auto rnd = [&] { return float((seed = seed * 1103515245u + 12345u) >> 16 & 0x7fff) / 32767.0f; };
    for (int run = 0; run < 24; ++run) {
        Walker w(starts[run % 6], rnd() * 360);
        float dt = run % 3 == 0 ? 1 / 20.0f : (run % 3 == 1 ? 1 / 60.0f : 1 / 120.0f);
        MoveInput in;
        in.forward = 1;
        for (float t = 0; t < 40; t += dt) {
            in.yaw = rnd() < 0.02f ? (rnd() - 0.5f) * 4 : 0;
            in.fast = rnd() < 0.5f;
            in.jump = rnd() < 0.03f;
            w.c.update(dt, in, &world());
            Vec3 f = w.c.feet();
            bool inside = f.x > -0.1f && f.x < 38.1f && f.y > -0.1f && f.y < 34.1f && f.z > -0.05f && f.z < 8;
            CHECK(inside);
            if (!inside) {
                std::printf("run %d t %.2f at %g %g %g\n", run, t, f.x, f.y, f.z);
                break;
            }
        }
    }
}

TEST(units_scale) {
    const float k = 39.37f;  // inches
    std::vector<Vec3> v = level().collision.vertices;
    for (Vec3& p : v) p = p * k;
    TriangleBvh w;
    w.build(v, level().collision.indices);
    Walker a(level().spawn.position, 0), b(level().spawn.position * k, 0, k);
    a.go(5);
    b.go(5, 1, w);
    CHECK_NEAR(b.c.feet().x / k, a.c.feet().x, 0.1);
    CHECK_NEAR(b.c.feet().z / k, a.c.feet().z, 0.03);
}

TEST(falling_out_of_the_world_respawns_and_flight_ignores_walls) {
    Walker f({100, 100, 0}, 0);
    f.c.reset(level().spawn.position, 0, 0, CameraTuning());
    f.c.setMode(CameraController::Mode::Fly);
    f.go(6);
    CHECK(f.c.feet().x > 44);
    CHECK_NEAR(f.c.feet().z, 0.05, 1e-3);
    f.c.setMode(CameraController::Mode::Walk);
    f.go(4, 0);
    CHECK_NEAR(f.c.feet().x, 2, 0.01);
    // No collision data at all: still able to move.
    CameraController c;
    c.reset({0, 0, 0}, 0, 0, CameraTuning());
    MoveInput in;
    in.forward = 1;
    for (int i = 0; i < 60; ++i) c.update(1 / 60.0f, in, nullptr);
    CHECK(c.feet().x > 3);
}

// ---- Software renderer ----------------------------------------------------------------------

static RenderParams viewFrom(Vec3 eye, float yawDeg, float pitchDeg, uint32_t w = 160, uint32_t h = 90) {
    RenderParams p;
    p.width = w, p.height = h;
    p.eye = eye;
    p.view = viewFromAngles(eye, radians(yawDeg), radians(pitchDeg));
    return p;
}

// One 2x2 quad facing the origin at x = 5, carrying a 2x2 texture: red green / blue white.
static Scene quadScene() {
    Scene s;
    s.textures.push_back(makeTextureRGBA8("t", 2, 2, {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255}));
    s.materials.emplace_back();
    s.materials[0].albedoTexture = 0;
    s.materials[0].unlit = true;
    Mesh m;
    const Vec3 p[4] = {{5, 1, -1}, {5, -1, -1}, {5, -1, 1}, {5, 1, 1}};
    const Vec2 uv[4] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
    for (int i = 0; i < 4; ++i) {
        Vertex v;
        v.position = p[i], v.normal = {-1, 0, 0}, v.uv = uv[i];
        m.vertices.push_back(v);
    }
    m.indices = {0, 1, 2, 0, 2, 3};
    m.submeshes.push_back({0, 6, 0, {}});
    s.meshes.push_back(m);
    s.instances.push_back({});
    finalize(s);
    return s;
}

TEST(software_orientation_culling_and_mirroring) {
    Scene s = quadScene();
    CHECK(validate(s));
    RenderParams p = viewFrom({0, 0, 0}, 0, 0, 200, 200);
    p.fovY = 2 * std::atan(1.1f / 5);
    Image i = renderSoftware(s, p);
    auto is = [&](const Image& im, int x, int y, int r, int g, int b) {
        const uint8_t* c = im.pixel(uint32_t(x), uint32_t(y));
        return std::abs(c[0] - r) < 40 && std::abs(c[1] - g) < 40 && std::abs(c[2] - b) < 40;
    };
    CHECK(is(i, 54, 54, 255, 0, 0));
    CHECK(is(i, 145, 54, 0, 255, 0));
    CHECK(is(i, 54, 145, 0, 0, 255));
    CHECK(is(i, 145, 145, 255, 255, 255));
    // Mirrored across y: still visible, swapped left to right.
    s.instances[0].transform = Mat4::scale({1, -1, 1});
    i = renderSoftware(s, p);
    CHECK(is(i, 54, 54, 0, 255, 0) && is(i, 145, 54, 255, 0, 0));
    // From behind it is culled unless two-sided.
    RenderParams back = viewFrom({10, 0, 0}, 180, 0, 200, 200);
    back.fovY = p.fovY;
    RenderStats st;
    s.instances[0].transform = Mat4();
    renderSoftware(s, back, &st);
    CHECK(st.trianglesDrawn == 0);
    s.materials[0].twoSided = true;
    renderSoftware(s, back, &st);
    CHECK(st.trianglesDrawn == 2);
}

TEST(software_picture_of_the_game_in_place_of_a_texture) {
    Scene s = quadScene();
    Texture& t = s.textures[0];
    t.data.assign(layoutMips(t, 1), 255);
    RenderParams p = viewFrom({0, 0, 0}, 0, 0, 200, 200);
    p.fovY = 2 * std::atan(1.1f / 5);
    DynamicFrame frame;
    p.dynamic = &frame;
    const auto green = [&] {
        const Image i = renderSoftware(s, p);
        const uint8_t* c = i.pixel(54, 54);
        return c[1] > 200 && c[0] < 40;
    };
    std::vector<uint8_t> px(16);
    for (size_t i = 0; i < 16; i += 4) px[i + 1] = px[i + 3] = 255;
    const auto fits = std::make_shared<const std::vector<uint8_t>>(px), large = std::make_shared<const std::vector<uint8_t>>(64);
    CHECK(!green());
    frame.pictures = {{0, 1, fits}};
    CHECK(green());
    // What does not fit is passed over.
    frame.pictures = {{5, 1, fits}, {0, 1, large}, {0, 1, nullptr}};
    CHECK(!green());
    frame.clear();
    CHECK(frame.pictures.empty());
}

TEST(software_depth_blend_and_near_clip) {
    Scene s = quadScene();
    s.materials[0].albedoTexture = kNone;
    s.materials[0].baseColor = {1, 0, 0, 1};
    Material blue;
    blue.unlit = true, blue.baseColor = {0, 0, 1, 1};
    s.materials.push_back(blue);
    s.meshes.push_back(s.meshes[0]);
    s.meshes[1].submeshes[0].material = 1;
    s.instances.push_back({1, Mat4::translation({-1, 0, 0})});  // nearer
    RenderParams p = viewFrom({0, 0, 0}, 0, 0, 64, 64);
    Image i = renderSoftware(s, p);
    CHECK(i.pixel(32, 32)[2] == 255 && i.pixel(32, 32)[0] == 0);
    s.materials[1].alphaMode = AlphaMode::Blend;
    s.materials[1].baseColor.w = 0.5f;
    i = renderSoftware(s, p);
    CHECK_NEAR(i.pixel(32, 32)[2], 128, 2);  // blending is done on colours as the screen gets them
    CHECK_NEAR(i.pixel(32, 32)[0], 128, 2);
    // Lie on the floor with geometry passing behind the eye: must fill the lower half cleanly.
    Scene f = quadScene();
    f.materials[0].albedoTexture = kNone;
    const Vec3 q[4] = {{-100, -100, -1}, {100, -100, -1}, {100, 100, -1}, {-100, 100, -1}};
    for (int k = 0; k < 4; ++k) f.meshes[0].vertices[k].position = q[k], f.meshes[0].vertices[k].normal = {0, 0, 1};
    f.meshes[0].submeshes[0].bounds = Aabb();
    finalize(f);
    i = renderSoftware(f, p);
    int white = 0;
    for (uint32_t y = 34; y < 64; ++y)
        for (uint32_t x = 0; x < 64; ++x) white += i.pixel(x, y)[0] == 255;
    CHECK(white == 30 * 64);
    CHECK(i.pixel(32, 10)[0] < 200);
}

TEST(culling_does_not_change_the_picture) {
    // The level against a copy whose bounds are too large to ever be culled.
    Scene big = level();
    for (Mesh& m : big.meshes)
        for (Submesh& u : m.submeshes) u.bounds.min = {-500, -500, -500}, u.bounds.max = {500, 500, 500};
    size_t saved = 0;
    for (float yaw = 0; yaw < 360; yaw += 45) {
        RenderParams p = viewFrom({21, 5, 3.3f}, yaw, -5);
        RenderStats a, b;
        Image x = renderSoftware(level(), p, &a), y = renderSoftware(big, p, &b);
        CHECK(x.rgba == y.rgba);
        saved += b.drawsVisible - a.drawsVisible;
    }
    CHECK(saved > 0);
}

TEST(level_has_no_holes_and_renders_the_same_on_any_thread_count) {
    // Inside the closed first room no ray may see the sky, so an unusual sky colour must not show.
    Scene s = level();
    s.environment.skyColor = {1, 0, 1};
    for (float yaw = 0; yaw < 360; yaw += 30)
        for (float pitch : {-60.0f, 0.0f, 60.0f}) {
            RenderParams p = viewFrom({3, 5, 1.65f}, yaw, pitch);
            Image i = renderSoftware(s, p);
            int holes = 0;
            for (size_t k = 0; k < i.rgba.size(); k += 4) holes += i.rgba[k] == 255 && i.rgba[k + 1] == 0 && i.rgba[k + 2] == 255;
            CHECK(holes == 0);
        }
    RenderParams p = viewFrom({22, 24, 1.7f}, -60, 0);
    p.threads = 1;
    Image a = renderSoftware(level(), p);
    p.threads = 7;
    CHECK(a.rgba == renderSoftware(level(), p).rgba);
}
