// Empty cases that guns throw out. They fall, bounce and lie about for a while; they are only to be seen and heard.
#include <algorithm>
#include <cmath>

#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr size_t kMost = 24;
constexpr float kLies = 12;            // seconds; then it is gone (guess, for phones)
constexpr float kShrinks = 0.5f;       // and takes that long about it
constexpr float kSeenWithin = 1000;    // units; one is an inch or two long
constexpr float kGravity = 750, kBounce = 0.35f, kSlides = 0.7f;  // the first two as in the data

struct Case {
    uint32_t mesh = kNone;
    Vec3 at, before, speed;
    Axis axis;
    Vec3 spin;         // about its own axes, radians per second
    float age = 0;
    bool rests = false;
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
            c.age += dt, c.before = c.at;
            if (c.rests) continue;
            c.speed.z -= kGravity * dt;
            const Vec3 to = c.at + c.speed * dt;
            TraceHit hit;
            // Some floors only stop who walks on them.
            if (g.solids().trace(c.at, to, kShotContents | kContentsPlayerClip, hit)) {
                if (!c.sound.empty() && c.age > 0.05f) g.sound(c.sound, hit.position), c.sound.clear();
                const float into = dot(c.speed, hit.normal);
                c.at = hit.position + hit.normal * 0.3f;
                c.speed = (c.speed - hit.normal * into) * kSlides - hit.normal * (into * kBounce);
                c.spin = c.spin * -0.6f;
                if (hit.normal.z > 0.6f && length(c.speed) < 45) {
                    c.rests = true;
                    // On its side.
                    const Vec3 x = normalize(c.axis.x - hit.normal * dot(c.axis.x, hit.normal), {1, 0, 0});
                    c.axis = {x, cross(hit.normal, x), hit.normal};
                }
            } else {
                c.at = to;
                Axis a = c.axis * Axis::fromAngles(c.spin.y * dt, c.spin.z * dt, c.spin.x * dt);
                a.x = normalize(a.x, {1, 0, 0}), a.y = normalize(a.y - a.x * dot(a.x, a.y), {0, 1, 0}), a.z = cross(a.x, a.y);
                c.axis = a;
            }
        }
        cases_.erase(std::remove_if(cases_.begin(), cases_.end(), [](const Case& c) { return c.age > kLies || (!c.rests && c.age > 4); }), cases_.end());
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        const Vec3 eye = g.picture().eye;
        for (const Case& c : cases_) {
            const Vec3 at = lerp(c.before, c.at, ahead);
            if (lengthSq(at - eye) > kSeenWithin * kSeenWithin) continue;
            const float size = clampf((kLies - c.age) / kShrinks, 0, 1);
            Mat4 m;
            const Vec3 rows[4] = {c.axis.x * size, c.axis.y * size, c.axis.z * size, at};
            for (int i = 0; i < 4; ++i) m.m[i * 4] = rows[i].x, m.m[i * 4 + 1] = rows[i].y, m.m[i * 4 + 2] = rows[i].z;
            frame.add(c.mesh, m);
        }
    }

    std::vector<Case> cases_;
};

}  // namespace

std::unique_ptr<GamePart> makeCasingPart() { return std::make_unique<CasingPart>(); }

}  // namespace rage::game
