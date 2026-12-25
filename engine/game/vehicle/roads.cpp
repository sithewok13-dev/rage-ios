#include "engine/game/vehicle/roads.h"

#include <queue>

#include "engine/formats/level.h"
#include "engine/game/world/fields.h"

namespace rage::game {
namespace {
constexpr float kWalkCost = 10;  // of a unit on foot, for one who would rather drive
constexpr float kJoin = 420;  // ends of roads this close to another road meet it
}

bool RoadNetwork::load(std::string_view entities, std::string& error) {
    std::vector<Road> roads;
    EntityFile file;
    if (!parseEntities(entities, file, error, [&](const LevelEntity& e, const DeclNode* edit) {
            if (e.className != "idQuestNavSplinePath") return;
            const Field f = fieldsFrom(edit);
            Road r;
            r.name = e.name;
            r.onFoot = f.boolean("humanPath");
            const std::vector<const Field*> widths = f.list("pathWidth");
            for (const Field* p : f.list("controlPoints")) {
                RoadPoint q;
                q.position = p->vector("");
                if (r.points.size() < widths.size()) q.width = clampf(float(widths[r.points.size()]->number("", q.width)), 40, 2000);
                r.points.push_back(q);
            }
            roads.push_back(std::move(r));
        }))
        return false;
    build(std::move(roads));
    if (empty()) error = "the level has no roads";
    return !empty();
}

void RoadNetwork::build(std::vector<Road> roads) {
    roads_.clear(), first_.clear(), links_.clear(), walkers_.clear();
    for (Road& r : roads)
        if (r.points.size() >= 2) roads_.push_back(std::move(r));
    for (const Road& r : roads_) {
        first_.push_back(uint32_t(links_.size()));
        links_.resize(links_.size() + r.points.size());
        walkers_.resize(links_.size(), r.onFoot);
    }
    auto join = [&](uint32_t a, uint32_t b, float cost) { links_[a].push_back({b, cost}), links_[b].push_back({a, cost}); };
    for (size_t i = 0; i < roads_.size(); ++i) {
        const std::vector<RoadPoint>& p = roads_[i].points;
        for (uint32_t k = 0; k + 1 < p.size(); ++k) join(first_[i] + k, first_[i] + k + 1, length(p[k + 1].position - p[k].position));
        for (const size_t end : {size_t(0), p.size() - 1})
            for (size_t j = 0; j < roads_.size(); ++j) {
                if (j == i) continue;
                size_t best = 0;
                float distance = FLT_MAX;
                for (size_t k = 0; k < roads_[j].points.size(); ++k)
                    if (const float d = length(roads_[j].points[k].position - p[end].position); d < distance) distance = d, best = k;
                if (distance <= kJoin) join(first_[i] + uint32_t(end), first_[j] + uint32_t(best), distance);
            }
    }
}

RoadNetwork::Place RoadNetwork::nearest(Vec3 p, bool onFoot) const {
    Place out;
    for (size_t i = 0; i < roads_.size(); ++i) {
        if (roads_[i].onFoot && !onFoot) continue;
        for (size_t k = 0; k + 1 < roads_[i].points.size(); ++k) {
            const RoadPoint &a = roads_[i].points[k], &b = roads_[i].points[k + 1];
            const Vec3 e = b.position - a.position;
            const float l = lengthSq(e), t = l > 0 ? clampf(dot(p - a.position, e) / l, 0, 1) : 0;
            const Vec3 q = a.position + e * t;
            if (const float d = length(p - q); d < out.distance) out = {i, float(k) + t, q, a.width + (b.width - a.width) * t, d};
        }
    }
    return out;
}

std::vector<RoadPoint> RoadNetwork::route(Vec3 from, Vec3 to, Use use, float spacing) const {
    std::vector<RoadPoint> way;
    const Place a = nearest(from, use == Use::Walk), b = nearest(to, use != Use::Drive);
    if (!a || !b) return way;
    if (a.road == b.road) {
        const std::vector<RoadPoint>& p = roads_[a.road].points;
        way.push_back({a.position, a.width, roads_[a.road].onFoot});
        if (a.along <= b.along)
            for (size_t k = size_t(a.along) + 1; float(k) < b.along; ++k) way.push_back({p[k].position, p[k].width, roads_[a.road].onFoot});
        else
            for (size_t k = size_t(std::ceil(a.along)); k-- > 0 && float(k) > b.along;) way.push_back({p[k].position, p[k].width, roads_[a.road].onFoot});
        way.push_back({b.position, b.width, roads_[b.road].onFoot});
    } else {
        // From b's two neighbours back to a's, so that following the links leads the right way.
        std::vector<float> cost(links_.size(), FLT_MAX);
        std::vector<uint32_t> next(links_.size(), UINT32_MAX);
        using Entry = std::pair<float, uint32_t>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
        auto ends = [&](const Place& p, auto&& fn) {
            const size_t k = std::min(size_t(p.along), roads_[p.road].points.size() - 2);
            for (size_t i : {k, k + 1}) fn(first_[p.road] + uint32_t(i), length(roads_[p.road].points[i].position - p.position));
        };
        ends(b, [&](uint32_t n, float d) { cost[n] = d, open.push({d, n}); });
        while (!open.empty()) {
            const auto [c, n] = open.top();
            open.pop();
            if (c > cost[n]) continue;
            for (const Link& l : links_[n]) {
                if (use == Use::Drive && walkers_[l.to]) continue;
                const float d = c + l.cost * (use == Use::DriveThenWalk && (walkers_[n] || walkers_[l.to]) ? kWalkCost : 1);
                if (d < cost[l.to]) cost[l.to] = d, next[l.to] = n, open.push({d, l.to});
            }
        }
        uint32_t at = UINT32_MAX;
        float best = FLT_MAX;
        ends(a, [&](uint32_t n, float d) {
            if (cost[n] < FLT_MAX && cost[n] + d < best) best = cost[n] + d, at = n;
        });
        if (at == UINT32_MAX) return way;
        way.push_back({a.position, a.width, roads_[a.road].onFoot});
        for (; at != UINT32_MAX; at = next[at]) {
            const size_t road = size_t(std::upper_bound(first_.begin(), first_.end(), at) - first_.begin()) - 1;
            way.push_back(roads_[road].points[at - first_[road]]);
            way.back().onFoot = roads_[road].onFoot;
        }
        way.push_back({b.position, b.width, roads_[b.road].onFoot});
    }
    std::vector<RoadPoint> fine;
    for (const RoadPoint& p : way) {
        if (!fine.empty()) {
            const RoadPoint last = fine.back();
            const float l = length(p.position - last.position);
            if (l < 1) continue;
            const int parts = std::max(1, int(std::ceil(l / std::max(1.0f, spacing))));
            for (int i = 1; i < parts; ++i) {
                const float t = float(i) / float(parts);
                fine.push_back({lerp(last.position, p.position, t), last.width + (p.width - last.width) * t, last.onFoot || p.onFoot});
            }
        }
        fine.push_back(p);
    }
    return fine;
}

}  // namespace rage::game
