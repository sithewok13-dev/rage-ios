// An arrow that points now here and now there while the player gets nowhere. Whatever the way-finding has learnt by then
// does not fit together: it is better forgotten, as it is when a game is loaded.
#pragma once
#include <vector>

#include "engine/core/math.h"

namespace rage::game {

class ArrowSway {
public:
    // Every half second. `target`: where the arrow points, `goal`: where it leads in the end, `walks`: whether the player
    // tries to get on. True once it is time to look afresh; then not again for a while.
    bool look(Vec3 feet, Vec3 target, Vec3 goal, bool walks);
    void drop() { *this = {}; }

private:
    Vec3 from_, goal_, last_;
    float walked_ = 0, pause_ = 0;
    int turns_ = 0;
    bool begun_ = false;
};

// Two ways can each lead to where the other one is the better one: then the arrow turns round at every look, and whoever follows it
// goes to and fro between two places. So after some turns it stays with one of them, first the longer one, as the other mostly
// leads through something; and with the other one if that did not get him on.
class ArrowHold {
public:
    // Every half second. `target`: where the arrow points, `goal`: where that way leads to; with another one it begins anew. `line`: the way it shows. The way to show instead, or an empty one.
    std::vector<Vec3> look(Vec3 feet, Vec3 target, Vec3 goal, const std::vector<Vec3>& line, bool walks);
    void drop() { *this = {}; }
    bool holds() const { return !held_.empty(); }

private:
    void begin(Vec3 feet, Vec3 goal);

    Vec3 from_, goal_, last_;
    std::vector<Vec3> before_, held_, other_;
    float since_ = 0, tried_ = 0, pause_ = 0;
    int turns_ = 0;
    bool begun_ = false;
};

// Somebody who wants to get to a thing and cannot: it lies up on a rock, say, and he runs up against its foot.
class OutOfReach {
public:
    // Every half second while he wants to. `wish`: where he walks to. True once he has tried for long; then it begins anew.
    bool look(Vec3 feet, Vec3 thing, Vec3 wish);
    void drop() { *this = {}; }

private:
    float nearest_ = 1e9f, tried_ = 0;
};

}  // namespace rage::game
