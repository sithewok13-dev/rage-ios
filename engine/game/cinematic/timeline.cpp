#include "engine/game/cinematic/timeline.h"

#include <algorithm>
#include <cstdlib>

namespace rage::game {

float Ramp::at(double now) const {
    if (seconds_ <= 0 || now >= start_ + double(seconds_)) return to_;
    return now <= start_ ? from_ : from_ + (to_ - from_) * float((now - start_) / double(seconds_));
}

std::vector<FilmEvent> between(const std::vector<FilmEvent>& events, double from, double to) {
    std::vector<FilmEvent> out;
    for (const FilmEvent& e : events)
        if (e.at >= from && e.at < to) out.push_back(e);
    return out;
}

void sortByTime(std::vector<FilmEvent>& events) {
    std::stable_sort(events.begin(), events.end(), [](const FilmEvent& a, const FilmEvent& b) { return a.at < b.at; });
}

const std::string& parameter(const AnimEvent& e, size_t i) {
    static const std::string none;
    return i < e.parameters.size() ? e.parameters[i].second : none;
}

float numberOf(const AnimEvent& e, size_t i, float fallback) {
    const std::string& s = parameter(e, i);
    char* end = nullptr;
    const float v = std::strtof(s.c_str(), &end);
    return end == s.c_str() || !std::isfinite(v) ? fallback : v;
}

float fovFromDegrees(float across) { return 2 * std::atan(std::tan(radians(clampf(across, 5, 160)) / 2) * 9 / 16); }

GameView viewAlong(Vec3 eye, Vec3 ahead, Vec3 up) {
    GameView v;
    v.eye = eye;
    ahead = normalize(ahead, {1, 0, 0});
    v.pitch = std::asin(clampf(ahead.z, -1, 1));
    // Straight up or down any direction will do, as the roll makes up for it.
    v.yaw = std::fabs(ahead.x) + std::fabs(ahead.y) > 1e-5f ? std::atan2(ahead.y, ahead.x) : 0;
    const Vec3 right = rightFromYaw(v.yaw), level = cross(right, ahead);
    v.roll = std::atan2(dot(up, right), dot(up, level));
    return v;
}

GameView blendViews(const GameView& a, const GameView& b, float t) {
    const auto ahead = [](const GameView& v) { return forwardFromAngles(v.yaw, v.pitch); };
    const auto up = [&](const GameView& v) {
        const Vec3 right = rightFromYaw(v.yaw);
        return cross(right, ahead(v)) * std::cos(v.roll) + right * std::sin(v.roll);
    };
    t = clampf(t, 0, 1);
    t = t * t * (3 - 2 * t);
    GameView v = viewAlong(lerp(a.eye, b.eye, t), lerp(ahead(a), ahead(b), t), lerp(up(a), up(b), t));
    v.fovY = a.fovY + (b.fovY - a.fovY) * t;
    v.fade = b.fade;
    return v;
}

// ---- Flights.

Curve splineOf(const Entity& path) {
    std::vector<Vec3> points;
    for (const Field* p : path.fields.list("controlPoints")) points.push_back({float(p->number("x")), float(p->number("y")), float(p->number("z"))});
    const std::string type = path.fields.text("type");
    if ((type != "NURBS" && type != "NonUniformBSpline") || points.size() < 3 || points.size() > 1000) return Curve(points);
    // A cubic B-spline with even knots that starts and ends at its outer points; de Boor's way. Weights are not known.
    const int n = int(points.size()), degree = std::min(3, n - 1), pieces = n - degree;
    const auto knot = [&](int i) { return float(std::clamp(i - degree, 0, pieces)); };
    std::vector<Vec3> along;
    for (int s = 0; s <= pieces * 6; ++s) {
        const float u = float(s) / 6;
        const int k = std::min(int(u), pieces - 1) + degree;
        Vec3 d[4];
        for (int j = 0; j <= degree; ++j) d[j] = points[size_t(k - degree + j)];
        for (int r = 1; r <= degree; ++r)
            for (int j = degree; j >= r; --j) {
                const float a = knot(j + k - degree), b = knot(j + 1 + k - r);
                d[j] = lerp(d[j - 1], d[j], b > a ? (u - a) / (b - a) : 0);
            }
        along.push_back(d[degree]);
    }
    return Curve(along);
}

bool CameraFlight::read(const Entity& camera, const std::function<const Entity*(const std::string&)>& find) {
    constexpr float kLongest = 120;  // seconds
    *this = CameraFlight();
    origin_ = camera.origin, ahead_ = camera.axis.x;
    const auto spline = [&](const Field& f, const char* name) {
        const Entity* path = find(f.text(name));
        return path ? splineOf(*path) : Curve();
    };
    bool shows = false;
    for (const Field* f : camera.fields.list("triggers")) {
        Cue c;
        c.at = std::max(0.0f, float(f->number("time")));
        c.move.seconds = std::max(0.0f, float(f->number("movement.moveTime")));
        c.move.accelerate = std::max(0.0f, float(f->number("movement.easeInTime"))), c.move.brake = std::max(0.0f, float(f->number("movement.easeOutTime")));
        if (f->text("movement.moveType") == "CAM_MOVE_SPLINE") c.path = spline(*f, "movement.spline.path");
        const std::string focus = f->text("focus.focusType");
        if (focus == "CAM_FOCUS_SPLINE") c.focus = spline(*f, "focus.spline.path");
        if (const Entity* e = focus == "CAM_FOCUS_ENTITY" ? find(f->text("focus.entity")) : nullptr) c.looksAt = true, c.target = e->origin;
        c.focusSeconds = float(f->number("focus.splineTime")), c.focusBlend = float(f->number("focus.transTime"));
        c.activate = f->names("activate.entity");
        if (const Field* fade = f->child("fade")) fades_.push_back({c.at, {clampf(float(fade->number("color.a", 1)), 0, 1), float(fade->number("transTime"))}});
        if (const Field* zoom = f->child("fovZoom")) zooms_.push_back({c.at, {float(zoom->number("angle", 80)), float(zoom->number("transTime"))}});
        shows |= !c.path.empty();
        seconds_ = std::max(seconds_, c.at + c.move.seconds);
        cues_.push_back(std::move(c));
    }
    std::stable_sort(cues_.begin(), cues_.end(), [](const Cue& a, const Cue& b) { return a.at < b.at; });
    return shows && seconds_ > 0 && seconds_ <= kLongest;
}

Vec3 CameraFlight::look(const Cue& c, float t, Vec3 eye) const {
    if (c.looksAt) return normalize(c.target - eye, ahead_);
    if (c.focus.empty()) return ahead_;
    const float part = c.focusSeconds > 0 ? clampf((t - c.at) / c.focusSeconds, 0, 1) : 1;
    return normalize(c.focus.point(c.focus.length() * part) - eye, ahead_);
}

GameView CameraFlight::view(float t, float defaultFov) const {
    Vec3 eye = origin_, ahead = ahead_;
    for (const Cue& c : cues_)
        if (c.at <= t && !c.path.empty()) eye = c.path.point(c.path.length() * flightProgress(c.move, t - c.at));
    const Cue* last = nullptr;
    for (const Cue& c : cues_) {
        if (c.at > t || (!c.looksAt && c.focus.empty())) continue;
        const Vec3 now = look(c, t, eye);
        ahead = last && c.focusBlend > 0 && t < c.at + c.focusBlend ? normalize(lerp(ahead, now, (t - c.at) / c.focusBlend), now) : now;
        last = &c;
    }
    GameView v = viewAlong(eye, ahead, {0, 0, 1});
    // Of two that begin at once the first has happened by then.
    Ramp fade(0), zoom(defaultFov);
    const auto run = [t](const auto& list, Ramp& ramp, const auto& value) {
        for (size_t i = 0; i < list.size() && list[i].first <= t; ++i) {
            const bool passed = i + 1 < list.size() && list[i + 1].first <= list[i].first;
            ramp.go(value(list[i].second.first), double(list[i].first), passed ? 0 : list[i].second.second);
        }
    };
    run(fades_, fade, [](float a) { return a; });
    run(zooms_, zoom, fovFromDegrees);
    v.fade = fade.at(double(t)), v.fovY = zoom.at(double(t));
    return v;
}

std::vector<std::string> CameraFlight::triggers(float from, float to) const {
    std::vector<std::string> out;
    for (const Cue& c : cues_)
        if (c.at >= from && c.at < to) out.insert(out.end(), c.activate.begin(), c.activate.end());
    return out;
}

}  // namespace rage::game
