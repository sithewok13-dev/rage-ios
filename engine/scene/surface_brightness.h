// How bright a mesh is by itself, whatever light falls on it.
#pragma once
#include <cstdint>
#include <map>
#include <tuple>
#include <vector>

namespace rage {

struct Mesh;
struct Scene;

// Reads each page only once, for all the meshes that it is asked about. Not for two threads at the same time.
class SurfaceBrightness {
public:
    explicit SurfaceBrightness(const Scene& scene) : scene_(scene) {}
    // The mean over its area, 0 to 1, as it is stored (screen-encoded). Below 0: nothing is known of it.
    float of(const Mesh& mesh);

private:
    struct Page {
        uint32_t side = 0;          // 0: there is none
        std::vector<uint8_t> rgba;
    };
    const Page& page(uint32_t texture, uint32_t level, uint32_t x, uint32_t y);
    const Scene& scene_;
    std::map<std::tuple<uint32_t, uint32_t, uint32_t, uint32_t>, Page> pages_;
};

}  // namespace rage
