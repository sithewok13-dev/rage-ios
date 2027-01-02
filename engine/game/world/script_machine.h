// Runs the script of a level: its functions, script objects and threads, and the movers that they send about.
//
//   World world(decls, jobs);
//   useLevelScript(world, text);   // the level's own file, before load()
//   world.load(...);
//
// Whatever of the script map entities name, as scriptObject or as `call`, is run from then on, and the same goes for
// main(). The state of all threads is saved with the level. Only the maps in runsLevelScript() work like this so far; the
// others have what they need written by hand. Objects and functions that somebody registered for one map stay his.
//
// What needs the host comes as Event::Type::Signal of the entity it is about, with these texts:
//   "script sound CHANNEL"  text2 = sound; replaces what the entity has on that channel
//   "script say NAME"       text2 = voiceover, said by somebody with that name (a string key)
//   "speaker on"            an idSound plays; text2 = its sound now, value 1: over and over
//   "speaker off"
//   "script fade CHANNEL"   value = decibels on top of its own, text2 = within how many seconds
//   "script color"          text2 = red, green, blue
//   "script light"          value 1: on
//   "script hide hud"       of the player: nothing is written over the picture from here on
//   "script fx"             text2 = condition, FX_...; value 1: it begins, 0: it is over
//   "script action_NAME"    somebody is told to do something; text2 = the arguments, with | between them
//   "script drops orders"   what is left of the orders before is not to be done any more: something else comes up
//   "script spin"           text2 = what it turns by, as "x y z"; with "throw", whose text2 is its speed
//   "hold player", "fade"   as play/level_part.cpp takes them
//   "script highlight"      value 1: it is to be seen that something can be done with it
//
// A thread that sys.threadCall() starts on a character, and init() of one, waits at each order until it is done. Whoever
// moves the character says so in Actor::order: Taken when he begins, None when he is done, BrokenOff if he will not go on.
// An order that nobody takes counts as done after a moment.
#pragma once
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "engine/game/world/script_motion.h"
#include "engine/game/world/script_program.h"
#include "engine/game/world/world.h"

namespace rage::game {

// Whether the script of this map is to be run; `map` as in "game/wasteland1/wellspring".
bool runsLevelScript(std::string_view map);
// Of a map whose missions were written by hand: the functions of its script that are run all the same. Empty: none.
std::vector<std::string> levelScriptParts(std::string_view map);

// Has the world run this script in the level it loads next. Problems with reading it are in the result.
// With `parts` only these functions, when the level calls them, and these objects; and main() only if it is among them.
// `derives`: see ScriptProgram::read.
std::shared_ptr<const ScriptProgram> useLevelScript(World& world, std::string_view text, const std::vector<std::string>& parts = {}, bool derives = false);

// For tests and tools: what the script asked for and nobody could do, one line each.
std::vector<std::string> scriptComplaints(World& world);
// Whether a mover is on its way because a script wants it.
bool scriptMoves(World& world, EntityId mover);
MovePhase scriptMovePhase(World& world, EntityId mover);  // of what ends or goes on evenly
// The value of a global variable, or of a member of the object on an entity.
ScriptValue scriptGlobal(World& world, const std::string& name);
ScriptValue scriptMember(World& world, EntityId entity, const std::string& name);

}  // namespace rage::game
