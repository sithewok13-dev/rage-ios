// Whoever tries out everything he has, wherever he is: each gun with each kind of round, full and with nothing left, each
// thing to throw and to put up, and every button that is on the glass meanwhile. What a button offers has to happen, or it
// has to be said why not. Hands out all of it, so not in a game that is to go on.
#pragma once
#include <functional>
#include <string>

#include "engine/game/play/game.h"

namespace rage::game {

struct Stranger {
    std::function<Game&()> game;
    std::string place;          // what he calls where he is
    bool pockets = true;        // full
    bool mixed = false;         // instead of that: each button in the middle of each other one
    bool stay = true;           // he is put back after each thing that he tried
    // Prints a line for each thing with what came of it; returns how many of them begin with ODD.
    int tryAll();
};

}  // namespace rage::game
