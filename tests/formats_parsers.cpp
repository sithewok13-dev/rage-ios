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

// The quick way writes ahead of where it is, but never behind the end, wherever the longest reference lies.
TEST(inflate_stays_within_its_output) {
    int wrong = 0, over = 0;
    for (int letters = 40; letters < 340; ++letters)
        for (int after = 0; after < 24; ++after) {
            std::vector<uint8_t> in, want;
            int bits = 0;
            const auto put = [&](uint32_t v, int n) {  // lowest first
                for (int i = 0; i < n; ++i, ++bits) {
                    if (bits % 8 == 0) in.push_back(0);
                    in.back() = uint8_t(in.back() | (v >> i & 1) << (bits % 8));
                }
            };
            const auto code = [&](uint32_t v, int n) {  // highest first
                for (int i = n; i-- > 0;) put(v >> i, 1);
            };
            const auto letter = [&](int c) { code(uint32_t(0x30 + c), 8), want.push_back(uint8_t(c)); };
            put(1, 1), put(1, 2);  // the last block, with the fixed codes
            for (int i = 0; i < letters; ++i) letter(i * 7 & 127);
            code(0xc0 + 285 - 280, 8), code(9, 5), put(7, 3);  // 258 bytes from 32 before
            for (int i = 0; i < 258; ++i) want.push_back(want[want.size() - 32]);
            for (int i = 0; i < after; ++i) letter(i);
            code(0, 7);
            in.resize(in.size() + 32);
            std::vector<uint8_t> out(want.size() + 32, 0xee);
            wrong += inflateRaw(in.data(), in.size(), out.data(), want.size()) != InflateResult::Ok || std::memcmp(out.data(), want.data(), want.size()) != 0;
            for (size_t i = want.size(); i < out.size(); ++i) over += out[i] != 0xee;
        }
    CHECK(wrong == 0);
    CHECK(over == 0);
}

// inflateRaw has a quick way for the middle of the data, inflateStream has none: they must agree on everything.
TEST(inflate_is_the_same_both_ways) {
    uint32_t seed = 9;
    const auto next = [&](uint32_t n) { return seed = seed * 1664525 + 1013904223, (seed >> 12) % n; };
    for (int round = 0; round < 60; ++round) {
        std::vector<uint8_t> plain, packed;
        uint64_t bits = 0;
        int count = 0;
        const auto put = [&](uint32_t value, int n) {
            for (bits |= uint64_t(value) << count, count += n; count >= 8; bits >>= 8, count -= 8) packed.push_back(uint8_t(bits));
        };
        const auto code = [&](uint32_t value, int n) { while (n--) put(value >> n & 1, 1); };  // codes come from the top
        const auto symbol = [&](uint32_t s) {
            if (s < 144) code(48 + s, 8);
            else if (s < 256) code(400 + s - 144, 9);
            else if (s < 280) code(s - 256, 7);
            else code(192 + s - 280, 8);
        };
        put(1, 1), put(1, 2);
        const size_t size = 200 + next(4000);
        while (plain.size() < size) {
            if (plain.empty() || next(3)) {
                plain.push_back(uint8_t(next(256))), symbol(plain.back());
                continue;
            }
            // Lengths 3 to 10, 11 to 12 and 258; distances 1 to 4 and, with 7 more bits, 257 to 384.
            const uint32_t kind = next(10), length = kind < 8 ? 3 + kind : kind == 8 ? 11 + next(2) : 258;
            symbol(kind < 9 ? 257 + kind : 285);
            if (kind == 8) put(length - 11, 1);
            uint32_t distance = 1 + next(uint32_t(std::min<size_t>(4, plain.size())));
            if (plain.size() > 400 && next(2)) distance = 257 + next(128), code(16, 5), put(distance - 257, 7);
            else code(distance - 1, 5);
            for (uint32_t k = 0; k < length; ++k) plain.push_back(plain[plain.size() - distance]);
        }
        symbol(256);
        if (count) put(0, 8 - count);
        for (int broken = 0; broken < 20; ++broken) {
            std::vector<uint8_t> in = packed;
            if (broken == 1) in.resize(next(uint32_t(in.size())));
            if (broken > 1) in[next(uint32_t(in.size()))] ^= uint8_t(1u << next(8));
            in.shrink_to_fit();
            std::vector<uint8_t> a(plain.size()), b;
            size_t at = 0;
            const auto read = [&](uint8_t* to, size_t most) {
                const size_t n = std::min(most, in.size() - at);
                return std::copy_n(in.begin() + std::ptrdiff_t(at), n, to), at += n, n;
            };
            const InflateResult x = inflateRaw(in.data(), in.size(), a.data(), a.size());
            const InflateResult y = inflateStream(read, plain.size(), [&](const uint8_t* p, size_t n) { return b.insert(b.end(), p, p + n), true; });
            if (!broken) CHECK(x == InflateResult::Ok && y == InflateResult::Ok && a == plain);
            if (x == InflateResult::Ok && y == InflateResult::Ok) CHECK(a == b);
            if (y == InflateResult::Ok) CHECK(x == InflateResult::Ok);
        }
    }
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
