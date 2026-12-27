#include "engine/game/race/race_track.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <queue>

namespace rage::game {
namespace {

constexpr float kPiece = 40;    // of a line
constexpr float kJoin = 60;     // ends of paths this close are the same place
constexpr float kAtEnd = 160;   // a stop this close to the end of a path is there
constexpr float kGateReach = 450;  // of a gate without a shape
constexpr float kGap = 2500;       // between ends of paths that a rally still drives over
constexpr float kAgainst = 3, kOverGap = 1.5f;  // how much longer such ways count
constexpr float kLoop = 230;      // half as wide as the loop in which one turns round
constexpr float kBeside = 100;     // a point of a rally further off than this has the line come to it
constexpr size_t kMostPoints = 4000;

float flat(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

float along(Vec3 a, Vec3 b, Vec3 p) {
    const Vec3 d = b - a;
    const float l = lengthSq(d);
    return l > 0 ? clampf(dot(p - a, d) / l, 0, 1) : 0;
}

struct Edge {
    size_t from, to;
    RacePath path;
    float length = 0, dear = 1;
};

class Graph {
public:
    explicit Graph(const std::vector<RacePath>& paths) {
        for (const RacePath& p : paths)
            if (p.points.size() >= 2) add(node(p.points.front()), node(p.points.back()), p);
    }
    // The node at a stop; an edge that passes there is cut in two.
    bool stop(Vec3 p, size_t& out) {
        size_t best = 0, piece = 0;
        float least = FLT_MAX, part = 0;
        for (size_t e = 0; e < edges_.size(); ++e)
            for (size_t i = 0; i + 1 < edges_[e].path.points.size(); ++i) {
                const Vec3 a = edges_[e].path.points[i], b = edges_[e].path.points[i + 1];
                const float t = along(a, b, p), d = length(lerp(a, b, t) - p);
                if (d < least) least = d, best = e, piece = i, part = t;
            }
        if (least == FLT_MAX) return false;
        const Edge e = edges_[best];
        const Vec3 at = lerp(e.path.points[piece], e.path.points[piece + 1], part);
        if (length(at - nodes_[e.from]) < kAtEnd) return out = e.from, true;
        if (length(at - nodes_[e.to]) < kAtEnd) return out = e.to, true;
        const auto cut = std::ptrdiff_t(piece) + 1;
        const float width = e.path.widths[piece] + (e.path.widths[piece + 1] - e.path.widths[piece]) * part;
        RacePath first, second;
        first.points.assign(e.path.points.begin(), e.path.points.begin() + cut), first.widths.assign(e.path.widths.begin(), e.path.widths.begin() + cut);
        second.points.assign(e.path.points.begin() + cut, e.path.points.end()), second.widths.assign(e.path.widths.begin() + cut, e.path.widths.end());
        if (length(first.points.back() - at) > 1) first.points.push_back(at), first.widths.push_back(width);
        if (length(second.points.front() - at) > 1) second.points.insert(second.points.begin(), at), second.widths.insert(second.widths.begin(), width);
        if (first.points.size() < 2 || second.points.size() < 2) return false;
        nodes_.push_back(at);
        out = nodes_.size() - 1;
        edges_.erase(edges_.begin() + std::ptrdiff_t(best));
        add(e.from, out, first), add(out, e.to, second);
        return true;
    }
    // Once all stops are known: every path also the other way, and over the gap between two
    // ends that lead nowhere, as at a jump; not down a cliff.
    void loosen() {
        std::vector<size_t> ends(nodes_.size(), 0);
        for (const Edge& e : edges_) ++ends[e.from], ++ends[e.to];
        const size_t n = edges_.size();
        for (size_t i = 0; i < n; ++i) {
            RacePath back = edges_[i].path;
            std::reverse(back.points.begin(), back.points.end()), std::reverse(back.widths.begin(), back.widths.end());
            add(edges_[i].to, edges_[i].from, std::move(back)), edges_.back().dear = kAgainst;
        }
        for (size_t a = 0; a < ends.size(); ++a) {
            if (ends[a] != 1) continue;
            size_t best = a;
            float least = kGap;
            for (size_t b = 0; b < ends.size(); ++b) {
                const bool joined = std::any_of(edges_.begin(), edges_.begin() + std::ptrdiff_t(n), [&](const Edge& e) { return (e.from == a && e.to == b) || (e.from == b && e.to == a); });
                if (const float d = length(nodes_[a] - nodes_[b]); b != a && ends[b] == 1 && !joined && d < least && std::fabs(nodes_[a].z - nodes_[b].z) < 0.3f * d + 20) least = d, best = b;
            }
            if (best == a) continue;
            for (const auto& [from, to] : {std::pair{a, best}, std::pair{best, a}}) add(from, to, {{nodes_[from], nodes_[to]}, {200, 200}}), edges_.back().dear = kOverGap;
        }
    }
    bool way(size_t from, size_t to, uint32_t taste, RacePath& out) const {
        std::vector<float> cost(nodes_.size(), FLT_MAX);
        std::vector<size_t> by(nodes_.size(), edges_.size());
        using Item = std::pair<float, size_t>;
        std::priority_queue<Item, std::vector<Item>, std::greater<>> open;
        // From a stop to itself is once around, so the start does not count as reached.
        const auto leave = [&](size_t n, float c) {
            for (size_t e = 0; e < edges_.size(); ++e) {
                if (edges_[e].from != n) continue;
                const uint32_t dice = (uint32_t(e) * 2654435761u ^ taste * 40503u) * 2246822519u >> 16;
                const float next = c + edges_[e].length * edges_[e].dear * (taste == 0 ? 1 : 0.7f + 0.6f * float(dice % 1000) / 1000);
                if (next < cost[edges_[e].to]) cost[edges_[e].to] = next, by[edges_[e].to] = e, open.push({next, edges_[e].to});
            }
        };
        leave(from, 0);
        while (!open.empty()) {
            const auto [c, n] = open.top();
            open.pop();
            if (c > cost[n]) continue;
            if (n == to) break;
            leave(n, c);
        }
        if (cost[to] == FLT_MAX) return false;
        std::vector<size_t> order;
        for (size_t n = to; order.empty() || n != from;) {
            order.push_back(by[n]), n = edges_[by[n]].from;
            if (order.size() > edges_.size()) return false;
        }
        for (auto e = order.rbegin(); e != order.rend(); ++e) {
            const RacePath& p = edges_[*e].path;
            // The end of each is the start of the next.
            out.points.insert(out.points.end(), p.points.begin(), p.points.end() - 1), out.widths.insert(out.widths.end(), p.widths.begin(), p.widths.end() - 1);
        }
        return true;
    }

private:
    size_t node(Vec3 p) {
        for (size_t i = 0; i < nodes_.size(); ++i)
            if (length(nodes_[i] - p) < kJoin) return i;
        nodes_.push_back(p);
        return nodes_.size() - 1;
    }
    void add(size_t from, size_t to, RacePath p) {
        Edge e{from, to, std::move(p), 0};
        for (size_t i = 0; i + 1 < e.path.points.size(); ++i) e.length += length(e.path.points[i + 1] - e.path.points[i]);
        edges_.push_back(std::move(e));
    }
    std::vector<Vec3> nodes_;
    std::vector<Edge> edges_;
};

// Where a lap leads straight back the way it came, a loop in which a vehicle can turn.
RacePath turnings(const RacePath& lap) {
    const size_t n = lap.points.size();
    std::vector<bool> gone(n, false), tip(n, false);
    const auto way = [&](size_t a, size_t b) {
        const Vec3 d = lap.points[b % n] - lap.points[a % n];
        return normalize(Vec3{d.x, d.y, 0}, {1, 0, 0});
    };
    for (size_t i = 0; n > 6 && i < n; ++i) tip[i] = dot(way(i + n - 1, i), way(i, i + 1)) < -0.6f;
    for (size_t i = 0; i < n; ++i) {
        if (!tip[i]) continue;
        for (const size_t step : {size_t(1), n - 1})
            for (size_t j = (i + step) % n; !tip[j] && length(lap.points[j] - lap.points[i]) < 2.2f * kLoop; j = (j + step) % n) gone[j] = true;
    }
    RacePath out;
    const auto put = [&](Vec3 p, float width) { out.points.push_back(p), out.widths.push_back(width); };
    for (size_t i = 0; i < n; ++i) {
        const Vec3 t = lap.points[i];
        const float w = lap.widths[i];
        if (gone[i]) continue;
        if (!tip[i]) {
            put(t, w);
            continue;
        }
        const Vec3 d = way(i + n - 1, i), left{-d.y, d.x, 0};
        const float r = clampf(w * 0.5f, 0.5f * kLoop, kLoop);
        put(t - d * (1.6f * r) - left * (0.6f * r), w), put(t - left * (0.3f * r), w), put(t - d * (0.1f * r) + left * (0.7f * r), w), put(t - d * (1.4f * r) + left * (0.7f * r), w);
    }
    return out;
}

}  // namespace

std::vector<RacePath> racePaths(const World& level, const std::vector<std::string>& layers) {
    std::vector<RacePath> out;
    const auto ours = [&](const Entity& e) {
        return layers.empty() || std::any_of(e.layers.begin(), e.layers.end(), [&](const std::string& l) { return std::find(layers.begin(), layers.end(), lowerName(l)) != layers.end(); });
    };
    for (const Entity& e : level.entities()) {
        if (e.className != "idAISplinePath" || !e.active || !ours(e)) continue;
        const bool ahead = e.fields.boolean("splineFlags.raceForward", true), back = e.fields.boolean("splineFlags.raceBackwards");
        if (!ahead && !back) continue;
        RacePath p;
        const std::vector<const Field*> widths = e.fields.list("pathWidth");
        for (const Field* f : e.fields.list("controlPoints")) {
            const Vec3 at = f->vector("");
            if (!isFinite(at) || p.points.size() >= kMostPoints || (!p.points.empty() && length(at - p.points.back()) < 1)) continue;
            p.widths.push_back(p.points.size() < widths.size() ? clampf(float(widths[p.points.size()]->number("", 200)), 60, 2000) : 200);
            p.points.push_back(at);
        }
        if (p.points.size() < 2) continue;
        // Where both ways are allowed the race may go either way.
        if (ahead) out.push_back(p);
        if (back) std::reverse(p.points.begin(), p.points.end()), std::reverse(p.widths.begin(), p.widths.end()), out.push_back(std::move(p));
    }
    return out.empty() && !layers.empty() ? racePaths(level) : out;
}

RaceLine::RaceLine(const RacePath& closed) {
    const std::vector<Vec3>& c = closed.points;
    const size_t n = c.size();
    if (n < 3 || closed.widths.size() != n) return;
    const auto point = [&](size_t i) { return c[i % n]; };
    std::vector<std::pair<Vec3, float>> dense;
    for (size_t i = 0; i < n; ++i) {
        // Catmull and Rom's curve with the times between the points by the root of their distance, so that it never loops.
        const Vec3 p[4] = {point(i + n - 1), point(i), point(i + 1), point(i + 2)};
        float t[4] = {0, 0, 0, 0};
        for (int k = 1; k < 4; ++k) t[k] = t[k - 1] + std::max(1.0f, std::sqrt(rage::length(p[k] - p[k - 1])));
        const int pieces = std::max(1, int(rage::length(p[2] - p[1]) / kPiece));
        for (int k = 0; k < pieces; ++k) {
            const float f = float(k) / float(pieces), x = t[1] + (t[2] - t[1]) * f;
            const auto mix = [&](Vec3 a, Vec3 b, float from, float to) { return a * ((to - x) / (to - from)) + b * ((x - from) / (to - from)); };
            const Vec3 a1 = mix(p[0], p[1], t[0], t[1]), a2 = mix(p[1], p[2], t[1], t[2]), a3 = mix(p[2], p[3], t[2], t[3]);
            const Vec3 b1 = mix(a1, a2, t[0], t[2]), b2 = mix(a2, a3, t[1], t[3]);
            dense.push_back({mix(b1, b2, t[1], t[2]), closed.widths[i] + (closed.widths[(i + 1) % n] - closed.widths[i]) * f});
        }
    }
    const size_t m = dense.size();
    if (m < 3) return;
    points_.resize(m), s_.resize(m);
    for (size_t i = 0; i < m; ++i) {
        const Vec3 before = dense[(i + m - 1) % m].first, here = dense[i].first, after = dense[(i + 1) % m].first;
        const Vec3 d = after - before;
        points_[i].at = here, points_[i].width = dense[i].second;
        points_[i].ahead = normalize(Vec3{d.x, d.y, 0}, {1, 0, 0});
        s_[i] = length_;
        length_ += rage::length(after - here);
    }
    // Over a distance, as the short pieces are not that smooth.
    const size_t reach = std::max<size_t>(1, std::min<size_t>(4, m / 4));
    for (size_t i = 0; i < m; ++i) {
        const Place &a = points_[(i + m - reach) % m], &b = points_[(i + reach) % m];
        const float turn = std::remainder(std::atan2(b.ahead.y, b.ahead.x) - std::atan2(a.ahead.y, a.ahead.x), 2 * kPi);
        points_[i].bend = turn / std::max(1.0f, flat(b.at - points_[i].at) + flat(points_[i].at - a.at));
    }
}

RaceLine::Place RaceLine::at(float s) const {
    if (points_.empty()) return {};
    s = std::fmod(s, length_);
    if (s < 0) s += length_;
    const size_t i = std::min(size_t(std::upper_bound(s_.begin(), s_.end(), s) - s_.begin()) - 1, points_.size() - 1), k = (i + 1) % points_.size();
    const float end = k == 0 ? length_ : s_[k], f = clampf((s - s_[i]) / std::max(1e-3f, end - s_[i]), 0, 1);
    const Place &a = points_[i], &b = points_[k];
    return {lerp(a.at, b.at, f), normalize(lerp(a.ahead, b.ahead, f), a.ahead), a.width + (b.width - a.width) * f, a.bend + (b.bend - a.bend) * f};
}

constexpr float kOtherWay = 400;  // so much further off does a road seem that leads the other way

float RaceLine::project(Vec3 p, float near, float reach, Vec3 facing) const {
    float best = FLT_MAX, s = 0;
    for (size_t i = 0; i < points_.size(); ++i) {
        if (near >= 0 && std::fabs(std::remainder(s_[i] - near, length_)) > reach) continue;
        const size_t k = (i + 1) % points_.size();
        const float t = along(points_[i].at, points_[k].at, p);
        float d = rage::lengthSq(lerp(points_[i].at, points_[k].at, t) - p);
        if (dot(points_[i].ahead, facing) < 0) d += kOtherWay * kOtherWay;
        if (d < best) best = d, s = s_[i] + ((k == 0 ? length_ : s_[k]) - s_[i]) * t;
    }
    return s >= length_ ? 0 : s;
}

float RaceLine::projectAlong(Vec3 p, Vec3 ahead) const {
    float best = FLT_MAX, s = -1;
    for (size_t i = 0; i < points_.size(); ++i) {
        const float d = rage::lengthSq(points_[i].at - p);
        if (d < best && dot(points_[i].ahead, ahead) > 0.2f) best = d, s = s_[i];
    }
    return s < 0 ? project(p) : s;
}

float RaceLine::speedAt(float s, float grip, float braking) const {
    float most = 1e6f;
    for (float d = 0; d < 1800; d += kPiece) {
        const float bend = std::fabs(at(s + d).bend);
        if (bend < 1e-5f) continue;
        const float there = grip / bend;  // squared
        most = std::min(most, std::sqrt(there + 2 * braking * std::max(0.0f, d - 60)));
    }
    return most;
}

RaceLine findLap(const std::vector<RacePath>& paths, const std::vector<Vec3>& stops, uint32_t taste, bool free) {
    if (stops.empty() || paths.empty()) return {};
    Graph g(paths);
    std::vector<size_t> at(stops.size());
    for (size_t i = 0; i < stops.size(); ++i)
        if (!g.stop(stops[i], at[i])) return {};
    if (free) g.loosen();
    RacePath lap;
    std::vector<size_t> where(stops.size(), 0);  // in the lap
    // From the last one, which is where it starts.
    for (size_t i = 0; i < at.size(); ++i) {
        const size_t from = at[(i + at.size() - 1) % at.size()];
        if (from == at[i] && at.size() > 1) continue;  // two stops in one place
        if (!g.way(from, at[i], taste, lap)) return {};
        where[i] = lap.points.size();
    }
    if (free) {
        const size_t n = lap.points.size();
        std::vector<bool> gone(n, false), fixed(n, false);
        for (size_t i = 0; i < stops.size() && n > 0; ++i) fixed[where[i] % n] = true;
        for (size_t i = 0; i < stops.size() && n > 0; ++i) {
            const size_t k = where[i] % n;
            const float off = length(lap.points[k] - stops[i]);
            if (off < kBeside) continue;
            for (const size_t way : {size_t(1), n - 1}) {
                float far = 0;
                for (size_t j = (k + way) % n, last = k; !fixed[j] && (far += length(lap.points[j] - lap.points[last])) < std::max(400.0f, off); last = j, j = (j + way) % n) gone[j] = true;
            }
            lap.points[k] = stops[i];
        }
        RacePath rest;
        for (size_t i = 0; i < n; ++i)
            if (!gone[i]) rest.points.push_back(lap.points[i]), rest.widths.push_back(lap.widths[i]);
        lap = turnings(rest);
    }
    return RaceLine(lap);
}

bool RaceCourse::passes(const World& level, size_t gate, Vec3 a, Vec3 b) const {
    if (gate >= gates.size()) return false;
    const Entity& e = level.entities()[size_t(gates[gate].entity)];
    const float way = length(b - a);
    const int steps = std::clamp(int(way / 40), 1, 20);
    for (int i = 0; i <= steps; ++i) {
        const Vec3 p = lerp(a, b, float(i) / float(steps));
        if (!e.clip) {
            if (flat(p - gates[gate].at) < kGateReach) return true;
            continue;
        }
        Aabb box;
        box.add(p + Vec3{-40, -40, 0}), box.add(p + Vec3{40, 40, 60});
        if (e.clip->touches(e.origin, e.axis, box)) return true;
    }
    return false;
}

bool readCourse(World& level, const RaceDef& def, RaceCourse& out, std::string& error, const std::function<Vec3(Vec3)>& ground) {
    out = RaceCourse();
    const std::string& race = def.name;
    const Entity* self = nullptr;
    for (const Entity& e : level.entities())
        if (e.className == "idVehicleRaceEncounter" && e.active && sameName(e.fields.text("raceDecl"), race)) self = &e;
    if (!self) return error = race + ": nothing here is about this race", false;
    const Field& f = self->fields;
    out.race = lowerName(race);
    for (const std::string& n : f.names("checkpoints"))
        if (const Entity* e = level.find(n)) out.gates.push_back({e->id, e->clip && e->clipBounds.valid() ? e->clipBounds.center() : e->origin, 0});
    for (const std::string& n : f.names("navpoints"))
        if (const Entity* e = level.find(n)) out.stops.push_back(e->origin);
    const bool rally = def.type == RaceDef::Type::Rally;
    if (rally) {
        out.gates.clear();
        for (const std::string& n : f.names("navpoints"))
            if (const Entity* e = level.find(n)) out.gates.push_back({e->id, ground ? ground(e->origin) : e->origin, 0});
    }
    if (out.gates.empty()) return error = race + ": no gates", false;
    if (rally || out.stops.size() != out.gates.size()) {
        out.stops.clear();
        for (const RaceCourse::Gate& g : out.gates) out.stops.push_back(g.at);
    }
    out.paths = racePaths(level, def.layers);
    out.line = findLap(out.paths, out.stops, 0, rally), out.twice = rally;
    // To a flag and back again.
    if (out.line.empty()) out.line = findLap(out.paths, out.stops, 0, true), out.twice = true;
    if (out.line.empty()) return error = race + ": the " + std::to_string(out.paths.size()) + " paths make no lap past " + std::to_string(out.stops.size()) + " stops", false;
    // The points of a rally may lie along a road that is driven up and down again.
    float so_far = 0;
    for (size_t i = 0; i < out.gates.size(); ++i) {
        float& s = out.gates[i].along;
        s = out.line.project(out.stops[i]);
        if (!rally) continue;
        const auto away = [&](float t) { return length(out.line.at(t).at - out.stops[i]); };
        for (float t = so_far + kPiece; t < out.line.length() + kPiece; t += kPiece)
            if (away(t) < kAtEnd && away(t) <= away(t + kPiece)) {
                so_far = s = std::min(t, out.line.length());
                break;
            }
    }
    for (const Field* r : f.list("racerInfo"))
        if (const Entity* e = level.find(r->text("startInfo"))) {
            const Vec3 facing = e->axis.x;
            const Vec3 ahead = out.twice ? facing : out.line.at(out.line.project(e->origin)).ahead;
            out.starts.push_back({e->id, e->origin, std::atan2(ahead.y, ahead.x)});
        }
    if (out.starts.empty()) return error = race + ": no place to start", false;
    const char* const lights[] = {"redLight", "yellowLight", "greenLight"};
    for (int i = 0; i < 3; ++i)
        if (const Entity* e = level.find(f.text(lights[i]))) out.lights[i] = e->id;
    out.difficulty = clampf(float(f.number("raceDifficultyScale", 1)), 0.5f, 1.5f);
    out.beep = f.text("raceSounds.countdownBeep"), out.lastBeep = f.text("raceSounds.countdownBeepEnd");
    out.introMusic = f.text("raceSounds.flythroughMusic"), out.music = f.text("raceSounds.inraceMusic");
    out.endSound = f.text("raceSounds.endRaceSound"), out.announcer = f.text("raceSounds.flythroughVO");
    return true;
}

}  // namespace rage::game
