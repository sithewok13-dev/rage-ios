// What the player can put to use while he drives, besides weapons and repair: a shield, mines, bombs that roll to the
// next enemy, a gun that flies along, and a shock that throws the others off their wheels. They are things from the bag,
// "vehicle/quickuse/..."; what each does is told by its description, and all damage by the data.
//
// GameInput while driving: `throwItem` uses the chosen one, `nextThrowable` chooses another. HudState::throwable is the
// chosen one, as with what is thrown on foot.
//
// In a race nobody uses what he owns: the race hands out so many of each, to the others as well where it does not say
// that they are the player's only.
#pragma once
#include <string>
#include <vector>

#include "engine/game/play/part.h"
#include "engine/game/race/race_defs.h"
#include "engine/game/world/decl_library.h"

namespace rage::game {

struct CarGadgetDef {
    enum class Kind : uint8_t { Mine, Shield, Shock, Bomb, Gun };
    Kind kind = Kind::Mine;
    std::string item, name;   // name: a string id
    std::string sound;        // of using it
    std::string model;        // md6 def; may be empty
    std::string projectile;   // of a mine or bomb
    std::string weapon;       // of the gun
    std::string humSound, endSound;
    float reach = 0;          // of the shock
    float sees = 12000, loses = 14000;  // of a bomb: how far off it goes after somebody, and lets go of him
};
class CarGadgets : public GamePart {
public:
    static CarGadgets* of(Game& game) { return dynamic_cast<CarGadgets*>(game.part("vehicle gadgets")); }
    // A race begins, or begins again, among the racers of CarCombat.
    virtual void race(Game& game, const std::vector<RaceDef::Item>& items) = 0;
    virtual int left(size_t racer, const std::string& item) const = 0;  // 0 is the player
};

// False if there is no such thing, or it does nothing here.
bool readCarGadget(DeclLibrary& decls, const std::string& item, CarGadgetDef& out);
// Lower case names of the md6 defs that they need.
std::vector<std::string> carGadgetModels(DeclLibrary& decls);

}  // namespace rage::game
