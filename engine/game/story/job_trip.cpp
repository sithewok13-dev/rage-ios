#include "engine/game/story/job_trip.h"

#include <algorithm>

namespace rage::game {
namespace {

// Where the data says nothing: long enough to read what became of the job.
constexpr float kAfterwards = 3.5f, kAtOnce = 1;
constexpr float kLongest = 30;

}  // namespace

JobSpawn jobSpawn(DeclLibrary& decls, const std::string& job, JobState state) {
    JobSpawn out;
    const char* const which = state == JobState::Accepted        ? "acceptSpawnInfo"
                              : state == JobState::ReadyToTurnIn ? "readySpawnInfo"
                              : state == JobState::Completed     ? "completeSpawnInfo"
                              : state == JobState::Failed        ? "failSpawnInfo"
                                                                 : nullptr;
    const Field* d = which ? decls.find("job", job) : nullptr;
    const Field* s = d ? d->find(std::string("edit.jobAutoTransitionInfo.") + which) : nullptr;
    if (!s) return out;
    out.map = lowerName(s->text("mapName"));
    if (const size_t dot = out.map.rfind('.'); dot != std::string::npos && out.map.find('/', dot) == std::string::npos) out.map.resize(dot);
    out.spot = s->text("spawnSpot");
    for (const std::string& l : s->names("layerList")) out.layers.insert(lowerName(l));
    out.delay = clampf(float(s->number("delayTime", (state == JobState::Accepted ? kAtOnce : kAfterwards) * 1000)) / 1000, 0, kLongest);
    out.hideVehicles = s->boolean("hideVehicles");
    return out;
}

void JobTrip::io(StateIo& io) {
    io.io(job), io.io(map), io.io(layers), io.io(hideVehicles);
    io.map(kept, [&](std::vector<uint8_t>& b) { io.io(b); });
}

void TripAhead::io(StateIo& io) {
    io.io(job), io.enumeration(state, JobState::Failed), io.io(wait), io.io(asked);
}

}  // namespace rage::game
