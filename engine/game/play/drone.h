// The Authority's drones: what the data says of one, and the ways between the waypoints of a level.
#pragma once
#include "engine/game/play/flight_path.h"

namespace rage::game {

enum class DroneState : uint8_t { Searching, Retreating, Hidden, SetSpeed, Same };

struct DroneOrders {
    // What it does near a thing in the level, as long as it was set off between `least` and `most` times.
    struct Point {
        std::string thing;
        uint32_t least = 0, most = ~0u;
        float distance = 256, slowDistance = 0;
        float seconds = 3;                    // that it looks at the thing
        float chance = 1;
        uint32_t scans = ~0u;
        std::string before, after;            // set off when it begins and when it is done
        DroneState then = DroneState::Same;
        std::string waypoint;                 // where to from there
        float speed = 0;                      // factor from there on; 0: as before
        bool holds() const { return slowDistance > 0 && distance <= 1; }  // it stops there and waits
    };
    struct Wound {
        uint32_t least = 0, most = ~0u;
        float health = 1;                     // share that may be left at the most
        std::string trigger;
        float seconds = -1, speed = 0;        // left to look; -1: as before
    };
    struct Engine {
        std::string sound;
        float minPitch = 0, maxPitch = 0, quiet = 0;  // semitones by speed; decibels without thrust
    };
    std::string model, path, waypoint, deathTrigger, scanSound, scanPlayerSound, explosionSound;
    DroneState state = DroneState::Searching;
    std::vector<Point> points;
    std::vector<Wound> wounds;
    std::vector<Engine> engines;
    float hurry = -1;                         // seconds left to look once it is set off; -1: as before
    float health = 100;
};
DroneOrders readDrone(const Field& edit);

// All the splines and waypoints for drones in a level. A waypoint names the spline it is on, and those to go to next.
class DroneRoads {
public:
    void build(const World& world);
    struct Waypoint {
        EntityId entity;
        std::string name;
        Vec3 at;
        int spline = -1;
        float along = 0;                      // on that
        std::vector<std::string> next;
        std::vector<float> weights;           // empty: all the same
    };
    bool empty() const { return splines_.empty(); }
    int find(const std::string& waypoint) const;     // -1: none
    const Waypoint& waypoint(int i) const { return waypoints_[size_t(i)]; }
    int splineOf(const std::string& name) const;     // -1: none
    const std::string& splineName(int i) const { return splines_[size_t(i)].name; }
    // From a place, preferably along `spline`, to a waypoint. Where two splines do not meet it goes straight.
    Curve way(Vec3 from, int spline, int waypoint) const;

private:
    struct Spline {
        std::string name;
        Curve curve;
    };
    // From one spline to another: how far along each, and how far the drone has to go between them.
    struct Join {
        int from, to;
        float out, in, gap;
    };
    void join();
    int nearest(Vec3 at) const;
    std::vector<Spline> splines_;
    std::vector<Waypoint> waypoints_;
    std::vector<Join> joins_;  // by `from`
};

}  // namespace rage::game
