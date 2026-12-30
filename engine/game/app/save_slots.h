// Three saved games next to each other. The first has the name that the app always used, so a game saved by an earlier
// version is simply the one in slot 1.
#pragma once
#include <array>
#include <string>
#include <vector>

#include "engine/game/story/story.h"

namespace rage::app {

constexpr int kSaveSlots = 3;

struct SaveSlot {
    std::string file;
    bool there = false;
    bool good = false;         // `info` says what it is; otherwise `problem` why not
    game::SaveInfo info;
    std::string problem;
    bool over = false;  // the story has ended there: whoever goes on with it only sees the end again
    // Where the game came into its level, and into the one before that. One that is not `good` is not there.
    std::vector<SaveSlot> entrances;
    std::vector<SaveSlot> earlier;  // the saves before it that can be read, the newest first; see story/save_history.h
    // If the last one is no good, `good` and `info` are about earlier[0], and `problem` still says what is the matter.
    bool fromEarlier() const { return good && !problem.empty(); }
    const std::string& goOnWith() const { return fromEarlier() ? earlier.front().file : file; }
};
// Where a game whose story is over can be gone on with: the last place before that of the end, as the number of one of its
// `entrances`, or else of one of its `earlier`. Both -1: nowhere, or it is not over.
struct WayOn {
    int entrance = -1, earlier = -1;
    bool there() const { return entrance >= 0 || earlier >= 0; }
};
WayOn wayOn(const SaveSlot& slot);
using SaveSlots = std::array<SaveSlot, kSaveSlots>;

// After an end without warning: what was written shortly before, if it is further on than the slot's last save, see
// story/save_history.h. Not `good` if there is none.
SaveSlot suddenOf(const SaveSlot& slot);
void deleteSuddens(const std::string& folder);  // after an end that was none of that kind

std::string slotFile(const std::string& folder, int slot);  // slot from 0
SaveSlots readSlots(const std::string& folder);
// The entrances of a slot are those of its last save. A game that is being played may have gone back to another one since,
// and says itself which are its own.
void readEntrances(SaveSlot& slot, const std::vector<game::Entrance>& of);
// The one saved last; -1 without any. That is `last`, the one the app remembers, if it is good: clocks are set back.
int latestSlot(const SaveSlots& slots, int last = -1);
int freeSlot(const SaveSlots& slots);    // the first one with nothing in it; -1 if all are taken
bool deleteSlot(const std::string& folder, int slot, std::string& error);  // with the earlier ones

// For people: what to do if saving failed with `error`.
std::string saveFailedText(const std::string& error);

}  // namespace rage::app
