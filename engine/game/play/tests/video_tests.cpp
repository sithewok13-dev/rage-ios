// Films on the screens of a level.
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"
#include "tests/screen_film.h"

using namespace rig;
using namespace rage;
using namespace rage::game;

namespace {

std::shared_ptr<const ScreenVideo> film(std::vector<int> greys) {
    std::vector<std::vector<uint8_t>> frames;
    for (const int g : greys) frames.push_back(screen_film::frame({{g}}));
    auto v = std::make_shared<ScreenVideo>();
    std::string error;
    CHECK(v->open(screen_film::film(10, frames), error));
    return v;
}

struct Cinema : Rig {
    Cinema() {
        assets.screens[0] = 7, assets.screens[1] = 3;
        assets.screenPlaces = {{0, {0, 0, 0}, 1e9f}, {1, {0, 0, 0}, 1e9f}};
        assets.screenFilms["video/first.vd5"] = film({-341, 0});
        assets.screenFilms["video/second.vd5"] = film({338});
        CHECK(start(entity("a", "idTarget_PlayVideo", "startOn = true; videoFile = \"video/first.vd5\";\n") + entity("b", "idTarget_PlayVideo", "videoFile = \"video/second.vd5\";\n") +
                    entity("c", "idTarget_PlayVideo", "screenNumber = \"VIDEO2\"; timeOffset = 100; startOn = true; videoFile = \"video/first.vd5\";\n") +
                    entity("d", "idTarget_PlayVideo", "screenNumber = \"VIDEO3\"; startOn = true; videoFile = \"video/none.vd5\";\n")));
    }
    // The grey of what a texture shows, or -1.
    int grey(uint32_t texture) {
        for (int i = 0; i < 2; ++i) frame.clear(), game->draw(frame);
        for (const MovingPicture& p : frame.pictures)
            if (p.texture == texture) return (*p.pixels)[0];
        return -1;
    }
    DynamicFrame frame;
};

}  // namespace

TEST(screens_show_their_films) {
    Cinema r;
    CHECK(r.grey(7) == 0 && r.grey(3) == 128 && r.frame.pictures.size() == 2);
    r.run(0.12);
    const int now = r.grey(7);
    CHECK(now > 40 && now <= 128 && r.grey(3) < 90);  // on its way there: see calmFilm()
    const uint64_t stamp = r.frame.pictures[0].stamp;
    CHECK(r.grey(7) == now && r.frame.pictures[0].stamp == stamp);  // still the same picture
    r.run(0.1);
    CHECK(r.grey(7) < now);  // from the beginning
}

TEST(a_film_does_not_flash) {
    const auto all = [](uint8_t v) { return std::vector<uint8_t>(size_t(ScreenVideo::kSize) * ScreenVideo::kSize * 4, v); };
    std::vector<uint8_t> shown = all(0);
    int pictures = 0, before = 0;
    for (; shown[0] < 250 && pictures < 100; ++pictures) {
        std::vector<uint8_t> next = all(255);
        calmFilm(shown, next, 1);
        CHECK(next[0] > before);
        before = next[0], shown = next;
    }
    CHECK(pictures > 5 && pictures < 60);
    std::vector<uint8_t> a_little = all(uint8_t(before + 2)), late = all(0), small(12, 0);
    calmFilm(shown, a_little, 1), calmFilm(shown, late, 30), calmFilm(shown, small, 1);
    CHECK(a_little[0] == before + 2 && late[0] == 0 && small[0] == 0);  // what changes little, or comes much later, is shown at once
}

TEST(no_screen_is_left_out_when_another_goes_on) {
    Cinema r;
    for (int i = 0; i < 40; ++i) {
        r.run(0.05);
        r.frame.clear(), r.game->draw(r.frame);
        CHECK(r.frame.pictures.size() == 2 && r.frame.pictures[0].texture != r.frame.pictures[1].texture);
    }
}

TEST(another_film_takes_the_screen) {
    Cinema r;
    r.game->world().activate(r.game->world().find("b")->id, kNoEntity);
    r.run(0.1);
    CHECK(r.grey(7) == 254 || r.grey(7) == 255);
    CHECK(r.grey(3) >= 0);
}

TEST(no_pictures_are_made_for_a_screen_out_of_sight) {
    Cinema r;
    const GameView v = r.game->view();
    const auto put = [&](float yaw, float far) { r.assets.screenPlaces = {{0, v.eye + Vec3{std::cos(v.yaw + yaw) * far, std::sin(v.yaw + yaw) * far, 0}, 20}}; };
    put(kPi, 300);
    CHECK(r.grey(7) == -1);  // behind
    put(0, 30000);
    CHECK(r.grey(7) == -1);  // a dot
    put(0.6f, 300);
    CHECK(r.grey(7) == 0);
    put(kPi, 300);
    r.run(0.12);
    CHECK(r.grey(7) == 0);  // what it showed last
    put(0, 300);
    CHECK(r.grey(7) > 40);   // on the way to where the film has come
    CHECK(r.grey(3) == -1);   // hangs nowhere
}
