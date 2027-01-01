#include "engine/game/town/icons.h"

#include <algorithm>
#include <cmath>

#include "engine/formats/material.h"
#include "engine/formats/vt.h"
#include "engine/game/world/decl_library.h"

namespace rage::game {

namespace {
constexpr int kLargest = 512;  // texels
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
    const VirtualMapping& m = decl.mapping;
    Icon icon;
    if (!readVtPicture(files_->pages, {m.scaleS, m.scaleT, m.biasS, m.biasT}, kLargest, icon.width, icon.height, icon.rgba, &error)) return error = name + ": " + error, false;
    out = std::move(icon);
    return true;
}

}  // namespace rage::game
