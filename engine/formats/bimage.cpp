#include "engine/formats/bimage.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include "engine/core/bc_decode.h"

namespace rage {
namespace {

constexpr size_t kHeaderSize = 42;
constexpr size_t kLevelHeaderSize = 20;
constexpr uint32_t kMaxDimension = 16384;

uint32_t be32(const uint8_t* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

bool fail(std::string* error, const char* why) {
    if (error) *error = std::string("bimage: ") + why;
    return false;
}

bool knownFormat(uint32_t f) { return f == 3 || f == 5 || f == 8 || f == 10 || f == 11; }

uint8_t clampByte(float v) { return uint8_t(std::min(255.0f, std::max(0.0f, v)) + 0.5f); }

}  // namespace

uint32_t BImage::bytesPerBlock() const {
    switch (format) {
        case BImageFormat::RGBA8: return 4;
        case BImageFormat::A8:
        case BImageFormat::L8: return 1;
        case BImageFormat::BC1: return 8;
        case BImageFormat::BC3: return 16;
    }
    return 0;
}

uint32_t BImage::bytesPerRow(uint32_t w) const {
    return (blockCompressed() ? (w + 3) / 4 : w) * bytesPerBlock();
}

BImageEncoding BImage::encoding() const {
    // Inferred: BC3 images made with filter 0 are all sky domes (repeat) or flash atlases (clamp),
    // and the shaders that draw those two convert from YCoCg.
    if (type == BImageType::Texture2D && format == BImageFormat::BC3 && filter == 0) {
        if (repeat == 0) return BImageEncoding::ScaledYCoCg;
        if (repeat == 1) return BImageEncoding::CoACgY;
    }
    return BImageEncoding::Color;
}

const BImageLevel* BImage::find(uint32_t level, uint32_t face) const {
    for (const BImageLevel& l : levels)
        if (l.level == level && l.face == face) return &l;
    return nullptr;
}

bool parseBImage(std::vector<uint8_t> file, BImage& out, std::string* error) {
    out = BImage();
    if (file.size() < kHeaderSize) return fail(error, "truncated header");
    const uint8_t* p = file.data();
    if (std::memcmp(p + 4, "\x07MIB", 4) != 0) return fail(error, "bad magic");
    uint32_t type = be32(p + 8), format = be32(p + 29);
    if (type != 0 && type != 2) return fail(error, "unknown texture type");
    if (!knownFormat(format)) return fail(error, "unknown pixel format");
    BImage img;
    img.timeStamp = be32(p);
    img.type = BImageType(type);
    img.format = BImageFormat(format);
    img.width = be32(p + 12);
    img.height = be32(p + 16);
    img.levelCount = be32(p + 24);
    img.flag = p[28];
    img.filter = be32(p + 33);
    img.repeat = be32(p + 37);
    if (!img.width || !img.height || img.width > kMaxDimension || img.height > kMaxDimension)
        return fail(error, "bad dimensions");
    if (!img.levelCount || img.levelCount > 15) return fail(error, "bad level count");

    size_t pos = kHeaderSize;
    for (uint32_t n = 0; n < img.levelCount * img.faceCount(); ++n) {
        if (file.size() - pos < kLevelHeaderSize) return fail(error, "truncated level header");
        BImageLevel l;
        l.level = be32(p + pos);
        l.face = be32(p + pos + 4);
        l.width = be32(p + pos + 8);
        l.height = be32(p + pos + 12);
        l.size = be32(p + pos + 16);
        pos += kLevelHeaderSize;
        l.offset = pos;
        if (l.level != n / img.faceCount() || l.face != n % img.faceCount())
            return fail(error, "levels out of order");
        if (l.width != std::max(img.width >> l.level, 1u) || l.height != std::max(img.height >> l.level, 1u))
            return fail(error, "bad level dimensions");
        size_t rows = img.blockCompressed() ? (l.height + 3) / 4 : l.height;
        if (l.size != rows * img.bytesPerRow(l.width)) return fail(error, "bad level size");
        if (l.size > file.size() - pos) return fail(error, "truncated level data");
        pos += l.size;
        img.levels.push_back(l);
    }
    img.data = std::move(file);
    out = std::move(img);
    return true;
}

bool canDecodeBImage(const BImage& img, const BImageLevel& l) {
    const size_t rows = img.blockCompressed() ? (size_t(l.height) + 3) / 4 : l.height;
    return l.width && l.height && l.width <= kMaxDimension && l.height <= kMaxDimension && l.offset <= img.data.size() &&
           l.size <= img.data.size() - l.offset && l.size >= rows * img.bytesPerRow(l.width);
}

bool decodeBImage(const BImage& img, const BImageLevel& l, std::vector<uint8_t>& rgba) {
    if (!canDecodeBImage(img, l)) return false;
    const uint8_t* src = img.pixels(l);
    size_t count = size_t(l.width) * l.height;
    rgba.assign(count * 4, 255);
    switch (img.format) {
        case BImageFormat::RGBA8: std::memcpy(rgba.data(), src, count * 4); break;
        case BImageFormat::A8:
            for (size_t i = 0; i < count; ++i) rgba[i * 4 + 3] = src[i];
            break;
        case BImageFormat::L8:
            for (size_t i = 0; i < count; ++i) rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = src[i];
            break;
        case BImageFormat::BC1:
        case BImageFormat::BC3: {
            uint8_t block[64];
            for (uint32_t by = 0; by < l.height; by += 4)
                for (uint32_t bx = 0; bx < l.width; bx += 4, src += img.bytesPerBlock()) {
                    if (img.format == BImageFormat::BC1) decodeBC1(src, block);
                    else decodeBC3(src, block);
                    uint32_t w = std::min(4u, l.width - bx), h = std::min(4u, l.height - by);
                    for (uint32_t y = 0; y < h; ++y)
                        std::memcpy(&rgba[((size_t(by) + y) * l.width + bx) * 4], block + y * 16, w * 4);
                }
            break;
        }
    }
    if (img.encoding() == BImageEncoding::ScaledYCoCg) scaledYCoCgToRGB(rgba.data(), count);
    if (img.encoding() == BImageEncoding::CoACgY) coACgYToRGBA(rgba.data(), count);
    return true;
}

void scaledYCoCgToRGB(uint8_t* p, size_t n) {
    for (; n; --n, p += 4) {
        float scale = 1.0f / (p[2] / 8.0f + 1.0f);
        float co = (p[0] - 128.0f) * scale, cg = (p[1] - 128.0f) * scale, y = p[3];
        p[0] = clampByte(y + co - cg);
        p[1] = clampByte(y + cg);
        p[2] = clampByte(y - co - cg);
        p[3] = 255;
    }
}

void coACgYToRGBA(uint8_t* p, size_t n) {
    for (; n; --n, p += 4) {
        // Zero chroma is 16 of 31 in the 565 end points, which expands to 132.
        float co = p[0] - 132.0f, cg = p[2] - 132.0f, y = p[3];
        uint8_t alpha = p[1];
        p[0] = clampByte(y + co - cg);
        p[1] = clampByte(y + cg);
        p[2] = clampByte(y - co - cg);
        p[3] = alpha;
    }
}

std::string normalizeImageName(const std::string& name) {
    std::string out;
    for (char c : name) {
        if (c == '"') continue;
        if (c == '\\') c = '/';
        if (c == '\t' || c == '\r' || c == '\n') c = ' ';
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
        if (c == ' ' && (out.empty() || out.back() == ' ')) continue;
        out += c;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

std::string bimagePath(const std::string& name) {
    std::string n = normalizeImageName(name);
    // A few entries are already named by their path.
    if (n.compare(0, 10, "generated/") == 0 && n.size() > 7 && n.compare(n.size() - 7, 7, ".bimage") == 0) return n;
    const std::string border = "manualborder ";
    if (n.compare(0, border.size(), border) == 0) n.erase(0, border.size());
    if (n.size() > 4 && n.compare(n.size() - 4, 4, ".tga") == 0) n.resize(n.size() - 4);
    // Runs of punctuation become one underscore, and a path part longer than 30 characters is
    // broken up with slashes.
    std::string out = "generated/textures/";
    size_t part = 0;
    bool gap = false;
    for (char c : n) {
        bool plain = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '/';
        if (!plain) {
            if (gap) continue;
            c = '_';
        }
        gap = !plain;
        if (c == '/') {
            part = 0;
        } else if (part == 30) {
            out += '/';
            part = 0;
        }
        out += c;
        if (c != '/') ++part;
    }
    return out + ".bimage";
}

}  // namespace rage
