#include "engine/game/app/save_slots.h"

#include <filesystem>

#include "engine/game/story/save_file.h"
#include "engine/game/story/save_history.h"

namespace rage::app {
namespace {

SaveSlot readOne(const std::string& file, std::vector<game::Entrance>* entrances = nullptr) {
    SaveSlot s;
    s.file = file;
    std::error_code ec;
    s.there = std::filesystem::exists(file, ec);
    std::vector<uint8_t> bytes;
    s.good = s.there && game::readSaveFile(file, bytes, s.problem) && game::Story::readInfo(bytes, s.info, s.problem);
    if (s.good) {
        int build = 0;
        std::vector<game::Entrance> came = game::Story::readEntrances(bytes, &s.over, &build);
        s.newer = game::Story::build() > 0 && build > game::Story::build();
        if (entrances) *entrances = std::move(came);
    }
    return s;
}

}  // namespace

std::string slotFile(const std::string& folder, int slot) {
    return folder + "/Rage saved game" + (slot > 0 ? " " + std::to_string(slot + 1) : "") + ".dat";
}

SaveSlots readSlots(const std::string& folder) {
    SaveSlots slots;
    for (int i = 0; i < kSaveSlots; ++i) {
        SaveSlot& s = slots[size_t(i)];
        std::vector<game::Entrance> came;
        s = readOne(slotFile(folder, i), &came);
        readEntrances(s, came);
        for (const std::string& f : game::earlierSaves(s.file))
            if (SaveSlot e = readOne(f); e.good) s.earlier.push_back(std::move(e));
        if (s.good || s.earlier.empty()) continue;
        if (!s.there) s.problem = "it is missing";
        s.there = s.good = true, s.info = s.earlier.front().info;
        s.over = readOne(s.earlier.front().file, &came).over, s.newer = s.earlier.front().newer;
        readEntrances(s, came);
    }
    return slots;
}

void readEntrances(SaveSlot& slot, const std::vector<game::Entrance>& of) {
    slot.entrances.clear();
    for (const std::string& f : game::entranceSaves(slot.file, of)) slot.entrances.push_back(f.empty() ? SaveSlot() : readOne(f));
}

SaveSlot suddenOf(const SaveSlot& slot) {
    SaveSlot s = readOne(game::suddenSave(slot.file));
    if (s.good && slot.good && s.info.playSeconds <= slot.info.playSeconds) s.good = false;
    return s;
}

WayOn wayOn(const SaveSlot& slot) {
    WayOn on;
    if (!slot.good || !slot.over) return on;
    const auto before = [&](const std::vector<SaveSlot>& all) {
        for (size_t i = 0; i < all.size(); ++i)
            if (all[i].good && all[i].info.map != slot.info.map) return int(i);
        return -1;
    };
    on.entrance = before(slot.entrances);
    if (on.entrance < 0) on.earlier = before(slot.earlier);
    return on;
}

int latestSlot(const SaveSlots& slots, int last) {
    if (last >= 0 && last < kSaveSlots && slots[size_t(last)].good) return last;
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
    std::error_code ec, none;
    const std::string file = slotFile(folder, slot);
    // The earlier ones first: if it breaks off, there is still the last. What cannot be read, and so is not shown, stays.
    for (const std::string& f : game::earlierSaves(file))
        if (readOne(f).good) std::filesystem::remove(f, none);
    for (int n = 1; n <= game::kEarlierSaves; ++n) std::filesystem::remove(game::earlierSave(file, n), none);
    game::deleteEntrances(file);
    game::deleteSudden(file);
    std::filesystem::remove(file, ec);
    if (ec) error = "The saved game cannot be deleted: " + ec.message();
    return !ec;
}

std::string saveFailedText(const std::string& error) {
    if (error.find("No space left") != std::string::npos || error.find("quota") != std::string::npos)
        return "There is no free space left on this device. Your last save is still there. Please free up some space. You can keep playing; the game saves again as soon as it can.";
    return "Your last save is still there. You can keep playing; the game tries again by itself.\n\nWhat happened: " + error;
}

}  // namespace rage::app
