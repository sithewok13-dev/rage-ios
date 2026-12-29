// Shots without a shooter, a slow beginning, and turning to who speaks.
#include "engine/game/play/tests/rig.h"

using namespace rig;

TEST(staged_shots_are_heard_and_harm_nobody) {
    Rig r;
    r.files["weapon/weapon/loud"] = "{ edit = { initialAmmoDecl = \"ammo/a\"; validAmmoClips = { num = 1; item[0] = { validAmmoDecl = \"ammo/a\"; clipSize = 6; } } firingInterval = 200; maxRange = 4000; fireSound = \"bang\"; } }";
    // Right through where the player stands.
    CHECK(r.start(entity("end", "idInfo", at(300, 0, 40)) + entity("from", "idInfo", at(-300, 0, 40)) +
                  entity("shots", "idTarget_DummyFire", at(300, 0, 40) + "targets = { num = 1; item[0] = \"from\"; } weaponDecl = \"weapon/loud\"; numShots = 3;") +
                  entity("empty", "idTarget_DummyFire", at(300, 0, 40))));
    r.run(1);
    WeaponDef gun;
    CHECK(readWeapon(*r.assets.decls, "weapon/loud", gun));
    r.game->takeSounds();
    int heard = 0;
    const auto count = [&](double seconds) {
        for (int i = 0; i < int(seconds * 60); ++i) {
            r.run(1 / 60.0);
            for (const SoundCue& c : r.game->takeSounds()) heard += !gun.shotSound.empty() && c.sound == gun.shotSound;
        }
    };
    const float health = r.game->hud().health;
    r.game->world().activateByName("empty", kNoEntity);
    count(1);
    CHECK(heard == 0);
    r.game->world().activateByName("shots", kNoEntity);
    count(3);
    CHECK(heard == (gun.shotSound.empty() ? 0 : 3));
    CHECK(r.game->hud().health == health);
}

TEST(a_level_may_come_up_slowly) {
    Rig usual, slow;
    CHECK(usual.start("") && slow.start(entity("comes", "idInfoLevelFadeIn", at(0, 0, 0) + "fadeInMS = 2000;")));
    CHECK(usual.game->hud().fade == 0);
    slow.run(1);
    CHECK_NEAR(slow.game->hud().fade, 0.5, 0.05);
    slow.run(1.1);
    CHECK(slow.game->hud().fade == 0);
}

TEST(one_turns_to_who_speaks) {
    for (int n = 0; n < 4; ++n) {
        const float shaking = n % 2 ? 0.3f : 1;
        const bool later = n >= 2;  // she comes with a layer
        Rig r;
        r.files["job/jobs/fetch"] = "{ edit = { jobName = \"fetch\"; } }";
        r.files["aiplayerinteraction/talk/ann"] = "{ edit = { interactList = { num = 1; item[0] = { interactName = \"fetch\"; interactionJob = \"jobs/fetch\"; interactionJobVO = { jobOfferVO = \"vo/a\"; } } } } }";
        Story story(*r.assets.decls);
        story.newGame("game/test", "start");
        GameOptions o;
        o.story = &story;
        std::string ann = entity("ann", "idAI2", at(90, 0, 0) + "faction = { myFaction = \"faction/settlers\"; } aiEditable = { interactions = { playerInteraction = \"talk/ann\"; interactionCameras = { num = 1; item[0] = \"camera\"; } } }");
        if (later) ann.insert(ann.find('{') + 1, "\nlayers { \"later\" }");
        CHECK(r.start(ann +
                          entity("camera", "idInteractionCamera", at(20, 0, 60) + "targets = { num = 1; item[0] = \"there\"; }") + entity("there", "idInfo", at(90, 40, 60)), o));
        r.game->senses().setShaking(shaking);
        if (later) r.run(0.1), r.game->world().changeLayers({}, {"later"});
        r.run(0.5);
        GameInput use;
        use.use = true;
        r.run(1 / 60.0, use);
        r.run(1);
        if (shaking < 1) CHECK_NEAR(r.game->yaw(), 0, 0.01);
        else CHECK_NEAR(r.game->yaw(), std::atan2(40.0f, 90.0f), 0.05);
    }
}

// A script has the player look at somebody, once, and only who is near.
TEST(a_script_turns_the_players_head) {
    for (const bool near : {true, false}) {
        Rig r;
        r.assets.script = "void look( entity activatedEntity, entity activator ) { $camera.interactActivate( $player1, $there ); }\nvoid done( entity activatedEntity, entity activator ) { $camera.deactivate(); }";
        CHECK(r.start(entity("world", "idWorldspawn", "") + entity("camera", "idInteractionCamera", at(20, 0, 60)) + entity("there", "idInfo", near ? at(90, 40, 60) : at(900, 400, 60)) + entity("looks", "idTarget_Count", "call = \"look\";") +
                      entity("done", "idTarget_Count", "call = \"done\";")));
        r.run(0.5);
        r.game->world().activateByName("looks", r.game->world().player());
        r.run(1);
        CHECK_NEAR(r.game->yaw(), near ? std::atan2(40.0f, 90.0f) : 0.0f, 0.05);
        r.game->world().activateByName("done", r.game->world().player());
        r.run(0.2);
        CHECK(r.logged("does not know") == 0);
    }
}
