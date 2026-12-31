#include "engine/game/app/menu_facts.h"

#include <algorithm>
#include <array>

#include "engine/formats/rage_level.h"
#include "engine/game/app/area_map.h"
#include "engine/game/play/campaign.h"
#include "engine/game/play/credits.h"
#include "engine/game/play/deeds.h"
#include "engine/game/race/race_part.h"

namespace rage::app {

void tellOfGame(MenuFacts& f, game::Game& game) {
    f.mission = true;
    f.campaign = game.story() != nullptr;
    f.canSave = f.campaign && game.calm();
    f.levelMap = game.story() ? game.story()->map() : game.assets().map;
    f.played = game.story() ? game.story()->playSeconds() : 0;
    f.map = hasAreaMap(game.assets().map);
    f.journal = readJournal(game);
    static constexpr const char* kGroups[] = {"Weapons", "To throw", "To use", "Ammo", "Parts", "Schematics", "Collector cards", "Everything else"};
    const bool hands = !game.driving() && game.playerAlive();
    f.workbench = hands && !game.screen();
    f.race = game::Race::of(game) != nullptr;
    if (game::Story* story = game.story())
        for (MenuFacts::Place& p : f.notHere) {
            if (!p.map.empty() && p.map == game.storyWaitsFor()) p.wanted = true;
            for (const game::Game::OpenJob& o : game.openJobs())
                if (const std::set<std::string> maps = story->levelsOf(o.job); !p.map.empty() && maps.count(p.map)) p.wanted = true;
        }
    f.things.clear();
    std::array<std::vector<MenuFacts::Thing>, std::size(kGroups)> sorted;
    for (const game::Game::Thing& t : game.things()) {
        const bool weapon = game::isWeapon(t.item), thrown = game::isThrowable(t.item);
        MenuFacts::Thing m;
        m.item = t.item, m.title = t.name, m.held = t.held;
        if (t.count > 1) m.detail = std::to_string(t.count);
        if (!weapon && !thrown) m.use = game.usable(t.item);
        const bool used = !m.use.empty() || game::isBandage(t.item);
        m.usable = hands && !t.held && (weapon || thrown || used);
        const auto in = [&](const char* folder) { return t.item.rfind(folder, 0) == 0; };
        const size_t group = weapon ? 0 : thrown ? 1 : used ? 2 : in("ammo/") ? 3 : in("inventory/ingredients/") ? 4 : in("inventory/recipes/") ? 5 : in("inventory/collectorcard/") ? 6 : 7;
        m.group = kGroups[group], m.aside = group > 2;
        sorted[group].push_back(std::move(m));
    }
    for (std::vector<MenuFacts::Thing>& all : sorted)
        for (MenuFacts::Thing& m : all) f.things.push_back(std::move(m));
    f.feats.clear();
    if (game.deeds() && game.story()) {
        // Of a copy: the game itself is to notice, and to say, when one is reached.
        game::Deeds deeds = *game.deeds();
        std::vector<game::Achievement> all = game::readAchievements(*game.assets().decls);
        game::judge(all, deeds, game);
        for (const game::Achievement& a : all) f.feats.push_back({game.assets().strings.get(a.title, a.id), game.assets().strings.get(a.text, ""), a.have, a.need, a.done});
    }
    f.credits.clear();
    const auto* list = game.assets().decls->find("credits", "credits");
    if (!list) return;
    for (const game::CreditLine& l : game::readCredits(*list, [&](const std::string& id) { return game.assets().strings.get(id); })) {
        if (l.kind != game::CreditLine::Kind::Name) {
            // Nobody under the last one: a headline.
            f.credits.push_back({l.left, ""});
            continue;
        }
        if (f.credits.empty()) f.credits.push_back({"", ""});
        std::string& who = f.credits.back().second;
        who += (who.empty() ? "" : "\n") + l.left + (l.right.empty() ? "" : l.left.empty() ? l.right : ", " + l.right);
    }
}

std::vector<game::Game::Choice> quickChoices(game::Game& game) {
    std::vector<game::Game::Choice> all = game.choices();
    game::Game::Choice throws, uses;
    throws.name = "To throw", uses.name = "To use";
    for (const game::Game::Thing& t : game.things()) {
        if (game::isThrowable(t.item)) throws.rounds.push_back({t.item, t.name, t.count, t.held});
        else if (!game::isWeapon(t.item) && (game::isBandage(t.item) || !game.usable(t.item).empty())) uses.rounds.push_back({t.item, t.name, t.count, false});
    }
    for (game::Game::Choice* c : {&throws, &uses})
        if (!c->rounds.empty()) all.push_back(std::move(*c));
    return all;
}

std::vector<MenuFacts::Place> missingPlaces(const Installation& here) {
    std::vector<MenuFacts::Place> out;
    const auto lacks = [](const InstallationFile& f) { return !f.there || f.partly; };
    const auto stem = [](const std::string& path) {
        const std::string name = path.substr(path.rfind('/') + 1);
        return name.substr(0, name.rfind('.'));
    };
    // In the order of the story.
    for (const std::string& map : game::Campaign::openMaps())
        for (const InstallationFile& f : here.files)
            if (lacks(f) && stem(f.path) == stem(game::Campaign::pagesOf(map)) && std::find(f.levels.begin(), f.levels.end(), map) != f.levels.end()) {
                MenuFacts::Place p;
                p.title = levelTitle(map), p.file = f.path, p.map = map, p.first = game::Campaign::inFirstPart(map), p.partly = f.partly;
                if (map.find("/sewer_level_") != std::string::npos) p.title = "Sewers";
                if (out.empty() || out.back().file != p.file) out.push_back(std::move(p));
            }
    for (const InstallationFile& f : here.files) {
        if (!lacks(f) || std::any_of(out.begin(), out.end(), [&](const MenuFacts::Place& p) { return p.file == f.path; })) continue;
        MenuFacts::Place p;
        p.file = f.path, p.partly = f.partly;
        const std::string name = stem(f.path);
        if (f.levels.empty()) {
            const bool sounds = f.path.find(".streamed") != std::string::npos;
            p.title = sounds ? "Voices" : name == "streamed" ? "Sounds and music" : name.find("_vmtr") == 0 ? "People, things and menus" : name;
            p.without = sounds ? (f.partly ? "Some are silent" : "Nobody is heard talking") : name == "streamed" ? (f.partly ? "Some are silent" : "It is silent") : name.find("_vmtr") == 0 ? "They have no pictures" : "";
        } else {
            std::string where;
            for (const std::string& map : f.levels)
                if (game::Campaign::finished(map) && where.find(levelTitle(map)) == std::string::npos) where += (where.empty() ? "" : ", ") + levelTitle(map);
            if (where.empty()) continue;  // nobody gets there
            p.title = "Part of " + where, p.without = "That part is gray";
        }
        out.push_back(std::move(p));
    }
    return out;
}

std::string playedFor(double seconds) {
    const long minutes = seconds > 0 && seconds < 1e9 ? long(seconds / 60) : 0;
    const std::string rest = std::to_string(minutes % 60);
    return std::to_string(minutes / 60) + (rest.size() < 2 ? ":0" : ":") + rest + " played";
}

}  // namespace rage::app
