// What the levels of a contest are made of: arenas with a clock and prizes for kills, and triggers that want to be shot.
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

// Where a line from a to b meets a volume, as a fraction of it; above 1: nowhere. 0: it starts inside.
float volumeOnWay(const ClipVolume& volume, Vec3 origin, const Axis& axis, Vec3 a, Vec3 b);

// The first trigger between a and b that responds to being shot, and where. kNoEntity: none.
EntityId shotTrigger(World& world, Vec3 a, Vec3 b, float& along);
// It was hit. Those that are not ready for it, or used up, do nothing.
void strikeTrigger(World& world, EntityId trigger, EntityId by);
// The same for everything that a blast reaches.
void blastTriggers(World& world, Vec3 at, float radius, EntityId by);

void registerContestClasses(World& world);  // for World's constructor
void registerWellClasses(World& world);     // entities_well.cpp

}  // namespace rage::game
