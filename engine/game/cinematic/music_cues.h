// The music of the cinematics is put on by functions of the level's script. The scripts are not run; this picks out what
// those functions play.
#pragma once
#include <map>
#include <string>
#include <vector>

namespace rage::game {

// Music that a function of a level's script puts on: `seconds` after the call.
struct MusicCue {
    float seconds = 0;
    std::string sound;
};
// By name of the function. Only of plain functions that wait, choose a sound for a speaker and switch it on.
std::map<std::string, std::vector<MusicCue>> readMusicCues(const std::string& script);

}  // namespace rage::game
