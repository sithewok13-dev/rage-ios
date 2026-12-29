// Pages of the game's virtual textures in the form that a renderer's page pool takes, and some helpers for
// making textures and cutting triangles.
#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "engine/scene/scene.h"

namespace rage {

class VtFile;

// Calls fn(i, worker) for every i below n on a few threads. Rethrows the first exception.
// Stops early and returns false once fn returns false.
bool parallelFor(size_t n, const std::function<bool(size_t, unsigned)>& fn);
constexpr unsigned kMaxWorkers = 4;

// An RGBA8 texture's levels compressed for the GPU: as BC1 or ETC2, with alpha as BC3 or ETC2A.
Texture compressTexture(const Texture& rgba, bool alpha, BlockFormats formats = BlockFormats::BC);
// Leaves a texture that the GPU can sample alone; otherwise converts it to what it can.
Texture convertTexture(Texture t, BlockFormats formats);

struct PagePolygon {
    uint32_t x = 0, y = 0;  // cell
    int count = 0;          // corners; a convex polygon with the triangle's winding
    Vertex corners[8];      // uv is 0..1 across the cell, a little outside at the edges
    int source[8];          // 0..2 when the corner is that corner of the triangle, otherwise -1
};
// Cuts a triangle along the edges of a grid of cellsWide x cellsWide over texture coordinates 0..1. Triangles
// that reach less than `slack` (of a cell) into the next one are left whole. Returns false, having called
// nothing, if it would touch more than 256 cells or has bad coordinates.
constexpr float kPageSlack = 1.5f / 120;
bool cutToPages(const Vertex triangle[3], uint32_t cellsWide, const std::function<void(const PagePolygon&)>& emit,
                float slack = kPageSlack);

// The diffuse pages of one .pages file, compressed on the fly.
class PageFileSource : public VirtualTextureSource {
public:
    struct Options {
        bool masked = false;    // keep the coverage mask as alpha
        bool doubled = false;   // baked surfaces: the game's shaders double the stored colour
        BlockFormats formats = BlockFormats::BC;
    };
    PageFileSource(std::string path, Options options);
    ~PageFileSource() override;
    bool usable() const { return levels_ != 0; }
    VirtualTextureInfo info() const override;
    bool readPage(uint32_t level, uint32_t x, uint32_t y, Texture& out) override { return read(level, x, y, out, nullptr); }
    bool readPage(uint32_t level, uint32_t x, uint32_t y, Texture& out, Texture& shine) override { return read(level, x, y, out, &shine); }
    // Some surface reflects: the pages come with what is needed for that. Before anything asks for info().
    void setShines() { shines_ = true; }

private:
    bool read(uint32_t level, uint32_t x, uint32_t y, Texture& out, Texture* shine);
    struct Handle {
        std::unique_ptr<VtFile> file;
        size_t uses = 0;
    };
    std::string path_;
    Options options_;
    uint32_t levels_ = 0;
    bool shines_ = false;
    std::mutex mutex_;
    std::vector<Handle> idle_;  // open files; each is used by one thread at a time
};

}  // namespace rage
