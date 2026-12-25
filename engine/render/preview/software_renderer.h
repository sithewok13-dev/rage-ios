// CPU renderer for checking scenes without a GPU. Follows the same shading rules as the app:
// linear-light, reversed depth, back-face culling, trilinear repeat sampling, sRGB output.
#pragma once
#include <vector>

#include "engine/render/draw_list.h"

namespace rage {

struct Image {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> rgba;  // sRGB, rows top to bottom
    const uint8_t* pixel(uint32_t x, uint32_t y) const { return &rgba[(size_t(y) * width + x) * 4]; }
};

enum class ViewMode { Shaded, Albedo, Normals, Uv, Triangles };

struct RenderParams {
    uint32_t width = 1280, height = 720;
    uint32_t supersample = 1;  // N x N samples per pixel
    Mat4 view;
    Vec3 eye;
    float fovY = radians(65);
    float nearPlane = 0.05f;
    ViewMode mode = ViewMode::Shaded;
    bool cullBackFaces = true;
    unsigned threads = 0;  // 0: one per core
};

struct RenderStats {
    size_t drawsVisible = 0, drawsTotal = 0, trianglesDrawn = 0;
};

// The scene must validate().
Image renderSoftware(const Scene& scene, const RenderParams& params, RenderStats* stats = nullptr);
bool writePng(const std::string& path, const Image& image);

}  // namespace rage
