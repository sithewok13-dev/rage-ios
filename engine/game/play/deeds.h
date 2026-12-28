// What the player has done over all his games, counted for the achievements that the data lists, and these with how far
// he is. The app keeps it in a file of its own: the end of the game cannot be saved, and whoever begins anew keeps what he
// has. What can be read from the game itself - jobs, things, cards - is; once an achievement is reached it stays.
//
// "met/..." says that he has come across something, for the questions of the app; see questions.h there.
//
// Those of the levels and matches for several players are left out: there are none here.
#pragma once
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace rage::game {

class DeclLibrary;
class Game;

class Deeds {
public:
    // Names are like those of the data: "RAGE_STAT_VEHICLE_KILLS"; case does not matter.
    void add(std::string_view name, int n = 1);
    void most(std::string_view name, int value);  // the best that there was
    int count(std::string_view name) const;
    bool any(std::string_view beginning) const;    // of whose names begin so
    bool takeChanged() { return std::exchange(changed_, false); }  // since it was asked last

    // `name value` lines. What makes no sense is left out.
    std::string text() const;
    static Deeds parse(std::string_view text);

private:
    std::map<std::string, int> counts_;
    bool changed_ = false;
};

struct Achievement {
    std::string id, title, text;  // the last two are string ids
    int have = 0, need = 1;
    bool done = false;

    struct Item {
        std::string name;
        int count = 1;
    };
    std::vector<Item> stats, items;
    std::vector<std::string> jobs, races, places, others;
    bool allStats = true, allRaces = true;
};
// In the order of the data, none of them done.
std::vector<Achievement> readAchievements(DeclLibrary& decls);
// How far each is, by `deeds` and by the game that is played. True if one was reached just now; `reached` gets those.
bool judge(std::vector<Achievement>& all, Deeds& deeds, Game& game, std::vector<const Achievement*>* reached = nullptr);

// How the player kills from here to the end of the block, if it is not with what he holds: for Game::strikeBody.
class Means {
public:
    Means(Game& game, std::string with);
    ~Means();
    Means(const Means&) = delete;
    Means& operator=(const Means&) = delete;

private:
    Game& game_;
    std::string before_;
};

}  // namespace rage::game
