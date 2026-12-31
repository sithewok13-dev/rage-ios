// How a contest goes: its rounds, what each brings, and what is shown about it. Without a level or a picture; who tells
// it what happens is contest_part.cpp.
#pragma once
#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "engine/core/math.h"
#include "engine/game/town/screen.h"
#include "engine/game/world/state_io.h"

namespace rage::game {

class Contest {
public:
    struct Round {
        std::string name;       // a string key
        std::string onwards;    // the entity to set off when the player goes on
        float seconds = 0, par = 0;  // par 0: no clock
        int score = 0, perScore = 0;
        int prizes = 0;         // dollars won besides
        bool over = false, paid = false;
        int handed = 0;         // of its dollars, once it is paid
        int shots = 0, hits = 0;  // from the hand: with guns and wingsticks. Blows and turrets do not count
        int forScore() const { return score * perScore; }
        // How many dollars there are for being faster than par is a guess: one for each second.
        int forTime() const { return over && par > 0 && seconds < par ? int(par - seconds) : 0; }
        int accuracy() const { return shots > 0 ? int(int64_t(std::min(hits, shots)) * 100 / shots) : 0; }  // percent
        // All of them hits: a hundred dollars. That fewer bring a dollar for each percent is a guess.
        int forAccuracy() const { return over ? accuracy() : 0; }
        int total() const { return forScore() + forTime() + forAccuracy() + prizes; }
    };

    // A round begins. One of the same name as the last goes on with a clock from zero: first only prizes, then enemies.
    void start(const std::string& name, float par, int perScore, int rounds, const std::string& onwards);
    void stop();                 // the clock and the round
    void scored() { if (Round* r = now()) ++r->score; }
    void prize(int dollars) { if (Round* r = now()) r->prizes += dollars; }
    void aimed(int shots, int hits) { if (Round* r = now(); r && !r->over) r->shots += shots, r->hits += hits; }
    void tick(float seconds) { if (!rounds_.empty() && !rounds_.back().over) rounds_.back().seconds += seconds; }
    // The dollars to hand out for the last round; the second time only what was won since.
    int pay();

    bool begun() const { return !rounds_.empty(); }
    bool running() const { return begun() && !rounds_.back().over; }
    const std::vector<Round>& rounds() const { return rounds_; }
    int planned() const { return planned_; }  // rounds in all; 0: unknown
    int total() const;
    void io(StateIo& io, bool aims = true);  // for saving; `aims`: with how often he hit
    // One line for the display while it is running, empty when not.
    std::string line(const std::function<std::string(const std::string&)>& text) const;

private:
    Round* now() { return begun() ? &rounds_.back() : nullptr; }
    std::vector<Round> rounds_;
    int planned_ = 0;
};

// Where to go between the rounds: one place after the other, each only once so many rounds are over.
class ContestWay {
public:
    struct Place {
        Vec3 at;
        int rounds = 0;
        Aabb box = {};  // of its trigger: only who comes through there has passed it
    };
    void set(std::vector<Place> places) { places_ = std::move(places), next_ = 0, before_ = {1e6f, 0, 0}; }
    // The next one for somebody who stands there; null: none now. What he has passed is behind him.
    const Vec3* next(Vec3 feet, int roundsOver);
    bool done() const { return next_ >= places_.size(); }
    size_t passed() const { return next_; }
    void goOnAfter(size_t passed) { next_ = std::min(passed, places_.size()); }  // for somebody who has come so far before

private:
    std::vector<Place> places_;
    size_t next_ = 0;
    Vec3 before_;  // where he was when it was last asked
};

// Something to read and one button.
struct ContestCard {
    std::string title, subtitle, text, button;
    struct Fact {
        std::string name, value;
        Widget::Tone tone = Widget::Tone::Plain;
    };
    std::vector<Fact> facts;
};
using ContestText = std::function<std::string(const std::string& key)>;
ContestCard roundCard(const Contest& c, const ContestText& text);   // after a round
ContestCard resultCard(const Contest& c, const ContestText& text);  // at the end

class ContestScreen : public Screen {
public:
    explicit ContestScreen(ContestCard card) : card_(std::move(card)) {}
    Page page(const ScreenSize& size) override;
    bool pauses() const override { return true; }

protected:
    void pressed(const std::string& id) override;

private:
    ContestCard card_;
};

}  // namespace rage::game
