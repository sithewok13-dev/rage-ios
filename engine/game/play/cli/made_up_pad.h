// A controller in the hands of the bot: what it wants to do goes onto sticks and buttons, and through the app's own reading of
// them back to the game. What no button is for, or two things want at once, does not happen. The quick choice of a weapon and
// the screens of a town are still chosen by name; whether a controller gets there is what `reach` and the app's tests are for.
#pragma once
#include <algorithm>
#include <cmath>

#include "engine/game/app/pad_play.h"
#include "engine/game/play/game.h"
#include "engine/game/vehicle/vehicle.h"

namespace rage::game {

class MadeUpPad {
public:
    MadeUpPad() { settings_.crouch = app::Press::Hold; }

    GameInput step(const GameInput& want, Game& g, float dt) {
        const HudState h = g.hud();
        if (g.screen()) return play_.hold(), GameInput();
        app::Pad p;
        app::PadScene s;
        s.inUse = true, s.offer = g.people() && g.people()->offer(), s.driving = g.driving(), s.remote = h.remote, s.seated = h.seated, s.scoped = h.scope;
        GameInput out;
        if (g.rising() && h.rise.on) {
            const auto way = [](uint8_t w) { return w == 1 ? Vec2{0, 1} : w == 2 ? Vec2{1, 0} : w == 3 ? Vec2{0, -1} : w == 4 ? Vec2{-1, 0} : Vec2{}; };
            p.left = way(want.riseLeft), p.right = way(want.riseRight);
            p.leftTrigger = want.riseHold || want.riseHalf ? 1.0f : 0.0f, p.rightTrigger = want.riseHold ? 1.0f : 0.0f;
            play_.rise(p, out);
            return out;
        }
        p.left = pushed({want.right, want.forward}, app::PadPlay::kMoveDead);
        const float fast = 3.0f * dt * settings_.lookScale(true, h.aim > 0.5f);
        const Vec2 turn{-want.yaw / fast, want.pitch / 0.7f / fast};
        if (const float l = length(turn); l > 0) p.right = pushed(turn * (std::sqrt(std::min(1.0f, l)) / l), app::PadPlay::kLookDead);
        p.y = want.use;
        if (s.offer) {
            p = {}, p.a = want.accept, p.b = want.decline && !want.accept;
        } else if (s.driving) {
            float gas = want.throttle;
            if (gas == 0) {
                const DriveInput d = driveFromStick({clampf(want.right, -1, 1), clampf(want.forward, -1, 1)});
                gas = d.throttle, p.left = pushed({d.steer, 0}, app::PadPlay::kMoveDead);
            }
            (gas > 0 ? p.rightTrigger : p.leftTrigger) = trigger(std::fabs(gas));
            p.a = want.boost, p.b = want.handbrake, p.rightShoulder = want.fire, p.leftShoulder = want.nextWeapon;
            cross(p, want.recover, want.heal, want.throwItem, want.nextThrowable);
        } else {
            p.rightTrigger = want.fire ? 1.0f : 0.0f, p.leftTrigger = want.aim || want.gadget ? 1.0f : 0.0f;
            p.a = s.remote ? want.boost : want.jump, p.b = s.remote ? want.handbrake : want.crouch, p.x = want.reload;
            p.leftShoulder = want.throwItem, p.rightShoulder = want.nextWeapon && !tapped_, p.rightStick = want.melee;
            tapped_ = p.rightShoulder;  // it is let go at once, or it would be the quick choice
            cross(p, want.heal, want.previousWeapon, s.scoped ? want.nextScope : want.nextAmmo, want.gadget || want.nextThrowable);
        }
        const app::PadPlay::Read r = play_.read(p, s, settings_, dt, h.aim > 0.5f, out);
        out.right = clampf(r.move.x, -1, 1), out.forward = clampf(r.move.y, -1, 1), out.yaw = r.look.x, out.pitch = r.look.y;
        out.sprint = want.sprint && out.forward > 0.3f;
        out.weapon = want.weapon;
        return out;
    }

private:
    static Vec2 pushed(Vec2 v, float dead) {
        const float l = length(v), to = std::min(1.0f, l);
        return l < 1e-4f ? Vec2{} : v * ((dead + to * (1 - dead)) / l);
    }
    static float trigger(float v) { return v <= 0 ? 0 : app::PadPlay::kTriggerDead + std::min(1.0f, v) * (1 - app::PadPlay::kTriggerDead); }
    // One thumb presses one side of it.
    static void cross(app::Pad& p, bool up, bool down, bool left, bool right) { p.up = up, p.down = !up && down, p.leftward = !up && !down && left, p.rightward = !up && !down && !left && right; }

    app::PadPlay play_;
    app::Settings settings_;
    bool tapped_ = false;
};

}  // namespace rage::game
