// Random thumbs: presses everything at any moment, as nobody who knows the game would, and asks for all that the menu can
// do in between. Afterwards it lets go and sees whether the player can still get on. It looks for what ends the app, for
// waits without end and for places that nobody gets out of.
#pragma once
#include <functional>
#include <random>
#include <string>

#include "engine/game/app/haptics.h"
#include "engine/game/app/menu.h"
#include "engine/game/play/cli/bot.h"

namespace rage::game {

class Monkey {
public:
    struct Host {
        std::function<Game&()> game;
        std::function<Bot&()> bot;
        // One picture of the app: `dt` seconds go by with that input. 0: the app stands still behind its menu, and only draws.
        std::function<void(float dt, const GameInput& in)> picture;
        // "save", "last": on from the last save, "anew": the same with the app started again, "entrance": back to where the
        // level was entered, "travel": into the next one, "picture": one is drawn,
        // "another slot": saves there and plays on there, "new game": begun in some slot. False if there is no such thing now.
        std::function<bool(const std::string& what)> menu;
        std::function<void(const std::string&)> say;
    };
    // `wild`: also puts the player beside anything in the level. What it gets into then no player may ever see.
    Monkey(Host host, uint32_t seed, bool wild) : host_(std::move(host)), rng_(seed), wild_(wild) {}
    // Returns how much is wrong.
    int play(double seconds);
    // By every way out of the level that there is now, on foot or by car as it is meant, and back in: can he move each time?
    int commute();

private:
    float roll(float lo, float hi) { return lo + (hi - lo) * float(rng_() >> 8) / float(1 << 24); }  // the same on every machine
    bool chance(float p) { return roll(0, 1) < p; }
    size_t pick(size_t n) { return n ? rng_() % n : 0; }
    Game& game() { return host_.game(); }
    void picture(float dt, const GameInput& in);
    void mood();
    GameInput thumbs(float dt);
    bool openMenu();   // and thumbs all over it; false if it leads to nothing more
    void meddle();     // what the menu and the buttons over the picture do
    void work(Screen& s);
    void leave();      // by any way out of the level there is, wherever he stands
    void board();      // his vehicle, if it is about
    bool leaveBy(EntityId way);  // and has arrived
    void wander();     // beside something in the level
    void goOn();       // what the app does by itself between two pictures
    void look();       // whether anything is no number, or far from everywhere
    bool free();       // whether he can still get on
    void wrong(const std::string& what);

    Host host_;
    std::mt19937 rng_;
    bool wild_;
    int found_ = 0;
    std::string said_;
    double played_ = 0, falls_ = 0, came_ = -1e9;
    bool arrived_ = false;
    Vec3 begun_;        // where, and in which level
    std::string home_;
    // What the thumbs are at.
    enum class Way { Noise, Mash, Arrow, Fight, Still } way_ = Way::Noise;
    float moodFor_ = 0, forward_ = 0, right_ = 0, yaw_ = 0, pitch_ = 0, throttle_ = 0;
    uint32_t held_ = 0;
    float often_ = 0;
    app::Menu menu_;
    app::Settings settings_;
    app::Haptics haptics_;
};

}  // namespace rage::game
