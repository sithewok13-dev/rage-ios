// Things whose model has joints but that nothing moves: weapons lying about, a machine on show.
#pragma once
#include <string_view>

namespace rage::game {

// Of this kind, and with such a model: nobody else draws them.
bool standsJointed(std::string_view className, std::string_view model);

}  // namespace rage::game
