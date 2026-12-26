// Drones that go round on waypoints.
#include "engine/game/play/part.h"

namespace rage::game {

void wishDrone(const std::string&, const Field&, DeclLibrary&, AssetWishes&) {}

std::unique_ptr<GamePart> makeDronePart() { return nullptr; }

}  // namespace rage::game
