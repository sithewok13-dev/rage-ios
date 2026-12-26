#include "engine/formats/plain_image.h"

#include <algorithm>
#include <cstring>

#include "engine/formats/bimage.h"

namespace rage {

bool loadPlainImage(const GameData& game, const std::string& name, Texture& out) {
    const std::string wanted = normalizeImageName(name);
    GameData::Hit hit = game.find("image", wanted);
    if (!hit) hit = game.findFile(bimagePath(wanted));
    std::vector<uint8_t> bytes;
    std::string error;
    BImage image;
    if (!hit || !game.read(hit, bytes, error) || !parseBImage(std::move(bytes), image)) return false;
    if (image.type != BImageType::Texture2D || !image.width || !image.height || image.width > 4096 || image.height > 4096) return false;
    const bool blocks = image.format == BImageFormat::BC1 || image.format == BImageFormat::BC3;
    if ((!blocks && image.format != BImageFormat::RGBA8) || (blocks && (image.width % 4 || image.height % 4))) return false;
    Texture t;
    t.name = wanted, t.srgb = false, t.width = image.width, t.height = image.height;
    t.format = image.format == BImageFormat::BC1 ? TextureFormat::BC1 : blocks ? TextureFormat::BC3 : TextureFormat::RGBA8;
    t.data.resize(layoutMips(t, std::min(std::max(1u, image.levelCount), fullMipCount(t.width, t.height))));
    for (uint32_t l = 0; l < t.mips.size(); ++l) {
        const BImageLevel* from = image.find(l);
        if (!from || from->size != t.mips[l].size) return false;
        std::memcpy(t.data.data() + t.mips[l].offset, image.pixels(*from), from->size);
    }
    out = std::move(t);
    return true;
}

void PlainImages::add(const GameData& game, const std::string& name) {
    for (const auto& w : waiting_)
        if (w.first == name) return;
    Texture t;
    if (loadPlainImage(game, name, t)) add(name, std::move(t));
}

void PlainImages::bind(Scene& scene) {
    for (auto& [name, texture] : waiting_) {
        bound_[name] = uint32_t(scene.textures.size());
        scene.textures.push_back(std::move(texture));
    }
    waiting_.clear();
}

uint32_t PlainImages::find(const std::string& name) const {
    const auto it = bound_.find(name);
    return it == bound_.end() ? kNone : it->second;
}

}  // namespace rage
