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

namespace {
// One that harms: 900 ahead of the player, and it does not move by itself.
std::string bomb(const std::string& name, int y, const std::string& more = "") {
    return entity(name, "idSplineFollower", at(900, y, 60) + "damageDecl = \"damage/bomb\"; health = 15; moveSpeed = 0; drawnToPlayerSpeed = 100; drawnToPlayerDistance = 2222; detonationPlayerDistance = 450; preExplosionTime = 1500; " + more);
}
void harms(Rig& r) { r.files["damage/damage/bomb"] = "{ edit = { maxDamage = 100; radius = 600; playerDamageScale = 0.5; } }"; }
float away(Rig& r, const char* name) {
    const Entity* const e = r.game->world().find(name);
    return e && e->present() ? length(e->origin - r.game->playerEye()) : -1;
}
}  // namespace

TEST(a_bomb_is_drawn_to_the_player_warns_and_goes_off) {
    Rig r;
    harms(r);
    CHECK(r.start(bomb("bomb", 0)));
    r.run(3);
    CHECK(away(r, "bomb") > 560 && away(r, "bomb") < 640 && r.logged("bomb warns") == 0);
    const float health = r.game->hud().health;
    r.run(2.4);
    CHECK(r.logged("bomb warns") == 1 && away(r, "bomb") > 440 && r.game->hud().health == health);  // and stays where it is
    r.run(1);
    CHECK(away(r, "bomb") < 0 && r.logged("bomb goes off") == 1 && r.game->hud().health < health);
}

TEST(a_bomb_draws_near_only_where_it_sees_the_player) {
    Rig r({{{600, -900, 0}, {640, 900, 900}}});
    harms(r);
    CHECK(r.start(bomb("bomb", 0)));
    r.run(8);
    CHECK(away(r, "bomb") > 880 && r.logged("bomb warns") == 0);
}

TEST(a_bomb_goes_no_further_off_than_it_may) {
    Rig r;
    harms(r);
    CHECK(r.start(bomb("bomb", 0, "maxHorizontalSplineDistance = 100;")));
    r.run(8);
    CHECK(away(r, "bomb") > 780 && away(r, "bomb") < 830);
}

TEST(a_bomb_can_be_shot_from_afar) {
    Rig r;
    harms(r);
    CHECK(r.start(bomb("bomb", 0)));
    r.game->give("weapon/pistol"), r.game->give("ammo/a", 30);
    r.run(1);
    const auto all = r.game->targets();
    CHECK(all.size() == 1 && all[0]->hostile());
    const float health = r.game->hud().health;
    for (int i = 0; i < 4 && away(r, "bomb") > 0; ++i) r.shoot(r.game->world().find("bomb")->origin);
    CHECK(away(r, "bomb") < 0 && r.logged("bomb is shot") == 1 && r.game->hud().health == health && r.game->targets().empty());
}

// Four within a moment nobody could shoot, nor live through.
TEST(of_several_bombs_one_warns_at_a_time) {
    Rig r;
    harms(r);
    CHECK(r.start(bomb("bomb1", 0) + bomb("bomb2", 40) + bomb("bomb3", -40)));
    r.run(5.5);
    CHECK(r.logged(" warns") == 1);
    r.run(1.7);
    CHECK(r.logged(" goes off") == 1);  // and took none along
    r.run(1.4);
    CHECK(r.logged(" warns") == 2);
    r.run(3);
    CHECK(r.logged(" warns") == 3);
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
