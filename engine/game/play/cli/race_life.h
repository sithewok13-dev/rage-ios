// A race as somebody has it on the phone, and not only from the start to the finish: chosen on the board, the app put away while
// the level loads or while the lights are on, the menu in between, left in the middle, taken again, lost, once more, won, and
// back. After each step it is looked at whether all is as it should be.
#pragma once
#include <functional>
#include <string>

#include "engine/game/play/game.h"

namespace rage::game {

struct RaceLife {
    struct Host {
        std::function<Game&()> game;
        // One picture of the app: `dt` seconds go by with that input. 0: behind the menu, where nothing goes on.
        std::function<void(float dt, const GameInput& in)> picture;
        // "travel": into the next level. "travel anew": the app ends while that loads and is started again. "away": it is left
        // now, which saves, ends and is started again. "last": on from the last save, as from the menu. False if that cannot be.
        std::function<bool(const std::string& what)> menu;
        std::function<void()> warn;  // the system wants memory back: gives up what the app gives up then. May be null
        std::function<void(const std::string&)> say, wrong;
    };
    float rate = 60;     // pictures a second
    uint32_t seed = 1;   // when it is left, and so on

    // From anywhere in the campaign, and back to there. False if somebody with that save cannot enter it.
    bool play(const Host& host, const std::string& race) const;
    // The same by somebody who does anything at any moment: drives well, badly, backwards or not at all, is blown up around the
    // finish, goes to the menu, begins again, gives up, puts the app away.
    bool wild(const Host& host, const std::string& race) const;
};

}  // namespace rage::game
