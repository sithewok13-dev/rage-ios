// Fog, grading, the light around a place, and particles.
#include <algorithm>
#include <cmath>

#include "engine/render/draw_list.h"
#include "engine/scene/test_level.h"
#include "engine/render/shine.h"
#include "engine/render/effects.h"
#include "engine/render/glare.h"
#include "engine/render/look.h"
#include "engine/render/particles.h"
#include "engine/render/preview/flash_meter.h"
#include "engine/render/preview/flicker_meter.h"
#include "engine/render/preview/software_renderer.h"
#include "engine/render/thrown.h"
#include "engine/scene/light_field.h"
#include "tests/check.h"

using namespace rage;

namespace {

bool near(Vec3 a, Vec3 b, float e = 1e-4f) { return length(a - b) < e; }

void card(Scene& s, Vec3 at, float half, uint32_t material) {  // faces the origin, at +x of it
    Mesh m;
    m.name = "card";
    for (int i = 0; i < 4; ++i) {
        Vertex v;
        v.position = at + Vec3{0, i & 1 ? -half : half, i & 2 ? half : -half};
        v.normal = {-1, 0, 0}, v.tangent = {0, -1, 0, 1}, v.uv = {float(i & 1), 1 - float(i >> 1)};
        m.vertices.push_back(v);
    }
    m.indices = {0, 1, 2, 2, 1, 3};
    Submesh u;
    u.indexCount = 6, u.material = material;
    m.submeshes.push_back(u);
    s.meshes.push_back(m);
    s.instances.push_back({uint32_t(s.meshes.size() - 1), Mat4()});
}

Scene cards(bool unlit, Vec4 color = {1, 1, 1, 1}) {
    Scene s;
    Material m;
    m.name = "card", m.unlit = unlit, m.baseColor = color;
    s.materials.push_back(m);
    card(s, {10, 0, 0}, 20, 0);
    std::string error;
    finalize(s);
    CHECK(validate(s, &error));
    return s;
}

RenderParams ahead() {
    RenderParams p;
    p.width = p.height = 32, p.threads = 1;
    p.view = viewFromAngles({0, 0, 0}, 0, 0);
    return p;
}

}  // namespace

TEST(leaves_have_clean_edges_near_by) {
    CHECK(edgeSteepness(3) == 1 && edgeSteepness(0) == 1 && edgeSteepness(-1) == 1);  // far away nothing changes
    CHECK_NEAR(edgeSteepness(-4), 8, 1e-4f);
    CHECK(edgeSteepness(-40) == 64);
}

TEST(grading_without_settings_changes_nothing) {
    const GradingTerms g = gradingTerms(Grading());
    for (float v : {0.0f, 0.2f, 0.5f, 0.9f, 1.0f}) CHECK(near(applyGrading({v, v * 0.5f, 1 - v}, g), {v, v * 0.5f, 1 - v}));
}

TEST(grading_steps) {
    Grading g;
    g.desaturate = 1;
    const Vec3 gray = applyGrading({1, 0, 0}, gradingTerms(g));
    CHECK_NEAR(gray.x, gray.y, 1e-5f);
    CHECK_NEAR(gray.x, 0.33f, 1e-3f);
    g = Grading(), g.dodge = {0.5f, 0, 0};
    CHECK(near(applyGrading({0.25f, 0.25f, 0.25f}, gradingTerms(g)), {0.5f, 0.25f, 0.25f}));
    g = Grading(), g.burn = {0.5f, 1, 1};
    CHECK(near(applyGrading({0.75f, 0.75f, 0.75f}, gradingTerms(g)), {0.5f, 0.75f, 0.75f}));
    // What burn pushes below black keeps a trace of its drawing; black stays black.
    CHECK_NEAR(applyGrading({0, 0, 0}, gradingTerms(g)).x, 0, 1e-5f);
    for (float v = 0.05f; v < 0.8f; v += 0.05f) CHECK(applyGrading({v, v, v}, gradingTerms(g)).x > applyGrading({v - 0.05f, 0, 0}, gradingTerms(g)).x + 0.0005f);
    CHECK(applyGrading({0.3f, 0, 0}, gradingTerms(g)).x < 0.1f);
    g = Grading(), g.screen = {0.5f, 0, 0}, g.multiply = {1, 0.5f, 1}, g.brightness = 0.5f;
    CHECK(near(applyGrading({0.5f, 0.5f, 0.5f}, gradingTerms(g)), {0.375f, 0.125f, 0.25f}));
    // Levels screen by what they do not burn: together that is nothing, and above all no flat shadows.
    g = Grading(), g.burn = {0.6f, 0.7f, 1}, g.screen = {0.4f, 0.3f, 0};
    for (float v : {0.0f, 0.1f, 0.3f, 1.0f}) CHECK(near(applyGrading({v, v, v}, gradingTerms(g)), {v, v, v}));
    g = Grading(), g.midtone = {100, 0, -100};
    const Vec3 c = applyGrading({0.5f, 0.5f, 0.5f}, gradingTerms(g));
    CHECK(c.x > 0.55f && c.y == 0.5f && c.z < 0.45f);
    CHECK(near(applyGrading({0, 1, 0}, gradingTerms(g)), {0, 1, 0}));  // black and white stay
    // Nothing leaves the range.
    g.shadow = g.midtone = g.highlight = {100, -100, 100}, g.dodge = {1, 1, 1}, g.burn = {}, g.brightness = 3;
    {
        // Dodge does not cut bright colours off, and leaves the others as they are.
        Grading d;
        d.dodge = {0.3f, 0, 0};
        const GradingTerms bent = gradingTerms(d, 0.9f), none = gradingTerms(d, 0.6f);
        const float x = applyGrading({0.8f, 0.8f, 0.8f}, bent).x, y = applyGrading({0.85f, 0.85f, 0.85f}, bent).x;
        CHECK(x > 0.9f && y > x + 0.01f && y < 1);
        CHECK_NEAR(applyGrading({0.9f, 0.9f, 0.9f}, bent).x, 1, 1e-4);
        CHECK_NEAR(applyGrading({0.9f, 0.9f, 0.9f}, bent).y, 0.9f, 1e-4);
        CHECK_NEAR(applyGrading({0.4f, 0.4f, 0.4f}, bent).x, 0.4f / 0.7f, 1e-4);
        // Nor do exposure and brightness, and white stays white.
        Look strong;
        strong.exposure = 1.9f, strong.grading.brightness = 1.25f;
        const FinishTerms f = finishTerms(strong, {});
        float before = 0;
        for (float v : {0.2f, 0.4f, 0.6f, 0.8f, 1.0f}) {
            const float now = finishColor({v, v, v}, 1, 0, true, f).x;
            CHECK(now > before + 0.001f && now <= 1);
            before = now;
        }
        CHECK_NEAR(before, 1, 1e-3);
        CHECK_NEAR(finishColor({0.2f, 0.2f, 0.2f}, 1, 0, true, f).x, 0.2f * 1.9f * 1.25f, 1e-3);
        // Of a level that makes all of it nearly twice as bright, what lies in the sun keeps its drawing.
        Look desert;
        desert.exposure = 1.25f, desert.grading.dodge = {0.27f, 0.25f, 0.22f};
        const FinishTerms sun = finishTerms(desert, {});
        CHECK(finishColor({0.84f, 0.84f, 0.84f}, 1, 0, true, sun).x - finishColor({0.74f, 0.74f, 0.74f}, 1, 0, true, sun).x > 0.02f);
        CHECK(sun.grading.from < 0.7f && gradingTerms(Grading(), 1.2f).from == kBendFrom && finishTerms(Look(), {}).grading.from == kBendFrom);
        CHECK(finishTerms(Look(), {}).bend == 0 && lengthSq(finishTerms(Look(), {}).grading.bendGain) == 0);
        CHECK(lengthSq(none.bend) == 0 && applyGrading({0.9f, 0.9f, 0.9f}, none).x == 1);
    }
    const Vec3 wild = applyGrading({7, -3, 0.5f}, gradingTerms(g));
    for (int i = 0; i < 3; ++i) CHECK(wild[i] >= 0 && wild[i] <= 1);
}

TEST(brightness_lifts_the_dark_end_most) {
    CHECK(liftOf(1) == 1 && liftOf(0) == 1 && liftOf(-3) == 1 && liftOf(9) == liftOf(kBrightest) && liftOf(0.1f) == liftOf(kDimmest));
    Look l;
    l.exposure = 1.3f, l.fogDensity = 0.001f, l.fogColor = {0.2f, 0.3f, 0.4f}, l.grading.dodge = {0.2f, 0.1f, 0}, l.grading.burn = {0.9f, 0.95f, 1};
    const auto with = [&](float brightness, bool graded) {
        RenderQuality q;
        q.brightness = brightness, q.grading = graded;
        return finishTerms(l, q);
    };
    for (bool graded : {true, false}) {
        const FinishTerms usual = with(1, graded), more = with(1.5f, graded), less = with(0.7f, graded);
        float a = -1, b = -1;
        for (float v = 0; v <= 1; v += 0.05f)
            for (float glow : {0.0f, 1.0f}) {
                const Vec3 c{v, v, v}, now = finishColor(c, 50, glow, false, usual), up = finishColor(c, 50, glow, false, more), down = finishColor(c, 50, glow, false, less);
                for (int i = 0; i < 3; ++i) CHECK(up[i] >= 0 && up[i] <= 1 && down[i] >= 0 && down[i] <= 1);
                if (glow > 0) continue;
                for (int i = 0; i < 3; ++i) CHECK(up[i] >= now[i] && down[i] <= now[i]);
                CHECK(up.x >= a && down.x >= b);
                a = up.x, b = down.x;
            }
        // Light of which there is none adds nothing.
        for (const FinishTerms* f : {&more, &less}) CHECK(near(finishColor({}, 50, 1, false, *f), finishColor({}, 50, 1, false, usual), 1e-3f));
    }
    const float up = liftOf(1.5f), down = liftOf(0.7f);
    CHECK_NEAR(lifted({0.25f, 0, 1}, up).x, std::pow(0.25f, 1 / 1.5f), 1e-4);
    CHECK_NEAR(lifted({0.25f, 0, 1}, down).x, std::pow(0.25f, 1 / 0.7f), 1e-4);
    CHECK(lifted({0, 0, 1}, up).x == 0 && lifted({0, 0, 1}, up).z == 1 && lifted({0, 0, 1}, down).z == 1);
    CHECK(lifted({0.05f, 0.9f, 0}, up).x / 0.05f > 1.7f && lifted({0.05f, 0.9f, 0}, up).y / 0.9f < 1.1f);
    // Not where the device decides: as warm as it may be, what the player chose stays.
    RenderQuality q;
    q.brightness = 1.3f;
    CHECK(q.spared(true, true).with(0.5f).brightness == 1.3f);
}

TEST(what_only_adds_light_brings_neither_fog_nor_grey) {
    Look l;
    l.fogDensity = 0.01f, l.fogColor = {0.5f, 0.6f, 0.7f}, l.grading.screen = {0.3f, 0.3f, 0.3f};
    const FinishTerms f = finishTerms(l, RenderQuality());
    CHECK(near(finishColor({}, 500, 1, false, f), {}, 1e-3f));
    CHECK(finishColor({}, 500, 0, false, f).x > 0.3f);
    CHECK_NEAR(fogLeft(l, 100), 0.5f, 1e-4f);
    CHECK(fogLeft(l, -5) == 1);
}

TEST(fog_colours_the_distance_but_not_the_sky) {
    Scene s = cards(true, {0, 0, 0, 1});
    s.environment.look.fogDensity = 0.1f, s.environment.look.fogColor = {1, 0.5f, 0};
    const Image fog = renderSoftware(s, ahead());
    CHECK_NEAR(fog.pixel(16, 16)[0], 128, 2);
    CHECK_NEAR(fog.pixel(16, 16)[1], 64, 2);
    s.materials[0].sky = true;
    CHECK(renderSoftware(s, ahead()).pixel(16, 16)[0] == 0);
    s.materials[0].sky = false;
    RenderParams p = ahead();
    p.quality.fog = false;
    CHECK(renderSoftware(s, p).pixel(16, 16)[0] == 0);
}

TEST(the_smallest_area_decides_and_changes_take_time) {
    Environment env;
    LookArea a;
    a.extent = {100, 100, 100}, a.look.exposure = 2, a.look.blendTime = 1;
    env.areas.push_back(a);
    a.extent = {10, 10, 10}, a.look.exposure = 3;
    const float turn = radians(45);
    a.axis[0] = {std::cos(turn), std::sin(turn), 0}, a.axis[1] = {-std::sin(turn), std::cos(turn), 0};
    env.areas.push_back(a);
    CHECK(areaAt(env, {200, 0, 0}) == nullptr);
    CHECK(areaAt(env, {50, 0, 0}) == &env.areas[0]);
    CHECK(areaAt(env, {13, 0, 0}) == &env.areas[1]);  // a corner of the turned box
    env.areas[1].there = false;
    CHECK(areaAt(env, {13, 0, 0}) == &env.areas[0]);
    DynamicFrame now;
    CHECK(areaAt(env, {13, 0, 0}, &now) == &env.areas[0]);
    now.areasThere = {0, 1};
    CHECK(areaAt(env, {13, 0, 0}, &now) == &env.areas[1] && areaAt(env, {50, 0, 0}, &now) == nullptr);
    env.areas[1].there = true;
    LookBlend b;
    CHECK(b.update(env, {200, 0, 0}, 5).exposure == 1);
    float last = 1;
    for (int i = 1; i <= 30; ++i) {
        const float e = b.update(env, {50, 0, 0}, 5 + float(i) / 30).exposure;
        CHECK(e >= last && e - last < 0.1f);
        last = e;
    }
    CHECK_NEAR(last, 2, 1e-3f);
    CHECK(b.update(env, {0, 0, 0}, 100).exposure == 3);  // after a pause it does not blend
    CHECK(b.update(env, {200, 0, 0}, 0).exposure == 1);
    // The time of the picture begins again in the middle of it.
    b.update(env, {200, 0, 0}, 999.5f), last = 1;
    for (int i = 1; i <= 30; ++i) {
        const float e = b.update(env, {50, 0, 0}, pictureTime(999.5 + double(i) / 30)).exposure;
        CHECK(e >= last && e - last < 0.1f);
        last = e;
    }
    CHECK_NEAR(last, 2, 1e-3f);
}

TEST(light_comes_from_samples_lamps_and_sun) {
    LightField f;
    f.smooth = 0;
    std::array<uint16_t, 8> root;
    for (size_t i = 0; i < 8; ++i) root[i] = uint16_t(LightField::kLeaf | i);
    f.nodes.push_back(root);
    for (int i = 0; i < 8; ++i) {
        std::array<Vec3, 6> c;
        c.fill({float(i) * 0.1f, 0, 0});
        f.samples.push_back(c);
    }
    CHECK_NEAR(f.at({5, -5, -5}).cube[0].x, 0.2f, 1e-5f);   // bit 0 is x; everything is doubled
    CHECK_NEAR(f.at({-5, 5, 5}).on({0, 0, 1}).x, 1.2f, 1e-5f);
    // The black of the inside of a wall does not count among what is around, unless one is in there.
    f.smooth = 20;
    CHECK_NEAR(f.at({5, -5, -5}).cube[0].x, 2 * (0.1f * (1 + 2 + 3 + 4 + 5 + 6 + 7) + 0.1f * 2) / 9, 1e-5f);
    f.smooth = 0;
    LightField::Lamp lamp;
    lamp.center = {5, -5, -5}, lamp.source = {5, -5, 95}, lamp.radius = {50, 50, 50}, lamp.color = {0, 1, 0};
    f.lamps.push_back(lamp);
    const PlaceLight l = f.at({5, -5, -5});
    CHECK_NEAR(l.on({0, 0, 1}).y, 2, 1e-4f);
    CHECK_NEAR(l.on({0, 0, -1}).y, 0, 1e-4f);
    CHECK(f.at({500, -5, -5}).cube[4].y == 0);
    // The lamps of a portrait: nobody else sees them, and no other lamp shines on whom they are for.
    lamp.color = {1, 0, 0}, f.portrait.push_back(lamp);
    f.nodes.clear();
    CHECK_NEAR(f.at({5, -5, -5}).on({0, 0, 1}).x, 0, 1e-6f);
    PlaceLight own;
    CHECK(f.portraitAt({5, -5, -5}, own) == 1 && own.on({0, 0, 1}).y == 0);
    CHECK_NEAR(own.on({0, 0, 1}).x, 2, 1e-4f);
    CHECK(f.portraitAt({500, -5, -5}, own) == 0);
    const float edge = f.portraitAt({5, -5, 43}, own);
    CHECK(edge > 0 && edge < 1);
    const Environment none;
    CHECK(lightOnMoving(&f, none, {5, -5, -5}, false, 1e9f, true).on({0, 0, 1}).x > lightOnMoving(&f, none, {5, -5, -5}, false).on({0, 0, 1}).x);
    CHECK_NEAR(lightOnMoving(&f, none, {500, -5, -5}, false, 1e9f, true).cube[0].x, lightOnMoving(&f, none, {500, -5, -5}, false).cube[0].x, 1e-6f);
    lamp.spot = true, lamp.target = {100, 0, 0}, lamp.right = {0, 50, 0}, lamp.up = {0, 0, 50}, lamp.center = {0, 0, 0};
    CHECK(lamp.reaches({50, 0, 0}) > lamp.reaches({50, 20, 0}) && lamp.reaches({50, 20, 0}) > 0);
    CHECK(lamp.reaches({50, 26, 0}) == 0 && lamp.reaches({-5, 0, 0}) == 0 && lamp.reaches({101, 0, 0}) == 0);
    // Damaged data: a loop, and a sample that is not there.
    f.nodes.push_back(root);
    f.nodes[0].fill(0);
    CHECK(f.at({1, 1, 1}).cube[0].x == 0);
    f.nodes[0].fill(0x8fff);
    CHECK(f.at({1, 1, 1}).cube[0].x == 0);
    f.at({NAN, 0, INFINITY});
}

TEST(sun_stops_at_what_is_in_its_way) {
    Aabb area;
    area.add(Vec3{-100, -100, 0}), area.add(Vec3{100, 100, 50});
    SunMap m(Vec3{0, 0, 1}, area, 256);
    m.add({-20, -20, 40}, {20, -20, 40}, {20, 20, 40});
    m.add({-20, -20, 40}, {20, 20, 40}, {-20, 20, 40});
    m.add({60, 60, 5000}, {90, 60, 5000}, {60, 90, 5000});  // far above
    CHECK(m.visible({0, 0, 10}, 1) == 0);
    CHECK(m.visible({0, 0, 41}, 1) == 1);
    CHECK(m.visible({50, 0, 10}, 1) == 1);
    CHECK(m.visible({66, 66, 10}, 1) == 0);
    const float edge = m.visible({20, 0, 10}, 4);
    CHECK(edge > 0 && edge < 1);
    // Made in two parts, it is the same.
    SunMap whole(Vec3{0, 0, 1}, area, 256), part(Vec3{0, 0, 1}, area, 256);
    part.add({-20, -20, 40}, {20, 20, 40}, {-20, 20, 40}), part.add({60, 60, 5000}, {90, 60, 5000}, {60, 90, 5000});
    whole.add({-20, -20, 40}, {20, -20, 40}, {20, 20, 40}), whole.add(part), whole.add(SunMap(Vec3{0, 0, 1}, area, 64));
    for (float x = -90; x < 95; x += 5)
        for (float y = -90; y < 95; y += 5) CHECK(whole.visible({x, y, 10}, 3) == m.visible({x, y, 10}, 3));
    m.add({NAN, 0, 0}, {1, 0, 0}, {0, 1, 0});
    m.add({1e30f, 0, 0}, {-1e30f, 1e30f, 0}, {0, 1, 0});
    CHECK(SunMap(Vec3{}, area, 64).empty());
    CHECK(SunMap().visible({0, 0, 0}, 1) == 1);
}

TEST(things_have_the_light_of_their_place) {
    Scene s = cards(false);
    auto f = std::make_shared<LightField>();
    f->smooth = 0;
    std::array<uint16_t, 8> root;
    root.fill(LightField::kLeaf);
    f->nodes.push_back(root);
    std::array<Vec3, 6> c{};
    c[1] = {0.25f, 0.125f, 0};  // on what faces -x, as the card does
    c[0] = {0, 0, 1};
    f->samples.push_back(c);
    s.light = f;
    const Image moving = renderSoftware(s, ahead());
    CHECK_NEAR(moving.pixel(16, 16)[0], 128, 2);
    CHECK_NEAR(moving.pixel(16, 16)[1], 64, 2);
    CHECK(moving.pixel(16, 16)[2] == 0);
    {
        // As something that moves, in the dark: scenery is drawn darker than what one has to make out.
        auto black = std::make_shared<LightField>(*f);
        black->samples[0].fill({});
        Scene dark = s;
        dark.instances.clear(), dark.light = black;
        RenderParams p = ahead();
        DynamicFrame frame;
        frame.add(s.instances[0].mesh, s.instances[0].transform);
        p.dynamic = &frame;
        const int plain = renderSoftware(dark, p).pixel(16, 16)[1];
        frame.world[0].scenery = true;
        const int scenery = renderSoftware(dark, p).pixel(16, 16)[1];
        CHECK(plain > 60 && scenery > 15);
        CHECK_NEAR(float(scenery) / plain, kLeastLightOfScenery / kLeastLight, 0.03);
        // Who fights the player is brighter, and changes slowly to and from that.
        frame.world[0].scenery = false, frame.world[0].foe = 1;
        CHECK_NEAR(float(renderSoftware(dark, p).pixel(16, 16)[1]) / plain, kLeastLightOfFoe / kLeastLight, 0.06);
        frame.world[0].foe = 0.5f;
        CHECK_NEAR(leastLight(frame.world[0]), (kLeastLightOfFoe + kLeastLight) / 2, 1e-4);
    }
    // The same baked into the vertices.
    bakePlaceLight(s, *f);
    CHECK(s.materials.size() == 2 && s.materials[1].unlit && !s.materials[0].unlit);
    s.light = nullptr;
    const Image baked = renderSoftware(s, ahead());
    for (int i = 0; i < 3; ++i) CHECK_NEAR(baked.pixel(16, 16)[i], moving.pixel(16, 16)[i], 2);
}

TEST(what_moves_is_never_quite_dark) {
    LightField f;
    f.smooth = 0;
    std::array<uint16_t, 8> root;
    root.fill(LightField::kLeaf);
    f.nodes.push_back(root);
    f.samples.push_back({});
    f.sun = SunMap();
    const Environment env;
    auto mean = [](const PlaceLight& l) {
        float s = 0;
        for (const Vec3& c : l.cube) s += (c.x * 0.3f + c.y * 0.59f + c.z * 0.11f) / 6;
        return s;
    };
    CHECK(mean(lightAt(&f, env, {})) == 0);
    const PlaceLight thing = lightOnMoving(&f, env, {}, false), held = lightOnMoving(&f, env, {}, true);
    CHECK_NEAR(mean(thing), kLeastLight, 1e-3);
    CHECK_NEAR(mean(held), kLeastLightHeld, 1e-3);
    CHECK(thing.cube[4].x > thing.cube[5].x);
    // Scenery needs less, and the picture shows that.
    CHECK_NEAR(mean(lightOnMoving(&f, env, {}, false, 1e9f, false, kLeastLightOfScenery)), kLeastLightOfScenery, 1e-3);
    // Where there is light enough, nothing is added.
    f.samples[0].fill({0.3f, 0.3f, 0.25f});
    {
        // One bright side does not leave the others black.
        LightField one;
        one.samples.push_back({Vec3{3, 3, 3}, {}, {}, {}, {}, {}});
        one.nodes.push_back({});
        one.nodes[0].fill(LightField::kLeaf);
        one.scale = 1;
        const PlaceLight l = lightOnMoving(&one, env, {}, false);
        CHECK(l.cube[0].x > 0.9f && l.cube[0].x <= kBrightLight + kBrightRoom + 1e-4f && l.cube[1].x > 0.2f && l.cube[1].x <= kLeastOfSide + 0.01f && l.cube[5].y > 0.2f);
    }
    const PlaceLight bright = lightAt(&f, env, {}), same = lightOnMoving(&f, env, {}, true);
    for (int i = 0; i < 6; ++i) CHECK(near(bright.cube[i], same.cube[i], 1e-6f));
    // More light is always brighter, but never far more than white, and it keeps its colour.
    float before = 0;
    for (const float much : {0.2f, 0.35f, 0.5f, 0.8f, 1.2f}) {
        f.samples[0].fill({much, much * 0.5f, much * 0.25f});
        const Vec3 c = lightOnMoving(&f, env, {}, false).cube[4];
        CHECK(c.x > before);
        if (much > 0.7f) {
            CHECK_NEAR(c.y / c.x, 0.5f, 1e-3f);
            CHECK(c.x * 0.3f + c.y * 0.59f + c.z * 0.11f <= kBrightLight + kBrightRoom + 1e-4f);
        }
        before = c.x;
    }
    f.samples[0].fill({2, 2, 2});
    const float full = lightOnMoving(&f, env, {}, false).cube[4].x;
    CHECK(lightOnMoving(&f, env, {}, true).cube[4].x <= kMostLightHeld + 1e-4f && full > 0.95f && full <= kBrightLight + kBrightRoom + 1e-4f);
    // As near as the hands: the same, and no jump on the way there.
    const float near = lightOnMoving(&f, env, {}, false, 20).cube[4].x, middle = lightOnMoving(&f, env, {}, false, 60).cube[4].x;
    CHECK(near == lightOnMoving(&f, env, {}, true).cube[4].x && middle > near + 0.05f && middle <= full && lightOnMoving(&f, env, {}, false, 90).cube[4].x == full);
    float last = near;
    for (float away = 20; away < 90; away += 1) {
        const float now = lightOnMoving(&f, env, {}, false, away).cube[4].x;
        CHECK(now >= last && now < last + 0.08f);
        last = now;
    }
}

TEST(surfaces_can_thin_out_up_close) {
    // What covers a doorway in black from afar must not do so for whoever stands in front of it.
    for (const float fade : {0.0f, 0.05f, 0.4f}) {
        Scene s = cards(true);
        const Image without = renderSoftware(s, ahead());
        Material dark;
        dark.name = "dark", dark.unlit = true, dark.twoSided = true, dark.alphaMode = AlphaMode::Blend;
        dark.baseColor = {0, 0, 0, 1}, dark.nearFade = fade;
        s.materials.push_back(dark);
        card(s, {5, 0, 0}, 4, uint32_t(s.materials.size()) - 1);
        finalize(s);
        const float left = 1 - (fade > 0 ? std::min(1.0f, 5 * fade) : 1.0f);
        CHECK_NEAR(renderSoftware(s, ahead()).pixel(16, 16)[0], without.pixel(16, 16)[0] * left, 3);
    }
}

TEST(surfaces_can_fade_at_walls_and_towards_their_edges) {
    // Light in the air 5 units ahead, with a black wall 10 units ahead.
    const auto seen = [](float soft, bool edge, Vec3 normal) {
        Scene s = cards(true);
        s.materials[0].baseColor = {0, 0, 0, 1};
        Material air;
        air.name = "air", air.unlit = air.twoSided = true, air.alphaMode = AlphaMode::Blend, air.glow = 1;
        air.baseColor = {0.4f, 0.4f, 0.4f, 0.5f}, air.softDepth = soft, air.edgeFade = edge;
        s.materials.push_back(air);
        card(s, {5, 0, 0}, 4, uint32_t(s.materials.size()) - 1);
        for (Vertex& v : s.meshes.back().vertices) v.normal = normalize(normal);
        finalize(s);
        return float(renderSoftware(s, ahead()).pixel(16, 16)[0]);
    };
    const float full = seen(0, false, {-1, 0, 0});
    CHECK_NEAR(full, screenColor(Vec3{0.4f, 0, 0}).x * 0.5f * 255, 2);
    CHECK_NEAR(seen(4, false, {-1, 0, 0}), full, 2);
    CHECK_NEAR(seen(10, false, {-1, 0, 0}), full / 2, 3);
    CHECK_NEAR(seen(0, true, {-1, 0, 0}), full, 2);
    CHECK_NEAR(seen(0, true, {-1, 1, 0}), full * 0.707f, 4);
    CHECK_NEAR(seen(0, true, {1, 0, 0}), 0, 1);  // from behind, though it is two-sided
}

TEST(glows_turn_with_the_viewer) {
    // Round about 5 units away, and as a line; both are as wide from every side, and thin out in front of the wall.
    for (const bool line : {false, true})
        for (const float turn : {0.0f, 1.0f, 2.5f}) {
            float seen[2];
            for (const bool soft : {false, true}) {
                Scene s = cards(true);
                s.materials[0].baseColor = {0, 0, 0, 1};
                s.textures.push_back(makeTextureRGBA8("gray", 1, 1, {128, 128, 128, 255}));
                Material m;
                m.name = "glow", m.unlit = true, m.alphaMode = AlphaMode::Blend, m.glow = 1, m.albedoTexture = 0, m.softDepth = soft ? 10.0f : 0.0f;
                s.materials.push_back(m);
                Glow g;
                g.material = 1, g.half = 1, g.color = {1, 1, 1, 1};
                g.from = {0, 0, line ? -1.0f : 0.0f}, g.to = {0, 0, line ? 1.0f : 0.0f};
                s.meshes.push_back({});
                s.meshes.back().glows.push_back(g);
                s.instances.push_back({1, Mat4::translation({5, 0, 0}) * Mat4::rotationZ(turn)});
                finalize(s);
                CHECK(validate(s));
                const Image i = renderSoftware(s, ahead());
                seen[soft] = i.pixel(16, 16)[0];
                const int half = int(16 / std::tan(radians(65) / 2) / 5);
                CHECK(i.pixel(uint32_t(16 + half - 1), 16)[0] > 0 && i.pixel(uint32_t(16 - half + 1), 16)[0] > 0 && i.pixel(uint32_t(16 + half + 1), 16)[0] == 0);
            }
            CHECK_NEAR(seen[0], 128, 3);
            CHECK_NEAR(seen[1], seen[0] / 2, 3);
        }
}

TEST(glass_keeps_its_colour) {
    Scene s = cards(true);
    s.materials[0].baseColor = {0.2f, 0.2f, 0.2f, 1};
    const float wall = renderSoftware(s, ahead()).pixel(16, 16)[0];
    s.textures.push_back(makeTextureRGBA8("glass", 1, 1, {204, 102, 51, 255}));
    Material m;
    m.name = "glass", m.unlit = m.twoSided = true, m.alphaMode = AlphaMode::Blend, m.albedoTexture = 0, m.filter = true;
    s.materials.push_back(m);
    card(s, {5, 0, 0}, 4, 1);
    finalize(s);
    const Image i = renderSoftware(s, ahead());
    for (int c = 0; c < 3; ++c) CHECK_NEAR(i.pixel(16, 16)[c], wall * (c == 0 ? 0.8f : c == 1 ? 0.4f : 0.2f), 2);
}

TEST(sprites_can_multiply_and_shadows_can_be_turned_off) {
    Scene s = cards(true, {1, 1, 1, 1});
    s.textures.push_back(makeTextureRGBA8("filter", 1, 1, {128, 64, 0, 255}));
    Material m;
    m.name = "filter", m.unlit = true, m.alphaMode = AlphaMode::Blend, m.albedoTexture = 0, m.filter = true;
    s.materials.push_back(m);
    DynamicFrame f;
    Sprite q;
    q.position = {9.9f, 0, 0}, q.normal = {-1, 0, 0}, q.size = 6, q.material = 1;
    f.sprites.push_back(q);
    RenderParams p = ahead();
    p.dynamic = &f;
    const Image i = renderSoftware(s, p);
    CHECK_NEAR(i.pixel(16, 16)[0], 128, 2);
    CHECK_NEAR(i.pixel(16, 16)[1], 64, 2);
    f.sprites[0] = Sprite(), q = Sprite();
    q.position = {9.9f, 0, 0}, q.normal = {-1, 0, 0}, q.size = 12, q.shadow = true, q.color = {0, 0, 0, 1};
    q.rect = effectRect(EffectPicture::Soft);
    f.sprites[0] = q;
    CHECK(renderSoftware(s, p).pixel(16, 16)[0] < 100);
    p.quality.shadows = false;
    CHECK(renderSoftware(s, p).pixel(16, 16)[0] == 255);
}

TEST(sprites_are_limited_by_quality) {
    DynamicFrame f;
    for (int i = 0; i < 50; ++i) {
        Sprite q;
        q.position = {10 + float(i), 0, 0}, q.size = 1;
        f.sprites.push_back(q);
        q.normal = {0, 0, 1};
        f.sprites.push_back(q);
    }
    Sprite big;
    big.position = {5, 0, 0}, big.size = 40;
    f.sprites.push_back(big);
    const Mat4 view = viewFromAngles({0, 0, 0}, 0, 0), vp = perspectiveReversedInfinite(1, 1, 0.1f) * view;
    SpriteQuads q;
    RenderQuality low;
    low.particles = 10, low.marks = 5, low.particleSize = 1;
    buildSprites(f.sprites, {}, view, vp, {0, 0, 0}, 0.1f, q, low, 1);
    CHECK(q.decals.size() == 1 && q.decals[0].count == 5);
    CHECK(q.sprites.size() == 1 && q.sprites[0].count == 10);
    float far = 0;
    for (uint32_t i = q.sprites[0].first * 4; i < q.vertices.size(); ++i) far = std::max(far, q.vertices[i].position.x);
    CHECK(far < 21);  // the near ones stay, and what would cover everything does not
}

TEST(a_mark_lies_on_uneven_ground) {
    Sprite q;
    q.position = {20, 0, 0}, q.normal = {-1, 0, 0}, q.size = 4;
    Vec3 x, y;
    sidesOnSurface(q, x, y);
    CHECK_NEAR(length(x), 2.0f, 1e-4f);
    CHECK_NEAR(length(y), 2.0f, 1e-4f);
    CHECK_NEAR(dot(x, y), 0.0f, 1e-4f);
    auto over = std::make_shared<std::vector<Vec3>>();
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i) over->push_back(q.position + x * float(i - 1) - y * float(j - 1) + Vec3{i == 1 ? 3.0f : 0.0f, 0, 0});
    q.over = over;
    const Mat4 view = viewFromAngles({0, 0, 0}, 0, 0), vp = perspectiveReversedInfinite(1, 1, 0.1f) * view;
    SpriteQuads out;
    buildSprites({q, q}, {}, view, vp, {0, 0, 0}, 0.1f, out);
    CHECK(out.decals.size() == 1 && out.decals[0].count == 8 && out.quads() == 8);
    // The whole picture, once, and each point on its line of sight.
    CHECK_NEAR(out.vertices[0].uv.x, 0.0f, 1e-5f);
    CHECK_NEAR(out.vertices[15].uv.x, 1.0f, 1e-5f);
    CHECK_NEAR(out.vertices[15].uv.y, 1.0f, 1e-5f);
    const Vec3 at = out.vertices[1].position, was = (*over)[1];
    CHECK(length(at) < length(was) && dot(normalize(at), normalize(was)) > 0.999f);
    // Something that is no square of points is as good as none.
    over->pop_back();
    buildSprites({q}, {}, view, vp, {0, 0, 0}, 0.1f, out);
    CHECK(out.quads() == 1);
}

TEST(particles_fly_fade_and_end) {
    auto def = std::make_shared<ParticleDef>();
    ParticleStage s;
    s.sceneMaterial = 0, s.count = 20, s.bunching = 0;
    s.life = {ParticleParm::Kind::Range, 0.5f, 1, 0, nullptr};
    s.speed[2] = {ParticleParm::Kind::Ramp, 100, 0, 0, nullptr};
    s.speed[0] = s.speed[1] = {ParticleParm::Kind::Fixed, 10, 0, 0, nullptr};
    s.gravity = {ParticleParm::Kind::Fixed, 20, 0, 0, nullptr};
    s.fadeIn = 0, s.fadeOut = 0.5f;
    s.frames = 4, s.additive = true;
    def->stages.push_back(s);
    ParticleShow show;
    show.start(def, {5, 0, 0}, Vec3{1, 0, 0});
    DynamicFrame a, b, c;
    show.draw(a);
    CHECK(a.sprites.size() == 20);
    for (const Sprite& q : a.sprites) CHECK(near(q.position, {5, 0, 0}) && q.glow == 1 && q.rect.x == 0 && q.rect.z == 0.25f);
    show.update(0.4f);
    show.draw(b), show.draw(c);
    CHECK(b.sprites.size() == 20);
    for (size_t i = 0; i < b.sprites.size(); ++i) {
        CHECK(b.sprites[i].position.x > 3 && b.sprites[i].position.x < 60);  // the cone opens along +x
        CHECK(near(b.sprites[i].position, c.sprites[i].position));           // drawing does not change anything
        CHECK(b.sprites[i].color.w <= 1);
    }
    show.update(0.7f);
    CHECK(show.running() == 0);
    // Marks stay for their time, and the oldest make room.
    for (int i = 0; i < 200; ++i) show.mark(0, {0, 0, 0}, {0, 0, 1}, 5, 10, 0);
    CHECK(show.marks() == ParticleShow::kMostMarks);
    show.update(11);
    CHECK(show.marks() == 0);
    show.start(nullptr, {0, 0, 0}, Vec3{0, 0, 1});
    show.mark(kNone, {0, 0, 0}, {0, 0, 1}, 5, 10, 0);
    CHECK(show.running() == 0 && show.marks() == 0);
}

TEST(what_tumbles_shows_all_its_sides) {
    ParticleDef def;
    ParticleStage s;
    s.sceneMaterial = 0, s.count = 40, s.bunching = 0;
    s.life = {ParticleParm::Kind::Fixed, 1, 0, 0, nullptr};
    s.facing = ParticleStage::Facing::Tumbling;
    s.turning = s.rolling[0] = s.rolling[1] = {ParticleParm::Kind::Fixed, 360, 0, 0, nullptr};
    def.stages.push_back(s);
    s.model = "solid";  // no picture: as before
    def.stages.push_back(s);
    s.model.clear(), s.facing = ParticleStage::Facing::AcrossX;
    def.stages.push_back(s);
    ParticlePlay p;
    p.axis[0] = {0, 1, 0}, p.axis[1] = {-1, 0, 0};
    DynamicFrame a, b;
    p.age = 0.5, drawParticles(def, p, a);
    p.age = 0.505, drawParticles(def, p, b);
    CHECK(a.sprites.size() == 120 && b.sprites.size() == 120);
    float up = 0, down = 0;
    for (size_t i = 0; i < a.sprites.size() && i < b.sprites.size(); ++i) {
        const Sprite &q = a.sprites[i], &r = b.sprites[i];
        if (i >= 40 && i < 80) CHECK(!q.inAir && lengthSq(q.normal) == 0);
        if (i >= 80) CHECK(q.inAir && near(q.normal, {0, 1, 0}));
        if (i >= 40) continue;
        CHECK(q.inAir);
        CHECK_NEAR(length(q.normal), 1, 1e-4f);
        up = std::max(up, q.normal.z), down = std::min(down, q.normal.z);
        // It turns on, and nothing of it jumps: neither where it faces nor where its top is.
        Vec3 x0, y0, x1, y1;
        sidesOnSurface(q, x0, y0), sidesOnSurface(r, x1, y1);
        CHECK(length(r.normal - q.normal) > 1e-5f || length(y1 - y0) > 1e-5f);
        CHECK(length(r.normal - q.normal) < 0.1f && length(y1 - y0) < 0.1f * length(y0) && length(x1 - x0) < 0.1f * length(x0));
    }
    CHECK(up > 0.7f && down < -0.7f);
    // In the air, so among the other sprites, not among the marks on walls.
    std::vector<Material> materials(1);
    materials[0].albedoTexture = 0;
    SpriteQuads out;
    for (Sprite& q : a.sprites) q.position = {200, 0, 0};
    const Mat4 view = viewFromAngles({0, 0, 0}, 0, 0), all = perspectiveReversedInfinite(1, 1, 1) * view;
    buildSprites(a.sprites, materials, view, all, {0, 0, 0}, 1, out, RenderQuality::of(EffectLevel::High), 1);
    CHECK(out.decals.empty() && out.sprites.size() == 1);
}

// Flat models: a splinter that whirls about, and the lens of a lamp that stands upright.
TEST(particles_on_a_flat_model_have_its_size) {
    const auto fixed = [](float v) { return ParticleParm{ParticleParm::Kind::Fixed, v, 0, 0, nullptr}; };
    ParticleDef def;
    ParticleStage s;
    s.sceneMaterial = 0, s.count = 20, s.bunching = 0, s.fadeIn = s.fadeOut = 0;
    s.life = fixed(1), s.size = fixed(0.5f), s.high = fixed(0.75f);
    s.model = "plate", s.plate[0] = 16, s.plate[1] = 8;
    s.turning = s.rolling[0] = s.rolling[1] = fixed(360);
    def.stages.push_back(s);
    s.count = 1, s.angled = true, s.turning = s.rolling[0] = s.rolling[1] = fixed(0), s.tilt[0] = fixed(90);
    def.stages.push_back(s);
    ParticlePlay p;
    DynamicFrame a;
    p.age = 0.5, p.scale = 2;
    CHECK(drawParticles(def, p, a) == 21);
    float up = 0, down = 0;
    for (const Sprite& q : a.sprites) {
        Vec3 x, y;
        sidesOnSurface(q, x, y);
        CHECK(q.inAir);
        CHECK_NEAR(length(x), 16, 1e-2f);  // halves: 16 * 0.5 * 2, and 8 * 0.75 * 2
        CHECK_NEAR(length(y), 12, 0.05f);
        up = std::max(up, q.normal.z), down = std::min(down, q.normal.z);
        if (&q != &a.sprites.back()) continue;
        CHECK_NEAR(std::fabs(q.normal.x), 1, 1e-4f);
        CHECK_NEAR(std::fabs(x.z), 16, 1e-2f);
        CHECK_NEAR(y.y, 12, 0.05f);
    }
    CHECK(up > 0.5f && down < -0.5f);
    CHECK(def.reach() >= 8);
}

TEST(smoke_is_darker_in_the_shade) {
    // A roof over one half of a yard, with the sun right above.
    SunMap sun({0, 0, 1}, {{-500, -500, 0}, {500, 500, 200}}, 256);
    sun.add({0, -500, 200}, {500, -500, 200}, {500, 500, 200}), sun.add({0, -500, 200}, {500, 500, 200}, {0, 500, 200});
    ParticleDef def;
    ParticleStage s;
    s.sceneMaterial = 0, s.count = 1, s.bunching = 0, s.fadeIn = s.fadeOut = 0;
    s.shaded = true, s.inShade = 0.4f;
    def.stages.push_back(s);
    s.shaded = false;  // the value alone says nothing
    def.stages.push_back(s);
    const auto bright = [&](float x, const SunMap* from) {
        ParticlePlay p;
        p.at = {x, 0, 20}, p.age = 0.1, p.sun = from;
        DynamicFrame frame;
        CHECK(drawParticles(def, p, frame) == 2);
        return frame.sprites.size() == 2 ? Vec2{frame.sprites[0].color.x, frame.sprites[1].color.x} : Vec2{};
    };
    const Vec2 roof = bright(250, &sun), open = bright(-250, &sun), none = bright(250, nullptr);
    CHECK_NEAR(roof.x, 0.4f, 1e-3f);
    CHECK_NEAR(open.x, 1, 1e-3f);
    CHECK_NEAR(none.x, 1, 1e-3f);
    CHECK(roof.y == 1 && open.y == 1);
}

TEST(particle_numbers) {
    const auto table = std::make_shared<std::vector<Vec2>>(std::vector<Vec2>{{0, 0}, {0.5f, 1}, {1, 0}});
    ParticleParm p{ParticleParm::Kind::Table, 4, 1, 0, table};
    CHECK_NEAR(p.at(0.25f, 0), 3, 1e-5f);
    CHECK_NEAR(p.sum(1, 0), 3, 0.05f);
    p = {ParticleParm::Kind::Ramp, 10, 20, 0.5f, nullptr};
    CHECK_NEAR(p.at(1, 0.5f), 20, 1e-5f);
    CHECK_NEAR(p.at(0, 1), 15, 1e-5f);
    CHECK_NEAR(p.sum(1, 0.5f), 15, 1e-5f);
}

TEST(what_shines_has_glare_around_it) {
    // A small lamp before a black wall.
    Scene s = cards(true, {0, 0, 0, 1});
    Material m;
    m.name = "lamp", m.unlit = true, m.alphaMode = AlphaMode::Blend, m.glow = 1, m.baseColor = {1, 0.2f, 0, 1};
    s.materials.push_back(m);
    card(s, {9, 0, 0}, 1, 1);
    finalize(s);
    RenderParams p = ahead();
    p.width = p.height = 64;
    s.environment.look.glare = 0.5f;
    const Image without = renderSoftware(s, p);
    CHECK(without.pixel(32, 32)[0] > 100 && without.pixel(32, 24)[0] == 0);
    s.materials[1].glare = Glare::Light;
    const Image with = renderSoftware(s, p);
    CHECK(with.pixel(32, 24)[0] > 0 && with.pixel(32, 24)[0] < 128);
    CHECK(with.pixel(32, 24)[0] > with.pixel(32, 24)[1] && with.pixel(32, 24)[2] == 0);  // in the lamp's colour
    CHECK(with.pixel(32, 24)[0] >= with.pixel(32, 20)[0] && with.pixel(1, 1)[0] == 0);
    // Particles by their own share, and none where the quality does not allow it.
    s.materials[1].glare = Glare::Particle, s.environment.look.glareOfParticles = 0;
    CHECK(renderSoftware(s, p).rgba == without.rgba);
    // Of a sky only its light, not itself.
    s.materials[1].glare = Glare::Sky, s.environment.look.glareOfSky = 0;
    CHECK(renderSoftware(s, p).pixel(32, 32)[0] == 0);
    s.environment.look.glareOfSky = 1, s.environment.look.glare = 0;
    CHECK(renderSoftware(s, p).pixel(32, 32)[0] == 0);
    s.environment.look.glare = 0.5f;
    s.materials[0].baseColor = {0.05f, 0.05f, 0.05f, 1};  // what is seen of it
    const Image plain = renderSoftware(s, p);  // too little to see
    CHECK(plain.pixel(32, 32)[0] == plain.pixel(1, 1)[0]);
    s.environment.look.glareOfSky = 3;
    const Image shining = renderSoftware(s, p);
    CHECK(shining.pixel(32, 24)[0] > plain.pixel(32, 24)[0] && shining.pixel(32, 32)[0] > plain.pixel(32, 32)[0] && shining.pixel(1, 1)[0] == plain.pixel(1, 1)[0]);
    s.materials[0].baseColor = {0, 0, 0, 1};
    s.materials[1].glare = Glare::Light, p.quality = RenderQuality::of(EffectLevel::Low), p.quality.grading = true;
    CHECK(renderSoftware(s, p).rgba == without.rgba);
    // Something in front of it hides it.
    p.quality = {};
    card(s, {5, 0, 0}, 20, 0);
    finalize(s);
    CHECK(renderSoftware(s, p).pixel(32, 24)[0] == 0 && renderSoftware(s, p).pixel(32, 32)[0] == 0);
}

TEST(glare_needs_sound_sizes) {
    std::vector<uint8_t> px(3 * 5 * 4, 200);
    std::vector<float> shine(3 * 5, 1.0f);
    addGlare(px, shine, 3, 5, 0.1f);
    CHECK(px[0] > 200);
    const std::vector<uint8_t> before = px;
    addGlare(px, shine, 0, 5, 1), addGlare(px, shine, 300, 500, 1), addGlare(px, {}, 3, 5, 1), addGlare(px, shine, 3, 5, 0);
    CHECK(px == before);
}

TEST(motions_follow_their_steps) {
    MotionTable t{{{0, 0}, {0.5f, 1}}, false, false};
    CHECK_NEAR(t.at(0.25f), 0.5f, 1e-5f);
    CHECK_NEAR(t.at(0.75f), 0.5f, 1e-5f);  // on its way back to the first
    CHECK_NEAR(t.at(-1.5f), 1, 1e-5f);
    t.snap = true;
    CHECK(t.at(0.25f) == 0 && t.at(0.75f) == 1 && t.at(NAN) == 0 && MotionTable().at(1) == 0);
    t.snap = false, t.clamp = true;
    CHECK(t.at(7) == 1 && t.at(-7) == 0);

    Motion m(Vec4{1, 2, 3, 4});
    CHECK(!m.moves() && m.at(5).w == 4);
    Motion::Step s;
    s.kind = Motion::Step::Kind::Multiply;
    s.a.kind = Motion::Term::Kind::Time, s.b.number = 2;
    CHECK(m.add(s));
    s = {}, s.kind = Motion::Step::Kind::Multiply, s.a.kind = Motion::Term::Kind::Step, s.b.kind = Motion::Term::Kind::Own, s.into = 1;
    CHECK(m.add(s) && m.moves());
    CHECK(m.at(3).x == 1 && m.at(3).y == 12 && m.at(3).z == 3);
    s.a.step = 9;
    CHECK(!m.add(s));
    s = {}, s.kind = Motion::Step::Kind::Table;
    CHECK(!m.add(s));
}

TEST(lights_are_thrown_on_what_is_in_their_box) {
    Scene s = cards(true, {0.2f, 0.2f, 0.2f, 1});  // a wall at x = 10
    s.environment.look.fogColor = {1, 1, 1};
    const RenderParams p = ahead();
    const Image without = renderSoftware(s, p);
    ThrownLight l;
    l.name = "flicker", l.center = {10, 0, 0}, l.extent = {1, 2, 2}, l.fogged = false, l.color = Motion(Vec4{0.5f, 0, 0, 1});
    s.thrown.push_back(l);
    const Image with = renderSoftware(s, p);
    const auto near = [](uint8_t a, float b) { return std::fabs(float(a) - b) < 2; };
    CHECK(near(with.pixel(16, 16)[0], float(without.pixel(16, 16)[0]) * 1.5f) && with.pixel(16, 16)[1] == without.pixel(16, 16)[1]);
    CHECK(with.pixel(1, 1)[0] == without.pixel(1, 1)[0]);
    s.thrown[0].shades = true;
    const float left = 1 - kMostTaken * (1 - std::exp(-0.5f / kMostTaken));
    CHECK(near(renderSoftware(s, p).pixel(16, 16)[0], float(without.pixel(16, 16)[0]) * left));
    // From within the box as well, but not where the box does not reach the wall, nor where it is switched off.
    s.thrown[0].extent = {30, 2, 2};
    CHECK(near(renderSoftware(s, p).pixel(16, 16)[0], float(without.pixel(16, 16)[0]) * left));
    s.thrown[0].extent = {1, 2, 2}, s.thrown[0].center = {7, 0, 0};
    CHECK(renderSoftware(s, p).rgba == without.rgba);
    s.thrown[0].center = {10, 0, 0}, s.thrown[0].there = false;
    CHECK(renderSoftware(s, p).rgba == without.rgba);
    DynamicFrame f;
    f.lightsThere = {1};
    RenderParams q = p;
    q.dynamic = &f;
    CHECK(renderSoftware(s, q).rgba != without.rgba);
    f.lightsThere = {0};
    CHECK(renderSoftware(s, q).rgba == without.rgba);
    // Only so many at a time, and no corner too many.
    s.thrown.assign(40, l);
    std::vector<ThrownDraw> out;
    const Mat4 vp = perspectiveReversedInfinite(p.fovY, 1, p.nearPlane) * p.view;
    throwLights(s.thrown, nullptr, s.environment.look, p.quality, 0, vp, p.eye, p.fovY, out);
    CHECK(out.size() == kMostThrown);
    for (const ThrownDraw& t : out) CHECK(t.corners.size() >= 6 && t.corners.size() <= kMostThrownCorners && t.corners.size() % 3 == 0);
    RenderQuality none;
    none.thrown = false;
    throwLights(s.thrown, nullptr, s.environment.look, none, 0, vp, p.eye, p.fovY, out);
    CHECK(out.empty());
}

// A shot lights what stands around it, less where that is much of the picture.
TEST(a_shot_lights_the_wall) {
    const RenderParams p = ahead();
    const Mat4 vp = perspectiveReversedInfinite(p.fovY, 1, p.nearPlane) * p.view;
    Look look;
    look.exposure = 1;
    look.fogColor = {1, 1, 1};
    DynamicFrame f;
    const auto light = [&](float away, bool calm = false) {
        f.shines.assign(1, Shine{p.eye + Vec3{away, 0, 0}, 2, {0.8f, 0.8f, 0.8f}, 3});
        RenderQuality q = p.quality;
        q.calm = calm;
        std::vector<ThrownDraw> out;
        throwLights({}, &f, look, q, 0, vp, p.eye, p.fovY, out);
        CHECK(out.size() == 1 && out[0].picture == 3 && out[0].falloff == 3 && !out[0].shades);
        return out.empty() ? 0 : out[0].color.x;
    };
    CHECK_NEAR(light(30), 0.8, 1e-3);
    CHECK_NEAR(light(1), 0.8 * kLeastShine, 1e-3);
    CHECK_NEAR(light(30, true), 0.8 * kLeastShine, 1e-3);
    // Without its picture there is none, and the lights of the level keep their numbers.
    std::vector<ThrownDraw> out;
    f.shines[0].picture = kNone;
    throwLights({}, &f, look, p.quality, 0, vp, p.eye, p.fovY, out);
    CHECK(out.empty());
    f.shines[0].picture = 3;
    ThrownLight l;
    l.center = p.eye + Vec3{30, 0, 0}, l.extent = {2, 2, 2}, l.picture = 5;
    f.lightsThere = {0};
    throwLights({l}, &f, look, p.quality, 0, vp, p.eye, p.fovY, out);
    CHECK(out.size() == 1 && out[0].picture == 3);
    f.lightsThere = {1};
    throwLights({l}, &f, look, p.quality, 0, vp, p.eye, p.fovY, out);
    CHECK(out.size() == 2);
    f.clear();
    CHECK(f.shines.empty());
}

// From outside the near sides are enough, and a wall before them spares all the work.
TEST(a_lamp_behind_a_wall_costs_nothing) {
    const RenderParams p = ahead();
    const Mat4 vp = perspectiveReversedInfinite(p.fovY, 1, p.nearPlane) * p.view;
    Look look;
    look.exposure = 1;
    ThrownLight l;
    l.fogged = false, l.color = Motion(Vec4{0.4f, 0.4f, 0.4f, 1}), l.extent = {4, 4, 4};
    const auto sides = [&](float away) {
        l.center = p.eye + Vec3{away, 0, 0};
        std::vector<ThrownDraw> out;
        throwLights({l}, nullptr, look, p.quality, 0, vp, p.eye, p.fovY, out);
        CHECK(out.size() == 1 && !out[0].corners.empty());
        return out.at(0);
    };
    const ThrownDraw outside = sides(12), within = sides(1), almost = sides(4 + p.nearPlane);
    CHECK(outside.nearSides && !within.nearSides && !almost.nearSides);
    for (const Vec3& v : outside.corners) CHECK(v.x < p.eye.x + 8.1f);  // straight ahead it is one side only
}

// All of the picture must not flash many times a second.
TEST(what_flickers_all_around_is_calm) {
    ThrownLight l;
    l.name = "tremor", l.fogged = false, l.shades = true;
    auto table = std::make_shared<MotionTable>();
    for (int i = 0; i <= 20; ++i) table->points.push_back({float(i) / 20, float(i & 1)});  // ten times a second from dark to bright
    Motion::Step step;
    step.kind = Motion::Step::Kind::Table, step.a.kind = Motion::Term::Kind::Time, step.table = table, step.into = -1;
    CHECK(l.color.add(step));
    RenderParams p = ahead();
    const Mat4 vp = perspectiveReversedInfinite(p.fovY, 1, p.nearPlane) * p.view;
    Look look;
    look.exposure = 1;
    const auto swing = [&](float extent, float away) {
        l.center = {away, 0, 0}, l.extent = {extent, extent, extent};
        float least = 9, most = 0;
        for (int i = 0; i < 60; ++i) {
            std::vector<ThrownDraw> out;
            throwLights({l}, nullptr, look, p.quality, 5 + float(i) / 60, vp, p.eye, p.fovY, out);
            const float v = out.empty() ? 0 : out[0].color.x;
            least = std::min(least, v), most = std::max(most, v);
        }
        return most - least;
    };
    CHECK(swing(30, 10) < 0.2f && swing(30, 10) > 0.05f);  // the eye is within it
    CHECK(swing(1, 60) > 0.45f);                           // one far away flickers all it may
    // However strong one that shades is, it leaves something; a stronger one takes more.
    l.center = {10, 0, 0}, l.extent = {30, 30, 30};
    float before = 0;
    for (const float c : {0.05f, 0.4f, 0.9f, 2.0f}) {
        std::vector<ThrownDraw> out;
        l.color = Motion(Vec4{c, c, c, 1});
        throwLights({l}, nullptr, look, p.quality, 5, vp, p.eye, p.fovY, out);
        CHECK(out.size() == 1 && out[0].color.x > before && out[0].color.x <= kMostTaken && out[0].color.x <= c);
        before = out[0].color.x;
    }
    l.shades = false;
    // One that stands still is as strong as its colour says, whatever its size; the exposure counts once.
    l.color = Motion(Vec4{0.4f, 0.4f, 0.4f, 1}), l.center = {10, 0, 0}, l.extent = {30, 30, 30}, look.exposure = 2;
    std::vector<ThrownDraw> out;
    throwLights({l}, nullptr, look, p.quality, 5, vp, p.eye, p.fovY, out);
    CHECK(out.size() == 1);
    CHECK_NEAR(out[0].color.x, 0.8f, 1e-5f);
}

TEST(flashes_are_counted) {
    // A bright patch, `wide` of the picture, `times` a second for two seconds.
    const auto most = [](float wide, float times, uint8_t dark, uint8_t bright, bool red) {
        FlashMeter meter;
        FlashMeter::Now out;
        for (int i = 0; i < 120; ++i) {
            Image im;
            im.width = 96, im.height = 48, im.rgba.assign(size_t(96) * 48 * 4, 255);
            const bool on = std::fmod(float(i) / 60 * times, 1.0f) >= 0.5f;
            for (size_t k = 0; k < size_t(96) * 48; ++k) {
                const uint8_t v = on && float(k % 96) < wide * 96 ? bright : dark;
                im.rgba[k * 4] = v, im.rgba[k * 4 + 1] = im.rgba[k * 4 + 2] = red ? 0 : v;
            }
            const FlashMeter::Now& n = meter.add(im, i / 60.0);
            out.flashes = std::max(out.flashes, n.flashes), out.red = std::max(out.red, n.red);
        }
        return red ? out.red : out.flashes;
    };
    CHECK(most(1, 5, 40, 220, false) >= 4.5f && most(1, 5, 40, 220, false) <= 5.5f);
    CHECK(most(1, 2, 40, 220, false) <= 2.5f);
    CHECK(most(0.05f, 5, 40, 220, false) == 0);  // small
    CHECK(most(1, 5, 60, 80, false) == 0);       // hardly to be seen
    CHECK(most(1, 5, 0, 160, true) >= 4.5f && most(1, 2, 0, 160, true) <= 2.5f);
}

TEST(looking_around_is_no_flashing) {
    // Bright and dark posts go by. With what was there before given, seen from the same eye, nothing changed.
    for (const bool told : {false, true}) {
        FlashMeter meter;
        float most = 0;
        const auto view = [](int i) {
            Image im;
            im.width = 96, im.height = 48, im.rgba.assign(size_t(96) * 48 * 4, 255);
            for (size_t k = 0; k < size_t(96) * 48; ++k) im.rgba[k * 4] = im.rgba[k * 4 + 1] = im.rgba[k * 4 + 2] = (k % 96 + size_t(i) * 8) / 48 % 2 ? 220 : 40;
            return im;
        };
        for (int i = 0; i < 120; ++i) {
            const Image now = view(i);
            most = std::max(most, meter.add(now, i / 60.0, told ? &now : nullptr).flashes);
        }
        CHECK(told ? most == 0 : most > 3);
    }
}

TEST(surfaces_that_fight_are_found_and_slow_changes_are_not) {
    // The left third goes to and fro every other picture, the middle gets brighter and darker slowly, the right one hardly.
    FlickerMeter meter;
    Image im;
    im.width = 96, im.height = 32, im.rgba = std::vector<uint8_t>(size_t(96) * 32 * 4, 255);
    for (int i = 0; i < 120; ++i) {
        for (size_t k = 0; k < size_t(96) * 32; ++k) {
            const size_t x = k % 96;
            const int v = x < 32 ? (i & 1 ? 100 : 140) : x < 64 ? 120 + int(60 * std::sin(float(i) * 0.1f)) : 120 + (i & 1) * 6;
            im.rgba[k * 4] = im.rgba[k * 4 + 1] = im.rgba[k * 4 + 2] = uint8_t(v);
        }
        meter.add(im);
    }
    CHECK(meter.pictures() == 120 && meter.turns().size() == size_t(96) * 32);
    CHECK(meter.turns()[5] > 100 && meter.turns()[40] == 0 && meter.turns()[80] == 0);
    CHECK(std::fabs(meter.share(10) - 1 / 3.0f) < 1e-4f);
    const std::vector<FlickerMeter::Spot> spots = meter.spots(10);
    CHECK(spots.size() == 4 && spots[0].x == 8 && spots[0].share == 1);
    const Image map = meter.map(im);
    CHECK(map.pixel(5, 5)[0] == 255 && map.pixel(5, 5)[1] == 0 && map.pixel(80, 5)[0] == map.pixel(80, 5)[1]);
    Image other;
    meter.add(other);  // another size counts for nothing
    CHECK(meter.pictures() == 120);
}

TEST(calm_light_comes_up_slowly) {
    // How much of its light is left of a large flash ten times a second, and of a fire that goes on.
    const auto left = [](bool flashes) {
        CalmGlow calm;
        float most = 0;
        for (int i = 0; i < 600; ++i) {
            DynamicFrame f;
            Sprite s;
            s.position = {100, 0, 0}, s.size = 60, s.glow = 1;
            Sprite smoke = s;
            smoke.glow = 0;
            if (!flashes || i % 6 < 3) f.sprites.push_back(s);
            f.sprites.push_back(smoke);
            calm.apply(f, kNone, {0, 0, 0}, {1, 0, 0}, radians(60), i / 60.0);
            CHECK(f.sprites.back().color.w == 1);  // what covers stays
            if (i == 0) CHECK(f.sprites.size() == 1 || f.sprites[0].color.w == 1);
            if (f.sprites.size() == 2 && i > 30) most = std::max(most, f.sprites[0].color.w);
        }
        return most;
    };
    CHECK(left(true) < 0.2f);
    CHECK(left(false) == 1);
}

TEST(materials_move_with_the_time) {
    Scene s = cards(true);
    Texture t = makeTextureRGBA8("halves", 2, 1, {255, 255, 255, 255, 0, 0, 0, 255});
    s.textures.push_back(std::move(t));
    s.materials[0].albedoTexture = 0;
    auto m = std::make_shared<MaterialMotion>();
    Motion::Step step;
    step.a.kind = Motion::Term::Kind::Time, step.into = 3;
    CHECK(m->across.add(step));
    s.materials[0].motion = m;
    CHECK_NEAR(shiftNow(s.materials[0], 7.25f).x, 0.25f, 1e-5f);
    CHECK(shiftNow(s.materials[0], 7.25f).y == 0 && shiftNow(Material(), 3).x == 0);
    RenderParams p = ahead();
    const Image now = renderSoftware(s, p);
    p.time = 0.5f;
    const Image later = renderSoftware(s, p);
    CHECK(now.rgba != later.rgba && now.pixel(4, 16)[0] == later.pixel(27, 16)[0]);
    // The colour in place of the material's own.
    auto c = std::make_shared<MaterialMotion>();
    step.into = 0;
    CHECK(c->color.add(step));
    c->colored = true, s.materials[0].motion = c;
    CHECK(colorNow(s.materials[0], 0.5f).x == 0.5f && colorNow(s.materials[0], 0.5f).y == 0 && colorNow(s.materials[0], -3).x == 0);
    const auto apart = [&](bool calm) { return std::fabs(colorNow(s.materials[0], 0.5f, calm).x - colorNow(s.materials[0], 0.05f, calm).x); };
    CHECK(apart(true) < 0.3f * apart(false));
    // A neon sign shows its four pictures sixteen times a second; calm, four times. What glides goes on as it does.
    auto sign = std::make_shared<MaterialMotion>();
    auto four = std::make_shared<MotionTable>();
    for (int i = 0; i < 4; ++i) four->points.push_back({float(i) / 4, float(i) / 4});
    four->snap = true;
    Motion::Step often, look;
    often.kind = Motion::Step::Kind::Multiply, often.a.kind = Motion::Term::Kind::Time, often.b.number = 4;
    look.kind = Motion::Step::Kind::Table, look.a.kind = Motion::Term::Kind::Step, look.table = four, look.into = 3;
    CHECK(sign->across.add(often) && sign->across.add(look));
    CHECK(hops(sign->across) && !hops(m->across) && !hops(sign->down));
    sign->hops = true, s.materials[0].motion = sign;
    const auto changes = [&](bool calm) {
        int n = 0;
        for (int i = 1; i <= 120; ++i) n += shiftNow(s.materials[0], float(i) / 120 + 0.001f, calm).x != shiftNow(s.materials[0], float(i - 1) / 120 + 0.001f, calm).x;
        return n;
    };
    CHECK(changes(false) == 16 && changes(true) == 4);
    // The sky comes before everything else that is blended.
    Scene sky = cards(true);
    sky.materials[0].alphaMode = AlphaMode::Blend;
    sky.materials.push_back(sky.materials[0]);
    sky.materials[1].sky = true;
    card(sky, {5, 0, 0}, 1, 1);
    finalize(sky);
    DrawList list;
    list.build(sky);
    VisibleSet seen;
    const RenderParams q = ahead();
    list.cull(perspectiveReversedInfinite(q.fovY, 1, q.nearPlane) * q.view, q.eye, seen);
    CHECK(seen.blended.size() == 2 && list.items()[seen.blended[0]].material == 1);
}

TEST(plants_sway_in_the_wind) {
    // Never further than the data says, coming back, and going on where the time begins again.
    float most = 0;
    Vec2 mean;
    for (int i = 0; i < 1000; ++i) {
        const Vec2 by = swayNow({300, -200, 5}, float(i) * 0.1f);
        most = std::max(most, std::hypot(by.x, by.y)), mean.x += by.x / 1000, mean.y += by.y / 1000;
    }
    CHECK(most > 0.3f && most <= 0.5f && std::hypot(mean.x, mean.y) < 0.03f);
    const Vec2 a = swayNow({9000, 100, 0}, 0), b = swayNow({9000, 100, 0}, float(kPictureSeconds));
    CHECK(std::hypot(a.x - b.x, a.y - b.y) < 0.02f);
    Scene s = makeTestLevel();
    RenderParams p;
    p.width = 96, p.height = 64, p.supersample = 1;
    p.eye = {24, 21, 1.2f}, p.view = viewFromAngles(p.eye, radians(90), 0);  // at the fence
    const auto at = [&](float time) { return p.time = time, renderSoftware(s, p).rgba; };
    const auto one = at(1), other = at(2);
    CHECK(one != other);
    p.quality.extras = 0;
    CHECK(at(1) == at(2));  // on a warm phone
    p.quality.extras = 1, p.quality.sways = false;
    const auto still = at(1);
    CHECK(still == at(2) && still != one);
    CHECK(!RenderQuality::of(EffectLevel::Low).sways && !RenderQuality().spared(true, true).sways && RenderQuality::of(EffectLevel::Medium).sways);
}

TEST(plants_go_softly_where_their_reach_ends) {
    CHECK(reachLeft(100, 10) == 1 && reachLeft(100, 80) == 1 && reachLeft(100, 100) == 0 && reachLeft(100, 500) == 0 && reachLeft(0, 0) == 0);
    CHECK_NEAR(reachLeft(100, 90), 0.5f, 1e-5f);
    Scene s = makeTestLevel();
    RenderParams p;
    p.width = 96, p.height = 64, p.supersample = 1, p.quality.sways = false;
    p.eye = {24, 21, 1.2f}, p.view = viewFromAngles(p.eye, radians(90), 0);  // at the fence
    auto fence = std::find_if(s.materials.begin(), s.materials.end(), [](const Material& m) { return m.reaches > 0; });
    CHECK(fence != s.materials.end());
    if (fence == s.materials.end()) return;
    const auto with = [&](float reaches) { return fence->reaches = reaches, renderSoftware(s, p); };
    const Image all = with(0), none = with(0.01f), wide = with(1000);
    CHECK(all.rgba == wide.rgba);
    const auto differs = [&](const Image& a, const Image& b) {
        size_t n = 0;
        for (size_t i = 0; i < a.rgba.size(); i += 4) n += !std::equal(&a.rgba[i], &a.rgba[i] + 3, &b.rgba[i]);
        return n;
    };
    const size_t whole = differs(all, none);
    float reaches = 1;
    size_t left = 0;
    while (reaches < 20 && !(left = differs(with(reaches), none))) reaches += 0.25f;
    const Image some = with(reaches);
    CHECK(whole > 100 && left > 0 && left < whole);
    for (Mesh& m : s.meshes)  // of one with a fifth of the reach there is as much as with a fifth of the units
        for (const Submesh& u : m.submeshes)
            for (uint32_t i = 0; i < u.indexCount && u.material == uint32_t(fence - s.materials.begin()); ++i) m.vertices[m.indices[u.firstIndex + i]].color[3] = 51;
    CHECK(differs(with(reaches * 5), some) == 0);
}

TEST(what_is_far_is_graded_less) {
    Look look;
    look.grading.desaturate = 0.5f, look.grading.multiply = {0.5f, 1, 0.5f};
    look.depthOfField = {0, 100, 300, 0.5f};
    const Vec3 c{0.4f, 0.2f, 0.6f};
    const Vec3 whole = finishColor(c, 200, 0, false, finishTerms(look, {}));
    look.gradedLess = 1;
    const FinishTerms f = finishTerms(look, {});
    const float gray = 0.4f * 0.33f + 0.2f * 0.59f + 0.6f * 0.11f;
    const Vec3 plain = lerp(c, {gray, gray, gray}, 0.5f);
    CHECK(length(finishColor(c, 100, 0, false, f) - whole) < 1e-5f);
    CHECK(length(finishColor(c, 200, 0, false, f) - lerp(whole, plain, 0.25f)) < 1e-5f);
    CHECK(length(finishColor(c, 9000, 0, false, f) - lerp(whole, plain, 0.5f)) < 1e-5f && length(finishColor(c, 0, 0, false, f) - lerp(whole, plain, 0.5f)) < 1e-5f);
    look.gradedLess = 8;
    CHECK(length(finishColor(c, 9000, 0, false, finishTerms(look, {})) - plain) < 1e-5f);
    CHECK(length(finishColor({}, 9000, 1, false, f)) < 0.05f);  // light that is only added does not become grey
    CHECK(mix(Look(), look, 0.5f).gradedLess == 4);
}

TEST(surfaces_reflect_what_is_around) {
    // Six faces of one colour each, and a second level that is black.
    Surroundings all;
    all.size = 2, all.mips = 2;
    for (int face = 0; face < 6; ++face)
        for (int t = 0; t < 4; ++t) all.rgba.insert(all.rgba.end(), {uint8_t(face * 40), uint8_t(255 - face * 40), 0, 255});
    all.rgba.resize(all.rgba.size() + 6 * 4);
    CHECK(all.offset(1, 5) == 6 * 16 + 5 * 4 && all.rgba.size() == all.offset(1, 6));
    const Vec3 ways[6] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (int face = 0; face < 6; ++face) CHECK_NEAR(lookAround(all, ways[face] * 7, 0).x, float(face * 40) / 255, 1e-5f);
    CHECK(lookAround(all, {1, 0, 0}, 3).y == 0 && lookAround(all, {}, 0).x == 0 && lookAround(Surroundings(), {1, 0, 0}, 0).x == 0);
    // Directions along the texture, on a wall whose picture is mirrored too.
    Vec3 u, v;
    CHECK(alongTexture({0, 0, 1}, {2, 0, 0}, {0, -3, 0}, {1, 0}, {0, 1}, u, v) && u.x == 1 && v.y == -1);
    CHECK(alongTexture({0, 0, 1}, {2, 0, 0}, {0, -3, 0}, {-1, 0}, {0, 1}, u, v) && u.x == -1 && v.y == -1);
    CHECK(!alongTexture({0, 0, 1}, {2, 0, 0}, {0, -3, 0}, {1, 0}, {1, 0}, u, v));
    const Vec4 flat{128 / 255.0f, 128 / 255.0f, 1, 0.5f};
    CHECK_NEAR(leaning(flat, {0, 0, 1}, {1, 0, 0}, {0, 1, 0}).z, 1, 1e-6f);
    CHECK(roughLevel(flat) == 0 && roughLevel({0, 0, 0, 0}) == kRoughLevels - 1 && roughLevel({0, 0, 0.5f, 0}) == 2);
    Environment env;
    env.around.push_back(all);
    Look look;
    CHECK(reflection(env, look, flat, {0, 0, -1}, {0, 0, 1}, {1, 0, 0}, {0, 1, 0}).x == 0);
    look.around = 0, look.exposure = 2;
    CHECK_NEAR(reflection(env, look, flat, {0, 0, -5}, {0, 0, 1}, {1, 0, 0}, {0, 1, 0}).x, 160 / 255.0f / 2, 1e-5f);
    CHECK_NEAR(reflectionOfLit(env, look, flat, {0, 0, -5}, {0, 0, 1}).x, 160 / 255.0f / 2, 1e-5f);  // whatever the exposure
    look.aroundShare = 0.25f;
    CHECK_NEAR(reflection(env, look, flat, {0, 0, -5}, {0, 0, 1}, {1, 0, 0}, {0, 1, 0}).x, 160 / 255.0f / 8, 1e-5f);
}

TEST(drops_of_water_show_what_is_around_them) {
    Surroundings all;  // bright above, dark below, grey at the sides
    all.size = 1, all.mips = 1;
    for (int face = 0; face < 6; ++face) all.rgba.insert(all.rgba.end(), 4, uint8_t(face == 4 ? 255 : face == 5 ? 0 : 100));
    // Three texels: leaning up, straight at the eye, and leaning down; the fourth is not part of the drop.
    const std::vector<uint8_t> slopes{0, 37, 0, 128, 0, 128, 0, 128, 0, 219, 0, 128, 0, 128, 0, 128}, mask{0, 200, 0, 0, 0, 255, 0, 0, 0, 90, 0, 0, 255, 0, 255, 255};
    const std::vector<uint8_t> px = paintDrops(all, slopes, mask);
    CHECK(px.size() == 16 && px[0] == 255 && px[3] == 200 && px[4] == 100 && px[7] == 255 && px[8] == 0 && px[11] == 90 && px[15] == 0);
    CHECK(paintDrops(Surroundings(), slopes, mask)[4] == 0 && paintDrops(all, {1, 2, 3}, mask).empty());
}

TEST(the_panel_of_the_test_level_reflects) {
    Scene s = makeTestLevel();
    for (Material& m : s.materials) m.grazing = {};  // the box has some; see below
    RenderParams p;
    p.width = 64, p.height = 48, p.supersample = 1;
    p.eye = {9.5f, 7.5f, 1.9f};
    p.view = viewFromAngles(p.eye, radians(90), 0);
    const Image with = renderSoftware(s, p);
    p.quality.reflections = false;
    const Image without = renderSoftware(s, p);
    size_t brighter = 0, darker = 0;
    for (size_t i = 0; i < with.rgba.size(); ++i) brighter += with.rgba[i] > without.rgba[i] + 8, darker += with.rgba[i] < without.rgba[i];
    CHECK(brighter > with.rgba.size() / 4 && darker == 0);
    // The box beside it is lit by how its tiles lean: with nothing to reflect some places get darker and others brighter.
    for (uint8_t& v : s.environment.around[0].rgba) v = 0;
    p.eye = {9.2f, 7, 1.2f}, p.view = viewFromAngles(p.eye, radians(90), radians(-10));
    const Image plain = renderSoftware(s, p);
    p.quality.reflections = true;
    const Image leaning = renderSoftware(s, p);
    size_t up = 0, down = 0;
    for (size_t i = 0; i < plain.rgba.size(); ++i) up += leaning.rgba[i] > plain.rgba[i] + 4, down += leaning.rgba[i] + 4 < plain.rgba[i];
    CHECK(up > 500 && down > 20);
    // Its colour changes towards the sides, but not that of the panel, which is not lit.
    for (Material& m : s.materials)
        if (m.reflects && !m.unlit) m.grazing = {0, 0, 0, 1.5f};
    const Image edged = renderSoftware(s, p);
    size_t darker2 = 0, brighter2 = 0;
    for (size_t i = 0; i < edged.rgba.size(); ++i) darker2 += edged.rgba[i] + 8 < leaning.rgba[i], brighter2 += edged.rgba[i] > leaning.rgba[i];
    CHECK(darker2 > 200 && brighter2 == 0);
    for (Material& m : s.materials) m.grazing = {};
    p.eye = {9.5f, 7.5f, 1.9f}, p.view = viewFromAngles(p.eye, radians(90), 0);
    const Image panel = renderSoftware(s, p);
    for (Material& m : s.materials)
        if (m.reflects && m.unlit) m.grazing = {0, 0, 0, 1.5f};
    CHECK(renderSoftware(s, p).rgba == panel.rgba);
    Material m;
    CHECK(grazingShare(m, {0, 5, 0}, {1, 0, 0}) == 0);
    m.grazing.w = 0.5f;
    CHECK(grazingShare(m, {0, 5, 0}, {1, 0, 0}) == 1 && grazingShare(m, {-5, 0, 0}, {1, 0, 0}) == 0);
    CHECK_NEAR(grazingShare(m, {-0.25f, std::sqrt(1 - 0.0625f), 0}, {1, 0, 0}), 0.5f, 1e-5f);
}

TEST(glass_shows_what_is_around_it) {
    Scene s = makeTestLevel();
    RenderParams p;
    p.width = 64, p.height = 48, p.supersample = 1;
    p.eye = {26, 5, 2.8f};
    p.view = viewFromAngles(p.eye, radians(-90), 0);  // at the pane in the second room
    const Image with = renderSoftware(s, p);
    p.quality.reflections = false;
    const Image without = renderSoftware(s, p);
    size_t brighter = 0, darker = 0;
    for (size_t i = 0; i < with.rgba.size(); ++i) brighter += with.rgba[i] > without.rgba[i] + 3, darker += with.rgba[i] < without.rgba[i];
    CHECK(brighter > with.rgba.size() / 10 && darker == 0);
    Material m;
    m.mirror = {1, 1, 1, 0};
    Environment env;
    Look look;
    CHECK(length(reflectionOfGlass(env, look, m, {1, 1, 1}, {1, 0, 0}, {-1, 0, 0})) == 0);  // nothing is known to be there
    env.around.push_back(s.environment.around[0]), look.around = 0;
    const Vec3 all = reflectionOfGlass(env, look, m, {0.5f, 0.5f, 0.5f}, {1, 0, 0}, {-1, 0, 0});
    CHECK(length(all - reflectionOfLit(env, look, {0.5f, 0.5f, 1, 1}, {1, 0, 0}, {-1, 0, 0})) < 1e-4f && length(all) > 0);
    m.mirror.w = 1;
    CHECK(length(reflectionOfGlass(env, look, m, {0.5f, 0.5f, 0.5f}, {1, 0, 0}, {-1, 0, 0}) - all * 0.5f) < 1e-4f);
}
