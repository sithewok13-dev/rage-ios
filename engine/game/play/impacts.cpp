#include "engine/game/play/impacts.h"

#include "engine/game/vehicle/vehicle_spec.h"

namespace rage::game {
namespace {

// How the tables name a surface, "foilage" and all.
std::string tableName(uint32_t surface) {
    const std::string s = surfaceName(surface);
    static const std::pair<const char*, const char*> others[] = {{"foliage", "foilage"}, {"steampipe", "steamPipe"}, {"waterpipe", "waterPipe"}, {"bloodpool", "bloodPool"},
                                                                 {"vehicleshield", "vehicleShield"}, {"fleshmutant", "mutantFlesh"}, {"fleshplayer", "flesh"}, {"fleshdarkangel", "flesh"},
                                                                 {"thickpadding", "thickPadding"}, {"hollowmetal", "metal"}, {"playerapcmetal", "metal"}, {"ricketymetal", "metal"},
                                                                 {"ricketywood", "wood"}, {"ash", "dirt"}};
    for (const auto& [name, in] : others)
        if (s == name) return in;
    return surface == 0 ? "default" : s;
}

}  // namespace

std::string impactSurface(uint32_t surface) { return tableName(surface); }

ImpactLook impactLook(DeclLibrary& decls, const std::string& table, uint32_t surface) {
    ImpactLook out;
    const Field* const d = table.empty() ? nullptr : decls.find("projectileimpacteffect", table);
    const Field* const all = d ? d->find("edit") : nullptr;
    if (!all) return out;
    const Field* f = all->find(tableName(surface) + "Effect");
    if (!f) f = all->find("defaultEffect");
    if (!f) return out;
    out.sound = f->text("sndImpact"), out.particle = lowerName(f->text("particleImpact"));
    if (const std::vector<std::string> marks = f->names("decalMaterial"); !marks.empty()) out.mark = lowerName(marks[0]);
    return out;
}

std::vector<ImpactLook> impactLooks(DeclLibrary& decls, const std::string& table) {
    std::vector<ImpactLook> out;
    for (uint32_t i = 0; i < kSurfaceTypes; ++i) out.push_back(impactLook(decls, table, i));
    return out;
}

}  // namespace rage::game
