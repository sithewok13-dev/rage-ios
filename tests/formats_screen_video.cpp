// Films for the screens of a level.
#include <array>

#include "engine/formats/material.h"
#include "engine/formats/screen_video.h"
#include "tests/check.h"
#include "tests/screen_film.h"

using namespace rage;
using screen_film::Colour;

namespace {

std::array<int, 4> pixel(const std::vector<uint8_t>& p, size_t x, size_t y) {
    const size_t i = (y * ScreenVideo::kSize + x) * 4;
    return {p[i], p[i + 1], p[i + 2], p[i + 3]};
}
bool near(std::array<int, 4> a, std::array<int, 4> b) {
    for (size_t i = 0; i < 4; ++i)
        if (std::abs(a[i] - b[i]) > 2) return false;
    return true;
}

}  // namespace

TEST(a_film_shows_its_colours) {
    // Black, white, grey, red, green, blue, side by side.
    const std::vector<uint8_t> squares = screen_film::frame({{-341}, {338}, {0}, {-171, 341, 86}, {0, 171, 341}, {-171, 1, 86}, {0}, {0}});
    ScreenVideo v;
    std::string error;
    CHECK(v.open(screen_film::film(30, {screen_film::frame({{-341}}), squares}), error));
    CHECK(v.frames() == 2 && v.framesPerSecond() == 30);
    std::vector<uint8_t> p;
    CHECK(v.read(0, p) && p.size() == 128 * 128 * 4 && near(pixel(p, 0, 0), {0, 0, 0, 255}) && near(pixel(p, 127, 127), {0, 0, 0, 255}));
    CHECK(v.read(1, p));
    const std::array<std::array<int, 4>, 6> want = {{{0, 0, 0, 255}, {255, 255, 255, 255}, {128, 128, 128, 255}, {255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}}};
    for (size_t i = 0; i < want.size(); ++i) CHECK(near(pixel(p, i * 16 + 8, 8), want[i]) && near(pixel(p, i * 16 + 8, 120), want[i]));
}

TEST(a_screen_has_a_picture_of_its_own) {
    MaterialDecl m;
    CHECK(parseMaterial("textures/common/screen", "{\nstageprogram video_withfog\ntexturemap _video2\n}", m) && m.mainImage() && *m.mainImage() == "_video2");
    CHECK(parseMaterial("textures/common/other", "{\nstageprogram something\ntexturemap _made\n}", m) && !m.mainImage());
}

TEST(a_film_begins_again) {
    ScreenVideo v;
    std::string error;
    const std::vector<uint8_t> f = screen_film::frame({{0}});
    CHECK(v.frameAt(1) == 0);
    CHECK(v.open(screen_film::film(20, {f, f, f}), error));
    CHECK(v.frameAt(0) == 0 && v.frameAt(0.06) == 1 && v.frameAt(0.149) == 2 && v.frameAt(0.151) == 0 && v.frameAt(-5) == 0 && v.frameAt(1e30) == 0);
}

TEST(damaged_films_do_no_harm) {
    const std::vector<uint8_t> good = screen_film::film(30, {screen_film::frame({{-341}, {338, 300, 20}}), screen_film::frame({{0}})});
    ScreenVideo v;
    std::string error;
    std::vector<uint8_t> p;
    for (size_t n = 0; n < good.size(); ++n) CHECK(!v.open({good.begin(), good.begin() + std::ptrdiff_t(n)}, error) && v.frames() == 0 && !error.empty());
    for (size_t i = 0; i < good.size(); ++i)
        for (const int flip : {1, 0x80, 0xff}) {
            std::vector<uint8_t> bad = good;
            bad[i] = uint8_t(bad[i] ^ flip);
            if (!v.open(bad, error)) continue;
            for (uint32_t k = 0; k <= std::min(v.frames(), 4u); ++k) v.read(k, p), CHECK(p.size() == 128 * 128 * 4);
        }
    CHECK(v.open(good, error) && !v.read(2, p));
}
