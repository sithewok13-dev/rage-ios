// Where a controller is in the quick choice of weapons: columns next to each other, each with a head and what is below it.
#pragma once
#include <algorithm>
#include <vector>

#include "engine/game/app/pad_keys.h"

namespace rage::app {

struct ArmsColumn {
    bool head = true;  // can be chosen itself: a weapon. The others only have a name.
    int rows = 0;      // below it
};

struct ArmsFocus {
    int column = 0, row = 0;  // 0: the head

    void key(MenuKey k, const std::vector<ArmsColumn>& all) {
        if (k == MenuKey::Left || k == MenuKey::PreviousTab) --column;
        if (k == MenuKey::Right || k == MenuKey::NextTab) ++column;
        if (k == MenuKey::Up) --row;
        if (k == MenuKey::Down) ++row;
        keep(all);
    }
    void keep(const std::vector<ArmsColumn>& all) {
        column = std::clamp(column, 0, std::max(0, int(all.size()) - 1));
        if (all.empty()) return void(row = 0);
        const ArmsColumn& c = all[size_t(column)];
        row = std::clamp(row, c.head ? 0 : 1, std::max(c.head ? 0 : 1, c.rows));
    }
};

}  // namespace rage::app
