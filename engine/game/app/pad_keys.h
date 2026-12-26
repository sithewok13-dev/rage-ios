// Turns the state of a controller into steps through a menu: a direction that is held repeats, a button counts once.
#pragma once
#include <cmath>
#include <vector>

namespace rage::app {

enum class MenuKey { Up, Down, Left, Right, Accept, Back, NextTab, PreviousTab, Close };

struct PadState {
    float x = 0, y = 0;  // either stick; right and up are positive
    bool up = false, down = false, left = false, right = false;
    bool accept = false, back = false, close = false, nextTab = false, previousTab = false;
};

class PadKeys {
public:
    // Call when a menu opens or closes: what is held at that moment does nothing until it is let go.
    void hold() { held_ = true; }

    std::vector<MenuKey> update(const PadState& s, float dt) {
        // The stronger direction of the stick; it has to be let go well before the next one.
        const float limit = way_ >= 0 ? 0.35f : 0.55f;
        const bool across = std::fabs(s.x) > std::fabs(s.y);
        const bool now[kKeys] = {s.up || (!across && s.y > limit),   s.down || (!across && s.y < -limit),
                                 s.left || (across && s.x < -limit), s.right || (across && s.x > limit),
                                 s.accept, s.back, s.nextTab, s.previousTab, s.close};
        std::vector<MenuKey> keys;
        bool any = false;
        for (const bool k : now) any |= k;
        if (held_) {
            held_ = any;
            for (int i = 0; i < kKeys; ++i) before_[i] = now[i];
            way_ = -1;
            return keys;
        }
        int way = -1;
        for (int i = 0; i < 4; ++i)
            if (now[i]) way = way < 0 || i == way_ ? i : way;
        if (way != way_) {
            way_ = way, wait_ = kFirst;
            if (way >= 0) keys.push_back(MenuKey(way));
        } else if (way >= 0 && (wait_ -= dt) <= 0) {
            wait_ = kNext;
            keys.push_back(MenuKey(way));
        }
        for (int i = 4; i < kKeys; ++i)
            if (now[i] && !before_[i]) keys.push_back(MenuKey(i));
        for (int i = 0; i < kKeys; ++i) before_[i] = now[i];
        return keys;
    }

private:
    static constexpr int kKeys = 9;
    static constexpr float kFirst = 0.4f, kNext = 0.09f;
    bool before_[kKeys] = {}, held_ = true;
    int way_ = -1;
    float wait_ = 0;
};

}  // namespace rage::app
