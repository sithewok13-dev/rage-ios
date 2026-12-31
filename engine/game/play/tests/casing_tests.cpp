// Empty cases out of guns.
#include "engine/anim/md6_def.h"
#include "engine/game/play/tests/rig.h"

using namespace rig;

TEST(empty_cases_fall_and_lie_there_for_a_while) {
    Rig r;
    r.files["breakable/brass"] = "{ model models/brass.lwo gravity 0 0 -750.0 }";
    r.files["weapon/thrower"] = "{ edit = { shellEmitter = { breakableEmitter = \"breakable/brass\"; deltaAngle = 10; } } }";
    r.assets.props["models/brass.lwo#0"] = 77;
    CHECK(r.start(""));
    const auto cases = [&] {
        DynamicFrame frame;
        r.game->draw(frame);
        std::vector<Vec3> out;
        for (const DynamicInstance& i : frame.world)
            if (i.mesh == 77) out.push_back({i.transform.m[12], i.transform.m[13], i.transform.m[14]});
        return out;
    };
    r.run(0.5);
    WeaponDef w, none;
    w.casing = "models/brass.lwo#0", w.casingSpread = 0.1f;
    const Vec3 hand = r.game->playerEye() + Vec3{40, 0, 0};
    r.game->throwCase(none, hand, {0, -1, 0});
    r.run(1.0 / 60);
    CHECK(cases().empty());
    r.game->throwCase(w, hand, {0, -1, 0.4f});
    r.run(0.1);
    std::vector<Vec3> c = cases();
    CHECK(c.size() == 1 && c[0].y < hand.y - 5);
    r.run(3);
    c = cases();
    CHECK(c.size() == 1);
    if (c.size() == 1) CHECK_NEAR(double(c[0].z), double(r.game->playerFeet().z), 2.0);
    r.run(0.5);
    const std::vector<Vec3> later = cases();
    CHECK(later.size() == 1 && c.size() == 1 && length(later[0] - c[0]) < 0.01f);
    for (int i = 0; i < 90; ++i) r.game->throwCase(w, hand, {0, -1, 0.4f}), r.run(1.0 / 60);
    CHECK(cases().size() > 10 && cases().size() <= 24);
    r.run(13);
    CHECK(cases().empty());
}

// Along the x of the tag at the port of the gun, read as the data writes it.
TEST(empty_cases_leave_by_the_port_of_the_gun) {
    Rig r;
    r.files["breakable/brass"] = "{ model models/brass.lwo }";
    r.files["ammo/ammo/r"] = "{ edit = { projectileDecl = \"r\"; } }";
    r.files["weapon/weapon/spitter"] =
        "{ edit = { handsModelMD6 = \"weapons/spitter.md6\"; initialAmmoDecl = \"ammo/r\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/r\"; clipSize = 30; } } firingInterval = 100; automatic = true;"
        " shellEmitter = { breakableEmitter = \"brass\"; deltaAngle = 1; } } }";
    r.assets.props["models/brass.lwo#0"] = 77;
    const auto model = [&](const std::string& name, uint32_t mesh, const char* text) {
        auto m = std::make_shared<CharacterModel>();
        std::string error;
        CHECK(parseMd6Def(text, m->model.def, error));
        m->def = m->model.def.name = name, m->mesh = mesh;
        m->model.skeleton.names.emplace_back("origin"), m->model.skeleton.parents.push_back(-1), m->model.skeleton.bind.push_back({{}, {}, {1, 1, 1}}), m->model.skeleton.inverseBind.emplace_back();
        r.assets.models[name] = m;
    };
    model("player/fp_hands.md6", 5, "{\nprops {\nprop \"weapons/spitter.md6\" {\ntag \"RightHand\" {\ntrans ( 20 -5 -5 )\nrot ( 0 0 0 1 )\nparent \"origin\"\n}\n}\n}\n}");
    // Written like this the x of the port goes to the right.
    model("weapons/spitter.md6", 6, "{\nprops {\nprop \"_info\" {\ntag \"shelleject_left\" {\ntrans ( 2 0 2 )\nrot ( 0 0 0.7071068 0.7071068 )\nparent \"origin\"\n}\n}\n}\n}");
    CHECK(r.start(""));
    r.game->give("weapon/spitter", 1), r.game->give("ammo/r", 60);
    CHECK(r.game->selectWeapon("weapon/spitter"));
    DynamicFrame frame;
    r.run(3);
    r.game->draw(frame);
    GameInput in;
    in.fire = true;
    r.run(0.05, in);
    r.run(0.1);
    r.game->draw(frame);
    int seen = 0;
    for (const DynamicInstance& i : frame.world)
        if (i.mesh == 77) ++seen, CHECK(i.transform.m[13] < r.game->playerEye().y - 8);
    CHECK(seen == 1);
}
