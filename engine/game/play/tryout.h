// "Try something": a race, the show, the card game or a legend from the menu, without playing up to it. Each is a campaign of its
// own, set up at that point, which keeps nothing; see Campaign::trying.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rage::game {

class Game;
class Story;
class DeclLibrary;

struct TryOut {
    std::string name;         // for the program
    std::string title, text;  // for the player
    std::string map;          // that it needs
    std::string legend = {};  // the coopMap declaration of one of those
    int harm = 50;            // in such a one: what is left of a hundred points of harm for him who plays it alone
};
constexpr const char* kLegendOver = "engine/legend_over";  // a state of the campaign: the last card of it has been read
constexpr const char* kLegendHarm = "engine/legend_harm";  // and TryOut::harm
const std::vector<TryOut>& tryOuts();
const TryOut* findTryOut(const std::string& name);

// Sets a story up for it: map() is the level to load. False if the game has no such thing.
bool startTryOut(const TryOut& what, Story& story, DeclLibrary& decls, uint32_t seed);

// Tells when it is over. Call step() after each step of the game.
class TryOutWatch {
public:
    TryOutWatch() = default;
    explicit TryOutWatch(const TryOut& what) : cards_(what.name == "cards") {}
    bool step(Game& game);  // true: over. The game has nothing more to do then.

private:
    bool cards_ = false, sat_ = false, over_ = false;
};

}  // namespace rage::game
