// What stands about in a level as an entity of its own but never moves (idStaticEntity): wrecks, vending machines, in some
// levels whole buildings. The level's own collision does not have them; here they are added to it.
#pragma once
#include <array>
#include <functional>
#include <set>
#include <string>

#include "engine/formats/bcm.h"
#include "engine/formats/level.h"

namespace rage::game {

// Puts copies of `model` into `world`, where the entity stands; call joinStatics() when all are there.
void addStatic(BcmModel& world, const BcmModel& model, const LevelEntity& at);
// Has the level's tree lead to the chunks from number `first` on.
void joinStatics(BcmModel& world, size_t first);

// All of a level, except those that may come or go: what is hidden, in a layer or bound to something, and what another
// entity or the level's `script` names. The names of those that were added. `read` gives a clip model by name; false: there
// is none.
std::set<std::string> addStatics(BcmModel& world, const std::string& entities, const std::function<bool(const std::string& name, BcmModel& out)>& read, const std::string& script = {});

// Larger or smaller, along each axis; what is not above 0 counts as 1.
void scaleModel(BcmModel& model, std::array<float, 3> by);

}  // namespace rage::game
