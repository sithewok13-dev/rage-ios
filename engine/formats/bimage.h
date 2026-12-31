// Reader for id Tech 5 .bimage files: ordinary (not virtual) textures.
//
// Layout, all big-endian:
//   0  u32 source time stamp      4  "\x07MIB"
//   8  u32 type (0 = 2D, 2 = cube)
//  12  u32 width, height, depth (0), level count
//  28  u8  flag (seen on most cube maps, meaning unknown)
//  29  u32 format, filter, repeat
//  41  u8  0
//  42  level count * face count records: u32 level, face, width, height, size, then the pixels.
// Block-compressed data is stored exactly as D3D/GL/Metal expect it.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace rage {

enum class BImageFormat : uint32_t {
    RGBA8 = 3,
    A8 = 5,    // fonts
    L8 = 8,    // glows
    BC1 = 10,  // DXT1
    BC3 = 11,  // DXT5
};

enum class BImageType : uint32_t { Texture2D = 0, Cube = 2 };

// What the pixel channels mean. The file has no explicit field for this; see BImage::encoding().
enum class BImageEncoding {
    Color,       // plain RGBA
    ScaledYCoCg, // r Co, g Cg, b scale, a Y: sky domes, same layout as virtual texture diffuse pages
    CoACgY,      // r Co, g alpha, b Cg, a Y: flash GUI atlases
};

struct BImageLevel {
    uint32_t level = 0;
    uint32_t face = 0;  // 0..5 = +x -x +y -y +z -z
    uint32_t width = 0;
    uint32_t height = 0;
    size_t offset = 0;  // into BImage::data
    size_t size = 0;
};

struct BImage {
    uint32_t timeStamp = 0;
    BImageType type = BImageType::Texture2D;
    BImageFormat format = BImageFormat::RGBA8;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t levelCount = 0;
    uint32_t filter = 0;  // 0 linear without mips, 1 nearest, 5 default
    uint32_t repeat = 0;  // 0 repeat, 1 clamp, 4 and 5 clamp to a border
    uint8_t flag = 0;
    std::vector<BImageLevel> levels;  // level by level, faces 0..5 inside each level
    std::vector<uint8_t> data;        // the whole file; upload levels straight from here

    uint32_t faceCount() const { return type == BImageType::Cube ? 6 : 1; }
    bool blockCompressed() const { return format == BImageFormat::BC1 || format == BImageFormat::BC3; }
    uint32_t bytesPerBlock() const;  // per 4x4 block, or per pixel when not compressed
    uint32_t bytesPerRow(uint32_t levelWidth) const;
    BImageEncoding encoding() const;
    const BImageLevel* find(uint32_t level, uint32_t face = 0) const;
    const uint8_t* pixels(const BImageLevel& l) const { return data.data() + l.offset; }
};

// Takes the uncompressed contents of a .bimage. On failure returns false and explains in *error.
bool parseBImage(std::vector<uint8_t> file, BImage& out, std::string* error = nullptr);

// Decodes one level to width * height * 4 bytes of RGBA, converting to plain colour.
// A8 becomes white with alpha; L8 becomes grey with alpha 255.
bool canDecodeBImage(const BImage& image, const BImageLevel& level);  // whether the next one will
bool decodeBImage(const BImage& image, const BImageLevel& level, std::vector<uint8_t>& rgba);

// Colour conversions on RGBA pixels, in place. The first also suits diffuse virtual texture pages.
void scaledYCoCgToRGB(uint8_t* rgba, size_t pixelCount);
void coACgYToRGBA(uint8_t* rgba, size_t pixelCount);

// An image name as materials spell it, in the form the archive index uses: lower case, forward
// slashes, single spaces, no quotes. Look names up in the archive this way first.
std::string normalizeImageName(const std::string& name);
// The archive path the game derives from a name, for example
// "textures/sfx/glow.tga" -> "generated/textures/textures/sfx/glow.bimage".
std::string bimagePath(const std::string& name);

}  // namespace rage
