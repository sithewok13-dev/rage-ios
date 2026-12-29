// What a player sends when something is wrong: one text with their own words, what the app is and runs on, where they are,
// what they did last, and the log. Nothing in it says who they are; see runlog::withoutPlaces for the names of folders and drives. The app only makes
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
    std::string difficulty;
    std::string heat;     // of the device, now
    std::string running;  // how it runs on this device, in plain words
    std::vector<std::string> speeds, speedsBefore;  // see RunReport::levels: since the app was opened, and the time before
    std::string lastEnd;  // how the app ended the time before
    std::vector<std::string> doings;      // of the last half minute, see runlog::doings
    std::vector<std::string> doingsThen;  // of the last half minute before the app ended, if it did not end well
    int levels = 0;       // whose files are there
    std::vector<std::string> missing;  // files of this level
    Settings settings;
    std::string log;
};

std::string feedbackText(const FeedbackFacts& facts);

// The same to be copied and pasted: with our questions at the top instead of the player's words, and not too long for where
// people write such things.
inline constexpr size_t kMostReport = 60000;  // bytes; 65536 letters is what one message on GitHub can hold
const std::vector<std::string>& reportQuestions();
std::string reportText(const FeedbackFacts& facts);

// After a bad end the app offers the report by itself, but not again and again for the same: this names an end, without what
// differs each time. To be compared with the one that was offered last.
std::string endKey(const std::string& version, const std::string& lastEnd);
// What it says then, and once the report was copied.
std::string endedText();
std::string copiedText();

}  // namespace rage::app
