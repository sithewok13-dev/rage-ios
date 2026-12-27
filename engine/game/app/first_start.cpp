#include "engine/game/app/first_start.h"

#include "engine/game/app/app_name.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace rage::app {
namespace {
// Saved games need some, and a device that is full to the brim does not work well.
constexpr uint64_t kSpare = 300'000'000;
constexpr size_t kNamed = 8;  // of the missing files
}  // namespace

std::string sizeText(uint64_t bytes) {
    char s[32];
    if (bytes >= 100'000'000) std::snprintf(s, sizeof s, "%.1f GB", double(bytes) / 1e9);
    else std::snprintf(s, sizeof s, "%.0f MB", std::max(1.0, std::ceil(double(bytes) / 1e6)));
    return s;
}

std::string roughTime(double seconds) {
    const double minutes = std::ceil(seconds / 60);
    if (!(minutes < 100 * 60)) return "several days";
    if (seconds < 50) return "less than a minute";
    if (minutes <= 1) return "about a minute";
    if (minutes <= 20) return "about " + std::to_string(int(minutes)) + " minutes";
    if (minutes <= 50) return "about " + std::to_string(int(std::ceil(minutes / 5)) * 5) + " minutes";
    const int halves = int(std::ceil((minutes - 10) / 30));
    if (halves <= 2) return "about an hour";
    return "about " + std::to_string(halves / 2) + (halves % 2 ? "½" : "") + " hours";
}

CopyOffer copyOffer(const CopyFacts& f) {
    CopyOffer o;
    const auto takes = [&](uint64_t bytes) { return sizeText(bytes) + (f.bytesPerSecond > 0 ? ", " + roughTime(double(bytes) / f.bytesPerSecond) : std::string()); };
    if (f.all == 0) {
        o.title = "Everything is there already";
        o.body = "All that this folder has of the game is on this device.";
    } else {
        const bool parts = f.first > 0 && f.first < f.all;
        const uint64_t least = parts ? f.first : f.all;
        o.everything = f.all + kSpare <= f.room;
        o.first = parts && f.first + kSpare <= f.room;
        o.firstIsBest = o.first && (f.storyIsFirst || !o.everything);
        o.title = o.everything || o.first ? "Copy your game?" : "Not enough free space";
        if (parts) o.body = "The first part of the story: " + takes(f.first) + ".\nEverything: " + takes(f.all) + ".\n";
        else o.body = (f.first == 0 ? "The rest of the game: " : "The game: ") + takes(f.all) + ".\n";
        o.body += "Free on this device: " + sizeText(f.room) + ".\n\n";
        if (!o.everything && !o.first) {
            o.body += "Please make " + sizeText(least + kSpare - std::min(f.room, least)) + " more room" + (parts ? " for the first part" : "") + ", then look again.";
            return o;
        }
        if (parts && !o.everything) o.body += "There is not enough room for everything. ";
        if (parts) o.body += f.storyIsFirst ? "In this version of the app the story needs only the first part. The rest are places to look around in, and can follow later." : "The story goes on after the first part, but that is enough to begin with. The rest can follow later.";
        else if (f.first == 0 && f.storyIsFirst) o.body += "In this version of the app the story does not lead there yet. These are places to look around in.";
        if (o.body.back() != '\n') o.body += "\n\n";
        if (f.bytesPerSecond <= 0) o.body += "How long it takes depends on the drive or the network. ";
        o.body += "Keep the app open meanwhile. If it is interrupted, it goes on later. Nothing is changed in the folder you chose.";
    }
    if (!f.voices) o.body += "\n\nThis copy has no English voices, so nobody will be heard talking. Steam lets you choose the language in the properties of the game.";
    if (!f.missing.empty()) {
        o.body += "\n\nThese files are missing in the folder. Without them some places cannot be played:";
        for (size_t i = 0; i < std::min(kNamed, f.missing.size()); ++i) o.body += "\n" + f.missing[i];
        if (f.missing.size() > kNamed) o.body += "\nand " + std::to_string(f.missing.size() - kNamed) + " more";
    }
    return o;
}

std::string addFilesText(const std::string& device) {
    return "You need your own copy of RAGE from 2011, the version for Windows. This app does not come with the game.\n\n"
           "Put the game's folder on a drive, or share it from your computer, so that the Files app shows it. Then choose it here. "
           "The app copies what it needs: about 9 GB to begin with, or 15 GB for everything. Over a cable that takes some minutes, "
           "over a slow network up to an hour. You see the size and the time before it starts.\n\n"
           "Or copy the folder by hand: in the Files app, open On My " + device + ", then " + kAppName + ", and put it there with the name “Rage”. "
           "Inside it there must be the folder “base”.\n\n"
           "Until then you can walk around in a small test level.";
}

std::string copyFailedText(const std::string& error) {
    std::string s = "What was copied so far stays, and it goes on from there.";
    if (error.find("read") != std::string::npos) s += " Please see that the drive or the computer with the game is still connected.";
    if (error.find("written") != std::string::npos || error.find("space") != std::string::npos) s += " Please see that there is enough free space on this device.";
    return s + "\n\nWhat happened: " + error;
}

}  // namespace rage::app
