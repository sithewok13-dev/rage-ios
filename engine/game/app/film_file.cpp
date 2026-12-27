#include "engine/game/app/film_file.h"

#include <algorithm>
#include <filesystem>

namespace rage::app {
namespace {

namespace fs = std::filesystem;

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
    return s;
}

}  // namespace

std::string findFilm(const std::string& gameDir, const std::string& name) {
    if (gameDir.empty()) return {};
    fs::path at = gameDir;
    for (const std::string& part : {std::string("base"), std::string("video"), name + ".mp4"}) {
        std::error_code error;
        fs::path found;
        for (fs::directory_iterator i(at, error), end; !error && i != end; i.increment(error))
            if (lower(i->path().filename().string()) == part) found = i->path();
        if (found.empty()) return {};
        at = found;
    }
    std::error_code error;
    if (!fs::is_regular_file(at, error) || error) return {};
    const auto size = fs::file_size(at, error);
    return error || size == 0 ? std::string() : at.string();
}

float filmVolume(const Settings& s) { return std::clamp(std::max({s.music, s.effects, s.voices}), 0.0f, 1.0f); }

}  // namespace rage::app
