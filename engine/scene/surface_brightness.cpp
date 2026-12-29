#include "engine/scene/surface_brightness.h"

#include <algorithm>
#include <cmath>
#include <exception>

#include "engine/scene/scene.h"

namespace rage {
namespace {

constexpr uint32_t kMostSamples = 400;  // of each submesh
float gray(const uint8_t* p) { return (float(p[0]) * 0.3f + float(p[1]) * 0.59f + float(p[2]) * 0.11f) / 255; }

}  // namespace

const SurfaceBrightness::Page& SurfaceBrightness::page(uint32_t texture, uint32_t level, uint32_t x, uint32_t y) {
    const auto [it, fresh] = pages_.try_emplace({texture, level, x, y});
    if (!fresh) return it->second;
    Texture t;
    try {
        if (!scene_.virtualTextures[texture]->readPage(level, x, y, t) || t.mips.empty()) return it->second;
        const MipLevel& m = t.mips.back();  // the smallest one
        if (!m.width || m.width != m.height || m.offset > t.data.size() || m.size > t.data.size() - m.offset) return it->second;
        it->second.rgba = decodeMip(t, t.mips.size() - 1), it->second.side = m.width;
    } catch (const std::exception&) {}  // a damaged page is a missing one
    return it->second;
}

float SurfaceBrightness::of(const Mesh& mesh) {
    double sum = 0, area = 0;
    for (const Submesh& u : mesh.submeshes) {
        if (u.material >= scene_.materials.size() || size_t(u.firstIndex) + u.indexCount > mesh.indices.size() || u.indexCount < 3) continue;
        const Material& m = scene_.materials[u.material];
        if (m.alphaMode == AlphaMode::Blend || m.virtualTexture >= scene_.virtualTextures.size() || !scene_.virtualTextures[m.virtualTexture]) continue;
        const VirtualTextureInfo info = scene_.virtualTextures[m.virtualTexture]->info();
        if (!info.widthPages || !info.levels || info.pageSize <= 2 * info.border) continue;
        // The finest level at which all of it is on a few pages.
        const float wide = std::max(std::fabs(m.virtualRect.z), std::fabs(m.virtualRect.w)) * float(info.widthPages);
        uint32_t level = 0;
        while (level + 1 < info.levels && std::ldexp(wide, -int(level)) > 1) ++level;
        const uint32_t triangles = u.indexCount / 3, step = std::max(1u, triangles / kMostSamples);
        for (uint32_t t = 0; t < triangles; t += step) {
            const uint32_t* i = &mesh.indices[u.firstIndex + size_t(t) * 3];
            if (std::max({i[0], i[1], i[2]}) >= mesh.vertices.size()) continue;
            const Vertex &a = mesh.vertices[i[0]], &b = mesh.vertices[i[1]], &c = mesh.vertices[i[2]];
            const Vec2 uv = (a.uv + b.uv + c.uv) * (1.0f / 3);
            const float x = uv.x * m.virtualRect.z + m.virtualRect.x, y = uv.y * m.virtualRect.w + m.virtualRect.y;
            const float size = length(cross(b.position - a.position, c.position - a.position)) * float(step);
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(size)) continue;
            // Where a page is missing the coarser one is shown.
            for (uint32_t l = level; l < info.levels; ++l) {
                const uint32_t across = std::max(1u, info.widthPages >> l);
                const float px = clampf(x, 0, 1) * float(across), py = clampf(y, 0, 1) * float(across);
                const uint32_t cx = std::min(uint32_t(px), across - 1), cy = std::min(uint32_t(py), across - 1);
                const Page& p = page(m.virtualTexture, l, cx, cy);
                if (!p.side) continue;
                const auto texel = [&](float at) {
                    return std::min(uint32_t((float(info.border) + clampf(at, 0, 1) * float(info.pageSize - 2 * info.border)) * float(p.side) / float(info.pageSize)), p.side - 1);
                };
                sum += double(size * gray(&p.rgba[(size_t(texel(py - float(cy))) * p.side + texel(px - float(cx))) * 4])), area += double(size);
                break;
            }
        }
    }
    return area > 0 ? float(sum / area) : -1;
}

}  // namespace rage
