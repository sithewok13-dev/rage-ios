// The curves that tuning data refers to by name: `table` decls such as
//   { spline clamp min 18 max 38 left 0 right 1 {0:0, 0.03:0.94, 1:0} }
// left..right is the range of the input and min..max that of the output. The points are pairs of fractions of
// these ranges, or just outputs at even distances.
#pragma once
#include <string_view>
#include <utility>
#include <vector>

namespace rage::game {

class CurveTable {
public:
    CurveTable() = default;
    explicit CurveTable(float constant) : min_(constant), max_(constant) {}
    bool parse(std::string_view text);  // leaves the curve alone if the text is damaged

    bool empty() const { return points_.empty() && min_ == 0 && max_ == 0; }
    float operator()(float x) const;  // the input is limited to left..right
    float lowest() const { return min_; }
    float highest() const { return max_; }

private:
    float min_ = 0, max_ = 0, left_ = 0, right_ = 1;
    bool smooth_ = false;
    std::vector<std::pair<float, float>> points_;  // by rising input
    std::vector<float> slopes_;                    // at the points, for smooth curves
};

}  // namespace rage::game
