// What the app has to say about the work and the names of others. The words are those of THIRD_PARTY.md: the build puts that
// file into notices.cpp.in, so that the page and the file cannot differ.
#pragma once
#include <string_view>
#include <vector>

#include "engine/game/app/guide.h"

namespace rage::app {

std::string_view noticesFile();
// A part with only a title for each "## " of the file, and one for each paragraph below it. What stands before the first is for
// readers of the file.
std::vector<GuidePart> notices();

}  // namespace rage::app
