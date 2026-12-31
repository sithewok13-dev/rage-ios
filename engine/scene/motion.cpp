#include "engine/scene/motion.h"

#include <cmath>

namespace rage {
namespace {
constexpr size_t kMostSteps = 64;
float& part(Vec4& v, int i) { return i == 0 ? v.x : i == 1 ? v.y : i == 2 ? v.z : v.w; }
}  // namespace

float MotionTable::at(float x) const {
    if (points.empty() || !std::isfinite(x)) return 0;
    if (!clamp) x -= std::floor(x);
    size_t next = 0;
    while (next < points.size() && points[next].x <= x) ++next;
    if (clamp && (!next || next == points.size())) return next ? points.back().y : points[0].y;
    const Vec2 a = next ? points[next - 1] : Vec2{points.back().x - 1, points.back().y}, b = next < points.size() ? points[next] : Vec2{points[0].x + 1, points[0].y};
    return snap || !(b.x > a.x) ? a.y : a.y + (b.y - a.y) * clampf((x - a.x) / (b.x - a.x), 0, 1);
}

bool Motion::add(Step s) {
    if (steps_.size() >= kMostSteps || s.into < -2 || s.into > 3) return false;
    for (const Term* t : {&s.a, &s.b})
        if ((t->kind == Term::Kind::Step && t->step >= steps_.size()) || t->part < -1 || t->part > 3) return false;
    if (s.kind == Step::Kind::Table && !s.table) return false;
    steps_.push_back(std::move(s));
    return true;
}

bool Motion::moves() const {
    for (const Step& s : steps_)
        if (s.a.kind == Term::Kind::Time || (s.b.kind == Term::Kind::Time && s.kind != Step::Kind::Table)) return true;
    return false;
}

Vec4 Motion::at(float time) const {
    Vec4 own = start_, made[kMostSteps];
    for (size_t i = 0; i < steps_.size(); ++i) {
        const Step& s = steps_[i];
        const auto value = [&](const Term& t) {
            Vec4 v{t.number, t.number, t.number, t.number};
            if (t.kind == Term::Kind::Time) v = {time, time, time, time};
            if (t.kind == Term::Kind::Own) v = own;
            if (t.kind == Term::Kind::Step) v = made[t.step];
            if (t.part >= 0) v.x = v.y = v.z = v.w = part(v, t.part);
            return v;
        };
        Vec4 a = value(s.a), b = value(s.b), &out = made[i];
        for (int k = 0; k < 4; ++k) {
            const float x = part(a, k), y = part(b, k);
            float& to = part(out, k);
            switch (s.kind) {
                case Step::Kind::Add: to = x + y; break;
                case Step::Kind::Subtract: to = x - y; break;
                case Step::Kind::Multiply: to = x * y; break;
                case Step::Kind::Divide: to = y != 0 ? x / y : 0; break;
                case Step::Kind::Table: to = s.table->at(x); break;
                case Step::Kind::Take: to = x; break;
            }
        }
        if (s.into == -1) own = out;
        if (s.into >= 0) part(own, s.into) = part(out, s.into);
    }
    return own;
}

bool hops(const Motion& m) {
    if (!m.moves()) return false;
    constexpr int kEach = 60, kSeconds = 10;
    constexpr float kFar = 0.04f;  // of the picture's width between two frames
    float last = m.at(0).w;
    for (int s = 0; s < kSeconds; ++s) {
        int jumps = 0;
        for (int i = 1; i <= kEach; ++i) {
            const float now = m.at(float(s) + float(i) / kEach).w, d = std::fabs(now - last);
            if (std::fabs(d - std::round(d)) > kFar) ++jumps;
            last = now;
        }
        if (jumps > 3 && jumps < kEach / 2) return true;
    }
    return false;
}

}  // namespace rage
