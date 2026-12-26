// Guns that fire by themselves.
#include "engine/game/play/part.h"

namespace rage::game {

void wishEnemyTurret(const std::string&, const Field&, DeclLibrary&, AssetWishes&) {}

std::unique_ptr<GamePart> makeEnemyTurretPart() { return nullptr; }

}  // namespace rage::game
