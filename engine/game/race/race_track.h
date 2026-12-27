// The course of a race: the paths a level has for its racing drivers as a graph, the line of one lap through it, and the
// gates that have to be passed. Nothing here moves by itself.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "engine/game/race/race_defs.h"
#include "engine/game/world/world.h"

namespace rage::game {

struct RacePath {
    std::vector<Vec3> points;
    std::vector<float> widths;  // one for each point
};
// Those of the active entities, each in the direction of the race; paths that are for traffic only are left out.
// `layers`: only those that are in one of these, unless there are none.
std::vector<RacePath> racePaths(const World& level, const std::vector<std::string>& layers = {});

// A closed line, as a smooth curve in short pieces.
class RaceLine {
public:
    struct Place {
        Vec3 at, ahead;     // ahead: level and of length 1
        float width = 200;  // of the road
        float bend = 0;     // 1 / radius, to the left positive
    };
    RaceLine() = default;
    explicit RaceLine(const RacePath& closed);

    bool empty() const { return points_.empty(); }
    float length() const { return length_; }
    Place at(float s) const;  // any number; it goes round and round
    // The nearest place where the line leads that way; where a road is driven up and down again there are two.
    float projectAlong(Vec3 p, Vec3 ahead) const;
    // How far along the point is, 0 to length(). `near`: only within `reach` of there; negative: anywhere.
    // `facing`: which way he looks, for a road that the line leads both up and down.
    float project(Vec3 p, float near = -1, float reach = 1500, Vec3 facing = {}) const;
    // How fast one can be at s so as to get round the bends ahead, for so much sideways grip and braking.
    float speedAt(float s, float grip, float braking) const;

private:
    std::vector<Place> points_;  // every kStep or so
    std::vector<float> s_;
    float length_ = 0;
};

// A lap that comes past all the stops in order and ends where it begins, at the last of them. `taste` 0 gives the
// shortest one; other numbers may take another way where the road forks. Empty if there is none.
// `free`: as in a rally, where the paths need not make a lap: against their direction if there is no other way, over
// gaps between their ends, and off them to stops that lie beside.
RaceLine findLap(const std::vector<RacePath>& paths, const std::vector<Vec3>& stops, uint32_t taste = 0, bool free = false);

// One entity of the level describes a race: an idVehicleRaceEncounter.
struct RaceCourse {
    struct Gate {
        EntityId entity = kNoEntity;
        Vec3 at;
        float along = 0;  // on the line
    };
    struct Start {
        EntityId entity = kNoEntity;
        Vec3 at;
        float yaw = 0;
    };
    std::string race;
    std::vector<Gate> gates;  // of one lap; the last one is the finish. Of a rally: the points, one after the other
    std::vector<Vec3> stops;  // where the lines have to come past
    std::vector<Start> starts;
    std::vector<RacePath> paths;
    RaceLine line;
    bool twice = false;  // the line may lead up and down the same road
    EntityId lights[3] = {kNoEntity, kNoEntity, kNoEntity};  // red, yellow, green
    float difficulty = 1;
    std::string beep, lastBeep, introMusic, music, endSound, announcer;

    // Whether something that went from a to b passed a gate.
    bool passes(const World& level, size_t gate, Vec3 a, Vec3 b) const;
};
// False with a reason if the level has no such race or a part of it is missing.
bool readCourse(World& level, const RaceDef& race, RaceCourse& out, std::string& error, const std::function<Vec3(Vec3)>& ground = {});

}  // namespace rage::game
