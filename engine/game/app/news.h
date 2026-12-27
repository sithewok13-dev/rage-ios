// What each version brought, for the menu's page "New in this version".
#pragma once
#include <string>
#include <vector>

namespace rage::app {

struct News {
    int build = 0;  // the number behind "Version 0.1" in the help; 0 for the newest, whose number is not known when it is written
    std::string date;
    std::vector<std::string> lines;  // five at most, in plain words, of what a player notices
};

// Newest first. To add one: give the first its number, and put the new one before it.
const std::vector<News>& news();
// Is kept to know whether the newest was seen: another text for it counts as another one.
std::string newsKey();

}  // namespace rage::app
