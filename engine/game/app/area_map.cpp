#include "engine/game/app/area_map.h"

#include <cmath>
#include <cstring>

#include "engine/formats/material.h"
#include "engine/formats/resources.h"
#include "engine/formats/vt.h"

namespace rage::app {
namespace {

struct Area {
    const char* map;
    const char* tiles;
    int rows, columns;
    // How the picture lies in the level. Found by laying the 603 points of the level's roads over the picture: with this
    // they run along the middle of the ways in it; see notes/stage5-app.md.
    float unitsPerPixel;
    Vec2 middle;
};
const Area kAreas[] = {{"game/wasteland1/wasteland1", "wl1", 6, 6, 71.0f, {600, 601}}};
constexpr int kTile = 200;

const Area* areaOf(const std::string& map) {
    for (const Area& a : kAreas)
        if (map == a.map) return &a;
    return nullptr;
}

// Copies the tile whose top left texel is at x, y of the finest level.
bool copyTile(VtFile& pages, long x, long y, uint8_t* out, size_t stride) {
    if (x < 0 || y < 0) return false;
    bool any = false;
    std::vector<uint8_t> pixels(kVtPagePixels * 4);
    for (long py = y / kVtPagePayload; py * kVtPagePayload < y + kTile; ++py)
        for (long px = x / kVtPagePayload; px * kVtPagePayload < x + kTile; ++px) {
            VtPageRef ref;
            VtPage page;
            if (!pages.find(0, uint32_t(px), uint32_t(py), ref) || !pages.read(ref, page) || !decodeVtDiffuse(page, pixels.data())) continue;
            any = true;
            const long x0 = std::max(x, px * kVtPagePayload), x1 = std::min(x + kTile, (px + 1) * kVtPagePayload);
            const long y0 = std::max(y, py * kVtPagePayload), y1 = std::min(y + kTile, (py + 1) * kVtPagePayload);
            for (long row = y0; row < y1; ++row)
                std::memcpy(out + size_t(row - y) * stride + size_t(x0 - x) * 4,
                            &pixels[size_t((row - py * kVtPagePayload + kVtPageBorder) * kVtPageSize + (x0 - px * kVtPagePayload + kVtPageBorder)) * 4], size_t(x1 - x0) * 4);
        }
    return any;
}

}  // namespace

bool hasAreaMap(const std::string& map) { return areaOf(map) != nullptr; }

bool loadAreaMap(const GameData& game, const std::string& map, AreaMap& out, std::string& error) {
    out = AreaMap();
    const Area* area = areaOf(map);
    if (!area) return error = "There is no map of this place.", false;
    VtFile pages;
    if (!pages.open(game.virtualTexturePath("_vmtr", ".pages"), &error)) return false;
    AreaMap m;
    m.width = area->columns * kTile, m.height = area->rows * kTile;
    m.unitsPerPixel = area->unitsPerPixel, m.middle = area->middle;
    m.rgba.assign(size_t(m.width) * size_t(m.height) * 4, 24);
    bool any = false;
    for (int row = 0; row < area->rows; ++row)
        for (int column = 0; column < area->columns; ++column) {
            const std::string name = "textures/guis/minimap/" + std::string(area->tiles) + "_" + std::to_string(row) + "_" + std::to_string(column) + ".tga";
            std::vector<uint8_t> text;
            MaterialDecl decl;
            std::string why;
            if (!game.readFile("generated/decls/material/" + name + ".decl", text, why) || !parseMaterial(name, std::string(text.begin(), text.end()), decl, &why) || !decl.hasVirtualMapping) {
                error = why;
                continue;
            }
            const float texels = float(pages.pagesWide()) * kVtPagePayload;
            const float x = decl.mapping.biasS * texels, y = decl.mapping.biasT * texels;
            if (!(x >= 0 && y >= 0 && x < texels && y < texels)) continue;
            any |= copyTile(pages, std::lround(x), std::lround(y), &m.rgba[(size_t(row) * size_t(m.width) + size_t(column)) * kTile * 4], size_t(m.width) * 4);
        }
    if (!any) {
        if (error.empty()) error = "The map cannot be read.";
        return false;
    }
    for (size_t i = 3; i < m.rgba.size(); i += 4) m.rgba[i] = 255;
    out = std::move(m);
    return true;
}

}  // namespace rage::app
