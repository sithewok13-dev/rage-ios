// Classes that came with the base of the bomb cars: doors that are models with an animation of their own, and stores that
// only a bomb car blows up. What of it is seen and heard is in play/rcbase_part.cpp.
#pragma once
#include "engine/game/world/entities.h"

namespace rage::game {

// idDoor_Animated, but for those of the opening; see opening/opening_classes.h. The model's clips "open" and "close" move its joints, and pieces of its collision hang on those; the
// entity itself stays where it is. angle() is how far it is open, from 0 to 1. It never closes by itself.
class JointDoorLogic : public DoorLogic {
public:
    void use(World& world, Entity& self, EntityId user) override;
    const char* prompt(World& world, const Entity& self) override;
    void timer(World&, Entity&, int, EntityId) override {}
    void setSeconds(float seconds) { seconds_ = std::max(seconds, 0.1f); }  // how long the clip is; known to the host

protected:
    void swing(World& world, Entity& self, EntityId by) override;
    void place(World&, Entity&) override {}

private:
    float seconds_ = 2;
};

// A bomb car went off at `at`: sets off every idTrigger_RcBombcar_Damage that is within `radius`. Each works once, and
// sends Signal "watch" with the entity from which the player is to see what comes of it. The number of them.
int bombCarWentOff(World& world, Vec3 at, float radius, EntityId by);

}  // namespace rage::game
