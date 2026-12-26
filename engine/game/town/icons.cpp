#include "engine/game/town/icons.h"

#include <algorithm>
#include <cmath>

#include "engine/formats/material.h"
#include "engine/formats/vt.h"
#include "engine/game/world/decl_library.h"

namespace rage::game {

namespace {
constexpr long kLargest = 512;  // texels
}  // namespace

struct IconReader::Files {
    GameData game;
    VtFile pages;
};

IconReader::IconReader() = default;
IconReader::~IconReader() = default;

bool IconReader::open(const std::string& folder, std::string& error) {
    auto f = std::make_unique<Files>();
    if (!f->game.open(folder, GameData::Mode::SinglePlayer, error) || !f->pages.open(f->game.virtualTexturePath("_vmtr", ".pages"), &error)) return false;
    files_ = std::move(f);
    return true;
}

bool IconReader::read(const std::string& material, Icon& out, std::string& error) {
    out = Icon();
    if (!files_) return error = "not open", false;
    std::vector<uint8_t> text;
    MaterialDecl decl;
    const std::string name = lowerName(material);
    if (!files_->game.readFile("generated/decls/material/" + name + ".decl", text, error) || !parseMaterial(name, std::string(text.begin(), text.end()), decl, &error)) return false;
    if (!decl.hasVirtualMapping) return error = name + " is not in the page file", false;
    const float texels = float(files_->pages.pagesWide()) * kVtPagePayload;
    const VirtualMapping& m = decl.mapping;
    const auto inside = [](float v) { return v >= 0 && v <= 1; };
    if (!inside(m.biasS) || !inside(m.biasT) || !inside(m.scaleS) || !inside(m.scaleT)) return error = name + ": odd place", false;
    const long x = std::lround(m.biasS * texels), y = std::lround(m.biasT * texels), w = std::lround(m.scaleS * texels), h = std::lround(m.scaleT * texels);
    if (w < 1 || h < 1 || w > kLargest || h > kLargest) return error = name + ": odd size", false;
    Icon icon;
    icon.width = int(w), icon.height = int(h);
    icon.rgba.assign(size_t(w) * size_t(h) * 4, 0);
    std::vector<uint8_t> colour(kVtPagePixels * 4), rest(kVtPagePixels * 2);
    for (long py = y / kVtPagePayload; py * kVtPagePayload < y + h; ++py)
        for (long px = x / kVtPagePayload; px * kVtPagePayload < x + w; ++px) {
            VtPageRef ref;
            VtPage page;
            if (!files_->pages.find(0, uint32_t(px), uint32_t(py), ref) || !files_->pages.read(ref, page) || !decodeVtDiffuse(page, colour.data()) || !decodeVtNormal(page, rest.data()))
                return error = name + ": a page cannot be read", false;
            for (long row = std::max(y, py * kVtPagePayload); row < std::min(y + h, (py + 1) * kVtPagePayload); ++row)
                for (long at = std::max(x, px * kVtPagePayload); at < std::min(x + w, (px + 1) * kVtPagePayload); ++at) {
                    const size_t from = size_t((row - py * kVtPagePayload + kVtPageBorder) * kVtPageSize + at - px * kVtPagePayload + kVtPageBorder);
                    uint8_t* to = &icon.rgba[size_t((row - y) * w + at - x) * 4];
                    for (int k = 0; k < 3; ++k) to[k] = colour[from * 4 + size_t(k)];
                    // Pictures of menus keep how solid they are where others have their second slope.
                    to[3] = rest[from * 2 + 1];
                }
        }
    out = std::move(icon);
    return true;
}

}  // namespace rage::game
