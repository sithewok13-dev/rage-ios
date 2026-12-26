#include "engine/game/play/static_solids.h"
#include "engine/ai/nav/world_trace.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

std::string thing(const std::string& name, int x, int y, int z, const std::string& more) {
    return entity(name, "idStaticEntity", at(x, y, z) + more);
}

}  // namespace

TEST(wrecks_and_houses_of_a_level_are_solid) {
    std::string text = "Version 3\n" + thing("turned", 500, 0, 0, facing(0, 1) + "clipModelInfo = { type = \"CLIPMODEL_CUSTOM\"; clipModelName = \"test/plank\"; } renderModelInfo = { model = \"test/other\"; }") +
                       thing("own", 0, 500, 0, "clipModelInfo = { type = \"CLIPMODEL_RENDERMODEL\"; } renderModelInfo = { model = \"test/plank\"; }") +
                       thing("air", -500, 0, 0, "clipModelInfo = { type = \"CLIPMODEL_NONE\"; } renderModelInfo = { model = \"test/plank\"; }") + thing("lost", 0, -500, 0, "renderModelInfo = { model = \"test/none\"; }") +
                       entity("mover", "idMover", at(0, -700, 0) + "renderModelInfo = { model = \"test/plank\"; }");
    int read = 0;
    const auto models = [&](const std::string& name, BcmModel& out) {
        ++read;
        if (name != "test/plank") return false;
        out = boxes({{{-10, -100, 0}, {10, 100, 60}}});
        return true;
    };
    BcmModel w = boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}});
    addStatics(w, text, models);
    CHECK(w.chunks.size() == 3 && read == 2);
    TraceHit h;
    const auto top = [&](float x, float y) { return traceSegment(w, {x, y, 300}, {x, y, -40}, kContentsSolid, h) ? h.position.z : -1; };
    CHECK(std::fabs(top(590, 0) - 60) < 0.1f && std::fabs(top(500, 90)) < 0.1f);  // it lies across
    CHECK(std::fabs(top(0, 590) - 60) < 0.1f && std::fabs(top(0, 390)) < 0.1f);
    CHECK(std::fabs(top(-500, 0)) < 0.1f && std::fabs(top(0, -700)) < 0.1f);
}

TEST(a_level_full_of_them_is_searched_through_its_tree) {
    std::mt19937 rng(5);
    const auto r = [&](int n) { return float(int(rng() % unsigned(2 * n + 1)) - n); };
    BcmModel w = boxes({{{-2000, -2000, -50}, {2000, 2000, 0}}});
    BcmTreeNode root;
    root.axis = 0, root.dist = 0, root.child[0] = root.child[1] = -1;
    w.tree.push_back(root);
    std::vector<Box> many;
    for (int i = 0; i < 12; ++i) {
        const Vec3 m{r(80), r(80), r(80)};
        many.push_back({m - Vec3{12, 8, 20}, m + Vec3{12, 8, 20}});
    }
    const BcmModel heap = boxes(many);
    for (int i = 0; i < 90; ++i) {
        LevelEntity e;
        e.position = {r(1500), r(1500), r(200)};
        const Axis a = Axis::fromAngles(r(40), r(180), r(40));
        e.axis = {{{a.x.x, a.x.y, a.x.z}, {a.y.x, a.y.y, a.y.z}, {a.z.x, a.z.y, a.z.z}}};
        addStatic(w, heap, e);
    }
    joinStatics(w, 1);
    BcmModel flat = w;
    flat.tree.clear();
    for (BcmChunk& c : flat.chunks) {  // and without the trees inside
        BcmNode all;
        all.numPolygons = uint16_t(c.polygons.size());
        c.nodes.assign(1, all), c.refs.clear();
        for (size_t i = 0; i < c.polygons.size(); ++i) c.refs.push_back(uint16_t(i));
    }
    int hits = 0;
    for (int i = 0; i < 3000; ++i) {
        const Vec3 a{r(1700), r(1700), r(300)}, b{r(1700), r(1700), r(300)};
        TraceHit g, h;
        const bool one = traceSegment(w, a, b, kContentsSolid, g), two = traceSegment(flat, a, b, kContentsSolid, h);
        CHECK(one == two && std::fabs(g.fraction - h.fraction) < 1e-5f);
        hits += one;
    }
    CHECK(hits > 500);
}

TEST(rubbish_does_not_get_into_the_level) {
    BcmModel w;
    LevelEntity e;
    e.position = {NAN, 0, 0};
    addStatic(w, boxes({{{0, 0, 0}, {1, 1, 1}}}), e);
    joinStatics(w, 0);
    CHECK(w.chunks.empty() && w.tree.empty());
    e.position = {90000, 0, 0};  // beyond what the bounds of a polygon hold
    addStatic(w, boxes({{{0, 0, 0}, {1, 1, 1}}}), e);
    addStatic(w, BcmModel(), e);
    joinStatics(w, 0);
    TraceHit h;
    CHECK(w.chunks.size() == 1 && !traceSegment(w, {0, 0, 5}, {0, 0, -5}, kContentsSolid, h));
}

TEST(things_are_as_large_as_they_look) {
    BcmModel m = boxes({{{0, -6, 0}, {64, 2, 128}}});
    scaleModel(m, {2, -1, 1.5f});  // the second is nonsense
    const auto shape = makeShape(std::move(m));
    CHECK(shape != nullptr);
    const Aabb b = shape->mesh.bounds();
    CHECK(std::fabs(b.max.x - 128) < 0.01f && std::fabs(b.min.y + 6) < 0.01f && std::fabs(b.max.z - 192) < 0.01f);
    TraceHit h;
    CHECK(traceSegment(shape->model, {120, 0, 400}, {120, 0, 0}, kContentsSolid, h) && std::fabs(h.position.z - 192) < 0.01f);
}
