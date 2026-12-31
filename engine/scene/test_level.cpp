#include "engine/scene/test_level.h"

#include <map>

#include "engine/core/bc_decode.h"
#include "engine/core/bvh.h"

namespace rage {
namespace {

// ---- Procedural textures --------------------------------------------------------------------

float hash(int x, int y, int seed) {
    uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(seed) * 2147483647u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return float((h ^ (h >> 16)) & 0xffff) / 65535.0f;
}

// Tileable value noise: `cells` lattice cells across the texture.
float noise(float u, float v, int cells, int seed) {
    float x = u * cells, y = v * cells;
    int ix = int(std::floor(x)), iy = int(std::floor(y));
    float fx = x - ix, fy = y - iy;
    fx = fx * fx * (3 - 2 * fx), fy = fy * fy * (3 - 2 * fy);
    auto h = [&](int a, int b) { return hash(((a % cells) + cells) % cells, ((b % cells) + cells) % cells, seed); };
    float a = h(ix, iy), b = h(ix + 1, iy), c = h(ix, iy + 1), d = h(ix + 1, iy + 1);
    return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
}
float fbm(float u, float v, int cells, int seed) {
    float s = 0, a = 0.5f;
    for (int i = 0; i < 4; ++i, cells *= 2, a *= 0.5f) s += a * noise(u, v, cells, seed + i);
    return s / 0.9375f;
}

template <class Fn>
std::vector<uint8_t> paint(int size, Fn&& fn) {
    std::vector<uint8_t> px(size_t(size) * size * 4);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            Vec4 c = fn((x + 0.5f) / size, (y + 0.5f) / size);
            const float v[4] = {c.x, c.y, c.z, c.w};
            for (int k = 0; k < 4; ++k)
                px[(size_t(y) * size + x) * 4 + k] = uint8_t(clampf(v[k], 0, 1) * 255 + 0.5f);
        }
    return px;
}

Texture toBC1(const Texture& src) {
    Texture t;
    t.name = src.name, t.format = TextureFormat::BC1, t.srgb = src.srgb;
    t.width = src.width, t.height = src.height;
    t.data.resize(layoutMips(t, uint32_t(src.mips.size())));
    for (size_t l = 0; l < t.mips.size(); ++l) {
        std::vector<uint8_t> px = decodeMip(src, l);
        const MipLevel& m = t.mips[l];
        uint8_t* out = t.data.data() + m.offset;
        for (uint32_t by = 0; by < m.height; by += 4)
            for (uint32_t bx = 0; bx < m.width; bx += 4, out += 8) {
                uint8_t block[64];
                for (uint32_t i = 0; i < 16; ++i) {
                    uint32_t x = std::min(bx + i % 4, m.width - 1), y = std::min(by + i / 4, m.height - 1);
                    std::copy_n(px.data() + (size_t(y) * m.width + x) * 4, 4, block + i * 4);
                }
                encodeBC1(block, out);
            }
    }
    return t;
}

float smooth(float a, float b, float x) {
    float t = clampf((x - a) / (b - a), 0, 1);
    return t * t * (3 - 2 * t);
}
Vec4 grey(float v, Vec3 tint) { return {v * tint.x, v * tint.y, v * tint.z, 1}; }

// Glazed tiles that reflect, as pages of a virtual texture that are made when they are asked for.
class PanelPages : public VirtualTextureSource {
public:
    VirtualTextureInfo info() const override {
        VirtualTextureInfo v;
        v.widthPages = 4, v.levels = 3, v.pageSize = 64, v.border = 4, v.mips = 2;
        v.shines = true;
        return v;
    }
    bool readPage(uint32_t level, uint32_t x, uint32_t y, Texture& out) override {
        Texture shine;
        return readPage(level, x, y, out, shine);
    }
    bool readPage(uint32_t level, uint32_t x, uint32_t y, Texture& out, Texture& shine) override {
        if (level > 2 || x >= 4u >> level || y >= 4u >> level) return false;
        const float wide = float(4u >> level);
        const auto fill = [&](Texture& t, uint32_t size, float border, auto&& texel) {
            t = Texture();
            t.width = t.height = size;
            t.data.resize(layoutMips(t, 2));
            for (const MipLevel& m : t.mips)
                for (uint32_t j = 0; j < m.height; ++j)
                    for (uint32_t i = 0; i < m.width; ++i) {
                        const auto at = [&](uint32_t k, uint32_t page) {
                            const float in = (float(k) + 0.5f) * float(size) / float(m.width) - border;
                            return clampf((float(page) + in / (float(size) - 2 * border)) / wide, 0, 1);
                        };
                        const Vec4 c = texel(at(i, x), at(j, y));
                        uint8_t* p = t.data.data() + m.offset + (size_t(j) * m.width + i) * 4;
                        p[0] = byte(c.x), p[1] = byte(c.y), p[2] = byte(c.z), p[3] = byte(c.w);
                    }
        };
        fill(out, 64, 4, [](float u, float v) {
            const float fx = u * 6 - std::floor(u * 6), fy = v * 4 - std::floor(v * 4), edge = std::min(std::min(fx, 1 - fx), std::min(fy, 1 - fy));
            const float dark = 0.4f + 0.6f * smooth(0.02f, 0.06f, edge);
            return (int(u * 6) + int(v * 4)) % 2 ? Vec4{0.16f * dark, 0.24f * dark, 0.30f * dark, 1} : Vec4{0.36f * dark, 0.32f * dark, 0.24f * dark, 1};
        });
        // Each tile is a cushion; to the right they are sharper, and every other one reflects more.
        fill(shine, 64 / kShinePart, 1, [](float u, float v) {
            const float fx = u * 6 - std::floor(u * 6), fy = v * 4 - std::floor(v * 4);
            return Vec4{128 / 255.0f + (fx - 0.5f) * 0.5f, 128 / 255.0f + (fy - 0.5f) * 0.5f, 0.1f + 0.8f * u, (int(u * 6) + int(v * 4)) % 2 ? 0.45f : 0.2f};
        });
        return true;
    }

private:
    static uint8_t byte(float v) { return uint8_t(clampf(v, 0, 1) * 255 + 0.5f); }
};

// A dark floor, a bright sky and lamps, more blurred from level to level.
Surroundings panelSurroundings() {
    Surroundings s;
    s.name = "test", s.size = 32, s.mips = 4;
    for (uint32_t l = 0; l < s.mips; ++l)
        for (uint32_t face = 0; face < 6; ++face) {
            const uint32_t wide = s.size >> l;
            for (uint32_t y = 0; y < wide; ++y)
                for (uint32_t x = 0; x < wide; ++x) {
                    const float a = (float(x) + 0.5f) / float(wide) * 2 - 1, b = (float(y) + 0.5f) / float(wide) * 2 - 1;
                    const Vec3 ways[6] = {{1, -b, -a}, {-1, -b, a}, {a, 1, b}, {a, -1, -b}, {a, -b, 1}, {-a, -b, -1}};
                    const Vec3 d = normalize(ways[face]);
                    Vec3 c = lerp(Vec3{0.12f, 0.10f, 0.08f}, Vec3{0.45f, 0.55f, 0.65f}, clampf(d.z * 0.5f + 0.5f, 0, 1));
                    const float soft = 0.03f * float(1 + 2 * l);
                    for (Vec3 lamp : {Vec3{0.6f, -0.7f, 0.4f}, Vec3{-0.5f, -0.8f, 0.1f}, Vec3{0, 0.2f, 1}}) c += Vec3{0.9f, 0.8f, 0.6f} * smooth(0.96f - soft, 0.96f + soft, dot(d, normalize(lamp)));
                    for (float v : {c.x, c.y, c.z}) s.rgba.push_back(uint8_t(clampf(v, 0, 1) * 255 + 0.5f));
                    s.rgba.push_back(255);
                }
        }
    return s;
}

// ---- Geometry -------------------------------------------------------------------------------

enum Mat : uint32_t { kFloor, kBrick, kPlaster, kConcrete, kChart, kCrate, kFence, kGlass, kLamp, kShaft, kGlow, kTint, kPanel, kPanelLit, kMatCount };

struct Builder {
    struct Part {
        std::string name;
        std::vector<Vertex> vertices;
        std::map<uint32_t, std::vector<uint32_t>> indices;
    };
    Scene scene;
    Part part;

    // Parallelogram seen from the front: `right` and `up` are full edge vectors. UVs are in metres
    // divided by `uvSize` and anchored to the world, so neighbouring pieces line up.
    void quad(uint32_t mat, Vec3 bl, Vec3 right, Vec3 up, float uvSize = 2, bool fit = false, float cell = 1) {
        Vec3 n = normalize(cross(right, up)), r = normalize(right), u = normalize(up);
        float lr = length(right), lu = length(up);
        int nx = std::max(1, int(std::ceil(lr / cell - 0.01f))), ny = std::max(1, int(std::ceil(lu / cell - 0.01f)));
        uint32_t base = uint32_t(part.vertices.size());
        for (int y = 0; y <= ny; ++y)
            for (int x = 0; x <= nx; ++x) {
                Vertex v;
                float s = float(x) / nx, t = float(y) / ny;
                v.position = bl + right * s + up * t;
                v.normal = n;
                v.tangent = {r.x, r.y, r.z, -1};
                v.uv = fit ? Vec2{s, 1 - t} : Vec2{dot(v.position, r) / uvSize, -dot(v.position, u) / uvSize};
                part.vertices.push_back(v);
            }
        auto& idx = part.indices[mat];
        for (int y = 0; y < ny; ++y)
            for (int x = 0; x < nx; ++x) {
                uint32_t a = base + y * (nx + 1) + x, b = a + 1, c = b + nx + 1, d = a + nx + 1;
                idx.insert(idx.end(), {a, b, c, a, c, d});
            }
    }

    // Faces bitmask: 1 -x, 2 +x, 4 -y, 8 +y, 16 bottom, 32 top.
    void box(uint32_t mat, Vec3 a, Vec3 b, int faces = 63, float uvSize = 2, bool fit = false) {
        Vec3 d = b - a, X{d.x, 0, 0}, Y{0, d.y, 0}, Z{0, 0, d.z};
        if (faces & 1) quad(mat, {a.x, b.y, a.z}, -Y, Z, uvSize, fit);
        if (faces & 2) quad(mat, {b.x, a.y, a.z}, Y, Z, uvSize, fit);
        if (faces & 4) quad(mat, {a.x, a.y, a.z}, X, Z, uvSize, fit);
        if (faces & 8) quad(mat, {b.x, b.y, a.z}, -X, Z, uvSize, fit);
        if (faces & 16) quad(mat, {b.x, a.y, a.z}, -X, Y, uvSize, fit);
        if (faces & 32) quad(mat, {a.x, a.y, b.z}, X, Y, uvSize, fit);
    }

    void tri(uint32_t mat, Vec3 a, Vec3 b, Vec3 c, float uvSize = 2) {
        Vec3 n = normalize(cross(b - a, c - a)), r = normalize(cross(Vec3{0, 0, 1}, n)), u = cross(n, r);
        for (Vec3 p : {a, b, c}) {
            Vertex v;
            v.position = p, v.normal = n, v.tangent = {r.x, r.y, r.z, -1};
            v.uv = {dot(p, r) / uvSize, -dot(p, u) / uvSize};
            part.indices[mat].push_back(uint32_t(part.vertices.size()));
            part.vertices.push_back(v);
        }
    }

    // Wedge rising along +y from (y0, z0) to (y1, z1), with a vertical back face at y1.
    void ramp(uint32_t mat, float x0, float x1, float y0, float y1, float z0, float z1) {
        quad(mat, {x0, y0, z0}, {x1 - x0, 0, 0}, {0, y1 - y0, z1 - z0});
        tri(mat, {x0, y1, z0}, {x0, y0, z0}, {x0, y1, z1});
        tri(mat, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1});
        quad(mat, {x1, y1, z0}, {x0 - x1, 0, 0}, {0, 0, z1 - z0});
    }

    uint32_t endPart(std::string name, bool place = true) {
        Mesh m;
        m.name = std::move(name);
        m.vertices = std::move(part.vertices);
        for (auto& [mat, idx] : part.indices) {
            m.submeshes.push_back({uint32_t(m.indices.size()), uint32_t(idx.size()), mat, {}});
            m.indices.insert(m.indices.end(), idx.begin(), idx.end());
        }
        part = Part();
        scene.meshes.push_back(std::move(m));
        uint32_t id = uint32_t(scene.meshes.size() - 1);
        if (place) scene.instances.push_back({id, Mat4()});
        return id;
    }
};

struct Light {
    Vec3 position, color;
};

constexpr Vec3 kSunlight{0.9f, 0.85f, 0.75f};

void bake(Scene& s, const TriangleBvh& world, const std::vector<Light>& lights) {
    Vec3 toSun = normalize(-s.environment.sunDirection);
    const Vec3 sky[5] = {{0, 0, 1}, {0.7f, 0, 0.7f}, {-0.7f, 0, 0.7f}, {0, 0.7f, 0.7f}, {0, -0.7f, 0.7f}};
    for (const Instance& inst : s.instances) {
        Mesh& m = s.meshes[inst.mesh];
        // Shade from slightly inside each vertex's own triangle, so corners are not buried in
        // the neighbouring wall.
        std::vector<Vec3> inward(m.vertices.size());
        std::vector<uint8_t> baked(m.vertices.size(), 0);
        for (const Submesh& u : m.submeshes) {
            const Material& mat = s.materials[u.material];
            for (uint32_t i = 0; i < u.indexCount; i += 3) {
                const uint32_t* t = &m.indices[u.firstIndex + i];
                Vec3 c = (m.vertices[t[0]].position + m.vertices[t[1]].position + m.vertices[t[2]].position) *
                         (1 / 3.0f);
                for (int k = 0; k < 3; ++k) {
                    inward[t[k]] = c;
                    if (mat.unlit && u.material != kLamp && u.material != kShaft && u.material != kTint) baked[t[k]] = 1;
                }
            }
        }
        for (size_t i = 0; i < m.vertices.size(); ++i) {
            if (!baked[i]) continue;
            Vertex& v = m.vertices[i];
            Vec3 p = lerp(v.position, inward[i], 0.12f) + v.normal * 0.02f;
            Vec3 sum{0.10f, 0.10f, 0.115f};
            for (Vec3 d : sky) {
                d = normalize(d);
                float w = 0.25f + 0.75f * std::max(0.0f, dot(d, v.normal));
                if (!world.raycast(p, d, 200)) sum += Vec3{0.42f, 0.50f, 0.62f} * (w * 0.2f);
            }
            float sun = dot(toSun, v.normal);
            if (sun > 0 && !world.raycast(p, toSun, 200)) sum += kSunlight * (0.75f * sun);
            for (const Light& l : lights) {
                Vec3 to = l.position - p;
                float d = length(to);
                Vec3 dir = to * (1 / d);
                float c = dot(dir, v.normal);
                if (c <= 0 || d > 14 || world.raycast(p, dir, d - 0.05f)) continue;
                sum += l.color * (c / (1 + 0.12f * d * d));
            }
            for (int k = 0; k < 3; ++k) v.color[k] = uint8_t(linearToSrgb(sum[k]) * 255 + 0.5f);
        }
    }
}

}  // namespace

Scene makeTestLevel() {
    Builder b;
    Scene& s = b.scene;
    s.name = "Test level";

    auto add = [&](const char* name, std::vector<uint8_t> px) {
        s.textures.push_back(makeTextureRGBA8(name, 256, 256, std::move(px)));
        return uint32_t(s.textures.size() - 1);
    };
    uint32_t floorTex = add("tiles", paint(256, [](float u, float v) {
        float tx = u * 4, ty = v * 4, fx = tx - std::floor(tx), fy = ty - std::floor(ty);
        float edge = std::min(std::min(fx, 1 - fx), std::min(fy, 1 - fy));
        float shade = 0.52f + 0.12f * hash(int(tx), int(ty), 3) + 0.16f * (fbm(u, v, 8, 5) - 0.5f);
        return grey(shade * (0.55f + 0.45f * smooth(0.015f, 0.04f, edge)), {1.0f, 0.97f, 0.90f});
    }));
    uint32_t brickTex = add("bricks", paint(256, [](float u, float v) {
        float y = v * 8;
        int row = int(y);
        float x = u * 4 + (row % 2) * 0.5f;
        float fx = x - std::floor(x), fy = y - std::floor(y);
        float edge = std::min(std::min(fx, 1 - fx) * 2, std::min(fy, 1 - fy));
        float k = smooth(0.03f, 0.10f, edge), t = hash(int(std::floor(x)) % 4, row, 9);
        float n = 0.8f + 0.4f * (fbm(u, v, 16, 2) - 0.5f);
        Vec3 c = lerp(Vec3{0.55f, 0.53f, 0.50f}, lerp(Vec3{0.60f, 0.36f, 0.27f}, Vec3{0.72f, 0.48f, 0.36f}, t), k) * n;
        return Vec4{c.x, c.y, c.z, 1};
    }));
    uint32_t plasterTex = add("plaster", paint(256, [](float u, float v) {
        return grey(0.66f + 0.22f * (fbm(u, v, 6, 21) - 0.5f), {0.96f, 0.98f, 0.94f});
    }));
    uint32_t concreteTex = add("concrete", paint(256, [](float u, float v) {
        float n = 0.52f + 0.30f * (fbm(u, v, 5, 40) - 0.5f) + 0.10f * (hash(int(u * 256), int(v * 256), 4) - 0.5f);
        return grey(n, {1.0f, 0.95f, 0.86f});
    }));
    // Orientation chart: red top-left, green top-right, blue bottom-left, and an arrow pointing up.
    uint32_t chartTex = add("orientation chart", paint(256, [](float u, float v) {
        float x = u * 8, y = v * 8;
        bool dark = (int(x) + int(y)) & 1;
        Vec3 c = dark ? Vec3{0.32f, 0.34f, 0.38f} : Vec3{0.72f, 0.74f, 0.76f};
        if (u < 0.25f && v < 0.25f) c = {0.85f, 0.15f, 0.12f};
        if (u > 0.75f && v < 0.25f) c = {0.15f, 0.70f, 0.20f};
        if (u < 0.25f && v > 0.75f) c = {0.15f, 0.30f, 0.85f};
        float au = std::fabs(u - 0.5f);
        if ((v > 0.25f && v < 0.5f && au < (v - 0.25f) * 0.8f) || (v >= 0.5f && v < 0.78f && au < 0.07f))
            c = {0.95f, 0.72f, 0.15f};
        return Vec4{c.x, c.y, c.z, 1};
    }));
    uint32_t crateTex = add("planks", paint(256, [](float u, float v) {
        float x = u * 5, fx = x - std::floor(x);
        float gap = smooth(0.02f, 0.06f, std::min(fx, 1 - fx));
        float grain = 0.75f + 0.35f * (noise(u, v * 0.25f, 64, 7) - 0.5f) + 0.2f * hash(int(x), 1, 8);
        float border = std::min(std::min(u, 1 - u), std::min(v, 1 - v));
        float frame = border < 0.11f ? 1.18f : 1.0f;
        if (border > 0.105f && border < 0.12f) frame = 0.5f;
        float k = grain * frame * (border < 0.11f ? 1.0f : 0.45f + 0.55f * gap);
        return Vec4{0.66f * k, 0.48f * k, 0.28f * k, 1};
    }));
    uint32_t fenceTex = add("fence", paint(256, [](float u, float v) {
        float a = std::fabs(std::fmod((u + v) * 8, 1.0f) - 0.5f), c = std::fabs(std::fmod((u - v) * 8 + 8, 1.0f) - 0.5f);
        float d = std::min(a, c);
        return Vec4{0.55f, 0.57f, 0.60f, d < 0.10f ? 1.0f : 0.0f};
    }));
    uint32_t glowTex = add("glow", paint(256, [](float u, float v) {
        const float d = std::max(0.0f, 1 - 2 * std::hypot(u - 0.5f, v - 0.5f));
        return Vec4{1.0f, 0.93f, 0.78f, d * d};
    }));
    s.textures[brickTex] = toBC1(s.textures[brickTex]);  // keep the compressed path exercised

    s.materials.resize(kMatCount);
    auto mat = [&](Mat id, const char* name, uint32_t tex, bool unlit) -> Material& {
        Material& m = s.materials[id];
        m.name = name, m.albedoTexture = tex, m.unlit = unlit;
        return m;
    };
    mat(kFloor, "floor tiles", floorTex, true);
    mat(kBrick, "brick", brickTex, true);
    mat(kPlaster, "plaster", plasterTex, true);
    mat(kConcrete, "concrete", concreteTex, true);
    mat(kChart, "orientation chart", chartTex, true);
    mat(kCrate, "crate", crateTex, false);
    Material& fence = mat(kFence, "fence", fenceTex, false);
    fence.alphaMode = AlphaMode::Mask, fence.twoSided = true, fence.softEdge = true, fence.sways = 0.3f; fence.reaches = 12;  // metres: some of it is thin from where the pictures are made
    Material& glass = mat(kGlass, "glass", kNone, true);
    glass.alphaMode = AlphaMode::Blend, glass.baseColor = {0.25f, 0.55f, 0.60f, 0.35f}, glass.mirror = {0.2f, 0.4f, 0.5f, 1};
    mat(kLamp, "lamp", kNone, true).baseColor = {1.0f, 0.93f, 0.78f, 1};
    Material& shaft = mat(kShaft, "light shaft", kNone, true);
    shaft.alphaMode = AlphaMode::Blend, shaft.twoSided = true, shaft.glow = 1, shaft.glare = Glare::Light, shaft.baseColor = {0.35f, 0.25f, 0.12f, 0.8f};
    shaft.nearFade = 0.3f, shaft.softDepth = 1.5f, shaft.edgeFade = true;

    Material& glow = mat(kGlow, "glow", glowTex, true);
    glow.alphaMode = AlphaMode::Blend, glow.glow = 1, glow.glare = Glare::Light, glow.nearFade = 0.2f, glow.softDepth = 1;
    Material& tint = mat(kTint, "tinted glass", kNone, true);
    tint.alphaMode = AlphaMode::Blend, tint.filter = true, tint.baseColor = {0.9f, 0.3f, 0.2f, 0.9f}, tint.mirror = {0.3f, 0.3f, 0.3f, 0};
    Material& panel = mat(kPanel, "glazed tiles", kNone, true);
    panel.virtualTexture = 0, panel.reflects = true;
    Material& panelLit = mat(kPanelLit, "glazed box", kNone, false);
    panelLit.virtualTexture = 0, panelLit.reflects = true, panelLit.grazing = {0.1f, 0.05f, 0, 0.6f}, panelLit.grazingShine = {0.2f, 0.3f, 0.6f};
    s.virtualTextures.push_back(std::make_shared<PanelPages>());
    s.environment.around.push_back(panelSurroundings()), s.environment.look.around = 0;
    // Seen from the middle of the yard everything is graded, less so far away. No other place has any grading.
    LookArea yard;
    yard.center = {22, 24, 1.7f}, yard.extent = {0.8f, 0.8f, 0.8f}, yard.look = s.environment.look;
    Grading& g = yard.look.grading;
    g.desaturate = 0.3f, g.midtone = {20, -10, -30}, g.dodge = {0.1f, 0.1f, 0}, g.burn = {0.9f, 0.85f, 0.9f}, g.multiply = {1, 0.9f, 0.7f}, g.screen = {0.05f, 0.05f, 0.15f};
    yard.look.exposure = 1.2f, yard.look.depthOfField = {0, 3, 16, 0.8f}, yard.look.gradedLess = 1;
    s.environment.areas.push_back(yard);
    const float T = 0.3f;  // wall thickness
    // Wall with a doorway, running along y at x0..x0+T.
    auto wallX = [&](uint32_t m, float x0, float y0, float y1, float z0, float z1, float d0, float d1, float dz0, float dz1) {
        b.box(m, {x0, y0, z0}, {x0 + T, d0, z1});
        b.box(m, {x0, d1, z0}, {x0 + T, y1, z1});
        b.box(m, {x0, d0, dz1}, {x0 + T, d1, z1});
        if (dz0 > z0) b.box(m, {x0, d0, z0}, {x0 + T, d1, dz0});
    };

    // First room: x 0..12, y 0..10, 4 m high. Wall ends overlap at the corners, inside the solid.
    b.box(kFloor, {-T, -T, -T}, {12 + T, 10 + T, 0});
    b.box(kPlaster, {-T, -T, 4}, {12 + T, 10 + T, 4 + T});
    b.box(kBrick, {-T, -T, 0}, {0, 10 + T, 4});
    b.box(kPlaster, {0, -T, 0}, {12, 0, 4});
    b.box(kPlaster, {0, 10, 0}, {12, 10 + T, 4});
    wallX(kBrick, 12, -T, 10 + T, 0, 4, 4, 6, 0, 2.6f);
    b.box(kChart, {5, 9.94f, 1}, {7, 10, 3}, 1 | 2 | 4 | 16 | 32, 2, true);
    b.box(kConcrete, {8, 1, 0}, {10, 3, 0.4f});  // low platform: one step up
    b.box(kConcrete, {8.5f, 1.5f, 0.4f}, {9.5f, 2.5f, 1.4f});
    b.quad(kPanel, {7.5f, 9.97f, 0.6f}, {4, 0, 0}, {0, 0, 2.6f}, 2, true);
    b.quad(kShaft, {6, 8, 0}, {3, -5, 0}, {0, 0, 3});
    b.endPart("room 1");

    // Hall: x 12.3..20, y 3.5..6.5, eight 0.2 m steps from x 14 to 17.2.
    b.box(kConcrete, {12 + T, 3.5f - T, -T}, {14, 6.5f + T, 0});
    for (int i = 0; i < 8; ++i) b.box(kConcrete, {14 + 0.4f * i, 3.5f, -T}, {14.4f + 0.4f * i, 6.5f, 0.2f * (i + 1)}, 1 | 32);
    b.box(kConcrete, {17.2f, 3.5f, 1.6f - T}, {20, 6.5f, 1.6f}, 32);
    b.box(kPlaster, {12 + T, 3.5f - T, -T}, {20, 3.5f, 4.5f});
    b.box(kPlaster, {12 + T, 6.5f, -T}, {20, 6.5f + T, 4.5f});
    b.box(kPlaster, {12 + T, 3.5f - T, 4.5f}, {20, 6.5f + T, 4.5f + T});
    b.box(kBrick, {12, 3.5f - T, 4 + T}, {12 + T, 6.5f + T, 4.5f + T});
    b.endPart("hall");

    // Second room: x 20..32, y 0..10, floor at 1.6, open to the ramp on its north side.
    const float F = 1.6f;
    b.box(kFloor, {20, -T, F - T}, {32 + T, 10 + T, F});
    b.box(kPlaster, {20, -T, 6}, {32 + T, 10 + T, 6 + T});
    wallX(kBrick, 20, -T, 10 + T, F, 6, 4, 6, F, F + 2.6f);
    b.box(kBrick, {32, -T, F}, {32 + T, 10 + T, 6});
    b.box(kPlaster, {20 + T, -T, F}, {32, 0, 6});
    b.box(kPlaster, {20 + T, 10, F}, {24, 10 + T, 6});
    b.box(kPlaster, {28, 10, F}, {32, 10 + T, 6});
    b.box(kPlaster, {24, 10, F + 3}, {28, 10 + T, 6});
    b.box(kChart, {31.94f, 3.5f, F + 0.6f}, {32, 6.5f, F + 3.6f}, 1 | 4 | 8 | 16 | 32, 2, true);
    b.box(kConcrete, {22, 7, F}, {22.6f, 7.6f, 6}, 15);
    b.box(kConcrete, {29.4f, 7, F}, {30, 7.6f, 6}, 15);
    b.box(kGlass, {25, 3, F}, {27, 3.05f, F + 2}, 63);
    b.box(kTint, {28, 3.5f, F}, {28.05f, 5, F + 2}, 63);
    b.endPart("room 2");

    // Yard: x 14..38, y 10.3..34, floor at 0, open sky.
    const float Y = 10 + T;
    b.box(kConcrete, {14, Y, -T}, {38, 34, 0});
    b.box(kBrick, {20, Y - 0.02f, 0}, {24, Y, F - T}, 8);  // base of the second room
    b.box(kBrick, {28, Y - 0.02f, 0}, {32 + T, Y, F - T}, 8);
    b.box(kBrick, {32 + T, Y - 0.02f, 0}, {38, Y, F}, 8);
    b.box(kBrick, {14 - T, Y - T, 0}, {14, 34 + T, 3});
    b.box(kBrick, {38, Y - T, 0}, {38 + T, 34 + T, 3});
    b.box(kBrick, {14, 34, 0}, {38, 34 + T, 3});
    b.box(kBrick, {14, Y - T, 0}, {20, Y, 3});
    b.box(kBrick, {32 + T, Y - T, F}, {38, Y, 3});
    // The ramp climbs towards -y: 1.6 m over 8 m, about 11 degrees.
    b.quad(kFloor, {28, 18 + T, 0}, {-4, 0, 0}, {0, -8, F});
    b.tri(kConcrete, {24, 18 + T, 0}, {24, Y, 0}, {24, Y, F});
    b.tri(kConcrete, {28, 18 + T, 0}, {28, Y, F}, {28, Y, 0});
    b.endPart("yard");

    for (int i = 0; i < 6; ++i) b.box(kConcrete, {30 + 0.4f * i, 26 + 0.4f * i, 0.25f * i}, {36 - 0.4f * i, 32 - 0.4f * i, 0.25f * (i + 1)}, 47);
    b.ramp(kConcrete, 15, 18, 28, 30, 0, 3);  // 56 degrees: must not be climbable
    b.box(kConcrete, {15, 30, 0}, {18, 33, 3}, 47);
    const size_t fenceFrom = b.part.vertices.size();
    b.quad(kFence, {20, 25, 0}, {8, 0, 0}, {0, 0, 2}, 2);
    for (size_t i = fenceFrom; i < b.part.vertices.size(); ++i) b.part.vertices[i].tangent.x = b.part.vertices[i].position.z / 2;
    b.endPart("yard details");

    b.box(kLamp, {5.6f, 4.8f, 3.9f}, {6.4f, 5.2f, 4}, 31);
    b.box(kLamp, {25.6f, 4.8f, 5.9f}, {26.4f, 5.2f, 6}, 31);
    b.box(kLamp, {15.8f, 4.8f, 4.4f}, {16.2f, 5.2f, 4.5f}, 31);
    b.endPart("lamps");
    for (Vec3 at : {Vec3{6, 5, 3.7f}, Vec3{26, 5, 5.7f}}) {
        Glow g;  // one around the lamp, and one below it
        g.material = kGlow, g.color = {1, 1, 1, 0.6f};
        g.from = g.to = at, g.half = 1.2f;
        for (int k = 0; k < 4; ++k) g.uv[k] = {float(k & 1), float(k >> 1)};
        s.meshes.back().glows.push_back(g);
        g.to = at - Vec3{0.8f, 0.3f, 2.5f}, g.half = 0.3f;
        s.meshes.back().glows.push_back(g);
    }

    b.box(kCrate, {-0.5f, -0.5f, 0}, {0.5f, 0.5f, 1}, 63, 1, true);
    uint32_t crate = b.endPart("crate", false);
    auto place = [&](Vec3 p, float yaw, Vec3 size) {
        s.instances.push_back({crate, Mat4::translation(p) * Mat4::rotationZ(yaw) * Mat4::scale(size)});
    };
    place({20.5f, 15, 0}, 0.3f, {1, 1, 1});
    place({21.8f, 15.4f, 0}, -0.2f, {1.2f, 1.2f, 1.2f});
    place({21.1f, 15.2f, 1.2f}, 0.8f, {0.8f, 0.8f, 0.8f});
    place({32, 20, 0}, 0.5f, {2, 1, 1});
    place({33.5f, 21.5f, 0}, 1.1f, {-1, 1, 1.5f});  // mirrored
    place({17, 20, 0}, 0.0f, {1, 1, 0.4f});         // low enough to step on

    b.box(kPanelLit, {-0.5f, -0.5f, 0}, {0.5f, 0.5f, 1}, 63, 1, true);
    const uint32_t glazed = b.endPart("glazed box", false);
    s.instances.push_back({glazed, Mat4::translation({9.2f, 8.8f, 0}) * Mat4::rotationZ(0.5f) * Mat4::scale({0.8f, 0.8f, 1.3f})});

    s.spawn.position = {2, 5, 0.05f};
    finalize(s);
    s.collision = collisionFromGeometry(s);
    // The glass is solid even though it is see-through.
    const Vec3 g0{25, 3, F}, g1{27, 3.05f, F + 2};
    uint32_t base = uint32_t(s.collision.vertices.size());
    for (int i = 0; i < 8; ++i)
        s.collision.vertices.push_back({i & 1 ? g1.x : g0.x, i & 2 ? g1.y : g0.y, i & 4 ? g1.z : g0.z});
    for (uint32_t i : {0, 1, 5, 0, 5, 4, 3, 2, 6, 3, 6, 7, 2, 0, 4, 2, 4, 6, 1, 3, 7, 1, 7, 5, 4, 5, 7, 4, 7, 6})
        s.collision.indices.push_back(base + i);

    TriangleBvh world;
    world.build(s.collision.vertices, s.collision.indices);
    bake(s, world,
         {{{6, 5, 3.7f}, {1.25f, 1.10f, 0.85f}},
          {{16, 5, 4.2f}, {0.75f, 0.68f, 0.55f}},
          {{26, 5, 5.7f}, {1.35f, 1.20f, 0.95f}}});
    return std::move(s);
}

}  // namespace rage
