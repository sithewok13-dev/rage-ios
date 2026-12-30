// Whether the task is still the same for whoever leaves the level at some moment and comes back. Each time that the jobs or
// their notes have changed, a copy of this process goes away and returns to where he last came in, compares, and then walks
// along the arrow for a while, as a trigger on the way may give a note again that has had its turn.
#pragma once
#ifdef __linux__
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "engine/game/play/game.h"

namespace rage::game {

class Revisit {
public:
    struct Task {
        std::string text, job, note, person;  // that the arrow is about
        std::vector<std::string> notes;       // of all jobs
        std::map<std::string, JobState> states;
        bool operator==(const Task& o) const { return job == o.job && note == o.note && person == o.person && notes == o.notes && states == o.states; }
    };
    std::string dir;                // nothing without one
    std::vector<std::string> plan;  // once he is back

    bool on() const { return !dir.empty() && !copy_; }
    bool copied() const { return copy_; }

    static Task read(Game& g) {
        Task t;
        Story& s = *g.story();
        const Objective o = s.objective(g.world());
        t.text = g.hud().objective, t.job = o.job, t.note = o.noteKey, t.person = o.personKey;
        t.notes = s.jobs().notes(), std::sort(t.notes.begin(), t.notes.end());
        t.states = s.jobs().states();
        return t;
    }

    // Every half second. True in the copy, which is to go away and come back.
    bool look(Game& g, std::string& save) {
        if (!g.story() || g.leaving() || g.failed() || !g.playerAlive() || g.screen() || g.story()->visiting() || g.story()->trip()) return still_ = 0, false;
        Task now = read(g);
        if (past_.empty()) {
            std::ifstream in(dir + "/past");  // from the same game before
            for (std::string l; std::getline(in, l);) past_.insert(l);
        }
        for (const std::string& n : now.notes)
            if (past_.insert(n).second) std::ofstream(dir + "/past", std::ios::app) << n << "\n";
        if (!(now == last_)) return last_ = std::move(now), still_ = 0, false;
        if (++still_ != 4) return false;
        const std::string map = g.world().map();
        if (map == doneIn_ && now == done_) return false;
        doneIn_ = map, done_ = now;
        std::fflush(nullptr);
        const std::string base = dir + "/" + std::to_string(1000 + ++count_).substr(1) + "." + map.substr(map.rfind('/') + 1);
        const pid_t p = fork();
        if (p < 0) return false;
        if (p > 0) {
            int how = 0;
            waitpid(p, &how, 0);
            if (!WIFEXITED(how)) std::printf("REVISIT %s ended by signal %d\n", base.c_str(), WTERMSIG(how));
            std::ifstream in(base + ".found");
            for (std::string l; std::getline(in, l);) std::printf("%s\n", l.c_str());
            std::fflush(stdout);
            std::error_code ec;
            std::filesystem::remove(base + ".sav", ec);
            return false;
        }
        alarm(240);  // a thread that did not come along may be waited for
        if (!std::freopen((base + ".txt").c_str(), "w", stdout)) _exit(9);
        std::setvbuf(stdout, nullptr, _IOLBF, 0);
        save = base + ".sav", copy_ = true, base_ = base;
        return true;
    }

    // In the copy.
    void compare(Game& g, const char* when) {
        const Task now = read(g);
        const Task& was = done_;
        for (const std::string& n : was.notes)
            if (!std::count(now.notes.begin(), now.notes.end(), n)) say(when, "the note is gone", n);
        fresh(now, when);
        for (const auto& [job, state] : now.states) {
            const auto it = was.states.find(job);
            if (it == was.states.end() || it->second != state) say(when, "the job is", job + " " + std::to_string(int(state)) + ", was " + (it == was.states.end() ? "none" : std::to_string(int(it->second))));
        }
        if (now.job != was.job || now.note != was.note || now.person != was.person)
            say(when, "the task is", now.job + " / " + now.note + " / " + now.person + ", was " + was.job + " / " + was.note + " / " + was.person);
        std::ofstream(base_ + ".found", std::ios::app) << (found_ ? "" : "REVISIT " + base_ + ": the same " + when + "\n");
    }
    // Notes that were there once, were gone when he left, and are there again.
    void fresh(const Task& now, const char* when) {
        for (const std::string& n : now.notes)
            if (!std::count(done_.notes.begin(), done_.notes.end(), n) && told_.insert(n).second) say(when, past_.count(n) ? "OLD NOTE" : "a new note", n);
    }

private:
    void say(const char* when, const std::string& what, const std::string& of) {
        found_ = true;
        std::ofstream(base_ + ".found", std::ios::app) << "REVISIT " << base_ << " " << when << ": " << what << " " << of << "\n";
    }

    Task last_, done_;
    std::string doneIn_, base_;
    std::set<std::string> past_, told_;
    int still_ = 0, count_ = 0;
    bool copy_ = false, found_ = false;
};

}  // namespace rage::game
#endif
