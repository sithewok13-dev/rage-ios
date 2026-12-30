// The random player's app is ended without warning, over and over: the process is killed, and the next one goes on from what
// is in the folder, as the app does. Beside each save it is written down what the player had when it was made, and what had
// come of that a while later if nobody touched anything, so that the next one sees whether anything is there twice.
#pragma once
#ifdef __linux__
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <random>
#include <sstream>
#include <string>

#include "engine/game/app/save_slots.h"
#include "engine/game/play/campaign.h"
#include "engine/game/play/game.h"
#include "engine/game/race/race_part.h"
#include "engine/game/story/save_history.h"

namespace rage::game {

class SuddenEnds {
public:
    struct Had {
        bool known = false;
        std::string map, state;
        double played = 0;
        Vec3 at;
        std::map<std::string, int> things;  // with the money, the rounds in the weapons, and the jobs
    };

    std::string folder;  // of the slots; empty: none of this
    int slot = 0;
    bool armed = false;  // may end at any moment now

    void begin(uint32_t seed) {
        rng_.seed(seed * 7919u + 13);
        std::ifstream(folder + "/slot") >> slot;
    }
    size_t pick(size_t n) { return n ? rng_() % n : 0; }
    double roll(double lo, double hi) { return lo + (hi - lo) * double(rng_() >> 8) / double(1 << 24); }
    void useSlot(int n) { slot = n, std::ofstream(folder + "/slot") << n; }

    // Where the app would go on, and by which of the two answers. False: it cannot.
    bool goOn(Campaign& c, std::string& error) {
        const app::SaveSlots all = app::readSlots(folder);
        const int latest = app::latestSlot(all, slot);
        if (latest < 0) return error = "nothing to go on with", false;
        if (latest != slot) std::printf("ENDS goes on in slot %d, not in %d\n", latest, slot), useSlot(latest);
        const app::SaveSlot& from = all[size_t(slot)];
        if (!from.problem.empty()) std::printf("ENDS WRONG the last save: %s\n", from.problem.c_str());
        c.setSaveFile(from.file);
        const app::SaveSlot sudden = app::suddenOf(from);
        const Had newer = read("sudden"), last = read("last");
        if (sudden.there && !sudden.good) std::printf("ENDS %s there is one for a sudden end, but it is not offered: %.0f s, the last save %.0f s %s\n", newer.known && last.known && newer.played > last.played ? "WRONG" : "note:", sudden.info.playSeconds, from.info.playSeconds, sudden.problem.c_str());
        kind_ = sudden.good && pick(4) ? "sudden" : "last";
        std::printf("ENDS goes on in slot %d from %s%s\n", slot, kind_.c_str(), sudden.good ? ", was asked" : "");
        return kind_ == "sudden" ? c.goBack(sudden.file, error) : c.resume(error, from.goOnWith());
    }

    // Once the level is there, and nothing has gone on in it yet.
    void compare(Game& g, Campaign& c) {
        const Had was = read(kind_), now = of(g, c);
        if (!was.known || std::abs(was.played - now.played) > 0.5) return void(std::printf("ENDS note: nobody wrote down what there was (%.1f s, now %.1f)\n", was.played, now.played));
        tell("at once", was, now, was);
        const Had on = read("later"), later = kind_ == "sudden" ? wait(g, c) : Had();
        if (on.known && later.known && std::abs(on.played - later.played) < 5) tell("later", on, later, now);
    }

    // Written: the real one, that of `kind` "last", or the other one, "sudden".
    void wrote(const char* kind, Game& g, Campaign& c, int to = -1) {
        if (folder.empty()) return;
        const Had had = of(g, c);
        write(kind, had, to < 0 ? slot : to);
        if (*kind == 'l') return sinceLast_ = 0, sinceSudden_ = -1, void(std::filesystem::remove(file("sudden", to < 0 ? slot : to)));
        sinceSudden_ = 0;
        nextSudden_ = roll(1, 30);
        const Had later = wait(g, c);
        if (later.known) write("later", later, slot);
        else std::filesystem::remove(file("later", slot));
    }

    // The save on the way into another level is written. He may be gone before that is there.
    void travelled(Game& g, Campaign& c, const std::string& from) {
        if (folder.empty()) return;
        Had had = of(g, c);
        had.state = "on the way", had.at = {};
        write("last", had, slot), std::filesystem::remove(file("sudden", slot));
        sinceLast_ = 0, sinceSudden_ = -1;
        if (armed && lived_ > 3 && pick(12) == 0) die("on the way from " + from + " to " + c.map());
    }

    // Whether the other one is to be written now. More often than by the app, so that it is at any moment that this can be.
    bool wantsSudden(const Game& g) const { return armed && sinceSudden_ + (sinceSudden_ < 0 ? sinceLast_ + 1 : 0) > nextSudden_ && g.canLeave(); }

    // `state`: only in that one, or at the very end; a word of stateOf().
    void arm(double seconds, const std::string& state) {
        armed = true, most_ = seconds, dies_ = roll(5, seconds * 0.7), in_ = pick(3) ? kStates[pick(std::size(kStates))] : "", lonely_ = pick(4) == 0;
        if (!state.empty()) in_ = state, dies_ = most_, lonely_ = true;
    }
    void step(Game& g, double dt, const std::string& level) {
        if (!armed) return;
        lived_ += dt, sinceLast_ += dt;
        if (sinceSudden_ >= 0) sinceSudden_ += dt;
        const std::string now = stateOf(g, dt);
        // In the state that he waits for, if it comes; and mostly only once there is something to ask about.
        const bool ready = lived_ > most_ || (lived_ > dies_ && (lonely_ || sinceSudden_ >= 0) && (in_.empty() || lived_ > dies_ + most_ / 4)) || (lived_ > 3 && !in_.empty() && now.find(in_) != now.npos && (lonely_ || sinceSudden_ >= 0) && pick(60) == 0);
        if (ready) die(now + " in " + level);
    }
    [[noreturn]] void die(const std::string& where) {
        std::printf("ENDS killed: %s, %.1f s after the last save, %.1f after the other\n", where.c_str(), sinceLast_, sinceSudden_);
        std::fflush(nullptr);
        kill(getpid(), SIGKILL);
        std::abort();
    }

    static std::string stateOf(Game& g, double dt = 1) {
        std::string s = dt > 0 ? "" : "menu ";
        const Race* race = Race::of(g);
        if (race && race->on()) s += "race ";
        if (g.leaving()) s += "leaving ";
        if (!g.playerAlive()) s += "dead ";
        if (g.screen()) s += "screen ";
        if (g.phase() == Game::Phase::Cinematic) s += "film ";
        if (g.driving()) s += "drives ";
        if (g.riding()) s += "zipline ";
        if (!g.driving() && !g.playerGrounded()) s += "air ";
        if (!g.calm() && g.canLeave()) s += "fight ";
        if (const char* why = g.whyNot()) s += std::string("(") + why + ") ";
        return s.empty() ? "calm " : s;
    }

private:
    static constexpr const char* kStates[] = {"menu", "race", "dead", "screen", "film", "drives", "zipline", "air", "fight", "leaving"};

    static Had of(Game& g, Campaign& c) {
        Had h;
        h.known = true, h.map = c.map(), h.state = stateOf(g), h.at = g.playerFeet(), h.played = c.story().playSeconds();
        const HudState hud = g.hud();
        h.things["money"] = hud.money;
        for (const auto& [item, n] : g.inventory().state().items) h.things[item] += n;
        for (const Inventory::Weapon& w : g.inventory().weapons()) {
            ++h.things["has " + w.name];
            if (!w.ammo.empty()) h.things[w.ammo] += w.name == g.inventory().heldName() && !g.driving() ? hud.clip : w.clip;
        }
        for (const Game::OpenJob& j : g.openJobs()) ++h.things[(j.done ? "to hand in: " : "job: ") + j.job];
        return h;
    }
    std::string file(const std::string& kind, int of) const { return folder + "/had" + std::to_string(of) + "." + kind; }
    void write(const std::string& kind, const Had& h, int to) const {
        std::ofstream f(file(kind, to));
        f.precision(12);
        f << h.map << "\n" << h.state << "\n" << h.played << " " << h.at.x << " " << h.at.y << " " << h.at.z << "\n";
        for (const auto& [what, n] : h.things) f << n << " " << what << "\n";
    }
    Had read(const std::string& kind) const {
        Had h;
        std::ifstream f(file(kind, slot));
        if (!std::getline(f, h.map) || !std::getline(f, h.state) || !(f >> h.played >> h.at.x >> h.at.y >> h.at.z)) return h;
        int n = 0;
        for (std::string what; f >> n && f.get() && std::getline(f, what);) h.things[what] = n;
        h.known = true;
        return h;
    }
    // `before`: what he had to begin with. Nothing came to who has no more than that: the other one has used it up.
    static void tell(const char* when, const Had& was, const Had& now, const Had& before) {
        std::string more, less;
        const auto had = [&](const std::string& what) { const auto i = before.things.find(what); return i == before.things.end() ? 0 : i->second; };
        for (const auto& [what, n] : now.things)
            if (const auto i = was.things.find(what); n > (i == was.things.end() ? 0 : i->second) && n > had(what)) more += "; " + what + " " + std::to_string(i == was.things.end() ? 0 : i->second) + " -> " + std::to_string(n);
        for (const auto& [what, n] : was.things)
            if (const auto i = now.things.find(what); n > (i == now.things.end() ? 0 : i->second)) less += "; " + what + " " + std::to_string(n) + " -> " + std::to_string(i == now.things.end() ? 0 : i->second);
        const float far = length(was.at - now.at);
        std::printf("ENDS %s: %s, was \"%s\", is \"%s\", %.0f away, (%.0f %.0f %.0f) and (%.0f %.0f %.0f)%s%s%s%s%s\n", when, now.map.c_str(), was.state.c_str(), now.state.c_str(), double(far), double(was.at.x), double(was.at.y), double(was.at.z), double(now.at.x), double(now.at.y), double(now.at.z), was.map != now.map ? " OTHER LEVEL" : "",
                    more.empty() ? "" : " MORE", more.c_str(), less.empty() ? "" : " LESS", less.c_str());
    }
    // What comes of it if nobody touches anything: a copy of this process sees.
    Had wait(Game& g, Campaign& c) const {
        std::fflush(nullptr);
        g.restThreads();
        const std::string to = folder + "/copy";
        std::filesystem::remove(to);
        const pid_t p = fork();
        if (p == 0) {
            for (int n = 0; n < 12 * 60 && !g.leaving() && !g.failed() && !g.finished(); ++n) g.update(1 / 60.0f, {});
            const Had h = of(g, c);
            SuddenEnds other;
            other.folder = folder;
            other.write("copy", h, 9);
            _exit(0);
        }
        int how = 0;
        if (p > 0) waitpid(p, &how, 0);
        if (p > 0 && how) std::printf("ENDS note: the copy ended with %d\n", how);
        SuddenEnds other;
        other.folder = folder, other.slot = 9;
        const Had h = p > 0 && !how ? other.read("copy") : Had();
        std::filesystem::remove(file("copy", 9));
        return h;
    }

    std::mt19937 rng_;
    std::string kind_ = "last", in_;
    double lived_ = 0, most_ = 0, dies_ = 0, sinceLast_ = 0, sinceSudden_ = -1, nextSudden_ = 5;
    bool lonely_ = false;
};

}  // namespace rage::game
#endif
