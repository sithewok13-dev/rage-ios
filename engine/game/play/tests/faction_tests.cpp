// Who is on whose side.
#include "engine/game/play/factions.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;

namespace {

std::string faction(const std::string& parent, std::initializer_list<std::pair<const char*, const char*>> says) {
    std::string s = "{ edit = { " + (parent.empty() ? "" : "parentFaction = \"" + parent + "\"; ") + "relationships = { relationships = { num = " + std::to_string(says.size()) + ";";
    int i = 0;
    for (const auto& [other, what] : says) s += " item[" + std::to_string(i++) + "] = { otherFaction = \"faction/" + other + "\"; attitude = \"ATTITUDE_" + what + "\"; }";
    return s + " } } } }";
}

Field fields(const std::string& text) {
    Decl d;
    std::string error;
    CHECK(d.parse(text, error));
    return fieldsFrom(&d.root());
}

struct Sides {
    std::map<std::string, std::string> files;
    DeclLibrary decls{[this](const std::string& type, const std::string& name, std::string& text) {
        const auto it = files.find(type + "/" + name);
        if (it == files.end()) return false;
        text = it->second;
        return true;
    }};
    Factions factions{decls};
    Sides() {
        files["faction/faction/bandits"] = faction("", {{"settlers", "HATE"}, {"player", "HATE"}, {"bandits", "LIKE"}, {"regime", "HATE"}});
        files["faction/faction/bandit/loud"] = faction("faction/bandits", {{"settlers", "NEUTRAL"}});
        files["faction/faction/settlers"] = faction("", {{"regime", "NEUTRAL"}, {"bandits", "HATE"}, {"player", "NEUTRAL"}});
        files["faction/faction/settlers/resistance"] = faction("faction/settlers", {{"regime", "DESPISE"}, {"player", "LIKE"}});
        files["faction/faction/regime"] = faction("", {{"settlers", "NEUTRAL"}, {"settlers/resistance", "HATE"}, {"player", "HATE"}});
        files["faction/faction/player"] = faction("", {{"bandits", "HATE"}});
        files["faction/faction/wild"] = faction("", {{"wild", "HATE"}, {"player", "HATE"}});
        files["faction/faction/loop"] = faction("faction/loop", {});
    }
    Attitude between(const char* a, const char* b) { return factions.attitude({std::string("faction/") + a, {}}, {std::string("faction/") + b, {}}); }
};

}  // namespace

TEST(faction_relationships) {
    Sides w;
    CHECK(w.between("bandits", "player") == Attitude::Hate && w.between("player", "bandits") == Attitude::Hate);
    CHECK(w.between("bandit/loud", "player") == Attitude::Hate);       // from the parent
    CHECK(w.between("bandit/loud", "settlers") == Attitude::Neutral);  // its own word comes first
    CHECK(w.between("settlers", "bandit/loud") == Attitude::Hate);     // of the other's parent
    CHECK(w.between("bandit/loud", "bandits") == Attitude::Like && w.between("bandit/loud", "bandit/loud") == Attitude::Like);
    CHECK(w.between("regime", "settlers") == Attitude::Neutral && w.between("regime", "settlers/resistance") == Attitude::Hate);
    CHECK(w.between("settlers/resistance", "bandits") == Attitude::Hate && w.between("settlers/resistance", "player") == Attitude::Like);
    CHECK(w.between("settlers", "settlers") == Attitude::Like);  // nothing said about themselves
    CHECK(w.between("wild", "wild") == Attitude::Hate);
    CHECK(w.between("loop", "bandits") == Attitude::Neutral && w.between("loop", "loop") == Attitude::Like && w.between("unheard_of", "player") == Attitude::Neutral);
    CHECK(w.factions.hostile({"faction/settlers/resistance", {}}, {"faction/regime", {}}));
    CHECK(!w.factions.hostile({"faction/settlers", {}}, Factions::player()) && !w.factions.friends({"faction/settlers", {}}, Factions::player()));
}

TEST(faction_of_somebody) {
    Sides w;
    // A man of the town whose type says bandit, as the maps have them, is no enemy.
    const Side guard = Factions::sideOf(fields("factionType = \"FACTIONTYPE_BANDIT\"; faction = { myFaction = \"faction/settlers\"; }"));
    CHECK(guard.faction == "faction/settlers" && !w.factions.hostile(guard, Factions::player()));
    const Side calm = Factions::sideOf(fields("faction = { myFaction = \"faction/bandits\"; relationships = { relationships = { num = 2;"
                                              " item[0] = { otherFaction = \"faction/player\"; attitude = \"ATTITUDE_LIKE\"; }"
                                              " item[1] = { otherFaction = \"faction/bandits\"; attitude = \"ATTITUDE_HATE\"; } } } }"));
    CHECK(w.factions.friends(calm, Factions::player()) && w.factions.hostile(calm, {"faction/bandit/loud", {}}));
    CHECK(w.factions.hostile(calm, {"faction/settlers", {}}));  // the rest is as with all bandits
    CHECK(Factions::sideOf(fields("factionType = \"FACTIONTYPE_MUTANT\";")).faction == "faction/muties");
    CHECK(Factions::sideOf(fields("health = 5;")).faction == "faction/bandits");
    // Without any faction decls the usual enemies still are.
    Sides none;
    none.files.clear();
    CHECK(none.factions.hostile({"faction/bandit/ghost", {}}, Factions::player()) && none.factions.hostile({"faction/regime", {}}, Factions::player()));
    CHECK(!none.factions.hostile({"faction/settlers/subway", {}}, Factions::player()));
}
