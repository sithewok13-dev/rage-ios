// A race from the start lights to the result. It runs in a level that Story::visit went to for it, with the vehicles of
// GameAssets::race; what is run and against whom says raceTicket.
#pragma once
#include "engine/game/play/part.h"
#include "engine/game/race/race_defs.h"
#include "engine/game/race/race_track.h"

namespace rage::game {

class Race : public GamePart {
public:
    static constexpr int kLaps = 3;  // the data only says so in its texts
    // Null where no race is run.
    static Race* of(Game& game) {
        Race* r = dynamic_cast<Race*>(game.part("race"));
        return r && r->on() ? r : nullptr;
    }
    enum class State : uint8_t { None, Waiting, Countdown, Running, Over, Left };

    struct Racer {
        std::string name;  // empty: the player
        const Vehicle* vehicle = nullptr;
        int passed = 0;          // gates since the start; of a rally: the points that he got to first
        int points = 0, wrecks = 0;  // of a rally; how many of the others he shot
        float along = 0;         // on the line of the course
        float finished = 0;      // seconds it took; 0: still on the way
        int place = 1;
        float bestLap = 0;
    };
    virtual bool on() const = 0;
    virtual State phase() const = 0;
    virtual const RaceDef& race() const = 0;
    virtual const RaceCourse& course() const = 0;
    virtual const std::vector<Racer>& racers() const = 0;  // the player first
    virtual float seconds() const = 0;
    virtual void restart(Game& game) = 0;
    virtual void leave(Game& game) = 0;
    // Somebody else steers for the player: for tools and tests.
    virtual void selfDriving(bool on, float skill = 1) = 0;
};

}  // namespace rage::game
