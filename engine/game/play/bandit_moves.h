// The ways a kind of character has for getting over things and into a level: climbing, vaulting, dropping from a
// ledge, crawling out of a pipe. Path data and entities name them; the clips, and what may follow them, such as one
// of several landings, come from the character's animation web.
#pragma once
#include <map>
#include <memory>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace rage::game {

class AnimWeb;

class MoveTable {
public:
    struct Move {
        std::string name, clip;  // "club_override/climbrail64" and an alias of the model
        std::vector<int> next;   // moves that can continue it; none: it ends on its feet
    };
    // Keeps only this part of the web, which is small, and the clips of its other nodes. `webName` is that of its decl, "ai/mutant_skinny/club/combined".
    MoveTable(const AnimWeb& web, std::string_view webName);

    // Who holds a weapon with this animation prefix ("club"; empty for none) knows the move `name` as path data write
    // it, ".../body/$weaponoverride/climbrail64", or as spawn settings do, "ANIMOVERRIDE_ENTRANCE_CLIMB_PIPE_CAGE_96".
    // -1 if it does not, or if the move is made for others. With `anyWeapon` the weapon in the name does not count.
    int find(std::string_view name, const std::string& prefix, bool anyWeapon = false) const;
    const Move& move(int i) const { return moves_[size_t(i)]; }
    size_t size() const { return moves_.size(); }

    // The clips to play one after another. Where several can follow the dice decide.
    std::vector<std::string> chain(int first, std::mt19937& rng) const;

    // The clip of any node, as scenes write it: ".../body/rifle_transition/runforward_to_idle". Empty if there is none.
    std::string clipOf(std::string_view node) const;

private:
    std::string family_;  // "ai/mutant_skinny/"
    std::vector<Move> moves_;
    std::map<std::string, int> byName_;
    std::map<std::string, std::string> clips_;
};

}  // namespace rage::game
