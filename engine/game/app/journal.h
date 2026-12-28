// What a level knows that the menu shows: the jobs, the belongings, and where things are on the map.
#pragma once
#include <string>
#include <vector>

#include "engine/game/play/game.h"

namespace rage::app {

struct JournalJob {
    enum class State : uint8_t { Open, HandIn, Done };
    std::string title, text;
    State state = State::Open;
    std::string job = {};   // to pick it by, if the arrow can lead there
    bool followed = false;  // that is what it does now
    bool picked = false;    // because the player wants it to
};
struct Journal {
    std::string next;              // what to do now
    std::vector<JournalJob> jobs;  // open ones first
};
Journal readJournal(game::Game& game);

struct MapMarks {
    bool known = false;  // there is a player
    Vec3 player;
    float yaw = 0;
    bool goal = false;
    Vec3 goalAt;
    bool car = false;  // that the player does not sit in
    Vec3 carAt;
    std::vector<Vec3> way;  // to the goal, if it is known
};
MapMarks readMarks(game::Game& game);
std::string inWords(const MapMarks& marks, bool miles);  // for those who do not see the map

}  // namespace rage::app
