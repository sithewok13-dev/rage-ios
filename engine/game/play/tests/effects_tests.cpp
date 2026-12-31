// What a level's emitters and fx declarations show, and how the picture shakes.
#include "engine/game/play/flight_trail.h"
#include "engine/game/play/level_effects.h"
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"

using namespace rig;

namespace {

FxDef fx(const std::string& text) {
    FxDef out;
    std::string error;
    CHECK(!parseFx("{ { looping 1\n looping 1\n } }", out, error));  // brackets where none are expected
    CHECK(parseFx(text, out, error));
    return out;
}

// Loads what a stage needs without a game folder.
void puffs(Rig& r, const std::string& name) {
    ParticleDef d;
    std::string error;
    CHECK(!parseParticle("{ \"stage\" {\n count 10\n } }", {}, d, error));  // brackets where none are expected
    CHECK(parseParticle("{\n \"stage\" {\n count 10\n material m\n time constant \"1.0\"\n sizeX constant \"5.0\"\n }\n}", {}, d, error));
    for (ParticleStage& s : d.stages) s.sceneMaterial = 0;
    r.assets.particles.put(name, std::move(d));
}

const std::string kEmitter = "particleSystem = \"test/puffs\";\n";

size_t drawn(Rig& r) {
    DynamicFrame frame;
    r.game->draw(frame);
    size_t n = 0;
    for (const Sprite& s : frame.sprites) n += s.size > 9.9f && s.size < 10.1f;
    return n;
}

}  // namespace

TEST(emitters_of_a_level_go_on_and_off) {
    Rig r;
    puffs(r, "test/puffs");
    CHECK(r.start(entity("on", "idParticleEmitter", at(300, 0, 60) + kEmitter) + entity("off", "idParticleEmitter", at(300, 50, 60) + "startOff = true; " + kEmitter) +
                  entity("behind", "idParticleEmitter", at(-900, 0, 60) + kEmitter) + entity("unknown", "idParticleEmitter", at(300, 0, 60) + "particleSystem = \"nothing\";\n")));
    r.run(0.5);  // particles that can hardly be seen any more may be left out
    CHECK_NEAR(double(drawn(r)), 10, 1);
    const auto toggle = [&](const char* name) { r.game->world().activateByName(name, r.game->world().player()); };
    toggle("off"), r.run(2);
    CHECK_NEAR(double(drawn(r)), 20, 2);
    r.game->setPlaces(false);
    CHECK(drawn(r) == 0);
    r.game->setPlaces(true);
    CHECK_NEAR(double(drawn(r)), 20, 2);
    StateIo out;
    r.game->part("effects")->state(out);
    toggle("off"), r.run(2);
    CHECK_NEAR(double(drawn(r)), 10, 1);

    // Damaged saves are refused, not believed.
    std::vector<uint8_t> bytes = out.bytes();
    bytes.pop_back();
    StateIo broken(bytes);
    r.game->part("effects")->state(broken);
    CHECK(broken.failed());
}

// What is let go once plays each of its parts as often as that says, not one time only.
TEST(what_is_let_go_once_plays_all_its_rounds) {
    Rig r;
    ParticleDef d;
    std::string error;
    CHECK(parseParticle("{\n \"stage\" {\n count 10\n material m\n cycles 4\n time constant \"1.0\"\n sizeX constant \"5.0\"\n }\n}", {}, d, error));
    for (ParticleStage& s : d.stages) s.sceneMaterial = 0;
    r.assets.particles.put("test/four", std::move(d));
    CHECK(r.start(entity("dust", "idParticleEmitter", at(300, 0, 60) + "cycleTrigger = true; startOff = true; particleSystem = \"test/four\";\n")));
    r.run(1);
    CHECK(drawn(r) == 0);
    r.game->world().activateByName("dust", r.game->world().player());
    r.run(3);
    CHECK_NEAR(double(drawn(r)), 10, 2);
    r.run(3);
    CHECK(drawn(r) == 0);
}

// There is only room for so many. Who is left out must not come and go with every little change.
TEST(emitters_do_not_blink_where_there_are_too_many) {
    Rig r;
    puffs(r, "test/puffs");
    std::string level;
    for (int i = 0; i < 60; ++i) level += entity(("e" + std::to_string(i)).c_str(), "idParticleEmitter", at(float(300 + i), 0, 60) + kEmitter);
    CHECK(r.start(level));
    const auto after = [&](double s) {
        size_t n = 0;
        for (double t = 0; t < s; t += 1 / 60.0) r.run(1 / 60.0), n = drawn(r);
        return double(n);
    };
    const auto off = [&](int from, int to) {
        for (int i = from; i < to; ++i) r.game->world().activateByName("e" + std::to_string(i), r.game->world().player());
    };
    const double full = after(1);
    CHECK(full > 390 && full < 440);
    off(0, 4);
    CHECK_NEAR(after(3), full - 40, 12);  // others wait until there is clearly room
    off(4, 20);
    const double again = after(3);
    CHECK(again > 300 && again < 360);
}

// An earlier version left those hidden that the level hides until it sets them off, and saved them so.
TEST(what_was_saved_burning_unseen_is_seen) {
    Rig r;
    puffs(r, "test/puffs");
    CHECK(r.start(entity("fire", "idParticleEmitter", at(300, 0, 60) + "startOff = true; flags = { hide = true; }\n" + kEmitter)));
    World& w = r.game->world();
    w.activateByName("fire", w.player()), r.run(0.5);
    CHECK(w.find("fire")->present());
    StateIo out;
    r.game->part("effects")->state(out);
    w.setHidden(w.find("fire")->id, true), r.run(0.2);
    CHECK(!w.find("fire")->present());  // else who hides it is right
    StateIo in(out.bytes());
    r.game->part("effects")->state(in);
    r.run(0.2);
    CHECK(w.find("fire")->present());
}

TEST(a_script_starts_and_ends_an_fx) {
    Rig r;
    puffs(r, "test/puffs");
    r.assets.effectDecls.add("test/burn", fx("{\n FXVersion 1\n {\n startCondition FX_START_ON_FIRE\n stopCondition FX_STOP_ON_FIRE\n looping 1\n particle \"test/puffs\"\n }\n"
                                          " {\n startCondition FX_PROP_BREAK\n particle \"test/puffs\"\n duration 0.1\n }\n}"));
    CHECK(r.start(entity("thing", "idTarget", at(300, 0, 60) + "fxDecl = \"test/burn\";\n")));
    const EntityId id = r.game->world().find("thing")->id;
    GamePart* part = r.game->part("effects");
    const auto tell = [&](const char* text, const char* what, float value) {
        Event e;
        e.type = Event::Type::Signal, e.entity = id, e.text = text, e.text2 = what, e.value = value;
        part->event(*r.game, e);
    };
    r.run(0.2);
    CHECK(drawn(r) == 0);
    tell("script fx", "FX_START_ON_FIRE", 1), r.run(3);
    CHECK(drawn(r) == 10);
    tell("script fx", "FX_START_ON_FIRE", 1), r.run(3);  // again: not twice
    CHECK(drawn(r) == 10);
    tell("script fx", "FX_STOP_ON_FIRE", 1), r.run(2);
    CHECK(drawn(r) == 0);
    tell("break", "", 0), r.run(0.05);
    CHECK(drawn(r) > 0);
    r.run(2);
    CHECK(drawn(r) == 0);
}

TEST(a_model_that_is_part_of_an_fx_comes_and_goes) {
    Rig r;
    constexpr uint32_t kGlobe = 77;
    r.assets.props["models/globe.lwo"] = kGlobe;
    r.assets.effectDecls.add("test/globe", fx("{\n FXVersion 1\n {\n duration 4.0\n fadeIn 1.0\n fadeOut 1.0\n looping 1\n offset 0.0, 0.0, 10.0\n rotOffset 0.0, 90.0, 0.0\n size 2.0\n model \"models/globe.lwo\"\n }\n"
                                           " {\n looping 1\n model \"models/nowhere.lwo\"\n }\n}"));
    CHECK(r.start(entity("globe", "idEntityFx", at(300, 0, 60) + "startOff = true; fxEffect = \"test/globe\";\n")));
    const auto shown = [&](Mat4* where = nullptr) {
        DynamicFrame frame;
        r.game->draw(frame);
        for (const DynamicInstance& i : frame.world) {
            CHECK(i.mesh != kNone);
            if (i.mesh != kGlobe) continue;
            if (where) *where = i.transform;
            return i.tint.w;
        }
        return 0.0f;
    };
    const auto toggle = [&] { r.game->world().activateByName("globe", r.game->world().player()); };
    r.run(1);
    CHECK(shown() == 0);
    toggle(), r.run(0.5);
    CHECK_NEAR(double(shown()), 0.5, 0.05);
    r.run(9);
    Mat4 m;
    CHECK(shown(&m) == 1);
    const Vec3 middle = transformPoint(m, {0, 0, 0}), ahead = transformPoint(m, {1, 0, 0}) - middle;
    CHECK_NEAR(double(length(middle - Vec3{300, 0, 70})), 0, 0.1);
    CHECK_NEAR(double(length(ahead - Vec3{0, 2, 0})), 0, 0.01);  // twice as large, and turned
    toggle(), r.run(0.5);
    CHECK_NEAR(double(shown()), 0.5, 0.05);
    r.run(1);
    CHECK(shown() == 0);
}

TEST(a_rocket_leaves_smoke_behind_and_takes_its_fire_along) {
    Rig r;
    puffs(r, "test/fire"), puffs(r, "test/smoke");
    r.assets.effectDecls.add("test/rocket", fx("{\n FXVersion 1\n {\n startCondition FX_PROJECTILE_TRAIL\n offset -10.000, 0.000, 0.000\n particle \"test/fire\"\n }\n"
                                            " {\n startCondition FX_PROJECTILE_TRAIL\n particle \"test/smoke\"\n trailSpacing 35\n }\n {\n startCondition FX_PROJECTILE_EXPLODE\n particle \"test/fire\"\n }\n}"));
    r.assets.effectDecls.add("test/ends", fx("{\n {\n startCondition FX_PROJECTILE_EXPLODE\n particle \"test/fire\"\n }\n}"));
    FlightTrail t;
    const auto knows = [&](const char* name) { return t.knows(r.assets.effectDecls, r.assets.particles, name); };
    CHECK(knows("test/rocket") && knows("test/rocket") && !knows("test/ends") && !knows("nothing") && !knows(""));
    FlightTrail::Way way;
    Vec3 at{0, 0, 0};
    for (int i = 0; i < 20; ++i) t.moved("test/rocket", way, at, at + Vec3{20, 0, 0}, 0.01f, 0.5f), at.x += 20;
    CHECK(t.smoke() == 12);  // one every 35 of 400, and one where it began
    DynamicFrame fire;
    t.draw("test/rocket", way, at, {1, 0, 0}, 0, fire);
    CHECK_NEAR(double(fire.sprites.size()), 10, 1);
    for (const Sprite& s : fire.sprites) CHECK_NEAR(s.position.x, at.x - 10, 1);
    const auto smoke = [&](Vec3 eye) {
        DynamicFrame f;
        t.drawSmoke(eye, 0, f);
        return f.sprites.size();
    };
    t.step(0.3f);
    CHECK(smoke({200, 500, 0}) > 12 && smoke({200, 50000, 0}) == 0);
    t.step(5);
    CHECK(t.smoke() == 0 && smoke({200, 500, 0}) == 0);
    // It stays within bounds, and what is broken does no harm.
    for (int i = 0; i < 50; ++i) t.moved("test/rocket", way, at, at + Vec3{900, 0, 0}, 0.01f, 0.5f);
    CHECK(t.smoke() == FlightTrail::kMostSmoke);
    t.moved("test/rocket", way, at, at, 0.01f, 0.5f), t.moved("nothing", way, at, {}, 0.01f, 0.5f), t.draw("nothing", way, at, {}, 0, fire), t.draw("test/rocket", way, at, {}, 0, fire);
    for (const Sprite& s : fire.sprites) CHECK(std::isfinite(s.position.x + s.size));
}

TEST(a_rocket_fired_on_foot_smokes_as_its_effect_says) {
    Rig r;
    puffs(r, "test/smoke");
    r.assets.effectDecls.add("test/rocket", fx("{\n FXVersion 1\n {\n startCondition FX_PROJECTILE_TRAIL\n particle \"test/smoke\"\n trailSpacing 35\n }\n}"));
    CHECK(r.start(""));
    ProjectileDef rocket;
    rocket.name = "rocket", rocket.kind = ProjectileDef::Kind::Dart, rocket.speed = 1200;
    rocket.trail = ProjectileDef::Trail::Smoke, rocket.fxDecl = "test/rocket";
    const auto fly = [&] { r.game->launch(rocket, r.game->world().player(), r.game->playerEye() + Vec3{40, 0, 40}, {1200, 0, 0}), r.run(0.1); };
    fly();
    CHECK(r.game->trails().smoke() > 0 && drawn(r) > 0);
    r.run(6);
    CHECK(r.game->trails().smoke() == 0);
    rocket.fxDecl = "nothing";  // then it is made up
    fly();
    CHECK(r.game->trails().smoke() == 0 && !r.game->trails().has("nothing"));
}

TEST(only_the_picture_shakes) {
    Rig r;
    CHECK(r.start(entity("hit", "idTarget_PlayerWhiplash", at(100, 0, 0) + "radius = 512; magnitude = 1;\n") + entity("away", "idTarget_PlayerWhiplash", at(1500, 0, 0) + "radius = 512; magnitude = 1;\n")));
    const auto off = [&] {
        const GameView a = r.game->view(), b = r.game->picture();
        return std::fabs(a.pitch - b.pitch) + std::fabs(a.yaw - b.yaw) + std::fabs(a.roll - b.roll) + length(a.eye - b.eye);
    };
    r.run(0.5);
    CHECK(off() == 0);
    r.game->world().activateByName("away", r.game->world().player()), r.run(0.1);
    CHECK(off() == 0);
    const float pitch = r.game->view().pitch;
    r.game->world().activateByName("hit", r.game->world().player()), r.run(0.1);
    CHECK(off() > 0.005f && r.game->view().pitch == pitch);
    r.game->senses().setShaking(0);
    CHECK(off() == 0);
    // A part of it, for those who asked the system for less motion.
    r.game->senses().setShaking(1);
    const float all = off();
    r.game->senses().setShaking(0.3f);
    CHECK(all > 0 && std::fabs(off() - 0.3f * all) < 1e-4f);
    r.game->senses().setShaking(1), r.run(1);
    CHECK(off() == 0);
    r.game->senses().shake(0.1f, {2, 2, 2}, {1, 1, 1}, 0.5f), r.run(0.1);
    CHECK(off() > 0.01f);
    r.game->senses().shake(NAN, {NAN, 0, 0}, {}, 1), r.game->senses().shake(0, {1e30f, 0, 0}, {1e30f, 0, 0}, 1e30f), r.run(0.1);
    const float most = off();
    CHECK(std::isfinite(most) && most < 8);
}

// The flame of somebody else's shot: its stages would go on for a second, who starts it says that it is over at once.
TEST(what_is_started_for_a_moment_is_gone_after_it) {
    auto d = std::make_shared<ParticleDef>();
    std::string error;
    CHECK(parseParticle("{\n \"stage\" {\n count 1\n material m\n time constant \"1.0\"\n sizeX constant \"5.0\"\n }\n}", {}, *d, error) && d->stages.size() == 1);
    d->stages[0].sceneMaterial = 0;
    const Vec3 axis[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    ParticleShow show;
    show.start(d, {}, axis), show.start(d, {}, axis, 1, 0, 0.066f), show.start(d, {}, axis, 1, 0, 50);
    show.update(0.05f);
    CHECK(show.running() == 3);
    show.update(0.05f);
    CHECK(show.running() == 2);
    show.update(d->seconds());  // never longer than it is
    CHECK(show.running() == 0);
}

// A streak of light at a hit stays short, or an automatic gun flashes with it. What is as wide as it is high stays as it is.
TEST(nothing_narrow_is_longer_than_it_may_be) {
    ParticleDef d;
    std::string error;
    CHECK(parseParticle("{\n \"stage\" {\n count 1\n material m\n time constant \"1.0\"\n sizeX constant \"5.0\"\n aspect constant \"80.0\"\n }\n}", {}, d, error) && d.stages.size() == 1);
    d.stages[0].sceneMaterial = 0;
    ParticlePlay p;
    p.age = 0.5;
    const auto shown = [&](float longest) {
        DynamicFrame frame;
        p.longest = longest;
        CHECK(drawParticles(d, p, frame) == 1);
        CHECK_NEAR(double(frame.sprites[0].size), 10.0, 1e-3);
        return frame.sprites[0].size * frame.sprites[0].aspect;
    };
    CHECK_NEAR(double(shown(0)), 800.0, 0.1);
    CHECK_NEAR(double(shown(70)), 70.0, 0.1);
    CHECK_NEAR(double(shown(4)), 10.0, 0.1);
}

// The lamps of a charge at a door: their material switches the colour on and off, not the particle.
TEST(a_lamp_blinks_as_its_material_says) {
    ParticleDef d;
    std::string error;
    CHECK(parseParticle("{\n \"stage\" {\n count 1\n material m\n time constant \"20.0\"\n sizeX constant \"5.0\"\n }\n}", {}, d, error) && d.stages.size() == 1);
    d.stages[0].sceneMaterial = 0;
    ParticlePlay p;
    const auto red = [&](double age) {
        DynamicFrame frame;
        p.age = age;
        CHECK(drawParticles(d, p, frame) == 1);
        return frame.sprites.at(0).color.x;
    };
    const float steady = red(1);
    auto table = std::make_shared<MotionTable>();
    table->points = {{0, 1}, {0.5f, 0}}, table->snap = true;
    Motion::Step often, look;
    often.kind = Motion::Step::Kind::Multiply, often.a.kind = Motion::Term::Kind::Time, often.b.number = 2;
    look.kind = Motion::Step::Kind::Table, look.a.kind = Motion::Term::Kind::Step, look.a.step = 0, look.table = table, look.into = -1;
    auto m = std::make_shared<MaterialMotion>();
    m->color = Motion(Vec4{1, 1, 1, 1});
    CHECK(m->color.add(often) && m->color.add(look) && m->color.moves());
    m->colored = true, d.stages[0].blinks = m;
    for (const double turn : {0.0, 0.5, 7.0}) {
        CHECK_NEAR(double(red(turn + 0.1)), double(steady), 1e-4);
        CHECK(red(turn + 0.4) == 0);
    }
    // For who wants less flashing it hardly does.
    p.calm = true;
    CHECK(red(5.1) > red(5.4) && red(5.1) - red(5.4) < 0.07f * steady && red(5.4) > 0.4f * steady);
}

TEST(shots_in_quick_succession_flash_less) {
    CHECK_NEAR(double(ownFlashSize(false, 100)), 1.6, 1e-5);
    CHECK_NEAR(double(ownFlashSize(false, 0.33f)), 1.0, 1e-5);
    CHECK_NEAR(double(ownFlashSize(false, 0.7f)), 1.3, 1e-4);
    CHECK(ownFlashSize(true, 0.1f) < 1 && ownFlashSize(true, 100) < 1);
}

TEST(a_trail_is_no_longer_than_the_way_it_has_come) {
    ParticleDef d;
    std::string error;
    CHECK(parseParticle("{\n \"stage\" {\n count 1\n material m\n time constant \"2.0\"\n sizeX constant \"1.0\"\n speedX constant \"100.0\"\n speedY constant \"100.0\"\n speedZ constant \"100.0\"\n orientation trail 1 1.500\n gravity world constant \"50.0\"\n }\n}", {}, d, error) && d.stages.size() == 1);
    CHECK(d.stages[0].facing == ParticleStage::Facing::Trail && d.stages[0].trail == 1.5f);
    d.stages[0].sceneMaterial = 0;
    ParticlePlay p;
    const auto at = [&](double age) {
        DynamicFrame frame;
        p.age = age;
        CHECK(drawParticles(d, p, frame) == 1);
        return frame.sprites.at(0);
    };
    const auto end = [](const Sprite& s) { return s.position + s.stretch * 0.5f; };
    const auto begin = [](const Sprite& s) { return s.position - s.stretch * 0.5f; };
    const Vec3 from = begin(at(0));
    for (double age : {0.1, 0.5, 1.4}) CHECK(length(begin(at(age)) - from) < 0.2f && length(at(age).stretch) > float(age) * 40);
    // An older one begins where it was one and a half seconds ago.
    CHECK(length(begin(at(1.9)) - end(at(0.4))) < 0.2f);
    // An aspect makes it shorter.
    d.stages[0].aspect.a = 0.1f;
    CHECK(length(begin(at(1.9)) - end(at(1.75))) < 0.2f && length(at(1.9).stretch) < length(at(1.9).position - from) * 0.2f);
}

// What burns from the start of a level still goes evenly after a week.
TEST(smoke_that_has_burned_for_days_rises_as_evenly_as_ever) {
    ParticleDef d;
    std::string error;
    CHECK(parseParticle("{\n \"stage\" {\n count 1\n material m\n time constant \"4.0\"\n sizeX constant \"5.0\"\n }\n}", {}, d, error));
    CHECK(d.stages.size() == 1);
    ParticleStage& s = d.stages[0];
    s.sceneMaterial = 0, s.fadeIn = s.fadeOut = 0;
    ParticlePlay p;
    p.goesOn = true;
    const auto shown = [&](double age) {
        DynamicFrame frame;
        p.age = age;
        CHECK(drawParticles(d, p, frame) == 1);
        return frame.sprites[0].color.w;
    };
    s.color[3] = ParticleParm();
    s.color[3].kind = ParticleParm::Kind::Ramp, s.color[3].a = 0, s.color[3].b = 1;
    for (const double begun : {0.0, 36000.0, 600000.0})
        for (int i = 1; i < 200; ++i) CHECK_NEAR(double(shown(begun + (i + 1) / 60.0) - shown(begun + i / 60.0)), 1 / 240.0, 2e-5);
}

// Where something goes off its own fx says what is seen, and that may depend on the ground.
TEST(an_explosion_looks_as_its_own_fx_has_it) {
    const FxDef d = fx("{\n FXVersion 1\n {\n startCondition FX_PROJECTILE_EXPLODE\n particle \"test/puffs\"\n }\n {\n startCondition FX_PROJECTILE_EXPLODE_STONE FX_PROJECTILE_EXPLODE_ASPHALT\n particle \"test/stone\"\n }\n"
                       " {\n startCondition FX_PROJECTILE_EXPLODE_DEFAULT\n particle \"test/other\"\n }\n {\n startCondition FX_PROJECTILE_TRAIL\n particle \"test/smoke\"\n }\n}");
    const auto seen = [&](const char* on) {
        std::string all;
        for (const FxPart& p : d.parts) all += explodesWith(d, p, on) ? '1' : '0';
        return all;
    };
    CHECK(seen("STONE") == "1100" && seen("ASPHALT") == "1100" && seen("WOOD") == "1010" && seen("DEFAULT") == "1010");
    Rig r;
    puffs(r, "test/puffs");
    r.assets.effectDecls.add("test/shell", FxDef(d));
    CHECK(r.start(""));
    ProjectileDef shell, plain;
    shell.fxDecl = "test/shell";
    const Vec3 at = r.game->playerFeet() + Vec3{300, 0, 10};
    CHECK(!r.game->burst(plain, at) && drawn(r) == 0);
    CHECK(r.game->burst(shell, at));
    r.run(0.3);
    CHECK(drawn(r) > 0);
    r.run(3);
    CHECK(drawn(r) == 0);
}

// Two that go off at once are large, one that follows is smaller, and after a pause it begins anew.
TEST(blasts_in_a_row_are_smaller) {
    Rig r;
    CHECK(r.start(""));
    r.run(2);
    CHECK(r.game->goesOff() == 1 && r.game->goesOff() == 1);
    r.run(0.5);
    CHECK(r.game->goesOff() < 1);
    r.run(1.2);
    CHECK(r.game->goesOff() < 1);
    r.run(1.5);
    CHECK(r.game->goesOff() == 1);
    r.game->setCalm(true);
    r.run(2);
    CHECK(r.game->goesOff() < 1);
}
