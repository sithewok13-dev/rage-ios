// What the app is called. Only here: the menu, the texts and the name under its symbol (apple/CMakeLists.txt reads this line)
// follow. The names of files stay: saved games, the log, and the folder "Rage" with the game in it.
#pragma once
#include <string>

namespace rage::app {

inline constexpr const char kAppName[] = "Serenity Now";

// Where the player finds the app's own folder in the Files app; `device` is "iPhone" or "iPad".
inline std::string appFolder(const std::string& device) { return "On My " + device + ", then " + kAppName; }

}  // namespace rage::app
