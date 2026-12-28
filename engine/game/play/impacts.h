// What a shot does to what it hits, by the kind of surface: a sound, a cloud and a hole for each.
#pragma once
#include <string>
#include <vector>

#include "engine/game/world/decl_library.h"

namespace rage::game {

struct ImpactLook {
    std::string sound, particle, mark;  // empty: nothing of the kind
};

// What the effect decls call a kind of surface, a number as in TraceHit::surfaceType: "stone", or "default".
std::string impactSurface(uint32_t surface);

// `table` is a projectileimpacteffect decl, `surface` a number as in TraceHit::surfaceType. What the table leaves out
// comes from its default. All empty without the table.
ImpactLook impactLook(DeclLibrary& decls, const std::string& table, uint32_t surface);
// All of them, for loading.
std::vector<ImpactLook> impactLooks(DeclLibrary& decls, const std::string& table);

}  // namespace rage::game
