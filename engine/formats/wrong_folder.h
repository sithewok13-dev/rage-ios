// What a folder without the game has in it instead, so that whoever is new here can be told what to do. Only names are
// looked at, and how the zips end. Nothing is changed.
#pragma once
#include <string>
#include <vector>

namespace rage {

struct WrongFolder {
    enum class Kind {
        Nothing,      // that tells anything
        Console,      // the game for a PlayStation or an Xbox
        Rage2,
        BaseFiles,    // what belongs into base/, without that folder
        Loading,      // a browser or Steam is not done
        Zip, HalfZip, // packed, and of no use as it is
        Packed,       // so that this device cannot open it: rar, 7z
        Disc,         // an image of one
        Installer,
        Shortcut,     // to the game
        MacApp,
        NoBase,       // the game's programs, but not its files
        OtherGame,    // the program of one
    };
    Kind kind = Kind::Nothing;
    std::string name;      // of the file or folder that says so, without where it is
    std::string why = {};  // a zip cannot be used; empty if it is only not the game
};

// Looks into the folder and those in it. `besides`: names that do not count, in small letters.
WrongFolder whatIsInstead(const std::string& folder, const std::vector<std::string>& besides = {});
// For the log, which is not to have the names of somebody's files: "zip".
const char* nameOf(WrongFolder::Kind kind);
// Whether that one is the half of the game for several players, which has files of the same names.
bool isMultiplayerHalf(const std::string& folder);

}  // namespace rage
