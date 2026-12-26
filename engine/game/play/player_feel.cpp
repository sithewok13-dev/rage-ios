// How the player's own body sounds and what his eyes show when he is badly hurt or out of breath: a heart that beats
// louder and faster, heavy breath, a drone close to death, and red at the edge of the picture (HudState::wounds).
//
// The names of the sounds are the data's; from what health on and how fast are by feel. Nothing of it touches the game.
#include <algorithm>

#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kDt = 1.0f / kTicksPerSecond;
constexpr uint64_t kSound = 1ull << 48;
constexpr float kHeart = 0.45f, kBreath = 0.3f, kDrone = 0.18f;  // shares of the full health, below which each is heard
constexpr float kSlowBeat = 1.0f, kFastBeat = 0.5f, kLubToDub = 0.22f;  // seconds
constexpr float kTires = 5, kRests = 4;  // seconds of running until he pants, and of rest until he does not

class PlayerFeelPart : public GamePart {
public:
    const char* name() const override { return "player's body"; }

    void begin(Game& g) override {
        const Field* p = g.assets().decls ? g.assets().decls->find("playerprops", "player/default") : nullptr;
        const auto sound = [&](const char* key) { return p ? p->text(std::string("edit.sounds.") + key) : std::string(); };
        lub_ = sound("sndHeartBeatLub"), dub_ = sound("sndHeartBeatDub"), heavy_ = sound("sndBreatheHeavy"), panting_ = sound("sndBreatheSprinting"), drone_ = sound("sndAlmostDead");
    }

    void step(Game& g, const GameInput& in) override {
        const Entity* self = g.world().get(g.world().player());
        const bool here = self && self->actor && self->actor->maxHealth > 0 && g.playerAlive() && g.phase() == Game::Phase::Playing && !g.watching();
        const float left = here ? clampf(self->actor->health / self->actor->maxHealth, 0, 1) : 1;
        const float want = clampf((kHeart - left) / kHeart, 0, 1);
        wounds_ += clampf(want - wounds_, -kDt * 0.8f, kDt * 4);
        beat_ = std::max(0.0f, beat_ - kDt * 3);
        if (!here || g.driving()) return quiet(g);
        // The heart.
        if (want > 0) {
            next_ -= kDt;
            if (next_ <= 0) {
                const float whole = kSlowBeat + (kFastBeat - kSlowBeat) * want;
                say(g, second_ ? dub_ : lub_, kSound, false, -9 * (1 - want));
                if (!second_) beat_ = 1;
                next_ = second_ ? std::max(0.1f, whole - kLubToDub) : kLubToDub;
                second_ = !second_;
            }
        } else {
            next_ = 0, second_ = false;
        }
        // The breath: of who is hurt, or has run for long.
        const Vec3 v = g.playerVelocity();
        const bool runs = in.sprint && in.forward > 0.5f && v.x * v.x + v.y * v.y > 200 * 200;
        tired_ = clampf(tired_ + (runs ? kDt / kTires : -kDt / kRests), 0, 1);
        if (tired_ >= 1) pants_ = true;
        if (tired_ <= 0) pants_ = false;
        const std::string& breath = left < kBreath ? heavy_ : pants_ ? panting_ : none_;
        loop(g, breath, breathing_, kSound + 1);
        loop(g, left < kDrone ? drone_ : none_, droning_, kSound + 2);
    }

    void hud(const Game&, HudState& h) override {
        h.wounds = h.film ? 0 : wounds_ * (0.8f + 0.2f * beat_);
    }

private:
    static void say(Game& g, const std::string& sound, uint64_t owner, bool loop, float louder) {
        if (sound.empty()) return;
        SoundCue c;
        c.sound = sound, c.owner = owner, c.loop = loop, c.volumeDb = louder;
        g.sound(c);
    }
    static void loop(Game& g, const std::string& wanted, std::string& now, uint64_t owner) {
        if (wanted == now) return;
        if (!now.empty()) g.silence(owner);
        now = wanted;
        say(g, now, owner, true, 0);
    }
    void quiet(Game& g) {
        loop(g, none_, breathing_, kSound + 1), loop(g, none_, droning_, kSound + 2);
        next_ = 0, second_ = pants_ = false, tired_ = 0;
    }

    std::string lub_, dub_, heavy_, panting_, drone_, breathing_, droning_;
    const std::string none_;
    float wounds_ = 0, beat_ = 0, next_ = 0, tired_ = 0;
    bool second_ = false, pants_ = false;
};

}  // namespace

std::unique_ptr<GamePart> makePlayerFeelPart() { return std::make_unique<PlayerFeelPart>(); }

}  // namespace rage::game
