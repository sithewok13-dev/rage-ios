// Sprites and glows are only drawn where their picture shows something.
#include <cmath>
#include <memory>
#include <vector>

#include "engine/render/cutout.h"
#include "engine/render/effects.h"
#include "tests/check.h"

using namespace rage;

namespace {

// Two frames beside each other: a spot in the upper left quarter of the first, nothing in the second.
std::vector<uint8_t> frames(uint32_t side, uint8_t light) {
    std::vector<uint8_t> px(size_t(side) * 2 * side * 4, 0);
    for (uint32_t y = 0; y < side; ++y)
        for (uint32_t x = 0; x < side * 2; ++x) {
            uint8_t* p = &px[(size_t(y) * side * 2 + x) * 4];
            p[3] = 255;
            if (x >= side / 8 && x < side / 2 && y >= side / 8 && y < side / 2) p[0] = light;
        }
    return px;
}

}  // namespace

TEST(what_a_picture_shows_is_known_by_frame) {
    const PictureUse adds(frames(64, 200), 128, 64, true), covers(frames(64, 200), 128, 64, false);
    const std::vector<Vec4>* first = adds.pieces({0, 0}, {0.5f, 1});
    CHECK(first && first->size() == 1);
    if (first && first->size() == 1) {
        const Vec4 r = (*first)[0];
        CHECK(r.x > 0 && r.x <= 0.0625f && r.x + r.z >= 0.25f && r.x + r.z < 0.33f && r.y > 0 && r.y + r.w >= 0.5f && r.y + r.w < 0.65f);
    }
    CHECK(adds.pieces({0.5f, 1}, {0, 0}) == first);  // the other way round it is the same part
    const std::vector<Vec4>* second = adds.pieces({0.5f, 0}, {1, 1});
    CHECK(second && second->empty());
    const std::vector<Vec4>* black = covers.pieces({0.5f, 0}, {1, 1});  // which hides what is behind
    CHECK(black && black->size() == 1 && (*black)[0].z == 0.5f);
    CHECK(!adds.pieces({0, 0}, {2, 1}) && !adds.pieces({0, 0}, {0, 0}) && !adds.pieces({NAN, 0}, {1, 1}));
    CHECK(!PictureUse({}, 64, 64, true).pieces({0, 0}, {1, 1}));  // damaged
}

TEST(large_sprites_are_cut_and_stay_where_they_were) {
    std::vector<Material> materials(1);
    materials[0].albedoTexture = 0, materials[0].alphaMode = AlphaMode::Blend, materials[0].glow = 1;
    const Mat4 view = viewFromAngles({0, 0, 0}, 0, 0), all = perspectiveReversedInfinite(radians(65), 2, 1) * view;
    for (const float turn : {0.0f, 0.7f})
        for (const Vec4& rect : {Vec4{0, 0, 0.5f, 1}, Vec4{0.5f, 1, -0.5f, -1}}) {
            std::vector<Sprite> sprites(1);
            Sprite& s = sprites[0];
            s.position = {200, 0, 0}, s.size = 80, s.turn = turn, s.material = 0, s.glow = 1, s.rect = rect;
            SpriteQuads whole, cut;
            materials[0].use = nullptr;
            buildSprites(sprites, materials, view, all, {}, 1, whole);
            materials[0].use = std::make_shared<PictureUse>(frames(64, 200), 128, 64, true);
            buildSprites(sprites, materials, view, all, {}, 1, cut);
            CHECK(whole.quads() == 1 && cut.quads() == 1 && cut.sprites.size() == 1 && cut.sprites[0].count == 1);
            if (whole.quads() != 1 || cut.quads() != 1) continue;
            // Every corner shows what the whole one shows there.
            const auto& w = whole.vertices;
            for (const SpriteVertex& v : cut.vertices) {
                const float a = (v.uv.x - w[0].uv.x) / (w[1].uv.x - w[0].uv.x), b = (v.uv.y - w[0].uv.y) / (w[2].uv.y - w[0].uv.y);
                const Vec3 at = w[0].position + (w[1].position - w[0].position) * a + (w[2].position - w[0].position) * b;
                CHECK(a > -0.001f && a < 1.001f && b > -0.001f && b < 1.001f && length(at - v.position) < 0.01f);
            }
            CHECK(length(cut.vertices[3].position - cut.vertices[0].position) < 0.7f * length(w[3].position - w[0].position));
            s.size = 4;
            buildSprites(sprites, materials, view, all, {}, 1, cut);
            CHECK(cut.quads() == 1 && length(cut.vertices[1].position - cut.vertices[0].position) > 3.9f);  // not worth it
            s.size = 80, s.rect = {0.5f, 0, 0.5f, 1};
            buildSprites(sprites, materials, view, all, {}, 1, cut);
            CHECK(cut.quads() == 0 && cut.sprites.empty());
        }
}
