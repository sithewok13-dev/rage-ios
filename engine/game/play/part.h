// A part of the game that runs along with a level, such as its cinematics or its mounted guns, and is written apart
// from Game. Each has a file of its own with the function that makes it; there is a new one for every start of a level.
#pragma once
#include <memory>

#include "engine/game/play/game.h"
#include "engine/game/town/screen.h"

namespace rage::game {

class GamePart {
public:
    virtual ~GamePart() = default;
    virtual const char* name() const = 0;  // under which its state is saved, for each level

    virtual void classes(World&) {}  // before the level loads: World::registerClass and registerScript
    // Everybody is there and nothing has happened yet; state() was called before if there was something to go on from.
    virtual void begin(Game&) {}
    // Every 1/60 s before the level's own step, whatever the player does: also while he is dead and during cinematics,
    // which may run faster than time.
    virtual void step(Game&, const GameInput&) {}
    virtual void event(Game&, const Event&) {}  // after Game has dealt with it

    // A cinematic is to start. True: this part shows it, has a view() from now on, and calls World::finishCinematic at
    // the end. If no part wants it, Game passes over it behind a black picture.
    virtual bool film(Game&, EntityId /*camera*/, const std::string& /*animation*/) { return false; }
    // While there is a view it replaces the player's: he cannot do anything, no hands are drawn, enemies stand still and
    // the game cannot be saved. The level, scenes and settlers go on.
    virtual const GameView* view(float /*ahead*/) { return nullptr; }

    // Whether the level should go on as fast as it can while this part has the picture.
    virtual bool hurry() { return false; }
    virtual bool handsDown() { return false; }  // the player's hands are out of sight, and of use
    // While it has the picture: what the use button would do, and the key of what is being said. Null and empty: nothing.
    virtual const char* prompt() { return nullptr; }
    virtual std::string subtitle() { return {}; }

    // For things from the bag; see Game::usable, useItem and openWorkbench. Only the town does that; town/town_part.cpp.
    virtual std::string usable(Game&, const std::string& /*item*/) { return {}; }
    virtual bool useItem(Game&, const std::string& /*item*/) { return false; }
    virtual void openWorkbench(Game&) {}
    virtual Screen* screen() { return nullptr; }
    virtual bool holds(Game&) { return false; }  // the whole game stands still for this step

    virtual void draw(Game&, DynamicFrame&, float /*ahead*/) {}  // ahead: where the picture is between two steps, 0 to 1

    // ---- For parts with things that can be shot at, and with vehicles.
    // The first of them on the way from a to b, as a fraction of it; above 1: none. struck() is about that one, if the
    // player's shot got no farther.
    virtual float onWay(Vec3 /*a*/, Vec3 /*b*/) { return 2; }
    virtual void struck(Game&, Vec3 /*at*/, Vec3 /*direction*/, float /*damage*/, EntityId /*by*/) {}
    virtual void blast(Game&, const ProjectileDef&, Vec3 /*at*/, EntityId /*by*/) {}  // something went off
    // What the weapons of the player's vehicle can aim at and follow.
    virtual void marks(Game&, std::vector<Game::Mark>&) {}
    // Something would hurt the player in his vehicle. True: the vehicle has taken it.
    virtual bool shield(Game&, float /*amount*/, Vec3 /*from*/, EntityId /*by*/) { return false; }
    // The player drives: this part may change what his vehicle is told. True: he cannot get off, nor stop driving.
    virtual bool drives(Game&, DriveInput&) { return false; }
    virtual void hud(const Game&, HudState&) {}
    virtual bool busy() { return false; }      // not a moment for saving
    virtual bool fighting() { return false; }  // the same, unless the player has to leave
    virtual bool wakes() { return false; }  // the player is dead, and this part will bring him back
    virtual void vehicles(std::vector<Game::Car*>&) {}  // that can be heard, besides the player's

    virtual void state(StateIo&) {}  // for saving, and when the level is left; reading what is no good must do no harm
};

// These may give null.
std::unique_ptr<GamePart> makeOpeningPart();  // opening/opening_part.cpp; before the films, whose picture it may cover
std::unique_ptr<GamePart> makeFilmPart();    // cinematic/film_part.cpp
std::unique_ptr<GamePart> makeTurretPart();  // turret.cpp
std::unique_ptr<GamePart> makeScenePart();   // scene_part.cpp
std::unique_ptr<GamePart> makeTownPart();    // town/town_part.cpp
std::unique_ptr<GamePart> makeCarCombatPart();  // car_combat.cpp
std::unique_ptr<GamePart> makeTowerPart();      // tower.cpp
std::unique_ptr<GamePart> makeRacePart();       // race/race_part.cpp
std::unique_ptr<GamePart> makePaddockPart();    // race/paddock_part.cpp
std::unique_ptr<GamePart> makeScriptPart();     // script_part.cpp
std::unique_ptr<GamePart> makeContestPart();    // contest_part.cpp
std::unique_ptr<GamePart> makeAllyPart();       // ally_part.cpp
std::unique_ptr<GamePart> makeGiantPart();      // huge_mutant.cpp
std::unique_ptr<GamePart> makeBreakablesPart();  // breakables.cpp
std::unique_ptr<GamePart> makeErrandPart();     // errands.cpp

}  // namespace rage::game
