// The screens around races, in the way of town/screen.h: which race to run, how it went, and the garage.
#pragma once
#include "engine/game/play/game.h"
#include "engine/game/race/car_fit.h"
#include "engine/game/race/race_defs.h"
#include "engine/game/town/town_screens.h"

namespace rage::game {

// The races somebody has to offer. `start` is called with the chosen one, after which the screen closes; it gives a
// reason if that is not possible after all.
std::unique_ptr<Screen> makeRaceBoard(std::vector<RaceEntry> races, int certificates, TextSource text, const std::string& name, std::function<std::string(const RaceEntry&)> start);

struct RaceResult {
    std::string track, kind;
    bool trial = false;  // against the clock
    bool rally = false;  // for points
    int place = 0;       // 4 and more: none of the places that count
    float seconds = 0, par = 0, bestLap = 0;
    int certificates = 0, haveCertificates = 0;  // just won, and in all
    std::vector<std::string> prizes;             // names
    struct Driver {
        std::string name;
        float seconds = 0;  // 0: still under way
        int points = 0;     // of a rally
        bool player = false;
    };
    std::vector<Driver> field;  // in order; empty in a trial
};
class ResultScreen : public Screen {
public:
    explicit ResultScreen(RaceResult result) : r_(std::move(result)) {}
    Page page(const ScreenSize& size) override;
    bool again() const { return again_; }  // once it is closed

protected:
    void pressed(const std::string& id) override;
    bool shortcut(PadKey key) override;

private:
    RaceResult r_;
    bool again_ = false;
};
std::string raceTime(float seconds);  // "2:05.3"
std::string ordinal(int n);           // "1st"
std::string clean(std::string text);  // texts of the game have marks for its own fonts in them
// Puts HudState::race into the words that every display shows: how it stands where the objective is, and large what is
// to be known at once. `running`: seconds since the lights, negative before and after; `tip` is only shown if there is one.
void raceTexts(HudState& hud, const std::string& name, const std::string& tip, float running);

// The garage: what is on the vehicles that the player has keys for. `leave` is what driving out does; null: one cannot.
std::unique_ptr<Screen> makeGarageScreen(DeclLibrary& decls, Story& story, TextSource text, std::function<void()> leave);

}  // namespace rage::game
