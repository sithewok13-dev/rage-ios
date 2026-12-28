// Reader for id Tech 5 material and renderProg decls (plain text), and the rules that tell which
// texture data a surface uses.
//
// Three kinds of surface matter:
//  - Unique: level geometry and terrain. The decl names a page file ("landPageFile"); the model's
//    texture coordinates address that whole virtual texture directly, 0..1.
//  - Vmtr: props, characters, weapons, most GUI pictures. They live in one shared page file, _vmtr,
//    and "virtualMapping" gives the material's rectangle in it.
//  - Images: glass, glows, particles, decals, water, sky. They use ordinary .bimage files.
// Everything else (collision, triggers, editor-only) draws nothing.
#pragma once
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "engine/core/math.h"

namespace rage {

enum class BlendFactor : uint8_t {
    Zero, One, SrcColor, OneMinusSrcColor, DstColor, OneMinusDstColor,
    SrcAlpha, OneMinusSrcAlpha, DstAlpha, OneMinusDstAlpha,
};
enum class DepthFunc : uint8_t { LessEqual, Equal, Greater, Always };
enum class CullMode : uint8_t { Back, Front, None };

struct RenderState {
    bool blend = false;
    BlendFactor src = BlendFactor::One;
    BlendFactor dst = BlendFactor::Zero;
    DepthFunc depthFunc = DepthFunc::LessEqual;
    CullMode cull = CullMode::Back;
    // The decl keywords "depthmask", "colormask" and "alphamask" switch these writes OFF.
    bool depthWrite = true;
    bool colorWrite = true;
    bool alphaWrite = true;
    bool alphaToCoverage = false;
    bool polygonOffset = false;
};

struct RenderProg {
    std::string name;
    std::string inherit;
    RenderState state;
    bool hasState = false;
    bool hasFragment = false;
    std::string stageSort;               // lower case: sortcoverage, sorttrans, sortemit, ...
    bool hasVertex = false;
    int spriteType = 0;                  // "autospritetype": 1 faces the viewer, 2 turns around its longer axis
    bool clips = false;                  // the fragment program discards pixels
    bool nearFades = false;              // thinner close to the eye: "particlefade"
    bool soft = false;                   // thinner close to what is behind it: "alphascale"
    std::vector<std::string> samplers;   // lower-case image parameters read, e.g. "transmap"
};

bool parseRenderProg(const std::string& name, const std::string& text, RenderProg& out,
                     std::string* error = nullptr);

class RenderProgSet {
public:
    void add(RenderProg prog);
    size_t size() const { return progs_.size(); }
    // Fills in what the program takes from its parents. Names are case-insensitive.
    bool resolve(const std::string& name, RenderProg& out) const;

private:
    std::map<std::string, RenderProg> progs_;
};

enum class MaterialKind {
    Nothing,     // not drawn in the game
    Unique,      // <pageFile>.pages, model coordinates used as they are
    Vmtr,        // _vmtr.pages through virtualMapping
    VmtrByPart,  // "generic...vmtr" batches: each vertex range names the material whose mapping applies
    Images,      // ordinary images only
};

// A mode simple enough for any renderer.
enum class SurfaceBlend {
    Opaque,
    Alpha,          // src alpha, 1 - src alpha
    Premultiplied,  // one, 1 - src alpha
    Add,            // one, one
    AddAlpha,       // src alpha, one
    Multiply,       // dst colour, zero
    MultiplyAlpha,  // dst colour, 1 - src alpha
    InverseMultiply,// zero, 1 - src colour
    Stain,          // of blood: the picture multiplies what is below, and is white where there is none
    Other,
};

struct VirtualMapping {
    float scaleS = 1, scaleT = 1, biasS = 0, biasT = 0;
    // Texture coordinates as the model has them to virtual texture coordinates.
    // clamp suits GUI pictures; everything else repeats.
    void apply(float s, float t, float& vs, float& vt, bool clamp = false) const;
};

struct MaterialPart {
    std::string material;  // source material merged into this one
    int x = 0, y = 0, width = 0, height = 0;
};

struct MaterialDecl {
    std::string name;
    MaterialKind kind = MaterialKind::Nothing;
    std::string pageFile;     // Unique: "wellspring"; Vmtr: "_vmtr". Without folder or extension.
    int landDimensions = 0;   // Unique: page file width in units of 8 pages
    int landDiffuseOnly = 0;  // 0 diffuse + specular + bump, 1 or 2 diffuse only
    bool hasVirtualMapping = false;
    VirtualMapping mapping;
    bool alphaTest = false;   // Unique and Vmtr: discard where specular page alpha < 0.5
    bool twoSided = false;    // as far as the decl alone tells; also see surfaceState
    std::string surfaceType;

    // Program slots, lower case: "stageprogram", "ambientprogram", "addprogram", "blendprogram",
    // "depthfillprogram", "shadowprogram", "interactionprogram", "virtualpageprogram".
    std::vector<std::pair<std::string, std::string>> programs;
    // Images the shaders sample at run time, slot to normalised name (see normalizeImageName).
    // Names starting with '_' are made by the engine: _white, _default, _transsortimageatlas...
    std::vector<std::pair<std::string, std::string>> images;
    // Every line as key (lower case) and value. Values may be numbers, { vectors } or expressions
    // over time and tables, such as "time * temp2".
    std::vector<std::pair<std::string, std::string>> params;

    // Characters and vehicles with merged skins: the parts and where they sit, in pixels.
    int partsWidth = 0, partsHeight = 0;
    std::vector<MaterialPart> parts;

    const std::string* param(const std::string& key) const;    // last one wins
    const std::string* program(const std::string& slot) const;
    const std::string* image(const std::string& slot) const;
    // Reads a constant: one number (repeated) or a { vector }. False for expressions.
    bool constant(const std::string& key, float out[4]) const;
    // The picture to show when a renderer supports one image per surface, or null.
    const std::string* mainImage() const;
};

bool parseMaterial(const std::string& name, const std::string& text, MaterialDecl& out,
                   std::string* error = nullptr);

// The state of the material's visible pass. Unique and Vmtr base passes come back opaque.
struct SurfaceState {
    SurfaceBlend blend = SurfaceBlend::Opaque;
    RenderState state;
    bool alphaTest = false;
    std::string program;
    // See the fields of the same names in scene.h's Material.
    float nearFade = 0, softDepth = 0;
    bool edgeFade = false;
    int spriteType = 0;  // RenderProg::spriteType
};
SurfaceState surfaceState(const MaterialDecl& material, const RenderProgSet& progs);
SurfaceBlend classifyBlend(const RenderState& state);

// Virtual texture geometry. Pages are 128x128 with a 4 pixel border, so 120 new pixels each.
constexpr int kPageSize = 128, kPageBorder = 4, kPagePayload = kPageSize - 2 * kPageBorder;
struct PageAddress {
    int level = 0;       // 0 is the finest
    int x = 0, y = 0;    // page in that level
    float px = 0, py = 0;  // pixel in the 128x128 page, border included
};
// pagesWide is the page file's width in pages at level 0: landDimensions * 8, or 512 for _vmtr.
bool locatePage(float vs, float vt, int pagesWide, int level, PageAddress& out);

// Material::waterWaves of water. What it does not say stays as it is.
void readWaterWaves(const MaterialDecl& decl, Vec4 waves[3]);

}  // namespace rage
