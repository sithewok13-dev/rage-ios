// What drop ships and drones share: the splines they fly along, and what the level tells them.
#pragma once
#include "engine/game/play/assets.h"
#include "engine/game/play/part.h"
#include "engine/game/play/script_flights.h"

namespace rage::game {

// The curve of an idSplinePath or idAISplinePath. Points of the kind "NURBS" pull at it, and it only goes through the
// first and the last; it goes through all others. Empty when there are fewer than two that make sense.
Curve flightCurve(const Field& spline);

// How far along the curve is closest to `at`, and how far away that is.
float nearestOn(const Curve& curve, Vec3 at, float* away = nullptr);

// Counts how often the level has set something off; the part that moves it looks here.
class CalledLogic : public EntityLogic {
public:
    void activate(World&, Entity&, EntityId) override { ++calls; }
    void state(StateIo& io) override;
    uint32_t calls = 0;
};
uint32_t callsOf(const Entity& e);

// `value` moved towards `goal` by at most `step`.
float approach(float value, float goal, float step);
float yawOf(const Axis& a);
// Placed at `at`, with the nose up by `pitch` and the left side up by `roll`; radians.
Mat4 attitude(Vec3 at, float yaw, float pitch, float roll);

// A number of the level's data: `fallback` unless it is between the two.
float sane(const Field& f, const char* key, float fallback, float least, float most);

// Tells once in the log, and in the tools, of a sound or model that is missing.
class Missing {
public:
    void sound(Game& g, const std::string& name);
    void model(Game& g, const std::string& name);

private:
    std::set<std::string> told_;
};

}  // namespace rage::game
