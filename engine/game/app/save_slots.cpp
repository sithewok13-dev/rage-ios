#include "engine/game/app/save_slots.h"

#include <filesystem>

#include "engine/game/story/save_file.h"

namespace rage::app {

std::string slotFile(const std::string& folder, int slot) {
    return folder + "/Rage saved game" + (slot > 0 ? " " + std::to_string(slot + 1) : "") + ".dat";
}

SaveSlots readSlots(const std::string& folder) {
    SaveSlots slots;
    for (int i = 0; i < kSaveSlots; ++i) {
        SaveSlot& s = slots[size_t(i)];
        s.file = slotFile(folder, i);
        std::error_code ec;
        s.there = std::filesystem::exists(s.file, ec);
        std::vector<uint8_t> bytes;
        s.good = s.there && game::readSaveFile(s.file, bytes, s.problem) && game::Story::readInfo(bytes, s.info, s.problem);
    }
    return slots;
}

int latestSlot(const SaveSlots& slots) {
    int best = -1;
    for (int i = 0; i < kSaveSlots; ++i)
        if (slots[size_t(i)].good && (best < 0 || slots[size_t(i)].info.savedAt > slots[size_t(best)].info.savedAt)) best = i;
    return best;
}

int freeSlot(const SaveSlots& slots) {
    for (int i = 0; i < kSaveSlots; ++i)
        if (!slots[size_t(i)].there) return i;
    return -1;
}

bool deleteSlot(const std::string& folder, int slot, std::string& error) {
    std::error_code ec;
    std::filesystem::remove(slotFile(folder, slot), ec);
    if (ec) error = "The saved game cannot be deleted: " + ec.message();
    return !ec;
}

}  // namespace rage::app
