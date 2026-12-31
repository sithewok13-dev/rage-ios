// Tests on made-up data only.
#include <algorithm>
#include <cstring>
#include <functional>
#include <random>

#include "engine/ai/nav/nav_mesh.h"
#include "engine/ai/nav/world_trace.h"
#include "tests/check.h"

using namespace rage;

int main() { return check::runAll(); }

namespace {

struct Writer {
    std::vector<uint8_t> d;
    void u16(uint32_t v) { d.push_back(uint8_t(v >> 8)), d.push_back(uint8_t(v)); }
    void u32(uint32_t v) { u16(v >> 16), u16(v & 0xffff); }
    void f32(float f) {
        uint32_t b;
        std::memcpy(&b, &f, 4);
        u32(b);
    }
    void vec(Vec3 v) { f32(v.x), f32(v.y), f32(v.z); }
    void shorts(Vec3 v) { u16(uint16_t(int16_t(v.x))), u16(uint16_t(int16_t(v.y))), u16(uint16_t(int16_t(v.z))); }
    void zeros(size_t n) { d.insert(d.end(), n, uint8_t(0)); }
    void name(const char* s) {  // length first, little-endian
        const size_t n = std::strlen(s);
        d.push_back(uint8_t(n)), zeros(3);
        d.insert(d.end(), s, s + n);
    }
};

struct Rect {
    float x0, y0, x1, y1, z;
};
struct Reach {
    uint32_t type, time, from, to;
    Vec3 start, end;
};

// Areas (numbered from 1), seen from above:
//
//   4 (z -200)  |  3        3 borders 2, and drops to 4
//   ------------+-----      1 borders 2; there is a ledge up from 1 to 5
//   1           |  2        6 is on its own, 7 lies above 1
const Rect kRects[] = {{0, 0, 200, 200, 0},        {200, 0, 400, 200, 0},        {200, 200, 400, 400, 10},
                       {0, 250, 150, 400, -200},   {-150, 0, -50, 200, 50},      {1000, 1000, 1100, 1100, 0},
                       {0, 0, 200, 200, 300}};
const Reach kReaches[] = {
    {0x20, 5, 1, 2, {199, 100, 0}, {201, 100, 0}},
    {0x20, 5, 2, 1, {201, 100, 0}, {199, 100, 0}},
    {0x20, 5, 2, 3, {300, 199, 0}, {300, 201, 10}},
    {0x20, 5, 3, 2, {300, 201, 10}, {300, 199, 0}},
    {0x40, 110, 3, 4, {200, 325, 10}, {150, 325, -200}},
    {0x100, 100, 1, 5, {0, 100, 0}, {-50, 100, 50}},
    {0x2020000, 30, 4, 1, {75, 250, -200}, {75, 200, 0}},
};
constexpr size_t kAreas = sizeof kRects / sizeof *kRects;

std::vector<uint8_t> makeFile() {
    Writer w;
    w.d = {'2', 'S', 'A', 'A', 3, 0x10};
    w.zeros(8), w.u32(1);
    w.name("aas_test"), w.name("aas"), w.name("aas_test");
    w.vec({-24, -24, 0}), w.vec({24, 24, 96});
    w.zeros(12), w.vec({0, 0, -1});
    for (float f : {1000.f, 18.f, 64.f, 0.f, 900.f, 0.7f, 80.f, 250.f}) w.f32(f);
    w.zeros(80);

    w.u32(3);  // planes: dummy, x > 200, y > 200
    w.zeros(16);
    w.vec({1, 0, 0}), w.f32(-200);
    w.vec({0, 1, 0}), w.f32(-200);
    w.u32(kAreas * 4);
    for (const Rect& r : kRects) w.vec({r.x0, r.y0, r.z}), w.vec({r.x0, r.y1, r.z}), w.vec({r.x1, r.y1, r.z}), w.vec({r.x1, r.y0, r.z});
    w.u32(kAreas * 4 + 1);
    w.zeros(12);
    for (uint32_t i = 0; i < kAreas * 4; ++i) {
        const uint32_t next = i % 4 == 3 ? i - 3 : i + 1;
        if (i % 2) w.u32(next), w.u32(i);  // odd ones are stored backwards
        else w.u32(i), w.u32(next);
        w.u32(1);
    }
    w.u32(kAreas * 4);
    for (uint32_t i = 0; i < kAreas * 4; ++i) w.u32(i % 2 ? uint32_t(-int32_t(i + 1)) : i + 1);
    w.u32(sizeof kReaches / sizeof *kReaches);
    for (const Reach& r : kReaches) {
        w.u32(r.type), w.u16(r.time), w.u16(r.from), w.u16(r.to), w.u16(0x117);
        w.shorts(r.start), w.shorts(r.end), w.u32(0), w.u32(0xffffffff);
    }
    w.u32(kAreas + 1);
    w.zeros(40);
    for (uint32_t i = 0; i < kAreas; ++i) w.u32(8), w.u16(2), w.u16(4), w.u32(i * 4), w.u16(1), w.zeros(26);
    w.u32(4);  // nodes: dummy, x split, y split on both sides
    w.zeros(16);
    w.u32(1), w.u32(0), w.u32(2), w.u32(3);
    w.u32(2), w.u32(0), w.u32(uint32_t(-3)), w.u32(uint32_t(-2));
    w.u32(2), w.u32(0), w.u32(0), w.u32(uint32_t(-1));
    w.u32(1), w.zeros(12);  // portals
    w.u32(0);
    w.u32(1), w.zeros(16);  // clusters
    w.u32(3), w.zeros(3);   // PVS
    w.u32(0);
    w.u32(1);
    std::vector<uint8_t> name(128, uint8_t(0));
    std::memcpy(name.data(), "test/climb", 10);
    w.d.insert(w.d.end(), name.begin(), name.end());
    w.u32(0), w.u32(0);
    w.u32(2), w.zeros(44);  // cover
    w.vec({30, 40, 0}), w.vec({0, 1, 0}), w.u16(1), w.u16(7), w.zeros(16);
    w.u32(0), w.u32(0);
    w.u32(2), w.zeros(56);  // traversals
    w.vec({75, 250, -200}), w.vec({75, 200, 0}), w.u16(0), w.u16(0x8001);
    w.zeros(8), w.u16(0), w.zeros(8), w.u16(4), w.u16(1), w.zeros(6);
    w.u32(1), w.zeros(24);
    w.u32(1), w.zeros(24);
    w.u32(kAreas + 1), w.zeros(12 * (kAreas + 1));
    return w.d;
}

NavMesh makeMesh() {
    const std::vector<uint8_t> d = makeFile();
    AasFile f;
    NavMesh m;
    std::string error;
    CHECK(parseAas(d.data(), d.size(), f, error));
    CHECK(m.build(f, error));
    return m;
}

bool near(Vec3 a, Vec3 b, float eps = 0.1f) { return length(a - b) <= eps; }

// A box with its faces outward, as one chunk per box.
BcmChunk boxChunk(Vec3 lo, Vec3 hi, uint32_t contents) {
    BcmChunk c;
    for (int i = 0; i < 3; ++i) c.bounds.min[i] = lo[i], c.bounds.max[i] = hi[i];
    for (int i = 0; i < 8; ++i) c.vertices.push_back({i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z});
    c.materials.push_back({contents, 0, 5});
    const uint16_t faces[6][4] = {{0, 4, 6, 2}, {1, 3, 7, 5}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 2, 3, 1}, {4, 5, 7, 6}};
    for (const auto& f : faces) {
        BcmPolygon p{};
        for (int i = 0; i < 3; ++i) p.min[i] = int16_t(lo[i]), p.max[i] = int16_t(hi[i]);
        p.numEdges = 4, p.firstEdge = uint16_t(c.edgeRefs.size());
        for (int i = 0; i < 4; ++i) {
            c.edgeRefs.push_back(uint16_t(c.edges.size()));
            c.edges.push_back({{f[i], f[(i + 1) % 4]}});
        }
        c.refs.push_back(uint16_t(c.polygons.size()));
        c.polygons.push_back(p);
    }
    BcmNode n;
    n.numPolygons = 6;
    c.nodes.push_back(n);
    return c;
}

}  // namespace

TEST(aas_paths) {
    CHECK(aasPath("game/a/well", "aas_monster48") == "generated/maps/game/a/well/well.baas_monster48");
}

TEST(aas_parse) {
    const std::vector<uint8_t> d = makeFile();
    AasFile f;
    std::string error;
    CHECK(parseAas(d.data(), d.size(), f, error));
    CHECK(f.areas.size() == kAreas + 1);
    CHECK_NEAR(f.settings.bounds.max.z, 96, 0);
    CHECK_NEAR(f.settings.gravity, 1000, 0);
    CHECK_NEAR(f.settings.maxStepHeight, 18, 0);
    CHECK_NEAR(f.settings.groundSpeed, 250, 0);
    CHECK(f.cover.size() == 2 && f.cover[1].area == 1 && f.cover[1].flags == 7);
    CHECK(f.traversals.size() == 2 && f.traversals[1].animation == "test/climb" && f.traversals[1].from == 4);
    CHECK_NEAR(f.traversals[1].heading[1], -1, 1e-4);
    CHECK(f.areaAt({100, 100, 5}) == 1);
    CHECK(f.areaAt({300, 100, 5}) == 2);
    CHECK(f.areaAt({300, 300, 5}) == 3);
    CHECK(f.areaAt({100, 300, 5}) == 0);
}

TEST(aas_damaged) {
    const std::vector<uint8_t> good = makeFile();
    AasFile f;
    std::string error;
    for (size_t n = 0; n < good.size(); ++n) {
        const std::vector<uint8_t> cut(good.begin(), good.begin() + std::ptrdiff_t(n));
        CHECK(!parseAas(cut.data(), cut.size(), f, error));
    }
    std::vector<uint8_t> longer = good;
    longer.push_back(0);
    CHECK(!parseAas(longer.data(), longer.size(), f, error));

    std::mt19937 rng(1);
    NavScratch scratch;
    NavPath path;
    for (int i = 0; i < 20000; ++i) {
        std::vector<uint8_t> d = good;
        for (unsigned k = 1 + rng() % 3; k; --k) d[rng() % d.size()] = uint8_t(rng() % 4 ? rng() : 0xff);
        NavMesh m;
        if (!parseAas(d.data(), d.size(), f, error) || !m.build(f, error)) continue;
        f.areaAt({100, 100, 5});
        NavOptions all;
        all.moves = kNavAllMoves;
        m.findPath({10, 10, 0}, {350, 390, 10}, all, scratch, path);
        m.walkStraight({10, 10, 0}, {390, 190, 0});
    }
}

TEST(nav_nearest) {
    const NavMesh m = makeMesh();
    NavHit h = m.nearest({50, 60, 20});
    CHECK(h.area == 1 && near(h.position, {50, 60, 0}));
    h = m.nearest({210, -30, 0});
    CHECK(h.area == 2 && near(h.position, {210, 0, 0}));
    CHECK(!m.nearest({600, 600, 0}));
    CHECK(m.nearest({50, 60, 280}).area == 7);
    CHECK(m.nearest({150, 60, 140}, 400).area == 1);  // half-way up, the floor below wins
    CHECK(!m.nearest({NAN, 0, 0}));
}

TEST(nav_straight_and_corner) {
    const NavMesh m = makeMesh();
    NavScratch s;
    NavPath p;
    CHECK(m.findPath({20, 20, 0}, {380, 60, 0}, {}, s, p));
    CHECK(p.complete && p.points.size() == 2);
    CHECK_NEAR(p.length(), std::hypot(360, 40), 0.1);
    // Round the inner corner at (200, 200).
    CHECK(m.findPath({20, 150, 0}, {220, 380, 10}, {}, s, p));
    CHECK(p.points.size() == 3);
    if (p.points.size() == 3) CHECK(near({p.points[1].position.x, p.points[1].position.y, 0}, {200, 200, 0}, 1));
    CHECK(m.findPath({20, 20, 0}, {20, 20, 0}, {}, s, p));
    CHECK(!p.points.empty());
}

TEST(nav_moves) {
    const NavMesh m = makeMesh();
    NavScratch s;
    NavPath p;
    CHECK(m.findPath({20, 20, 0}, {50, 380, -200}, {}, s, p));
    int drops = 0;
    for (size_t i = 1; i < p.points.size(); ++i)
        if (p.points[i].move == NavMove::Drop) {
            ++drops;
            CHECK(near(p.points[i].position, {150, 325, -200}) && near(p.points[i - 1].position, {200, 325, 10}));
        }
    CHECK(drops == 1);

    NavOptions o;
    o.moves = kNavWalkOnly;
    CHECK(!m.findPath({20, 20, 0}, {50, 380, -200}, o, s, p));
    CHECK(!p.complete && !p.points.empty());
    o.moves = kNavDefaultMoves, o.maxDrop = 100;
    CHECK(!m.findPath({20, 20, 0}, {50, 380, -200}, o, s, p));

    CHECK(m.findPath({20, 20, 0}, {-100, 20, 50}, {}, s, p));
    CHECK(!m.findPath({50, 380, -200}, {20, 20, 0}, {}, s, p));
    o = {}, o.moves = kNavAllMoves;
    CHECK(m.findPath({50, 380, -200}, {20, 20, 0}, o, s, p));
    CHECK(p.points.size() > 2);
    bool animated = false;
    for (const NavPoint& q : p.points) animated |= q.move == NavMove::Traversal && q.traversal == 1;
    CHECK(animated && m.traversals()[1].animation == "test/climb");

    CHECK(!m.findPath({20, 20, 0}, {1050, 1050, 0}, {}, s, p));
    CHECK(!p.points.empty());
    CHECK(!m.findPath({20, 20, 0}, {600, 600, 0}, {}, s, p));
    CHECK(p.points.empty());
}

// What can be reached at all is told without looking for the way, and just the same.
TEST(nav_reach) {
    NavMesh m = makeMesh();
    NavScratch s;
    NavPath p;
    std::vector<Vec3> middles(m.areaCount());
    for (uint32_t a = 1; a < m.areaCount(); ++a)
        for (size_t i = 0; i < m.cornerCount(a); ++i) middles[a] = middles[a] + m.corner(a, i) * (1.0f / float(m.cornerCount(a)));
    int yes = 0, no = 0;
    for (const uint32_t moves : {kNavWalkOnly, kNavDefaultMoves, kNavAllMoves})
        for (const float fall : {100.0f, 1e9f}) {
            NavOptions o;
            o.moves = moves, o.maxDrop = fall;
            for (uint32_t a = 1; a < m.areaCount(); ++a) {
                const NavHit from = m.nearest(middles[a]);
                if (!from) continue;
                const std::vector<bool> there = m.reach(from.area, o);
                for (uint32_t b = 1; b < m.areaCount(); ++b)
                    if (const NavHit to = m.nearest(middles[b])) {
                        CHECK(m.findPath(middles[a], middles[b], o, s, p) == there[to.area]);
                        ++(there[to.area] ? yes : no);
                    }
            }
        }
    CHECK(yes > 20 && no > 20 && m.reach(uint32_t(m.areaCount()), {}) == std::vector<bool>(m.areaCount()));
}

TEST(nav_doors) {
    NavMesh m = makeMesh();
    NavScratch s;
    NavPath p;
    NavOptions o;
    o.moves |= navMoveBit(NavMove::Door);
    CHECK(m.joinDoors({{100, 100, 0}, {NAN, 0, 0}}, 90) == 0);  // it is all one floor there
    CHECK(!m.findPath({20, 20, 0}, {1050, 1050, 0}, o, s, p));
    CHECK(m.joinDoors({{700, 700, 0}, {700, 700, 0}}, 1000) == 1);
    CHECK(m.findPath({20, 20, 0}, {1050, 1050, 0}, o, s, p) && m.findPath({1050, 1050, 0}, {20, 20, 0}, o, s, p));
    CHECK(!m.findPath({20, 20, 0}, {1050, 1050, 0}, {}, s, p));  // only for those who can open it
    CHECK(m.findPath({20, 20, 0}, {380, 60, 0}, {}, s, p) && p.points.size() == 2);
}

TEST(nav_obstacles) {
    const NavMesh m = makeMesh();
    NavScratch s;
    NavPath p;
    Aabb door;
    door.min = {195, 0, 0}, door.max = {205, 200, 90};
    NavOptions o;
    o.obstacles = &door, o.obstacleCount = 1;
    CHECK(!m.findPath({20, 100, 0}, {380, 100, 0}, o, s, p));
    CHECK(!m.walkStraight({20, 100, 0}, {380, 100, 0}, o).reached);
    CHECK(m.walkStraight({20, 100, 0}, {380, 100, 0}).reached);
    // Nor for whoever stands close before it, who gets away from it.
    CHECK(!m.findPath({190, 100, 0}, {380, 100, 0}, o, s, p));
    CHECK(m.findPath({190, 100, 0}, {20, 100, 0}, o, s, p));
    o.throughObstacle = 30;  // it opens sooner or later
    CHECK(m.findPath({20, 100, 0}, {380, 100, 0}, o, s, p) && p.seconds > 30 && p.seconds < 70);
    o.throughObstacle = 0;
    door.min.z = 200, door.max.z = 300;  // overhead
    CHECK(m.findPath({20, 100, 0}, {380, 100, 0}, o, s, p));
    // The same among many others, which are searched in another way.
    std::vector<Aabb> many;
    for (int i = 0; i < 60; ++i) many.push_back(Aabb{{float(i) * 150 - 3000, 900, 0}, {float(i) * 150 - 2900, 1000, 90}});
    many.push_back(door);
    o.obstacles = many.data(), o.obstacleCount = many.size();
    CHECK(m.findPath({20, 100, 0}, {380, 100, 0}, o, s, p));
    many.back().min.z = 0, many.back().max.z = 90;
    CHECK(!m.findPath({20, 100, 0}, {380, 100, 0}, o, s, p));
}

// Whoever remembers how far others got without finding a way finds just what one finds who remembers nothing, with less work.
TEST(nav_floods_change_no_answer) {
    NavMesh m = makeMesh();
    m.joinDoors({{700, 700, 0}}, 1000);
    NavScratch old;
    old.isLong = 0;
    uint32_t seed = 11;
    const auto next = [&](float range) { return seed = seed * 1664525 + 1013904223, float(seed >> 12) / 1048576.0f * range; };
    std::vector<Aabb> boxes;
    size_t none = 0, some = 0, gaveUp = 0, closeAndSooner = 0;
    uint64_t before = 0;
    for (int round = 0; round < 12000; ++round) {
        // Now and then something opens or shuts.
        if (round % 40 == 0) {
            boxes.clear();
            for (int i = int(next(5)); i > 0; --i) {
                const Vec3 at{next(420), next(420), next(1) < 0.3f ? -200.0f : 0.0f};
                const bool wide = next(1) < 0.5f;
                boxes.push_back({at - Vec3{wide ? 200.0f : 8.0f, wide ? 8.0f : 200.0f, 0}, at + Vec3{wide ? 200.0f : 8.0f, wide ? 8.0f : 200.0f, 90}});
            }
        }
        const std::vector<int> mine(8, -1);
        NavOptions o;
        o.obstacles = boxes.data(), o.obstacleCount = size_t(next(float(boxes.size()) + 0.99f));
        o.moves = next(1) < 0.3f ? kNavAllMoves : next(1) < 0.5f ? kNavDefaultMoves | navMoveBit(NavMove::Door) : kNavWalkOnly;
        if (next(1) < 0.3f) o.maxDrop = 100;
        if (next(1) < 0.5f) o.traversals = &mine;
        if (next(1) < 0.2f) o.throughObstacle = 20;
        const auto place = [&] { return m.corner(1 + uint32_t(next(float(m.areaCount()) - 1.01f)), 0) + Vec3{next(40) - 20, next(40) - 20, 0}; };
        // Many stand so close to something that only the thing itself is in their way, and not the room that others keep from it.
        // They may get to where a search that began elsewhere did not.
        const auto beside = [&] {
            const Aabb& b = boxes[std::min(size_t(next(float(o.obstacleCount))), o.obstacleCount - 1)];
            const float off = next(m.agentRadius()), along = next(1);
            const bool x = next(1) < 0.5f, far = next(1) < 0.5f;
            Vec3 at = b.min + (b.max - b.min) * along;
            (x ? at.x : at.y) = far ? (x ? b.max.x : b.max.y) + off : (x ? b.min.x : b.min.y) - off;
            return at.z = b.min.z, at;
        };
        const bool close = o.obstacleCount && next(1) < 0.5f;
        const Vec3 from = close ? beside() : place(), to = o.obstacleCount && next(1) < 0.2f ? beside() : place();
        NavScratch fresh;
        NavPath a, b;
        const uint64_t work = old.work;
        CHECK(m.findPath(from, to, o, old, a) == m.findPath(from, to, o, fresh, b));
        CHECK(a.complete == b.complete && a.seconds == b.seconds && a.points.size() == b.points.size());
        for (size_t i = 0; i < a.points.size() && i < b.points.size(); ++i) CHECK(lengthSq(a.points[i].position - b.points[i].position) == 0 && a.points[i].move == b.points[i].move && a.points[i].area == b.points[i].area);
        closeAndSooner += close && !b.points.empty() && old.work - work < fresh.work;
        CHECK(old.work - work <= fresh.work && old.floods.size() <= NavScratch::kFloods);
        // Who only wants one that ends near enough gets the same if there is one, and else either none or one that does not.
        o.within = next(300);
        CHECK(m.findPath(from, to, o, old, a) == b.complete);
        const bool near = !b.points.empty() && length(b.points.back().position - to) <= o.within;
        CHECK(!(b.complete || near) || (a.points.size() == b.points.size() && a.seconds == b.seconds));
        gaveUp += a.points.empty() && !b.points.empty();
        ++(b.complete ? some : none), before += 2 * fresh.work;
    }
    CHECK(none > 500 && some > 500 && gaveUp > 100 && closeAndSooner > 100 && old.work < before);
}

TEST(nav_grid_finds_what_a_plain_search_finds) {
    std::vector<Aabb> boxes;
    uint32_t seed = 7;
    const auto next = [&](float range) { return seed = seed * 1664525 + 1013904223, float(seed >> 12) / 1048576.0f * range; };
    for (int i = 0; i < 300; ++i) {
        const Vec3 at{next(5000) - 2500, next(900), next(300)};
        boxes.push_back({at, at + Vec3{next(400), next(90), next(90)}});
    }
    boxes.push_back(Aabb());
    NavGrid grid;
    grid.build(boxes.data(), boxes.size());
    for (int n = 0; n < 200; ++n) {
        const Vec3 low{next(6000) - 3000, next(1400) - 200, 0}, high = low + Vec3{next(300), next(300), 300};
        std::vector<bool> found(boxes.size());
        grid.any(low, high, [&](size_t i) { return found[i] = true, false; });
        for (size_t i = 0; i < boxes.size(); ++i)
            if (boxes[i].min.x <= high.x && boxes[i].max.x >= low.x && boxes[i].min.y <= high.y && boxes[i].max.y >= low.y) CHECK(found[i]);
    }
    CHECK(!grid.any({9000, 9000, 0}, {9100, 9100, 10}, [](size_t) { return true; }));
    grid.build(nullptr, 0);
    CHECK(!grid.any({-9000, -9000, 0}, {9100, 9100, 10}, [](size_t) { return true; }));
}

TEST(nav_walk) {
    const NavMesh m = makeMesh();
    CHECK(m.walkStraight({20, 20, 0}, {380, 180, 0}).reached);
    const NavWalk w = m.walkStraight({20, 150, 0}, {220, 380, 10});  // cuts the corner
    CHECK(!w.reached && w.area == 1);
    CHECK_NEAR(w.end.y, 200, 1);
    CHECK(m.walkStraight({300, 20, 0}, {300, 380, 10}).reached);  // up a step
    CHECK(!m.walkStraight({100, 100, 0}, {-100, 100, 50}).reached);
}

TEST(trace_boxes) {
    BcmModel w;
    w.chunks.push_back(boxChunk({100, -50, -50}, {110, 50, 50}, kContentsSolid | kContentsOpaque));
    w.chunks.push_back(boxChunk({200, -50, -50}, {210, 50, 50}, kContentsShotClip));
    TraceHit h;
    CHECK(traceSegment(w, {0, 0, 0}, {300, 0, 0}, kContentsSolid, h));
    CHECK_NEAR(h.position.x, 100, 0.01);
    CHECK_NEAR(h.normal.x, -1, 1e-4);
    CHECK(h.surfaceType == 5);
    CHECK(!lineOfSight(w, {0, 0, 0}, {300, 0, 0}));
    CHECK(lineOfSight(w, {150, 0, 0}, {300, 0, 0}));  // the second box only stops bullets
    CHECK(traceSegment(w, {150, 0, 0}, {300, 0, 0}, kShotContents, h));
    CHECK(lineOfSight(w, {0, 0, 60}, {300, 0, 60}));
    CHECK(lineOfSight(w, {0, 0, 0}, {90, 0, 0}));
    CHECK(!lineOfSight(w, {0, 0, 0}, {300, 0, 0}, kContentsOpaque));

    // The same through a tree: x > 150 holds chunk 1.
    BcmTreeNode n;
    n.axis = 0, n.dist = 150, n.child[0] = -2, n.child[1] = -1;
    w.tree.push_back(n);
    std::mt19937 rng(3);
    BcmModel flat = w;
    flat.tree.clear();
    for (int i = 0; i < 2000; ++i) {
        auto r = [&] { return float(rng() % 400) - 60.5f; };
        const Vec3 a{r(), r() - 100, r() - 100}, b{r(), r() - 100, r() - 100};
        TraceHit g;
        CHECK(traceSegment(w, a, b, kShotContents, h) == traceSegment(flat, a, b, kShotContents, g));
        CHECK_NEAR(h.fraction, g.fraction, 1e-5);
        // Up to a limit it is the same hit or none.
        const float nearer = float(rng() % 1000) / 1000;
        const bool all = traceSegment(w, a, b, kShotContents, g), some = traceSegment(w, a, b, kShotContents, h, nearer);
        CHECK(some == (all && g.fraction < nearer));
        if (some) CHECK(h.fraction == g.fraction && h.position.x == g.position.x && h.normal.x == g.normal.x);
    }
    CHECK(!traceSegment(w, {NAN, 0, 0}, {1, 0, 0}, kContentsSolid, h));
}

// Whether anything is in the way is searched for along less than the hit itself: only where the segment is, not in all
// between its ends. That must give the same.
TEST(sight_is_blocked_where_something_is_hit) {
    std::mt19937 rng(11);
    const auto r = [&](int n) { return float(int(rng() % unsigned(n)) - n / 2); };
    struct Thing {
        Vec3 lo, hi;
        size_t first;  // of its six faces
    };
    std::vector<Thing> things;
    BcmModel apart, whole;  // a chunk for each box, below a tree; and all in one, below its nodes
    BcmChunk all;
    for (int i = 0; i < 150; ++i) {
        const Vec3 lo{r(2000), r(2000), r(400)}, hi = lo + Vec3{20 + float(rng() % 90), 20 + float(rng() % 90), 20 + float(rng() % 90)};
        const BcmChunk c = boxChunk(lo, hi, i % 5 ? kContentsSolid | kContentsOpaque : uint32_t(kContentsShotClip));
        apart.chunks.push_back(c);
        things.push_back({lo, hi, all.polygons.size()});
        const auto v = uint16_t(all.vertices.size()), e = uint16_t(all.edges.size()), k = uint16_t(all.edgeRefs.size()), m = uint16_t(all.materials.size());
        all.vertices.insert(all.vertices.end(), c.vertices.begin(), c.vertices.end());
        for (const BcmEdge& d : c.edges) all.edges.push_back({{uint16_t(d.v[0] + v), uint16_t(d.v[1] + v)}});
        for (const uint16_t d : c.edgeRefs) all.edgeRefs.push_back(uint16_t(d + e));
        for (BcmPolygon p : c.polygons) p.firstEdge = uint16_t(p.firstEdge + k), p.material = decltype(p.material)(m), all.polygons.push_back(p);
        all.materials.push_back(c.materials[0]);
    }
    for (int i = 0; i < 3; ++i) all.bounds.min[i] = -1200, all.bounds.max[i] = 1200;
    // Halves along x, y and z in turn; what lies on both sides is in both.
    const std::function<uint16_t(std::vector<size_t>, int)> nodes = [&](std::vector<size_t> in, int depth) {
        const size_t at = all.nodes.size();
        all.nodes.emplace_back();
        if (in.size() < 3 || depth > 9) {
            all.nodes[at].firstRef = uint16_t(all.refs.size()), all.nodes[at].numPolygons = uint16_t(in.size() * 6);
            for (const size_t t : in)
                for (size_t f = 0; f < 6; ++f) all.refs.push_back(uint16_t(things[t].first + f));
            return uint16_t(at);
        }
        const int axis = depth % 3;
        std::vector<float> mids;
        for (const size_t t : in) mids.push_back((things[t].lo[axis] + things[t].hi[axis]) / 2);
        std::sort(mids.begin(), mids.end());
        const float dist = mids[mids.size() / 2];
        std::vector<size_t> sides[2];
        for (const size_t t : in) {
            if (things[t].hi[axis] >= dist) sides[0].push_back(t);
            if (things[t].lo[axis] <= dist) sides[1].push_back(t);
        }
        const uint16_t a = nodes(sides[0], depth + 1), b = nodes(sides[1], depth + 1);
        all.nodes[at].axis = axis, all.nodes[at].dist = dist, all.nodes[at].child[0] = a, all.nodes[at].child[1] = b;
        return uint16_t(at);
    };
    std::vector<size_t> every;
    for (size_t i = 0; i < things.size(); ++i) every.push_back(i);
    nodes(every, 0);
    CHECK(all.nodes.size() > 60);
    whole.chunks.push_back(all);
    int blocked = 0;
    for (int i = 0; i < 6000; ++i) {
        const Vec3 a{r(2400), r(2400), r(500)};
        Vec3 b{r(2400), r(2400), r(500)};
        if (i % 7 == 0) b.x = a.x;
        if (i % 11 == 0) b.y = a.y, b.z = a.z;
        if (i % 13 == 0) b = a + (b - a) * 0.02f;
        if (i % 17 == 0) b = a;
        for (const uint32_t what : {uint32_t(kSightContents), uint32_t(kShotContents)}) {
            TraceHit h, g;
            const bool hit = traceSegment(apart, a, b, what, h);
            CHECK(hit == traceSegment(whole, a, b, what, g));
            CHECK(hit == !lineOfSight(whole, a, b, what));
            CHECK(hit == !lineOfSight(apart, a, b, what));
            blocked += hit;
        }
    }
    CHECK(blocked > 2000 && blocked < 10000);
}
