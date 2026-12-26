#include "engine/game/app/menu_facts.h"

#include <algorithm>

#include "engine/game/app/area_map.h"
#include "engine/game/play/deeds.h"
#include "engine/game/race/race_part.h"
#include "engine/game/town/credits.h"

namespace rage::app {

void tellOfGame(MenuFacts& f, game::Game& game) {
    f.mission = true;
    f.campaign = game.story() != nullptr;
    f.canSave = f.campaign && game.calm();
    f.map = hasAreaMap(game.assets().map);
    f.journal = readJournal(game);
    static constexpr const char* kGroups[] = {"Weapons", "To throw", "Everything else"};
    const bool hands = !game.driving() && game.playerAlive();
    f.workbench = hands && !game.screen();
    f.race = game::Race::of(game) != nullptr;
    f.things.clear();
    for (const char* const group : kGroups)
        for (const game::Game::Thing& t : game.things()) {
            const bool weapon = game::isWeapon(t.item), thrown = game::isThrowable(t.item);
            if (group != kGroups[weapon ? 0 : thrown ? 1 : 2]) continue;
            MenuFacts::Thing m;
            m.item = t.item, m.title = t.name, m.group = group, m.held = t.held;
            if (t.count > 1) m.detail = std::to_string(t.count);
            if (!weapon && !thrown) m.use = game.usable(t.item);
            m.usable = hands && !t.held && (weapon || thrown || !m.use.empty() || game::isBandage(t.item));
            f.things.push_back(std::move(m));
        }
    f.feats.clear();
    if (game.deeds() && game.story()) {
        // Of a copy: the game itself is to notice, and to say, when one is reached.
        game::Deeds deeds = *game.deeds();
        std::vector<game::Achievement> all = game::readAchievements(*game.assets().decls);
        game::judge(all, deeds, game);
        for (const game::Achievement& a : all) f.feats.push_back({game.assets().strings.get(a.title, a.id), game.assets().strings.get(a.text, ""), a.have, a.need, a.done});
    }
    f.credits.clear();
    using Kind = game::CreditLine::Kind;
    for (const game::CreditLine& l : game::readCredits(*game.assets().decls, game.assets().strings)) {
        if (l.kind == Kind::Heading || l.kind == Kind::Role) {
            // Nobody under the last one: a headline.
            f.credits.push_back({l.text, ""});
            continue;
        }
        if (f.credits.empty()) f.credits.push_back({"", ""});
        std::string& who = f.credits.back().second;
        who += (who.empty() ? "" : "\n") + l.text + (l.second.empty() ? "" : l.text.empty() ? l.second : ", " + l.second);
    }
}

std::string playedFor(double seconds) {
    const long minutes = seconds > 0 && seconds < 1e9 ? long(seconds / 60) : 0;
    const std::string rest = std::to_string(minutes % 60);
    return std::to_string(minutes / 60) + (rest.size() < 2 ? ":0" : ":") + rest + " played";
}

}  // namespace rage::app
