// The Authority's drop ships, and the men they let out; see dropship.cpp.
#pragma once
#include "engine/game/play/flight_path.h"

namespace rage::game {

struct ShipOrders {
    struct Cargo {
        std::string spawner;
        int count = 1;
        bool whenClear = false;  // not before those let out earlier are dead
    };
    struct Engine {
        std::string sound;
        float minPitch = 0, maxPitch = 0, minVolume = 0, maxVolume = 0;  // from hovering to full speed
    };
    std::string model, inName, outName;  // the splines of coming and going; either may be empty
    float inSpeed = 1, outSpeed = 1;     // factors on the table
    std::vector<std::pair<float, float>> speeds;  // by the distance from where it hovers
    std::vector<Cargo> cargo;
    std::vector<Engine> engines;
    std::string pack;                    // static model on the back of whoever jumps
    float between = 1;                   // seconds from one man to the next
    float dust = 0;                      // seconds from one cloud below it to the next; 0: none
    float soundFade = 1, powerDown = 0;  // seconds; powerDown: it lands at the end of its way
    bool waits = false;                  // hovers where it is until the level sets it off

    float speedAt(float distance) const;  // units per second
};
ShipOrders readShip(DeclLibrary& decls, const Field& edit);

}  // namespace rage::game
