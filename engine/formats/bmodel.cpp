#include "bmodel.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace rage {
namespace {

constexpr uint32_t kMagicLow = 0x4c4d42;  // "LMB", preceded by the version byte
constexpr uint32_t kMaxName = 1024;

class Reader {
public:
    Reader(const uint8_t* data, size_t size) : p_(data), left_(size) {}
    size_t left() const { return left_; }
    bool ok() const { return ok_; }

    // Null once anything has run past the end.
    const uint8_t* take(uint64_t n) {
        if (!ok_ || n > left_) {
            ok_ = false;
            return nullptr;
        }
        const uint8_t* r = p_;
        p_ += size_t(n);
        left_ -= size_t(n);
        return r;
    }
    uint8_t u8() {
        const uint8_t* b = take(1);
        return b ? *b : 0;
    }
    uint32_t u32() {
        const uint8_t* b = take(4);
        return b ? be32(b) : 0;
    }
    void floats(float* out, int n) {
        for (int i = 0; i < n; ++i) {
            uint32_t v = u32();
            std::memcpy(&out[i], &v, 4);
        }
    }
    std::string str() {
        const uint8_t* b = take(4);
        if (!b) return {};
        uint32_t n = uint32_t(b[0]) | uint32_t(b[1]) << 8 | uint32_t(b[2]) << 16 | uint32_t(b[3]) << 24;
        if (n > kMaxName) {
            ok_ = false;
            return {};
        }
        const uint8_t* s = take(n);
        return s ? std::string(reinterpret_cast<const char*>(s), n) : std::string();
    }

    static uint32_t be32(const uint8_t* b) {
        return uint32_t(b[0]) << 24 | uint32_t(b[1]) << 16 | uint32_t(b[2]) << 8 | b[3];
    }
    static uint16_t be16(const uint8_t* b) { return uint16_t(b[0] << 8 | b[1]); }
    static float bef(const uint8_t* b) {
        uint32_t v = be32(b);
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }

private:
    const uint8_t* p_;
    size_t left_;
    bool ok_ = true;
};

bool fail(std::string* error, const char* what) {
    if (error) *error = what;
    return false;
}

bool allFinite(const float* f, int n) {
    for (int i = 0; i < n; ++i)
        if (!std::isfinite(f[i])) return false;
    return true;
}

// Takes the file's clockwise triangle and stores it counter-clockwise.
void addTriangle(std::vector<uint16_t>& out, uint16_t a, uint16_t b, uint16_t c) {
    if (a == b || b == c || a == c) return;
    out.push_back(a);
    out.push_back(c);
    out.push_back(b);
}

// Appends file indices [begin, end) as a triangle list. False if an index is out of range.
bool appendTriangles(const uint8_t* raw, size_t begin, size_t end, bool strips, size_t numVerts,
                     std::vector<uint16_t>& out) {
    if (!strips) {
        for (size_t i = begin; i < end; ++i)
            if (Reader::be16(raw + i * 2) >= numVerts) return false;
        for (size_t i = begin; i + 2 < end; i += 3)
            addTriangle(out, Reader::be16(raw + i * 2), Reader::be16(raw + i * 2 + 2),
                        Reader::be16(raw + i * 2 + 4));
        return true;
    }
    uint16_t a = 0, b = 0;
    size_t run = 0;  // indices since the last restart
    for (size_t i = begin; i < end; ++i) {
        uint16_t c = Reader::be16(raw + i * 2);
        if (c == 0xffff) {
            run = 0;
            continue;
        }
        if (c >= numVerts) return false;
        if (run >= 2) {
            if (run & 1)
                addTriangle(out, b, a, c);
            else
                addTriangle(out, a, b, c);
        }
        a = b;
        b = c;
        ++run;
    }
    return true;
}

bool parseSurface(Reader& r, uint32_t version, ModelSurface& s, std::string* error) {
    s.material = r.str();
    s.group = int32_t(r.u32());
    const uint32_t numVerts = r.u32();
    const uint32_t numIndices = r.u32();

    float scale[3] = {1, 1, 1}, offset[3] = {0, 0, 0};
    float stScale[2] = {1, 1}, stOffset[2] = {0, 0};
    if (version >= 0x18) {
        s.format = r.u32();
        r.floats(scale, 3);
        r.floats(offset, 3);
        r.floats(stScale, 2);
        r.floats(stOffset, 2);
    } else {
        s.format = kModelHasPosition | kModelHasSt | kModelHasNormal | kModelHasColor | kModelHasTangent;
    }
    if (!r.ok()) return fail(error, "truncated surface header");
    if (s.format & ~0x27fu) return fail(error, "unknown vertex format");
    if (!(s.format & kModelHasPosition)) return fail(error, "surface without positions");
    if (!allFinite(scale, 3) || !allFinite(offset, 3) || !allFinite(stScale, 2) || !allFinite(stOffset, 2))
        return fail(error, "bad vertex scale");

    const bool shortPos = s.format & kModelShortPosition, shortSt = s.format & kModelShortSt;
    size_t stride = shortPos ? 8 : 12;
    if (s.format & kModelHasSt) stride += shortSt ? 4 : 8;
    if (s.format & kModelHasNormal) stride += 4;
    if (s.format & kModelHasTangent) stride += 4;
    if (s.format & kModelHasColor) stride += 4;

    // Take the raw bytes before allocating, so a corrupt count cannot ask for absurd memory.
    const uint8_t* v = r.take(uint64_t(numVerts) * stride);
    const uint8_t* raw = r.take(uint64_t(numIndices) * 2);
    r.floats(s.boundsMin, 3);
    r.floats(s.boundsMax, 3);
    const uint32_t split = r.u32();
    const uint32_t end = r.u32();
    if (!r.ok()) return fail(error, "truncated surface data");
    if (end != (version << 24 | kMagicLow)) return fail(error, "surface end marker missing");
    if (split > numIndices) return fail(error, "index split out of range");

    s.vertices.resize(numVerts);
    for (ModelVertex& o : s.vertices) {
        if (shortPos) {
            for (int k = 0; k < 3; ++k)
                o.position[k] = float(int16_t(Reader::be16(v + k * 2))) * scale[k] + offset[k];
            v += 8;  // the fourth value is always 0x0100
        } else {
            for (int k = 0; k < 3; ++k) o.position[k] = Reader::bef(v + k * 4) * scale[k] + offset[k];
            v += 12;
        }
        if (!allFinite(o.position, 3)) return fail(error, "bad vertex position");
        o.st[0] = o.st[1] = 0;
        if (s.format & kModelHasSt) {
            for (int k = 0; k < 2; ++k) {
                float t = shortSt ? float(int16_t(Reader::be16(v + k * 2))) : Reader::bef(v + k * 4);
                o.st[k] = t * stScale[k] + stOffset[k];
            }
            v += shortSt ? 4 : 8;
        }
        std::memset(o.normal, 0, 4);
        std::memset(o.tangent, 0, 4);
        std::memset(o.color, 255, 4);
        if (s.format & kModelHasNormal) {
            std::memcpy(o.normal, v, 4);
            v += 4;
        }
        if (s.format & kModelHasTangent) {
            std::memcpy(o.tangent, v, 4);
            v += 4;
        }
        if (s.format & kModelHasColor) {
            std::memcpy(o.color, v, 4);
            v += 4;
        }
    }

    // Float-position models do not use the split (0, or everything in one old file): one range.
    const bool strips = s.format & kModelTriangleStrips;
    const size_t first = shortPos ? split : numIndices;
    if (!appendTriangles(raw, 0, first, strips, numVerts, s.indices)) return fail(error, "index out of range");
    s.secondRangeStart = uint32_t(s.indices.size());
    if (!appendTriangles(raw, first, numIndices, strips, numVerts, s.indices))
        return fail(error, "index out of range");

    // Occlusion models keep the inverted "nothing added yet" bounds (min 1e30, max -1e30).
    if (!(s.boundsMin[0] <= s.boundsMax[0]) && !s.vertices.empty()) {
        for (int k = 0; k < 3; ++k) s.boundsMin[k] = s.boundsMax[k] = s.vertices[0].position[k];
        for (const ModelVertex& o : s.vertices)
            for (int k = 0; k < 3; ++k) {
                s.boundsMin[k] = std::fmin(s.boundsMin[k], o.position[k]);
                s.boundsMax[k] = std::fmax(s.boundsMax[k], o.position[k]);
            }
    }
    return true;
}

bool parseSources(Reader& r, std::vector<ModelSourceMaterial>& out, std::string* error) {
    const uint32_t n = r.u32();
    if (!r.ok() || n > r.left() / 16) return fail(error, "bad source material count");
    out.resize(n);
    for (ModelSourceMaterial& m : out) {
        m.material = r.str();
        m.surface = r.u32();
        m.firstVertex = r.u32();
        m.lastVertex = r.u32();
    }
    return r.ok() || fail(error, "truncated source materials");
}

// The skeleton is one memory image with a header of 24 uint16: size, joint count, 0, name
// checksum, then offsets of the arrays. Arrays are padded to a multiple of 8 joints.
bool parseSkeleton(Reader& r, std::vector<SkinnedJoint>& joints, std::vector<uint8_t>& palette,
                   size_t& padded, std::string* error) {
    const uint8_t* sizeBytes = r.take(2);
    if (!sizeBytes) return fail(error, "truncated skeleton");
    const size_t size = Reader::be16(sizeBytes);
    if (size < 48) return fail(error, "bad skeleton size");
    const uint8_t* blob = r.take(size);
    if (!blob) return fail(error, "truncated skeleton");
    const size_t numJoints = Reader::be16(blob + 2);
    padded = (numJoints + 7) & ~size_t(7);
    const size_t poseAt = Reader::be16(blob + 8), parentsAt = Reader::be16(blob + 10);
    if (poseAt + padded * 40 > size || parentsAt + padded * 2 > size) return fail(error, "bad skeleton layout");

    joints.resize(numJoints);
    for (size_t i = 0; i < padded; ++i) {
        std::string name = r.str();
        if (i < numJoints) joints[i].name = std::move(name);
    }
    const uint8_t* map = r.take(padded);
    const uint8_t* inverse = r.take(padded * 48);
    if (!r.ok()) return fail(error, "truncated skeleton arrays");
    palette.assign(map, map + padded);

    const uint8_t* rot = blob + poseAt;
    const uint8_t* scale = rot + padded * 16;
    const uint8_t* trans = scale + padded * 12;
    for (size_t i = 0; i < numJoints; ++i) {
        SkinnedJoint& j = joints[i];
        for (int k = 0; k < 4; ++k) j.rotation[k] = Reader::bef(rot + i * 16 + k * 4);
        for (int k = 0; k < 3; ++k) j.scale[k] = Reader::bef(scale + i * 12 + k * 4);
        for (int k = 0; k < 3; ++k) j.translation[k] = Reader::bef(trans + i * 12 + k * 4);
        for (int k = 0; k < 12; ++k) j.inverseBind[k] = Reader::bef(inverse + i * 48 + k * 4);
        j.parent = int16_t(Reader::be16(blob + parentsAt + i * 2));
        if (j.parent < -1 || j.parent >= int32_t(i)) return fail(error, "bad joint parent");
        if (!allFinite(j.rotation, 4) || !allFinite(j.scale, 3) || !allFinite(j.translation, 3) ||
            !allFinite(j.inverseBind, 12))
            return fail(error, "bad joint transform");
    }
    return true;
}

bool parseSkinnedSurface(Reader& r, const std::vector<int>& jointOfPalette, SkinnedSurface& s,
                         std::string* error) {
    s.name = r.str();
    s.material = r.str();
    s.flag = r.u8() != 0;
    const uint32_t numVerts = r.u32();
    const uint32_t numTris = r.u32();
    r.floats(s.boundsMin, 3);
    r.floats(s.boundsMax, 3);
    const uint8_t* v = r.take(uint64_t(numVerts) * 32);
    const uint8_t* raw = r.take(uint64_t(numTris) * 6);
    r.u32();  // always 0
    r.u32();  // joint count again
    if (r.u8()) {
        const uint8_t* x = r.take(uint64_t(numVerts) * 4);
        if (x) s.extra.assign(x, x + size_t(numVerts) * 4);
    }
    r.u32();  // always 0
    if (!r.ok()) return fail(error, "truncated mesh");

    s.vertices.resize(numVerts);
    for (SkinnedVertex& o : s.vertices) {
        for (int k = 0; k < 3; ++k) o.base.position[k] = Reader::bef(v + k * 4);
        for (int k = 0; k < 2; ++k) o.base.st[k] = Reader::bef(v + 12 + k * 4);
        if (!allFinite(o.base.position, 3)) return fail(error, "bad vertex position");
        std::memcpy(o.base.normal, v + 20, 4);
        std::memcpy(o.base.tangent, v + 24, 4);
        std::memset(o.base.color, 255, 4);
        // Joints are sorted by falling weight, so weight k is at most 1/(k+1); normal.w packs
        // weights 1..3 as fractions of those limits in 4, 2 and 2 bits.
        const uint8_t w = o.base.normal[3];
        o.base.normal[3] = 0;
        o.weights[1] = float(w >> 4) * (1.0f / 30.0f);
        o.weights[2] = float(w >> 2 & 3) * (1.0f / 9.0f);
        o.weights[3] = float(w & 3) * (1.0f / 12.0f);
        o.weights[0] = 1.0f - o.weights[1] - o.weights[2] - o.weights[3];
        for (int k = 0; k < 4; ++k) {
            const int j = jointOfPalette[v[28 + k]];
            if (j < 0) return fail(error, "vertex joint out of range");
            o.joints[k] = uint16_t(j);
        }
        v += 32;
    }
    if (!appendTriangles(raw, 0, size_t(numTris) * 3, false, numVerts, s.indices))
        return fail(error, "index out of range");
    return true;
}

}  // namespace

bool parseBModel(const uint8_t* data, size_t size, Model& out, std::string* error) {
    out = Model();
    Reader r(data, size);
    const uint32_t magic = r.u32();
    out.version = magic >> 24;
    if ((magic & 0xffffff) != kMagicLow || (out.version != 0x18 && out.version != 0x17))
        return fail(error, "not a bmodel");
    out.timestamp = r.u32();
    const uint32_t numSurfaces = r.u32();
    // Every surface takes well over 16 bytes.
    if (!r.ok() || numSurfaces > r.left() / 16) return fail(error, "bad surface count");
    out.surfaces.resize(numSurfaces);
    for (ModelSurface& s : out.surfaces)
        if (!parseSurface(r, out.version, s, error)) return false;

    if (!parseSources(r, out.sources, error)) return false;
    if (r.left() != 0) return fail(error, "unexpected data after model");
    return true;
}

bool parseDModel(const uint8_t* data, size_t size, BrokenModel& out, std::string* error) {
    constexpr uint32_t kMagic = 0x014c4d44;  // "LMD", version 1
    constexpr size_t kHull = 0x600, kCorners = 32;
    out = BrokenModel();
    Reader r(data, size);
    if (r.u32() != kMagic) return fail(error, "not a dmodel");
    out.model.timestamp = r.u32();
    float bounds[7];  // a radius, the least and the greatest corner
    r.floats(bounds, 7);
    const std::string material = r.str();
    const uint32_t count = r.u32();
    if (!r.ok() || !count || count > 255 || count > r.left() / kHull) return fail(error, "bad piece count");
    out.pieces.resize(count);
    // The hulls: 32 numbers each of x, y and z of the corners, then edges, planes and the lists that join them up.
    // How many of the 32 are used is not known to be stored; the rest is zero.
    for (BrokenModel::Piece& p : out.pieces) {
        const uint8_t* h = r.take(kHull);
        for (size_t i = 0; h && i < kCorners; ++i) {
            const float at[3] = {Reader::bef(h + i * 4), Reader::bef(h + (kCorners + i) * 4), Reader::bef(h + (2 * kCorners + i) * 4)};
            if (!allFinite(at, 3)) return fail(error, "bad hull");
            if (at[0] != 0 || at[1] != 0 || at[2] != 0) p.corners.insert(p.corners.end(), at, at + 3);
        }
    }
    if (r.u32() != count) return fail(error, "bad placement count");
    for (BrokenModel::Piece& p : out.pieces) {
        r.floats(p.placement, 12);
        if (!allFinite(p.placement, 12)) return fail(error, "bad placement");
    }
    if (!r.ok() || r.u32() != 1) return fail(error, "bad surface count");
    out.model.surfaces.resize(1);
    ModelSurface& s = out.model.surfaces[0];
    s.material = r.str();
    if (s.material.empty()) s.material = material;
    r.u32();  // the number of pieces again
    const uint32_t numVerts = r.u32(), numIndices = r.u32();
    const uint8_t* v = r.take(uint64_t(numVerts) * 32);
    const uint8_t* raw = r.take(uint64_t(numIndices) * 2);
    if (!r.ok()) return fail(error, "truncated surface data");
    s.format = kModelHasPosition | kModelHasSt | kModelHasNormal | kModelHasTangent;
    s.vertices.resize(numVerts), out.pieceOf.resize(numVerts);
    for (uint32_t i = 0; i < numVerts; ++i, v += 32) {
        ModelVertex& o = s.vertices[i];
        for (int k = 0; k < 3; ++k) o.position[k] = Reader::bef(v + k * 4);
        for (int k = 0; k < 2; ++k) o.st[k] = Reader::bef(v + 12 + k * 4);
        if (!allFinite(o.position, 3) || !allFinite(o.st, 2)) return fail(error, "bad vertex");
        std::memcpy(o.normal, v + 20, 4), std::memcpy(o.tangent, v + 24, 4), std::memset(o.color, 255, 4);
        out.pieceOf[i] = v[28];
        if (v[28] >= count) return fail(error, "vertex of no piece");
        for (int k = 0; k < 3; ++k) {
            s.boundsMin[k] = i ? std::fmin(s.boundsMin[k], o.position[k]) : o.position[k];
            s.boundsMax[k] = i ? std::fmax(s.boundsMax[k], o.position[k]) : o.position[k];
        }
    }
    if (!appendTriangles(raw, 0, numIndices, false, numVerts, s.indices)) return fail(error, "index out of range");
    s.secondRangeStart = uint32_t(s.indices.size());
    if (!parseSources(r, out.model.sources, error)) return false;
    if (r.left() != 0) return fail(error, "unexpected data after model");
    return true;
}

bool parseWModel(const uint8_t* data, size_t size, WaterModel& out, std::string* error) {
    constexpr uint32_t kMagic = 0x044c4d57;  // "LMW", version 4
    out = WaterModel();
    Reader r(data, size);
    if (r.u32() != kMagic) return fail(error, "not a wmodel");
    out.model.surfaces.resize(1);
    ModelSurface& s = out.model.surfaces[0];
    s.material = r.str(), s.masks = true;
    float head[16];  // spacing, damping, speed, seconds of a step, two boxes
    r.floats(head, 16);
    const uint32_t numVerts = r.u32(), numIndices = r.u32();
    const uint8_t* v = r.take(uint64_t(numVerts) * 32);
    const uint8_t* raw = r.take(uint64_t(numIndices) * 2);
    if (!r.ok()) return fail(error, "truncated water");
    if (r.left() != 0) return fail(error, "unexpected data after water");
    if (!allFinite(head, 16)) return fail(error, "bad water");
    out.spacing = head[0], out.damping = head[1], out.speed = head[2];
    s.format = kModelHasPosition | kModelHasSt | kModelHasNormal | kModelHasTangent | kModelHasColor;
    s.vertices.resize(numVerts);
    for (ModelVertex& o : s.vertices) {
        for (int k = 0; k < 3; ++k) o.position[k] = Reader::bef(v + k * 4);
        for (int k = 0; k < 2; ++k) o.st[k] = Reader::bef(v + 12 + k * 4);
        if (!allFinite(o.position, 3) || !allFinite(o.st, 2)) return fail(error, "bad vertex");
        std::memcpy(o.normal, v + 20, 4), std::memcpy(o.tangent, v + 24, 4), std::memcpy(o.color, v + 28, 4);
        v += 32;
    }
    std::vector<uint16_t> all;
    if (!appendTriangles(raw, 0, numIndices, false, numVerts, all)) return fail(error, "index out of range");
    bool first = true;
    for (size_t i = 0; i + 2 < all.size(); i += 3) {
        if (!s.vertices[all[i]].color[3] && !s.vertices[all[i + 1]].color[3] && !s.vertices[all[i + 2]].color[3]) continue;
        for (size_t k = i; k < i + 3; ++k) {
            s.indices.push_back(all[k]);
            for (int c = 0; c < 3; ++c) {
                const float x = s.vertices[all[k]].position[c];
                s.boundsMin[c] = first ? x : std::fmin(s.boundsMin[c], x), s.boundsMax[c] = first ? x : std::fmax(s.boundsMax[c], x);
            }
            first = false;
        }
    }
    s.secondRangeStart = uint32_t(s.indices.size());
    return true;
}

Model allPieces(const BrokenModel& whole) {
    Model out = whole.model;
    for (ModelSurface& s : out.surfaces)
        for (size_t i = 0; i < s.vertices.size() && i < whole.pieceOf.size(); ++i) {
            ModelVertex& v = s.vertices[i];
            const float* const p = whole.pieces[whole.pieceOf[i]].placement;
            const float at[3] = {v.position[0], v.position[1], v.position[2]};
            float normal[3], tangent[3];
            for (int k = 0; k < 3; ++k) normal[k] = unpackDirection(v.normal[k]), tangent[k] = unpackDirection(v.tangent[k]);
            const auto turned = [&](const float (&d)[3], int row) { return p[row * 4] * d[0] + p[row * 4 + 1] * d[1] + p[row * 4 + 2] * d[2]; };
            const auto packed = [](float x) { return uint8_t(std::lround(std::fmin(std::fmax(x, -1.0f), 1.0f) * 127.5f + 127.5f)); };
            for (int k = 0; k < 3; ++k) {
                v.position[k] = turned(at, k) + p[k * 4 + 3];
                v.normal[k] = packed(turned(normal, k)), v.tangent[k] = packed(turned(tangent, k));
                s.boundsMin[k] = i ? std::fmin(s.boundsMin[k], v.position[k]) : v.position[k];
                s.boundsMax[k] = i ? std::fmax(s.boundsMax[k], v.position[k]) : v.position[k];
            }
        }
    return out;
}

Model onePiece(const BrokenModel& whole, size_t piece) {
    Model out;
    if (piece >= whole.pieces.size() || whole.model.surfaces.empty()) return out;
    const ModelSurface& from = whole.model.surfaces[0];
    ModelSurface s;
    s.material = from.material, s.format = from.format;
    std::vector<uint32_t> at(from.vertices.size(), 0xffffffff);
    for (size_t i = 0; i < from.vertices.size(); ++i) {
        if (whole.pieceOf[i] != piece) continue;
        at[i] = uint32_t(s.vertices.size());
        s.vertices.push_back(from.vertices[i]);
        for (int k = 0; k < 3; ++k) {
            const float x = from.vertices[i].position[k];
            s.boundsMin[k] = at[i] ? std::fmin(s.boundsMin[k], x) : x, s.boundsMax[k] = at[i] ? std::fmax(s.boundsMax[k], x) : x;
        }
    }
    for (size_t i = 0; i + 2 < from.indices.size(); i += 3) {
        const uint32_t t[3] = {at[from.indices[i]], at[from.indices[i + 1]], at[from.indices[i + 2]]};
        if (t[0] != 0xffffffff && t[1] != 0xffffffff && t[2] != 0xffffffff)
            for (uint32_t k : t) s.indices.push_back(uint16_t(k));
    }
    s.secondRangeStart = uint32_t(s.indices.size());
    if (s.indices.empty()) return out;
    // Ranges of vertices keep their order, so they stay ranges.
    for (const ModelSourceMaterial& m : whole.model.sources) {
        uint32_t first = 0xffffffff, last = 0;
        for (size_t i = m.firstVertex; i <= m.lastVertex && i < at.size(); ++i)
            if (at[i] != 0xffffffff) first = std::min(first, at[i]), last = at[i];
        if (first != 0xffffffff) out.sources.push_back({m.material, 0, first, last});
    }
    out.surfaces.push_back(std::move(s));
    return out;
}

bool parseBMd6Model(const uint8_t* data, size_t size, SkinnedModel& out, std::string* error) {
    constexpr uint32_t kMagic = 0x19364d4d;  // "6MM", version 0x19
    out = SkinnedModel();
    Reader r(data, size);
    if (r.u32() != kMagic) return fail(error, "not a bmd6model");
    out.timestamp = r.u32();
    r.take(24);  // default bounds
    r.take(11);  // flag byte, 0, 5, 0: constant apart from the flag

    std::vector<uint8_t> palette;
    size_t padded = 0;
    if (!parseSkeleton(r, out.joints, palette, padded, error)) return false;
    // The file maps joint -> palette slot; vertices use palette slots.
    std::vector<int> jointOfPalette(256, -1);
    for (size_t i = 0; i < out.joints.size(); ++i) jointOfPalette[palette[i]] = int(i);

    r.floats(out.boundsMin, 3);
    r.floats(out.boundsMax, 3);
    const uint32_t numSurfaces = r.u32();
    if (!r.ok() || numSurfaces > r.left() / 16) return fail(error, "bad mesh count");
    out.surfaces.resize(numSurfaces);
    for (SkinnedSurface& s : out.surfaces)
        if (!parseSkinnedSurface(r, jointOfPalette, s, error)) return false;
    if (!parseSources(r, out.sources, error)) return false;
    if (r.u32() != kMagic || !r.ok()) return fail(error, "end marker missing");
    if (r.left() != 0) return fail(error, "unexpected data after model");
    return true;
}

}  // namespace rage
