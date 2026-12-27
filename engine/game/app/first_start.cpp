#include "engine/game/app/first_start.h"

#include "engine/game/app/app_name.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace rage::app {
namespace {
// Saved games need some, and a device that is full to the brim does not work well.
constexpr uint64_t kSpare = 300'000'000;
constexpr size_t kNamed = 8;  // of the missing files
const char* const kRepair = "In Steam: right-click RAGE, Properties, Installed Files, Verify integrity of game files. If the folder is on a drive, copy it there once more.";

// The sewers came as an addition that not everybody has.
bool isAddition(const std::string& file) { return file.find("sewer_") != std::string::npos || file.find("online_") != std::string::npos; }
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
    std::vector<std::string> lacks;
    std::copy_if(f.missing.begin(), f.missing.end(), std::back_inserter(lacks), [](const std::string& m) { return !isAddition(m); });
    const auto named = [&] {
        if (lacks.empty()) return;
        o.whole = false;
        o.title = "This copy of the game is not complete";
        std::string first = std::to_string(lacks.size()) + (f.files ? " of the " + std::to_string(f.files) : std::string()) + (f.files ? " files are" : lacks.size() == 1 ? " file is" : " files are") + " missing or only partly there, so you cannot play some places. It is best to repair that first, then check again. " + kRepair +
                            (f.all && (o.everything || o.first) ? "\n\nOr copy what is there now, and the rest later.\n\n" : "\n\n");
        o.body = first + o.body + "\n\nThe files:";
        for (size_t i = 0; i < std::min(kNamed, lacks.size()); ++i)
            o.body += "\n" + lacks[i] + (std::find(f.partly.begin(), f.partly.end(), lacks[i]) != f.partly.end() ? " (only a part of it)" : "");
        if (lacks.size() > kNamed) o.body += "\nand " + std::to_string(lacks.size() - kNamed) + " more";
    };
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
            o.body += "Please make " + sizeText(least + kSpare - std::min(f.room, least)) + " more room" + (parts ? " for the first part" : "") + ", then check again. Large apps and videos are listed in the Settings app under General, " + f.device + " Storage.";
            named();
            return o;
        }
        if (parts && !o.everything) o.body += "There is not enough room for everything. ";
        if (parts) o.body += f.storyIsFirst ? "In this version of the app the story needs only the first part. The rest are places to look around in, and can follow later." : "The story goes on after the first part, but that is enough to begin with. The rest can follow later.";
        else if (f.first == 0 && f.storyIsFirst) o.body += "In this version of the app the story does not lead there yet. These are places to look around in.";
        if (o.body.back() != '\n') o.body += "\n\n";
        if (f.bytesPerSecond <= 0) o.body += "How long it takes depends on the drive or the network. ";
        o.body += "Keep the app open, and do not lock the screen. If it stops, you can go on later. Nothing is changed in the folder you chose.";
    }
    if (!f.voices) o.body += "\n\nThis copy has no English voices, so you will not hear anybody talk. Steam lets you choose the language in the properties of the game.";
    if (std::any_of(f.missing.begin(), f.missing.end(), isAddition)) o.body += "\n\nThe sewers were an extra part of the game. This copy does not have them. You can play everything else.";
    named();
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

std::string unreadableText(const std::string& root, const std::string& error, bool ours) {
    std::string what = error;
    // Where that is on a device tells nobody anything.
    for (size_t at; !root.empty() && (at = what.find(root)) != std::string::npos;) what.erase(at, root.size() + (what.size() > at + root.size() && what[at + root.size()] == '/' ? 1 : 0));
    std::string s = ours ? "The game is on this device, but one of its main files is not complete. Most likely the copy stopped too early.\n\nIf it is still being copied, wait until that is done. Otherwise choose the game's folder on the drive or the computer: the app copies again what is not right."
                         : std::string("The game is in this folder, but one of its main files is not complete. Most likely it is still being copied or downloaded.\n\nWait until that is done, then check again. If it was done already, it can be repaired. ") + kRepair;
    return s + "\n\nWhat was found: " + what;
}

std::string nothingInItText() {
    return "There is a folder for the game on this device, but the game is not in it. It must have the folder “base” inside, with the file “gameresources.resources”.\n\n"
           "If you are copying it by hand, wait until that is done, then choose “Check again”. Or choose the game's folder on the drive or the computer, and the app copies it.";
}

std::string wrongFolderText(const WrongFolder& what, bool ours) {
    using K = WrongFolder::Kind;
    const std::string name = "“" + what.name + "”", again = ours ? "check again" : "choose the folder again";
    static const std::string kWindows = "You need RAGE from 2011 for Windows, for example from Steam.";
    static const std::string kTake = "Then take the folder “RAGE” that is on that computer afterwards. Steam keeps it in “steamapps”, then “common”.";
    switch (what.kind) {
    case K::Nothing: return "";
    case K::Console: return name + " belongs to a game for a PlayStation or an Xbox. The app cannot read that version.\n\n" + kWindows;
    case K::Rage2: return "This is RAGE 2. The app plays only the first game, RAGE.\n\n" + kWindows;
    case K::BaseFiles:
        return std::string("The files from the folder “base” are here, but not the folder itself. The app needs the whole folder “RAGE”, with “base” in it.\n\n") +
               (ours ? "Copy the whole folder “RAGE” again. Or make a new folder “base” in the Files app, and move all these files into it." : "Choose the folder around it. If there is none, copy the whole folder “RAGE” from the computer again.");
    case K::BaseName: return "The folder " + name + " must have the name “base”, in small letters. Rename it, then " + again + ".";
    case K::Loading: return name + " is not finished. The download still runs, or it stopped too early.\n\nWait until it is done, then " + again + ".";
    case K::Zip:
        return name + " is a zip file. If the game is in it, unpack it first: on the computer, or tap it in the Files app. Then " + again + ".\n\nTo unpack it on this device, you need free space for the zip and for the game.";
    case K::HalfZip: return name + " is a zip file, but it is not complete. It is still being copied or downloaded, or that stopped too early.\n\nWait until it is done. If it was done already, copy or download it again. The zip must also be unpacked before you " + again + ".";
    case K::Packed: return "If the game is in " + name + ", unpack it on a computer first. " + "Then copy the folder “RAGE” that comes out of it.";
    case K::Disc: return name + " is a copy of a disc. The game on it has to be installed first, on a Windows computer.\n\n" + kTake;
    case K::Installer: return name + " is a program that installs something on a Windows computer. It is not the game itself.\n\nInstall RAGE on that computer first. " + kTake;
    case K::Shortcut: return name + " is only a link to the game. The game itself is in another folder on the computer.\n\nIn Steam: right-click RAGE, Manage, Browse local files. Copy the folder “RAGE” that opens.";
    case K::MacApp: return name + " looks like the game for the Mac. The app cannot read that version.\n\n" + kWindows + " “Getting started” in the menu says how to get it with a Mac.";
    case K::NoBase:
        return "The program of the game is here, but not its files: they are in the folder “base”, and that is missing or not complete.\n\nIf the game is still being copied or downloaded, wait until that is done, then " + again + ". Otherwise repair it on the computer. " + kRepair;
    case K::OtherGame: return "RAGE is not here. " + name + " belongs to another game or program.\n\n" + kWindows + " Its folder is called “RAGE”, and it has a folder “base” in it.";
    }
    return "";
}

std::string copyFailedText(const std::string& error) {
    std::string s = "What was copied so far stays, and it goes on from there. This happens when the screen is locked, another app is opened, or the drive is pulled out.";
    if (error.find("read") != std::string::npos) s += " Make sure that the drive or the computer with the game is still connected and awake.";
    if (error.find("written") != std::string::npos || error.find("space") != std::string::npos) s += " Make sure that there is enough free space on this device.";
    return s + "\n\nWhat happened: " + error;
}

}  // namespace rage::app
