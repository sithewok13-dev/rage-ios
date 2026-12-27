// Writes the stand-in for the game that the simulator check lets the app copy: stand_in_game FOLDER [playable]
#include "tests/stand_in_game.h"

int main(int argc, char** argv) {
    if (argc < 2 || argc > 3) return 2;
    argc == 3 ? fake::writePlayableGame(argv[1]) : fake::writeGame(argv[1]);
    return 0;
}
