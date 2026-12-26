// The Authority's drop ships.
#include "engine/game/play/part.h"

namespace rage::game {

void wishDropShip(const std::string&, const Field&, DeclLibrary&, AssetWishes&) {}

std::unique_ptr<GamePart> makeDropShipPart() { return nullptr; }

}  // namespace rage::game
