// The last few saves before the one that counts, next to it: "Rage saved game (earlier 1).dat" is the newest of them.
// For somebody who got stuck, and for when the last save cannot be read.
#pragma once
#include <string>
#include <vector>

#include "engine/game/story/story.h"

namespace rage::game {

constexpr int kEarlierSaves = 8;
constexpr double kEarlierEvery = 600;  // seconds of play between two of them in the same level

std::string earlierSave(const std::string& file, int n);  // n from 1
// Those that are there, the newest first, and behind them what was put aside because it could not be read then: a newer
// version of the app may have written it, and be back.
std::vector<std::string> earlierSaves(const std::string& file);

// Whether `was`, which is in the file now, is worth keeping when `is` replaces it: from another level, further on in the
// game than what comes now, or long enough after `kept`, the last one that was.
bool worthKeeping(const SaveInfo& was, const SaveInfo& is, const SaveInfo* kept);
// Moves the others on and puts what is in `file` before them; it also stays where it is, so there is always a whole save.
// Without room for that nothing changes but the last of them.
void keepEarlier(const std::string& file);

}  // namespace rage::game
