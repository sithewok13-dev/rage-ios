// Writes the pictures that menus, maps and cards use into a page file of their own, about a hundredth of the whole
// _vmtr.pages, for a device without the room for that:  rage_pages ROOT OUT [PREFIX...]
// ROOT is the folder that holds base/. OUT goes to virtualtextures/_vmtr_small.pages on the device. The PREFIXes say
// which materials to take; without any it is textures/guis/.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <set>

#include "engine/formats/material.h"
#include "engine/formats/resources.h"
#include "engine/formats/vt.h"

using namespace rage;

int main(int argc, char** argv) {
    if (argc < 3) return std::fputs("rage_pages ROOT OUT [PREFIX...]\n", stderr), 2;
    std::vector<std::string> prefixes(argv + 3, argv + argc);
    if (prefixes.empty()) prefixes = {"textures/guis/"};
    GameData game;
    VtFile pages;
    std::string error;
    if (!game.open(argv[1], GameData::Mode::SinglePlayer, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    const std::string from = game.virtualTexturePath("_vmtr", ".pages");
    if (!pages.open(from, &error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    const std::string folder = "generated/decls/material/", ending = ".decl";
    std::set<std::string> names;
    for (const auto& archive : game.archives())
        for (const ResourceEntry& e : archive->entries()) {
            if (e.file.size() <= folder.size() + ending.size() || e.file.compare(0, folder.size(), folder) != 0) continue;
            const std::string name(e.file.substr(folder.size(), e.file.size() - folder.size() - ending.size()));
            for (const std::string& p : prefixes)
                if (name.compare(0, p.size(), p) == 0) names.insert(name);
        }
    const double texels = double(pages.pagesWide()) * kVtPagePayload;
    std::set<std::pair<uint32_t, uint32_t>> wanted;
    int taken = 0;
    for (const std::string& name : names) {
        std::vector<uint8_t> text;
        MaterialDecl decl;
        if (!game.readFile(folder + name + ending, text, error) || !parseMaterial(name, std::string(text.begin(), text.end()), decl, &error)) {
            std::fprintf(stderr, "%s: %s\n", name.c_str(), error.c_str());
            continue;
        }
        if (!decl.hasVirtualMapping) continue;
        const VirtualMapping& m = decl.mapping;
        // One that takes up more than a sixteenth of the whole is no picture but a mistake.
        if (!(m.biasS >= 0 && m.biasT >= 0 && m.scaleS > 0 && m.scaleT > 0 && m.scaleS <= 0.0625f && m.scaleT <= 0.0625f && m.biasS + m.scaleS <= 1 && m.biasT + m.scaleT <= 1)) {
            std::fprintf(stderr, "%s: odd place\n", name.c_str());
            continue;
        }
        const auto last = [&](float bias, float scale) { return uint32_t(std::max(0.0, std::ceil((double(bias) + double(scale)) * texels - 0.5) - 1) / kVtPagePayload); };
        for (uint32_t y = uint32_t(double(m.biasT) * texels / kVtPagePayload); y <= last(m.biasT, m.scaleT); ++y)
            for (uint32_t x = uint32_t(double(m.biasS) * texels / kVtPagePayload); x <= last(m.biasS, m.scaleS); ++x) wanted.insert({x, y});
        ++taken;
    }
    if (!extractVtPages(from, argv[2], {wanted.begin(), wanted.end()}, &error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    std::error_code ec;
    std::printf("%d pictures, %zu pages, %llu bytes\n", taken, wanted.size(), (unsigned long long)std::filesystem::file_size(argv[2], ec));
    return 0;
}
