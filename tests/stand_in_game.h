// A folder that looks like an installation of the game, with a few bytes in each file. All of it is made up.
#pragma once
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "tests/formats_data.h"

namespace fake {

inline std::string levelList(const std::vector<std::string>& pages) {
    Bytes b;
    b.be32(0).be32(0).be32(0).be32(uint32_t(pages.size()));
    for (const std::string& p : pages) b.string(p);
    return std::string(b.b.begin(), b.b.end());
}

inline void writeGame(const std::filesystem::path& root) {
    const auto put = [&](const std::string& name, const std::string& data) {
        std::filesystem::create_directories((root / name).parent_path());
        std::ofstream(root / name, std::ios::binary) << data;
    };
    const std::string at = "generated/buildgame/";
    const Bytes a = archive({{"file", "", at + "game/wasteland1/cave.mapresources", levelList({"cave", "cave", "hills"})},
                             {"file", "", at + "game/wasteland1/town.mapresources", levelList({"town", "hills", "../out"})},
                             {"file", "", at + "game/wasteland2/pit.mapresources", levelList({"pit"})},
                             {"file", "", at + "game/tracks/race.mapresources", levelList({"race"})},
                             {"file", "", at + "common.mapresources", levelList({})}});
    put("base/gameresources.resources", std::string(a.b.begin(), a.b.end()));
    put("base/streamed.resources", "sounds");
    put("base/english.streamed", "voices");
    put("base/french.streamed", "voix");
    put("base/video/intro.bik", "film");
    put("Rage.exe", "program");
    for (const char* p : {"_vmtr", "cave", "town", "pit", "race", "unused"}) put(std::string("virtualtextures/") + p + ".pages", p);
    put("dlc/more/virtualtextures/hills.pages", "hills");
}

}  // namespace fake
