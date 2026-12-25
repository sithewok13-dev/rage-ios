#include "engine/game/vehicle/curve_table.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "engine/formats/decl.h"

namespace rage::game {

bool CurveTable::parse(std::string_view text) {
    CurveTable t;
    t.max_ = 1;
    size_t at = 0;
    auto next = [&] {
        while (at < text.size() && (text[at] == ',' || (unsigned char)text[at] <= ' ')) ++at;
        const size_t from = at;
        if (at < text.size() && std::string_view("{}:").find(text[at]) != std::string_view::npos) return text.substr(at++, 1);
        while (at < text.size() && std::string_view("{}:,").find(text[at]) == std::string_view::npos && (unsigned char)text[at] > ' ') ++at;
        return text.substr(from, at - from);
    };
    auto number = [&](std::string_view word, float& out) {
        double v;
        if (!parseDeclNumber(word, v) || !std::isfinite(v)) return false;
        return out = float(v), true;
    };
    if (next() != "{") return false;
    std::string_view word;
    while ((word = next()) != "{") {
        if (word.empty()) return false;
        float* target = word == "min" ? &t.min_ : word == "max" ? &t.max_ : word == "left" ? &t.left_ : word == "right" ? &t.right_ : nullptr;
        if (target && !number(next(), *target)) return false;
        if (word == "spline") t.smooth_ = true;
    }
    bool pairs = false;
    word = next();
    while (word != "}") {
        float a, b;
        if (!number(word, a)) return false;
        word = next();
        if (word == ":") {
            if (!number(next(), b)) return false;
            pairs = true, word = next();
        } else {
            b = a, a = float(t.points_.size());
        }
        if (t.points_.size() >= 4096 || (!t.points_.empty() && !(a > t.points_.back().first))) return false;
        t.points_.push_back({a, b});
    }
    if (t.points_.empty()) return false;
    if (!pairs && t.points_.size() > 1)
        for (auto& p : t.points_) p.first /= float(t.points_.size() - 1);

    // Slopes that never overshoot: flat at peaks, the harmonic mean of the neighbouring slopes elsewhere.
    const size_t n = t.points_.size();
    t.slopes_.assign(n, 0);
    auto rise = [&](size_t i) { return (t.points_[i + 1].second - t.points_[i].second) / (t.points_[i + 1].first - t.points_[i].first); };
    for (size_t i = 0; t.smooth_ && i < n && n > 1; ++i) {
        if (i == 0 || i + 1 == n) {
            t.slopes_[i] = rise(i ? i - 1 : 0);
            continue;
        }
        const float a = rise(i - 1), b = rise(i);
        t.slopes_[i] = a * b > 0 ? 2 * a * b / (a + b) : 0;
    }
    *this = std::move(t);
    return true;
}

float CurveTable::operator()(float x) const {
    if (points_.empty()) return min_;
    const float range = right_ - left_;
    x = range != 0 ? (x - left_) / range : 0;
    x = std::clamp(std::isfinite(x) ? x : 0.0f, 0.0f, 1.0f);
    float y;
    if (x <= points_.front().first) {
        y = points_.front().second;
    } else if (x >= points_.back().first) {
        y = points_.back().second;
    } else {
        const size_t i = size_t(std::upper_bound(points_.begin(), points_.end(), x, [](float v, const auto& p) { return v < p.first; }) - points_.begin()) - 1;
        const float w = points_[i + 1].first - points_[i].first, t = (x - points_[i].first) / w;
        const float a = points_[i].second, b = points_[i + 1].second;
        if (smooth_) {
            const float s = 1 - t;
            y = s * s * (1 + 2 * t) * a + t * t * (3 - 2 * t) * b + s * t * w * (s * slopes_[i] - t * slopes_[i + 1]);
        } else {
            y = a + (b - a) * t;
        }
    }
    return min_ + (max_ - min_) * y;
}

}  // namespace rage::game
