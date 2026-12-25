// Command line access to the game's archives. Run without arguments for help.
#include <sys/resource.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "../decl.h"
#include "../rage_level.h"
#include "../resources.h"

using namespace rage;

namespace {

int usage() {
    std::fputs(
        "ragels ls ARCHIVE [TEXT]        list entries whose type, name or file contains TEXT\n"
        "ragels cat ARCHIVE FILE         write one unpacked file to the standard output\n"
        "ragels verify ARCHIVE           unpack every entry; parse every decl and map list\n"
        "ragels game ROOT [mp]           check patches, map lists and audio streams together\n"
        "ragels map ROOT MAP [mp]        list the resources of a map\n"
        "ragels load ROOT MAP [MB] [mp]  load a map within a memory budget and report the cost\n"
        "ragels decl FILE                parse a decl from disk and print its tree\n"
        "ARCHIVE is a .resources or .patch file, ROOT is the folder that holds base/.\n",
        stderr);
    return 2;
}

int fail(const std::string& error) {
    std::fprintf(stderr, "error: %s\n", error.c_str());
    return 1;
}

bool endsWith(std::string_view s, std::string_view suffix) {
    return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
}

void printEntry(const ResourceEntry& e) {
    std::printf("%10u %10u  %-14.*s %.*s", e.size, e.packedSize, int(e.type.size()), e.type.data(),
                int(e.name.size()), e.name.data());
    if (!e.file.empty() && e.file != e.name) std::printf("  [%.*s]", int(e.file.size()), e.file.data());
    std::putchar('\n');
}

void printTree(const DeclNode& node, int depth) {
    std::printf("%*s", depth * 2, "");
    for (const DeclToken& t : node.tokens)
        std::printf(t.kind == DeclToken::Kind::String ? "\"%.*s\" " : "%.*s ", int(t.text.size()), t.text.data());
    if (!node.hasBlock) {
        std::putchar('\n');
        return;
    }
    std::puts("{");
    for (const DeclNode& c : node.children) printTree(c, depth + 1);
    std::printf("%*s}\n", depth * 2, "");
}

int verify(const std::string& path) {
    std::string error;
    ResourceArchive archive;
    if (!archive.open(path, error)) return fail(error);
    struct Count {
        uint64_t files = 0, bytes = 0;
    };
    std::map<std::string, Count> types;
    uint64_t empty = 0, bad = 0, decls = 0, badDecls = 0, lists = 0, badLists = 0, bytesOut = 0;
    std::vector<uint8_t> bytes;
    const auto start = std::chrono::steady_clock::now();
    const auto report = [&](uint64_t& counter) {
        if (++counter <= 20) std::fprintf(stderr, "%s\n", error.c_str());
    };
    for (const ResourceEntry& e : archive.entries()) {
        if (e.file.empty()) {
            ++empty;
            continue;
        }
        if (!archive.read(e, bytes, error)) {
            report(bad);
            continue;
        }
        Count& c = types[std::string(e.type)];
        ++c.files;
        c.bytes += bytes.size();
        bytesOut += bytes.size();
        const bool isDecl = endsWith(e.file, ".decl");
        if (isDecl || endsWith(e.file, ".entities")) {
            ++decls;
            Decl decl;
            bool ok = decl.parse(bytes.data(), bytes.size(), error);
            if (ok && isDecl && &decl.body() == &decl.root()) {
                error = "more than one block";
                ok = false;
            }
            error = std::string(e.file) + ": " + error;
            if (!ok) report(badDecls);
        } else if (endsWith(e.file, ".mapresources")) {
            ++lists;
            MapResources list;
            if (!list.parse(bytes.data(), bytes.size(), error)) {
                error = std::string(e.file) + ": " + error;
                report(badLists);
            }
        }
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    for (const auto& t : types)
        std::printf("%-24s %7llu files %12llu bytes\n", t.first.c_str(), (unsigned long long)t.second.files,
                    (unsigned long long)t.second.bytes);
    std::printf("%zu entries: %llu without a file, %llu failed, %llu bytes unpacked in %.1f s\n",
                archive.entries().size(), (unsigned long long)empty, (unsigned long long)bad,
                (unsigned long long)bytesOut, seconds);
    std::printf("text files parsed: %llu, failed: %llu; map lists parsed: %llu, failed: %llu\n",
                (unsigned long long)decls, (unsigned long long)badDecls, (unsigned long long)lists,
                (unsigned long long)badLists);
    return bad || badDecls || badLists;
}

int checkGame(const std::string& root, GameData::Mode mode) {
    std::string error;
    GameData game;
    if (!game.open(root, mode, error)) return fail(error);
    int problems = 0;
    const auto& archives = game.archives();
    for (size_t i = 0; i < archives.size(); ++i) {
        size_t replaced = 0;
        if (i)
            for (const ResourceEntry& e : archives[i]->entries()) replaced += archives[0]->findFile(e.file) != nullptr;
        std::printf("%s: %zu entries, %zu replace a file of the base archive\n", archives[i]->path().c_str(),
                    archives[i]->entries().size(), replaced);
    }

    for (const ResourceEntry& e : archives[0]->entries()) {
        if (!endsWith(e.file, ".mapresources")) continue;
        const size_t slash = e.file.rfind('/') + 1;
        const std::string_view map = e.file.substr(slash, e.file.size() - slash - 13);
        MapResources list;
        std::vector<std::vector<GameData::Hit>> hits;
        if (!game.loadMapResources(map, list, hits, error)) {
            std::printf("  %s\n", error.c_str());
            ++problems;
            continue;
        }
        size_t always = 0, patched = 0;
        for (size_t i = 0; i < hits.size(); ++i) {
            always += list.items[i].always();
            for (const auto& h : hits[i]) patched += h.archive != archives[0].get();
        }
        std::printf("  %-24.*s %6zu resources, %6zu always loaded, %3zu layers, %5zu patched files, textures:",
                    int(map.size()), map.data(), hits.size(), always, list.layers.size(), patched);
        for (const std::string& t : list.virtualTextures) std::printf(" %s", t.c_str());
        std::putchar('\n');
    }

    // The pieces of each stream file must not overlap and should fill the file.
    std::map<std::string, std::vector<std::pair<uint64_t, uint64_t>>> ranges;
    std::map<std::string, std::string> example;
    for (const auto& archive : archives)
        for (const ResourceEntry& e : archive->entries())
            if (e.type == "sample")
                for (uint32_t i = 0; i < e.pieceCount; ++i) {
                    const StreamPiece p = e.piece(i);
                    ranges[std::string(p.language)].emplace_back(p.offset, uint64_t(p.offset) + p.size);
                    std::vector<uint8_t> bytes;
                    if (ranges[std::string(p.language)].size() % 500 == 1 &&
                        !game.readStream(e, p.language, bytes, error))
                        example[std::string(p.language)] = error;
                }
    for (auto& [language, list] : ranges) {
        std::sort(list.begin(), list.end());
        list.erase(std::unique(list.begin(), list.end()), list.end());
        uint64_t end = 0, overlaps = 0, unaligned = 0;
        for (const auto& r : list) {
            overlaps += r.first < end;
            unaligned += (r.first & 0x3fff) != 0;
            end = std::max(end, r.second);
        }
        std::printf("  stream %-10s %6zu ranges, end at %llu, %llu overlap, %llu not on a 16 KB boundary%s%s\n",
                    language.empty() ? "(neutral)" : language.c_str(), list.size(), (unsigned long long)end,
                    (unsigned long long)overlaps, (unsigned long long)unaligned,
                    example.count(language) ? "; sample read: " : "; sample reads ok",
                    example.count(language) ? example[language].c_str() : "");
    }
    return problems ? 1 : 0;
}

int listMap(const std::string& root, const std::string& map, GameData::Mode mode) {
    std::string error;
    GameData game;
    MapResources list;
    std::vector<std::vector<GameData::Hit>> hits;
    if (!game.open(root, mode, error) || !game.loadMapResources(map, list, hits, error)) return fail(error);
    for (size_t i = 0; i < hits.size(); ++i) {
        for (const auto& h : hits[i]) printEntry(*h.entry);
        if (list.items[i].always()) continue;
        for (uint32_t l = 0; l < list.layers.size(); ++l)
            if (list.items[i].usedByLayer(l)) std::printf("%24slayer %s\n", "", list.layers[l].c_str());
    }
    return 0;
}

// Loads a map as the app would and reports time, sizes and peak memory of this process.
int loadMap(const std::string& root, const std::string& map, double budgetMb, GameData::Mode mode) {
    std::string error;
    Scene scene;
    RageLevelReport r;
    LoadOptions options;
    options.memoryBudget = size_t(std::max(0.0, budgetMb) * 1e6);
    const auto start = std::chrono::steady_clock::now();
    {
        GameData game;
        if (!game.open(root, mode, error) || !loadRageLevel(game, map, options, scene, error, &r)) return fail(error);
    }
    finalize(scene);
    if (!validate(scene, &error)) return fail(error);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
#ifdef __APPLE__
    const double peak = double(usage.ru_maxrss) / 1e6;
#else
    const double peak = double(usage.ru_maxrss) * 1024 / 1e6;
#endif
    const SceneStats s = sceneStats(scene);
    size_t expanded = 0;
    for (const Texture& t : scene.textures)
        for (const MipLevel& m : t.mips) expanded += size_t(m.width) * m.height * 4;
    std::printf("%s: %.1f s, peak %.0f MB, geometry %.0f MB, textures %.0f MB (%.0f MB as RGBA8), collision %.0f MB\n",
                map.c_str(), seconds, peak, double(s.geometryBytes) / 1e6, double(s.textureBytes) / 1e6, double(expanded) / 1e6,
                double(scene.collision.vertices.size() * sizeof(Vec3) + scene.collision.indices.size() * 4) / 1e6);
    std::printf("  %zu triangles, %zu draws, %zu areas (%zu missing), %zu objects (%zu without model), %zu virtual textures (pool %.0f MB), "
                "%zu texture problems\n",
                s.triangles, s.draws, r.areas, r.missingAreas, r.entities, r.missingModels, r.virtualTextures, double(scene.virtualPoolBytes) / 1e6, r.missingTextures);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return usage();
    const std::string command = argv[1], path = argv[2];
    const auto mode = std::strcmp(argv[argc - 1], "mp") == 0 ? GameData::Mode::Multiplayer : GameData::Mode::SinglePlayer;
    if (command == "verify") return verify(path);
    if (command == "game") return checkGame(path, mode);
    if (command == "map" && argc > 3) return listMap(path, argv[3], mode);

    if (command == "load" && argc > 3) return loadMap(path, argv[3], argc > 4 ? std::atof(argv[4]) : 0, mode);

    std::string error;
    std::vector<uint8_t> bytes;
    if (command == "decl") {
        RandomAccessFile file;
        if (!file.open(path, error)) return fail(error);
        bytes.resize(size_t(file.size()));
        Decl decl;
        if (!file.readAt(0, bytes.data(), bytes.size(), error) || !decl.parse(bytes.data(), bytes.size(), error))
            return fail(error);
        for (const DeclNode& n : decl.root().children) printTree(n, 0);
        return 0;
    }
    if (command != "ls" && command != "cat") return usage();
    ResourceArchive archive;
    if (!archive.open(path, error)) return fail(error);
    if (command == "ls") {
        const std::string_view text = argc > 3 ? argv[3] : "";
        for (const ResourceEntry& e : archive.entries())
            if (e.type.find(text) != text.npos || e.name.find(text) != text.npos || e.file.find(text) != text.npos)
                printEntry(e);
        return 0;
    }
    if (argc < 4) return usage();
    const ResourceEntry* e = archive.findFile(argv[3]);
    if (!e) return fail(std::string(argv[3]) + ": not in the archive");
    if (!archive.read(*e, bytes, error)) return fail(error);
    return std::fwrite(bytes.data(), 1, bytes.size(), stdout) == bytes.size() ? 0 : 1;
}
