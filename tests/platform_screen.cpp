// What happens to the finished picture: blur, seeing double, and what lies on the glass.
#include <cmath>

#include "engine/render/preview/software_renderer.h"
#include "engine/render/screen.h"
#include "tests/check.h"

using namespace rage;

namespace {

// An empty scene: all of it is sky, whose colour is the same everywhere.
Scene sky(float r, float g, float b) {
    Scene s;
    s.environment.skyColor = {r, g, b};
    return s;
}

uint32_t plain(Scene& s, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    s.textures.push_back(makeTextureRGBA8("plain", 1, 1, {r, g, b, a}, false));
    return uint32_t(s.textures.size() - 1);
}

RenderParams look(const DynamicFrame& f, uint32_t width = 64, uint32_t height = 32) {
    RenderParams p;
    p.width = width, p.height = height, p.threads = 2;
    p.view = viewFromAngles({0, 0, 0}, 0, 0);
    p.dynamic = &f;
    return p;
}

int red(const Image& i, uint32_t x, uint32_t y) { return i.pixel(x, y)[0]; }

}  // namespace

TEST(a_picture_lies_where_it_should_on_any_screen) {
    Scene s = sky(0, 0, 0);
    DynamicFrame f;
    ScreenPicture p;
    p.texture = plain(s, 255, 255, 255, 255);
    p.at = {0.75f, 0.25f}, p.half = {0.125f, 0.125f};
    f.screen.pictures.push_back(p);
    CHECK(f.screen.active());
    Image i = renderSoftware(s, look(f));
    CHECK(red(i, 48, 8) == 255 && red(i, 45, 5) == 255 && red(i, 51, 11) == 255);
    CHECK(red(i, 42, 8) == 0 && red(i, 48, 14) == 0 && red(i, 16, 8) == 0 && red(i, 48, 24) == 0);
    // Moved, then turned by a quarter: what was above is to the right.
    f.screen.pictures[0].at = {0.5f, 0.5f}, f.screen.pictures[0].shift = {0, -0.3f}, f.screen.pictures[0].turn = kPi / 2;
    i = renderSoftware(s, look(f));
    CHECK(red(i, 41, 16) == 255 && red(i, 32, 6) == 0 && red(i, 23, 16) == 0);
    f.screen.pictures[0].strength = 0.5f;
    CHECK_NEAR(red(renderSoftware(s, look(f)), 41, 16), 128, 2);
    f.clear();
    CHECK(!f.screen.active());
}

TEST(a_border_comes_in_from_the_edges) {
    Scene s = sky(1, 1, 1);
    std::vector<uint8_t> px;
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) {
            const uint8_t a = uint8_t(255 - 8 * (x + y));
            px.insert(px.end(), {0, 0, 0, a});
        }
    s.textures.push_back(makeTextureRGBA8("frame", 16, 16, px, false));
    DynamicFrame f;
    ScreenPicture p;
    p.kind = ScreenPicture::Kind::Border, p.texture = 0, p.strength = 0.4f;
    f.screen.pictures.push_back(p);
    Image i = renderSoftware(s, look(f));
    CHECK(red(i, 0, 0) < 40 && red(i, 63, 0) < 40 && red(i, 0, 31) < 40 && red(i, 63, 31) < 40);
    CHECK(red(i, 32, 16) == 255);
    const int before = red(i, 16, 8);
    f.screen.pictures[0].strength = 0.8f;
    i = renderSoftware(s, look(f));
    CHECK(red(i, 16, 8) < before && red(i, 32, 16) > 200);
}

TEST(blur_and_seeing_double) {
    // A white picture over the left half makes an edge to look at; blur works on the scene, so the scene needs one.
    Scene s = sky(0, 0, 0);
    Material m;
    m.name = "card", m.unlit = true;
    s.materials.push_back(m);
    Mesh mesh;
    for (int i = 0; i < 4; ++i) {
        Vertex v;
        v.position = {10, i & 1 ? 0.0f : 40.0f, i & 2 ? 40.0f : -40.0f}, v.normal = {-1, 0, 0}, v.tangent = {0, -1, 0, 1};
        mesh.vertices.push_back(v);
    }
    mesh.indices = {0, 1, 2, 2, 1, 3};
    Submesh u;
    u.indexCount = 6;
    mesh.submeshes.push_back(u);
    s.meshes.push_back(mesh), s.instances.push_back({0, Mat4()});
    finalize(s);
    DynamicFrame f;
    Image i = renderSoftware(s, look(f));
    CHECK(red(i, 30, 16) == 255 && red(i, 33, 16) == 0);
    f.screen.blur = 3;
    i = renderSoftware(s, look(f));
    CHECK(red(i, 30, 16) < 200 && red(i, 33, 16) > 60 && red(i, 4, 16) == 255 && red(i, 60, 16) == 0);
    f.screen.blur = 0, f.screen.doubleVision = {0.1f, 0};
    i = renderSoftware(s, look(f));
    CHECK_NEAR(red(i, 34, 16), 128, 2);
    CHECK_NEAR(red(i, 29, 16), 128, 2);
    CHECK(red(i, 63, 16) == 0 && red(i, 0, 16) == 255);
    f.screen.doubleVision = {}, f.screen.radialReach = 0.5f, f.screen.radialShare = 1, f.screen.radialAt = {0.5f, 0.5f};
    i = renderSoftware(s, look(f));
    CHECK(red(i, 4, 16) == 255 && red(i, 60, 16) == 0);  // nothing white between there and the middle
}

TEST(thick_and_thin_liquids_bend_what_is_behind) {
    Scene s = sky(1, 1, 1);
    DynamicFrame f;
    ScreenPicture p;
    p.kind = ScreenPicture::Kind::Splat, p.texture = plain(s, 128, 128, 0, 0), p.half = {0.2f, 0.2f}, p.color = {0.4f, 0, 0};
    f.screen.pictures.push_back(p);
    const Image i = renderSoftware(s, look(f));
    CHECK_NEAR(red(i, 32, 16), 102, 2);
    CHECK(i.pixel(32, 16)[1] == 0 && red(i, 5, 5) == 255);
    f.screen.pictures[0].kind = ScreenPicture::Kind::Water, f.screen.pictures[0].color = {1, 1, 1}, f.screen.pictures[0].bend = 0.2f;
    CHECK(red(renderSoftware(s, look(f)), 32, 16) == 255);
}

TEST(colour_can_go) {
    Scene s = sky(1, 0, 0);
    DynamicFrame f;
    f.screen.drained = 1;
    CHECK(f.screen.active());
    const Image i = renderSoftware(s, look(f));
    CHECK_NEAR(red(i, 5, 5), 84, 2);
    CHECK(i.pixel(5, 5)[1] == i.pixel(5, 5)[0] && i.pixel(5, 5)[2] == i.pixel(5, 5)[0]);
}

TEST(what_cannot_be_drawn_is_left_out) {
    Scene s = sky(1, 1, 1);
    DynamicFrame f;
    ScreenPicture p;
    p.kind = ScreenPicture::Kind::Ring, p.texture = 77, p.other = 5;
    f.screen.pictures.push_back(p);
    p.texture = plain(s, 0, 0, 0, 255);
    f.screen.pictures.push_back(p);
    p.kind = ScreenPicture::Kind::Plain, p.at.x = std::nanf(""), p.half = {0.1f, 0.1f};
    f.screen.pictures.push_back(p);
    p.at.x = 0.5f, p.half = {0, 0.1f};  // flat
    f.screen.pictures.push_back(p);
    CHECK(red(renderSoftware(s, look(f)), 32, 16) == 255);
    f.screen.clear();
    f.screen.look.exposure = 0, f.screen.lookShare = 0.5f;
    CHECK_NEAR(red(renderSoftware(s, look(f)), 32, 16), 128, 2);
    showScreen(s, f.screen);
    std::string error;
    CHECK(validate(s, &error));
    for (const ScreenPicture& q : f.screen.pictures) CHECK(drawable(q, s.textures.size()));
}

TEST(hot_air_bends_what_is_behind_it) {
    const Mat4 view;  // looks along -z, up is y
    AirBend air;
    air.position = {0, 0, -100}, air.size = 40, air.bend = 1, air.texture = 0;
    ScreenEffects e;
    e.pictures.push_back({});
    const float high = 2 * std::tan(0.5f) * 100;
    showBends({air}, view, {0, 0, 0}, 1, {}, e);
    CHECK(e.pictures.size() == 2 && e.pictures[0].kind == ScreenPicture::Kind::Water);  // under what lies on the glass
    CHECK_NEAR(e.pictures[0].half.x, 20 / high, 1e-4);
    // To the right and above, turned: its middle is where it is seen, on a screen of any shape.
    air.position = {30, 20, -100}, air.turn = 0.7f;
    e.pictures.clear();
    showBends({air}, view, {0, 0, 0}, 1, {}, e);
    CHECK(e.pictures.size() == 1);
    for (const float aspect : {1.0f, 2.2f}) {
        Vec2 c[4];
        screenCorners(e.pictures[0], aspect, c);
        CHECK_NEAR((c[0].x + c[3].x) / 2, 0.5f + 30 / high / aspect, 1e-4);
        CHECK_NEAR((c[0].y + c[3].y) / 2, 0.5f - 20 / high, 1e-4);
    }
    // Behind the eye, behind a wall, without a picture, and nonsense.
    e.pictures.clear();
    showBends({air}, view, {0, 0, 0}, 1, [](Vec3) { return false; }, e);
    AirBend other = air;
    other.position.z = 100;
    AirBend bare = air;
    bare.texture = kNone;
    AirBend odd = air;
    odd.size = std::nanf("");
    showBends({other, bare, odd}, view, {0, 0, 0}, 1, {}, e);
    CHECK(e.pictures.empty());
    showBends(std::vector<AirBend>(100, air), view, {0, 0, 0}, 1, {}, e);
    CHECK(e.pictures.size() == kMostBends);
}

TEST(what_is_far_can_be_out_of_focus) {
    Look l;
    l.depthOfField = {10, 100, 1100, 2};
    CHECK(focusTerms(l, false, 720).most == 0);  // nobody asked for it
    FocusTerms t = focusTerms(l, true, 720);
    CHECK_NEAR(t.level(100), 0, 1e-5);
    CHECK_NEAR(t.level(600), 1, 1e-3);
    CHECK_NEAR(t.level(1e9f), 2, 1e-3);
    CHECK_NEAR(t.level(55), 1, 1e-3);
    CHECK_NEAR(t.level(0), 2, 1e-3);
    // Twice as many lines: twice as many pixels wide, still nothing where it is sharp.
    const FocusTerms big = focusTerms(l, true, 1440);
    CHECK_NEAR(big.level(100), 0, 1e-5);
    CHECK_NEAR(std::exp2(big.level(1e9f)) - 1, 2 * (std::exp2(2.0f) - 1), 1e-2);
    // Ends that make no sense blur nothing on that side.
    l.depthOfField = {0, 0, 0, 3};
    CHECK(focusTerms(l, true, 720).most == 0);
    l.depthOfField = {0, 6564, 4992, 1};
    CHECK(focusTerms(l, true, 720).level(9000) == 0);
    // On the way from a look without it the distances are those of the other.
    Look none;
    const Look half = mix(none, l, 0.5f);
    CHECK_NEAR(half.depthOfField.w, 0.5f, 1e-5);
    CHECK_NEAR(half.depthOfField.y, 6564, 1e-2);
}
