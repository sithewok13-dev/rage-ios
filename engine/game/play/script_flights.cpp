#include "engine/game/play/script_flights.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace rage::game {
namespace {

// The script without comments and spaces, which leaves little to go wrong in looking for a call.
std::string squeeze(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '/' && i + 1 < s.size() && s[i + 1] == '/') {
            while (i < s.size() && s[i] != '\n') ++i;
            out += '\n';
        } else if (s[i] == '/' && i + 1 < s.size() && s[i + 1] == '*') {
            i = s.find("*/", i + 2);
            if (i == std::string::npos) break;
            ++i;
        } else if (s[i] == '\n' || !std::isspace(static_cast<unsigned char>(s[i]))) {
            out += s[i];
        }
    }
    return out;
}

// What stands between the brackets of `call` in s[from, to).
bool argument(const std::string& s, size_t from, size_t to, const char* call, std::string& out) {
    const size_t at = s.find(call, from);
    if (at == std::string::npos || at >= to) return false;
    const size_t start = s.find('(', at), end = s.find(')', at);
    if (start == std::string::npos || end == std::string::npos || end < start || end >= to) return false;
    out = s.substr(start + 1, end - start - 1);
    return true;
}

}  // namespace

std::map<std::string, Flight> readFlights(const std::string& script) {
    const std::string s = squeeze(script);
    std::map<std::string, Flight> out;
    // "void TYPE::METHOD(...){...}", with the bodies running up to the next method.
    size_t at = s.find("void");
    while (at != std::string::npos) {
        const size_t next = s.find("\nvoid", at + 1);
        const size_t to = next == std::string::npos ? s.size() : next;
        const size_t colons = s.find("::", at), bracket = s.find('(', at);
        if (colons != std::string::npos && bracket != std::string::npos && colons < bracket && bracket < to) {
            const std::string type = s.substr(at + 4, colons - at - 4), method = s.substr(colons + 2, bracket - colons - 2);
            std::string a;
            Flight& f = out[type];
            if (method == "init") {
                if (argument(s, bracket, to, "self.time(", a)) f.seconds = std::strtof(a.c_str(), nullptr);
                if (argument(s, bracket, to, "self.accelTime(", a)) f.accelerate = std::strtof(a.c_str(), nullptr);
                if (argument(s, bracket, to, "self.decelTime(", a)) f.brake = std::strtof(a.c_str(), nullptr);
            } else if (method == "onTrigger" && argument(s, bracket, to, "self.startSpline(", a) && a.size() > 1 && a[0] == '$') {
                f.path = a.substr(1);
            }
        }
        at = next == std::string::npos ? next : next + 1;
    }
    for (auto it = out.begin(); it != out.end();) {
        const Flight& f = it->second;
        const bool good = !f.path.empty() && f.seconds > 0 && f.seconds < 1e5f && f.accelerate >= 0 && f.brake >= 0;
        it = good ? std::next(it) : out.erase(it);
    }
    return out;
}

Curve::Curve(const std::vector<Vec3>& points) {
    constexpr int kPieces = 16;
    if (points.empty()) return;
    for (size_t i = 0; i + 1 < points.size(); ++i) {
        const Vec3 p0 = points[i ? i - 1 : 0], p1 = points[i], p2 = points[i + 1], p3 = points[std::min(i + 2, points.size() - 1)];
        for (int k = 0; k < kPieces; ++k) {
            const float t = float(k) / kPieces;  // Catmull and Rom's spline
            points_.push_back((p1 * 2 + (p2 - p0) * t + (p0 * 2 - p1 * 5 + p2 * 4 - p3) * (t * t) + (p1 * 3 - p0 - p2 * 3 + p3) * (t * t * t)) * 0.5f);
        }
    }
    points_.push_back(points.back());
    at_.push_back(0);
    for (size_t i = 1; i < points_.size(); ++i) at_.push_back(at_.back() + rage::length(points_[i] - points_[i - 1]));
}

Vec3 Curve::point(float d) const {
    if (points_.empty()) return {};
    const size_t i = size_t(std::upper_bound(at_.begin(), at_.end(), d) - at_.begin());
    if (i == 0) return points_.front();
    if (i >= points_.size()) return points_.back();
    const float span = at_[i] - at_[i - 1];
    return lerp(points_[i - 1], points_[i], span > 0 ? (d - at_[i - 1]) / span : 0);
}

Vec3 Curve::direction(float d) const {
    const float reach = std::max(1.0f, length() * 0.02f);
    d = std::clamp(d, 0.0f, length());
    return normalize(point(d + reach) - point(d - reach), {1, 0, 0});
}

float flightProgress(const Flight& f, float t) {
    if (f.seconds <= 0) return 1;
    t = std::clamp(t, 0.0f, f.seconds);
    const float scale = f.accelerate + f.brake > f.seconds ? f.seconds / (f.accelerate + f.brake) : 1;
    const float a = f.accelerate * scale, b = f.brake * scale;
    const float full = f.seconds - (a + b) / 2;  // time it would take at top speed throughout
    if (full <= 0) return t / f.seconds;
    if (t < a) return t * t / (2 * a) / full;
    const float left = f.seconds - t;
    if (left < b) return 1 - left * left / (2 * b) / full;
    return (t - a / 2) / full;
}

}  // namespace rage::game
