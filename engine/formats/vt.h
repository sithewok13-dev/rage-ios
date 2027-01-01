// RAGE virtual textures (virtualtextures/*.pages): container, quadtree index and page decoding.
//
// A .pages file is a quadtree of 128x128 texel pages. The inner 120x120 texels are payload, the
// outer 4 texels on each side repeat the neighbours so that filtering works across page edges.
// Level 0 is the finest mip and is VtFile::pagesWide() pages across; the root is one page.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace rage {

constexpr int kVtPageSize = 128;
constexpr int kVtPageBorder = 4;
constexpr int kVtPagePayload = kVtPageSize - 2 * kVtPageBorder;
constexpr size_t kVtPagePixels = size_t(kVtPageSize) * kVtPageSize;
constexpr int kVtGlossSize = 32;

// The image streams of one page, in file order.
enum VtStream { kVtDiffuse = 0, kVtNormal = 1, kVtSpecular = 2, kVtGloss = 3, kVtMask = 4, kVtStreamCount = 5 };

struct VtPageRef {
    uint64_t offset = 0;  // bytes; 0 means "no page"
    uint32_t size = 0;    // bytes
    explicit operator bool() const { return size != 0; }
};

struct VtPage {
    uint32_t codec = 0;  // 5: JPEG XR streams, 4: baseline DCT streams (_vmtr.pages)
    uint32_t x = 0, y = 0, level = 0;
    VtPageRef children[4];       // (2x,2y) (2x+1,2y) (2x,2y+1) (2x+1,2y+1), one level finer
    uint8_t quality[6] = {};
    bool specularMono = false;   // grey specular colour
    bool masked = false;         // the mask stream is meaningful
    std::vector<uint8_t> bytes;  // the whole record
    size_t streamOffset[kVtStreamCount] = {}, streamSize[kVtStreamCount] = {};

    const uint8_t* stream(int i) const { return bytes.data() + streamOffset[i]; }
};

// Parses one page record (as found at a VtPageRef). Returns false on malformed data.
bool parseVtPage(std::vector<uint8_t> record, VtPage& out);

// Decoders write 128x128 pixels, row by row (gloss: 32x32 over the same area). They return false on
// malformed or truncated data. The caller provides the whole output buffer.
bool decodeVtDiffuse(const VtPage& page, uint8_t* rgba);   // alpha is the coverage mask, 0 or 255
bool decodeVtNormal(const VtPage& page, uint8_t* xy);      // tangent space x, y; 128 = zero
bool decodeVtSpecular(const VtPage& page, uint8_t* rgba);  // specular colour, alpha 255
bool decodeVtGloss(const VtPage& page, uint8_t* value);    // kVtGlossSize squared bytes
// How the surface reflects, in a small picture for less than half the time: slope x and y (128 = zero), gloss, and in
// alpha the brightness of the specular colour. kVtShineSize squared pixels; where there is an error, some that do not reflect.
constexpr int kVtShineSize = 32;
bool decodeVtShine(const VtPage& page, uint8_t* rgba);

class VtFile {
public:
    VtFile() = default;
    ~VtFile() { close(); }
    VtFile(const VtFile&) = delete;
    VtFile& operator=(const VtFile&) = delete;

    bool open(const std::string& path, std::string* error = nullptr);
    void close();

    uint32_t pagesWide() const { return pagesWide_; }  // at level 0
    uint32_t levels() const { return levels_; }        // the root is level levels()-1
    VtPageRef root() const { return root_; }
    bool empty() const { return !root_; }

    // Reads and parses a record.
    bool read(VtPageRef ref, VtPage& out);
    // Finds a page by walking down from the root; child links seen on the way are remembered, so
    // only the first visit to an area costs extra reads. False if the page does not exist.
    bool find(uint32_t level, uint32_t x, uint32_t y, VtPageRef& out);

private:
    std::FILE* file_ = nullptr;
    uint64_t fileSize_ = 0;
    uint32_t pagesWide_ = 0, levels_ = 0;
    VtPageRef root_;
    std::unordered_map<uint64_t, VtPageRef> known_;
    static uint64_t key(uint32_t level, uint32_t x, uint32_t y) { return uint64_t(level) << 48 | uint64_t(y) << 24 | x; }
};

// A picture of menus as RGBA, from its pages: those keep how solid they are where others have their second slope. `mapping`:
// the material's virtualMapping, how large and where. False if a page is missing, or if a side is longer than `largest`.
bool readVtPicture(VtFile& pages, const std::array<float, 4>& mapping, int largest, int& width, int& height, std::vector<uint8_t>& rgba, std::string* error = nullptr);

// A part of a page file as a page file of its own: the wanted pages of level 0 with all that are above them, everything
// else left out as if it did not exist. For devices that have no room for the whole; readers need not know.
bool extractVtPages(const std::string& from, const std::string& to, const std::vector<std::pair<uint32_t, uint32_t>>& pages, std::string* error = nullptr);

// Decodes a headerless JPEG XR plane (spatial mode, one tile, scaled arithmetic, no flexbits, 8 bit).
// Writes `channels` planes of width*height samples centred on zero in 1/8 units. Pages use overlap 1; the
// filter then amplifies by 1.207 per direction, which the decodeVt functions undo. Exposed for tests.
struct JxrPlane {
    int channels = 0;
    bool yuv444 = false;
    std::vector<int32_t> samples;  // channels * width * height
};
bool decodeJxrPlane(const uint8_t* data, size_t size, int width, int height, int overlap, JxrPlane& out, bool small = false);

}  // namespace rage
