// What the app says to somebody who has only the game's own folder: before the copy, when there is no room for it, and when
// it broke off. Without a word about UIKit, so that every case can be read in a test.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "engine/formats/wrong_folder.h"

namespace rage::app {

std::string sizeText(uint64_t bytes);       // "9.2 GB", "35 MB"
std::string roughTime(double seconds);      // "about 5 minutes", "about 1½ hours"

struct CopyFacts {
    uint64_t all = 0, first = 0;            // bytes that are still to be copied, for everything and for the first part
    uint64_t room = 0;                      // free on this device
    double bytesPerSecond = 0;              // as fast as the folder was read just now; 0: not known
    bool storyIsFirst = false;              // the story of this version of the app needs no more than the first part
    std::string device = "iPhone";
    bool voices = true;                     // the English ones are there
    size_t files = 0;                       // that a whole game has
    std::vector<std::string> missing;       // of them, those that the folder does not have
    std::vector<std::string> partly;        // and among these, those that are only there in part
};

struct CopyOffer {
    std::string title, body;
    bool everything = false, first = false;  // what can be chosen
    bool whole = true;                       // nothing of the game is missing in the folder
    bool firstIsBest = false;                // and which of the two is recommended
};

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
// What to do about a copy that broke off with `error`.
std::string copyFailedText(const std::string& error);

}  // namespace rage::app
