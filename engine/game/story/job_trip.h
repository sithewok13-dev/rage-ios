// Jobs that take the player somewhere by themselves: "jobAutoTransitionInfo" of a job decl. Taking such a job brings him
// to a map as it is for this job alone, with the layers that the job names and nothing else; ending it may bring him
// back. The level that the campaign knows stays as it was meanwhile: the trip has one of its own, which is forgotten
// afterwards. A job without layers is a way to travel, no more.
//
// Story does all of it. A job that is still open when its trip ends otherwise, by driving off for example, has failed
// and can be taken again.
#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "engine/game/world/decl_library.h"
#include "engine/game/world/jobs.h"
#include "engine/game/world/state_io.h"

namespace rage::game {

// Where a job brings the player when it gets to a state.
struct JobSpawn {
    std::string map, spot;         // map: lower case and without an extension; empty if it brings him nowhere
    std::set<std::string> layers;  // lower case
    float delay = 0;               // seconds
    bool hideVehicles = false;     // he is there on foot
    explicit operator bool() const { return !map.empty(); }
};
JobSpawn jobSpawn(DeclLibrary& decls, const std::string& job, JobState state);

// One under way.
struct JobTrip {
    std::string job, map;
    std::set<std::string> layers;
    bool hideVehicles = false;
    std::map<std::string, std::vector<uint8_t>> kept;  // what the parts of the game knew of the map before
    void io(StateIo& io);
};

// One that is about to begin or to end.
struct TripAhead {
    std::string job;
    JobState state = JobState::None;  // that the job got to
    float wait = 0;                   // seconds
    bool asked = false;               // the way was asked for
    void io(StateIo& io);
};

}  // namespace rage::game
