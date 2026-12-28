// Unpacks zip files: packs of game files made for this app, and what Windows or a Mac makes of the game's folder. Files are
// written in small pieces, so size does not matter.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace rage {

constexpr uint64_t kAskDevice = ~uint64_t(0);

// What is in a zip that somebody made of the game.
struct GameZip {
    bool game = false;      // files of it are in there, and can be unpacked
    bool archive = false;   // the main one is among them; without it that is only a part of the game
    std::vector<std::string> languages;  // whose voices are
    size_t files = 0;       // that are needed
    size_t others = 0;      // that are not; without the notes that a Mac adds
    bool ours = false;      // it is a pack made for this app: nothing else in it, nothing compressed, all in its place
    uint64_t bytes = 0;     // of them, unpacked
    uint64_t left = 0;      // of these, what is not below `outDir` yet
    std::string error;      // why it cannot be used, in words for the player; empty if it is only not the game
};
GameZip lookIntoZip(const std::string& zipPath, const std::string& outDir);

// Writes the files of the game that are needed below the folder `outDir`, each to where it belongs, whatever folders
// they are in. True only when all of them are there, complete and with the right checksum: then the zip can go. Files
// appear under their final name only once complete and checked. An interrupted run can be repeated and goes on where it
// was, in the middle of a file too if that is not compressed. Nothing is written unless there is room for all that is
// missing; `room` is for tests. `progress` gets the share done, 0 to 1, and stops it by false.
bool unpackGameZip(const std::string& zipPath, const std::string& outDir, std::string& error,
                   const std::function<bool(float)>& progress = {}, uint64_t room = kAskDevice);

// Before somebody's zip is deleted: whether all that unpackGameZip takes from it is below `outDir`, read once more and with
// the right checksum. False also if the zip itself cannot be read, or if `progress` says so.
bool isUnpacked(const std::string& zipPath, const std::string& outDir, const std::function<bool(float)>& progress = {});

// Those in a folder and the ones in it that hold files of the game, by name.
std::vector<std::string> findGameZips(const std::string& folder);

}  // namespace rage
