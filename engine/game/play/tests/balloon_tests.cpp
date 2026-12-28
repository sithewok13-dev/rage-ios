// Balloons that come along a path and burst.
#include "engine/game/play/tests/rig.h"

using namespace rig;

namespace {
std::string balloon(const std::string& more) { return entity("balloon", "idSplineFollower", at(900, 300, 80) + "targets = { num = 1; item[0] = \"way\"; } explodeAtEndOfSplineFlag = true; moveSpeed = 1.2; " + more); }
const std::string kWay = entity("way", "idSplinePath", "controlPoints = { num = 2; item[0] = { x = 900; y = 200; z = 80; } item[1] = { x = 900; y = 0; z = 280; } }");
const std::string kShow = entity("show", "idTarget_Show", "targets = { num = 1; item[0] = \"balloon\"; }");
}  // namespace

TEST(a_balloon_comes_along_its_path_and_bursts) {
    Rig r;
    CHECK(r.start(balloon("damageDecl = NULL; flags = { hide = true; }") + kWay + kShow));
    const auto there = [&] { const Entity* e = r.game->world().find("balloon"); return e && e->present() ? e : nullptr; };
    r.run(2);
    CHECK(!there());  // not before it is shown
    r.game->world().activateByName("show", kNoEntity);
    r.run(2);
    CHECK(there() && there()->origin.y < 200 && there()->origin.y > 100);
    const float health = r.game->hud().health;
    r.run(5);
    CHECK(!there() && r.game->hud().health == health);
}

TEST(a_balloon_that_would_harm_is_left_alone) {
    Rig r;
    CHECK(r.start(balloon("damageDecl = \"damage/bomb\"; detonationPlayerDistance = 4000;") + kWay));
    r.run(8);
    const Entity* const e = r.game->world().find("balloon");
    CHECK(e && e->present() && e->origin.y == 300);
}

TEST(a_balloon_that_is_hit_bursts) {
    Rig r;
    CHECK(r.start(balloon("health = 15;") + kWay));
    r.run(0.5);
    const Entity* const e = r.game->world().find("balloon");
    CHECK(e && e->present() && e->target);
    if (!e) return;
    const EntityId id = e->id;
    r.game->world().strike(id, {10, "", kNoEntity});
    r.run(0.1);
    CHECK(r.game->world().get(id) && r.game->world().get(id)->present());
    r.game->world().strike(id, {10, "", kNoEntity});
    r.run(0.1);
    CHECK(!r.game->world().get(id) || !r.game->world().get(id)->present());
}
