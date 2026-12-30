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

// ---- For an end without warning, such as a crash: written every half minute wherever the app could be put away, in the
// middle of a fight as well, and gone once the next real save is on the disk. So if it is there when the app starts, and
// further on than the save, something was lost. Not to be offered to who has played since, or it would undo a death.
std::string suddenSave(const std::string& file);
void deleteSudden(const std::string& file);

// ---- Where the player came into this level, and into the one before it: apart from the others, so that however long
// somebody stays there and saves, there is a way out. The files are only good for the game that knows them, see
// Story::entrances: another one may have been begun in this place, or an earlier save gone back to.

// The files of those entrances, in their order; empty where there is none.
std::vector<std::string> entranceSaves(const std::string& file, const std::vector<Entrance>& of);
// Keeps `packed`, which is the first of `all`; the second stays if it is there. `inFile`: the same is in `file`, so it only
// takes a second name. At every moment what was good before is still there, or the new one is. False if it could not be kept.
bool keepEntrance(const std::string& file, const std::vector<uint8_t>& packed, const std::vector<Entrance>& all, bool inFile);
// For a game that is saved to another file from now on.
void copyEntrances(const std::string& from, const std::string& to, const std::vector<Entrance>& all);
void deleteEntrances(const std::string& file);

}  // namespace rage::game
