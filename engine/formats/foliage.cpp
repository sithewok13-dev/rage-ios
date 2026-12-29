#include "engine/formats/foliage.h"

#include <cstring>

#include "engine/formats/decl.h"

namespace rage {
namespace {

uint32_t u16(const uint8_t* p) { return uint32_t(p[0]) << 8 | p[1]; }
uint32_t u32(const uint8_t* p) { return u16(p) << 16 | u16(p + 2); }
float s16(const uint8_t* p) { return float(int16_t(u16(p))); }

constexpr size_t kCell = 24, kPlant = 16, kType = 32;
constexpr size_t kMostPlants = 2000000;

}  // namespace

bool parseFoliage(const uint8_t* d, size_t size, FoliageFile& out, std::string& error) {
    out = FoliageFile();
    auto fail = [&](const char* what) {
        out = FoliageFile();
        error = std::string("foliage: ") + what;
        return false;
    };
    if (!d || size < 16 || std::memcmp(d, "FOL\7", 4) != 0) return fail("not a foliage file");
    size_t at = 4;
    auto left = [&] { return size - at; };
    const uint32_t names = u32(d + at);
    at += 4;
    if (names > left() / 4) return fail("truncated names");
    for (uint32_t i = 0; i < names; ++i) {
        if (left() < 4) return fail("truncated names");
        const uint32_t n = uint32_t(d[at]) | uint32_t(d[at + 1]) << 8 | uint32_t(d[at + 2]) << 16 | uint32_t(d[at + 3]) << 24;
        at += 4;
        if (n > left()) return fail("truncated names");
        out.names.emplace_back(reinterpret_cast<const char*>(d + at), n);
        at += n;
    }
    if (left() < 4) return fail("truncated tree");
    const uint32_t nodes = u32(d + at);
    at += 4;
    if (nodes > left() / 8) return fail("truncated tree");
    at += size_t(nodes) * 8;
    if (left() < 4) return fail("truncated cells");
    const uint32_t cells = u32(d + at);
    at += 4;
    if (cells > left() / kCell) return fail("truncated cells");
    for (uint32_t c = 0; c < cells; ++c) {
        if (left() < kCell) return fail("truncated cells");
        const size_t plantBytes = u16(d + at + 20), patchBytes = u16(d + at + 22);
        at += kCell;
        if (plantBytes + patchBytes > left()) return fail("truncated plants");
        const uint8_t* b = d + at;
        at += plantBytes + patchBytes;
        if (plantBytes < 16) continue;
        const size_t plants = u32(b), plantsAt = u32(b + 4), types = u32(b + 8), typesAt = u32(b + 12);
        if (plantsAt > plantBytes || plants > (plantBytes - plantsAt) / kPlant || typesAt > plantBytes ||
            types > (plantBytes - typesAt) / kType)
            return fail("plants run past their cell");
        if (out.plants.size() + plants > kMostPlants) return fail("too many plants");
        const uint32_t firstType = uint32_t(out.types.size());
        for (size_t i = 0; i < types; ++i) {
            const uint8_t* p = b + typesAt + i * kType;
            FoliageType t;
            t.name = u16(p + 16);
            if (t.name >= names) return fail("bad type");
            t.width = float(u16(p + 18)), t.height = float(u16(p + 20));
            t.widthVariation = float(p[22]) / 100, t.heightVariation = float(p[23]) / 100;
            t.sway = float(p[26]) / 100;
            t.mirrored = p[24] != 0, t.crossed = p[25] != 0;
            out.types.push_back(t);
        }
        for (size_t i = 0; i < plants; ++i) {
            const uint8_t* p = b + plantsAt + i * kPlant;
            if (p[6] >= types) return fail("bad plant");
            FoliagePlant q;
            for (size_t k = 0; k < 3; ++k) {
                q.position[k] = s16(p + 2 * k);
                q.color[k] = p[8 + k];
                q.normal[k] = float(p[12 + k]) / 127.5f - 1;
            }
            q.type = firstType + p[6];
            q.turn = float(p[7]) * (6.2831853f / 256);
            q.second = p[11] != 0;
            out.plants.push_back(q);
        }
    }
    return true;
}

std::string foliagePath(const std::string& map) {
    const size_t slash = map.rfind('/');
    return "maps/" + map + "/" + (slash == std::string::npos ? map : map.substr(slash + 1)) + ".bfoliage";
}

std::string foliageMaterial(const std::string& text) {
    Decl decl;
    std::string error;
    if (!decl.parse(text, error)) return {};
    return std::string(decl.body().string("material"));
}

}  // namespace rage
