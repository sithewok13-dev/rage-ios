// Three saved games next to each other. The first has the name that the app always used, so a game saved by an earlier
// version is simply the one in slot 1.
#pragma once
#include <array>
#include <string>

#include "engine/game/story/story.h"

namespace rage::app {

constexpr int kSaveSlots = 3;

struct SaveSlot {
    std::string file;
    bool there = false;
    bool good = false;         // `info` says what it is; otherwise `problem` why not
    game::SaveInfo info;
    std::string problem;
};
using SaveSlots = std::array<SaveSlot, kSaveSlots>;

std::string slotFile(const std::string& folder, int slot);  // slot from 0
SaveSlots readSlots(const std::string& folder);
int latestSlot(const SaveSlots& slots);  // the one saved last; -1 without any
int freeSlot(const SaveSlots& slots);    // the first one with nothing in it; -1 if all are taken
bool deleteSlot(const std::string& folder, int slot, std::string& error);

}  // namespace rage::app
