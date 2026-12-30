// Fires that are lit during play can be seen, go out again, and burn on after the level is loaded anew.
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;

TEST(a_fire_is_seen_while_it_burns) {
    rig::Rig r;
    const auto emitter = [](const std::string& name, const std::string& what, int x) {
        return rig::entity(name, "idParticleEmitter", rig::at(x, 0, 40) + "startOff = true; particleSystem = \"" + what + "\";\n");
    };
    CHECK(r.start(emitter("gas", "fire/vent", 200) + emitter("steam", "smoke/steam", 200) + emitter("far", "fire/vent", 9000)));
    r.assets.effects.glow = r.assets.effects.mark = r.assets.effects.streak = 0;
    DynamicFrame frame;
    const auto seen = [&] { return r.game->draw(frame), frame.world.size(); };
    const auto set = [&](const char* name) { r.game->world().activateByName(name, r.game->world().player()), r.run(1.5); };
    r.run(0.1);
    const size_t none = seen();
    set("steam"), set("far");
    CHECK(seen() == none);
    set("gas");
    CHECK(seen() > none + 8);
    GamePart* part = r.game->part("fires");
    CHECK(part);
    if (!part) return;
    std::vector<uint8_t> damaged;
    StateIo out;
    part->state(out);
    const std::vector<uint8_t> bytes = out.bytes();
    set("gas");
    CHECK(seen() == none);
    StateIo in(bytes);
    part->state(in);
    r.run(1);
    CHECK(!in.failed() && in.left() == 0 && seen() > none + 8);
    damaged.assign(bytes.begin(), bytes.end() - 2);
    StateIo broken(damaged);
    part->state(broken);
    r.run(1.5);
    CHECK(broken.failed() && seen() == none);
}

// What is saved, and so what one can compare, is the same whether or not the game's own particles for it are there.
TEST(which_fires_burn_does_not_depend_on_what_can_be_drawn) {
    std::vector<uint8_t> kept[2];
    size_t seen[2] = {};
    for (int own = 0; own < 2; ++own) {
        rig::Rig r;
        if (own) {
            ParticleDef def;
            def.stages.emplace_back().sceneMaterial = 0;
            r.assets.particles.put("fire/vent", def);
        }
        CHECK(r.start(rig::entity("gas", "idParticleEmitter", rig::at(200, 0, 40) + "startOff = true; particleSystem = \"fire/vent\";\n")));
        r.assets.effects.glow = r.assets.effects.mark = r.assets.effects.streak = 0;
        r.game->world().activateByName("gas", r.game->world().player()), r.run(1.5);
        GamePart* const part = r.game->part("fires");
        CHECK(part);
        if (!part) return;
        StateIo out;
        part->state(out), kept[own] = out.bytes();
        DynamicFrame frame;
        r.game->draw(frame), seen[own] = frame.world.size();
    }
    CHECK(kept[0] == kept[1] && kept[0].size() > sizeof(EntityId));
    CHECK(seen[0] > seen[1] + 8);  // no flames of our own over the game's
}
