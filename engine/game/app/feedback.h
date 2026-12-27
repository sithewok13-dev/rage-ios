// What a player sends when something is wrong: one text with their own words, what the app is and runs on, where they are,
// and the log. Nothing in it says who they are; see runlog::withoutPlaces for the names of folders. The app only makes
// the text. Where it goes is up to the player.
#pragma once
#include <string>
#include <vector>

#include "engine/game/app/settings.h"

namespace rage::app {

struct FeedbackFacts {
    std::string words;    // of the player; may be empty
    std::string answers;  // to our questions, see Answers::told
    std::string about;    // version, device model, system
    std::string place;    // the level as the player knows it, and its map; empty: none is played
    std::string where;    // position and direction
    std::string next;     // what the objective says
    std::string running;  // how it runs on this device, in plain words
    std::string lastEnd;  // how the app ended the time before
    int levels = 0;       // whose files are there
    std::vector<std::string> missing;  // files of this level
    Settings settings;
    std::string log;
};

std::string feedbackText(const FeedbackFacts& facts);

}  // namespace rage::app
