// The mood of a level and its particles, from made-up declarations with the field names that the maps use.
#include <random>

#include "engine/formats/environment.h"
#include "engine/formats/material_motion.h"
#include "engine/formats/particle_decl.h"
#include "tests/check.h"

using namespace rage;

namespace {

const char* const kLook =
    "{\n inherit { base }\n renderParms {\n exposure 1.5\n fogColor { 0.1, 0.2, 0.3 }\n fogScale 0.001\n fogStart 100\n fogEnd 5000.0\n"
    " cbShadow { 10, -20, 30 }\n cbDesaturate 0.25\n depthBasedColorGrading 0.5\n cbBrightness { 0.5, 0.5, 0.5, 1 }\n cbColorDodge { 0.1, 0.2, 0.3, 0 }\n"
    " envBlendTime 4\n depthOfField { 5, 10, 637, 0.48 }\n somethingElse env/what_px\n }\n}\n";

const char* const kParticle =
    "{\n bounds \"-1.0\" \"-1.0\" \"-1.0\" \"1.0\" \"1.0\" \"1.0\"\n \"first\" {\n\n count 12\n material toy/smoke\n cycles 1\n bunching 0.000\n"
    " time minmax \"0.250\" \"0.850\"\n timeOffset 0.1\n distributionType sphere\n distribSizeX constant \"3.0\"\n direction cone \"40.0\" \"0.0\" \"0.0\" \"0.0\"\n"
    " speedZ parametricIntegrate \"500.0\"  to \"100.0\"  variance \"0.2\"\n gravity world constant \"20.0\"\n sizeX curve_scale_bias grow  \"8.0\" \"2.0\"\n"
    " aspect parametricEval \"0.75\"\n animationType single_cycle_rate\n animationFrames 16\n useGlobalShadows 1\n minShadowVal \"0.600\"\n animationRate constant \"16.0\"\n rndFlipTexS random\n"
    " fadeColor 0.9 0.8 0.7 0.0\n colorA constant \"0.5\"\n orientation trail 1 0.050\n bounds \"-1.0\" \"-1.0\" \"-1.0\" \"1.0\" \"1.0\" \"1.0\"\n\n }\n"
    " \"second\" {\n\n inherit \"first\"\n count 3\n direction speed\n }\n}\n";

ParticleTable grow(const std::string& name) { return name == "grow" ? parseParticleTable("{ clamp min 0 max 1 {0:0, 0.5:1, 1:1} }") : nullptr; }

}  // namespace

TEST(env_declarations) {
    Look l;
    std::vector<std::string> parents;
    std::string error;
    CHECK(parseLook(kLook, l, parents, error));
    CHECK(parents.size() == 1 && parents[0] == "base");
    CHECK(l.exposure == 1.5f && l.fogDensity == 0.001f && l.fogStart == 100 && l.fogEnd == 5000 && l.blendTime == 4);
    CHECK(l.gradedLess == 0.5f);
    CHECK(l.fogColor.y == 0.2f && l.grading.shadow.y == -20 && l.grading.shadow.z == 30);
    CHECK(l.grading.desaturate == 0.25f && l.grading.brightness == 0.5f && l.grading.dodge.z == 0.3f);
    CHECK(l.depthOfField.x == 5 && l.depthOfField.y == 10 && l.depthOfField.z == 637 && l.depthOfField.w == 0.48f);
    CHECK(l.grading.burn.x == 1);  // what is not mentioned stays
    CHECK(!parseLook("{ renderParms {", l, parents, error));
}

TEST(lights_and_areas_of_a_map) {
    const std::string map =
        "Version 3\n"
        "entity {\n entityDef worldspawn_1 {\n  class = \"idWorldspawn\";\n  edit = {\n   envSettings = \"toy/day\";\n  }\n }\n}\n"
        "entity {\n entityDef area_1 {\n  class = \"idEnvArea\";\n  edit = {\n   envEffectsDecl = \"toy/night\";\n   lightRadius = {\n    x = 10;\n    y = -20;\n    z = 30;\n   }\n"
        "   spawnPosition = {\n    x = 100;\n    y = 0;\n    z = 5;\n   }\n  }\n }\n}\n"
        "entity {\n entityDef sun_1 {\n  class = \"idLight\";\n  edit = {\n   lightType = \"LIGHT_PARALLEL\";\n   lightCenter = {\n    x = 0;\n    y = 300;\n    z = 400;\n   }\n"
        "   lightColor = {\n    b = 0.5;\n   }\n  }\n }\n}\n"
        "entity {\n entityDef lamp_1 {\n  class = \"idLight\";\n  edit = {\n   lightClass = \"LIGHT_DYNAMIC_ONLY\";\n   lightCenter = {\n    z = 50;\n   }\n   lightRadius = {\n    x = 200;\n    y = -200;\n    z = 200;\n   }\n  }\n }\n}\n"
        "entity {\n entityDef lamp_2 {\n  class = \"idLight\";\n  edit = {\n   lightClass = \"LIGHT_BLENDED_ONLY\";\n  }\n }\n}\n"
        "entity {\n entityDef lamp_3 {\n  class = \"idLight\";\n  edit = {\n   lightClass = \"LIGHT_PRIVATE_DYNAMIC_ONLY\";\n  }\n }\n}\n"
        "entity {\n entityDef lamp_4 {\n  class = \"idLight\";\n  edit = {\n   lightClass = \"LIGHT_PRIVATE_PRIME\";\n   lightType = \"LIGHT_SPOT\";\n   spotLight = {\n    lightTarget = {\n     x = 90;\n    }\n    lightRight = {\n     y = 40;\n    }\n    lightUp = {\n     z = 30;\n    }\n   }\n  }\n }\n}\n"
        "entity {\n entityDef lamp_5 {\n  class = \"idLight\";\n  edit = {\n   lightClass = \"LIGHT_PRIVATE_PRIME\";\n   lightType = \"LIGHT_SPOT\";\n  }\n }\n}\n";
    LevelMood mood;
    EntityFile file;
    std::string error;
    CHECK(parseEntities(map, file, error, [&](const LevelEntity& e, const DeclNode* edit) { mood.collect(e, edit); }));
    CHECK(mood.look == "toy/day");
    CHECK(mood.areas.size() == 1);
    if (mood.areas.size() == 1) {
        CHECK(mood.areas[0].look == "toy/night" && mood.areas[0].box.extent.z == 30);
        CHECK(mood.areas[0].box.contains({109, 19, 34}) && !mood.areas[0].box.contains({111, 0, 5}));
    }
    CHECK(mood.hasSun && mood.sunColor.x == 1 && mood.sunColor.z == 0.5f);
    CHECK_NEAR(mood.toSun.y, 0.6f, 1e-5f);
    CHECK_NEAR(mood.toSun.z, 0.8f, 1e-5f);
    CHECK(mood.lamps.size() == 1 && mood.lampLayers.size() == 1);
    CHECK(mood.portrait.size() == 2 && mood.portraitLayers.size() == 2 && !mood.portrait[0].spot && mood.portrait[1].spot && mood.portrait[1].target.x == 90);
    if (!mood.lamps.empty()) CHECK(mood.lamps[0].source.z == 50 && mood.lamps[0].radius.x == 200 && mood.lamps[0].radius.y == 200);
}

TEST(particle_declarations) {
    ParticleDef d;
    std::string error;
    CHECK(parseParticle(kParticle, grow, d, error));
    CHECK(d.stages.size() == 2);
    if (d.stages.size() != 2) return;
    const ParticleStage &a = d.stages[0], &b = d.stages[1];
    CHECK(a.name == "first" && a.material == "toy/smoke" && a.count == 12 && a.bunching == 0 && a.delay == 0.1f);
    CHECK(a.life.kind == ParticleParm::Kind::Range && a.life.b == 0.85f);
    CHECK(a.shape == ParticleStage::Shape::Sphere && a.spread[0].a == 3 && a.cone == 40);
    CHECK(a.speed[2].a == 500 && a.speed[2].b == 100 && a.speed[2].variance == 0.2f);
    CHECK(a.gravityInWorld && a.gravity.a == 20);
    CHECK_NEAR(a.size.at(0.25f, 0), 6, 1e-4f);
    CHECK(a.frames == 16 && a.rate == 16 && a.play == ParticleStage::Frames::Once && a.flipS && !a.flipT);
    CHECK(a.hasFadeColor && a.fadeColor.x == 0.9f && a.color[3].a == 0.5f);
    CHECK(a.facing == ParticleStage::Facing::Trail && a.trail == 0.05f);
    CHECK(a.shaded && a.inShade == 0.6f);
    CHECK(b.name == "second" && b.count == 3 && b.aim == ParticleStage::Aim::Speed && b.frames == 16);
}

TEST(which_way_particles_face) {
    const auto facing = [](const std::string& lines) {
        ParticleDef d;
        std::string error;
        CHECK(parseParticle("{\n one {\n count 1\n" + lines + "\n }\n}\n", grow, d, error) && d.stages.size() == 1);
        return d.stages.empty() ? ParticleStage() : d.stages[0];
    };
    using Facing = ParticleStage::Facing;
    CHECK(facing("orientation x").facing == Facing::AcrossX && facing("orientation y").facing == Facing::AcrossY && facing("orientation z").facing == Facing::Flat);
    const ParticleStage t = facing("orientation xyz\n rotationSpeedY constant 90\n rotationSpeedZ constant 45");
    CHECK(t.facing == Facing::Tumbling && !t.angled && t.model.empty() && t.rolling[0].a == 90 && t.rolling[1].a == 45);
    CHECK(facing("angleY constant 90").angled && facing("staticMesh toy/plate").model == "toy/plate" && facing("").facing == Facing::Viewer);
}

TEST(damaged_particle_declarations) {
    std::string error;
    std::mt19937 rng(3);
    const std::string whole = kParticle;
    for (size_t n = 0; n < whole.size(); n += 7) {
        ParticleDef d;
        CHECK(!parseParticle(whole.substr(0, n), grow, d, error) || n + 3 > whole.size());
    }
    for (int round = 0; round < 300; ++round) {
        std::string bad = whole;
        for (int k = 0; k < 6; ++k) bad[rng() % bad.size()] = char(rng() % 256);
        auto d = std::make_shared<ParticleDef>();
        if (!parseParticle(bad, grow, *d, error)) continue;
        for (ParticleStage& s : d->stages) s.sceneMaterial = 0;
        ParticleShow show;
        show.start(d, {0, 0, 0}, Vec3{0, 0, 1});
        DynamicFrame f;
        for (int i = 0; i < 4; ++i) show.draw(f), show.update(0.2f);
        CHECK(f.sprites.size() <= 4 * 64 * 256);
    }
    CHECK(!parseParticleTable("{ }") && !parseParticleTable("") && !parseParticleTable("{ { x, y"));
    const ParticleTable plain = parseParticleTable("{ { .5, 1, 0 } }");
    CHECK(plain && plain->size() == 3 && (*plain)[1].x == 0.5f && (*plain)[1].y == 1);
}

TEST(material_values_that_move) {
    std::shared_ptr<const MotionTable> wave = parseMotionTable("{ snap { 0, 1, .5, 0.25 } }");
    CHECK(wave && wave->snap && wave->points.size() == 4 && wave->at(0.3f) == 1);
    CHECK(!parseMotionTable("no table") && !parseMotionTable("{ { } }"));
    const std::shared_ptr<const MotionTable> pairs = parseMotionTable("{ spline min 0 max 1 {0:0, 0.5:1, 1:0} }");
    CHECK(pairs);
    CHECK_NEAR(pairs->at(0.25f), 0.5f, 1e-5f);
    const MotionTables tables = [&](const std::string& name) { return name == "wave" ? wave : nullptr; };
    MaterialDecl m;
    CHECK(parseMaterial("m", "{\nstageProgram blendLight\ntemp1 0.25\ntemp2 time * temp1\ntemp3 Wave[temp2]\nlightColor.x temp3 * lightColor\n"
                             "temp5 missing[temp2]\nlightColor.y temp5 * lightColor\nlightColor.w temp3 + 1.0\nlightRotation time * 30.0\n}", m));
    const Motion c = readMotion(m, "lightcolor", {2, 3, 4, 5}, tables);
    CHECK(c.moves());
    const Vec4 v = c.at(1);  // a quarter of the way
    CHECK(v.x == 2 && v.y == 3 && v.z == 4 && v.w == 2);
    CHECK_NEAR(readMotion(m, "lightrotation", {}, tables).at(3).x, 90, 1e-3f);
    // Whatever the text says, it stays readable.
    for (const char* bad : {"lightColor [", "lightColor a[b", "lightColor time *", "lightColor * *", "lightColor temp9", "lightColor ]time["}) {
        MaterialDecl d;
        if (parseMaterial("m", std::string("{\n") + bad + "\n}", d)) CHECK(readMotion(d, "lightcolor", {1, 1, 1, 1}, tables).at(1).x == 1);
    }
}
