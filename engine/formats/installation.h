// Which files of a plain installation of the game are needed here, and a copy of just those. The game's files are read
// as they are, so nothing is converted: what the archives say about each level decides. The multiplayer half, the
// videos and the programs stay behind.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace rage {

struct InstallationFile {
    std::string path;   // below the root: "virtualtextures/well.pages"
    uint64_t size = 0;  // 0 when it is not there
    bool there = false;
    bool partly = false;  // whoever copied or downloaded it was not done. One with pictures says itself how long it is, and does not
                          // count as there then. One with sounds is only shorter than the archives say, so it is taken all the same
    bool again = false;   // it is below the folder of the copy with the right size, but no good; see markDamaged
    std::vector<std::string> levels;  // that need it; none: all of them do
    std::string from;                 // as `path`, but with the letters as they are on the disk; empty if that is the same
};

struct Installation {
    std::vector<InstallationFile> files;
    std::vector<std::string> levels;     // "game/wasteland1/well", as far as `only` lets them through
    std::vector<std::string> languages;  // whose voices are there: "english"

    uint64_t bytes() const;
    uint64_t bytesLeft(const std::string& outDir) const;  // of them, what a copy there does not have yet
    std::vector<std::string> missing() const;  // or only partly there
    std::vector<std::string> partly() const;
};

struct InstallationChoice {
    std::string language;  // whose voices: "english"; empty: all that are there
    // The last parts of the names of levels, or the folder of several: "well", "wasteland1/". Empty for all.
    std::vector<std::string> only;
};

// Where in a folder that somebody chose the game is: there, or one or two folders further in. Empty if it is not.
std::string findInstallation(const std::string& folder);

// `root` is the folder that holds base/. False if that is no installation that can be used; files that are only missing
// are in the result.
bool readInstallation(const std::string& root, const InstallationChoice& choice, Installation& out, std::string& error);

// The beginning of the story: the first part of the world, and the race that has to be won in it. All of a game that has
// no such part.
bool readFirstPart(const std::string& root, const std::string& language, Installation& out, std::string& error);

// Whether any file with pictures of a place is there; without them all is gray. Those of additions are elsewhere, and do
// not count.
bool hasPictures(const Installation& what);

// Whether the first part of the world is among the levels: a demo or the like may do without.
bool hasStory(const Installation& what);

// Whether of `maps`, as "game/wasteland1/well", all that `whole` has are in `part` as well.
bool holdsAll(const Installation& part, const Installation& whole, const std::vector<std::string>& maps);

// Whether a .pages file is as long as it says; true for what is no such file at all.
bool pagesWhole(const std::string& path);

// Somebody chose a folder inside the game, as "base", instead of the one that holds it.
bool isInsideInstallation(const std::string& folder);

// How fast the folder is, in bytes a second: reads for about `seconds`. 0 if there is too little to tell.
double readSpeed(const std::string& root, const Installation& what, double seconds);

// One line about what is there, for the log: whoever is asked for help has to know which game that is. No names but the game's.
std::string summaryOf(const Installation& what);

// Finds, of the files that are below `outDir` with the right size, those that are no good all the same: nothing but zeros where
// the original has something, as after a loss of power, or a main archive that cannot be read. Looks at a few places only.
// copyInstallation brings them again; the old one stays until the new one is complete. To be called again before every try, as
// one that was brought would be brought once more. Returns how many there are.
size_t markDamaged(const std::string& root, Installation& what, const std::string& outDir);

// Whether a folder can be reached. A drive that was pulled out may leave an empty one behind, or none.
enum class Reach { Gone, Empty, There };
Reach reachOf(const std::string& folder);

// Throws away what an interrupted copy left of the file it was at.
void removeUnfinished(const std::string& outDir);

// Copies them below `outDir`. A file appears under its name once it is complete, and one that is there with the right
// size is left alone, so an interrupted run can be repeated. What there was of a file when it was interrupted is gone on with, if the original
// has the same size and date and pieces of the two are the same. `progress` gets the share done, and stops it by false.
// A file that cannot be read does not keep the others back, as long as the folder is still there; `error` names the first.
// The device is never filled to the brim, or no game could be saved any more; `room` is for tests, and tells what is free.
bool copyInstallation(const std::string& root, const Installation& what, const std::string& outDir, std::string& error,
                      const std::function<bool(float)>& progress = {}, const std::function<uint64_t()>& room = {});

}  // namespace rage
