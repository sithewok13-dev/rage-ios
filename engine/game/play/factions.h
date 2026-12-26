// Who is on whose side. Everybody belongs to a faction, faction/bandit/ghost for one, whose decl says what it thinks of
// others; what it does not say, its parent may. A map can give somebody opinions of his own on top.
//
//   Factions factions(decls);
//   const Side a = factions.sideOf(edit), player = factions.player();
//   if (factions.hostile(a, player)) ...
#pragma once
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "engine/game/world/decl_library.h"

namespace rage::game {

enum class Attitude : int8_t { Hate = -2, Despise = -1, Neutral = 0, Like = 1, Love = 2 };

struct Side {
    std::string faction;  // lower case, "faction/regime"
    std::vector<std::pair<std::string, Attitude>> own;  // before what the faction says

    bool operator==(const Side& o) const { return faction == o.faction && own == o.own; }
};

class Factions {
public:
    explicit Factions(DeclLibrary& decls) : decls_(decls) {}

    // Of somebody with these fields: `faction.myFaction`, or else by his factionType.
    static Side sideOf(const Field& edit);
    static Side player() { return {"faction/player", {}}; }

    // What `a` thinks of `b`; not always the same the other way round. The closest relationship counts: b's own faction
    // before its parents, and all of a's own before those of a's parents. The same faction, or one inside the other,
    // gets along unless it says otherwise. Where nothing is said: Neutral.
    Attitude attitude(const Side& a, const Side& b);

    // Whether `a` attacks `b` on sight. Despise is enough: the resistance only despises the regime.
    bool hostile(const Side& a, const Side& b) { return attitude(a, b) < Attitude::Neutral; }
    // Whether shots of `a` do nothing to `b`, and a should not stand in the way of b's fire.
    bool friends(const Side& a, const Side& b) { return attitude(a, b) >= Attitude::Like; }

private:
    struct Faction {
        std::vector<std::string> line;  // itself, its parent and so on
        std::vector<std::pair<std::string, Attitude>> relations;
        bool known = false;  // there is such a decl
    };
    const Faction& get(const std::string& name);
    Attitude work(const Side& a, const Side& b);

    DeclLibrary& decls_;
    std::map<std::string, Faction> factions_;
    std::map<std::pair<std::string, std::string>, Attitude> known_;  // between two without opinions of their own
};

}  // namespace rage::game
