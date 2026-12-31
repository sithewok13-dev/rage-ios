// The screen of the card game: whom to play, which cards to take along, and the table. See cards/card_table.h for what
// happens and cards/card_match.h for the rules.
#pragma once
#include <functional>
#include <memory>
#include <string>

#include "engine/game/cards/card_table.h"
#include "engine/game/town/town_screens.h"

namespace rage::game {

struct CardTalk {
    std::string opponent;                               // the name, may be empty
    std::function<void(bool won)> over;                 // after each game; not after a tie
    std::function<void(const CardTable::Decks&)> keep;  // the player's decks, whenever they may have changed
    std::string bet, win, lose;                         // sounds
    bool explain = false;                               // the rules come first
};
std::unique_ptr<Screen> makeCardScreen(DeclLibrary& decls, const Purse& purse, TextSource text, const std::vector<DeckDef>& decks, uint32_t seed, const CardTable::Decks& saved, CardTalk talk);

// Something offered for money, yes or no. It only asks; `bought` takes the money.
struct SaleOffer {
    std::string title, text, picture;
    int price = 0;
};
std::unique_ptr<Screen> makeSaleScreen(const Purse& purse, SaleOffer offer, std::function<void()> bought);

}  // namespace rage::game
