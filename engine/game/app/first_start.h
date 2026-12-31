// What the app says to somebody who has only the game's own folder: before the copy, when there is no room for it, and when
// it broke off. Without a word about UIKit, so that every case can be read in a test.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "engine/formats/wrong_folder.h"
#include "engine/formats/zip_unpack.h"

namespace rage::app {

std::string languageName(const std::string& language);  // "German" for "german"
std::string sizeText(uint64_t bytes);       // "9.2 GB", "35 MB"
std::string roughTime(double seconds);      // "about 5 minutes", "about 1½ hours"

struct CopyFacts {
    uint64_t all = 0, first = 0;            // bytes that are still to be copied, for everything and for the first part
    uint64_t room = 0;                      // free on this device
    double bytesPerSecond = 0;              // as fast as the folder was read just now; 0: not known
    std::string device = "iPhone";
    std::vector<std::string> languages{"english"};  // whose voices are there
    size_t files = 0;                       // that a whole game has
    std::vector<std::string> missing;       // of them, those that the folder does not have
    std::vector<std::string> partly;        // and among these, those that are only there in part
    bool zip = false;                       // it is packed, and has to be unpacked all at once
    size_t zips = 1;                        // in so many
    std::vector<UselessZip> useless;        // beside those that are unpacked
    bool noPictures = false;                // not one of the files with the pictures is there
    std::string stray;                      // the folder where they are instead, if there is one
    uint64_t memory = 0;                    // that iOS gives the app at most; 0: not known
};

struct CopyOffer {
    std::string title, body;
    bool everything = false, first = false;  // what can be chosen
    bool whole = true;                       // nothing of the game is missing in the folder
    bool firstIsBest = false;                // and which of the two is recommended
};

// What the largest places need, with their pictures and what the system keeps for the app: 0.9 GB while the first wasteland
// loads after a race, measured with rage_play racelife, and 184 MB for the pages; and a little to spare.
constexpr uint64_t kMemoryNeeded = 1'200'000'000;

CopyOffer copyOffer(const CopyFacts& facts);

// The panel of an app without any game. `device` as in "iPhone".
std::string addFilesText(const std::string& device);
// A folder in which the game is, but cannot be read: `error` is what readInstallation or GameData::open said about `root`.
// `ours`: it is the one on this device.
std::string unreadableText(const std::string& root, const std::string& error, bool ours);
// The app's own folder has something in it that is no game.
std::string nothingInItText();
// There is no game, but something that says what went wrong; empty if it says nothing. `ours`: in the app's own folder.
std::string wrongFolderText(const WrongFolder& what, bool ours);
std::string notHereTitle(const WrongFolder& what);  // above that, for what is in the app's own folder
// `files` of the game are only in iCloud or a storage like it.
std::string notLoadedText(size_t files, uint64_t bytes);
// Somebody copies them into the app's folder just now.
std::string arrivingText(uint64_t bytes);
// It can be read, but not one place of the story is in it.
std::string otherEditionText();
// The files with the pictures are in the folder `stray`; empty: they are nowhere.
std::string picturesText(const std::string& stray, bool ours);
// A zip that somebody put into the app's folder is unpacked, and takes room.
std::string zipDoneText(size_t zips, const std::string& name, uint64_t bytes, size_t others);  // the name of the only one; files in them that are not of the game
// One could not be unpacked, for the reason `error`.
// The game is not complete, and beside it are zips that cannot be used.
std::string uselessZipsText(const std::vector<UselessZip>& zips);
std::string zipFailedText(const std::string& name, const std::string& error);

// The folder with the game was there before, and is not now.
std::string outOfReachText();
// The drive or the computer has not sent anything for so long.
std::string noAnswerText(int seconds);

// Why a copy broke off with `error`, and what to do about it. `reachable`: its folder still is.
enum class CopyEnd { OutOfReach, Unreadable, Full, DamagedZip, Other };
CopyEnd copyEnd(const std::string& error, bool reachable);
std::string copyFailedText(const std::string& error, bool reachable, const std::string& device);

}  // namespace rage::app
