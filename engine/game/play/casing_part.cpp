// Empty cases that guns throw out. They fall, bounce and lie about for a while; they are only to be seen and heard.
#include <algorithm>
#include <cmath>

#include "engine/game/play/part.h"
#include "engine/game/play/tumble.h"

namespace rage::game {
namespace {

constexpr size_t kMost = 24;
constexpr float kLies = 12;            // seconds; then it is gone (guess, for phones)
constexpr float kShrinks = 0.5f;       // and takes that long about it
constexpr float kSeenWithin = 1000;    // units; one is an inch or two long
constexpr float kSeenBeyond = 12;      // nearer to the eye it would cover half the picture

struct Case : Tumbling {
    uint32_t mesh = kNone;
    float age = 0;
    std::string sound;  // for when it lands
};

class CasingPart : public GamePart {
    const char* name() const override { return "casings"; }

    void step(Game& g, const GameInput&) override {
        constexpr float dt = 1.0f / kTicksPerSecond;
        for (const Game::SpentCase& s : g.takeSpentCases()) {
            const auto it = g.assets().props.find(s.model);
            if (it == g.assets().props.end() || it->second == kNone || lengthSq(s.at - g.playerEye()) > kSeenWithin * kSeenWithin) continue;
            if (cases_.size() >= kMost) cases_.erase(cases_.begin());
            Case c;
            c.mesh = it->second, c.at = c.before = s.at, c.speed = s.speed;
            c.axis = Axis::fromAngles(g.looks(-1, 1), g.looks(-kPi, kPi), 0);
            c.spin = {g.looks(-6, 6), g.looks(-22, 22), g.looks(-22, 22)};
            // Only those of shot are thick enough to be heard; there is a sound of their own.
            if (s.model.find("shotshell") != std::string::npos) c.sound = "weapon/shotgun/shelldrops";
            cases_.push_back(std::move(c));
        }
        for (Case& c : cases_) {
            c.age += dt;
            TraceHit hit;
            if (!c.step(g.solids(), dt, hit)) continue;
            if (!c.sound.empty() && c.age > 0.05f) g.sound(c.sound, hit.position), c.sound.clear();
            if (!c.rests) continue;
            // On its side.
            const Vec3 x = normalize(c.axis.x - hit.normal * dot(c.axis.x, hit.normal), {1, 0, 0});
            c.axis = {x, cross(hit.normal, x), hit.normal};
        }
        cases_.erase(std::remove_if(cases_.begin(), cases_.end(), [](const Case& c) { return c.age > kLies || (!c.rests && c.age > 4); }), cases_.end());
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        const Vec3 eye = g.picture().eye;
        for (const Case& c : cases_) {
            const float far = lengthSq(c.at - eye);
            if (far > kSeenWithin * kSeenWithin || far < kSeenBeyond * kSeenBeyond) continue;
            frame.add(c.mesh, c.place(ahead, clampf((kLies - c.age) / kShrinks, 0, 1)));
        }
    }

    std::vector<Case> cases_;
};

}  // namespace

std::unique_ptr<GamePart> makeCasingPart() { return std::make_unique<CasingPart>(); }

}  // namespace rage::game
