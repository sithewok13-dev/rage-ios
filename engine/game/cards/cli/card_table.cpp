// Plays the card game with the cards and decks of the user's copy, many times over, to see whether the rules
// make a fair game that ends:  rage_card_table ROOT [GAMES [CARD...]]
// ROOT is the folder that holds base/. The CARDs are what the player found besides the starter set.
#include <cstdio>
#include <cstdlib>

#include "engine/formats/resources.h"
#include "engine/game/cards/card_match.h"

using namespace rage;
using namespace rage::game;

int main(int argc, char** argv) {
    if (argc < 2) return std::fputs("rage_card_table ROOT [GAMES [CARD...]]\n", stderr), 2;
    const int games = argc > 2 ? std::max(1, std::atoi(argv[2])) : 500;
    GameData data;
    std::string error;
    if (!data.open(argv[1], GameData::Mode::SinglePlayer, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    DeclLibrary decls = DeclLibrary::fromGame(data);
    std::vector<std::string> missing;
    const std::vector<std::string> names = allCards(decls);
    const std::vector<CardDef> all = readCards(decls, names, &missing);
    std::printf("%zu cards, %zu of them missing\n", names.size(), missing.size());
    const Field* starter = decls.find("inventoryitem", "inventory/cardsets/basic_cardset");
    std::vector<std::string> own = starter ? starter->names("edit.giveItemsOnReceive") : std::vector<std::string>{};
    own.insert(own.end(), argv + std::min(argc, 3), argv + argc);
    const std::vector<CardDef> first = readCards(decls, own);
    int bad = int(missing.size()) + (names.empty() ? 1 : 0);
    std::printf("%-34s %5s %6s | with the starter set   | with all cards: won lost tied  rounds\n", "deck", "cost", "points");
    for (const char* npc : {"ai/settlers/wellspring/hendrik", "ai/settlers/subwaytown/teague"}) {
        const Field* def = decls.entityDef(npc);
        const Field* edit = def ? def->find("edit") : nullptr;
        if (!edit) return std::printf("%s is missing\n", npc), 1;
        for (const DeckDef& d : decksOf(decls, *edit)) {
            missing.clear();
            const std::vector<CardDef> theirs = readCards(decls, d.cards, &missing);
            bad += int(missing.size());
            int points = 0;
            for (const CardDef& c : theirs) points += c.points;
            std::printf("%-34s %5d %6d |", d.name.c_str(), d.cost, points);
            for (const auto* owned : {&first, &all}) {
                DeckPlan plan(deckPoints(d.difficulty));
                plan.fill(*owned);
                int results[4] = {};
                double rounds = 0;
                for (int g = 0; g < games; ++g) {
                    CardMatch m(plan.cards(), easedDeck(theirs, d.difficulty, *owned, plan.cards().size(), uint32_t(g + 1)), uint32_t(g + 1));
                    while (m.result() == CardMatch::Result::Running) m.play(m.advise(m.side() == kMe ? 2 : d.difficulty));
                    ++results[int(m.result())];
                    rounds += m.round();
                }
                std::printf(" %2zu cards %3d%% %3d%% %3d%% %5.1f |", plan.cards().size(), results[1] * 100 / games, results[2] * 100 / games, results[3] * 100 / games, rounds / games);
            }
            std::putchar('\n');
        }
    }
    return bad ? 1 : 0;
}
