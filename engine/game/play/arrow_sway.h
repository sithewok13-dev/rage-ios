// An arrow that points now here and now there while the player gets nowhere. Whatever the way-finding has learnt by then
// does not fit together: it is better forgotten, as it is when a game is loaded.
#pragma once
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

}  // namespace rage::game
