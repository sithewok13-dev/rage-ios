#include "engine/game/cinematic/music_cues.h"

#include <cctype>
#include <cstdlib>

#include "engine/core/math.h"
#include "engine/game/world/fields.h"

namespace rage::game {

std::map<std::string, std::vector<MusicCue>> readMusicCues(const std::string& script) {
    std::string s;
    for (size_t i = 0; i < script.size(); ++i) {
        if (script.compare(i, 2, "//") == 0) {
            while (i < script.size() && script[i] != '\n') ++i;
            s += '\n';
        } else if (script.compare(i, 2, "/*") == 0) {
            i = script.find("*/", i + 2);
            if (i == std::string::npos) break;
            ++i;
        } else if (script[i] == '\n' || !std::isspace(static_cast<unsigned char>(script[i]))) {
            s += script[i];
        }
    }
    std::map<std::string, std::vector<MusicCue>> out;
    for (size_t at = s.find("void"); at != std::string::npos;) {
        const size_t next = s.find("\nvoid", at + 1), end = next == std::string::npos ? s.size() : next, bracket = s.find('(', at);
        const std::string name = bracket < end ? s.substr(at + 4, bracket - at - 4) : "";
        if (!name.empty() && name.find(':') == name.npos) {
            const std::string body = s.substr(bracket, end - bracket);
            static const std::string kWait = "sys.wait(", kSound = ".setSoundShader(@sound(\"";
            float seconds = 0;
            std::vector<MusicCue> cues;
            for (size_t i = 0; i < body.size(); ++i) {
                if (body.compare(i, kWait.size(), kWait) == 0) seconds += clampf(std::strtof(body.c_str() + i + kWait.size(), nullptr), 0, 600);
                if (body.compare(i, kSound.size(), kSound) != 0) continue;
                const size_t from = i + kSound.size(), quote = body.find('"', from);
                if (quote == std::string::npos) break;
                std::string sound = body.substr(from, quote - from);
                if (sound.compare(0, 6, "music/") == 0) cues.push_back({seconds, std::move(sound)});
            }
            if (!cues.empty()) out[lowerName(name)] = std::move(cues);
        }
        at = next == std::string::npos ? next : next + 1;
    }
    return out;
}

}  // namespace rage::game
