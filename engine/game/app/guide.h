// For somebody who sees the app for the first time: what it needs, how to get that from one's own copy of the game onto the
// device, and the first steps. The menu shows it as a page.
#pragma once
#include <string>
#include <vector>

namespace rage::app {

struct GuidePart {
    std::string title;  // of a group, if `text` is empty
    std::string text;
};

// `device` as in "iPhone".
std::vector<GuidePart> gettingStarted(const std::string& device);
// What to expect of this version, and what not.
std::vector<GuidePart> whatWorks();

}  // namespace rage::app
