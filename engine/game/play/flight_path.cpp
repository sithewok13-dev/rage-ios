#include "engine/game/play/flight_path.h"

#include <algorithm>

namespace rage::game {
namespace {

constexpr size_t kMostPoints = 512;

// A uniform cubic B-spline that starts in the first of the points and ends in the last.
std::vector<Vec3> smoothed(const std::vector<Vec3>& p) {
    constexpr int kPieces = 3;
    const auto n = std::ptrdiff_t(p.size());
    const auto point = [&](std::ptrdiff_t i) {
        // Beyond the ends: mirrored, which makes the curve meet them.
        return i < 0 ? p[0] * 2 - p[1] : i >= n ? p[size_t(n - 1)] * 2 - p[size_t(n - 2)] : p[size_t(i)];
    };
    std::vector<Vec3> out;
    for (std::ptrdiff_t i = 0; i + 1 < n; ++i)
        for (int k = 0; k < kPieces; ++k) {
            const float t = float(k) / kPieces, u = 1 - t, t2 = t * t, t3 = t2 * t;
            out.push_back((point(i - 1) * (u * u * u) + point(i) * (3 * t3 - 6 * t2 + 4) + point(i + 1) * (-3 * t3 + 3 * t2 + 3 * t + 1) + point(i + 2) * t3) * (1 / 6.0f));
        }
    out.push_back(p.back());
    return out;
}

}  // namespace

Curve flightCurve(const Field& spline) {
    std::vector<Vec3> points;
    for (const Field* p : spline.list("controlPoints")) {
        const Vec3 at{float(p->number("x")), float(p->number("y")), float(p->number("z"))};
        if (!isFinite(at) || lengthSq(at) > 1e12f || points.size() >= kMostPoints) return Curve();
        if (points.empty() || lengthSq(at - points.back()) > 1e-4f) points.push_back(at);
    }
    if (points.size() < 2) return Curve();
    return Curve(spline.text("type") == "NURBS" && points.size() > 2 ? smoothed(points) : points);
}

float nearestOn(const Curve& c, Vec3 at, float* away) {
    float best = 1e30f, found = 0;
    const float length = c.length(), step = std::max(25.0f, length / 400);
    for (float s = 0;; s += step) {
        s = std::min(s, length);
        if (const float d = lengthSq(c.point(s) - at); d < best) best = d, found = s;
        if (s >= length) break;
    }
    for (float w = step / 2; w > 0.5f; w /= 2)
        for (const float s : {found - w, found + w})
            if (const float d = lengthSq(c.point(std::clamp(s, 0.0f, length)) - at); d < best) best = d, found = std::clamp(s, 0.0f, length);
    if (away) *away = std::sqrt(best);
    return found;
}

void CalledLogic::state(StateIo& io) {
    // Saved before there was this behaviour: all that is left is one flag that belongs to the entity.
    if (io.reading() && io.left() < sizeof(calls) + 1) return;
    io.io(calls);
}

uint32_t callsOf(const Entity& e) {
    const auto* l = dynamic_cast<const CalledLogic*>(e.logic.get());
    return l ? l->calls : 0;
}

float approach(float value, float goal, float step) { return value < goal ? std::min(goal, value + step) : std::max(goal, value - step); }
float yawOf(const Axis& a) { return std::atan2(a.x.y, a.x.x); }

Mat4 attitude(Vec3 at, float yaw, float pitch, float roll) {
    const Axis a = Axis::fromAngles(-pitch * 180 / kPi, yaw * 180 / kPi, roll * 180 / kPi);
    Mat4 m = Mat4::translation(at);
    const Vec3 columns[3] = {a.x, a.y, a.z};
    for (int i = 0; i < 3; ++i) m.m[i * 4] = columns[i].x, m.m[i * 4 + 1] = columns[i].y, m.m[i * 4 + 2] = columns[i].z;
    return m;
}

float sane(const Field& f, const char* key, float fallback, float least, float most) {
    const double v = f.number(key, fallback);
    return v >= least && v <= most ? float(v) : fallback;
}

void Missing::sound(Game& g, const std::string& name) {
    if (!name.empty() && !g.assets().decls->find("sound", name) && told_.insert("sound " + name).second) g.log("missing sound " + name);
}
void Missing::model(Game& g, const std::string& name) {
    if (told_.insert("model " + name).second) g.log("missing model " + (name.empty() ? "without a name" : name));
}

}  // namespace rage::game
