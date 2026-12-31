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

std::string languageName(const std::string& language) {
    std::string out = language;
    if (!out.empty() && out[0] >= 'a' && out[0] <= 'z') out[0] = char(out[0] - 'a' + 'A');
    return out;
}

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
        if (f.zip) {
            o.title = "The main part of the game is missing";
            o.body = "The zip here has only some of the game's files. If your game is in several zips, put all of them into one folder, and choose that folder. If it is only one, make it again, of the whole folder “RAGE”.\n\n" + o.body;
            return;
        }
        o.title = "This copy of the game is not complete";
        if (f.noPictures) {
            o.body = picturesText(f.stray, false) + (f.all && (o.everything || o.first) ? "\n\nOr copy what is there now, and the rest later.\n\n" : "\n\n") + o.body;
            return;
        }
        std::string first = std::to_string(lacks.size()) + (f.files ? " of the " + std::to_string(f.files) : std::string()) + (f.files ? " files are" : lacks.size() == 1 ? " file is" : " files are") + " missing or only partly there, so you cannot play some places. It is best to repair that first, then check again. " + kRepair +
                            (f.all && (o.everything || o.first) ? "\n\nOr copy what is there now, and the rest later.\n\n" : "\n\n");
        o.body = first + o.body + "\n\nThe files:";
        for (size_t i = 0; i < std::min(kNamed, lacks.size()); ++i)
            o.body += "\n" + lacks[i] + (std::find(f.partly.begin(), f.partly.end(), lacks[i]) != f.partly.end() ? " (only a part of it)" : "");
        if (lacks.size() > kNamed) o.body += "\nand " + std::to_string(lacks.size() - kNamed) + " more";
    };
    const auto takes = [&](uint64_t bytes) { return sizeText(bytes) + (f.bytesPerSecond > 0 ? ", " + roughTime(double(bytes) / f.bytesPerSecond) : std::string()); };
    const bool brief = f.zip && (!f.useless.empty() || !lacks.empty());  // what is wrong comes first, and all of it is to fit on a small phone; voices may be in the zip that is still to come
    if (f.all == 0) {
        o.title = "Everything is already here";
        o.body = "Everything in this folder that belongs to the game is on this device.";
    } else {
        const bool parts = f.first > 0 && f.first < f.all;
        const uint64_t least = parts ? f.first : f.all;
        o.everything = f.all + kSpare <= f.room;
        o.first = parts && f.first + kSpare <= f.room;
        o.firstIsBest = o.first && !o.everything;  // or the story stops after the first
        o.title = o.everything || o.first ? "Copy your game?" : "Not enough free space";
        if (brief) o.body = "Unpacked: " + takes(f.all) + ".\n";
        else if (f.zip) o.body = (f.zips > 1 ? "The game is in " + std::to_string(f.zips) + " zip files, and the app can unpack them." : std::string("The game is in a zip file, and the app can unpack it.")) + "\nUnpacked: " + takes(f.all) + ".\n";
        else if (parts) o.body = "Everything: " + takes(f.all) + ".\nOnly the first part: " + takes(f.first) + ".\n";
        else o.body = (f.first == 0 ? "The rest of the game: " : "The game: ") + takes(f.all) + ".\n";
        o.body += "Free on this device: " + sizeText(f.room) + ".\n\n";
        if (!o.everything && !o.first) {
            o.body += "Please free up " + sizeText(least + kSpare - std::min(f.room, least)) + " more" + (parts ? " for the first part" : "") + ", then check again. Large apps and videos are listed in the Settings app under General, " + f.device + " Storage. What you delete in the Files app takes up space until you delete it under “Recently Deleted” there too.";
            if (f.zip) o.body += "\n\nIf the zip is on this " + f.device + ", you can also move it to a drive, and choose the folder there. Then it takes up no space here.";
            named();
            return o;
        }
        if (parts) o.body += o.everything ? "With everything you can play the story to the end. " : "There is not enough space for everything, but the first part is enough to begin with. ";
        if (parts) o.body += "With only the first part, the story stops after the first wasteland, about two thirds of the way through. The towns, side jobs, and races of the second one are missing too. You can copy the rest later and go on from there.";
        if (o.body.back() != '\n') o.body += "\n\n";
        if (brief) o.body += "Keep the app open, and do not lock the screen. When it is done, you can delete the zip.";
        if (!brief && f.bytesPerSecond <= 0) o.body += "How long it takes depends on the drive or the network. ";
        if (!brief) o.body += "Keep the app open, and do not lock the screen. If it stops, you can continue later. The app changes nothing in the folder you chose.";
        if (f.zip && !brief) o.body += f.zips > 1 ? " When it is done, you can delete the zips in the Files app." : " When it is done, you can delete the zip in the Files app.";
        if (!f.useless.empty()) o.whole = false, o.body = uselessZipsText(f.useless) + "\n\n" + o.body;
        if (f.memory && f.memory < kMemoryNeeded)
            o.body = "This " + f.device + " may be too small for the game: it gives an app " + sizeText(f.memory) + " of memory, and the largest places need about " + sizeText(kMemoryNeeded) + ". iOS may close the app there.\n\n" + o.body;
        if (f.zip && f.room >= f.all + kSpare) o.title = "Unpack your game?";
    }
    if (f.languages.empty() && !brief) o.body += "\n\nThis copy has no voices, so you will not hear anyone talk. " + std::string(kRepair);
    else if (!f.languages.empty() && std::find(f.languages.begin(), f.languages.end(), "english") == f.languages.end())
        o.body += "\n\nIn this copy people speak " + languageName(f.languages.front()) + ", and the text of the game is in that language too. The menus of this app are in English. For English voices, set the language of RAGE in Steam to English, then copy again.";
    if (std::any_of(f.missing.begin(), f.missing.end(), isAddition)) o.body += "\n\nThe sewers were an extra part of the game. This copy does not have them. You can play everything else.";
    named();
    return o;
}

std::string addFilesText(const std::string& device) {
    return "You need your own copy of RAGE from 2011, the version for Windows. This app does not come with the game.\n\n"
           "Put the folder “RAGE” on a USB drive and plug it into this " + device + ". Then choose it here. If you do not see the drive, tap “Browse”. Open the folder and tap “Open” at the top. "
           "The app copies 10 to 15 GB, and first says how long that takes.\n\n"
           "A zip works too. Do not unpack it: choose the folder it is in. No drive? See “How do I get the files?”.";
}

std::string unreadableText(const std::string& root, const std::string& error, bool ours) {
    std::string what = error;
    // Where that is on a device tells nobody anything.
    for (size_t at; !root.empty() && (at = what.find(root)) != std::string::npos;) what.erase(at, root.size() + (what.size() > at + root.size() && what[at + root.size()] == '/' ? 1 : 0));
    // Neither this one nor one of which only the beginning is there.
    if (what.find("not a resource archive") != std::string::npos)
        return "The game is " + std::string(ours ? "on this device" : "in this folder") + ", but the app does not know one of its main files. Either that is damaged, or this is the game for a PlayStation or an Xbox. The app needs RAGE from 2011 for Windows, for example from Steam.\n\n" +
               (ours ? "If it is that version, choose its folder on the drive or the computer: the app copies the damaged file again." : "If it is that version, wait until it is copied or downloaded. If that is done, repair it. " + std::string(kRepair)) + "\n\nWhat was found: " + what;
    std::string s = ours ? "The game is on this device, but one of its main files is not complete. Most likely the copy stopped too early.\n\nIf it is still being copied, wait until that is done. Otherwise choose the game's folder on the drive or the computer: the app copies the damaged files again."
                         : std::string("The game is in this folder, but one of its main files is not complete. Most likely it is still being copied or downloaded.\n\nWait until that is done, then check again. If it was already done, you can repair the game. ") + kRepair;
    return s + "\n\nWhat was found: " + what;
}

std::string nothingInItText() {
    return "There is a folder for the game on this device, but the game is not in it. It must have the folder “base” inside, with the file “gameresources.resources”.\n\n"
           "If you are copying it by hand, wait until that is done, then choose “Check again”. If it is in several zips, put all of them here. Or choose the game's folder on the drive or the computer, and the app copies it.";
}

std::string notHereTitle(const WrongFolder& what) {
    if (what.kind == WrongFolder::Kind::HalfZip) return "The zip file is not complete";
    if (what.kind == WrongFolder::Kind::Zip) return what.why.empty() ? "The game is not in the zip file" : "The zip file cannot be used";
    if (what.kind == WrongFolder::Kind::Loading) return "The download is not finished";
    return "The game is not here yet";
}

std::string wrongFolderText(const WrongFolder& what, bool ours) {
    using K = WrongFolder::Kind;
    const std::string name = "“" + what.name + "”", again = ours ? "check again" : "choose the folder again";
    static const std::string kWindows = "You need RAGE from 2011 for Windows, for example from Steam.";
    static const std::string kTake = "Then copy the folder “RAGE” from that computer. Steam keeps it in “steamapps”, then “common”.";
    switch (what.kind) {
    case K::Nothing: return "";
    case K::Console: return name + " belongs to a game for a PlayStation or an Xbox. The app cannot read that version.\n\n" + kWindows;
    case K::Rage2: return "This is RAGE 2. The app plays only the first game, RAGE.\n\n" + kWindows;
    case K::BaseFiles:
        return std::string("The files from the folder “base” are here, but not the folder itself. The app needs the whole folder “RAGE”, with “base” in it.\n\n") +
               (ours ? "Copy the whole folder “RAGE” again. Or make a new folder “base” in the Files app, and move all these files into it." : "Choose the folder around it. If there is none, copy the whole folder “RAGE” from the computer again.");
    case K::Loading: return name + " is not finished. It is still downloading, or the download stopped too early.\n\nWait until it is done, then " + again + ".";
    case K::Zip:
        return what.why.empty() ? name + " is a zip file, but RAGE is not in it.\n\nMake a zip of the whole folder “RAGE”, or copy that folder as it is. The folders “base” and “virtualtextures” must be inside. Then " + again + "."
                                : name + " is a zip file, but the app cannot use it: " + what.why + ".\n\nThen " + again + ".";
    case K::HalfZip: return name + " is a zip file, but it is not complete. It is still being copied or downloaded, or that stopped too early.\n\nWait until it is done. If it was already done, copy or download it again. Then " + again + ".";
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

std::string notLoadedText(size_t files, uint64_t bytes) {
    return std::to_string(files) + (files == 1 ? " file of the game is" : " files of the game are") + " not on this device yet" + (bytes ? ", " + sizeText(bytes) + " in all" : "") +
           std::string(files == 1 ? ". It is" : ". They are") + " still in iCloud or another online storage.\n\nIn the Files app, touch and hold the folder and choose “Download Now” or “Keep Downloaded”. Wait until all of it is there, then check again.\n\n"
           "Until it is copied, this takes twice the space of the game. From a drive it takes that space only once.";
}

std::string arrivingText(uint64_t bytes) {
    return sizeText(bytes) + " so far. Keep the app open. When everything is here, the app continues by itself.";
}

std::string otherEditionText() {
    return "This is a version of RAGE without the places of the story, perhaps a demo. The app needs the whole game.\n\nYou need RAGE from 2011 for Windows, for example from Steam. " + std::string(kRepair);
}

std::string picturesText(const std::string& stray, bool ours) {
    if (stray.empty())
        return std::string("The folder “virtualtextures” is missing, or it is empty. It has all the pictures of the game, and without it you see only gray.\n\nIt is next to “base” in the folder “RAGE” on the computer. ") +
               (ours ? "Copy it to the same place here." : "Copy the whole folder “RAGE”, then check again.");
    return "The files that end in “.pages” are in the folder “" + stray + "”. They belong in a folder called “virtualtextures”, next to “base”.\n\n" +
           (ours ? "Move them there in the Files app." : "Move them there, or copy the whole folder “RAGE” again. Then check again.");
}

std::string zipDoneText(size_t zips, const std::string& name, uint64_t bytes, size_t others) {
    const bool one = zips == 1;
    const std::string them = one ? "it" : "them";
    return "The game is unpacked. " + (one ? "The zip file “" + name + "” is" : std::to_string(zips) + " zip files are") + " still in the app's folder and " + (one ? "takes" : "take") + " up " + sizeText(bytes) + ".\n\n" +
           (others == 0 ? std::string() : (others == 1 ? "There is also 1 file" : "There are also " + std::to_string(others) + " files") + " in " + them + " that the app did not unpack.\n\n") +
           "The app does not need " + them + " anymore. If you do not need " + them + " either, the app can delete " + them + ". This cannot be undone.";
}

std::string uselessZipsText(const std::vector<UselessZip>& zips) {
    std::string s;
    constexpr size_t kMost = 3;
    for (size_t i = 0; i < std::min(kMost, zips.size()); ++i) s += (i ? "\n\n“" : "“") + zips[i].name + "” cannot be used: " + zips[i].why + ".";
    if (zips.size() > kMost) s += "\n\nAnd " + std::to_string(zips.size() - kMost) + " more.";
    return s + (zips.size() == 1 ? " " : "\n\n") + "If the game is in " + (zips.size() == 1 ? "it" : "them") + ", put " + (zips.size() == 1 ? "a good one" : "good ones") + " there first, then check again.";
}

std::string zipFailedText(const std::string& name, const std::string& error) {
    std::string s = "“" + name + "”: " + error + ".";
    if (error.find("damaged;") != std::string::npos) s += "\n\nPut the new one in the same place. Everything else in this one is unpacked, and the zip file was not changed.";
    if (error.find("free space") != std::string::npos || error.find("full") != std::string::npos)
        s += "\n\nThe zip and the unpacked game must fit on this device at the same time. Delete what you do not need, then try again. If that is not enough, put the zip on a drive instead, delete it here, and choose the folder on the drive with “Choose the game's folder”.";
    return s;
}

std::string outOfReachText() {
    return "The app cannot reach the folder with the game anymore. Plug in the drive, or make sure that the computer is awake and on the same network. Then choose “Try again”.\n\n"
           "What is already copied stays. If it still does not work, open the folder in the Files app once, or choose it again here.";
}

std::string noAnswerText(int seconds) {
    return "The drive or the computer has not answered for " + std::to_string(seconds) + " seconds. Make sure that it is connected and awake.\n\nThe copy goes on by itself as soon as it answers. If you stop it, what is already here stays.";
}

CopyEnd copyEnd(const std::string& error, bool reachable) {
    // Not in the name of the file that it begins with.
    const size_t from = std::min(error.find(' '), error.size());
    const auto says = [&](const char* word) { return error.find(word, from) != std::string::npos; };
    // This device first: the drive has nothing to do with that.
    if (says("full") || says("free space")) return CopyEnd::Full;
    if (!reachable) return CopyEnd::OutOfReach;
    if (says("damaged")) return CopyEnd::DamagedZip;
    if (says("read") || says("not be opened")) return CopyEnd::Unreadable;
    return CopyEnd::Other;
}

std::string copyFailedText(const std::string& error, bool reachable, const std::string& device) {
    std::string s;
    switch (copyEnd(error, reachable)) {
    case CopyEnd::OutOfReach: return outOfReachText();
    case CopyEnd::Full:
        return "There is no more free space on this " + device + ". Large apps and videos are listed in the Settings app under General, " + device + " Storage. Delete what you do not need, then choose “Try again”: the app says how much is still missing.\n\n"
               "What is already copied stays, and the copy continues from there.";
    case CopyEnd::DamagedZip:
        return "The zip file is damaged, so not everything in it could be unpacked. Make the zip or download it again, and put it in the same place. Then choose “Try again”.\n\nWhat was unpacked is fine and stays. The app did not change the zip file.";
    case CopyEnd::Unreadable:
        s = "Everything else that could be read is copied and stays, but not this. Choose “Try again”. If it stops here once more, the file on the drive or the computer is damaged. Then copy the game there again, or repair it. " + std::string(kRepair);
        break;
    case CopyEnd::Other: s = "What was copied so far stays, and the copy continues from there. Choose “Try again”."; break;
    }
    return s + "\n\nWhat happened: " + error + (!error.empty() && error.back() == '.' ? "" : ".");
}

}  // namespace rage::app
