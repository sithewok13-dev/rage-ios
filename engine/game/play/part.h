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
    virtual void settle() {}  // waits until nothing of it is worked on by another thread; see Game::restThreads
    // Before the player does what the buttons say. True: he is held where he is and can use nothing; `in` may be changed.
    virtual bool steer(Game&, GameInput&) { return false; }
    // Where the arrow is to lead instead. True: `to` has been set.
    virtual bool goal(Game&, Vec3& /*to*/) { return false; }
    virtual EntityId goalThing() const { return kNoEntity; }  // what is there, as of that call, if it is for a thing
    // Who has to fall before it goes on, and keeps the way shut until then: the arrow shows where he is. True: `at` has been set.
    virtual bool foe(Game&, Vec3& /*at*/) { return false; }
    virtual bool hurries() const { return false; }  // there also by a leap over an edge
    virtual std::string note() { return {}; }  // instead of the objective, if there is something
    virtual bool contest() const { return false; }  // where one is to win or lose without what helps elsewhere
    virtual float eases(Game&) { return 1; }  // of that: what is left of the harm done to the player
    virtual void event(Game&, const Event&) {}  // after Game has dealt with it
    virtual void heard(Game&, const SoundCue&) {}  // whatever is to be heard, once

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
    virtual std::string subtitle(const StringTable&) { return {}; }  // as much of it as goes with what is said now

    // What of it can be hit now. Asked for in every step, after step(); the pointers have to last until the next.
    virtual void targets(Game&, std::vector<Target*>&) {}
    // Whether something of it that waits for the player would fire at him there, also what is still folded away.
    virtual bool guards(Game&, Vec3 /*feet*/) { return false; }
    // Something went off in the level. Its targets in reach have been struck already; this is for whatever else minds.
    virtual void blast(Game&, const ProjectileDef&, Vec3 /*at*/, EntityId /*by*/) {}

    // A shot of anybody's went this far. For what does not stop it, such as water.
    virtual void shot(Game&, Vec3 /*from*/, Vec3 /*to*/) {}

    // Somebody was killed by this and has not begun to fall yet. True: it took his body apart.
    virtual bool slain(Game&, Bandit&, const HitBox* /*where*/, float /*damage*/, Vec3 /*at*/, Vec3 /*direction*/, uint32_t /*kinds*/) { return false; }

    // The same whether or not bodies are taken apart. `with`: a weapon, or what else of the player's did it; empty: nothing of his.
    virtual void felled(Game&, const Bandit&, bool /*head*/, EntityId /*by*/, bool /*unaware*/, uint32_t /*kinds*/, const std::string& /*with*/) {}

    // The player's bolt makes this one do what he wants from now on. False: not by this part.
    virtual bool control(Game&, Bandit&) { return false; }

    // The player is at something of this part, such as a mounted gun: he looks from there, does not walk and holds nothing,
    // while enemies and all else go on. step() gets what he does; getting off is up to the part.
    virtual const GameView* seat(float /*ahead*/) { return nullptr; }

    // The player drives: this part may change what his vehicle is told. True: he cannot get off, nor stop driving.
    virtual bool drives(Game&, DriveInput&) { return false; }
    // The player drives: this part may look at it from somewhere else.
    virtual void camera(const Game&, GameView&, float /*ahead*/) const {}
    virtual void hud(const Game&, HudState&) {}  // may add to what is shown, last of all
    virtual bool failing() const { return false; }  // the mission is lost, or the game over: nothing may be saved any more
    virtual bool failed() const { return false; }   // see Game::failed
    virtual bool finished() const { return false; } // see Game::finished
    // For things from the bag; see Game::usable, useItem and openWorkbench. town/town_part.cpp and gadget_part.cpp do that.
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
    virtual bool hasVehicles() const { return false; }  // that is what onWay() finds
    // What the weapons of the player's vehicle can aim at and follow.
    virtual void marks(Game&, std::vector<Game::Mark>&) {}
    // Something would hurt the player in his vehicle. True: the vehicle has taken it.
    virtual bool shield(Game&, float /*amount*/, Vec3 /*from*/, EntityId /*by*/) { return false; }
    virtual bool busy() { return false; }      // not a moment for saving
    virtual bool mayLeave() { return false; }  // busy, but whoever has to leave may
    virtual bool fighting() { return false; }  // the same, unless the player has to leave
    virtual bool wakes() { return false; }  // the player is dead, and this part will bring him back
    // What the player steers from afar, to be heard, and what happened to it since the last call.
    virtual const Vehicle* steered(std::vector<VehicleEvent>& /*happened*/) { return nullptr; }
    virtual void vehicles(std::vector<Game::Car*>&) {}  // that can be heard, besides the player's
    virtual void silent(std::vector<Game::Car*>&) {}    // the others that it draws: they only stand there
    // What the last draw() showed standing on the ground that is neither one of the level's people nor a Car, for the
    // shadow under it.
    struct Standing {
        Vec3 feet;                 // of a person; of a vehicle: the ground in the middle between its wheels
        Vec3 half[3];              // a vehicle's half extents, ahead, aside and up; all 0: a person
        bool vehicle() const { return lengthSq(half[0]) > 0; }
    };
    virtual void standing(std::vector<Standing>&) const {}

    virtual void state(StateIo&) {}  // for saving, and when the level is left; reading what is no good must do no harm
};

// These may give null.
std::unique_ptr<GamePart> makeOpeningPart();  // opening/opening_part.cpp; before the films, whose picture it may cover
std::unique_ptr<GamePart> makeFilmPart();    // cinematic/film_part.cpp
std::unique_ptr<GamePart> makeTurretPart();  // turret.cpp
std::unique_ptr<GamePart> makeScenePart();   // scene_part.cpp
std::unique_ptr<GamePart> makeMemoryPart();  // bandit_memory.cpp; before the orders, which have the last word
std::unique_ptr<GamePart> makeOrderPart();   // order_part.cpp; after the turrets, whose gunners have no orders
std::unique_ptr<GamePart> makeWingstickPart();  // wingstick_game.cpp
std::unique_ptr<GamePart> makeDropShipPart();    // dropship.cpp
std::unique_ptr<GamePart> makeDronePart();       // drone.cpp
std::unique_ptr<GamePart> makeEnemyTurretPart(); // enemy_turret.cpp
std::unique_ptr<GamePart> makeMountedGunPart();  // weapon_mounted.cpp
std::unique_ptr<GamePart> makeControlPart();     // weapon_control.cpp
std::unique_ptr<GamePart> makeRcBasePart();      // rcbase_part.cpp
std::unique_ptr<GamePart> makeScreenPart();  // screen_part.cpp
std::unique_ptr<GamePart> makeRidePart();    // ride_part.cpp
std::unique_ptr<GamePart> makeLastingPart();  // lasting_part.cpp
std::unique_ptr<GamePart> makeScriptPart();  // script_part.cpp
std::unique_ptr<GamePart> makeLevelPart();   // level_part.cpp
std::unique_ptr<GamePart> makeEndingPart();      // ending.cpp
std::unique_ptr<GamePart> makeTownPart();    // town/town_part.cpp
std::unique_ptr<GamePart> makeCarGadgetPart();  // car_gadgets.cpp; before the next, whose vehicle its shield covers
std::unique_ptr<GamePart> makeCarCombatPart();  // car_combat.cpp
std::unique_ptr<GamePart> makeTowerPart();      // tower.cpp
std::unique_ptr<GamePart> makeCardPart();    // town/card_part.cpp
std::unique_ptr<GamePart> makeGadgetPart();      // gadget_part.cpp
std::unique_ptr<GamePart> makeEffectsPart();     // level_effects.cpp
std::unique_ptr<GamePart> makeCrowdPart();       // cinematic/crowd_part.cpp
std::unique_ptr<GamePart> makeClothPart();       // cloth_part.cpp
std::unique_ptr<GamePart> makeJointedPart();     // jointed_part.cpp
std::unique_ptr<GamePart> makeStagedPart();      // staged_part.cpp
std::unique_ptr<GamePart> makeBalloonPart();     // balloon_part.cpp
std::unique_ptr<GamePart> makeZiplinePart();     // zipline_part.cpp
std::unique_ptr<GamePart> makeWaterPart();       // water_part.cpp
std::unique_ptr<GamePart> makeGorePart();        // gore_part.cpp
std::unique_ptr<GamePart> makeCasingPart();      // casing_part.cpp
std::unique_ptr<GamePart> makeThrownPart();      // thrown_part.cpp
std::unique_ptr<GamePart> makeFlarePart();       // flare_part.cpp
std::unique_ptr<GamePart> makeFirePart();        // fire_part.cpp
std::unique_ptr<GamePart> makeDrivenPart();      // driven_part.cpp
std::unique_ptr<GamePart> makeJumpPart();        // jump_part.cpp
std::unique_ptr<GamePart> makeHumPart();         // hum_part.cpp
std::unique_ptr<GamePart> makeDeedsPart();       // deeds.cpp
std::unique_ptr<GamePart> makeHintPart();        // hints.cpp
std::unique_ptr<GamePart> makeDriveMusicPart();  // drive_music.cpp; after all that may have music
std::unique_ptr<GamePart> makeVideoPart();       // video_part.cpp
std::unique_ptr<GamePart> makeStanleyPart();    // stanley_part.cpp
std::unique_ptr<GamePart> makeMeteorPart();     // meteor_part.cpp
std::unique_ptr<GamePart> makeRacePart();       // race/race_part.cpp
std::unique_ptr<GamePart> makePaddockPart();    // race/paddock_part.cpp
std::unique_ptr<GamePart> makeContestPart();    // contest_part.cpp
std::unique_ptr<GamePart> makeLegendPart();  // legend_part.cpp
std::unique_ptr<GamePart> makeDefibPart();      // defib_part.cpp
std::unique_ptr<GamePart> makeGiantPart();      // huge_mutant.cpp
std::unique_ptr<GamePart> makeAnnouncementPart();  // announcement_part.cpp

}  // namespace rage::game
