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

// Hands of one joint, with nothing to be seen on them.
inline Bytes bareHands() {
    const uint32_t joints = 8, pose = 48, parents = pose + joints * 40, size = parents + joints * 2;
    Bytes m;
    m.be32(0x19364d4d).be32(0).zeros(24).zeros(11);
    m.be16(size).be16(size).be16(1).be16(0).be16(0).be16(pose).be16(parents).zeros(pose - 12);
    for (uint32_t i = 0; i < joints; ++i) m.zeros(12).f32(1);
    for (uint32_t i = 0; i < joints * 3; ++i) m.f32(1);
    m.zeros(joints * 12);
    for (uint32_t i = 0; i < joints; ++i) m.be16(0xffff);
    m.string("origin");
    for (uint32_t i = 1; i < joints; ++i) m.string("");
    m.zeros(joints);
    for (uint32_t i = 0; i < joints * 12; ++i) m.f32(i % 12 == 0 || i % 12 == 5 || i % 12 == 10 ? 1 : 0);
    return m.zeros(24).be32(0).be32(0).be32(0x19364d4d);
}

// Another one that can be played: the first place of the story and those of "Try something", each no more than a square floor.
// There is nobody and nothing in them. A race finds no start there, so it is over at once and leads out again.
constexpr uint32_t kLevelsOfPages = 7;  // 5461 pages, some 57 MB on the device
inline void writePlayableGame(const std::filesystem::path& root) {
    const auto text = [](const Bytes& b) { return std::string(b.b.begin(), b.b.end()); };
    const auto put = [&](const std::string& name, const std::string& data) {
        std::filesystem::create_directories((root / name).parent_path());
        std::ofstream(root / name, std::ios::binary) << data;
    };
    std::vector<Entry> all;
    const auto file = [&](const std::string& name, const std::string& data) { all.push_back({"file", name, name, data}); };
    const auto decl = [&](const std::string& name, const std::string& data) { file("generated/decls/" + name + ".decl", data); };
    const float size = 8000;  // whoever begins in the middle runs for some twelve seconds until its edge
    for (const char* const map : {"game/wasteland1/wasteland1", "game/wasteland1/wellspring", "game/wasteland1/bash_tv", "game/tracks/dusty8"}) {
        const std::string at = std::string("maps/") + map + "/", name = std::string(map).substr(std::string(map).rfind('/') + 1);
        file(at + "_combo/" + name + ".proc", "mapProcFile005\ninterAreaPortals { 1 0 }\n");
        all.push_back({"model", at + "_combo/_area0.bmodel", at + "_combo/_area0.bmodel", text(squareModel(at + "mega.decl", size, 0))});
        all.push_back({"material", at + "mega.decl", at + "mega.decl", "{\nstageProgram landUniqueBump\nlandDimensions 1\nlandPageFile \"" + name + "\"\n}"});
        all.push_back({"cm", at + "_combo/world", at + "_combo/world.bcm", text(floorCollision(size, 0x1))});
        file(std::string("maps/") + map + ".entities",
             "Version 3\nentity {\nentityDef start {\nclass = \"idPlayerStart\";\nedit = {\nspawnPosition = { x = 4000; y = 4000; z = 1; }\n}\n}\n}\n");
        // The first place has so many that their pools can be made smaller and larger again: testPagesComeBack.
        put("virtualtextures/" + name + ".pages", text(name == "wasteland1" ? manyPagesFile(kLevelsOfPages) : pagesFile()));
        file(std::string("generated/buildgame/") + map + ".mapresources", name == "dusty8" ? levelList({name, "dirttrack_terrain"}) : levelList({name}));  // a track has its ground in a file of its own
    }
    for (const char* const more : {"_vmtr", "dirttrack_terrain"}) put(std::string("virtualtextures/") + more + ".pages", text(pagesFile()));
    put("base/streamed.resources", "sounds");
    put("base/english.streamed", "voices");
    for (const char* const race : {"timetrial", "sponsored"})
        decl(std::string("race/races/dusty8/forward/") + race, "{ edit = { raceDescription = \"made_up\"; usePlayerKey = false; raceDebugVars = { fallbackPlayerVehicle = \"vehicle/made_up\"; } } }");
    decl("racedescription/made_up", "{ edit = { raceType = \"RACETYPE_TIMETRIAL\"; mapName = \"game/tracks/dusty8\"; raceLayers = { num = 1; item[0] = \"made_up\"; } } }");
    all.push_back({"md6Def", "player/fp_hands.md6", "player/fp_hands.md6", "{\ninit {\nmesh \"hands.md6mesh\"\n}\n}\n"});
    all.push_back({"baseModel", "hands.md6mesh", "hands.bmd6model", text(bareHands())});
    file("strings/english.lang", "{\n\"#str_difficulty_desc0\" \"Gentle\"\n\"#str_difficulty_desc1\" \"Middling\"\n\"#str_difficulty_desc2\" \"Rough\"\n\"#str_difficulty_desc3\" \"Roughest\"\n}\n");
    decl("job/jobs/support/support_game_start", "{ edit = { } }");
    put("base/gameresources.resources", text(archive(all)));
}

}  // namespace fake
