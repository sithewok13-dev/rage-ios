// What the app is called. Only here: the menu, the texts and the name under its symbol (apple/CMakeLists.txt reads this line)
// follow. The names of files stay: saved games, the log, and the folder "Rage" with the game in it.
#pragma once
#include <string>

namespace rage::app {

inline constexpr const char kAppName[] = "Serenity Now";

// Where a report is to be pasted, as part of a sentence. Only here, so that an address can take its place.
inline constexpr const char kWhereToWrite[] = "into a new issue at github.com/sithewok13-dev/serenity-now/issues";

// Where the player finds the app's own folder in the Files app; `device` is "iPhone" or "iPad".
inline std::string appFolder(const std::string& device) { return "On My " + device + ", then " + kAppName; }

}  // namespace rage::app
