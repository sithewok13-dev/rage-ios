// Readers for id Tech 5 render models as found in RAGE: static (.bmodel) and skinned
// (.bmd6model).
//
// Static models:
// The file is big-endian apart from string lengths. A model is a list of surfaces; each
// surface has one material, one vertex buffer and one 16-bit index buffer. There is a single
// set of texture coordinates. On world surfaces (material names ending in ".decl") those
// coordinates address the level's virtual texture directly, 0..1 over the whole of it.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace rage {

// Unpacked vertex, 32 bytes. Directions are stored as byte = (component * 0.5 + 0.5) * 255.
struct ModelVertex {
    float position[3];
    float st[2];
    uint8_t normal[4];   // xyz; w is an unidentified value on level geometry, otherwise 0
    uint8_t tangent[4];  // xyz, towards +s; bitangent = cross(normal, tangent) * (w ? 1 : -1), towards +t
    uint8_t color[4];
};
static_assert(sizeof(ModelVertex) == 32, "ModelVertex must stay tightly packed");

inline float unpackDirection(uint8_t b) { return float(b) * (2.0f / 255.0f) - 1.0f; }

// Bits of ModelSurface::format, exactly as stored in the file.
enum ModelVertexFormat : uint32_t {
    kModelHasPosition = 0x001,
    kModelHasSt = 0x002,
    kModelHasNormal = 0x004,
    kModelHasColor = 0x008,
    kModelHasTangent = 0x010,
    kModelShortPosition = 0x020,  // 4 x int16, scaled and offset; otherwise 3 x float
    kModelShortSt = 0x040,        // 2 x int16, scaled and offset; otherwise 2 x float
    kModelTriangleStrips = 0x200, // strips with 0xffff restarts; otherwise a triangle list
};

struct ModelSurface {
    std::string material;
    int32_t group = 0;    // stored value, meaning not established (0, -1 or a small number)
    uint32_t format = 0;  // attributes the file did not have are zero (colour: white)
    float boundsMin[3] = {};  // recomputed if the file only has the "empty" placeholder
    float boundsMax[3] = {};
    std::vector<ModelVertex> vertices;
    // Always a plain triangle list wound counter-clockwise seen from the front (the file itself
    // winds clockwise and mostly uses strips). Degenerate triangles are dropped.
    std::vector<uint16_t> indices;
    // Triangles in the file's second index range start here (== indices.size() if there are
    // none). They are small trim, pipes, bands and floor decals, so the range looks meant to be
    // skipped at a distance; drawing the whole of `indices` draws the complete surface.
    uint32_t secondRangeStart = 0;
    bool masks = false;  // the colours are those of a WaterModel
};

// Which source material a range of vertices came from, for surfaces that were merged.
struct ModelSourceMaterial {
    std::string material;
    uint32_t surface = 0;
    uint32_t firstVertex = 0;
    uint32_t lastVertex = 0;  // inclusive; 0xffffffff when the range is empty. Not range-checked.
};

struct Model {
    uint32_t version = 0;    // 0x18, or 0x17 for a few old files
    uint32_t timestamp = 0;  // source file time (Unix), 0 for models cut from a level
    std::vector<ModelSurface> surfaces;  // may be empty: many level areas hold nothing
    std::vector<ModelSourceMaterial> sources;
};

// Returns false and sets `error` (if given) on malformed or truncated data; never reads out of
// range. `out` is unspecified after a failure.
bool parseBModel(const uint8_t* data, size_t size, Model& out, std::string* error = nullptr);

// A model that has come apart (.dmodel, entries of the type "discreteAnimation"): empty cases, splinters, gibs.
struct BrokenModel {
    struct Piece {
        float placement[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};  // row-major 3x4: where it belongs in the whole
        std::vector<float> corners;  // of its hull, x y z each, about its own middle
    };
    std::vector<Piece> pieces;
    Model model;                   // one surface; every vertex is relative to the piece that it belongs to
    std::vector<uint8_t> pieceOf;  // by vertex
};
// Same contract as parseBModel.
bool parseDModel(const uint8_t* data, size_t size, BrokenModel& out, std::string* error = nullptr);
// A model of one of its pieces alone, about its own middle. Without surfaces if there is no such piece.
Model onePiece(const BrokenModel& whole, size_t piece);
// All of it, as it was before it came apart.
Model allPieces(const BrokenModel& whole);

// The surface of dynamic water (.wmodel): a grid, laid out in squares of 16 by 16 corners. Its colours are masks:
// red where it churns, green where there is foam, alpha where there is water at all.
struct WaterModel {
    Model model;  // one surface; triangles without any water are left out
    float spacing = 0, damping = 0, speed = 0;  // units between corners; the others as in the entity
};
// Same contract as parseBModel.
bool parseWModel(const uint8_t* data, size_t size, WaterModel& out, std::string* error = nullptr);

struct SkinnedJoint {
    std::string name;
    int32_t parent = -1;  // always less than the joint's own index
    float rotation[4] = {0, 0, 0, 1};  // x y z w, relative to the parent, in the bind pose
    float translation[3] = {};
    float scale[3] = {1, 1, 1};
    float inverseBind[12] = {};  // row-major 3x4: model space to joint space
};

struct SkinnedVertex {
    ModelVertex base;     // position and directions are in model space, already in the bind pose
    uint16_t joints[4];   // indices into SkinnedModel::joints
    float weights[4];     // sum to 1
};

struct SkinnedSurface {
    std::string name;
    std::string material;
    bool flag = true;  // stored value, meaning not established
    float boundsMin[3] = {};
    float boundsMax[3] = {};
    std::vector<SkinnedVertex> vertices;
    std::vector<uint16_t> indices;  // counter-clockwise triangle list
    // Four extra bytes per vertex, only on some vehicle surfaces; meaning not established.
    std::vector<uint8_t> extra;
};

struct SkinnedModel {
    uint32_t timestamp = 0;
    float boundsMin[3] = {};
    float boundsMax[3] = {};
    std::vector<SkinnedJoint> joints;
    std::vector<SkinnedSurface> surfaces;
    std::vector<ModelSourceMaterial> sources;
};

// Same contract as parseBModel.
bool parseBMd6Model(const uint8_t* data, size_t size, SkinnedModel& out, std::string* error = nullptr);

}  // namespace rage
