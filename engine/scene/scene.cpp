#include "engine/scene/scene.h"

#include "engine/core/bc_decode.h"
#include "engine/render/etc2.h"

namespace rage {

namespace {
bool isBlock(TextureFormat f) { return f != TextureFormat::RGBA8; }
size_t blockBytes(TextureFormat f) {
    return f == TextureFormat::BC1 || f == TextureFormat::BC4 || f == TextureFormat::ETC2 ? 8 : 16;
}
}  // namespace

bool isSupported(TextureFormat f, BlockFormats formats) {
    if (f == TextureFormat::RGBA8) return true;
    const bool etc = f == TextureFormat::ETC2 || f == TextureFormat::ETC2A;
    return formats == (etc ? BlockFormats::ETC2 : BlockFormats::BC);
}

uint32_t findMesh(const Scene& scene, const std::string& name) {
    for (size_t i = 0; i < scene.meshes.size(); ++i)
        if (scene.meshes[i].name == name) return uint32_t(i);
    return kNone;
}

bool usable(const MovingPicture& p, const std::vector<Texture>& textures) {
    if (p.texture >= textures.size() || !p.pixels) return false;
    const Texture& t = textures[p.texture];
    return t.format == TextureFormat::RGBA8 && !t.mips.empty() && p.pixels->size() == t.mips.back().offset + t.mips.back().size;
}

size_t mipByteSize(TextureFormat f, uint32_t w, uint32_t h) {
    if (!isBlock(f)) return size_t(w) * h * 4;
    return ((size_t(w) + 3) / 4) * ((size_t(h) + 3) / 4) * blockBytes(f);
}

uint32_t fullMipCount(uint32_t w, uint32_t h) {
    uint32_t n = 1;
    for (uint32_t s = std::max(w, h); s > 1; s >>= 1) ++n;
    return n;
}

size_t layoutMips(Texture& t, uint32_t levels) {
    t.mips.clear();
    size_t offset = 0;
    uint32_t w = t.width, h = t.height;
    for (uint32_t i = 0; i < levels; ++i) {
        MipLevel m{w, h, offset, mipByteSize(t.format, w, h)};
        t.mips.push_back(m);
        offset += m.size;
        w = std::max(1u, w / 2), h = std::max(1u, h / 2);
    }
    return offset;
}

namespace {

// uint8_t(clampf(linearToSrgb(v), 0, 1) * 255 + 0.5f) without its power: that took most of the time of making mips.
class SrgbBytes {
public:
    SrgbBytes() {
        const auto exact = [](float v) { return uint8_t(clampf(linearToSrgb(v), 0, 1) * 255 + 0.5f); };
        // The least number for every byte, found among the floats, which are in order as whole numbers too.
        from_[0] = 0, from_[256] = 2;
        for (int b = 1; b < 256; ++b) {
            uint32_t lo = 0, hi = 0x3f800000;  // 0 and 1
            while (hi - lo > 1) {
                const uint32_t mid = (lo + hi) / 2;
                float v;
                std::memcpy(&v, &mid, 4);
                (exact(v) >= b ? hi : lo) = mid;
            }
            std::memcpy(&from_[b], &hi, 4);
        }
        for (int i = 0; i < kParts; ++i) first_[i] = exact(float(i) / kParts);
    }
    // v: 0 to 1
    uint8_t operator()(float v) const {
        int b = first_[std::min(int(v * kParts), kParts - 1)];
        while (v >= from_[b + 1]) ++b;
        return uint8_t(b);
    }

private:
    static constexpr int kParts = 4096;
    float from_[257];
    uint8_t first_[kParts];
};

}  // namespace

Texture makeTextureRGBA8(std::string name, uint32_t w, uint32_t h, std::vector<uint8_t> pixels, bool srgb) {
    Texture t;
    t.name = std::move(name);
    t.width = w, t.height = h, t.srgb = srgb;
    pixels.resize(size_t(w) * h * 4);
    t.data = std::move(pixels);
    t.data.resize(layoutMips(t, fullMipCount(w, h)));

    static const SrgbBytes toByte;
    float toLinear[256];
    for (int i = 0; i < 256; ++i) toLinear[i] = srgb ? srgbToLinear(i / 255.0f) : i / 255.0f;
    for (size_t l = 1; l < t.mips.size(); ++l) {
        const MipLevel& src = t.mips[l - 1];
        const MipLevel& dst = t.mips[l];
        const uint8_t* s = t.data.data() + src.offset;
        uint8_t* d = t.data.data() + dst.offset;
        for (uint32_t y = 0; y < dst.height; ++y) {
            const uint8_t* row[2] = {s + size_t(y) * 2 * src.width * 4, s + size_t(std::min(y * 2 + 1, src.height - 1)) * src.width * 4};
            for (uint32_t x = 0; x < dst.width; ++x, d += 4) {
                const size_t left = size_t(x) * 2 * 4, right = size_t(std::min(x * 2 + 1, src.width - 1)) * 4;
                const uint8_t *a = row[0] + left, *b = row[0] + right, *e = row[1] + left, *f = row[1] + right;
                for (int c = 0; c < 3; ++c) {
                    const float mean = (toLinear[a[c]] + toLinear[b[c]] + toLinear[e[c]] + toLinear[f[c]]) * 0.25f;
                    d[c] = srgb ? toByte(mean) : uint8_t(clampf(mean, 0, 1) * 255 + 0.5f);
                }
                const float alpha = (a[3] / 255.0f + b[3] / 255.0f + e[3] / 255.0f + f[3] / 255.0f) * 0.25f;
                d[3] = uint8_t(clampf(alpha, 0, 1) * 255 + 0.5f);
            }
        }
    }
    return t;
}

std::vector<uint8_t> decodeMip(const Texture& t, size_t level) {
    const MipLevel& m = t.mips.at(level);
    const uint8_t* src = t.data.data() + m.offset;
    size_t pixels = size_t(m.width) * m.height;
    if (!isBlock(t.format)) return std::vector<uint8_t>(src, src + pixels * 4);
    std::vector<uint8_t> out(pixels * 4);
    size_t bytes = blockBytes(t.format);
    for (uint32_t by = 0; by < m.height; by += 4)
        for (uint32_t bx = 0; bx < m.width; bx += 4, src += bytes) {
            uint8_t block[64];
            switch (t.format) {
                case TextureFormat::BC1: decodeBC1(src, block); break;
                case TextureFormat::BC2: decodeBC2(src, block); break;
                case TextureFormat::BC3: decodeBC3(src, block); break;
                case TextureFormat::BC4: decodeBC4(src, block); break;
                case TextureFormat::BC5: decodeBC5(src, block); break;
                case TextureFormat::ETC2: decodeEtc2Rgb(src, block); break;
                case TextureFormat::ETC2A: decodeEtc2Rgba(src, block); break;
                case TextureFormat::RGBA8: break;
            }
            for (uint32_t y = 0; y < 4 && by + y < m.height; ++y)
                for (uint32_t x = 0; x < 4 && bx + x < m.width; ++x)
                    std::copy_n(block + (y * 4 + x) * 4, 4,
                                out.data() + (size_t(by + y) * m.width + bx + x) * 4);
        }
    return out;
}

void finalize(Mesh& m) {
    for (Submesh& s : m.submeshes) {
        if (s.bounds.valid()) continue;
        size_t end = std::min(m.indices.size(), size_t(s.firstIndex) + s.indexCount);
        for (size_t i = s.firstIndex; i < end; ++i)
            if (m.indices[i] < m.vertices.size()) s.bounds.add(m.vertices[m.indices[i]].position);
    }
}

void finalize(Scene& scene) {
    for (Mesh& m : scene.meshes) finalize(m);
}

bool validate(const Scene& s, std::string* error) {
    auto fail = [&](const std::string& what) {
        if (error) *error = what;
        return false;
    };
    auto at = [](const char* kind, size_t i, const std::string& name) {
        return std::string(kind) + " " + std::to_string(i) + (name.empty() ? "" : " (" + name + ")") + ": ";
    };
    if (!(s.unitsPerMeter > 0) || !std::isfinite(s.unitsPerMeter)) return fail("unitsPerMeter must be positive");
    if (!isFinite(s.spawn.position) || !std::isfinite(s.spawn.yaw) || !std::isfinite(s.spawn.pitch))
        return fail("spawn point is not finite");
    for (size_t i = 0; i < s.textures.size(); ++i) {
        const Texture& t = s.textures[i];
        std::string where = at("texture", i, t.name);
        if (!t.width || !t.height || t.width > 16384 || t.height > 16384) return fail(where + "bad size");
        if (t.mips.empty() || t.mips.size() > fullMipCount(t.width, t.height)) return fail(where + "bad mip count");
        uint32_t w = t.width, h = t.height;
        for (const MipLevel& m : t.mips) {
            if (m.width != w || m.height != h) return fail(where + "mip dimensions do not halve");
            if (m.size != mipByteSize(t.format, w, h)) return fail(where + "mip byte size does not match format");
            if (m.offset > t.data.size() || m.size > t.data.size() - m.offset)
                return fail(where + "mip lies outside data");
            w = std::max(1u, w / 2), h = std::max(1u, h / 2);
        }
    }
    for (size_t i = 0; i < s.virtualTextures.size(); ++i) {
        const std::string where = at("virtual texture", i, "");
        if (!s.virtualTextures[i]) return fail(where + "null source");
        const VirtualTextureInfo v = s.virtualTextures[i]->info();
        if (!v.levels || v.levels > 12 || v.widthPages != 1u << (v.levels - 1)) return fail(where + "bad size");
        if (v.pageSize < 16 || v.pageSize > 1024 || v.pageSize % 4 || v.border >= v.pageSize / 4)
            return fail(where + "bad page size");
        if (!v.mips || (v.pageSize >> (v.mips - 1)) < 4 || (v.pageSize >> (v.mips - 1)) % 4) return fail(where + "bad mip count");
    }
    for (size_t i = 0; i < s.materials.size(); ++i) {
        const Material& m = s.materials[i];
        std::string where = at("material", i, m.name);
        if (m.albedoTexture != kNone && m.albedoTexture >= s.textures.size())
            return fail(where + "albedoTexture out of range");
        if (m.virtualTexture != kNone && m.virtualTexture >= s.virtualTextures.size())
            return fail(where + "virtualTexture out of range");
    }
    for (size_t i = 0; i < s.meshes.size(); ++i) {
        const Mesh& m = s.meshes[i];
        std::string where = at("mesh", i, m.name);
        for (const Vertex& v : m.vertices)
            if (!isFinite(v.position)) return fail(where + "vertex position is not finite");
        for (uint32_t x : m.indices)
            if (x >= m.vertices.size()) return fail(where + "index out of range");
        if (!m.skin.empty() && m.skin.size() != m.vertices.size()) return fail(where + "skin and vertex counts differ");
        for (const Glow& g : m.glows)
            if (g.material >= s.materials.size() || !isFinite(g.from) || !isFinite(g.to) || !std::isfinite(g.half)) return fail(where + "bad glow");
        for (const Submesh& u : m.submeshes) {
            if (u.indexCount % 3) return fail(where + "submesh index count is not a multiple of 3");
            if (size_t(u.firstIndex) + u.indexCount > m.indices.size()) return fail(where + "submesh range out of bounds");
            if (u.material >= s.materials.size()) return fail(where + "submesh material out of range");
            if (u.indexCount && !u.bounds.valid()) return fail(where + "submesh has no bounds; call finalize()");
        }
    }
    for (size_t i = 0; i < s.instances.size(); ++i) {
        const Instance& n = s.instances[i];
        if (n.mesh >= s.meshes.size()) return fail(at("instance", i, "") + "mesh out of range");
        for (float f : n.transform.m)
            if (!std::isfinite(f)) return fail(at("instance", i, "") + "transform is not finite");
    }
    for (size_t i = 0; i < s.objects.size(); ++i) {
        const SceneObject& o = s.objects[i];
        if (o.mesh >= s.meshes.size()) return fail(at("object", i, o.name) + "mesh out of range");
        for (float f : o.transform.m)
            if (!std::isfinite(f)) return fail(at("object", i, o.name) + "transform is not finite");
    }
    if (s.collision.indices.size() % 3) return fail("collision index count is not a multiple of 3");
    for (uint32_t x : s.collision.indices)
        if (x >= s.collision.vertices.size()) return fail("collision index out of range");
    for (Vec3 v : s.collision.vertices)
        if (!isFinite(v)) return fail("collision vertex is not finite");
    return true;
}

CollisionMesh collisionFromGeometry(const Scene& s) {
    CollisionMesh out;
    for (const Instance& n : s.instances) {
        const Mesh& m = s.meshes[n.mesh];
        uint32_t base = uint32_t(out.vertices.size());
        for (const Vertex& v : m.vertices) out.vertices.push_back(transformPoint(n.transform, v.position));
        for (const Submesh& u : m.submeshes) {
            if (s.materials[u.material].alphaMode == AlphaMode::Blend || u.nearDistance > 0) continue;
            for (uint32_t i = 0; i < u.indexCount; ++i) out.indices.push_back(base + m.indices[u.firstIndex + i]);
        }
    }
    return out;
}

Aabb worldBounds(const Scene& s) {
    Aabb b;
    for (const Instance& n : s.instances)
        for (const Submesh& u : s.meshes[n.mesh].submeshes)
            if (u.bounds.valid()) b.add(transformAabb(n.transform, u.bounds));
    return b;
}

SceneStats sceneStats(const Scene& s) {
    SceneStats r;
    for (const Mesh& m : s.meshes) {
        r.vertices += m.vertices.size();
        for (const Submesh& u : m.submeshes)
            if (u.nearDistance <= 0) r.meshTriangles += u.indexCount / 3;
        r.geometryBytes += m.vertices.size() * sizeof(Vertex) + m.indices.size() * 4 + m.skin.size() * sizeof(VertexSkin);
    }
    for (const Instance& n : s.instances)
        for (const Submesh& u : s.meshes[n.mesh].submeshes)
            if (u.nearDistance <= 0) r.triangles += u.indexCount / 3, ++r.draws;
    for (const Texture& t : s.textures) r.textureBytes += t.data.size();
    return r;
}

}  // namespace rage
