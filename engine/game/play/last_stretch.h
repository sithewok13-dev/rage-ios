// The last stretch of a way in open country, where neither a road nor the paths lead to the goal: a door up on a slope.
// The way that is planned ends with a straight line there. If nobody walks that line, the ground itself is searched.
#pragma once
#include <vector>

#include "engine/game/play/floor_way.h"
#include "engine/game/play/way_out.h"

namespace rage::game {

class LastStretch {
public:
    void clear() { way_.clear(), known_ = needed_ = false; }
    // `line` is the way as planned, from the player to the goal. The way over the ground from `feet`, if it takes one and
    // it is known; call it now and then.
    std::vector<Vec3> look(const SolidWorld& world, const LevelSolids* things, const Traces& trace, const std::vector<Vec3>& line, Vec3 feet, Vec3 goal, const FloorWay::Links& links = {});
    void step(Vec3 feet, int work);  // the search takes many of these
    bool needed() const { return needed_; }
    bool seeking() const { return needed_ && way_.seeking() && way_.size() < kMostSquares; }

private:
    static constexpr size_t kMostSquares = 60000;
    FloorWay way_{0.72f};  // on what is steeper he slides back, and out there it goes on for long
    Vec3 goal_, from_;  // of the straight line that was tried
    bool known_ = false, needed_ = false;
};

}  // namespace rage::game
