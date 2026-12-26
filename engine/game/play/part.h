// A part of the game that runs along with a level, such as its cinematics or its mounted guns, and is written apart
// from Game. Each has a file of its own with the function that makes it; there is a new one for every start of a level.
#pragma once
#include <memory>

#include "engine/game/play/game.h"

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
    // Before the player does what the buttons say. True: he is held where he is and can use nothing; `in` may be changed.
    virtual bool steer(Game&, GameInput&) { return false; }
    virtual std::string note() { return {}; }  // instead of the objective, if there is something
    virtual void event(Game&, const Event&) {}  // after Game has dealt with it

    // A cinematic is to start. True: this part shows it, has a view() from now on, and calls World::finishCinematic at
    // the end. If no part wants it, Game passes over it behind a black picture.
    virtual bool film(Game&, EntityId /*camera*/, const std::string& /*animation*/) { return false; }
    // While there is a view it replaces the player's: he cannot do anything, no hands are drawn, enemies stand still and
    // the game cannot be saved. The level, scenes and settlers go on.
    virtual const GameView* view(float /*ahead*/) { return nullptr; }

    // Whether the level should go on as fast as it can while this part has the picture.
    virtual bool hurry() { return false; }
    // While it has the picture: what the use button would do, and the key of what is being said. Null and empty: nothing.
    virtual const char* prompt() { return nullptr; }
    virtual std::string subtitle() { return {}; }

    virtual void draw(Game&, DynamicFrame&, float /*ahead*/) {}  // ahead: where the picture is between two steps, 0 to 1
    virtual void state(StateIo&) {}  // for saving, and when the level is left; reading what is no good must do no harm
};

// These may give null.
std::unique_ptr<GamePart> makeFilmPart();    // cinematic/film_part.cpp
std::unique_ptr<GamePart> makeTurretPart();  // turret.cpp
std::unique_ptr<GamePart> makeScenePart();   // scene_part.cpp
std::unique_ptr<GamePart> makeWingstickPart();  // wingstick_game.cpp

}  // namespace rage::game
