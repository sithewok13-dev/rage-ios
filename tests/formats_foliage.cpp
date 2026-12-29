// The .bfoliage parser, on a made-up file.
#include <random>

#include "engine/render/cutout.h"
#include "engine/formats/foliage.h"
#include "tests/check.h"
#include "tests/formats_data.h"

using namespace rage;

TEST(foliage_file) {
    const std::vector<uint8_t> good = fake::foliageFile("bush", 10, 20, 0).b;
    FoliageFile f;
    std::string error;
    CHECK(parseFoliage(good.data(), good.size(), f, error));
    CHECK(f.names.size() == 1 && f.names[0] == "bush" && f.types.size() == 2 && f.plants.size() == 3);
    if (f.plants.size() != 3) return;
    CHECK_NEAR(f.types[0].sway, 0.05, 1e-6);
    CHECK(f.types[0].width == 30 && f.types[0].height == 60 && !f.types[0].crossed && f.types[1].crossed);
    CHECK_NEAR(f.types[0].widthVariation, 0.25, 1e-6);
    CHECK(f.plants[0].position[0] == 10 && f.plants[0].position[1] == 20 && f.plants[0].type == 0);
    CHECK(f.plants[1].type == 1 && !f.plants[1].second && f.plants[2].second);
    CHECK_NEAR(f.plants[0].normal[2], 1, 0.01);
    CHECK_NEAR(f.plants[0].turn, 3.14159, 0.001);
    CHECK(foliagePath("game/a/b") == "maps/game/a/b/b.bfoliage");
    CHECK(foliageMaterial("{ width = 3; material = \"plants/bush\"; }") == "plants/bush");
    CHECK(foliageMaterial("{ \"").empty() && foliageMaterial("").empty());
}

TEST(foliage_file_rejects_damage) {
    const std::vector<uint8_t> good = fake::foliageFile("bush", 10, 20, 0).b;
    FoliageFile f;
    std::string error;
    // The four bytes at the end say nothing new.
    for (size_t n = 0; n + 4 < good.size(); ++n) {
        const std::vector<uint8_t> cut(good.begin(), good.begin() + long(n));
        CHECK(!parseFoliage(cut.data(), cut.size(), f, error) && f.plants.empty() && !error.empty());
    }
    CHECK(!parseFoliage(nullptr, 0, f, error));
    std::mt19937 random(3);
    for (int i = 0; i < 20000; ++i) {
        std::vector<uint8_t> bad = good;
        for (int k = 0; k < 3; ++k) bad[random() % bad.size()] = uint8_t(random());
        if (!parseFoliage(bad.data(), bad.size(), f, error)) continue;
        for (const FoliagePlant& p : f.plants) CHECK(p.type < f.types.size());
        for (const FoliageType& t : f.types) CHECK(t.name < f.names.size());
    }
}

TEST(a_card_is_cut_to_what_can_be_seen) {
    // A thin stem in the middle with a broad top.
    constexpr uint32_t w = 64, h = 128;
    std::vector<uint8_t> px(size_t(w) * h * 4);
    const auto seen = [](uint32_t x, uint32_t y) { return y < 32 ? x >= 8 && x < 56 : x >= 30 && x < 34; };
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) px[(size_t(y) * w + x) * 4 + 3] = seen(x, y) ? 255 : 0;
    const auto area = [](const std::vector<Vec4>& all) {
        float a = 0;
        for (const Vec4& r : all) a += r.z * r.w;
        return a;
    };
    const auto one = cutout(px, w, h, 1, 0.03f), few = cutout(px, w, h, 4, 0.03f);
    CHECK(one.size() == 1 && few.size() >= 2 && few.size() <= 4);
    CHECK(area(few) < 0.4f && area(few) < area(one));
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            const float u = (float(x) + 0.5f) / w, v = (float(y) + 0.5f) / h;
            int in = 0;
            for (const Vec4& r : few) in += u > r.x && u < r.x + r.z && v > r.y && v < r.y + r.w;
            CHECK(in <= 1 && (in == 1 || !seen(x, y)));
        }
    CHECK(cutout(std::vector<uint8_t>(px.size()), w, h, 4, 0.03f).empty());
    CHECK(cutout(px, w, h + 1, 4, 0.03f).size() == 1 && cutout(px, 0, h, 4, 0.03f).size() == 1);  // damaged
}
