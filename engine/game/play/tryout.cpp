#include "engine/game/play/tryout.h"

#include <algorithm>

#include "engine/game/play/game.h"
#include "engine/game/race/race_defs.h"
#include "engine/game/story/story_steps.h"
#include "engine/game/world/legend.h"

namespace rage::game {

namespace {

constexpr const char* kTown = "game/wasteland1/wellspring";
constexpr const char* kTable = "idMiniGameVolume_RCG";

const char* raceOf(const std::string& name) {
    return name == "clock" ? "races/dusty8/forward/timetrial" : name == "race" ? "races/dusty8/forward/sponsored" : nullptr;
}

}  // namespace

const std::vector<TryOut>& tryOuts() {
    static const std::vector<TryOut> all{
        {"race", "A race", "Three laps against three other drivers", "game/tracks/dusty8"},
        {"clock", "A race against the clock", "Three laps alone, to learn how to drive", "game/tracks/dusty8"},
        {"show", "Mutant Bash TV", "The whole show, from the first round to the last", "game/wasteland1/bash_tv"},
        {"resupply", "Rusty’s Resupply", "For two players. Alone you carry the supplies of both and take half the harm", "game/online/dam_facility_coop", "online/coop/dam_facility"},
        {"toy", "A New Toy", "For two players. Alone you carry the supplies of both and take a third less harm", "game/online/plaza_coop", "online/coop/plaza", 65},
        {"cards", "The card game", "At the table in the first town, with a set of cards", kTown},
    };
    return all;
}

const TryOut* findTryOut(const std::string& name) {
    const std::vector<TryOut>& all = tryOuts();
    const auto it = std::find_if(all.begin(), all.end(), [&](const TryOut& t) { return t.name == name; });
    return it == all.end() ? nullptr : &*it;
}

bool startTryOut(const TryOut& what, Story& story, DeclLibrary& decls, uint32_t seed) {
    if (what.name == "show") return startAtStep(story, decls, "contest");
    if (what.name == "cards") {
        if (!startAtStep(story, decls, "report")) return false;
        // The set that the first town sells, and enough besides that one wins about every second game against an easy deck
        // (counted with rage_card_table).
        for (const char* item : {"cardsets/basic_cardset", "collectorcard/item_sentry_bot_upgrade", "collectorcard/settler_marshall", "collectorcard/item_turret", "collectorcard/settler_jk_stiles", "collectorcard/mutant_dyno",
                                 "collectorcard/bandit_shrouded_minigun", "collectorcard/settler_sally_le_prine"})
            story.give(std::string("inventory/") + item, 1);
        return true;
    }
    if (isLegendMap(what.map)) {
        // Which of the layers of the map are this one's is said where the original lists them for choosing.
        const Field* const list = decls.find("coopmap", what.legend);
        if (!list) return false;
        std::set<std::string> layers;
        for (const Field* c : list->list("edit.challenges"))
            if (const std::string l = lowerName(c->text("mapLayers")); !l.empty() && layers.empty()) layers.insert(l);
        story.startAt(what.map, "base_player_start", {}, layers);
        story.setGameState(kLegendHarm, what.harm);
        return true;
    }
    RaceDef race;
    const char* const name = raceOf(what.name);
    // With the buggy and what is on it by then.
    if (!name || !startAtStep(story, decls, "guns") || !readRace(decls, name, race) || !enterRace(decls, story, race, seed, kTown, "")) return false;
    return story.goThere();
}

bool TryOutWatch::step(Game& game) {
    if (over_) return true;
    if (game.leaving()) return over_ = true;
    if (const Story* const s = game.story(); s && s->gameState(kLegendOver) != 0) return over_ = true;
    if (!cards_) return false;
    if (game.screen()) return sat_ = true, false;
    if (sat_) return over_ = true;
    World& w = game.world();
    for (const Entity& e : w.entities())
        if (e.active && e.className == kTable) {
            w.activate(e.id, w.player());
            break;
        }
    return false;
}

}  // namespace rage::game
