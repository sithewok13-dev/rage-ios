// Flags and banners, lamps that sway, and those who watch the races.
#include "engine/formats/decl.h"
#include "engine/game/play/jointed_part.h"
#include "engine/game/world/tests/world_rig.h"
#include "engine/game/cinematic/actors.h"
#include "engine/game/play/cloth.h"
#include "engine/game/play/tests/rig.h"

using namespace rig;

namespace {
Field fieldsOf(const std::string& text) {
    Rig r;
    r.files["entitydef/x"] = "{ edit = { " + text + " } }";
    const Field* f = r.assets.decls->entityDef("x");
    return f && f->child("edit") ? *f->child("edit") : Field();
}
const std::string kFlag = "clothSystem = \"flag\"; attachPoints = { num = 1; item[0] = { point = { z = -56; } clothAnchorType = \"ANCHOR_CORNER4\"; } }\n";
const std::string kFlagDecl = "{\n width 8\r height 8\r\n hspacing 8\n vspacing 16\n material red\r}";
const ClothSheet::Place kPole{{1000, 200, 300}, Axis::fromAngles(0, 0, 0)};

Vec3 fly(ClothSheet& s, double seconds, const std::vector<ClothSheet::Ball>& balls = {}) {
    Vec3 middle{0, 0, 0};
    int n = 0;
    for (int i = 0; i < int(seconds * 60); ++i) {
        s.step(kPole, balls, double(i) / 60);
        if (i > int(seconds * 30)) middle += s.knots().back() - kPole.origin, ++n;
    }
    return middle * (1 / float(std::max(1, n)));
}
}  // namespace

TEST(cloth_is_read_from_its_declaration) {
    Rig r;
    r.files["cloth/flag"] = kFlagDecl;
    const ClothShape s = clothShape(fieldsOf(kFlag + "heightOverride = 5; vSpacingOverride = 20;"), *r.assets.decls);
    CHECK(s.across == 8 && s.rows == 5 && s.acrossStep == 8 && s.rowStep == 20 && s.material == "red");
    CHECK(clothShape(fieldsOf("clothSystem = \"none\";"), *r.assets.decls).material.empty());
    CHECK(clothShape(fieldsOf(kFlag + "heightOverride = 60; widthOverride = 60;"), *r.assets.decls).material.empty());  // too many knots
    CHECK(clothShape(fieldsOf(kFlag + "heightOverride = -4;"), *r.assets.decls).rows == 2);
    const LoadOptions::ExtraMesh m = clothMesh(s);
    CHECK(m.mesh.vertices.size() == 80 && m.mesh.skin.size() == 80 && m.mesh.indices.size() == 7 * 4 * 12);
    CHECK(m.mesh.skin.back().joints[0] == 39);
}

TEST(a_flag_stands_in_the_wind_and_hangs_without) {
    ClothShape shape;
    shape.material = "red";
    const auto flag = [&](const std::string& more) { return ClothSheet(shape, fieldsOf(kFlag + more), {}); };
    ClothSheet calm = flag("");
    const Vec3 down = fly(calm, 6);
    CHECK(down.z < -56 - 60);  // the far corner
    ClothSheet windy = flag("useLocalGravity = true; localGravity = { z = -2; } useLocalWind = true; localWind = { x = 43; } localWindMinScale = 1;");
    const Vec3 out = fly(windy, 6);
    CHECK(out.x > 70 && out.z > -100);
    for (ClothSheet* s : {&calm, &windy}) {
        CHECK_NEAR(double(length(s->knots()[0] - kPole.origin)), 0, 0.01);
        CHECK_NEAR(double(length(s->knots()[7] - kPole.origin - Vec3{0, 0, -56})), 0, 0.01);
        for (size_t k = 8; k < 64; ++k) {
            const float away = length(s->knots()[k] - s->knots()[k - 8]);
            CHECK(away > 8 && away < 22);
        }
    }
    // The pose puts the mesh where the knots are.
    std::vector<PaletteMatrix> pose;
    windy.pose(1, pose);
    const LoadOptions::ExtraMesh m = clothMesh(shape);
    CHECK(pose.size() == 64);
    for (size_t k = 0; k < pose.size(); ++k) {
        const float* p = pose[k].m;
        const Vec3 v = m.mesh.vertices[k].position, at{p[0] * v.x + p[1] * v.y + p[2] * v.z + p[3], p[4] * v.x + p[5] * v.y + p[6] * v.z + p[7], p[8] * v.x + p[9] * v.y + p[10] * v.z + p[11]};
        CHECK_NEAR(double(length(at - windy.knots()[k])), 0, 0.05);
    }
}

TEST(cloth_makes_way_and_bears_strange_data) {
    ClothShape shape;
    shape.material = "red";
    ClothSheet s(shape, fieldsOf(kFlag), {});
    fly(s, 2);
    const ClothSheet::Ball ball{s.knots()[36], 25};
    s.step(kPole, {ball}, 2);
    CHECK(s.touched());
    fly(s, 1, {ball});
    for (const Vec3& k : s.knots()) CHECK(length(k - ball.at) > 24);
    const std::string odd = "attachPoints = { num = 3; item[0] = { point = { x = 1e39; } clothAnchorType = \"ANCHOR_CORNER2\"; } item[1] = { clothAnchorType = \"ANCHOR_CORNER2\"; } item[2] = { clothAnchorType = \"ODD\"; row = 1e12; } }"
                            " useLocalWind = true; localWind = { x = 1e39; } useLocalGravity = true; localWindList = { num = 1; item[0] = { time = -5; } }";
    ClothShape least;
    least.across = least.rows = 2;
    ClothSheet t(least, fieldsOf(odd), {});
    fly(t, 2);
    for (const Vec3& k : t.knots()) CHECK(isFinite(k));
}

TEST(swinging_things_sway_around_where_they_hang) {
    Rig r;
    CHECK(r.start(entity("lamp", "idFuncSwing", at(300, 0, 200) + "swingExtents = { pitch = 5; } swingSpeed = 2;\n") + entity("odd", "idFuncSwing", at(300, 0, 200) + "swingSpeed = 1e60; swingExtents = { yaw = 1e60; }\n")));
    float most = 0, least = 0;
    for (int i = 0; i < 300; ++i) {
        r.run(1.0 / 60);
        const Entity& e = *r.game->world().find("lamp");
        most = std::max(most, e.axis.x.z), least = std::min(least, e.axis.x.z);
        CHECK(length(e.origin - Vec3{300, 0, 200}) < 0.01f);
    }
    const float wide = std::sin(radians(5));
    CHECK_NEAR(double(most), double(wide), 0.002);
    CHECK_NEAR(double(least), -double(wide), 0.002);
    CHECK(isFinite(r.game->world().find("odd")->axis.x));
}

TEST(spectators_find_their_clip_in_the_web) {
    Rig r;
    r.files["animweb/crowd"] = "{ subWebs { subWeb \"default\" { node \"wave\" { } } subWeb \"seats\" { node \"clap\" { } } } }";
    const std::string web = "animWeb = \"crowd\"; ";
    CHECK(r.start(entity("one", "idRaceSpectator", at(300, 0, 0) + web + "idleAnim = \"Clap\";\n") + entity("two", "idRaceSpectator", at(300, 0, 0) + web + "idleAnim = \"none\";\n") +
                  entity("three", "idRaceSpectator", at(300, 0, 0))));
    const auto to = [&](const char* name) { return posedOf(r.game->world().find(name))->to; };
    CHECK(to("one") == "crowd/seats/clap" && to("two").empty() && to("three").empty());
    r.run(0.5);
}

TEST(what_only_stands_about_is_scenery) {
    rage::game::test::Rig r;
    using rage::game::test::entity;
    CHECK(r.load(entity("pipe", "idStaticEntity", "") + entity("fan", "idFuncRotate", "") + entity("ammo", "idProp_Moveable", "inventoryDecl = \"ammo/x\";") + entity("lift", "idMover", "") +
                 entity("grip", "idDynamicEntity", "bindInfo = { bindParent = \"lift\"; }") + entity("bolt", "idStaticEntity", "bindInfo = { bindParent = \"pipe\"; }") +
                 entity("glass", "idDynamicEntity", "damageable = true;") + entity("later", "idDynamicEntity", "bindInfo = { bindParent = \"lift\"; }", "lay/off") + entity("man", "idAI2", "")));
    for (const char* name : {"pipe", "fan", "bolt"}) CHECK(isScenery(r.world, *r.world.find(name)));
    for (const char* name : {"ammo", "lift", "grip", "glass", "man"}) CHECK(!isScenery(r.world, *r.world.find(name)));
    size_t off = 0;
    for (const rage::game::Entity& e : r.world.entities())
        if (e.name == "later") ++off, CHECK(!e.active && !isScenery(r.world, e));
    CHECK(off == 1);
}

// A gun on a dark floor is still seen, however the level wants it lit.
TEST(what_one_is_to_take_is_lit_like_the_rest) {
    rage::game::test::Rig r;
    using rage::game::test::entity;
    const std::string own = "renderModelInfo = { privateLightOnly = true; } ";
    CHECK(r.load(entity("switch", "idMover", own) + entity("plain", "idMover", "") + entity("bolts", "idProp_Moveable", own + "inventoryDecl = \"ammo/x\";") + entity("bow", "idMover", own + "scriptObject = { s_InventoryItem = \"ammo/x\"; }")));
    CHECK(hasOwnLamps(*r.world.find("switch")));
    for (const char* name : {"plain", "bolts", "bow"}) CHECK(!hasOwnLamps(*r.world.find(name)));
}
