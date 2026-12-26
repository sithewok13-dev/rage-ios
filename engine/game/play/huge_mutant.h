// The giant of Dead City (idHugeMutant): it stands outside of the hotel, reaches in through the broken wall and beats
// upon the floor. See huge_mutant.cpp.
#pragma once
#include <string>
#include <vector>

#include "engine/game/cinematic/actors.h"

namespace rage::game {

// The names of what the giant holds and shows; for loading them along with the level.
inline constexpr const char* kGiantRock = "models/mapobjects/prop/destroyables/concrete_giantmut.lwo";

// One of its blows, as its animation has it.
struct GiantBlow {
    std::string node;     // of its web, "charge_p1"
    float seconds = 0;    // until it lands
    Vec3 at;              // where, in the world
    float radius = 0, least = 0, most = 0;  // of the harm
    std::string how;      // damage declaration
};
// Those of `nodes` whose clips hurt somebody. The places follow from the pose at that moment.
std::vector<GiantBlow> readBlows(const Entity& self, const CharacterModel& model, DeclLibrary& decls, const AnimSource& anims, const std::vector<std::string>& nodes);

// How much of its health the giant loses: all that hits a weak spot while that is open, and little elsewhere.
float giantDamage(float damage, bool weakSpot);

}  // namespace rage::game
