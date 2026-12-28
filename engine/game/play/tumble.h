// Something small and loose that falls, bounces and comes to lie: empty cases, pieces of bodies.
#pragma once
#include "engine/game/play/solids.h"

namespace rage::game {

struct Tumbling {
    Vec3 at, before, speed;  // before: where it was a step ago
    Axis axis;
    Vec3 spin;              // about its own axes, radians per second
    float radius = 0.3f;    // how far its middle stays off what it hits
    float gravity = 750, bounce = 0.35f, slides = 0.7f;
    Vec3 half;              // of a box about its middle, along its own axes: such a thing ends up lying flat; zero: a ball
    bool rests = false;

    bool step(const LevelSolids& solids, float dt, TraceHit& hit);  // true: it hit something
    Mat4 place(float ahead, float size = 1) const;                  // ahead: between the last step and the next, 0 to 1

private:
    float out(Vec3 way) const;  // how far it reaches from its middle
    void lieDown(float dt);
    Vec3 floor, up;             // where a box came to rest
    bool lies = false;
};

}  // namespace rage::game
