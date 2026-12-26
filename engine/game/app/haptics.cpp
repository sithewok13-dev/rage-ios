#include "engine/game/app/haptics.h"

#include <algorithm>

namespace rage::app {

using Kind = Haptic::Kind;

std::vector<Haptic> Haptics::update(const game::HudState& hud, float dt) {
    std::vector<Haptic> out;
    sinceShot_ += dt, sinceCrash_ += dt;
    if (!known_ || hud.film) {
        last_ = hud, speed_ = hud.speed, boosting_ = false;
        known_ = !hud.film;
        return out;
    }
    if (!last_.dead && hud.dead) {
        out.push_back({Kind::Died, 1});
    } else if (!hud.dead) {
        const float lost = last_.health - hud.health;
        if (lost > 0.5f) out.push_back({Kind::Hurt, clampf(0.35f + lost / 40, 0.35f, 1)});
        const bool sameGun = hud.weapon == last_.weapon && hud.ammo == last_.ammo && !hud.fists;
        if (sameGun && hud.clip < last_.clip && sinceShot_ > 0.045f) {
            // Few rounds, large ones.
            out.push_back({Kind::Shot, hud.clip + hud.reserve > 0 && last_.clip <= 8 ? 0.9f : 0.6f});
            sinceShot_ = 0;
        }
        if (sameGun && hud.clip > last_.clip && last_.reloading) out.push_back({Kind::Loaded, 0.5f});
        if (hud.hitMark > last_.hitMark + 0.2f) out.push_back({hud.killMark ? Kind::Kill : Kind::Hit, hud.killMark ? 0.9f : 0.5f});
        if (hud.offer && !last_.offer) out.push_back({Kind::Notice, 0.6f});
    }
    if (hud.driving && last_.driving) {
        // Brakes take about a second for what a wall takes at once.
        const float fell = speed_ - hud.speed;
        if (fell > 14 && sinceCrash_ > 0.35f) out.push_back({Kind::Crash, clampf(fell / 60, 0.3f, 1)}), sinceCrash_ = 0, speed_ = hud.speed;
        speed_ += (hud.speed - speed_) * std::min(1.0f, dt / 0.1f);
        const bool boost = hud.boost < last_.boost - 1e-4f;
        if (boost && !boosting_) out.push_back({Kind::Boost, 0.7f});
        boosting_ = boost;
    } else {
        speed_ = hud.speed, boosting_ = false;
    }
    last_ = hud;
    return out;
}

}  // namespace rage::app
