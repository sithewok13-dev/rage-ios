// The app is put away at an awkward moment, in the middle of a whole game: somebody comes in, a lift or a door is on its
// way, a job has just changed, something flies, he hangs on a zipline. It saves then, as the app does and only where the app
// would, and this program ends. The next one goes on from that save, and tells what of the player's is not there any more.
// Each such moment comes once: what there has been is written down in a folder.
#pragma once
#ifdef __linux__
#include <unistd.h>

#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>

#include "engine/game/play/campaign.h"
#include "engine/game/play/cli/sudden_ends.h"
#include "engine/game/play/game.h"

namespace rage::game {

class PutAway {
public:
    static constexpr int kCode = 77;  // what this program ends with then

    std::string folder;  // empty: none of this
    void begin(uint32_t seed) {
        seed_ = seed, had_.folder = folder;
        std::ifstream f(folder + "/been");
        for (std::string line; std::getline(f, line);) been_.insert(line), ++count_[line.substr(0, line.rfind('|'))];
    }
    void compare(Game& g, Campaign& c) { had_.compare(g, c); }

    // A line of the log.
    void hear(Game& g, const std::string& map, const std::string& line) {
        if (folder.empty() || !kind_.empty()) return;
        std::istringstream in(line);
        double at = 0;
        std::string what, who;
        if (!(in >> at >> what >> who)) return;
        static const std::map<std::string, int> kMost = {{"Spawned", 12}, {"traverse", 8}, {"MoveStarted", 10}, {"DoorSound", 8}, {"JobChanged", 99}, {"ScriptCall", 12}, {"ScriptTrigger", 8},
                                                         {"says", 4}, {"Shown", 8}, {"Hidden", 6}, {"news", 6}, {"got", 5}, {"throw", 3}, {"Teleported", 3}, {"Died", 5}, {"hint", 3}};
        const auto most = kMost.find(what);
        if (most == kMost.end()) return;
        // What goes on at the other end of the level is not what he would notice.
        if (what == "MoveStarted" || what == "DoorSound") {
            const Entity* const e = g.world().find(who);
            if (!e || length(e->origin - g.playerFeet()) > 1200) return;
        }
        wish(map, what, who, most->second);
    }
    void look(Game& g, const std::string& map) {
        if (folder.empty() || !kind_.empty()) return;
        for (const std::unique_ptr<Bandit>& b : g.bandits()) {
            const Entity* const e = g.world().get(b->entity());
            if (e && e->present() && !b->dead() && !b->stands() && length(b->feet() - g.playerFeet()) < 2500) wish(map, "comes", e->name, 14);
        }
        if (g.riding()) some(map, "zipline", 4);
        if (g.climbing()) some(map, "ladder", 4);
        if (!g.driving() && !g.playerGrounded()) some(map, "air", 4);
        if (g.driving() && g.car() && g.car()->vehicle.groundedWheels() < 3) some(map, "leap", 5);
        if (!g.flying().empty()) some(map, "flies", 5);
        if (g.hud().remote) some(map, "remote", 3);
        if (g.screen()) some(map, "screen", 4);
    }
    // Whether it is now. Where the app would not save he goes on.
    bool step(Game& g, double dt) {
        if (folder.empty()) return false;
        lived_ += dt;
        if (kind_.empty()) return false;
        wait_ -= dt;
        if (wait_ > 0) return false;
        if (lived_ > 6 && g.canLeave()) return true;
        if (wait_ < -1.5) std::printf("AWAY not then, %s: %s\n", kind_.c_str(), g.canLeave() ? "too soon" : g.whyNot()), kind_.clear();
        return false;
    }
    // It is saved.
    [[noreturn]] void end(Game& g, Campaign& c) {
        had_.wrote("last", g, c);
        std::ofstream(folder + "/been", std::ios::app) << kind_ << "\n";
        std::printf("AWAY %s, %.1f s after it, %.0f s in the campaign\n", kind_.c_str(), after_ - wait_, c.story().playSeconds());
        std::fflush(nullptr);
        ::_exit(kCode);
    }

private:
    void some(const std::string& map, const char* what, int most) {
        const auto n = count_.find(map + "|" + what);
        wish(map, what, std::to_string(n == count_.end() ? 0 : n->second), most);
    }
    void wish(const std::string& map, const std::string& what, const std::string& who, int most) {
        if (lived_ < 4 || !kind_.empty()) return;
        const std::string key = map + "|" + what, all = key + "|" + who;
        if (const auto n = count_.find(key); (n != count_.end() && n->second >= most) || been_.count(all)) return;
        static constexpr double kAfter[] = {0, 0.2, 0.6, 1.5, 3, 5};
        kind_ = all, wait_ = after_ = kAfter[hashBytes(all.data(), all.size(), 1469598103934665603ull + seed_) % 6];
    }

    SuddenEnds had_;
    uint32_t seed_ = 1;
    std::set<std::string> been_;
    std::map<std::string, int> count_;
    std::string kind_;
    double lived_ = 0, wait_ = 0, after_ = 0;
};

}  // namespace rage::game
#endif
