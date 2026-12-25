#include "engine/ai/nav/aas.h"

#include <cstring>

namespace rage {
namespace {

// Big-endian reader that remembers running off the end.
class Reader {
public:
    Reader(const uint8_t* data, size_t size) : p_(data), left_(size) {}
    bool ok() const { return ok_; }
    size_t left() const { return left_; }

    const uint8_t* take(size_t n) {
        if (n > left_) {
            ok_ = false;
            left_ = 0;
            return nullptr;
        }
        const uint8_t* r = p_;
        p_ += n;
        left_ -= n;
        return r;
    }
    uint32_t u32() {
        const uint8_t* b = take(4);
        return b ? uint32_t(b[0]) << 24 | uint32_t(b[1]) << 16 | uint32_t(b[2]) << 8 | b[3] : 0;
    }
    uint32_t u32Little() {
        const uint8_t* b = take(4);
        return b ? uint32_t(b[3]) << 24 | uint32_t(b[2]) << 16 | uint32_t(b[1]) << 8 | b[0] : 0;
    }
    uint16_t u16() {
        const uint8_t* b = take(2);
        return b ? uint16_t(b[0] << 8 | b[1]) : uint16_t(0);
    }
    int32_t i32() { return int32_t(u32()); }
    int16_t i16() { return int16_t(u16()); }
    float f32() {
        const uint32_t bits = u32();
        float f;
        std::memcpy(&f, &bits, 4);
        if (!std::isfinite(f)) ok_ = false, f = 0;
        return f;
    }
    Vec3 vec3() {
        Vec3 v;
        v.x = f32(), v.y = f32(), v.z = f32();
        return v;
    }
    Vec3 shortVec3() {
        Vec3 v;
        v.x = i16(), v.y = i16(), v.z = i16();
        return v;
    }
    // Element count of an array whose elements take `stride` bytes each. 0 if it cannot fit.
    size_t count(size_t stride) {
        const size_t n = u32();
        if (n > left_ / stride) {
            ok_ = false;
            left_ = 0;
            return 0;
        }
        return n;
    }

private:
    const uint8_t* p_;
    size_t left_;
    bool ok_ = true;
};

bool fail(std::string& error, const char* what) {
    error = std::string("navigation file: ") + what;
    return false;
}

}  // namespace

std::string aasPath(std::string_view map, std::string_view aasName) {
    const size_t slash = map.rfind('/');
    const std::string_view name = slash == map.npos ? map : map.substr(slash + 1);
    std::string path = "generated/maps/";
    path.append(map).append("/").append(name).append(".b").append(aasName);
    return path;
}

bool parseAas(const uint8_t* data, size_t size, AasFile& out, std::string& error) {
    out = AasFile{};
    Reader r(data, size);
    const uint8_t* magic = r.take(6);
    if (!magic || std::memcmp(magic, "2SAA\x03\x10", 6) != 0) return fail(error, "unknown header");
    r.take(4 + 4 + 4);  // time stamp, 0, type (1 is monster)
    for (int i = 0; i < 3; ++i) r.take(r.u32Little());  // file extension and two group names

    AasSettings& s = out.settings;
    s.bounds.min = r.vec3(), s.bounds.max = r.vec3();
    r.take(3 * 4 + 3 * 4);  // primitive modes, gravity direction
    s.gravity = r.f32();
    s.maxStepHeight = r.f32();
    s.maxBarrierHeight = r.f32();
    r.f32();  // water jump height
    s.maxFallHeight = r.f32();
    s.minFloorCos = r.f32();
    r.f32();  // high ceiling
    s.groundSpeed = r.f32();
    r.take(20 * 4);  // other speeds, cover and wall sizes, travel times
    if (!r.ok()) return fail(error, "truncated settings");

    out.planes.resize(r.count(16));
    for (Vec4& p : out.planes) p.x = r.f32(), p.y = r.f32(), p.z = r.f32(), p.w = r.f32();
    out.vertices.resize(r.count(12));
    for (Vec3& v : out.vertices) v = r.vec3();
    out.edges.resize(r.count(12));
    for (AasEdge& e : out.edges) {
        e.v[0] = r.u32(), e.v[1] = r.u32(), e.flags = r.u32();
        if (e.v[0] >= out.vertices.size() || e.v[1] >= out.vertices.size()) return fail(error, "bad edge");
    }
    out.edgeRefs.resize(r.count(4));
    for (int32_t& e : out.edgeRefs) {
        e = r.i32();
        const int64_t index = e < 0 ? -int64_t(e) : e;
        if (index >= int64_t(out.edges.size())) return fail(error, "bad edge reference");
    }
    out.reaches.resize(r.count(32));
    for (AasReach& a : out.reaches) {
        a.type = r.u32();
        a.time = r.u16();
        a.from = r.u16(), a.to = r.u16();
        r.u16();  // uninitialised
        a.start = r.shortVec3(), a.end = r.shortVec3();
        r.take(8);  // 0; the next reach from the same area and to the same area
    }
    out.areas.resize(r.count(40));
    for (AasArea& a : out.areas) {
        a.contents = r.u32();
        a.flags = r.u16();
        a.numEdges = r.u16();
        a.firstEdge = r.u32();
        a.cluster = r.u16();
        r.take(26);  // number in cluster, obstacle PVS, first reaches, cover touching the area, unknown
        if (a.firstEdge > out.edgeRefs.size() || a.numEdges > out.edgeRefs.size() - a.firstEdge)
            return fail(error, "bad area");
    }
    for (const AasReach& a : out.reaches)
        if (a.from >= out.areas.size() || a.to >= out.areas.size()) return fail(error, "bad reachability");
    out.nodes.resize(r.count(16));
    for (AasNode& n : out.nodes) {
        n.plane = r.u32();
        r.u32();  // height range, not understood
        n.child[0] = r.i32(), n.child[1] = r.i32();
        if (n.plane >= out.planes.size()) return fail(error, "bad node");
        for (int32_t c : n.child)
            if (c >= 0 ? size_t(c) >= out.nodes.size() : -int64_t(c) >= int64_t(out.areas.size()))
                return fail(error, "bad node");
    }
    r.take(r.count(12) * 12);  // cluster portals
    r.take(r.count(4) * 4);    // portal index
    r.take(r.count(16) * 16);  // clusters
    r.take(r.count(1));        // compressed obstacle PVS

    constexpr size_t kNameSize = 128;
    r.take(r.count(kNameSize) * kNameSize);  // reach names, empty everywhere
    std::vector<std::string> animations(r.count(kNameSize));
    for (std::string& name : animations)
        if (const uint8_t* b = r.take(kNameSize)) {
            const void* end = std::memchr(b, 0, kNameSize);
            name.assign(reinterpret_cast<const char*>(b), end ? size_t(static_cast<const uint8_t*>(end) - b) : kNameSize);
        }
    r.take(r.count(kNameSize) * kNameSize);  // dependency names, empty everywhere
    r.take(r.count(kNameSize) * kNameSize);  // interaction entity names, empty everywhere

    out.cover.resize(r.count(44));
    for (AasCover& c : out.cover) {
        c.position = r.vec3(), c.normal = r.vec3();
        c.area = r.u16(), c.flags = r.u16();
        r.take(16);
        if (c.area >= out.areas.size()) return fail(error, "bad cover");
    }
    r.take(r.count(4) * 4);  // cover by area
    r.take(r.count(4) * 4);  // cover touching other cover
    out.traversals.resize(r.count(56));
    for (AasTraversal& t : out.traversals) {
        t.start = r.vec3(), t.end = r.vec3();
        t.heading[0] = float(r.i16()) / 32767.0f, t.heading[1] = float(r.i16()) / 32767.0f;
        r.take(8);
        const uint16_t animation = r.u16();
        if (animation < animations.size()) t.animation = animations[animation];
        r.take(8);
        t.from = r.u16(), t.to = r.u16();
        r.take(6);
        if (t.from >= out.areas.size() || t.to >= out.areas.size()) return fail(error, "bad traversal");
    }
    r.take(r.count(24) * 24);  // hints
    r.take(r.count(24) * 24);  // trees: one, starting at node 1
    r.take(r.count(12) * 12);  // bounds of each area
    if (!r.ok()) return fail(error, "truncated");
    if (r.left() != 0) return fail(error, "unexpected data at the end");
    return true;
}

uint32_t AasFile::areaAt(Vec3 p) const {
    if (nodes.size() < 2) return 0;
    int32_t n = 1;
    // No path is longer than the number of nodes, unless a damaged file has a loop.
    for (size_t steps = 0; n > 0 && steps < nodes.size(); ++steps) {
        const AasNode& node = nodes[size_t(n)];
        const Vec4& plane = planes[node.plane];
        n = node.child[plane.x * p.x + plane.y * p.y + plane.z * p.z + plane.w > 0 ? 0 : 1];
    }
    return n < 0 ? uint32_t(-int64_t(n)) : 0;
}

}  // namespace rage
