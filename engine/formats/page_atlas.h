// Copies the parts of the virtual textures that a level uses into ordinary textures.
//
// Until a renderer streams pages itself, each triangle is given one page: triangles that cross page
// edges are cut there, and texture coordinates are rewritten to address the page's copy in an atlas.
// A page keeps its 4 texel border, which is enough for bilinear filtering and three mip levels.
#pragma once
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "engine/scene/scene.h"

namespace rage {

// Calls fn(i, worker) for every i below n on a few threads. Rethrows the first exception.
// Stops early and returns false once fn returns false.
bool parallelFor(size_t n, const std::function<bool(size_t, unsigned)>& fn);
constexpr unsigned kMaxWorkers = 4;

// An RGBA8 texture's levels as BC1, or as BC3 when alpha is wanted. The base must be a multiple of 4.
Texture compressTexture(const Texture& rgba, bool alpha);

struct PagePolygon {
    uint32_t x = 0, y = 0;  // page
    int count = 0;          // corners; a convex polygon with the triangle's winding
    Vertex corners[8];      // uv is 0..1 across the page's payload, a little outside at the edges
    int source[8];          // 0..2 when the corner is that corner of the triangle, otherwise -1
};
// Cuts a triangle along the edges of a grid of `pagesWide` pages over texture coordinates 0..1. Triangles
// that are within a texel or so of fitting one page are left whole. Returns false, having called
// nothing, if it would touch more than 256 pages or has bad coordinates: use a coarser level.
bool cutToPages(const Vertex triangle[3], uint32_t pagesWide, const std::function<void(const PagePolygon&)>& emit);

class PageAtlas {
public:
    static constexpr uint32_t kPagesPerSide = 16, kPagesPerTexture = kPagesPerSide * kPagesPerSide;
    static constexpr uint32_t kTextureSize = kPagesPerSide * 128;
    static constexpr uint32_t kMips = 3;

    // One page file. Reading starts at once; an unusable file has levels() == 0.
    int addFile(const std::string& path);
    uint32_t levels(int file) const { return files_[size_t(file)].levels; }

    // Places a page, once. `masked` pages keep their coverage as alpha and are kept apart.
    struct Tile {
        uint32_t texture = 0;  // counts from 0 among the textures with the same `masked`
        uint32_t x = 0, y = 0; // position in that texture, in pages
    };
    Tile place(int file, uint32_t level, uint32_t x, uint32_t y, bool masked);
    static Vec2 atlasUv(const Tile& t, Vec2 pageUv);

    size_t pageCount() const { return pages_[0].size() + pages_[1].size(); }
    size_t pageCount(uint32_t level) const;
    uint32_t textureCount(bool masked) const {
        return uint32_t((pages_[masked].size() + kPagesPerTexture - 1) / kPagesPerTexture);
    }
    // Decodes and compresses every page placed. Pages that are missing use the nearest coarser one.
    // Appends the opaque textures, then the masked ones. False when cancelled by `progress`.
    bool build(std::vector<Texture>& out, const std::function<bool(float)>& progress = {});
    size_t failedPages() const { return failed_; }

private:
    struct File {
        std::string path;
        uint32_t levels = 0;
    };
    struct Page {
        int file;
        uint32_t level, x, y;
    };
    std::vector<File> files_;
    std::vector<Page> pages_[2];
    std::unordered_map<uint64_t, uint32_t> index_[2];
    size_t failed_ = 0;
};

// Reads the rectangle at `bias`, `scale` of a page file (fractions of the whole) as an RGBA8 image, no
// side longer than maxSize, sized in multiples of 4.
bool readVirtualRect(const std::string& path, Vec2 scale, Vec2 bias, uint32_t maxSize, Texture& out);
// The size that readVirtualRect would give for a page file `pagesWide` pages wide.
void virtualRectSize(Vec2 scale, uint32_t pagesWide, uint32_t maxSize, uint32_t& level, uint32_t& w, uint32_t& h);

}  // namespace rage
