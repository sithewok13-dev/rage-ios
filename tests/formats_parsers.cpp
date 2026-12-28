#include <algorithm>

#include "engine/formats/bimage.h"
#include "engine/formats/decl.h"
#include "engine/formats/inflate.h"
#include "engine/formats/level.h"
#include "engine/formats/material.h"
#include "engine/formats/page_atlas.h"
#include "engine/formats/vt.h"
#include "tests/check.h"
#include "tests/formats_data.h"

using namespace rage;

TEST(inflate_stored_and_fixed_blocks) {
    const uint8_t stored[] = {1, 3, 0, 0xfc, 0xff, 'a', 'b', 'c'};
    uint8_t out[16];
    CHECK(inflateRaw(stored, sizeof stored, out, 3) == InflateResult::Ok && !std::memcmp(out, "abc", 3));
    CHECK(inflateRaw(stored, sizeof stored, out, 2) != InflateResult::Ok);
    CHECK(inflateRaw(stored, sizeof stored - 1, out, 3) == InflateResult::TruncatedInput);
    const uint8_t fixed[] = {0x4b, 0x4c, 0x4a, 0x4e, 0x84, 0x21, 0x00};  // "abc", then a repeat
    CHECK(inflateRaw(fixed, sizeof fixed, out, 12) == InflateResult::Ok && !std::memcmp(out, "abcabcabcabc", 12));
}

TEST(decl_styles) {
    Decl d;
    std::string error;
    CHECK(d.parse("{ edit = { count = 3; name = \"a b\"; } // note\n bumpmap  x/y.tga\n}", error));
    CHECK(d.body().number("edit.count") == 3);
    CHECK(d.body().string("edit.name") == "a b");
    CHECK(d.body().string("bumpmap") == "x/y.tga");
    CHECK(!d.parse("{ a = \"open", error));
}

TEST(proc_tree) {
    ProcFile p;
    std::string error;
    CHECK(parseProc("mapProcFile005 interAreaPortals { 2 0 } nodes { 1 ( 1 0 0 -5 ) -1 -2 }", p, error));
    CHECK(p.areaAt(9, 0, 0) == 0);
    CHECK(p.areaAt(1, 0, 0) == 1);
    CHECK(!parseProc("mapProcFile005 interAreaPortals { 2 0 } nodes { 1 ( 1 0 0 -5 ) -1 -3 }", p, error));
}

TEST(bimage_layout) {
    fake::Bytes b;
    b.be32(0).raw("\x07MIB", 4).be32(0).be32(4).be32(4).be32(0).be32(1).u8(0).be32(3).be32(5).be32(0).u8(0);
    b.be32(0).be32(0).be32(4).be32(4).be32(64);
    for (int i = 0; i < 64; ++i) b.u8(uint32_t(i));
    BImage image;
    CHECK(parseBImage(b.b, image));
    std::vector<uint8_t> px;
    CHECK(image.levels.size() == 1 && decodeBImage(image, image.levels[0], px) && px.size() == 64 && px[5] == 5);
    for (size_t n = 0; n < b.b.size(); ++n)
        CHECK(!parseBImage(std::vector<uint8_t>(b.b.begin(), b.b.begin() + long(n)), image));
}

TEST(water_says_how_its_waves_lie) {
    Vec4 waves[3] = {{1, 1, 0, 0}, {2, 3, 0.5f, 0.25f}, {1, 1, 0.05f, -0.01f}};
    MaterialDecl m;
    CHECK(parseMaterial("w", "{\nstageprogram watersurface\nwavebumpscalebias1 { 5.0, 1.0, -0.0251, 999 }\nwavebumpscalebias3.xy { 0.5, 0.25, 0.0, 0.0 }\n}", m));
    readWaterWaves(m, waves);
    CHECK(waves[0].x == 5 && waves[0].y == 1 && waves[0].z == -0.025f && waves[0].w == 10);
    CHECK(waves[1].x == 2 && waves[1].w == 0.25f);                          // it says nothing of these
    CHECK(waves[2].x == 0.5f && waves[2].y == 0.25f && waves[2].z == 0.05f);  // only how many
}

TEST(materials_find_their_pages) {
    MaterialDecl m;
    CHECK(parseMaterial("maps/x/mega.decl", "{\nstageProgram landUniqueBump\nlandDimensions 64\nlandPageFile \"x\"\n}", m));
    CHECK(m.kind == MaterialKind::Unique && m.pageFile == "x" && m.landDimensions == 64);
    CHECK(parseMaterial("p", "{\nvirtualmapping { 0.25, 0.5, 0.75, 0 }\nusevirtualmapping 1.0\npagetablemap _vmtrpagetable\n}", m));
    CHECK(m.kind == MaterialKind::Vmtr && m.mapping.scaleS == 0.25f && m.mapping.biasS == 0.75f);
    CHECK(parseMaterial("g", "{\nstageprogram basicadd\ntransmap textures/glow\n}", m));
    CHECK(m.kind == MaterialKind::Images && m.mainImage() && *m.mainImage() == "textures/glow");
}

TEST(virtual_texture_page) {
    VtPage page;
    const std::vector<uint8_t> record = fake::greyPage(false, 0, 0, 0, nullptr, nullptr).b;
    CHECK(parseVtPage(record, page));
    std::vector<uint8_t> px(kVtPagePixels * 4);
    CHECK(decodeVtDiffuse(page, px.data()));
    for (size_t i : {size_t(0), kVtPagePixels / 2, kVtPagePixels - 1})
        for (int c = 0; c < 3; ++c) CHECK_NEAR(px[i * 4 + size_t(c)], 64, 2);
    CHECK(!parseVtPage(std::vector<uint8_t>(record.begin(), record.end() - 8), page));
}

TEST(cutting_triangles_at_page_edges) {
    Vertex t[3];
    t[0].uv = {0.1f, 0.1f}, t[1].uv = {0.9f, 0.2f}, t[2].uv = {0.3f, 0.8f};
    for (Vertex& v : t) v.position = {v.uv.x, v.uv.y, 0}, v.normal = {0, 0, 1};
    auto area = [](Vec3 a, Vec3 b, Vec3 c) { return cross(b - a, c - a).z / 2; };
    double sum = 0;
    int pieces = 0;
    CHECK(cutToPages(t, 8, [&](const PagePolygon& p) {
        ++pieces;
        for (int i = 0; i < p.count; ++i) {
            const Vertex& v = p.corners[i];
            CHECK(v.uv.x > -0.02f && v.uv.x < 1.02f && v.uv.y > -0.02f && v.uv.y < 1.02f);
            CHECK_NEAR((v.uv.x + float(p.x)) / 8, v.position.x, 1e-5);  // still the same place in the texture
            if (i >= 2) sum += area(p.corners[0].position, p.corners[i - 1].position, v.position);
        }
    }));
    CHECK(pieces > 10);
    CHECK_NEAR(sum, area(t[0].position, t[1].position, t[2].position), 1e-4);
    // Within a page, or a hair outside it, a triangle stays whole.
    t[0].uv = {0.124f, 0.13f}, t[1].uv = {0.2f, 0.13f}, t[2].uv = {0.2f, 0.2f};
    pieces = 0;
    CHECK(cutToPages(t, 8, [&](const PagePolygon& p) { pieces += p.x == 1 && p.y == 1 && p.count == 3; }));
    CHECK(pieces == 1);
    t[2].uv = {1, 1}, t[0].uv = {0, 0};
    CHECK(!cutToPages(t, 512, [](const PagePolygon&) { CHECK(false); }));
    t[1].uv.x = NAN;
    CHECK(!cutToPages(t, 1, [](const PagePolygon&) { CHECK(false); }));
}

TEST(compressed_alpha) {
    std::vector<uint8_t> px(8 * 8 * 4, 200);
    for (size_t i = 0; i < 64; ++i) px[i * 4 + 3] = uint8_t(i % 8 * 36);
    const Texture t = compressTexture(makeTextureRGBA8("a", 8, 8, px), true);
    CHECK(t.format == TextureFormat::BC3 && t.mips.size() == 4);
    const std::vector<uint8_t> back = decodeMip(t, 0);
    for (size_t i = 0; i < 64; ++i) {
        CHECK_NEAR(back[i * 4 + 3], px[i * 4 + 3], 10);
        CHECK_NEAR(back[i * 4], 200, 6);
    }
}

TEST(parallel_for_visits_all_and_stops) {
    std::vector<int> hits(1000);
    CHECK(parallelFor(hits.size(), [&](size_t i, unsigned) { return ++hits[i], true; }));
    CHECK(std::count(hits.begin(), hits.end(), 1) == 1000);
    CHECK(!parallelFor(10, [](size_t i, unsigned) { return i != 3; }));
    bool threw = false;
    try {
        parallelFor(10, [](size_t, unsigned) -> bool { throw 1; });
    } catch (int) {
        threw = true;
    }
    CHECK(threw);
}
