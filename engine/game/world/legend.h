// What the levels of the "Legends of the Wasteland" are made of besides what the story's levels have: missions against
// time and for points, made for two and played here by one. Whatever waits for both players waits for the one there is.
// The level tells how far it has come, as Event::Type::Signal of the entity that says so:
//   "legend clock"  value = seconds left when it starts, 0: it is stopped
//   "legend over"   value 1: won, 0: lost
//   "legend place"  one of its places or texts for the player; value 1: from now on, 0: no more
// Who shows all that is play/legend_part.cpp.
#pragma once
#include <string_view>

#include "engine/game/world/world.h"

namespace rage::game {

// "game/online/..._coop", whose files are in the multiplayer half of the game.
bool isLegendMap(std::string_view map);

void registerLegendClasses(World& world);  // for World's constructor

// A place or text for the player that is switched on and off; see idInfoPointOfInterest.
bool legendPlaceOn(const Entity& e);
double legendClock(const World& world, const Entity& e);  // seconds left of an idTarget_BombTimer; 0: it does not run

}  // namespace rage::game
