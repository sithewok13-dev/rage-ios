#include "engine/game/play/factions.h"

#include <algorithm>

namespace rage::game {
namespace {

using Relations = std::vector<std::pair<std::string, Attitude>>;

constexpr size_t kMaxParents = 8;

std::string fullName(const std::string& name) {
    const std::string s = lowerName(name);
    return s.empty() || s.compare(0, 8, "faction/") == 0 ? s : "faction/" + s;
}

Relations relationsIn(const Field& f, std::string_view path) {
    Relations out;
    for (const Field* r : f.list(path)) {
        const std::string other = fullName(r->text("otherFaction")), what = r->text("attitude");
        if (other.empty()) continue;
        out.emplace_back(other, what == "ATTITUDE_HATE"      ? Attitude::Hate
                                : what == "ATTITUDE_DESPISE" ? Attitude::Despise
                                : what == "ATTITUDE_LIKE"    ? Attitude::Like
                                : what == "ATTITUDE_LOVE"    ? Attitude::Love
                                                             : Attitude::Neutral);
    }
    return out;
}

const Attitude* in(const Relations& list, const std::string& name) {
    for (const auto& r : list)
        if (r.first == name) return &r.second;
    return nullptr;
}

bool startsWith(const std::string& s, const char* with) { return s.compare(0, std::char_traits<char>::length(with), with) == 0; }

}  // namespace

Side Factions::sideOf(const Field& edit) {
    Side s;
    s.faction = fullName(edit.text("faction.myFaction"));
    s.own = relationsIn(edit, "faction.relationships.relationships");
    if (s.faction.empty()) {
        const std::string type = edit.text("factionType");
        // Guess: somebody armed of whom nothing is said is a bandit.
        s.faction = type == "FACTIONTYPE_MUTANT" ? "faction/muties" : type == "FACTIONTYPE_AUTHORITY" ? "faction/regime" : "faction/bandits";
    }
    return s;
}

const Factions::Faction& Factions::get(const std::string& name) {
    if (const auto it = factions_.find(name); it != factions_.end()) return it->second;
    Faction f;
    for (std::string at = name; !at.empty() && f.line.size() < kMaxParents && std::find(f.line.begin(), f.line.end(), at) == f.line.end();) {
        f.line.push_back(at);
        const Field* d = decls_.find("faction", at);
        if (at == name && d) f.known = true, f.relations = relationsIn(*d, "edit.relationships.relationships");
        std::string parent = d ? fullName(d->text("edit.parentFaction")) : std::string();
        // Without the decl the name still tells: faction/bandit/ghost belongs to the bandits.
        if (parent.empty() && startsWith(at, "faction/bandit/")) parent = "faction/bandits";
        if (parent.empty() && startsWith(at, "faction/settlers/")) parent = "faction/settlers";
        if (parent.empty() && startsWith(at, "faction/player/")) parent = "faction/player";
        at = std::move(parent);
    }
    return factions_.emplace(name, std::move(f)).first->second;
}

Attitude Factions::attitude(const Side& a, const Side& b) {
    if (!a.own.empty()) return work(a, b);
    const auto key = std::make_pair(a.faction, b.faction);
    if (const auto it = known_.find(key); it != known_.end()) return it->second;
    return known_[key] = work(a, b);
}

Attitude Factions::work(const Side& a, const Side& b) {
    const std::vector<std::string> theirs = get(b.faction).line, ours = get(a.faction).line;
    for (const std::string& t : theirs)
        if (const Attitude* found = in(a.own, t)) return *found;
    bool known = false;
    for (const std::string& o : ours) {
        const Faction& f = get(o);
        known |= f.known;
        for (const std::string& t : theirs)
            if (const Attitude* found = in(f.relations, t)) return *found;
    }
    if (std::find(theirs.begin(), theirs.end(), a.faction) != theirs.end() || std::find(ours.begin(), ours.end(), b.faction) != ours.end()) return Attitude::Like;
    // Of a faction without any decl: the enemies of the player are known by name.
    if (!known && b.faction == "faction/player")
        for (const char* foe : {"faction/bandits", "faction/muties", "faction/regime", "faction/berzerker"})
            if (ours.back() == foe) return Attitude::Hate;
    return Attitude::Neutral;
}

}  // namespace rage::game
