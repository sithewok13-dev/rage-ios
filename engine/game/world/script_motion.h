// How level scripts move things: along a line or a spline, and turning once, up or down to an angle, or for ever.
#pragma once
#include <map>
#include <vector>

#include "engine/game/world/world.h"

namespace rage::game {

// Pitch, yaw and roll in degrees, as Axis::fromAngles takes them.
Vec3 anglesOf(const Axis& a);

// Part of a way covered after t of `total` seconds, for something that speeds up and slows down evenly.
float easedPart(float t, float total, float accelerate, float decelerate);

enum class MovePhase : uint8_t { Still, SpeedingUp, Steady, SlowingDown };
MovePhase movePhase(uint64_t ticks, uint64_t total, float accelerate, float decelerate);  // of the same, before its end

// Points along the path of an idSplinePath, close together; empty if it has none.
std::vector<Vec3> splinePoints(const Entity& spline);

class ScriptMotion {
public:
    // Seconds for the next moves; `speed` counts instead of the time when it is above 0.
    float time = 1, accelerate = 0, decelerate = 0, speed = 0;

    void begin(const Entity& self);  // what its fields say about these
    void moveTo(World& world, Entity& self, Vec3 position);
    bool follow(World& world, Entity& self, const Entity& spline);
    void turnBy(World& world, Entity& self, Vec3 angles);
    void turnTo(World& world, Entity& self, int axis, float angle, bool up);
    void turnTo(World& world, Entity& self, Vec3 angles);  // the shorter way about each axis
    // Degrees per second. With a time for slowing down it comes to rest after its time, otherwise never.
    void spin(World& world, Entity& self, Vec3 perSecond);
    // To and fro for ever. Guess: `speed` and `phase` as a sine takes them, in radians.
    void sway(World& world, Entity& self, float speed, float phase, Vec3 depth);
    void bob(World& world, Entity& self, float speed, float phase, Vec3 depth);  // the same, but along `depth`
    void stopMoving() { way_ = Way::None; }
    void stopTurning() { turn_ = Turn::None; }
    void setAngles(World& world, Entity& self, Vec3 angles);
    Vec3 angles(World& world, const Entity& self);

    // Before the entity gets another parent, or none.
    void rebase(World& world, const Entity& self, EntityId parent);

    void tick(World& world, Entity& self);
    bool busy() const { return (way_ != Way::None && way_ != Way::Bob) || turn_ == Turn::Once; }  // with something that ends
    bool turning() const { return turn_ != Turn::None; }
    MovePhase phase(const World& world) const;
    bool moving() const { return way_ != Way::None; }
    void state(StateIo& io);

private:
    enum class Way : uint8_t { None, Line, Spline, Bob };
    enum class Turn : uint8_t { None, Once, Endless, Sway };
    void place(World& world, Entity& self, Vec3 origin, const Axis& axis);
    void startTurn(World& world, Entity& self, Turn turn, Vec3 change);
    Vec3 turned(float seconds) const;  // since the start

    Way way_ = Way::None;
    Turn turn_ = Turn::None;
    Vec3 from_, to_;           // relative to the parent; a spline only has the first, as what is added to its points; bobbing: the middle and the depth
    EntityId spline_ = kNoEntity;
    std::vector<Vec3> points_;  // of the spline; not saved
    std::vector<float> lengths_;
    uint64_t moveStart_ = 0, moveTicks_ = 0, turnStart_ = 0, turnTicks_ = 0;
    float moveUp_ = 0, moveDown_ = 0, turnUp_ = 0, turnDown_ = 0;  // speed and phase when it bobs or sways
    Vec3 turnFrom_, change_;    // for ever: per second; swaying: the most
    Vec3 now_;                  // the angles it has, which may be beyond a full circle
};

}  // namespace rage::game
