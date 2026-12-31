// Values of a material that change with the time, as its text says: "temp1 = time * 0.25", "temp2 = pulseFlicker[ temp1 ]",
// "lightColor = temp2 * lightColor".
#pragma once
#include <memory>
#include <string>
#include <vector>

#include "engine/core/math.h"

namespace rage {

struct MotionTable {
    std::vector<Vec2> points;   // ascending x from 0 to 1, where it begins again
    bool snap = false;          // jumps from one to the next instead of moving there
    bool clamp = false;         // stays at its ends instead of beginning again
    float at(float x) const;
};

// Up to four numbers. Without any steps they are what they were given as.
class Motion {
public:
    Motion() = default;
    Motion(Vec4 fixed) : start_(fixed) {}  // NOLINT: a number is a motion that stands still

    struct Term {  // a number, the time, one of the four as they are at the start of the step, or what a step made
        enum class Kind : uint8_t { Number, Time, Own, Step } kind = Kind::Number;
        float number = 0;
        int8_t part = -1;    // which of the four of it; -1: each its own
        uint16_t step = 0;
    };
    struct Step {
        enum class Kind : uint8_t { Add, Subtract, Multiply, Divide, Table, Take } kind = Kind::Take;
        Term a, b;
        std::shared_ptr<const MotionTable> table;  // of Table: at a
        int8_t into = -2;    // -2: only a step; -1: becomes the value; 0 to 3: one part of it
    };
    // False when it refers to what is not there yet.
    bool add(Step s);
    bool moves() const;  // changes with the time
    size_t steps() const { return steps_.size(); }
    Vec4 at(float time) const;

private:
    Vec4 start_{0, 0, 0, 0};
    std::vector<Step> steps_;
};

// Whether the last of the four, which moves a picture along, jumps more often than three times a second: a neon sign that
// shows one picture after the other. What glides does not.
bool hops(const Motion& m);

}  // namespace rage
