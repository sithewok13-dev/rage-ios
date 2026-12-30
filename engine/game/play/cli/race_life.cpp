#include "engine/game/play/cli/race_life.h"

#include <cmath>
#include <map>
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

    bool wild(const std::string& name) {
        name_ = name, home_ = g().assets().map;
        if (!readRace(*g().assets().decls, name, def_)) return wrong("there is no such race"), false;
        due_ = certificates();
        std::map<std::string, int> had;
        for (const RaceDef::Prize& p : def_.prizes) had[p.item] = g().story()->count(p.item);
        const bool drove = g().driving();
        // As the boards do: back to the place to start from that is nearest.
        Vec3 from = g().playerFeet();
        const Entity* near = nullptr;
        for (const Entity& e : g().world().entities())
            if (e.className == "idPlayerStart" && (!near || lengthSq(e.origin - from) < lengthSq(near->origin - from))) near = &e;
        if (near) spot_ = near->name, from = near->origin;
        if (!enter()) return false;
        host_.menu(rng_() % 4 ? "travel" : "travel anew");
        if (!there("at first")) return true;
        did_ = "enters";
        // From some moment on he really wants to get there, so that most are seen to their end.
        const float patience = rng_() % 4 ? roll(5, 90) : 1e9f, end = patience < 1e9f ? 1500 : roll(20, 400);
        const bool blown = rng_() % 2 == 0;
        float next = roll(0.1f, 12), turn = 0, blowAt = -1, t = 0;
        int way = 0, overs = 0;
        State was = State::Waiting;
        GameInput in;
        while (race()) {
            const State now = race()->phase();
            if (now == State::Over && was == State::Running) came();
            if (now == State::Over && was != State::Over) ++overs, next = t + (rng_() % 2 ? roll(0, 8) : 30);
            was = now;
            if (g().leaving()) break;
            if (t > end) {
                did_ += ", gives up";
                race()->leave(g());
                break;
            }
            if (now == State::Over && t > patience && rng_() % 200 == 0) {
                // Or he goes before the result is there.
                if (rng_() % 3 == 0) run(roll(0, 6));
                if (certificates() != due_) wrong("has " + std::to_string(certificates()) + " certificates and not " + std::to_string(due_) + " after: " + did_), due_ = certificates();
                if (g().screen()) did_ += ", go", press("go");
                else did_ += ", leaves", race()->leave(g());
                break;
            }
            if (Screen* s = g().screen(); s && rng_() % 60 == 0) did_ += ", again", s->page({874, 402}), s->press("again");
            if ((turn -= dt_) <= 0) turn = roll(1, 9), way = t > patience ? 0 : int(rng_() % 6);
            race()->selfDriving(way < 2, t > patience ? 1.02f : roll(0.4f, 1.1f));
            in = {};
            if (way == 2) in.throttle = 1, in.right = roll(-1, 1), in.boost = rng_() % 3 == 0, in.handbrake = rng_() % 9 == 0;
            if (way == 3) in.throttle = -1, in.right = roll(-1, 1);
            if (way == 4) in.forward = roll(-1, 1), in.right = roll(-1, 1), in.recover = rng_() % 200 == 0;
            in.fire = rng_() % 3 == 0, in.throwItem = rng_() % 30 == 0, in.heal = rng_() % 90 == 0, in.nextWeapon = rng_() % 90 == 0;
            // Around the finish.
            const Race::Racer& me = race()->racers()[0];
            const bool last = def_.type != RaceDef::Type::Rally && me.passed + 1 >= def_.laps * int(race()->course().gates.size());
            if (blown && now == State::Running && blowAt < 0 && last && race()->course().line.length() - me.along < roll(0, 900)) blowAt = t + roll(0, 1.5f);
            if (blowAt >= 0 && t >= blowAt) blowAt = 1e9f, blow();
            if (blowAt >= 0 && blowAt < 1e9f && rng_() % 30 == 0) next = t;
            step(in), t += dt_;
            if (t < next) continue;
            const bool over = now == State::Over;
            next = t + (t > patience && !over ? roll(15, 120) : rng_() % 3 ? roll(0.02f, 25) : roll(0, 0.5f));
            anything(t > patience && !over);
            if (!race() && g().assets().map == home_) break;  // it was over, and the app came back at home
            if (!race()) return wrong("no race any more after: " + did_), true;
            was = race()->phase() == State::Over ? was : race()->phase();
        }
        host_.say("wild: " + did_ + "; " + std::to_string(int(t)) + " s, over " + std::to_string(overs) + " times");
        if (g().assets().map != home_ && !home("after: " + did_)) return true;
        if (certificates() != due_) wrong("at home with " + std::to_string(certificates()) + " certificates and not " + std::to_string(due_) + " after: " + did_);
        if (def_.homeMap.empty() && (g().driving() != drove || length(g().playerFeet() - from) > 400)) {
            const Vec3 p = g().playerFeet();
            wrong("home at " + std::to_string(int(p.x)) + " " + std::to_string(int(p.y)) + " " + std::to_string(int(p.z)) + (g().driving() ? " driving" : " on foot") + ", from " + std::to_string(int(from.x)) + " " +
                  std::to_string(int(from.y)) + " " + std::to_string(int(from.z)) + (drove ? " driving" : " on foot") + " after: " + did_);
        }
        for (const RaceDef::Prize& p : def_.prizes)
            if (const int n = g().story()->count(p.item); n > std::max(1, had[p.item])) wrong("has the prize " + p.item + " " + std::to_string(n) + " times");
        return true;
    }

private:
    int due_ = 0;
    std::string did_, spot_;

    // The race has just ended: what it pays.
    void came() {
        const int place = race()->racers()[0].place;
        if (place >= 1 && place <= 3) due_ += def_.certificates[place - 1];
        did_ += ", comes in " + std::to_string(place) + ".";
        if (certificates() != due_) wrong("has " + std::to_string(certificates()) + " certificates and not " + std::to_string(due_) + " at the finish after: " + did_), due_ = certificates();
    }
    void blow() {
        did_ += ", blown up";
        ProjectileDef bang;
        bang.name = "wreck", bang.blast = 1e6f, bang.blastRadius = 300;
        g().explode(bang, g().car()->vehicle.position() + Vec3{0, 0, 40}, kNoEntity);
    }
    void step(const GameInput& in) {
        const bool late = rng_() % 40 == 0;
        host_.picture(late ? 3 * dt_ : dt_, in);
        const Vec3 p = g().playerFeet();
        if (!std::isfinite(p.x + p.y + p.z)) wrong("the player is nowhere after: " + did_);
        else if (length(p) > 1e6f) wrong("the player is far out after: " + did_);
    }
    void anything(bool hurry) {
        // Whoever wants to get there no longer begins again.
        switch (hurry && rng_() % 5 ? rng_() % 2 : rng_() % (hurry ? 5 : 8)) {
            case 0: did_ += ", menu", menu(roll(0.05f, 2)); break;
            case 1: did_ += ", warned", warn(); break;
            case 2: did_ += ", away", host_.menu("away"); break;
            case 3:
                did_ += ", away behind the menu", menu(0.1f), host_.menu("away");
                if (rng_() % 2) menu(0.1f), host_.menu("away");
                break;
            case 4: did_ += ", blown up?", blow(); break;
            case 5: did_ += ", last save", host_.menu("last"); break;
            case 6: did_ += ", begins again", menu(0.1f), race()->restart(g()); break;
            default:
                did_ += ", stops and leaves", race()->selfDriving(false), menu(0.1f), race()->leave(g());
                if (rng_() % 2) run(0.05f);
        }
    }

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
            return why = enterRace(*g().assets().decls, *g().story(), r.race, uint32_t(rng_()), g().world().map(), spot_) ? "" : "it cannot be started with what he has";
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

bool RaceLife::wild(const Host& host, const std::string& race) const { return Evening(host, rate, seed).wild(race); }
bool RaceLife::play(const Host& host, const std::string& race) const { return Evening(host, rate, seed).play(race); }

}  // namespace rage::game
