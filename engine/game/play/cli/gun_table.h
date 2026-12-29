// What a gun is like in the hand, measured with the finger on the button and not read from what it should be: one line for every
// gun and every kind of round it takes. Hands out all of them, so not in a game that is to go on.
#pragma once
#include "engine/game/play/game.h"

namespace rage::game {

// Whoever stands there must be left alone meanwhile.
void printGunTable(Game& game);
// The same for what is on vehicles: what the triggers do when they are held, and how the shots scatter.
void printCarGunTable(DeclLibrary& decls);

}  // namespace rage::game
