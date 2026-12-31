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
//   * Colour textures (Texture::srgb) and vertex colours are encoded for the screen, material colours and
//     tints are linear. Renderers shade in screen space, as the game does; see engine/render/look.h.
// Call validate() after filling a scene: renderers index without further checks.
#pragma once
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "engine/core/math.h"
#include "engine/scene/motion.h"

namespace rage {

struct Scene;
struct Texture;

constexpr uint32_t kNone = 0xffffffffu;  // "no texture", "no virtual texture"

// ---- Geometry -------------------------------------------------------------------------------

struct Vertex {
    Vec3 position;
    Vec3 normal;                          // unit length
    Vec4 tangent;                         // xyz unit length, w = +-1 handedness: B = cross(N, T) * w; with Material::sways, x: how much of that
    Vec2 uv;
    uint8_t color[4] = {255, 255, 255, 255};  // sRGB encoded with linear alpha, multiplies the albedo
};
static_assert(sizeof(Vertex) == 52, "Vertex is uploaded to the GPU as is");

struct Submesh {
    uint32_t firstIndex = 0;
    uint32_t indexCount = 0;  // multiple of 3
    uint32_t material = 0;    // index into Scene::materials
    Aabb bounds;              // mesh space; filled by finalize() when left invalid
    // Drawn when the bounds are at least nearDistance and less than drawDistance (0: any) from the eye. A
    // submesh with a nearDistance stands in for another one and adds nothing of its own; see simplify.h.
    float nearDistance = 0, drawDistance = 0;
    uint8_t part = 0;         // 1 to 63: something that can come off, see DynamicInstance::hidden
};

// Up to four joints per vertex. Weights are 0..255 and add up to 255. Same bytes as anim's SkinWeights.
struct VertexSkin {
    uint8_t joints[4] = {};
    uint8_t weights[4] = {255, 0, 0, 0};
};
static_assert(sizeof(VertexSkin) == 8, "VertexSkin is uploaded to the GPU as is");

// Culling works per instance and submesh, so split large level geometry into chunks.
// A flat picture that turns with the viewer: the glow around a lamp, a beam of light.
struct Glow {
    Vec3 from, to;        // the line in its middle; with both the same it faces the viewer and stands upright
    float half = 0;       // from that line to an edge
    Vec2 uv[4];           // left and right of `from` (of the upper edge without a line), then of `to`
    Vec4 color;           // for the screen as it is
    uint32_t material = 0;
};

struct Mesh {
    std::string name;
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<Submesh> submeshes;
    std::vector<VertexSkin> skin;   // empty, or one per vertex: then drawn with a joint palette
    std::vector<Glow> glows;
};
uint32_t findMesh(const Scene& scene, const std::string& name);  // kNone if absent

struct Instance {
    uint32_t mesh = 0;
    Mat4 transform;  // mesh to world; affine
};

// ---- Moving things ----------------------------------------------------------------------------
//
// Everything that moves is passed to the renderer again each frame, in one of these:
//
//     DynamicFrame frame;                            // keep it around to reuse its memory
//     DynamicInstance& e = frame.add(enemyMesh, transform);
//     frame.pose(e, palette.data(), palette.size()); // only for meshes that have a skin
//     frame.add(gunMesh, gunToWorld, DynamicFrame::ViewModel);
//     renderer->draw(view, gpuScene, camera, &frame);
//
// Meshes come from Scene::meshes; they need no Instance. palette[j] takes a vertex from the mesh's bind
// pose to its place for joint j, still in mesh space: animated joint matrix * inverse bind matrix, as three
// rows of four floats. The output of skinningPalette() (engine/anim/pose.h) goes in as it is.
// View models are drawn last with their own field of view, over the world however near that is.
// Their transform is in world space too, so place them with the camera's position and angles.

struct PaletteMatrix {
    float m[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};  // rows
};

constexpr size_t kMostWounds = 8;  // on one body

struct DynamicInstance {
    uint32_t mesh = 0;
    Mat4 transform;           // mesh to world; affine
    Vec4 tint{1, 1, 1, 1};    // linear, multiplies the colour; alpha fades only Blend materials
    uint32_t firstJoint = 0, jointCount = 0;  // in DynamicFrame::joints; 0 joints: bind pose
    bool portrait = false;    // has lamps of its own in the level, if any are near: LightField::portrait
    bool ownLamps = false;    // a thing for which the level's other lamps never count, though they would reach it through a wall
    bool scenery = false;     // nothing that one has to make out in the dark: kLeastLightOfScenery
    float foe = 0;            // somebody one has to see before they shoot. 1: with kLeastLightOfFoe, 0: with kLeastLight
    uint64_t hidden = 0;      // bit n: submeshes of part n are not drawn, armour that came off
    // In DynamicFrame::wounds. What has any leaves gaps there, which its twin with `wounded` set fills, and only those:
    // engine/render/wounds.h. For virtual textures that do not blend; all else is drawn whole by the first of the two.
    uint32_t firstWound = 0, woundCount = 0;
    bool wounded = false;
};

// A flat picture: smoke, dust, blood, fire. With a normal it lies on a surface (a decal), otherwise it faces the
// viewer. Never lit. engine/render/effects.h and engine/render/particles.h make these.
struct Sprite {
    Vec3 position;            // of the middle
    Vec3 normal;              // zero, or unit length
    bool inAir = false;       // with a normal: a leaf or a splinter in the air, seen from both sides, not something on a surface
    Vec3 stretch;             // drawn out along this vector, for sparks and drops, and shadows on the ground
    float size = 1;           // from edge to edge
    float aspect = 1;         // height by width
    float turn = 0;           // radians
    Vec4 color{1, 1, 1, 1};   // linear, times the picture; may be above 1
    float glow = 0;           // 0 covers what is behind, 1 only adds light to it
    uint32_t material = kNone;  // whose albedoTexture to show, or kNone for the pictures that renderers bring
    Vec4 rect{0, 0, 1, 1};    // the part of the picture: x, y, width, height
    bool shadow = false;      // a soft shadow under something; with a normal
    bool encoded = false;     // the colour is meant for the screen as it is, like those of the game's particles
    float soft = 0;           // if its material fades in front of what is solid: over so many units, 0 for the usual
    bool onLens = false;      // right before the eyes: never too large or too near to be drawn
    // For a large one with a normal: a square of points, row by row from its top left, where it lies on uneven ground.
    std::shared_ptr<const std::vector<Vec3>> over;
    uint32_t gaps = 0;        // bit n: the square between those points with number n, in the same order, is not there
};

// ---- The finished picture ----------------------------------------------------------------------

// Changes to the finished picture, as the game's "env" declarations describe them. Applied in this order, to colours
// encoded for the screen; engine/render/look.h has the formulas. The defaults change nothing.
struct Grading {
    float desaturate = 0;                         // 0..1
    Vec3 shadow, midtone, highlight;              // colour balance, -100..100
    Vec3 dodge, burn{1, 1, 1}, multiply{1, 1, 1}, screen;
    float brightness = 1;
};
struct Look {
    float exposure = 1;
    Vec3 fogColor{0.5f, 0.5f, 0.5f};  // screen space
    float fogDensity = 0;             // what is behind it halves every 1 / fogDensity units
    float fogStart = 0, fogEnd = 1e6f;
    float glare = 0.3f;               // around what shines: engine/render/glare.h
    float glareOfParticles = 1;       // how much of the light of particles goes into it
    float glareOfSky = 1;             // and of the light of skies that have a picture for it
    float blendTime = 2.2f;           // seconds, when coming in from another one
    // What surfaces reflect: of Environment::around. While one look goes over to another there are two of them.
    uint32_t around = kNone, aroundBefore = kNone;
    float aroundShare = 1;            // of the first one
    // How far it is sharp, for engine/render/screen.h: up to x all is as blurred as can be, at y nothing is, from z on
    // again all of it. w: how much that is, in halvings of a picture of 720 lines; 0: none.
    Vec4 depthOfField{0, 0, 0, 0};
    float gradedLess = 0;             // what depthOfField blurs is graded less, by this times how much it is blurred
    Grading grading;
};

// ---- In front of everything ----------------------------------------------------------------------
//
// What happens to the picture as a whole, or lies on the glass before the eye: blood, drops of water, the marks of a
// hit. engine/render/screen.h has the formulas. It costs a renderer another pass, but only while there is something.

struct ScreenPicture {
    enum class Kind : uint8_t {
        Plain,   // the texture times the colour
        Border,  // a quarter of a frame, mirrored to all four corners; comes in from the edges with more `strength`
        Ring,    // alpha of the texture, coloured by `other`
        Spike,   // the same with its blue channel, turned a quarter, growing with `strength`
        Edge,    // green channel of the texture shows a part of the border in `other`
        Splat,   // a thick liquid: bends what is behind (red, green), lets it through where blue is high, shines by alpha
        Water,   // only bends what is behind, as far as alpha says
    } kind = Kind::Plain;
    uint32_t texture = kNone, other = kNone;  // of Scene::textures; without them it is not drawn
    Vec2 at{0.5f, 0.5f};     // of the middle: 0, 0 is the upper left corner, 1, 1 the lower right one
    Vec2 half;               // from the middle to the edges, in heights of the screen; 0, 0: all of the screen
    Vec2 shift;              // moves it before it is turned, in heights of the screen; y goes down
    float turn = 0;          // radians, clockwise
    Vec4 rect{0, 0, 1, 1};   // the part of the texture: x, y, width, height
    Vec3 color{1, 1, 1};     // as it goes to the screen
    float strength = 1;      // 0 to 1
    float bend = 0;          // Splat and Water: how far at most, in widths of the screen
};

struct ScreenEffects {
    std::vector<ScreenPicture> pictures;  // in this order
    float blur = 0;              // mip level of the picture that is shown
    float drained = 0;           // 0 to 1: how much of the colour is gone
    Vec2 doubleVision;           // how far the two pictures are to each side, in widths and heights
    float radialReach = 0;       // streaks towards radialAt: how much of the way they are long
    float radialShare = 0;       // how much of them there is where it is bright
    Vec2 radialAt{0.5f, 0.5f};
    Look look;                   // instead of the level's
    float lookShare = 0;         // as far as this says

    bool active() const { return !pictures.empty() || blur > 0.01f || drained > 0.01f || doubleVision.x != 0 || doubleVision.y != 0 || (radialReach > 0 && radialShare > 0); }
    void clear() { pictures.clear(), blur = drained = radialReach = radialShare = lookShare = 0, doubleVision = {}; }
};

// What a texture of the scene shows now instead of what it was loaded with: a film on a screen. RGBA, as large as the
// texture, which is RGBA8, with all of its mip levels one after the other. It stays until there is another one.
struct MovingPicture {
    uint32_t texture = kNone;
    uint64_t stamp = 0;  // of the pixels: a renderer copies them once
    std::shared_ptr<const std::vector<uint8_t>> pixels;
};
// Whether it fits.
bool usable(const MovingPicture& p, const std::vector<Texture>& textures);
// Something in the air that bends what is seen behind it. No renderer draws these: showBends() in engine/render/screen.h
// makes a ScreenPicture of each.
struct AirBend {
    Vec3 position;
    Vec3 normal;            // zero: it faces the eye
    float size = 1, aspect = 1, turn = 0;
    Vec4 rect{0, 0, 1, 1};
    uint32_t texture = kNone;
    float strength = 1, bend = 0;  // 0 to 1
};
// Light around a place for a moment, as of a shot, on what stands there: a round ThrownLight.
struct Shine {
    Vec3 at;
    float radius = 0;
    Vec3 color;             // screen space
    uint32_t picture = kNone;  // Scene::roundLight
};
constexpr size_t kMostRings = 8;  // on water, in one picture

struct DynamicFrame {
    enum Layer { World, ViewModel };
    std::vector<DynamicInstance> world, viewModel;
    std::vector<Sprite> sprites;  // decals are drawn in this order, the others far to near
    std::vector<AirBend> bends;
    std::vector<Vec4> rings;      // on water, that run outwards: x, y, radius, how steep. At most kMostRings
    std::vector<PaletteMatrix> joints;
    std::vector<Vec4> wounds;     // middle, in the space of the mesh as it is stored, and radius
    std::vector<uint8_t> areasThere;  // for each of Environment::areas; empty: as when the level begins
    std::vector<uint8_t> lightsThere; // the same for each of Scene::thrown
    std::vector<Shine> shines;
    float viewModelFovY = radians(55);
    float viewModelNear = 0;  // 0: a quarter of the camera's
    ScreenEffects screen;
    std::vector<MovingPicture> pictures;  // of each texture one at most; all of them each time

    void clear() { pictures.clear(), bends.clear(), world.clear(), viewModel.clear(), sprites.clear(), rings.clear(), joints.clear(), wounds.clear(), areasThere.clear(), lightsThere.clear(), shines.clear(), screen.clear(); }
    // The reference is valid until the next add.
    DynamicInstance& add(uint32_t mesh, const Mat4& transform, Layer layer = World) {
        std::vector<DynamicInstance>& list = layer == ViewModel ? viewModel : world;
        list.emplace_back();
        list.back().mesh = mesh, list.back().transform = transform;
        return list.back();
    }
    template <class Matrix>  // any type that holds just those 12 floats
    void pose(DynamicInstance& i, const Matrix* palette, size_t count) {
        static_assert(sizeof(Matrix) == sizeof(PaletteMatrix), "a palette entry is three rows of four floats");
        i.firstJoint = uint32_t(joints.size()), i.jointCount = uint32_t(count);
        joints.resize(joints.size() + count);
        if (count) std::memcpy(static_cast<void*>(joints.data() + i.firstJoint), palette, count * sizeof(PaletteMatrix));
    }
};

// Something placed in the level that the game may move, so that it is not among Scene::instances. The
// game draws it with a DynamicInstance.
struct SceneObject {
    std::string name;  // of the entity
    uint32_t mesh = 0;
    Mat4 transform;    // where it starts
    Vec4 tint{1, 1, 1, 1};
    Vec3 flip{1, 1, 1};  // -1 along the axes that are mirrored
};

// ---- Textures -------------------------------------------------------------------------------

enum class TextureFormat : uint8_t {
    RGBA8,  // 4 bytes per pixel, R first
    BC1,    // DXT1, 8 bytes per 4x4 block, optional 1-bit alpha
    BC2,    // DXT3, 16 bytes per block
    BC3,    // DXT5, 16 bytes per block
    BC4,    // one channel, 8 bytes per block; read as (r, r, r, 1)
    BC5,    // two channels, 16 bytes per block; read as (r, g, 0, 1)
    ETC2,   // RGB, 8 bytes per block
    ETC2A,  // RGB with alpha, 16 bytes per block: EAC alpha, then colour
};
// The compressed colour formats a GPU can sample. iPhones before the A17 have no BC.
enum class BlockFormats : uint8_t { None, BC, ETC2 };
bool isSupported(TextureFormat f, BlockFormats formats);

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
// Very large textures of which only the pages near the viewer are in memory. A renderer keeps a fixed
// number of pages (Scene::virtualPoolBytes) and swaps them on worker threads as the viewer moves; see
// engine/render/page_streamer.h.

struct VirtualTextureInfo {
    uint32_t widthPages = 0;  // at level 0: a power of two, up to 2048; the texture is square
    uint32_t levels = 1;      // each level halves the page count. 1 + log2(widthPages), down to one page
    uint32_t pageSize = 128;  // texels along a side, borders included; a multiple of 4
    uint32_t border = 4;      // texels of border on each side
    uint32_t mips = 1;        // levels in the texture that readPage returns; 2 give smooth transitions
    TextureFormat format = TextureFormat::RGBA8;
    bool srgb = true;
    // With every page comes a second picture, kShinePart times narrower, its border too, with as many levels: how the surface
    // reflects. Red and green: where it leans along u and v, blue: how sharp it reflects, alpha: how much.
    bool shines = false;
    TextureFormat shineFormat = TextureFormat::RGBA8;
};
constexpr uint32_t kShinePart = 4;

class VirtualTextureSource {
public:
    virtual ~VirtualTextureSource() = default;
    virtual VirtualTextureInfo info() const = 0;
    // Fills `out` with a pageSize x pageSize texture as info() describes it. Returns false for a page
    // that does not exist; the coarser one is shown there. Called from worker threads, several at once.
    virtual bool readPage(uint32_t level, uint32_t x, uint32_t y, Texture& out) = 0;
    // With the second picture, for sources that have one.
    virtual bool readPage(uint32_t level, uint32_t x, uint32_t y, Texture& out, Texture&) { return readPage(level, x, y, out); }
};

// ---- Materials ------------------------------------------------------------------------------

enum class AlphaMode : uint8_t { Opaque, Mask, Blend };
// Whether a surface shines, so that there is glare around it (engine/render/glare.h). Blend only. Sky: what is seen of it
// is another surface, this one is only its light for the glare.
enum class Glare : uint8_t { None, Light, Particle, Sky };

// What of a material changes with the time: signs that scroll, lamps that blink, clouds.
class PictureUse;  // engine/render/cutout.h

struct MaterialMotion {
    Motion across, down;  // the fourth number of each is added to the texture coordinate
    Motion color;         // screen space, instead of Material::baseColor
    bool colored = false;
    bool hops = false;    // see hops(): one of the first two does
};

struct Material {
    std::string name;
    uint32_t albedoTexture = kNone;  // index into Scene::textures
    Vec4 baseColor{1, 1, 1, 1};      // linear; multiplies the texture, or is the colour without one
    AlphaMode alphaMode = AlphaMode::Opaque;
    float alphaCutoff = 0.5f;        // Mask only
    bool softEdge = false;           // Mask only: instead of the cutoff, alpha is the share of a pixel that is covered
    float sways = 0;                 // plants: the wind moves them by so many units at most; see swayNow() in engine/render/effects.h
    float reaches = 0;               // Mask only, plants: the vertex colour's alpha says how far one is seen, 1 is so many units; see reachLeft(). 0: any distance
    bool twoSided = false;
    bool unlit = false;              // lighting is already baked into the albedo or vertex colours
    bool litByVertex = false;        // with unlit: the vertex colour is the light, times kBakedScale (light_field.h)
    float glow = 0;                  // Blend only: 0 covers what is behind, 1 only adds light to it
    float bends = 0;                 // Blend only, of particles: shows nothing itself but bends what is behind so much; see DynamicFrame::bends
    float nearFade = 0;              // Blend only: thinner the nearer it is, all of it from 1 / nearFade units on; 0: never
    float softDepth = 0;             // Blend only: fades out on the last units in front of what is solid; 0: never
    bool edgeFade = false;           // Blend only: thinner the more it is seen from the side, and nothing from behind
    bool filter = false;             // Blend only: multiplies what is behind with its colour, as far as its alpha says
    Glare glare = Glare::None;
    bool sky = false;                // neither fog nor the light around it changes it; behind all other Blend surfaces
    std::shared_ptr<const MaterialMotion> motion;  // of albedoTexture and baseColor; may be null
    std::shared_ptr<const PictureUse> use;         // Blend only: where albedoTexture shows anything; may be null

    uint32_t virtualTexture = kNone;  // index into Scene::virtualTextures; replaces albedoTexture
    bool reflects = false;            // what is around it, as the second picture of the pages says: engine/render/shine.h
    // With `reflects`, seen from the side: its colour and how much it reflects go over to these. grazing.w: from which
    // cosine of the angle to the eye on, all of it at 0; 0: never.
    Vec4 grazing{0, 0, 0, 0};
    Vec3 grazingShine;
    Vec4 mirror{0, 0, 0, 0};          // Blend only, no virtual texture: so much of what is around it is added, linear; w: 1 times the picture as well
    Vec4 virtualRect{0, 0, 1, 1};     // mesh uv * zw + xy = position in the whole texture, clamped to 0..1

    // A water surface when above 0: the length of its longer ripples in world units. Its albedoTexture, if it has one,
    // is seen three times over the mesh, as waterWaves says: slopes in red and green, foam in blue and how bright that is in alpha. baseColor is what is seen looking straight down, `reflection` what a flat view shows.
    // Its vertex colours are masks: red where it churns, green where there is foam, alpha where there is any.
    float water = 0;
    Vec3 reflection{0.3f, 0.35f, 0.4f};
    std::string waterShows;           // the picture of its surroundings that this water reflects, if it has its own
    uint32_t waterAround = kNone;     // the same in Environment::around; without it `reflection` is all it shows
    // Large waves, small ones, foam: repeats along the two sides of the mesh, and how many drift by in a second.
    Vec4 waterWaves[3] = {{0.05f, 0.05f, -0.025f, -0.002f}, {0.07f, 0.07f, 0.03f, -0.009f}, {1, 1, 0.05f, -0.01f}};
    int waterRough = 3;               // how blurred: see lookAround()

    bool mirrors() const { return mirror.x > 0 || mirror.y > 0 || mirror.z > 0; }
};

// ---- Scene ----------------------------------------------------------------------------------

// A box, turned any way, in which the picture looks different.
struct LookArea {
    Vec3 center;
    Vec3 axis[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};  // unit length, at right angles
    Vec3 extent;                                       // half of each side
    Look look;
    std::vector<std::string> layers;  // of the level; it is only there while one of them is. Empty: always
    bool there = true;                // when the level begins
    bool contains(Vec3 p) const {
        const Vec3 d = p - center;
        for (int i = 0; i < 3; ++i)
            if (!(std::fabs(dot(d, axis[i])) <= extent[i])) return false;
        return true;
    }
};

// What can be seen all around a place, for reflections: a cube of six pictures, +x -x +y -y +z -z, as graphics hardware
// has them. Screen space, four bytes per texel. Each level is half as wide as the one before and more blurred.
struct Surroundings {
    std::string name;
    uint32_t size = 0, mips = 0;
    uint32_t first = 0;         // the level that the game would call this one
    std::vector<uint8_t> rgba;  // level by level, six faces in each
    size_t offset(uint32_t level, uint32_t face) const;
};

struct Environment {
    Vec3 skyColor{0.35f, 0.50f, 0.70f};      // linear, background
    // Light on what is not `unlit`, unless Scene::light says more. Factors on screen colours.
    Vec3 sunDirection{-0.4f, -0.3f, -0.85f};  // the way the light travels
    Vec3 sunColor{0.55f, 0.52f, 0.45f};
    Vec3 ambientUp{0.62f, 0.66f, 0.70f};     // light on surfaces facing up
    Vec3 ambientDown{0.46f, 0.44f, 0.41f};   // light on surfaces facing down
    Look look;                               // outside of all areas
    std::vector<LookArea> areas;             // the smallest one around the eye counts
    std::vector<Surroundings> around;        // see Look::around
};

// Throws a picture on what stands in its box, on top of the baked light: engine/render/thrown.h.
struct ThrownLight {
    std::string name;                         // of the level's entity
    Vec3 center;
    Vec3 axis[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};  // unit length, at right angles; across and up in the picture, and through it
    Vec3 extent{1, 1, 1};                     // half of each side
    uint32_t picture = kNone, falloff = kNone;  // of Scene::textures; the second one along the third axis. kNone: white
    Motion color{Vec4{1, 1, 1, 1}};           // screen space
    Motion turn;                              // of the picture, degrees
    bool shades = false;                      // takes light away
    bool fogged = true;
    bool there = true;                        // when the level begins
};

class LightField;  // engine/scene/light_field.h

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
    size_t virtualPoolBytes = size_t(96) << 20;  // memory for pages of virtual textures
    // Files the level asks for and that are not there, or no good: "virtualtextures/x.pages". What they would
    // have covered is drawn in one plain colour.
    std::vector<std::string> missingFiles;
    std::string loadTimes;  // for the log: what of the loading took how long
    std::vector<Instance> instances;    // never move
    std::vector<SceneObject> objects;   // may move; not drawn by themselves
    std::vector<ThrownLight> thrown;
    uint32_t roundLight = kNone;        // of `textures`, for Shine
    Environment environment;
    std::shared_ptr<const LightField> light;  // the light at any place, for what moves; may be null
    SpawnPoint spawn;
    CollisionMesh collision;  // empty: the camera flies instead of walking
};

// Fills submesh bounds that were left invalid. Safe on scenes that do not validate.
void finalize(Scene& scene);
void finalize(Mesh& mesh);  // one of them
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
