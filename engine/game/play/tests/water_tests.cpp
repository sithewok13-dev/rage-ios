// What disturbs water.
#include "engine/formats/bmodel.h"
#include "engine/game/play/tests/rig.h"

using namespace rig;

namespace {
std::vector<Vec4> rings(Rig& r) {
    DynamicFrame frame;
    r.game->draw(frame);
    return frame.rings;
}
}  // namespace

TEST(a_sheet_of_water_knows_where_it_is) {
    WaterModel m;
    CHECK(waterSheet(m).rows == 0);
    m.spacing = 8, m.model.surfaces.resize(1);
    CHECK(waterSheet(m).rows == 0 || !waterSheet(m).covers(0, 0));
    ModelSurface& s = m.model.surfaces[0];
    s.vertices.resize(6);
    for (int i = 0; i < 6; ++i) s.vertices[size_t(i)].position[0] = float(i % 3) * 8 - 8, s.vertices[size_t(i)].position[1] = float(i / 3) * 8, s.vertices[size_t(i)].position[2] = 5, s.vertices[size_t(i)].color[3] = i % 3 == 2 ? 0 : 255;
    s.indices = {0, 1, 3, 1, 4, 3, 1, 2, 4, 2, 5, 4};
    const WaterSheet w = waterSheet(m);
    CHECK(w.columns == 3 && w.rows == 2 && w.min.z == 5);
    CHECK(w.covers(-8, 0) && w.covers(1, 8) && !w.covers(8, 0) && !w.covers(-20, 0) && !w.covers(0, 20));
    s.vertices[0].position[0] = -1e30f;
    CHECK(waterSheet(m).rows == 0);
}

TEST(rings_run_over_water_and_nowhere_else) {
    Rig r;
    CHECK(r.start(entity("pool", "idStaticWaterEntity", at(400, 0, 0) + "clipModelInfo = { clipModelName = \"test/box\"; }\n") +
                  entity("drip", "idWaterRippleEmitter", at(410, 0, 0) + "rippleSpeed = 40; rippleFade1 = 2; rippleType = \"RIPPLETYPE_RIPPLE_DECAY\";\n")));
    ClipVolume v;
    CHECK(r.game->assets().volumes("test/box", v));
    const Aabb box = v.bounds({}, {});
    const Vec3 middle = Vec3{400, 0, 0} + (box.min + box.max) * 0.5f;
    const float top = box.max.z;
    r.game->shotWent({middle.x + 2000, 0, top + 50}, {middle.x + 2000, 0, top - 50});
    CHECK(rings(r).empty());
    r.game->shotWent({middle.x, middle.y, top + 50}, {middle.x, middle.y, top + 10});
    CHECK(rings(r).empty());
    r.game->shotWent({middle.x, middle.y, top + 50}, {middle.x, middle.y, top - 1});
    const std::vector<Vec4> one = rings(r);
    CHECK(one.size() == 1);
    if (one.size() == 1) CHECK_NEAR(one[0].x, middle.x, 1);
    r.run(0.2);
    if (one.size() == 1) CHECK(rings(r)[0].z > one[0].z && rings(r)[0].w < one[0].w);
    r.run(2);  // the shot's is over; what drips does so every few seconds
    bool dripped = false;
    for (int i = 0; i < 6; ++i) r.run(0.5), dripped = dripped || (!rings(r).empty() && rings(r).back().x == 410);
    CHECK(dripped);
    for (int i = 0; i < 200; ++i) r.game->shotWent({middle.x, middle.y, top + 50}, {middle.x, middle.y, top - 1}), r.run(1.0 / 60);
    CHECK(rings(r).size() == kMostRings);
}

TEST(a_level_without_water_has_no_rings) {
    Rig r;
    CHECK(r.start(entity("drip", "idWaterRippleEmitter", at(100, 0, 0))));
    r.game->shotWent({100, 0, 50}, {100, 0, -50});
    r.run(3);
    CHECK(rings(r).empty());
}
