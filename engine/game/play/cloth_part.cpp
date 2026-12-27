// The sheets of a level, as long as the player can see them.
#include <cmath>

#include "engine/game/play/cloth.h"
#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kMovesWithin = 3500;  // units; farther away it hangs still
constexpr float kSeenWithin = 9000;
constexpr float kOftenWithin = 900;    // farther away it moves in every other step

struct Sheet {
    EntityId id = kNoEntity;
    uint32_t mesh = kNone;
    ClothSheet cloth;
    std::string sound;
    double heard = -10;
    bool ready = false;
    bool seldom = false;
    int since = 0;  // steps ago it moved
};

class ClothPart : public GamePart {
    const char* name() const override { return "cloth"; }

    void begin(Game& g) override {
        Vec3 wind{0, 3, 0};  // a draught
        for (const Entity& e : g.world().entities())
            if (e.className == "idFuncWind") {
                // Guess: how strong it starts, in the units of those that have a wind of their own.
                const float angle = radians(float(e.fields.number("windAngle"))), strong = clampf(float(e.fields.number("windStrengthStartVal", 20)), 0, 60);
                if (std::isfinite(angle)) wind = {std::cos(angle) * strong, std::sin(angle) * strong, 0};
                break;
            }
        for (const Entity& e : g.world().entities()) {
            if (e.className != "idFuncCloth") continue;
            const auto it = g.assets().cloths.find(clothShape(e.fields, *g.assets().decls));
            if (it == g.assets().cloths.end() || it->second == kNone) continue;
            sheets_.push_back({e.id, it->second, ClothSheet(it->first, e.fields, wind), e.fields.text("playerCollisionSound")});
        }
    }

    static bool near(const GameView& v, const Entity& e, float reach, float within) {
        const Vec3 d = e.origin - v.eye;
        const float away = length(d);
        return away < within && dot(d, forwardFromAngles(v.yaw, v.pitch)) > 0.45f * away - reach * 1.5f;
    }

    void step(Game& g, const GameInput&) override {
        if (sheets_.empty()) return;
        const GameView v = g.picture();
        const Vec3 feet = g.playerFeet(), eye = g.playerEye();
        const double now = g.world().seconds();
        bool begun = false;
        for (Sheet& s : sheets_) {
            const Entity* const e = g.world().get(s.id);
            if (!e || !e->present()) {
                s.ready = false, s.cloth.forget();
                continue;
            }
            // It takes longer to hang one up than to move it: not several in one step.
            if ((s.ready && !near(v, *e, s.cloth.reach(), kMovesWithin)) || (!s.ready && (begun || !near(v, *e, s.cloth.reach(), kSeenWithin)))) continue;
            const float away = length(e->origin - eye);
            if (s.ready && s.seldom && ++s.since < 2) continue;
            begun |= !s.ready;
            s.seldom = away > kOftenWithin, s.since = 0;
            balls_.clear();
            const float close = s.cloth.reach() + 60;
            if (away < close)
                for (const float up : {0.15f, 0.55f, 0.95f}) balls_.push_back({lerp(feet, eye, up), 20});
            s.cloth.step({e->origin, e->axis}, balls_, now, s.seldom ? 2 : 1);
            s.ready = true;
            if (s.cloth.touched() && lengthSq(feet - feet_) > 0.25f && now > s.heard + 1.5 && !s.sound.empty()) s.heard = now, g.sound(s.sound, eye);
        }
        feet_ = feet;
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        const GameView v = g.picture();
        for (const Sheet& s : sheets_) {
            const Entity* const e = s.ready ? g.world().get(s.id) : nullptr;
            if (!e || !e->present() || !near(v, *e, s.cloth.reach(), kSeenWithin)) continue;
            s.cloth.pose(!near(v, *e, s.cloth.reach(), kMovesWithin) ? 1 : s.seldom ? (float(s.since) + ahead) / 2 : ahead, palette_);
            frame.pose(frame.add(s.mesh, Mat4()), palette_.data(), palette_.size());
        }
    }

    std::vector<Sheet> sheets_;
    std::vector<ClothSheet::Ball> balls_;
    std::vector<PaletteMatrix> palette_;
    Vec3 feet_;
};

}  // namespace

std::unique_ptr<GamePart> makeClothPart() { return std::make_unique<ClothPart>(); }

}  // namespace rage::game
