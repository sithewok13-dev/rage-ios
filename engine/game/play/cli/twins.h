// Whether a level is the same for who has come to it in one go, as in the app, as for who loads the save that is made on
// the way. At each arrival the player is there twice: one goes on in a copy of this process, the other in a new one with
// that save. Both do the same for a while, and what they tell should be the same, line by line.
#pragma once
#ifdef __linux__
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace rage::game {

class Twins {
public:
    std::string dir;                                // nothing without one
    std::vector<std::string> options;               // for the new process, but for --save
    std::vector<std::string> plan{"trail", "0.5", "try", "arrow", "100", "try", "hunt", "40", "try", "arrow", "60", "state"};

    double every = 0;  // seconds: not at the arrivals but on the way, when a save could be made
    size_t next = 0;
    double from = 0, until = 1e9;
    bool quick = false;

    bool on() const { return !dir.empty() && !copy_; }
    bool copied() const { return copy_; }

    // After the save has been written. True in the copy, which from there on has `save` for its own.
    bool part(const std::string& game, const std::string& from, const std::string& map, const std::string& deeds, std::string& save) {
        namespace fs = std::filesystem;
        const std::string base = dir + "/" + std::to_string(1000 + ++count_).substr(1) + "." + map.substr(map.rfind('/') + 1);
        std::error_code ec;
        fs::create_directories(dir, ec);
        for (const char* which : {".on", ".anew", ".half"}) fs::copy_file(from, base + which + ".sav", fs::copy_options::overwrite_existing, ec);
        std::ofstream(base + ".deeds") << deeds;
        std::fflush(nullptr);
        const auto copy = [&](const std::string& which) {
            const pid_t p = fork();
            if (p != 0) return p;
            if (!std::freopen((base + which + ".txt").c_str(), "w", stdout)) _exit(9);
            std::setvbuf(stdout, nullptr, _IOLBF, 0);
            save = base + which + ".sav", copy_ = true;
            return p;
        };
        const pid_t on = copy(".on");
        if (on == 0) return true;
        if (quick) {
            const pid_t half = copy(".half");
            if (half == 0) return loads = true;
            for (const pid_t p : {on, half})
                if (p > 0) waitpid(p, nullptr, 0);
            for (const char* which : {".on.sav", ".half.sav", ".anew.sav", ".deeds"}) fs::remove(base + which, ec);
            return false;
        }
        const pid_t anew = fork();
        if (anew == 0) {
            if (!std::freopen((base + ".anew.txt").c_str(), "w", stdout)) _exit(9);
            std::vector<std::string> all{"rage_play", game, "continue", "--save", base + ".anew.sav", "--deeds", base + ".deeds"};
            all.insert(all.end(), options.begin(), options.end()), all.insert(all.end(), plan.begin(), plan.end());
            std::vector<char*> argv;
            for (std::string& a : all) argv.push_back(a.data());
            argv.push_back(nullptr);
            execv("/proc/self/exe", argv.data());
            _exit(9);
        }
        for (const pid_t p : {on, anew})
            if (p > 0) waitpid(p, nullptr, 0);
        if (compare(base, map)) return false;
        // Who of them has it: the game, or the test player with what he remembers? Such a one, but with the game loaded.
        const pid_t half = copy(".half");
        if (half == 0) return loads = true;
        if (half > 0) waitpid(half, nullptr, 0);
        const auto h = told(base + ".half.txt");
        std::printf("  loaded by who was there: %s\n", h == told(base + ".anew.txt") ? "as anew, so it is the game" : h == told(base + ".on.txt") ? "as going on, so it is the test player" : "like neither");
        return false;
    }

    int differ = 0;
    bool loads = false;  // the copy is to load the save first

private:
    static std::vector<std::string> told(const std::string& file) {
        std::ifstream in(file);
        std::vector<std::string> all;
        // Not how long something took.
        for (std::string l; std::getline(in, l);)
            if (l.find(" ms") == std::string::npos && l.find(" MB") == std::string::npos && l.find("loaded: ") != 0 && l.find("things of the game") == std::string::npos && l.find("not yet: travel: this is") == std::string::npos) all.push_back(l);
        return all;
    }
    bool compare(const std::string& base, const std::string& map) {
        const std::vector<std::string> a = told(base + ".on.txt"), b = told(base + ".anew.txt");
        size_t n = 0;
        while (n < a.size() && n < b.size() && a[n] == b[n]) ++n;
        const bool same = n == a.size() && n == b.size() && n > 0;
        std::printf("TWINS %s %s: %zu and %zu lines%s\n", base.c_str(), map.c_str(), a.size(), b.size(), same ? ", the same" : "");
        if (same) return true;
        ++differ;
        std::printf("  from line %zu on\n   on:   %s\n   anew: %s\n", n + 1, n < a.size() ? a[n].c_str() : "-", n < b.size() ? b[n].c_str() : "-");
        std::fflush(stdout);
        return false;
    }

    bool copy_ = false;
    int count_ = 0;
};

}  // namespace rage::game
#endif
