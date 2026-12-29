#include "engine/game/play/cli/race_life.h"

#include <cmath>
#include <random>

#include "engine/game/race/race_part.h"
#include "engine/game/race/race_screens.h"
#include "engine/game/story/story.h"
#include "engine/game/town/screen.h"

namespace rage::game {
namespace {

using State = Race::State;

class Evening {
public:
    Evening(const RaceLife::Host& host, float rate, uint32_t seed) : host_(host), rng_(seed), dt_(1 / rate) {}

    bool play(const std::string& name) {
        name_ = name, home_ = g().assets().map;
        if (!readRace(*g().assets().decls, name, def_)) return wrong("there is no such race"), false;
        const int had = certificates();
        // Entered twice: the first time he gives up, in the middle.
        if (!enter()) return false;
        if (host_.menu("travel anew"); !there("after the app ended while the level was loading")) return true;
        menu(0.3f), warn();
        if (!until(State::Countdown, 20, "the lights never come")) return true;
        run(roll(0.2f, 2.5f)), menu(0.2f), warn();
        host_.menu("away");
        if (!there("after the app was left at the lights")) return true;
        again();
        if (!until(State::Running, 20, "it never starts")) return true;
        run(roll(3, 20)), menu(0.5f), warn(), run(roll(1, 6));
        const float before = race()->seconds();
        host_.menu("away");
        if (!there("after the app was left in the middle")) return true;
        if (race()->seconds() > before) wrong("the clock went on while the app was away");
        if (!until(State::Running, 20, "it never starts after the app was away")) return true;
        run(roll(2, 12)), race()->leave(g());
        if (!home("after leaving in the middle")) return true;
        if (certificates() != had) wrong("leaving it paid something");

        // The second time to the end: slowly at first.
        if (!enter()) return wrong("it cannot be entered a second time"), true;
        host_.menu("travel");
        if (!there("the second time")) return true;
        const int bad = finish(0.55f, 2);
        if (bad < 0) return true;
        // Once more, by the button.
        press("again");
        if (!there("after \"Race again\"")) return true;
        if (race()->phase() == State::Over) wrong("\"Race again\" does not begin it again");
        const int good = finish(1.06f, 4);
        if (good < 0) return true;
        host_.say("came in " + std::to_string(bad) + ". and " + std::to_string(good) + ".; certificates " + std::to_string(had) + " to " + std::to_string(certificates()));
        int due = 0;
        for (const int place : {bad, good})
            if (place <= 3) due += def_.certificates[place - 1];
        if (certificates() < had || certificates() > had + due) wrong("the certificates are not what was won");
        const int now = certificates();
        press("go");
        if (home("after the race") && certificates() != now) wrong("the certificates changed on the way home");
        return true;
    }

private:
    Game& g() { return host_.game(); }
    Race* race() { return Race::of(g()); }
    float roll(float lo, float hi) { return lo + (hi - lo) * float(rng_() >> 8) / float(1 << 24); }
    int certificates() { return g().story()->count(def_.certificate); }
    void wrong(const std::string& what) { host_.wrong(name_ + ": " + what); }
    void warn() {
        // Not every time: after a second one in a level nothing given up comes back.
        if (host_.warn && rng_() % 3 == 0) host_.warn();
    }

    void run(float seconds, const GameInput& in = {}) {
        for (float t = 0; t < seconds; t += dt_) {
            // Some pictures come late, and are followed by one that is early.
            const bool late = rng_() % 40 == 0;
            host_.picture(late ? 3 * dt_ : dt_, in), t += late ? 2 * dt_ : 0;
            const Vec3 p = g().playerFeet();
            if (!std::isfinite(p.x + p.y + p.z)) return wrong("the player is nowhere");
        }
    }
    void menu(float seconds) {
        for (float t = 0; t < seconds; t += dt_) host_.picture(0, {});
    }
    bool until(State s, float most, const char* else_) {
        for (float t = 0; t < most; t += 0.25f) {
            if (!race()) return wrong("there is no race any more"), false;
            if (race()->phase() == s) return true;
            run(0.25f);
        }
        return wrong(else_), false;
    }

    // As on the board of whoever takes the entries, by its button.
    bool enter() {
        RaceEntry e;
        e.race = def_;
        std::string why;
        const std::unique_ptr<Screen> board = makeRaceBoard({e}, certificates(), [&](const std::string& k) { return k.empty() ? k : g().assets().strings.get(k); }, "", [&](const RaceEntry& r) {
            if (why = g().noWayTo(r.race.map); !why.empty()) return why;
            return why = enterRace(*g().assets().decls, *g().story(), r.race, uint32_t(rng_()), g().world().map(), "") ? "" : "it cannot be started with what he has";
        });
        board->page({874, 402}), board->press("do race");
        if (!why.empty()) return host_.say(name_ + ": " + why), false;
        for (int i = 0; i < 40 && !g().leaving(); ++i) run(0.05f);
        if (!g().leaving()) return wrong("it is entered, but nobody goes there"), false;
        return true;
    }
    bool there(const std::string& when) {
        if (!g().driving()) run(0.1f);
        if (race() && g().driving() && !race()->racers().empty()) return true;
        return wrong("no race " + when), false;
    }
    void again() {
        race()->restart(g());
        run(0.1f);
        if (!race() || race()->phase() != State::Waiting) wrong("the menu does not begin it again");
    }
    // Drives to the end; the place, or -1 if there is none.
    int finish(float skill, int menus) {
        if (!until(State::Running, 20, "it never starts")) return -1;
        race()->selfDriving(true, skill);
        const float most = def_.type == RaceDef::Type::Rally ? 900 : 700;
        for (int step = 0; race() && race()->phase() == State::Running; ++step) {
            if (race()->seconds() > most) return wrong("no end after " + std::to_string(int(most)) + " s"), -1;
            GameInput in;
            in.fire = def_.weapons && step % 3 == 0, in.throwItem = step % 7 == 3, in.heal = step % 5 == 4;
            run(0.4f, in);
            if (menus > 0 && step % 60 == 59) --menus, menu(0.2f), warn();
        }
        if (!race() || race()->phase() != State::Over) return wrong("the race went away before its end"), -1;
        const int place = race()->racers()[0].place;
        for (int i = 0; i < 60 && !g().screen(); ++i) run(0.1f);
        if (!g().screen()) return wrong("the result never shows"), -1;
        return place;
    }
    void press(const char* button) {
        Screen* const s = g().screen();
        if (!s) return wrong("no result to press on");
        s->page({874, 402}), s->press(button);
        run(0.2f);
    }
    bool home(const std::string& when) {
        for (int i = 0; i < 100 && !g().leaving(); ++i) run(0.1f);
        if (!g().leaving()) return wrong("no way home " + when), false;
        host_.menu("travel");
        run(1);
        if (g().assets().map != home_) return wrong("comes home to " + g().assets().map + " " + when), false;
        if (race()) return wrong("still in a race at home " + when), false;
        if (!g().playerAlive()) wrong("dead at home " + when);
        return true;
    }

    const RaceLife::Host& host_;
    std::mt19937 rng_;
    float dt_;
    std::string name_, home_;
    RaceDef def_;
};

}  // namespace

bool RaceLife::play(const Host& host, const std::string& race) const { return Evening(host, rate, seed).play(race); }

}  // namespace rage::game
