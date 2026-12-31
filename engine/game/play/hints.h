// The hints that a new player gets: which button does what, when it is first of use, and a word on vendors, recipes and
// such. The levels set them off (idTarget_TutorialGui) and the data has the texts, with names of its own for the
// buttons: these are put into words here, once for the glass and once for a controller, and HudState has both. Some
// texts of the original do not fit what this version does and are replaced; a few are left out.
//
// Each comes once in a campaign. One that was gone before anybody could read it comes again, three times at most, if need be in
// the next level. Hints are only shown: the game goes on, and takes no notice of whether they are.
#pragma once
#include <string>

#include "engine/game/play/game.h"

namespace rage::game {

enum class Control : uint8_t { None, Use, Fire, Aim, Reload, Jump, Crouch, Sprint, Weapon, Ammo, Scope, Bandage, Throw, Inventory, Forward, Back, Brake, Boost, VehicleFire, VehicleWeapon, VehicleItem, Count };

struct Hint {
    std::string name;           // of the tutorialevent, in lower case
    std::string title;          // string id; mostly empty
    std::string touch, pad;     // the texts, ready to show; that for a controller has its buttons in brackets, "[A]": see app/pad_names.h
    Control control = Control::None;  // it goes away when the player has done that
    bool driving = false, walking = false;  // only good then
    bool whileTold = false;     // shown while somebody speaks as well
    bool minor = false;         // left out when there is another
    float seconds = 0;          // how long it stays at most
    std::string state, item;    // a gamestateint that is set by it; what the player needs for it to make sense
};
// False if there is no such hint, or it is not for this version.
bool readHint(const GameAssets& assets, const std::string& name, Hint& out);
// A text of the data with the names of the buttons put into words. `vehicle`: as they are while driving.
std::string sayControls(const std::string& text, bool pad, bool vehicle);
bool pressed(Control control, const GameInput& input);

}  // namespace rage::game
