// What the levels of a contest are made of: arenas with a clock and prizes for kills.
// The level tells how far it has come, as Event::Type::Signal of the entity that says so:
//   "contest start"  its fields say of what: phaseName, parTime (minutes), cashPerScore, numPhases, continueTarget
//   "contest stop"   the clock stands still
//   "contest score"  one more
//   "contest money"  value = dollars
//   "show gui" text2 = which one, SHOWGUI_...; its targets are for afterwards
// Who shows all that is play/contest_part.cpp.
#pragma once
#include "engine/game/world/world.h"

namespace rage::game {

void registerContestClasses(World& world);  // for World's constructor
void registerWellClasses(World& world);     // entities_well.cpp

}  // namespace rage::game
