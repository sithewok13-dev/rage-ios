// A controller in the hands of the bot: what it wants to do goes onto sticks and buttons, and through the app's own reading of
// them back to the game. What no button is for, or two things want at once, does not happen. The quick choice of a weapon
// is still made by name; whether a controller gets there is what the app's tests are for.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "engine/game/app/pad_play.h"
#include "engine/game/play/game.h"
#include "engine/game/vehicle/vehicle.h"

namespace rage::game {

class MadeUpPad {
public:
    float goesEvery = 0;  // seconds
    int went = 0;

    MadeUpPad() { settings_.crouch = app::Press::Hold; }

    GameInput step(const GameInput& want, Game& g, float dt) {
        const HudState h = g.hud();
        if (g.screen()) return play_.hold(), GameInput();
        // It goes for a moment, every so often, and the game stands still meanwhile: all that he held is let go.
        // Not in the very step in which he presses once for a talk or a screen: he would press again, the bot does not.
        if (goesEvery > 0 && (since_ += dt) > goesEvery) {
            if (want.use || want.accept || want.decline) std::printf("  the controller goes a step later: something is pressed\n");
            else since_ = 0, ++went, play_.hold();
        }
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
    float since_ = 0;
};

// Presses this on a screen with nothing but keys: by its own button, or by going there from one thing to the next, as somebody
// does who sees the frame move. False if it cannot be got at.
inline bool pressByKeys(Screen& screen, const std::string& id) {
    const auto now = [&] { return screen.page({874, 402}); };
    const auto key = [&](PadKey k) { now(), screen.key(k); };
    Page p = now();
    const Widget* w = p.find(id);
    if (id == "close") return key(PadKey::B), true;
    if (!w) return screen.press(id), true;  // nothing that is there, and a press does nothing either
    if (w->kind == Widget::Kind::Tab) {
        for (int n = 0; n < 12 && !w->chosen; ++n) key(PadKey::R), p = now(), w = p.find(id);
        return w && w->chosen;
    }
    static const std::map<std::string, PadKey> kHints = {{"A", PadKey::A}, {"B", PadKey::B}, {"X", PadKey::X}, {"Y", PadKey::Y}, {"LB", PadKey::L}, {"RB", PadKey::R}, {"◀", PadKey::Left}, {"▶", PadKey::Right}};
    if (const auto h = kHints.find(w->hint); h != kHints.end()) return key(h->second), true;
    // Where each direction led from each thing, as far as he has tried.
    std::map<std::string, std::array<std::string, 4>> led;
    for (int n = 0; n < 600; ++n) {
        const std::string at = now().focus;
        // To stand on a line of a list is to choose it; A there already does what it is for: buys it, or starts the race.
        if (at == id) return (p = now(), w = p.find(id)) && w->kind == Widget::Kind::Row && w->chosen ? true : (key(PadKey::A), true);
        // The nearest one from which some direction was not tried yet, and the first step to it.
        std::vector<std::pair<std::string, int>> open = {{at, -1}};
        std::set<std::string> seen = {at};
        int step = -1;
        for (size_t i = 0; i < open.size() && step < 0; ++i) {
            const auto [from, first] = open[i];
            for (int k = 0; k < 4 && step < 0; ++k) {
                const std::string& to = led[from][size_t(k)];
                if (to.empty() || to == id) step = first < 0 ? k : first;
                else if (seen.insert(to).second) open.push_back({to, first < 0 ? k : first});
            }
        }
        if (step < 0) return false;
        key(PadKey(step));
        const std::string to = now().focus;
        led[at][size_t(step)] = to.empty() ? at : to;
    }
    return false;
}

}  // namespace rage::game
