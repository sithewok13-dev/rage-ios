#include "engine/game/opening/ride.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace rage::game {
namespace {

constexpr float kBrake = 260;        // how hard he brakes for a stop
constexpr float kSideways = 330;     // and how fast he takes corners
constexpr float kFastStep = 150;     // of the way in one step when it is passed over
constexpr float kLost = 420;         // that far off the way he is put back
constexpr float kBeside = 400;       // a stop is that near to the road that leads to it
constexpr size_t kMostStops = 200;

float flat(Vec3 v) { return std::hypot(v.x, v.y); }
float turnTo(Vec3 d, float yaw) { return std::remainder(std::atan2(d.y, d.x) - yaw, 2 * kPi); }

// The points of that road from beside one place to beside another further on; none if it does not lead there.
std::vector<Vec3> along(const RoadNetwork& roads, const std::string& path, Vec3 from, Vec3 to) {
    const auto it = std::find_if(roads.roads().begin(), roads.roads().end(), [&](const RoadNetwork::Road& r) { return sameName(r.name, path); });
    if (path.empty() || it == roads.roads().end()) return {};
    const std::vector<RoadPoint>& p = it->points;
    const auto beside = [&](Vec3 at, size_t first) {
        size_t best = p.size();
        for (size_t i = first; i < p.size(); ++i)
            if (const float d = flat(p[i].position - at); d < kBeside && (best == p.size() || d < flat(p[best].position - at))) best = i;
        return best;
    };
    const size_t a = beside(from, 0), b = a < p.size() ? beside(to, a + 1) : p.size();
    std::vector<Vec3> out;
    for (size_t i = a + 1; i < b && b < p.size(); ++i) out.push_back(p[i].position);
    return out;
}

}  // namespace

bool readRideOrders(const Field& f, RideOrders& out) {
    using Kind = RideOrder::Kind;
    out = {};
    out.vehicle = f.text("setup.controlVehicle.vehicleEnt");
    out.path = f.text("setup.initialPath");
    out.fromHere = f.boolean("setup.controlVehicle.useAiOriginAxis");
    out.startActive = f.boolean("startActive");
    const auto seconds = [](const Field& c, const char* path, float otherwise = 0) { return clampf(float(c.number(path, otherwise)), 0, 600); };
    for (const Field* c : f.list("setup.commands")) {
        const std::string type = c->text("type");
        RideOrder o;
        if (type == "CMD_WAIT_FOR_VOICEOVER") o.kind = Kind::Say, o.name = c->text("waitForVoiceOver.voiceOver"), o.waits = c->boolean("waitForVoiceOver.waitOnVoiceOver", true);
        else if (type == "CMD_WAIT_FOR_PLAYER") o.kind = Kind::WaitForPlayer, o.distance = float(c->number("waitForPlayer.distance", 350));
        else if (type == "CMD_WAIT") o.kind = Kind::Wait, o.seconds = seconds(*c, "wait.time");
        else if (type == "CMD_TRAVEL") o.kind = Kind::Drive, o.name = c->text("travel.waypoint"), o.speed = clampf(float(c->number("travel.normalSpeed", 30)), -60, 120) * kMilesPerHour;
        else if (type == "CMD_TO_TRIGGER") o.kind = Kind::Fire, o.name = c->text("toTrigger.toTriggerEntity");
        else if (type == "CMD_UNLOCK_OCCUPANTS") o.kind = Kind::LetOut;
        else if (type == "CMD_WAIT_FOR_TRIGGER") o.kind = Kind::WaitForTrigger;
        else if (type == "CMD_TRIGGER_ACTION" && c->text("triggerAction") == "TA_TOGGLE_ACTIVE_STATE") o.kind = Kind::Toggle;
        else if (type == "CMD_EXIT_VEHICLE") o.kind = Kind::Leave, o.name = c->text("exitVehicle.triggerEntityExit"), o.removes = c->boolean("exitVehicle.removeVehicleWhenEmpty");
        else if (type == "CMD_OCCUPANTS") {
            const auto who = c->list("occupants");
            if (who.empty() || !who[0]->boolean("waitForPlayer")) continue;
            o.kind = Kind::TakeAlong, o.name = who[0]->text("voiceOver"), o.seconds = seconds(*who[0], "delayTime", 10), o.again = seconds(*who[0], "repeatDelayTime");
        } else continue;
        // A round is driven several times.
        const int times = o.kind == Kind::Drive ? int(clampf(float(c->number("travel.iterations", 1)), 1, 20)) : 1;
        for (int i = 1; i < times; ++i) out.orders.push_back(o);
        out.orders.push_back(std::move(o));
    }
    return !out.orders.empty() && !out.vehicle.empty();
}

std::vector<RideStop> rideStops(const World& world, const std::string& first) {
    std::unordered_map<std::string, const Entity*> known;
    for (const Entity& e : world.entities())
        if (e.className == "idSplineWaypoint") known.emplace(lowerName(e.name), &e);
    std::vector<RideStop> out;
    std::set<const Entity*> seen;
    const auto find = [&](const std::string& name) {
        const auto it = known.find(lowerName(name));
        return it == known.end() ? nullptr : it->second;
    };
    for (const Entity* e = find(first); e && seen.insert(e).second && out.size() < kMostStops;) {
        const Field& f = e->fields;
        RideStop s;
        s.name = e->name, s.at = e->origin, s.line = f.text("voiceOver");
        s.wait = clampf(float(f.number("delay")), 0, 600);
        s.limit = std::max(0.0f, float(f.number("control.speedLimit")) * kMilesPerHour);
        s.fires = f.names("action.trigger.targetList");
        out.push_back(std::move(s));
        // It may also name roads, which are found without that.
        const Entity* next = nullptr;
        for (const std::string& t : e->targets)
            if (!next) next = find(t);
        e = next;
    }
    return out;
}

// ---- The way.

RideWay::RideWay(Vec3 from, const std::vector<RideStop>& stops, const RoadNetwork& roads, const std::string& path) {
    points_.push_back(from), sums_.push_back(0);
    const auto add = [&](Vec3 p) {
        const float d = flat(p - points_.back());
        if (d < 40) return;
        points_.push_back(p), sums_.push_back(sums_.back() + d);
    };
    for (const RideStop& s : stops) {
        const Vec3 a = points_.back();
        const float straight = flat(s.at - a);
        if (straight > 600 && !roads.empty()) {
            const std::vector<RoadPoint> r = roads.route(a, s.at, RoadNetwork::Use::Drive, 160);
            float l = r.empty() ? 1e30f : flat(r.front().position - a) + flat(s.at - r.back().position);
            for (size_t i = 1; i < r.size(); ++i) l += flat(r[i].position - r[i - 1].position);
            // Only those between the two ends, and not when the road makes a detour.
            if (l < straight * 1.6f + 200)
                for (const RoadPoint& p : r)
                    if (flat(p.position - a) > 200 && flat(p.position - s.at) > 200 && dot(p.position - points_.back(), s.at - points_.back()) > 0) add(p.position);
            if (l >= straight * 1.6f + 200)
                for (const Vec3 p : along(roads, path, a, s.at)) add(p);
        }
        add(s.at);
        marks_.push_back(sums_.back());
    }
}

Vec3 RideWay::point(float s) const {
    if (points_.empty()) return {};
    const size_t i = size_t(std::upper_bound(sums_.begin(), sums_.end(), s) - sums_.begin());
    if (i == 0) return points_.front();
    if (i >= points_.size()) return points_.back();
    return lerp(points_[i - 1], points_[i], (s - sums_[i - 1]) / std::max(1e-3f, sums_[i] - sums_[i - 1]));
}

Vec3 RideWay::direction(float s) const { return normalize(point(std::min(length(), s + 60)) - point(std::max(0.0f, std::min(length(), s + 60) - 120)), {1, 0, 0}); }

float RideWay::nearest(Vec3 p, float from, float reach) const {
    float best = from, least = 1e30f;
    for (float s = from; s <= std::min(length(), from + reach); s += 12)
        if (const float d = flat(point(s) - p); d < least) least = d, best = s;
    return best;
}

// ---- The orders.

void Ride::trigger() {
    if (!active_) active_ = true;
    else if (toggles_) paused_ = !paused_;
    else triggered_ = true;
}

void Ride::state(StateIo& io) {
    uint32_t at = uint32_t(at_), stop = uint32_t(stop_);
    io.io(at), io.io(stop), io.io(active_), io.io(begun_), io.io(triggered_), io.io(aboard_), io.io(out_), io.io(toggles_), io.io(paused_);
    io.io(time_), io.io(until_), io.io(from_), io.io(along_), io.io(wait_);
    if (!io.reading() || io.failed()) return;
    const auto fine = [](float f) { return std::isfinite(f) && std::fabs(f) < 1e31f; };
    if (at > orders_.orders.size() || !isFinite(from_) || !fine(time_) || !fine(until_) || !fine(along_) || !fine(wait_)) return io.fail();
    at_ = at, stop_ = 0, stops_.clear(), way_ = {}, stalled_ = 0, stalledAt_ = along_;
    if (!begun_ || !is(RideOrder::Kind::Drive)) return;
    stops_ = rideStops(*world_, orders_.orders[at_].name);
    way_ = RideWay(from_, stops_, *roads_, orders_.path);
    stop_ = std::min<size_t>(stop, stops_.size());
    along_ = stalledAt_ = clampf(along_, 0, way_.length());
}

void Ride::step(Vehicle& v, const RideHooks& hooks, bool fast) {
    using Kind = RideOrder::Kind;
    DriveInput parked;
    if (!active() || paused_) return v.step(parked);
    // Several of them may take no time.
    for (int guard = 0; guard < 8 && !over(); ++guard) {
        const RideOrder& o = orders_.orders[at_];
        const bool first = !begun_;
        begun_ = true;
        bool done = false;
        switch (o.kind) {
        case Kind::Say:
            if (first) until_ = fast || !hooks.say ? 0 : hooks.say(o.name);
            done = !o.waits || fast || time_ >= until_;
            break;
        case Kind::Wait: done = fast || time_ >= o.seconds; break;
        case Kind::WaitForPlayer: done = fast || aboard_ || !hooks.playerDistance || hooks.playerDistance() < o.distance; break;
        case Kind::TakeAlong:
            if (first) until_ = o.seconds;
            if (!aboard_ && time_ >= until_ && !o.name.empty()) until_ = o.again > 0 ? time_ + o.again : 1e30f, hooks.say ? void(hooks.say(o.name)) : void();
            done = aboard_;
            break;
        case Kind::Fire: hooks.fire ? hooks.fire(o.name) : void(), done = true; break;
        case Kind::LetOut: out_ = done = true; break;
        case Kind::Toggle: toggles_ = done = true; break;
        case Kind::WaitForTrigger:
            done = triggered_;
            if (done) triggered_ = false;
            break;
        case Kind::Leave:
            if (hooks.fire && !o.name.empty()) hooks.fire(o.name);
            if (hooks.left) hooks.left(o.removes);
            done = true;
            break;
        case Kind::Drive:
            if (first) {
                stops_ = rideStops(*world_, o.name);
                way_ = RideWay(from_ = v.position(), stops_, *roads_, orders_.path);
                stop_ = 0, along_ = wait_ = stalled_ = stalledAt_ = 0;
            }
            if (!drive(o, v, hooks, fast)) return void(time_ += Vehicle::kStep);  // which has moved it
            done = true;
            break;
        }
        if (!done) break;
        next();
    }
    time_ += Vehicle::kStep;
    v.step(parked);
}

// False while under way.
bool Ride::drive(const RideOrder& o, Vehicle& v, const RideHooks& hooks, bool fast) {
    const bool back = o.speed < 0;
    const auto reach = [&](size_t i) {
        const RideStop& s = stops_[i];
        if (!s.line.empty() && !fast && hooks.say) hooks.say(s.line);
        if (hooks.fire)
            for (const std::string& f : s.fires) hooks.fire(f);
        wait_ = fast ? 0 : s.wait;
    };
    const auto put = [&](float s) {
        const Vec3 d = way_.direction(s), p = way_.point(s);
        v.place(p + Vec3{0, 0, 30}, std::atan2(back ? -d.y : d.y, back ? -d.x : d.x));
        v.takeEvents();
    };
    if (stop_ >= stops_.size()) {
        if (wait_ <= 0) return true;
        wait_ -= Vehicle::kStep;
        v.step({});
        return false;
    }
    if (fast) {
        along_ = std::min(along_ + kFastStep, way_.length());
        put(along_);
        while (stop_ < stops_.size() && along_ >= way_.stopAt(stop_) - 1) reach(stop_++);
        return false;
    }

    along_ = way_.nearest(v.position(), along_, 260);
    const bool last = stop_ + 1 == stops_.size();
    const float left = way_.stopAt(stop_) - along_, speed = v.speed() * (back ? -1.0f : 1.0f);
    const bool stops = last || stops_[stop_].wait > 0;
    if (wait_ > 0) {  // at one on the way
        wait_ -= Vehicle::kStep;
        v.step({});
        return false;
    }
    if (left < (stops ? 45.0f : 130.0f) || (stops && left < 150 && speed < 12 && stalled_ > 0.5f)) {
        reach(stop_++);
        v.step({});
        return false;
    }

    // As fast as told, slower for corners and stops ahead.
    float want = std::fabs(o.speed);
    for (size_t i = stop_; i < stops_.size(); ++i) {
        const float far = way_.stopAt(i) - along_;
        if (i == stop_ && stops_[i].limit > 0) want = std::min(want, stops_[i].limit);
        else if (i > stop_ && stops_[i].limit > 0) want = std::min(want, std::sqrt(stops_[i].limit * stops_[i].limit + 2 * kBrake * std::max(0.0f, way_.stopAt(i - 1) - along_)));
        if (i + 1 == stops_.size() || stops_[i].wait > 0) {
            want = std::min(want, std::sqrt(2 * kBrake * 0.7f * std::max(0.0f, far - 20)) + 25);
            break;
        }
    }
    for (float d = 60; d < 60 + 1.2f * want; d += 60) {
        const float bend = std::fabs(turnTo(way_.direction(along_ + d + 90), std::atan2(way_.direction(along_ + d - 60).y, way_.direction(along_ + d - 60).x)));
        const float limit = std::sqrt(kSideways * 150 / std::max(0.05f, bend));
        want = std::min(want, std::sqrt(limit * limit + 2 * kBrake * std::max(0.0f, d - 60)));
    }

    DriveInput in;
    in.engine = true;
    const Vec3 aim = way_.point(along_ + (back ? 90 : 110 + 0.4f * std::fabs(speed))) - v.position();
    const float off = turnTo(aim, v.yaw() + (back ? kPi : 0));
    // Backwards the nose goes the other way.
    in.steer = clampf(-off * (back ? -1.8f : 1.8f), -1, 1);
    const float push = speed < want - 4 ? clampf(0.15f + (want - speed) / 160, 0, 1) : speed > want + 60 ? -clampf((speed - want) / 260, 0.1f, 1) : 0;
    in.throttle = back ? -push : push;
    v.step(in);

    // Whatever happens, he gets there.
    stalled_ += Vehicle::kStep;
    if (along_ > stalledAt_ + 30) stalledAt_ = along_, stalled_ = 0;
    if (stalled_ > 3 || flat(way_.point(along_) - v.position()) > kLost) {
        put(along_ = std::min(along_ + 60 * (stalled_ > 3 ? 1.0f : 0.0f), way_.length()));
        stalledAt_ = along_, stalled_ = 0, ++rescues_;
    }
    return false;
}

}  // namespace rage::game
