// All of a level that is no enemy, line by line, for comparing: what moves, burns, flies, is shown or runs out.
#pragma once
#include <cmath>
#include <cstdio>
#include <map>
#include <string>

#include "engine/game/play/car_combat.h"
#include "engine/game/play/game.h"
#include "engine/game/play/part.h"
#include "engine/game/play/projectile.h"

namespace rage::game {

// `names`: what the pictures are called, where they were loaded.
inline void printThings(Game& g, const std::vector<Material>& names = {}) {
    World& w = g.world();
    const auto at = [](Vec3 v) {
        char s[64];
        std::snprintf(s, sizeof s, "%.0f %.0f %.0f", double(v.x), double(v.y), double(v.z));
        return std::string(s);
    };
    std::printf("things at %llu\n", (unsigned long long)w.tick());
    for (const Entity& e : w.entities()) {
        if (!e.active || e.id == w.player()) continue;
        const bool who = e.actor.has_value();
        if (who && !isFriendly(e)) {
            // Of an enemy only that he is there; `census` has the rest.
            std::printf("  foe %s %s%s\n", e.name.c_str(), e.hidden ? "hidden" : "", e.actor->dead ? "dead" : "");
            continue;
        }
        std::printf("  %s %s %s: %s%s at %s way %.2f %.2f %.2f%s%s\n", who ? "man" : "thing", e.className.c_str(), e.name.c_str(), e.hidden ? "hidden " : "", who && e.actor->dead ? "dead " : "", at(e.origin).c_str(),
                    double(e.axis.x.x), double(e.axis.x.y), double(e.axis.z.z), e.activatable ? "" : " asleep", e.touchable ? "" : " untouchable");
    }
    std::printf("  he at %s%s%s health %.0f\n", at(g.playerFeet()).c_str(), g.playerGrounded() ? "" : " in the air", g.playerAlive() ? "" : " dead", double(g.hud().health));
    if (const CarCombat* cars = CarCombat::of(g))
        for (const CarCombat::Foe& f : cars->foes())
            if (f.state == CarCombat::Foe::State::Driving || f.state == CarCombat::Foe::State::Wreck) std::printf("  rides %s %s%s health %.0f at %s\n", f.name.c_str(), f.state == CarCombat::Foe::State::Wreck ? "wreck" : "drives", f.mind == VehicleBrain::State::Attack ? " attacks" : "", double(f.health), at(f.at).c_str());
    for (const Projectile& p : g.flying()) std::printf("  flies %s of %d at %s%s\n", p.def().name.c_str(), int(p.thrower()), at(p.position()).c_str(), p.stuck() ? " stuck" : "");
    for (const Target* t : g.targets()) std::printf("  target %d at %s%s\n", int(t->entity()), at(t->middle()).c_str(), t->ofPlayer() ? " ours" : "");
    for (const Game::Hum& h : g.hums()) std::printf("  hums %s\n", h.sound->c_str());
    // Fires and smoke, and what shots leave on walls: by picture and by where, in squares, since each flame is another.
    DynamicFrame frame;
    g.draw(frame);
    std::map<std::string, int> burns;
    for (const Sprite& p : frame.sprites) {
        if (p.shadow) continue;
        const bool mark = lengthSq(p.normal) > 0 && !p.inAir;
        char s[256];
        std::snprintf(s, sizeof s, "%s %s%s by %.0f %.0f %.0f", mark ? "marked" : "burns", p.material < names.size() ? names[p.material].name.c_str() : "-", p.glow > 0 ? " glows" : "", double(std::floor(p.position.x / 256)), double(std::floor(p.position.y / 256)), double(std::floor(p.position.z / 256)));
        ++burns[s];
    }
    for (const auto& [what, n] : burns) std::printf("  %s\n", what.c_str());
    const HudState h = g.hud();
    for (const auto& [what, text] : {std::pair("objective", h.objective), {"prompt", h.prompt}, {"text", h.text}, {"title", h.title}, {"foe", h.foe}, {"says", h.speaker + ": " + h.subtitle}, {"gadget", h.gadget}, {"music", g.music()}, {"way to", h.wayName}})
        if (!text.empty() && text != ": ") std::printf("  shows %s %s\n", what, text.c_str());
    if (h.remote || h.driving || h.fade > 0.1f || h.film || h.stronger > 0) std::printf("  shows%s%s%s%s%s\n", h.remote ? " remote" : "", h.driving ? " driving" : "", h.fade > 0.1f ? " dark" : "", h.film ? " film" : "", h.stronger > 0 ? " stronger" : "");
}

}  // namespace rage::game
