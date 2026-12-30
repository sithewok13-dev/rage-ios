// What became of every sound that the game asked for, and of what the picture showed of the words: a table, a line each, for
// heard.py. Whoever uses it has to render on the game's thread, and to wait for the recordings. It has to outlive the sound.
#pragma once
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "engine/game/play/game.h"
#include "engine/game/play/game_sound.h"

namespace rage::game {

class Heard {
public:
    explicit Heard(const char* path) : file_(std::fopen(path, "w")) {
        if (file_) std::fputs("#LIFE level asked began ended name group flags owner channel end length done heard crowded away loudest distance words clear beside power under others sample lost\n#SHOWN level from to speaker words sample\n#LOOP level when name owner is\n#SUM level seconds pressed3 pressed6 most\n", file_);
    }
    ~Heard() {
        shown(""), sum();
        if (file_) std::fclose(file_);
    }
    Heard(const Heard&) = delete;
    Heard& operator=(const Heard&) = delete;

    bool open() const { return file_; }

    // A level begins; before GameSound::begin().
    void begin(GameSound& sound, const std::string& level) {
        if (!file_) return;
        shown(""), sum();
        before_ += now_ + 1, now_ = 0;  // each has a clock of its own
        sound.mixer().setMeter(&meter_), meter_.clear();
        level_ = level, names_.clear();
        sound.system().setWitness([this](const SoundSystem::Life& l) { life(l); });
    }

    // The player goes on by himself: whoever speaks is interrupted by that.
    void pressed() { pressed_ = 12; }
    // Four seconds after its owner is dead or gone.
    void leftOver(const std::string& name, const std::string& owner, const char* is) {
        if (file_) std::fprintf(file_, "LOOP\t%s\t%.3f\t%s\t%s\t%s\n", level_.c_str(), before_ + now_, name.c_str(), owner.c_str(), is);
    }

    // After each step was rendered.
    void step(GameSound& sound, Game& g, double seconds) {
        if (!file_) return;
        for (const Entity& e : g.world().entities()) {
            if (size_t(e.id) < names_.size()) continue;
            names_.resize(size_t(e.id) + 1), names_.back() = e.name;
        }
        sound.system().measured(meter_, seconds), now_ = sound.system().clock();
        seconds_ += seconds;
        if (meter_.limiter < 0.708f) pressed3_ += seconds;
        if (meter_.limiter < 0.501f) pressed6_ += seconds;
        most_ = std::max(most_, meter_.peak);
        meter_.clear();
        const HudState h = g.hud();
        const std::string sample = g.people() && !h.subtitle.empty() ? g.people()->subtitle().sample : "";
        if (h.subtitle != words_ || sample != sample_) shown(h.subtitle), speaker_ = h.speaker, sample_ = sample;
        feet_ = g.playerEye(), pressed_ -= pressed_ > 0;
    }

private:
    static const char* text(SoundGroup g) {
        constexpr const char* kNames[] = {"effects", "ambient", "music", "voice", "interface"};
        return g < SoundGroup::Count ? kNames[size_t(g)] : "?";
    }
    static std::string most(const std::map<std::string, double>& of) {
        const std::pair<const std::string, double>* best = nullptr;
        for (const auto& o : of)
            if (!best || o.second > best->second) best = &o;
        char s[32];
        return best ? std::snprintf(s, sizeof s, ":%.1f", best->second), best->first + s : "-";
    }
    static std::string plain(std::string s) {
        for (char& c : s)
            if (c == '\t' || c == '\n' || c == '\r') c = ' ';
        return s.empty() ? "-" : s;
    }
    void life(const SoundSystem::Life& l) {
        std::string flags = l.looping ? "L" : "";
        for (const auto& [is, c] : {std::pair{l.positioned, 'P'}, {l.shout, 'S'}, {l.task, 'T'}, {l.loudspeaker, 'B'}})
            if (is) flags += c;
        const std::string owner = l.owner && l.owner < names_.size() ? names_[l.owner] : std::to_string(l.owner);
        std::string end = l.end;
        if (end == "silenced" || end == "next line") {
            const Vec3 d = l.at - feet_;
            if (pressed_) end = "pressed";
            else if (l.positioned && !l.loudspeaker && std::hypot(d.x, d.y) > 150) end = "walked away";
        }
        std::fprintf(file_, "LIFE\t%s\t%.3f\t%.3f\t%.3f\t%s\t%s\t%s\t%s\t%s\t%s\t%.3f\t%.3f\t%.3f\t%.3f\t%.3f\t%.1f\t%.2f\t%.2f\t%.2f\t%.2f\t%.1f\t%s\t%s\t%s\t%.2f\n", level_.c_str(), before_ + l.asked, l.began < 0 ? -1 : before_ + l.began, before_ + l.ended, plain(l.name).c_str(), text(l.group), plain(flags).c_str(), plain(owner).c_str(), plain(l.channel).c_str(), end.c_str(),
                     l.length, l.done, l.heard, l.crowded, l.away, double(l.level), double(l.away1), l.words, l.clear, l.beside, l.words > 0 ? 10 * std::log10(l.power / l.words + 1e-12) : -120, most(l.under).c_str(), most(l.with).c_str(), plain(l.sample).c_str(), l.lost);
    }
    void shown(const std::string& now) {
        const double clock = before_ + now_;
        if (!words_.empty()) std::fprintf(file_, "SHOWN\t%s\t%.3f\t%.3f\t%s\t%s\t%s\n", level_.c_str(), from_, clock, plain(speaker_).c_str(), plain(words_).c_str(), plain(sample_).c_str());
        words_ = now, from_ = clock;
    }
    void sum() {
        if (file_ && seconds_ > 0) std::fprintf(file_, "SUM\t%s\t%.1f\t%.1f\t%.1f\t%.1f\n", level_.c_str(), seconds_, pressed3_, pressed6_, 20 * std::log10(double(most_) + 1e-6)), std::fflush(file_);
        seconds_ = pressed3_ = pressed6_ = 0, most_ = 0;
    }

    std::FILE* file_;
    Mixer::Meter meter_;
    std::string level_, words_, speaker_, sample_;
    Vec3 feet_;
    int pressed_ = 0;  // steps
    std::vector<std::string> names_;                      // of the entities, by id
    double before_ = 0, now_ = 0, from_ = 0, seconds_ = 0, pressed3_ = 0, pressed6_ = 0;
    float most_ = 0;
};

}  // namespace rage::game
