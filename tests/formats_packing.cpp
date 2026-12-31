// Textures that are packed beside the loading.
#include <atomic>
#include <chrono>
#include <stdexcept>
#include <thread>

#include "engine/formats/page_atlas.h"
#include "engine/formats/texture_packer.h"
#include "tests/check.h"

using namespace rage;

namespace {

Texture noise(uint32_t side, uint32_t seed) {
    std::vector<uint8_t> px(size_t(side) * side * 4);
    for (uint8_t& b : px) b = uint8_t((seed = seed * 1103515245 + 12345) >> 16);
    return makeTextureRGBA8("", side, side, std::move(px));
}

}  // namespace

TEST(textures_packed_beside_the_loading_are_the_same) {
    for (const BlockFormats formats : {BlockFormats::BC, BlockFormats::ETC2}) {
        TexturePacker packer(100000, 100000);  // so that it has to wait, and that the largest is over it alone
        std::vector<Texture> all;
        for (uint32_t i = 0; i < 24; ++i) {
            all.emplace_back();
            all.back().name = "picture " + std::to_string(i);
            if (i % 5 == 4) continue;  // one that is there already, or stays empty
            packer.add(i, noise(i == 7 ? 256 : 8u << (i % 4), i), [=](const Texture& t) { return compressTexture(t, i % 2 == 0, formats); });
        }
        packer.finish(all);
        packer.add(4, noise(32, 4), [=](const Texture& t) { return compressTexture(t, true, formats); });  // and one more
        packer.finish(all);
        CHECK(packer.packed() == 21 && all[4].width == 32);
        all[4].data.clear();
        for (uint32_t i = 0; i < all.size(); ++i) {
            CHECK(all[i].name == "picture " + std::to_string(i));
            if (i % 5 == 4) {
                CHECK(all[i].data.empty());
                continue;
            }
            const Texture alone = compressTexture(noise(i == 7 ? 256 : 8u << (i % 4), i), i % 2 == 0, formats);
            CHECK(all[i].data == alone.data && all[i].format == alone.format && all[i].width == alone.width && all[i].mips.size() == alone.mips.size());
        }
    }
}

TEST(packing_stays_within_its_memory) {
    // Many may wait that hold little; of what they need while they run there is never more than is allowed, or one alone.
    std::atomic<size_t> now{0}, most{0};
    TexturePacker packer(100, 1000);
    std::vector<Texture> all(60);
    for (uint32_t i = 0; i < all.size(); ++i) {
        const size_t needs = i % 10 == 9 ? 300 : 40;
        packer.add(i, 1, needs, [&now, &most, needs, i] {
            const size_t with = now += needs;
            for (size_t was = most; was < with && !most.compare_exchange_weak(was, with);) {}
            CHECK(with <= 100 || with == 300);
            std::this_thread::sleep_for(std::chrono::microseconds(300));
            now -= needs;
            return noise(4, i);
        });
    }
    packer.settle();
    CHECK(now == 0 && most == 300 && all[59].data.empty());
    packer.finish(all);
    for (const Texture& t : all) CHECK(t.width == 4);
}

TEST(large_textures_are_packed_in_strips) {
    const Texture large = noise(2048, 5);
    const Texture packed = compressTexture(large, false, BlockFormats::BC);
    // Where strips meet, and elsewhere: a piece packed alone.
    for (const uint32_t y : {0u, 60u, 64u, 1024u, 2044u}) {
        std::vector<uint8_t> px(16 * 4 * 4);
        for (uint32_t j = 0; j < 4; ++j) std::copy_n(&large.data[(size_t(y + j) * 2048 + 512) * 4], 64, &px[j * 64]);
        const Texture piece = compressTexture(makeTextureRGBA8("", 16, 4, px), false, BlockFormats::BC);
        CHECK(std::equal(piece.data.begin(), piece.data.begin() + 32, packed.data.begin() + std::ptrdiff_t(size_t(y / 4) * 512 + 128) * 8));
    }
}

TEST(packing_that_is_broken_off_drops_what_waits) {
    std::atomic<int> begun{0}, ended{0};
    {
        TexturePacker packer(size_t(1) << 30, size_t(1) << 30);
        for (uint32_t i = 0; i < 200; ++i)
            packer.add(i, noise(4, i), [&](Texture t) {
                ++begun;
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                ++ended;
                return t;
            });
    }
    CHECK(begun == ended);  // nobody is at it any more
    CHECK(begun < 100);
}

TEST(what_goes_wrong_while_packing_comes_out_at_the_end) {
    TexturePacker packer(1000, 1000);
    std::vector<Texture> all(50);
    // The one that adds must not wait for ever for room, either.
    for (uint32_t i = 0; i < all.size(); ++i)
        packer.add(i, noise(16, i), [i](Texture t) {
            if (i == 3) throw std::runtime_error("no memory");
            return t;
        });
    std::string why;
    try {
        packer.finish(all);
    } catch (const std::exception& e) {
        why = e.what();
    }
    CHECK(why == "no memory");
}
