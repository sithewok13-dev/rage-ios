// Empty cases out of guns.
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
