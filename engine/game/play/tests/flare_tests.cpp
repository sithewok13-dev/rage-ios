// Lamps and the sun on the lens.
#include "engine/game/play/level_effects.h"
#include "engine/game/play/tests/rig.h"

using namespace rig;

TEST(a_lamp_in_sight_flares) {
    Rig r;
    r.files["flare/lamp"] = "{ edit = { subflares = { num = 3; item[0] = { width = 0.3; height = 0.2; color = { x = 1; } mtr = \"glare\"; } item[1] = { width = 0.1; height = 0.1; position = 2; color = { y = 1; } mtr = \"glare\"; }"
                            " item[2] = { width = 9; height = 9; color = { y = 1; } mtr = \"glare\"; } } } }";
    const Field* decl = r.assets.decls->find("flare", "lamp");
    FlareDef def;
    CHECK(decl && readFlare(*decl, def) && def.parts.size() == 3 && !readFlare(*r.assets.decls->find("entitydef", "none"), def));
    readFlare(*decl, def);
    r.assets.effectDecls.addFlare("lamp", def);
    r.assets.effectDecls.addFlare("sunflare", (def.sun = true, def));
    // Its picture is material 7.
    Scene scene;
    scene.materials.resize(8);
    scene.materials[7].albedoTexture = 0, scene.materials[7].alphaMode = AlphaMode::Blend;
    Mesh m;
    m.name = std::string(kSpriteMeshes) + "glare";
    m.submeshes.emplace_back();
    m.submeshes[0].material = 7;
    scene.meshes.push_back(m);
    r.assets.particles.addMark("glare"), r.assets.particles.bind(scene);
    const auto lamp = [](const char* name, const std::string& where, const std::string& more = "declFlare = \"lamp\";\n") { return entity(name, "idLensFlare", where + more); };
    // A rock that is marked only as what stops bullets hides one like any wall.
    r.assets.solids.build(boxes({{{-5000, -5000, -50}, {5000, 5000, 0}}, {{2000, -5000, 0}, {2050, 5000, 500}}, {{400, 200, 0}, {420, 400, 500}, kContentsShotClip}}));
    CHECK(r.start(lamp("rock", at(600, 400, 90)) + lamp("on", at(600, 60, 90)) + lamp("off", at(600, -60, 90), "declFlare = \"lamp\"; startOff = true;\n") + lamp("walled", at(2500, 0, 90)) + lamp("behind", at(-600, 0, 90)) +
                  lamp("nothing", at(500, 0, 90), "declFlare = \"unknown\";\n") + lamp("sun", at(-80, -400, 3104), "declFlare = \"sunflare\";\n") +
                  entity("light", "idLight", "lightType = \"LIGHT_PARALLEL\"; lightCenter = { x = 0; y = 100; z = 100; }\n")));
    std::vector<Sprite> seen;
    const auto count = [&] {
        DynamicFrame frame;
        r.game->draw(frame);
        seen.clear();
        for (const Sprite& s : frame.sprites)
            if (s.onLens) seen.push_back(s);
        return seen.size();
    };
    r.run(1);
    CHECK(count() == 2);  // without the one that would be larger than the picture
    if (seen.size() == 2) {
        const GameView v = r.game->picture();
        const float left = dot(seen[0].position - v.eye, rightFromYaw(v.yaw)), right = dot(seen[1].position - v.eye, rightFromYaw(v.yaw));
        CHECK(left < 0 && right > 0);
        CHECK_NEAR(double(left), -double(right), 0.001);  // mirrored at the middle
        CHECK(seen[0].material == 7 && seen[0].glow == 1);
    }
    r.game->world().activateByName("off", r.game->world().player()), r.run(1);
    CHECK(count() == 4);
    r.game->world().activateByName("on", r.game->world().player()), r.game->world().activateByName("off", r.game->world().player()), r.run(1);
    CHECK(count() == 0);
    GameInput in;
    in.yaw = kPi / 2, in.pitch = kPi / 4;  // to the sun
    r.run(1.0 / 60, in), r.run(1);
    CHECK(count() == 2);
}

TEST(the_flare_of_an_effect_comes_and_goes_with_it) {
    Rig r;
    FlareDef def;
    def.parts.push_back({"glare", 0.3f, 0.2f, 0, 1, 1, 1, 1, {0.5f, 1, 1}});
    r.assets.effectDecls.addFlare("glow", def);
    Scene scene;
    scene.materials.resize(1);
    scene.materials[0].albedoTexture = 0, scene.materials[0].alphaMode = AlphaMode::Blend;
    Mesh m;
    m.name = std::string(kSpriteMeshes) + "glare";
    m.submeshes.emplace_back();
    scene.meshes.push_back(m);
    r.assets.particles.addMark("glare"), r.assets.particles.bind(scene);
    FxDef fx;
    std::string error;
    // The second fades by 100 from here, the third is a flash and the fourth is not known.
    CHECK(parseFx("{\n {\n duration 2.0\n fadeIn 0.5\n fadeOut 2.0\n looping 1\n offset 0.0, 0.0, 30.0\n size 15.0\n flare \"glow\", 0.0, 0.0, 0.0, 0, 0.0, -1.0\n color 0.5, 1.0, 1.0, 0.8\n }\n"
                  " {\n looping 1\n flare \"glow\", 0.0, 0.0, 0.0, 1, 0.0, 100.0\n }\n {\n duration 1.0\n flare \"glow\", 0.0, 0.0, 0.0, 0, 0.0, -1.0\n }\n {\n looping 1\n flare \"nowhere\", 0.0\n }\n}", fx, error));
    CHECK(fx.parts.size() == 4 && fx.parts[0].flareTo < 0 && fx.parts[1].flareTo == 100);
    r.assets.effectDecls.add("test/projector", fx);
    CHECK(r.start(entity("projector", "idEntityFx", at(400, 0, 40) + "startOff = true; fxEffect = \"test/projector\";\n")));
    const auto shown = [&] {
        DynamicFrame frame;
        r.game->draw(frame);
        float most = 0;
        size_t n = 0;
        for (const Sprite& s : frame.sprites) {
            if (!s.onLens) continue;
            most = s.color.w, ++n;
            CHECK_NEAR(double(s.color.x), 0.25, 0.001);
        }
        CHECK(n <= 1);
        return double(most);
    };
    const auto toggle = [&] { r.game->world().activateByName("projector", r.game->world().player()); };
    r.run(1);
    CHECK(shown() == 0);
    toggle(), r.run(3);
    CHECK_NEAR(shown(), 0.8, 0.01);
    toggle(), r.run(1);
    CHECK_NEAR(shown(), 0.4, 0.05);
    r.run(1.5);
    CHECK(shown() == 0);
}

TEST(the_lamp_of_a_projector_shows_from_its_front_only) {
    for (const bool front : {false, true}) {
        Rig r;
        FlareDef def;
        def.parts.push_back({"glare", 0.3f, 0.2f, 0, 1, 1, 1, 1, {1, 1, 1}});
        r.assets.effectDecls.addFlare("glow", def);
        Scene scene;
        scene.materials.resize(1);
        scene.materials[0].albedoTexture = 0, scene.materials[0].alphaMode = AlphaMode::Blend;
        Mesh m;
        m.name = std::string(kSpriteMeshes) + "glare";
        m.submeshes.emplace_back();
        scene.meshes.push_back(m);
        r.assets.particles.addMark("glare"), r.assets.particles.bind(scene);
        FxDef fx;
        std::string error;
        CHECK(parseFx(std::string("{\n {\n looping 1\n offset ") + (front ? "35.0" : "-35.0") + ", 0.0, 0.0\n size 15.0\n flare \"glow\", 0.0, 0.0, 0.0, 0, 0.0, -1.0\n }\n}", fx, error));
        r.assets.effectDecls.add("test/projector", fx);
        // The solid of the housing is 25 around the lamp, at 400 in both.
        r.assets.solids.build(boxes({{{-5000, -5000, -50}, {5000, 5000, 0}}, {{375, -25, 0}, {425, 25, 90}}}));
        CHECK(r.start(entity("projector", "idEntityFx", at(front ? 365 : 435, 0, 60) + "fxEffect = \"test/projector\";\n")));
        r.run(1);
        DynamicFrame frame;
        r.game->draw(frame);
        CHECK(std::any_of(frame.sprites.begin(), frame.sprites.end(), [](const Sprite& s) { return s.onLens; }) == front);
    }
}

TEST(nobody_is_shone_through) {
    for (const bool aside : {false, true}) {
        Rig r;
        r.files["flare/lamp"] = "{ edit = { subflares = { num = 1; item[0] = { width = 0.3; height = 0.2; color = { x = 1; } mtr = \"glare\"; } } } }";
        FlareDef def;
        readFlare(*r.assets.decls->find("flare", "lamp"), def);
        r.assets.effectDecls.addFlare("lamp", def);
        Scene scene;
        scene.materials.resize(1);
        scene.materials[0].albedoTexture = 0, scene.materials[0].alphaMode = AlphaMode::Blend;
        Mesh m;
        m.name = std::string(kSpriteMeshes) + "glare";
        m.submeshes.emplace_back();
        scene.meshes.push_back(m);
        r.assets.particles.addMark("glare"), r.assets.particles.bind(scene);
        CHECK(r.start(entity("on", "idLensFlare", at(600, 0, 60) + "declFlare = \"lamp\";\n") + entity("guy", "idAI2", at(300, aside ? 60 : 0, 0) + facing(1, 0) + "health = 40;")));
        r.run(0.5);
        DynamicFrame frame;
        r.game->draw(frame);
        CHECK(std::count_if(frame.sprites.begin(), frame.sprites.end(), [](const Sprite& s) { return s.onLens; }) == (aside ? 1 : 0));
    }
}
