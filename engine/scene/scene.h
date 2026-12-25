// The renderer-neutral scene contract.
//
// Level loaders fill a Scene; renderers, collision and the app only ever read one. Nothing here
// knows about any game file format or graphics API.
//
// Conventions a loader must produce:
//   * Right-handed, +Z up. `unitsPerMeter` tells the camera how big things are.
//   * Triangles wind counter-clockwise seen from the front. Mirroring instance transforms are
//     fine; renderers flip the winding themselves.
//   * UV origin is the top-left texel, v grows downwards. Addressing repeats.
//   * Colour textures are sRGB encoded (Texture::srgb); vertex and material colours are linear.
// Call validate() after filling a scene: renderers index without further checks.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "engine/core/math.h"

namespace rage {

constexpr uint32_t kNone = 0xffffffffu;  // "no texture", "no virtual texture"

// ---- Geometry -------------------------------------------------------------------------------

struct Vertex {
    Vec3 position;
    Vec3 normal;                          // unit length
    Vec4 tangent;                         // xyz unit length, w = +-1 handedness: B = cross(N, T) * w
    Vec2 uv;
    uint8_t color[4] = {255, 255, 255, 255};  // linear RGBA, multiplies the albedo
};
static_assert(sizeof(Vertex) == 52, "Vertex is uploaded to the GPU as is");

struct Submesh {
    uint32_t firstIndex = 0;
    uint32_t indexCount = 0;  // multiple of 3
    uint32_t material = 0;    // index into Scene::materials
    Aabb bounds;              // mesh space; filled by finalize() when left invalid
};

// Culling works per instance and submesh, so split large level geometry into chunks.
struct Mesh {
    std::string name;
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<Submesh> submeshes;
};

struct Instance {
    uint32_t mesh = 0;
    Mat4 transform;  // mesh to world; affine
};

// ---- Textures -------------------------------------------------------------------------------

enum class TextureFormat : uint8_t {
    RGBA8,  // 4 bytes per pixel, R first
    BC1,    // DXT1, 8 bytes per 4x4 block, optional 1-bit alpha
    BC2,    // DXT3, 16 bytes per block
    BC3,    // DXT5, 16 bytes per block
    BC4,    // one channel, 8 bytes per block; read as (r, r, r, 1)
    BC5,    // two channels, 16 bytes per block; read as (r, g, 0, 1)
};

struct MipLevel {
    uint32_t width = 0, height = 0;
    size_t offset = 0, size = 0;  // range within Texture::data, tightly packed rows
};

struct Texture {
    std::string name;
    TextureFormat format = TextureFormat::RGBA8;
    bool srgb = true;            // BC4 and BC5 are always linear
    uint32_t width = 0, height = 0;
    std::vector<MipLevel> mips;  // largest first, each max(1, previous / 2); a short chain is fine
    std::vector<uint8_t> data;
};

size_t mipByteSize(TextureFormat f, uint32_t width, uint32_t height);
// Fills Texture::mips for `levels` tightly packed levels and returns the total bytes needed.
size_t layoutMips(Texture& t, uint32_t levels);
uint32_t fullMipCount(uint32_t width, uint32_t height);
// RGBA8 from top-level pixels, with a full mip chain (filtered in linear light when srgb).
Texture makeTextureRGBA8(std::string name, uint32_t width, uint32_t height,
                         std::vector<uint8_t> pixels, bool srgb = true);
// Any format to tightly packed RGBA8 pixels of one level.
std::vector<uint8_t> decodeMip(const Texture& t, size_t level);

// ---- Virtual textures -----------------------------------------------------------------------
//
// Room for very large page-streamed textures. No renderer samples these yet: a material that
// uses one should also set an albedoTexture or baseColor as the stand-in shown until then.

struct VirtualTextureInfo {
    uint32_t widthPages = 0, heightPages = 0;  // at level 0
    uint32_t levels = 1;                       // each level halves the page counts
    uint32_t pageSize = 128;                   // texels along a side, borders included
    uint32_t border = 4;                       // texels of border on each side
};

class VirtualTextureSource {
public:
    virtual ~VirtualTextureSource() = default;
    virtual VirtualTextureInfo info() const = 0;
    // Fills `out` with one pageSize x pageSize level (more mips optional). Returns false for a page
    // that does not exist. Called from worker threads, several at once.
    virtual bool readPage(uint32_t level, uint32_t x, uint32_t y, Texture& out) = 0;
};

// ---- Materials ------------------------------------------------------------------------------

enum class AlphaMode : uint8_t { Opaque, Mask, Blend };

struct Material {
    std::string name;
    uint32_t albedoTexture = kNone;  // index into Scene::textures
    Vec4 baseColor{1, 1, 1, 1};      // linear; multiplies the texture, or is the colour without one
    AlphaMode alphaMode = AlphaMode::Opaque;
    float alphaCutoff = 0.5f;        // Mask only
    bool twoSided = false;
    bool unlit = false;              // lighting is already baked into the albedo or vertex colours

    uint32_t virtualTexture = kNone;  // index into Scene::virtualTextures
    Vec4 virtualRect{0, 0, 1, 1};     // mesh uv * zw + xy = position in the whole texture, 0..1
};

// ---- Scene ----------------------------------------------------------------------------------

struct Environment {
    Vec3 skyColor{0.35f, 0.50f, 0.70f};      // linear, background
    Vec3 sunDirection{-0.4f, -0.3f, -0.85f};  // the way the light travels
    Vec3 sunColor{0.9f, 0.85f, 0.75f};
    Vec3 ambientUp{0.35f, 0.40f, 0.48f};     // light on surfaces facing up
    Vec3 ambientDown{0.18f, 0.16f, 0.14f};   // light on surfaces facing down
};

struct SpawnPoint {
    Vec3 position;             // feet; may float slightly above the floor
    float yaw = 0, pitch = 0;  // radians; yaw 0 looks along +X, positive turns left (towards +Y)
};

struct CollisionMesh {  // world space; either winding
    std::vector<Vec3> vertices;
    std::vector<uint32_t> indices;
};

struct Scene {
    std::string name;
    float unitsPerMeter = 1;
    std::vector<Mesh> meshes;
    std::vector<Material> materials;
    std::vector<Texture> textures;
    std::vector<std::shared_ptr<VirtualTextureSource>> virtualTextures;
    std::vector<Instance> instances;
    Environment environment;
    SpawnPoint spawn;
    CollisionMesh collision;  // empty: the camera flies instead of walking
};

// Fills submesh bounds that were left invalid. Safe on scenes that do not validate.
void finalize(Scene& scene);
// Checks every index, size and range a renderer relies on. On failure `error` says what and where.
bool validate(const Scene& scene, std::string* error = nullptr);
// Collision from the visible geometry (skipping Blend materials), for levels that have none.
CollisionMesh collisionFromGeometry(const Scene& scene);
Aabb worldBounds(const Scene& scene);

struct SceneStats {
    size_t triangles = 0;  // instanced
    size_t meshTriangles = 0, vertices = 0, draws = 0, textureBytes = 0, geometryBytes = 0;
};
SceneStats sceneStats(const Scene& scene);

}  // namespace rage
