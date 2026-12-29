// Sprites, decals, water and the choice of resolution.
#include <algorithm>
#include <cmath>
#include <cstring>

#include "engine/render/effects.h"
#include "engine/render/frame_times.h"
#include "engine/render/particles.h"
#include "engine/render/preview/software_renderer.h"
#include "engine/render/resolution_scaler.h"
#include "engine/scene/test_level.h"
#include "tests/check.h"

using namespace rage;

namespace {

Scene wallScene() {  // a grey wall at x = 5 that faces the viewer at the origin
    Scene s;
    Material m;
    m.name = "wall", m.unlit = true, m.baseColor = {0.2f, 0.2f, 0.2f, 1};
    s.materials.push_back(m);
    Mesh mesh;
    mesh.name = "wall";
    for (int i = 0; i < 4; ++i) {
        Vertex v;
        v.position = {5, i & 1 ? -9.0f : 9.0f, i & 2 ? 9.0f : -9.0f};
        v.normal = {-1, 0, 0}, v.tangent = {0, -1, 0, 1};
        mesh.vertices.push_back(v);
    }
    mesh.indices = {0, 1, 2, 2, 1, 3};
    Submesh u;
    u.indexCount = 6;
    mesh.submeshes.push_back(u);
    s.meshes.push_back(mesh);
    s.instances.push_back({0, {}});
    finalize(s);
    return s;
}
RenderParams ahead() {
    RenderParams p;
    p.width = p.height = 64, p.threads = 1;
    p.view = viewFromAngles({0, 0, 0}, 0, 0);
    return p;
}
Sprite sprite(Vec3 at, Vec4 color, float glow = 0) {
    Sprite s;
    s.position = at, s.size = 1, s.color = color, s.glow = glow;
    s.rect = effectRect(EffectPicture::Soft);
    return s;
}
int red(const Image& i) { return i.pixel(32, 32)[0]; }

}  // namespace

TEST(effects_picture_is_sound) {
    const Texture t = effectPictures();
    CHECK(!t.mips.empty() && t.data.size() == t.mips.back().offset + t.mips.back().size);
    for (int i = 0; i < 16; ++i) {
        const Vec4 r = effectRect(EffectPicture(i));
        CHECK(r.x >= 0 && r.y >= 0 && r.x + r.z <= 1 && r.y + r.w <= 1);
    }
}

TEST(effects_come_and_go) {
    Effects e(1, 7);
    DynamicFrame f;
    e.muzzle({5, 0, 0}, {1, 0, 0});
    e.impact({6, 0, 0}, {-1, 0, 0});
    e.blood({6, 1, 0}, {-1, 0, 0});
    e.bloodMark({6, 1, 0}, {0, 0, 1}, 1);
    e.dust({6, 2, 0}, {0, 0, 1}, 1);
    e.explosion({8, 0, 0}, 2);
    e.draw(f);
    CHECK(f.sprites.size() > 10);
    for (const Sprite& s : f.sprites) CHECK(std::isfinite(s.position.x) && s.size > 0 && s.color.w >= 0);
    const int fire = e.startFire({3, 0, 0}, 0.5f);
    for (int i = 0; i < 60; ++i) e.update(1 / 60.0f);
    e.moveFire(fire, {4, 0, 0});
    e.stopFire(fire);
    for (int i = 0; i < 1200; ++i) e.update(1 / 60.0f);
    f.clear();
    CHECK(f.sprites.empty());
    e.draw(f);
    for (const Sprite& s : f.sprites) CHECK(lengthSq(s.normal) > 0);  // only marks stay
    for (int i = 0; i < 500; ++i) e.explosion({8, 0, 0}, 2), e.bloodMark({6, 1, 0}, {0, 0, 1}, 1);
    f.clear();
    e.draw(f);
    CHECK(f.sprites.size() <= 700);
    // Nonsense does no harm.
    e.stopFire(-5), e.stopFire(1000), e.moveFire(99, {}), e.update(-1), e.update(1e9f);
    e.clear();
    f.clear();
    e.draw(f);
    CHECK(f.sprites.empty());
}

TEST(sprites_blend_glow_and_hide) {
    const Scene s = wallScene();
    Image bare, with;
    RenderParams p = ahead();
    bare = renderSoftware(s, p);
    DynamicFrame f;
    p.dynamic = &f;
    const Vec4 c{0.5f, 0.5f, 0.5f, 1};
    f.sprites = {sprite({3, 0, 0}, c)};
    with = renderSoftware(s, p);
    CHECK(red(with) > red(bare) + 40);
    const int covers = red(with);
    f.sprites = {sprite({3, 0, 0}, c, 1)};  // adds
    with = renderSoftware(s, p);
    CHECK(red(with) > covers);
    f.sprites = {sprite({7, 0, 0}, c, 1), sprite({-3, 0, 0}, c, 1)};  // behind the wall, behind the viewer
    with = renderSoftware(s, p);
    CHECK(red(with) == red(bare));
    // The nearer one is drawn last whatever the order.
    f.sprites = {sprite({2, 0, 0}, {0, 0, 0, 1}), sprite({3, 0, 0}, {1, 1, 1, 1})};
    with = renderSoftware(s, p);
    CHECK(red(with) < red(bare) - 30);
    // A mark on the wall is not swallowed by it.
    Sprite mark = sprite({5, 0, 0}, {0, 0, 0, 1});
    mark.normal = {-1, 0, 0};
    f.sprites = {mark};
    with = renderSoftware(s, p);
    CHECK(red(with) < red(bare) - 30);
}

TEST(sprite_quads) {
    const RenderParams p = ahead();
    const Mat4 vp = perspectiveReversedInfinite(1, 1, 0.1f) * p.view;
    SpriteQuads q;
    std::vector<Sprite> in = {sprite({3, 0, 0}, {1, 1, 1, 1}), sprite({4, 0, 0}, {1, 1, 1, 0}), sprite({3, 0, 0}, {1, 1, 1, 1})};
    in[2].normal = {-1, 0, 0};
    in[0].material = 12345;  // not there
    buildSprites(in, {}, p.view, vp, {0, 0, 0}, 0.1f, q);
    size_t quads = 0;
    for (const auto* list : {&q.decals, &q.sprites})
        for (const SpriteBatch& b : *list) {
            CHECK((size_t(b.first) + b.count) * 4 <= q.vertices.size());
            quads += b.count;
        }
    CHECK(quads * 4 == q.vertices.size() && q.decals.size() == 1);
    buildSprites({}, {}, p.view, vp, {0, 0, 0}, 0.1f, q);
    CHECK(q.vertices.empty() && q.decals.empty() && q.sprites.empty());
}

TEST(smoke_fades_where_it_meets_a_wall) {
    std::vector<Material> materials(2);
    materials[0].albedoTexture = materials[1].albedoTexture = 0, materials[0].softDepth = 64;
    const Mat4 view = viewFromAngles({0, 0, 0}, 0, 0), vp = perspectiveReversedInfinite(radians(65), 1, 0.1f) * view;
    std::vector<Sprite> in(5);
    for (Sprite& s : in) s.size = 20, s.material = 0;
    for (size_t i = 0; i < in.size(); ++i) in[i].position = {100 - float(i) * 10, 0, 0};  // the farthest comes first
    in[0].soft = in[1].soft = 25, in[3].material = 1, in[4].size = 2;
    SpriteQuads out;
    RenderQuality q;
    buildSprites(in, materials, view, vp, {0, 0, 0}, 0.1f, out, q);
    CHECK(out.sprites.size() == 4 && out.sprites[0].count == 2 && out.sprites[0].softDepth == 25);
    CHECK(out.sprites[1].softDepth > 0 && out.sprites[1].softDepth < 64 && out.sprites[2].softDepth == 0 && out.sprites[3].softDepth == 0);
    buildSprites(in, materials, view, vp, {0, 0, 0}, 0.1f, out, q.spared(true));
    for (const SpriteBatch& b : out.sprites) CHECK(b.softDepth == 0);
}

TEST(water_moves_and_mirrors) {
    Material m;
    m.water = 2, m.baseColor = {0.1f, 0.1f, 0.05f, 0.6f}, m.reflection = {0.4f, 0.5f, 0.6f};
    Environment env;
    env.sunColor = {0, 0, 0};
    const Vec4 below = shadeWater(m, env, {0, 0, 0}, {0, 0, 3}, 0), flat = shadeWater(m, env, {30, 0, 0}, {0, 0, 1}, 0);
    CHECK(flat.z > below.z && flat.w > below.w && below.w >= 0.6f);
    float least = 9, most = 0;
    for (int i = 0; i < 50; ++i) {
        const Vec4 c = shadeWater(m, env, {4, 0, 0}, {0, 0, 1}, float(i) * 0.1f);
        CHECK(std::isfinite(c.x) && c.w <= 1);
        least = std::min(least, c.z), most = std::max(most, c.z);
    }
    CHECK(most > least + 0.01f);
    CHECK(std::isfinite(shadeWater(m, env, {1, 2, 3}, {1, 2, 3}, 5).x));  // the eye in the surface
    // With a picture of what is around it: red towards +x, green towards -x.
    Surroundings s;
    s.size = s.mips = 1, s.first = 2;
    for (int face = 0; face < 6; ++face)
        for (int k = 0; k < 4; ++k) s.rgba.push_back(k == 3 || k == (face == 0 ? 0 : face == 1 ? 1 : 2) ? 255 : 0);
    env.around.push_back(s);
    CHECK(shadeWater(m, env, {30, 0, 0}, {0, 0, 1}, 0).y == flat.y);  // the material has to say so
    m.waterAround = 0;
    const Vec4 red = shadeWater(m, env, {30, 0, 0}, {0, 0, 1}, 0), green = shadeWater(m, env, {-30, 0, 0}, {0, 0, 1}, 0);
    CHECK(red.x > 2 * red.y && green.y > 2 * green.x);
    CHECK(shadeWater(m, env, {30, 0, 0}, {0, 0, 1}, 0, {}, false).y == flat.y);
    m.waterAround = 7;  // a damaged one
    CHECK(shadeWater(m, env, {30, 0, 0}, {0, 0, 1}, 0).y == flat.y);
}

TEST(water_does_not_jump_when_the_time_begins_again) {
    CHECK(pictureTime(5) == 5 && pictureTime(kPictureSeconds) == 0 && pictureTime(36000.25) == 0.25f);
    Material m;
    m.water = 2, m.baseColor = {0.1f, 0.1f, 0.05f, 0.6f}, m.reflection = {0.4f, 0.5f, 0.6f};
    Environment env;
    WaterPlace textured;
    textured.churns = 0.3f, textured.foam = 1;
    textured.texture = [](Vec2 uv, Vec2) {  // repeats after 1
        const float a = std::sin(uv.x * 2 * kPi), b = std::cos(uv.y * 2 * kPi);
        return Vec4{0.5f + 0.3f * a, 0.5f + 0.3f * b, 0.5f + 0.4f * a * b, 0.5f + 0.3f * b};
    };
    // One step over the end is not more than any other one.
    for (const WaterPlace& p : {WaterPlace(), textured})
        for (int i = 0; i < 40; ++i) {
            const Vec3 at{float(i) * 0.37f, float(i) * 0.11f, 0};
            const Vec4 before = shadeWater(m, env, at, {0, 0, 1}, float(kPictureSeconds), p), after = shadeWater(m, env, at, {0, 0, 1}, 0, p);
            CHECK_NEAR(before.x, after.x, 2e-3f); CHECK_NEAR(before.z, after.z, 2e-3f); CHECK_NEAR(before.w, after.w, 2e-3f);
        }
}

TEST(water_shows_foam_and_rings_where_they_are) {
    Material m;
    m.water = 100, m.baseColor = {0.05f, 0.05f, 0.05f, 0.7f}, m.reflection = {0.4f, 0.4f, 0.4f};
    Environment env;
    env.sunColor = {0, 0, 0};
    WaterPlace p;
    p.texture = [](Vec2, Vec2) { return Vec4{0.5f, 0.5f, 1, 0.5f}; };  // flat, and foam everywhere
    const auto at = [&](float x) { return shadeWater(m, env, {x, 0, 0}, {0, -200, 100}, 0, p); };
    const Vec4 plain = at(50);
    p.foam = 1;
    CHECK(at(50).y > plain.y + 0.1f && at(50).w > plain.w);
    // Each picture where the material says: over the mesh, and drifting by.
    std::vector<Vec4> asked;
    p.uv = {0.5f, 0.25f}, m.waterWaves[0] = {5, 1, -0.05f, 0.01f}, m.waterWaves[2] = {0.5f, 2, 0, 0.25f};
    p.texture = [&](Vec2 uv, Vec2 repeats) { return asked.push_back({uv.x, uv.y, repeats.x, repeats.y}), Vec4{0.5f, 0.5f, 1, 0.5f}; };
    shadeWater(m, env, {900, 70, 0}, {0, -200, 100}, 2, p);
    CHECK(asked.size() == 3);
    CHECK_NEAR(asked[0].x, 2.4f, 1e-4f); CHECK_NEAR(asked[0].y, 0.27f, 1e-4f); CHECK(asked[0].z == 5 && asked[0].w == 1);
    CHECK_NEAR(asked[2].x, 0.25f, 1e-4f); CHECK_NEAR(asked[2].y, 1.0f, 1e-4f);
    p.foam = 0, p.covers = 0;
    CHECK(at(50).w == 0);
    p.covers = 1;
    const Vec4 ring{0, 0, 50, 1};
    p.rings = &ring, p.ringCount = 1;
    float most = 0;
    for (float x = 40; x < 60; x += 1) most = std::max(most, std::fabs(at(x).y - shadeWater(m, env, {x, 0, 0}, {0, -200, 100}, 0).y));
    CHECK(most > 0.01f);
    CHECK_NEAR(at(200).y, shadeWater(m, env, {200, 0, 0}, {0, -200, 100}, 0, {0, 0, 1, nullptr, 0, {}, p.texture}).y, 1e-5);
    CHECK(std::isfinite(at(0).x));
}

TEST(sprites_cover_only_so_much) {
    const Vec3 eye{0, 0, 60}, ahead{1, 0, 0};
    const auto cloud = [&](float size, float away) {
        std::vector<Sprite> all(12);
        for (size_t i = 0; i < all.size(); ++i) all[i].position = eye + Vec3{away, float(i) * 2 - 12, 0}, all[i].size = size;
        return all;
    };
    std::vector<Sprite> s = cloud(80, 100), few = cloud(4, 100), mark = cloud(500, 100), none;
    CHECK(limitCover(s, 0, eye, ahead, radians(60), 100) > 2.5f && s[0].size == 80);
    const float now = limitCover(s, 0, eye, ahead, radians(60), 1.5f);
    CHECK(now > 1.2f && now < 1.65f && s[0].size < 70 && s[0].size > 30);
    CHECK(limitCover(few, 0, eye, ahead, radians(60), 0.001f) > 0 && few[0].size == 4);
    for (Sprite& m : mark) m.normal = {0, 0, 1};
    CHECK(limitCover(mark, 0, eye, ahead, radians(60), 1) == 0 && mark[0].size == 500);
    CHECK(limitCover(none, 0, eye, ahead, radians(60), 1) == 0);
    // What is larger than the picture is not drawn, and must not come back by being made smaller.
    s = cloud(5000, 30);
    CHECK(limitCover(s, 0, eye, ahead, radians(60), 2) == 0 && s[0].size == 5000);
}

TEST(frame_times_are_summed_up) {
    FrameTimes t;
    CHECK(t.take().count == 0 && t.take().mean == 0);
    for (double ms : {4.0, 8.0, 30.0, -1.0, std::nan("")}) t.add(ms);
    const FrameTimes::Result r = t.take();
    CHECK(r.count == 3 && r.worst == 30);
    CHECK_NEAR(r.mean, 14, 1e-9);
    CHECK(t.take().worst == 0);
}

TEST(extra_effects_go_first_and_come_back_late) {
    ExtraEffects x;
    const auto run = [&](float seconds, float gpu, bool warm) {
        int changes = 0;
        for (float t = 0; t < seconds; t += 1 / 60.0f) changes += x.add(gpu, 16, false, false, warm, 1 / 60.0f);
        return changes;
    };
    CHECK(run(10, 8, false) == 0 && x.on());
    CHECK(run(1, 20, false) == 1 && !x.on());
    CHECK(run(50, 8, false) == 0 && !x.on());
    CHECK(run(20, 8, false) == 1 && x.on());
    // Hot at once: off at once, and twice the wait.
    CHECK(run(0.1f, 8, true) == 1 && !x.on());
    CHECK(run(100, 8, false) == 0);
    CHECK(run(30, 8, false) == 1 && x.on());
    // They lasted this time.
    CHECK(run(100, 8, false) == 0 && run(1, 8, true) == 1 && run(65, 8, false) == 1);
    CHECK(x.add(8, 16, true, false, false, 1 / 60.0f) && !x.on());
    // A little behind is not enough for the rest. Hot for long is, and all of it comes back together.
    for (int i = 0; i < 60 * 30; ++i) CHECK(!x.add(8, 16, true, false, false, 1 / 60.0f));
    CHECK(run(8, 8, true) == 0 && !x.least() && run(4, 8, true) == 1 && x.least() && !x.on());
    CHECK(run(50, 8, false) == 0 && x.least());
    CHECK(run(600, 8, false) == 1 && x.on() && !x.least());
    for (EffectLevel l : {EffectLevel::Low, EffectLevel::High}) {
        const RenderQuality q = RenderQuality::of(l), less = q.spared(true);
        CHECK(!less.glare && !less.thrown && !less.reflections && !less.softSmoke && less.shadows == q.shadows && q.spared(false).glare == (l == EffectLevel::High));
        const RenderQuality least = q.spared(true, true), low = RenderQuality::of(EffectLevel::Low);
        CHECK(!least.shadows && !least.glare && least.particles == low.particles && least.particleSize == low.particleSize && least.marks == low.marks && least.grading == q.grading);
    }
}

// They fade out and in.
TEST(extra_effects_do_not_jump) {
    ExtraEffects x;
    CHECK(x.share() == 1 && !x.fading());
    float before = 1;
    const auto step = [&](bool warm) {
        x.add(8, 16, false, false, warm, 1 / 60.0f);
        CHECK(std::fabs(x.share() - before) < 0.04f && x.share() >= 0 && x.share() <= 1);
        before = x.share();
    };
    step(true);
    CHECK(!x.on() && x.fading() && x.share() > 0.9f && x.mayHelp(17, 16) && !x.mayHelp(30, 16));
    for (int i = 0; i < 40; ++i) step(true);
    CHECK(x.share() == 0 && !x.fading() && !x.mayHelp(17, 16));
    for (int i = 0; i < 60 * 300 && !x.on(); ++i) step(false);
    CHECK(x.on() && x.fading());
    for (int i = 0; i < 40; ++i) step(false);
    CHECK(x.share() == 1 && !x.fading());
}

// At the end of the way there is nothing left that would go at a stroke, and half way it is half of it.
TEST(fading_extra_effects_end_where_they_are_off) {
    Scene s = makeTestLevel();
    const auto look = [&](Vec3 eye, float yaw, float pitch, float extras, bool off) {
        RenderParams p;
        p.width = 160, p.height = 90, p.threads = 2, p.eye = eye, p.view = viewFromAngles(eye, radians(yaw), radians(pitch)), p.nearPlane = 0.05f;
        p.quality = p.quality.spared(off), p.quality.extras = extras;
        return renderSoftware(s, p);
    };
    const auto apart = [](const Image& a, const Image& b) {
        double sum = 0;
        for (size_t i = 0; i < a.rgba.size(); ++i) sum += std::abs(int(a.rgba[i]) - int(b.rgba[i]));
        return sum / double(a.rgba.size());
    };
    struct { Vec3 at; float yaw, pitch; } const views[] = {{{9.5f, 6.5f, 1.7f}, 80, -8}, {{2, 5, 1.65f}, 0, 0}};  // what reflects, and lamps
    for (const auto& v : views) {
        const Image all = look(v.at, v.yaw, v.pitch, 1, false), half = look(v.at, v.yaw, v.pitch, 0.5f, false), none = look(v.at, v.yaw, v.pitch, 0, false), off = look(v.at, v.yaw, v.pitch, 1, true);
        // Bumps in the light of what reflects are drawn along with that, and go with it.
        CHECK(apart(all, off) > 5 && apart(none, off) < 0.05 * apart(all, off));
        CHECK(apart(half, off) > 0.3 * apart(all, off) && apart(half, off) < 0.8 * apart(all, off));
    }
}

// Both as the app uses them, on a device that gets hot, is made slower by that, and cools down again.
TEST(a_hot_device_gives_up_effects_before_sharpness_and_gets_both_back) {
    constexpr float kFrame = 1 / 60.0f, kBudget = 1000 * kFrame, kExtras = 1.15f;  // what they cost, about
    ExtraEffects extras;
    ResolutionScaler size(kBudget);
    int changes = 0, late = 0;
    const auto play = [&](float seconds, float gpu, bool hot) {
        changes = late = 0;
        for (float t = 0; t < seconds; t += kFrame) {
            const float ms = gpu * size.scale() * size.scale() * (1 + (kExtras - 1) * (extras.share() > 0 ? 1 : 0));  // they cost all of it until they are gone
            late += ms > kBudget;
            changes += extras.add(ms, kBudget, size.behind(), size.farBehind(), hot, kFrame);
            changes += !extras.mayHelp(ms, kBudget) && size.add(ms, kFrame);
        }
    };
    play(120, 12, false);
    CHECK(changes == 0 && extras.on() && size.scale() == 1);
    // A little too slow: without them it is fast enough, and as sharp as before.
    play(10, 15, false);
    CHECK(changes == 1 && !extras.on() && size.scale() == 1);
    // Hot, and half as fast: smaller within a second or two, then quiet.
    play(300, 30, true);
    CHECK(!extras.on() && extras.least() && size.scale() < 1 && late < 120 && changes <= 5);
    play(300, 30, true);
    CHECK(late == 0 && changes == 0);
    // Cool again: sharp first, then the effects, and they stay.
    play(40, 12, false);
    CHECK(size.scale() == 1 && !extras.on());
    play(400, 12, false);
    CHECK(size.scale() == 1 && extras.on() && !extras.least());
    play(300, 12, false);
    CHECK(changes == 0);
}

TEST(resolution_follows_the_gpu) {
    ResolutionScaler r(16);
    auto run = [&](float fullMs, float seconds) {  // the time goes with the number of pixels
        int changes = 0;
        for (float t = 0; t < seconds; t += 1 / 60.0f) changes += r.add(fullMs * r.scale() * r.scale(), 1 / 60.0f);
        return changes;
    };
    run(10, 20);
    CHECK(r.scale() == 1 && r.effectShare() == 1);
    CHECK(run(24, 3) > 0);
    CHECK(24 * r.scale() * r.scale() < 16);
    const float held = r.scale();
    CHECK(run(24, 60) <= 2 && r.scale() == held);
    run(200, 5);
    CHECK(r.scale() == 0.5f && r.effectShare() > 0.3f && r.effectShare() < 0.5f);
    CHECK(RenderQuality().with(r.effectShare()).particles < RenderQuality().particles && RenderQuality().with(1).particles == RenderQuality().particles && RenderQuality().with(NAN).particles == 0);
    run(8, 60);
    CHECK(r.scale() == 1);
    // One slow frame is no reason.
    r.add(150, 1 / 60.0f);
    run(8, 1);
    CHECK(r.scale() == 1);
    // On the edge between two sizes it does not go back and forth all the time.
    CHECK(run(18.5f, 120) < 12);
    CHECK(!r.add(0, 0.1f) && !r.add(NAN, 0.1f) && !r.add(5, 0));
}

// The made-up blood only darkens what it lies on, and blasts and broken things are there.
TEST(made_up_blasts_are_drawn) {
    Scene s = makeTestLevel();
    const MadeUpBlasts b = showBlasts(s);
    std::string error;
    CHECK(validate(s, &error));
    CHECK(b.crate != kNone && s.materials[b.blood].filter && !s.materials[b.fire].filter);
    DynamicFrame f, none;
    showBlasts(none, MadeUpBlasts());
    CHECK(none.sprites.empty() && none.world.empty());
    showBlasts(f, b);
    CHECK(f.sprites.size() > 100 && f.world.size() == 15);
    RenderParams rp;
    rp.width = 96, rp.height = 54;
    rp.eye = {4.5f, 4.4f, 1.7f};
    rp.view = viewFromAngles(rp.eye, kPi, radians(-14));
    const Image before = renderSoftware(s, rp);
    rp.dynamic = &f;
    const Image after = renderSoftware(s, rp);
    int darker = 0, brighter = 0;
    for (size_t i = 0; i < before.rgba.size(); ++i) darker += after.rgba[i] + 8 < before.rgba[i], brighter += after.rgba[i] > before.rgba[i] + 8;
    CHECK(darker > 200 && brighter == 0);
}
