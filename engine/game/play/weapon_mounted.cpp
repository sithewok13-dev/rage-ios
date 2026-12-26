// Mounted guns that the player can use.
#include "engine/game/play/part.h"

namespace rage::game {

void wishMountedGun(const std::string&, const Field&, DeclLibrary&, AssetWishes&) {}

std::unique_ptr<GamePart> makeMountedGunPart() { return nullptr; }

}  // namespace rage::game
