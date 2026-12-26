#include "engine/game/world/job_board.h"

namespace rage::game {

std::vector<std::string> jobsOnBoard(World& world, const Entity& board) {
    std::vector<std::string> out;
    for (const std::string& job : board.fields.names("jobDeclList")) {
        const Field* d = world.decls().find("job", job);
        if (d && !d->boolean("edit.sniperMission") && world.jobs().available(job, world.playerQuery())) out.push_back(lowerName(job));
    }
    return out;
}

}  // namespace rage::game
