// Things whose model has joints but that nothing moves: weapons lying about, a machine on show.
#pragma once
#include <string_view>

namespace rage::game {

class World;
struct Entity;

// Of this kind, and with such a model: nobody else draws them.
bool standsJointed(std::string_view className, std::string_view model);
// Only stands about, or hangs on something that does: nothing to take, use, open, shoot to pieces or fight.
bool isScenery(World& world, const Entity& e);
bool hasOwnLamps(const Entity& e);  // DynamicInstance::ownLamps

}  // namespace rage::game
