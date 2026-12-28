// Reads the behaviour decl of an actor for the kinds.
#pragma once
#include <string>

#include "engine/game/world/decl_library.h"

namespace rage::game {

class KindData {
public:
    KindData(DeclLibrary& decls, const Field& edit) : decls_(decls) {
        const Field* whole = decls.find("aibehavior", edit.text("aiEditable.behaviors.decl"));
        behaviour_ = whole ? whole->find("edit") : nullptr;
    }
    float number(const char* path, float fallback) const { return behaviour_ ? float(behaviour_->number(path, fallback)) : fallback; }
    // Most are in milliseconds, few in seconds.
    float seconds(const char* path, float fallback) const {
        const double v = behaviour_ ? behaviour_->number(path, -1) : -1;
        return v < 0 ? fallback : float(v < 100 ? v : v / 1000);
    }
    // What a blow whose decl is named at `path` takes from the player.
    float blow(const char* path, float fallback) const { return damage(behaviour_ ? behaviour_->text(path) : std::string(), fallback); }
    // A number of the table by which it turns on the spot; `row` 1 is for standing in a fight.
    float turning(int row, const char* what, float fallback) const {
        const std::string table = behaviour_ ? behaviour_->text("turnParms.item[" + std::to_string(row) + "]") : std::string();
        const Field* d = table.empty() ? nullptr : decls_.find("aiturnparms", table);
        return d ? float(d->number(std::string("edit.") + what, fallback)) : fallback;
    }
    float damage(const std::string& name, float fallback) const {
        const Field* d = name.empty() ? nullptr : decls_.find("damage", name);
        const double most = d ? d->number("edit.maxDamage", -1) : -1;
        return most < 0 ? fallback : float(most * d->number("edit.playerDamageScale", 1));
    }

private:
    DeclLibrary& decls_;
    const Field* behaviour_;
};

inline bool webIs(const Field& edit, const char* start) {
    const std::string web = lowerName(edit.text("aiConstants.animation.animWebs.animWebs[0]"));
    return web.compare(0, std::char_traits<char>::length(start), start) == 0;
}

}  // namespace rage::game
