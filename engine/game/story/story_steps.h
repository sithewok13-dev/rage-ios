// The main story as a list of points to start from, for tests: each says which jobs are how far, what the player has and
// where he is. The layers are those of the game's own tables, so any point can be tried without playing up to it.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "engine/game/story/story.h"

namespace rage::game {

struct StoryStep {
    std::string name, map, spot;
    // Since the step before: these jobs came this far, in this order, and these things were found in the levels. What
    // jobs hand out is not listed.
    std::vector<std::pair<std::string, JobState>> jobs;
    std::vector<std::pair<std::string, int>> items;
    bool beside = false;  // nothing of it holds for the steps after it
    bool later = false;   // jobs lie before it that nobody can do yet
};
// In the order of the story, from the first talk to Subway Town after the bridge.
const std::vector<StoryStep>& storySteps();

// Starts the campaign over at a step. False if there is no step of that name.
bool startAtStep(Story& story, DeclLibrary& decls, const std::string& name);

// The layers that are on in the whole game when a job has come that far, from the game's tables; empty if there is none.
std::set<std::string> layersAfter(DeclLibrary& decls, const std::string& job, JobState state);

}  // namespace rage::game
