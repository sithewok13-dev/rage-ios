// The score of a "Legend of the Wasteland": points for kills, more of them for several at once and for the head, times a
// factor that goes up with what the player does well and down with what hits him. What comes of it at the end is a rank.
//
// From the data (onlinecoopscoring and the level's idGameChallenge_Coop): what several kills at once add, what being hit
// and falling take away, how many points make the factor one higher and how many there can be, and the ranks. Not in it:
// the points for one kill, the time within which several count as one deed, and that the points themselves push the factor.
// The first two are as descriptions of the original give them, the last is a guess.
#pragma once
#include <string>
#include <vector>

#include "engine/game/play/contest.h"
#include "engine/game/world/fields.h"

namespace rage::game {

struct LegendRules {
    int kill = 25, head = 50, boss = 75;
    int several[4] = {50, 75, 100, 200};  // two, three, four, and five or more
    float within = 3;                     // seconds
    float covert = 25, brutal = 25;       // for the factor only
    float fall = 2000;                    // what falling takes of it
    float harm = 2;                       // and each point of damage, by how often he was hit
    struct Hits {
        int times = 0;
        float factor = 0;
    };
    std::vector<Hits> hits;
    float perLevel = 500, most = 2000;
    struct Rank {
        int points = 0;
        std::string name;  // a string key
    };
    std::vector<Rank> ranks;  // the lowest first

    void read(const Field* scoring, const Field* challenge);  // either may be null
};

class LegendScore {
public:
    enum class Deed : uint8_t { Head, Double, Triple, Quad, Slaughter, Covert, Brutal, Up, Down, Count };
    struct Kill {
        bool head = false, boss = false, covert = false, brutal = false;
    };

    explicit LegendScore(LegendRules rules = {}) : rules_(std::move(rules)) {}
    void tick(float seconds);
    void killed(const Kill& kill);
    void hurt(float damage);  // the player, by somebody
    void fell();
    std::vector<Deed> take() { return std::exchange(deeds_, {}); }  // since the last call, in that order

    int points() const { return points_; }
    int factor() const;  // 1 and up
    int kills() const { return kills_; }
    int heads() const { return heads_; }
    int several() const { return several_; }  // how often
    int falls() const { return falls_; }
    const LegendRules::Rank* rank() const;  // null: there are none
    const LegendRules& rules() const { return rules_; }

private:
    void push(float points);

    LegendRules rules_;
    std::vector<Deed> deeds_;
    int points_ = 0, kills_ = 0, heads_ = 0, several_ = 0, falls_ = 0;
    int row_ = 0;      // kills within the time of the last
    int hits_ = 0;     // since he last killed somebody
    float since_ = 1e6f, pushed_ = 0;
};

std::string clockText(double seconds);  // "11:05"

}  // namespace rage::game
