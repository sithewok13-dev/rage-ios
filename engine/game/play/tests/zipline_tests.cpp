// The cable of a zipline, and the ride below it.
#include "engine/game/play/tests/rig.h"
#include "engine/game/play/zipline.h"

using namespace rig;

namespace {
const std::string kLine = "ziplinePathParams = { travelPath = \"way\"; slackPath = \"loose\"; cableMaterial = \"steel\"; diameter = 2; cableDivisions = 5; endDist = 75; }\n";
std::string path(const char* name, const char* middle) {
    return entity(name, "idSplinePath", std::string("type = \"NURBS\"; controlPoints = { num = 3; item[0] = { x = 130; y = 0; z = 900; } item[1] = { ") + middle + " } item[2] = { x = 2130; y = 0; z = 400; } }");
}
}  // namespace

TEST(a_zipline_hangs_and_is_ridden_along_its_cable) {
    Rig r;
    CHECK(r.start(entity("line", "idProp_Zipline", at(130, 0, 80) + kLine) + path("way", "x = 1000; y = 0; z = 200;") + path("loose", "x = 1000; y = 0; z = 500;")));
    const auto find = [&](const std::string& n) -> const Entity* { return r.game->world().find(n); };
    const Entity* const line = find("line");
    CHECK(line != nullptr);
    if (!line) return;
    const Zipline z = readZipline(line->fields, find);
    CHECK(z.material == "steel" && z.sides == 5 && z.radius == 1 && z.endsBefore == 75);
    CHECK_NEAR(z.at(0, 0).z, 900, 0.1);
    CHECK_NEAR(z.at(1, 1).x, 2130, 0.1);
    CHECK(z.at(0.5f, 1).z < z.at(0.5f, 0).z - 50);

    // Never far from a pixel wide, and never thinner than it is.
    std::vector<PaletteMatrix> rings;
    z.pose(1, {130, 0, 900}, 1 / 500.0f, rings);
    CHECK(rings.size() == size_t(Zipline::kRings));
    const auto width = [&](size_t i) { return length(Vec3{rings[i].m[1], rings[i].m[5], rings[i].m[9]}); };
    CHECK_NEAR(width(0), 1, 1e-3);
    CHECK(width(127) > 2.4f && width(127) < 2.7f);

    // Below the cable all the way, let down between the ends.
    const std::vector<Vec3> way = z.ride(86);
    CHECK(way.size() > 20);
    for (size_t i = 0; i + 1 < way.size(); ++i) CHECK(length(way[i + 1] - way[i]) < 90);
    CHECK_NEAR(way.front().z, 900 - 94, 0.1);
    const Vec3 half = way[way.size() / 2];
    float cable = 0, best = 1e9f;
    for (float s = 0; s <= 1; s += 0.001f)
        if (const Vec3 p = z.at(s, 1); std::fabs(p.x - half.x) < best) best = std::fabs(p.x - half.x), cable = p.z;
    CHECK_NEAR(cable - half.z, 86 + 130, 2);

    const LoadOptions::ExtraMesh m = cableMesh("steel", 5);
    CHECK(m.mesh.vertices.size() == 128 * 6 && m.mesh.skin.size() == m.mesh.vertices.size() && m.mesh.indices.size() == 127 * 5 * 6);
    for (uint32_t i : m.mesh.indices) CHECK(i < m.mesh.vertices.size());
}

TEST(a_zipline_bears_strange_data) {
    Rig r;
    CHECK(r.start(entity("none", "idProp_Zipline", "ziplinePathParams = { travelPath = \"nowhere\"; cableMaterial = \"steel\"; }") +
                  entity("odd", "idProp_Zipline", "ziplinePathParams = { travelPath = \"point\"; cableMaterial = \"Textures/Common/NoDraw\"; diameter = 1e30; cableDivisions = -4; }") +
                  entity("point", "idSplinePath", "controlPoints = { num = 1; item[0] = { x = 5; } }")));
    const auto find = [&](const std::string& n) -> const Entity* { return r.game->world().find(n); };
    for (const char* name : {"none", "odd"}) {
        const Zipline z = readZipline(find(name)->fields, find);
        CHECK(z.taut.empty() && z.ride(86).empty());
    }
    CHECK(cableMaterial(find("odd")->fields).empty() && cableSides(find("odd")->fields) == 3);
    DynamicFrame frame;
    r.game->draw(frame);
}
