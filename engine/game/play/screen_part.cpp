// What the consoles and monitors of a level show. Each idGuiEntity names a screen with its own small programme, which is
// told what becomes of the entity: that it was set off, or is ready, online, on standby or offline. The pictures are made
// on another thread, one at a time, and only of what is in view and has changed.
//
// Whatever is made elsewhere is taken over a fixed number of steps later, or as soon as it is done if it takes longer. When
// that is may only change what one sees and hears, for the same input has to give the same game.
#include <chrono>
#include <future>

#include "engine/game/play/part.h"
#include "engine/game/world/entities_regime.h"
#include "engine/swf/screen_library.h"

namespace rage::game {
namespace {

constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr float kLoaded = 2500, kDropped = 3500;  // how near one has to be for its files to be read, and how far to let go
constexpr float kSeen = 2000;
constexpr int kReadSteps = 30, kPaintSteps = 3;   // until the work is taken over
constexpr uint32_t kSize = kScreenSize;
constexpr float kLongest = 120;                   // seconds; one that has run for longer stands still or goes round
constexpr size_t kMostScreens = 1000;

using Picture = std::shared_ptr<const std::vector<uint8_t>>;

struct Loaded {
    std::shared_ptr<const ScreenData> data;
    std::unique_ptr<ScreenPlayer> player;
    std::string problem;
};

struct Console {
    EntityId entity = kNoEntity;
    std::string file;
    GameAssets::ConsolePlace place;
    float since = -1;  // seconds since it was set off, or below 0
    int state = 0;     // that the player was told of last
    bool hopeless = false;

    std::future<Loaded> loading;
    int wait = 0;
    std::vector<std::pair<std::string, std::vector<double>>> missed;  // what it was to be told while it was loading
    Loaded now;

    uint64_t painted = 0, version = 0;  // of the player; of the picture
    uint64_t when = 0;                  // the last picture was begun
    Picture picture;
};

class ScreenPart : public GamePart {
public:
    const char* name() const override { return "consoles"; }

    void begin(Game& game) override {
        const GameAssets& assets = game.assets();
        if (!assets.screenFiles) return;
        library_ = std::make_shared<ScreenLibrary>(assets.screenFiles);
        for (const Entity& e : game.world().entities()) {
            const auto place = assets.consoles.find(lowerName(e.name));
            if (e.className != "idGuiEntity" || place == assets.consoles.end()) continue;
            auto c = std::make_unique<Console>();
            c->entity = e.id, c->file = e.fields.text("guiSwf"), c->place = place->second;
            if (const auto it = since_.find(e.id); it != since_.end()) c->since = it->second;
            if (!c->file.empty()) consoles_.push_back(std::move(c));
        }
        since_.clear();
    }

    void event(Game& game, const Event& e) override {
        if (e.type != Event::Type::Signal || (e.text != "screen" && e.text != "screen set off")) return;
        for (const auto& c : consoles_) {
            if (c->entity != e.entity) continue;
            if (e.text == "screen set off") {
                c->since = 0;
                tell(*c, "triggered", {});
            } else if (const int to = int(clampf(e.value, 0, 3)); to != c->state) {
                tell(*c, "changeState", {double(c->state), double(to)});
                c->state = to;
            }
            hear(game, *c);
        }
    }

    void step(Game& game, const GameInput&) override {
        ++steps_;
        const GameView view = game.view();
        const Vec3 forward = Vec3{std::cos(view.yaw), std::sin(view.yaw), 0} * std::cos(view.pitch) + Vec3{0, 0, std::sin(view.pitch)};
        Console* next = nullptr;
        for (const auto& each : consoles_) {
            Console& c = *each;
            if (c.since >= 0) c.since = std::min(c.since + kStep, kLongest);
            const Entity& e = *game.world().get(c.entity);
            const Vec3 to = e.origin + e.axis.toWorld(c.place.middle) - view.eye;
            const float distance = length(to);
            if (c.loading.valid() && --c.wait <= 0 && done(c.loading)) arrive(game, c);
            if (!c.now.player) {
                if (!c.loading.valid() && !c.hopeless && e.present() && distance < kLoaded) load(game, c);
                continue;
            }
            if (distance > kDropped) {
                if (painting_ == &c) painting_ = nullptr;  // what comes of it is thrown away
                c.now = {}, c.picture = nullptr, c.painted = 0;
                continue;
            }
            c.now.player->step(kStep);
            hear(game, c);
            const bool seen = e.present() && distance < kSeen && (distance < 150 || dot(to, forward) > 0.3f * distance);
            if (seen && c.now.player->version() != c.painted && (!next || c.when < next->when)) next = &c;
        }
        // Some take a second or more. The game does not stand still for them; what was there stays until then.
        if (work_.valid() && --paintWait_ <= 0 && done(work_)) finish();
        if (!work_.valid() && next) paint(*next);
    }

    void settle() override {
        for (const auto& c : consoles_)
            if (c->loading.valid()) c->loading.wait();
        if (work_.valid()) work_.wait();
    }

    void draw(Game& game, DynamicFrame& frame, float) override {
        for (const auto& c : consoles_)
            if (c->picture && game.world().get(c->entity)->present()) frame.pictures.push_back({c->place.texture, c->version, c->picture});
    }

    // Only when they were set off: the rest follows from the entities.
    void state(StateIo& io) override {
        uint32_t n = 0;
        for (const auto& c : consoles_) n += c->since >= 0;
        io.io(n);
        if (!io.reading()) {
            for (const auto& c : consoles_)
                if (c->since >= 0) io.io(c->entity), io.io(c->since);
            return;
        }
        for (uint32_t i = 0; i < n && n <= kMostScreens; ++i) {
            EntityId id = kNoEntity;
            float since = 0;
            io.io(id), io.io(since);
            if (io.failed()) return;
            since_[id] = clampf(since, 0, kLongest);
        }
    }

private:
    static void tell(Console& c, const std::string& what, const std::vector<double>& with) {
        if (c.loading.valid()) c.missed.emplace_back(what, with);
        else if (c.now.player) c.now.player->call(what, with);
    }

    // The voices belong to speakers of the level, which say the same.
    static void hear(Game& game, Console& c) {
        if (!c.now.player) return;
        c.now.player->takeRequests();  // see ScreenLogic::use
        for (const std::string& s : c.now.player->takeSounds())
            if (s.rfind("vo/", 0) != 0) {
                const Entity& e = *game.world().get(c.entity);
                game.sound(s, e.origin + e.axis.toWorld(c.place.middle), uint64_t(c.entity));
            }
    }

    void load(Game& game, Console& c) {
        const auto* logic = dynamic_cast<const ScreenLogic*>(game.world().get(c.entity)->logic.get());
        c.state = logic ? int(logic->state()) : 1;
        c.wait = kReadSteps;
        c.missed.clear();
        c.loading = std::async(std::launch::async, [library = library_, &strings = game.assets().strings, file = c.file, state = c.state, since = c.since] {
            Loaded l;
            l.data = library->load(file, l.problem);
            if (!l.data) return l;
            ScreenResources r;
            r.font = [library](const std::string& n) { return library->font(n); };
            r.text = [&strings](const std::string& t) { return strings.get(t); };
            l.player = std::make_unique<ScreenPlayer>(l.data->file, std::move(r));
            l.player->call("setState", {double(state)});
            if (since >= 0) {
                l.player->call("triggered");
                for (float left = since; left > 0; left -= kStep) l.player->step(kStep);
                if (since > 1) l.player->takeSounds();
            }
            return l;
        });
    }

    void arrive(Game& game, Console& c) {
        c.now = c.loading.get();
        if (!c.now.player) {
            c.hopeless = true;
            game.log("screen left dark: " + c.now.problem);
            return;
        }
        if (!c.now.data->problem.empty()) game.log("screen without pictures: " + c.now.data->problem);
        for (const auto& [what, with] : std::exchange(c.missed, {})) c.now.player->call(what, with);
        hear(game, c);
    }

    void paint(Console& c) {
        painting_ = &c, paintWait_ = kPaintSteps;
        c.painted = c.now.player->version(), c.when = steps_;
        c.now.player->draw(drawing_);
        work_ = std::async(std::launch::async, [this, data = c.now.data]() -> Picture {
            painter_.paint(drawing_, data->atlas, kSize, kSize, canvas_);
            auto out = std::make_shared<std::vector<uint8_t>>(canvas_.rgba);
            // The smaller ones behind it, or it shimmers from afar. As long as the colours are times alpha, what is clear does not darken the edges.
            for (size_t size = kSize, from = 0; size > 1; from += size * size * 4, size /= 2) {
                const size_t half = size / 2, to = out->size();
                out->resize(to + half * half * 4);
                for (size_t y = 0; y < half; ++y)
                    for (size_t x = 0; x < half; ++x) {
                        const uint8_t *a = &(*out)[from + (2 * y * size + 2 * x) * 4], *b = a + size * 4;
                        for (int k = 0; k < 4; ++k) (*out)[to + (y * half + x) * 4 + size_t(k)] = uint8_t((a[k] + a[k + 4] + b[k] + b[k + 4] + 2) / 4);
                    }
            }
            // Renderers multiply by alpha themselves.
            for (size_t i = 0; i + 3 < out->size(); i += 4) {
                uint8_t* p = &(*out)[i];
                if (p[3] == 0 || p[3] == 255) continue;
                for (int k = 0; k < 3; ++k) p[k] = uint8_t(std::min(255, (p[k] * 255 + p[3] / 2) / p[3]));
            }
            return out;
        });
    }

    template <class T>
    static bool done(const std::future<T>& of) { return of.wait_for(std::chrono::seconds(0)) == std::future_status::ready; }

    void finish() {
        Picture picture = work_.get();
        if (painting_) painting_->picture = std::move(picture), ++painting_->version;
        painting_ = nullptr;
    }

    std::shared_ptr<ScreenLibrary> library_;
    std::vector<std::unique_ptr<Console>> consoles_;
    std::map<EntityId, float> since_;  // from a save, until begin()
    uint64_t steps_ = 0;
    Console* painting_ = nullptr;
    int paintWait_ = 0;
    ScreenPainter painter_;
    ScreenDrawing drawing_;
    ScreenCanvas canvas_;
    std::future<Picture> work_;  // last: it is waited for before what it uses goes
};

}  // namespace

std::unique_ptr<GamePart> makeScreenPart() { return std::make_unique<ScreenPart>(); }

}  // namespace rage::game
