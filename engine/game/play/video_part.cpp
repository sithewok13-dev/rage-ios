// Films on the screens of a level. An idTarget_PlayVideo names a film and the screen it is for: there are up to four,
// and the level's surfaces say which one they show. The last one that was started stays.
//
// A film goes on while nobody looks, but its pictures are only made for a screen that can be in sight: in front of the
// eye and not too small. What walls hide is not found out.
//
// Guesses: a film begins again at its end; timeOffset, in milliseconds, is how far into it one begins.
#include <algorithm>

#include "engine/formats/resources.h"
#include "engine/formats/screen_video.h"
#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr size_t kScreens = 4;  // of the six there are; the others belong to menus and to a weapon in the hand

// Whether some place with this screen may be in the picture. Rather yes than no.
bool inSight(const GameAssets& assets, size_t screen, const GameView& view) {
    const Vec3 ahead{std::cos(view.pitch) * std::cos(view.yaw), std::cos(view.pitch) * std::sin(view.yaw), std::sin(view.pitch)};
    const float corner = std::atan(std::tan(view.fovY / 2) * 2.6f);  // of a picture 2.4 times as wide as high
    for (const GameAssets::ScreenPlace& p : assets.screenPlaces) {
        if (p.screen != screen) continue;
        const Vec3 to = p.at - view.eye;
        const float far = length(to);
        if (far <= p.radius * 1.5f) return true;
        const float half = std::asin(p.radius / far);
        if (half > view.fovY * 0.004f && std::acos(clampf(dot(to, ahead) / far, -1, 1)) < corner + half) return true;
    }
    return false;
}

class VideoPart : public GamePart {
public:
    const char* name() const override { return "screens"; }

    void begin(Game& g) override {
        films_ = g.assets().screenFilms;
        for (const Entity& e : g.world().entities()) {
            if (e.className != "idTarget_PlayVideo") continue;
            load(g, e.fields.text("videoFile"));  // now, not in the middle of the game
            if (!known_ && e.fields.boolean("startOn")) show(g, e);
        }
        known_ = true;
    }

    void event(Game& g, const Event& e) override {
        if (e.type != Event::Type::Signal || e.text != "video") return;
        if (const Entity* from = g.world().get(e.entity)) show(g, *from);
    }

    // No more than one goes on at a time, so that they don't all cost something in the same frame.
    void draw(Game& g, DynamicFrame& frame, float) override {
        const double now = g.world().seconds();
        const GameView view = g.view();
        bool made = false;
        const size_t first = turn_;
        for (size_t k = 0; k < kScreens; ++k) {
            const size_t n = (first + k) % kScreens;
            Shown& s = shown_[n];
            const uint32_t texture = g.assets().screens[n];
            if (texture == kNone || s.film.empty()) continue;
            const auto it = films_.find(s.film);
            if (it == films_.end() || !it->second) continue;
            const uint32_t at = it->second->frameAt(now - s.began);
            if ((!s.pixels || (!made && s.at != at)) && inSight(g.assets(), n, view)) {
                auto pixels = std::make_shared<std::vector<uint8_t>>();
                it->second->read(at, *pixels);
                if (s.pixels) calmFilm(*s.pixels, *pixels, (at > s.at ? at - s.at : 1) * 30 / std::max(1u, it->second->framesPerSecond()));
                s.pixels = std::move(pixels), s.at = at, s.stamp = ++stamp_;
                made = true, turn_ = n + 1;
            }
            if (s.pixels) frame.pictures.push_back({texture, s.stamp, s.pixels});
        }
    }

    void state(StateIo& io) override {
        for (Shown& s : shown_) io.io(s.film), io.io(s.began);
        if (!io.reading()) return;
        if (io.failed()) shown_ = {};
        else known_ = true;
    }

private:
    struct Shown {
        std::string film;
        double began = 0;
        uint32_t at = 0;
        uint64_t stamp = 0;
        std::shared_ptr<const std::vector<uint8_t>> pixels;
    };

    void load(Game& g, const std::string& film) {
        if (film.empty()) return;
        const auto [it, fresh] = films_.try_emplace(film);
        if (!fresh || !g.assets().game) return;
        std::vector<uint8_t> data;
        std::string error;
        auto video = std::make_shared<ScreenVideo>();
        if (g.assets().game->readFile(film, data, error) && video->open(std::move(data), error)) it->second = std::move(video);
        else g.log("Screen: " + film + ": " + error);
    }

    void show(Game& g, const Entity& e) {
        // "VIDEO2"; without a number it is the first.
        const std::string where = e.fields.text("screenNumber");
        const size_t n = where.empty() ? 0 : size_t(where.back() - '1');
        if (n >= kScreens) return;
        shown_[n] = Shown();
        shown_[n].film = e.fields.text("videoFile");
        shown_[n].began = g.world().seconds() - clampf(float(e.fields.number("timeOffset")), 0, 1e6f) / 1000;
        load(g, shown_[n].film);
    }

    std::map<std::string, std::shared_ptr<const ScreenVideo>> films_;  // null: not there, or no good
    std::array<Shown, kScreens> shown_;
    bool known_ = false;  // from what was saved
    size_t turn_ = 0;
    uint64_t stamp_ = 0;
};

}  // namespace

std::unique_ptr<GamePart> makeVideoPart() { return std::make_unique<VideoPart>(); }

}  // namespace rage::game
