// What the app says to somebody who has only the game's own folder: before the copy, when there is no room for it, and when
// it broke off. Without a word about UIKit, so that every case can be read in a test.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rage::app {

std::string sizeText(uint64_t bytes);       // "9.2 GB", "35 MB"
std::string roughTime(double seconds);      // "about 5 minutes", "about 1½ hours"

struct CopyFacts {
    uint64_t all = 0, first = 0;            // bytes that are still to be copied, for everything and for the first part
    uint64_t room = 0;                      // free on this device
    double bytesPerSecond = 0;              // as fast as the folder was read just now; 0: not known
    bool storyIsFirst = false;              // the story of this version of the app needs no more than the first part
    bool voices = true;                     // the English ones are there
    std::vector<std::string> missing;       // files that the folder does not have
};

struct CopyOffer {
    std::string title, body;
    bool everything = false, first = false;  // what can be chosen
    bool firstIsBest = false;                // and which of the two is recommended
};

CopyOffer copyOffer(const CopyFacts& facts);

// The panel of an app without any game. `device` as in "iPhone".
std::string addFilesText(const std::string& device);
// What to do about a copy that broke off with `error`.
std::string copyFailedText(const std::string& error);

}  // namespace rage::app
