#include "engine/game/vehicle/vehicle_ai.h"

#include <algorithm>
#include <cfloat>
#include <set>

namespace rage::game {
namespace {

// All of this is ours; the data only says which attacks there are and for how long.
constexpr float kDt = Vehicle::kStep;
constexpr float kEngage = 6500, kDisengage = 12000;  // without anything to guard
constexpr float kDirect = 1500;       // from farther off it takes the road
constexpr float kReroute = 1.2f;      // seconds
constexpr float kShootFrom = 1300;    // where it stops to shoot
constexpr float kArrive = 260;
// Passes at somebody on foot: how far beside him, how near is past, how far away it waits; seconds of fire and of rest.
constexpr float kPassBeside = 330, kPassNear = 450, kPassAway = 2300, kPassFire = 3, kPassRest = 9;

float flat(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }
float bearing(const Vehicle& v, Vec3 to) {
    const Vec3 d = to - v.position();
    return std::remainder(std::atan2(d.y, d.x) - v.yaw(), 2 * kPi);
}
float number(const Field& f, const char* path, float fallback, float least, float most) {
    const double v = f.number(path, fallback);
    return v >= double(least) && v <= double(most) ? float(v) : fallback;
}

}  // namespace

bool readVehicleAttack(DeclLibrary& decls, const std::string& name, const Field* params, VehicleAttack& out) {
    using Kind = VehicleAttack::Kind;
    static const std::pair<const char*, Kind> kinds[] = {
        {"ATTACK_RANGE_SHOOT", Kind::RangeShoot}, {"ATTACK_CHASE_SIDE_SHOOT", Kind::ChaseShoot}, {"ATTACK_CHASE_SIDE_BUMP", Kind::SideBump},
        {"ATTACK_CHASE_REAR_BUMP", Kind::RearBump}, {"ATTACK_RAM_ENEMY", Kind::Ram}, {"ATTACK_STRAFE_SHOOT", Kind::Strafe}, {"ATTACK_RANDOM_FOLLOW", Kind::Follow},
        {"ATTACK_WAYPOINT_TAG", Kind::Follow}, {"ATTACK_RC_BOMB_OUTSIDE", Kind::Bomb}, {"ATTACK_RC_BOMB_INSIDE", Kind::Bomb}};
    out = VehicleAttack();
    out.name = lowerName(name);
    const Field* d = name.empty() ? nullptr : decls.find("vehicleattack", name);
    if (!d) return false;
    const std::string state = d->text("edit.state");
    const auto k = std::find_if(std::begin(kinds), std::end(kinds), [&](const auto& e) { return state == e.first; });
    if (k == std::end(kinds)) return false;
    out.kind = k->second;
    const Field* own = d->find("edit.params");
    const auto get = [&](const char* key, float fallback, float least, float most) {
        if (own) fallback = number(*own, key, fallback, least, most);
        // -1 stands for "as in the decl".
        return params && params->number(key, -1) != -1 ? number(*params, key, fallback, least, most) : fallback;
    };
    out.range = get("range", out.range, 0, 1e5f);
    out.seconds = get("time", out.seconds, 0, 600);
    out.attempts = int(get("attempts", 2, 0, 1000));
    out.minSpeed = get("minSpeed", out.minSpeed, -500, 1000), out.maxSpeed = get("maxSpeed", out.maxSpeed, -500, 1000);
    return true;
}

bool readVehicleOrders(DeclLibrary& decls, const Field& fields, VehicleOrders& out) {
    out = VehicleOrders();
    const Field* s = fields.find("setup");
    if (!s) return false;
    out.vehicleDef = lowerName(s->text("controlVehicle.vehicleDef"));
    if (out.vehicleDef.empty() || !s->list("commands").empty() || !s->text("controlVehicle.vehicleEnt").empty()) return false;
    const std::string mode = s->text("decisionState");
    if (mode == "VEHICLE_PATROL") out.mode = VehicleOrders::Mode::Patrol;
    else if (mode == "VEHICLE_RC_BOMB_OUTSIDE" || mode == "VEHICLE_RC_BOMB_INSIDE") out.mode = VehicleOrders::Mode::Bomb;
    else if (mode == "VEHICLE_METEOR_SHOWER") out.mode = VehicleOrders::Mode::Errand;
    else if (!mode.empty() && mode != "VEHICLE_AMBUSH") return false;
    out.waypoint = s->text("patrol.waypoint"), out.initialPath = s->text("initialPath");
    out.random = s->text("patrol.pathType") == "PATROL_RANDOM";
    out.dormancy = number(*s, "dormancy.distance", out.dormancy, 500, 1e5f);
    out.group = s->names("dormancy.group");
    for (const Field* g : s->list("engage.guard")) {
        VehicleOrders::Guard one;
        one.entity = g->text("entity");
        one.engage = number(*g, "engageDist", one.engage, 0, 1e5f);
        one.disengage = std::max(number(*g, "disengageDist", one.disengage, 0, 1e5f), one.engage);
        if (!one.entity.empty()) out.guards.push_back(std::move(one));
    }
    out.alertSound = s->text("engage.alertSound");
    VehicleAttack a;
    for (const Field* t : s->list("attack.types"))
        if (readVehicleAttack(decls, t->text("decl"), t->find("params"), a)) out.attacks.push_back(a);
    if (out.attacks.empty())
        for (const std::string& n : fields.names("declPreload.declAttacks"))
            if (readVehicleAttack(decls, n, nullptr, a)) out.attacks.push_back(a);
    if (out.attacks.empty()) out.attacks.emplace_back();
    out.damageScale = number(*s, "difficultyLevel.damageScale", out.damageScale, 0, 10);
    out.damageTakenScale = number(*s, "difficultyLevel.damageTakenScale", out.damageTakenScale, 0, 100);
    out.takesDamage = s->boolean("takesDamage", true);
    out.rating = int(number(*s, "vehicleRating", 0, 0, 9));
    out.speedLimit = number(*s, "control.speedLimit", 0, 0, 500) * kMilesPerHour;
    // Waves are how often its whole group may come; -1: for ever. Those that are to come back only once or never say so, and
    // most that say nothing have times of their own: they come for ever.
    const std::string kind = s->text("death.respawnType");
    const int times = int(number(*s, "death.numRespawns", kind == "RESPAWN_AT_SPAWN_POINT" ? -1 : 0, -1, 1000)), waves = int(number(*s, "death.numWaves", 0, -1, 1000));
    out.respawns = kind == "NO_RESPAWN" ? 0 : waves < 0 || times < 0 ? -1 : times;
    // With only the longest time stated, the shortest is not above it.
    const float longest = number(*s, "death.maxRespawnTime", out.respawnMax, 0, 3600);
    out.respawnMin = number(*s, "death.minRespawnTime", std::min(out.respawnMin, longest), 0, 3600);
    out.respawnMax = std::max(out.respawnMin, longest);
    out.backFrom = number(*s, "death.minBackgroundDistance", out.backFrom, 500, 20000);
    out.startMin = number(fields, "minStartDelay", 0, 0, 600), out.startMax = std::max(out.startMin, number(fields, "maxStartDelay", 0, 0, 600));
    out.startActive = fields.boolean("startActive", true);
    out.next = s->text("death.triggerAfterWave"), out.nextAfter = number(*s, "death.triggerAfterWaveMilliSec", 0, 0, 600000) / 1000;
    return true;
}

void steadyToy(VehicleSpec& s) {
    if (s.wheels.empty() || s.box.max.x - s.box.min.x > 80) return;
    float hub = 0;
    for (WheelSpec& w : s.wheels) {
        hub += w.hub.z / float(s.wheels.size());
        w.up = std::max(w.up, 5.0f), w.down = std::max(w.down, 4.0f);
        w.lateral = CurveTable(1.1f), w.longitudinal = CurveTable(1.4f);
    }
    s.centreOfMass.z = hub + 2;
    s.rollStabilization = std::max(s.rollStabilization, 0.85f);
}

std::vector<RoadNetwork::Road> pathsForVehicles(const World& level) {
    std::vector<RoadNetwork::Road> out;
    for (const Entity& e : level.entities()) {
        if (e.className != "idAISplinePath" || !e.active) continue;
        RoadNetwork::Road r;
        r.name = e.name;
        const std::vector<const Field*> widths = e.fields.list("pathWidth");
        for (const Field* p : e.fields.list("controlPoints")) {
            RoadPoint q;
            q.position = p->vector("");
            if (!isFinite(q.position)) continue;
            if (r.points.size() < widths.size()) q.width = clampf(float(widths[r.points.size()]->number("", q.width)), 40, 2000);
            r.points.push_back(q);
        }
        if (r.points.size() >= 2) out.push_back(std::move(r));
    }
    return out;
}

VehicleRound roundFrom(World& level, const std::string& waypoint) {
    VehicleRound out;
    std::vector<EntityId> seen;
    std::string name = waypoint;
    for (int i = 0; i < 200 && !name.empty(); ++i) {
        const Entity* e = level.find(name);
        if (!e) break;
        if (const auto it = std::find(seen.begin(), seen.end(), e->id); it != seen.end()) {
            out.back = size_t(it - seen.begin());
            break;
        }
        // A path as a stop on the way: its far end.
        Vec3 p = e->origin;
        if (const std::vector<const Field*> points = e->fields.list("controlPoints"); !points.empty()) p = points.back()->vector("", p);
        seen.push_back(e->id), out.points.push_back(p);
        name = e->targets.empty() ? "" : e->targets[0];
    }
    return out;
}

// ---- The driver.

VehicleBrain::VehicleBrain(VehicleOrders orders, const RoadNetwork& roads, VehicleRound round, uint32_t seed)
    : orders_(std::move(orders)), roads_(roads), round_(std::move(round)), random_(seed * 2654435761u + 1) {
    if (orders_.attacks.empty()) orders_.attacks.emplace_back();
    side_ = random_() & 1 ? 1.0f : -1.0f;
}

void VehicleBrain::calm() { state_ = State::Idle, left_ = provoked_ = 0, way_.clear(), due_ = 0; }

void VehicleBrain::touched() {
    if (sinceTouch_ < 1.5f) return;
    sinceTouch_ = 0;
    ++tries_;
    const VehicleAttack* a = attack();
    // Some room for the next run.
    if (a && (a->kind == VehicleAttack::Kind::Ram || a->kind == VehicleAttack::Kind::RearBump)) backOff_ = 1.1f;
    if (a && a->kind == VehicleAttack::Kind::SideBump) backOff_ = 0.6f, side_ = -side_;
}

// Another attack than before, if there is one that suits.
void VehicleBrain::choose(const Sees&, float speed, float distance) {
    std::vector<size_t> fit;
    for (size_t i = 0; i < orders_.attacks.size(); ++i) {
        const VehicleAttack& a = orders_.attacks[i];
        if (speed >= a.minSpeed && speed <= a.maxSpeed && (a.range <= 0 || distance <= a.range)) fit.push_back(i);
    }
    if (fit.size() > 1 && left_ != 0) fit.erase(std::remove(fit.begin(), fit.end(), attack_), fit.end());
    tries_ = 0, past_ = false, unfit_ = 0, wander_ = 0;
    if (fit.empty()) {
        // None does: come closer and look again soon.
        left_ = 1.5f, attack_ = orders_.attacks.size();
        return;
    }
    attack_ = fit[random_() % fit.size()];
    left_ = orders_.attacks[attack_].seconds > 0 ? orders_.attacks[attack_].seconds : 1e6f;
}

void VehicleBrain::steer(const Vehicle& v, Vec3 to, float speed, DriveInput& in) {
    const float turn = bearing(v, to);
    float side = clampf(-turn * 1.9f, -1, 1);
    // Feels for walls ahead and to both sides, ten times a second.
    if ((feel_ -= kDt) <= 0) {
        feel_ = 0.1f;
        const float far = 160 + 0.75f * std::fabs(v.speed());
        const Vec3 from = v.middle() + Vec3{0, 0, 8};
        const auto look = [&](float by) {
            const Vec3 ahead = v.forward(), left = cross(Vec3{0, 0, 1}, ahead);
            const Vec3 way = normalize(ahead * std::cos(by) + left * std::sin(by));
            TraceHit hit;
            if (!v.ground().trace(from, from + way * far, hit) || hit.normal.z > 0.55f) return 1.0f;
            return hit.fraction;
        };
        ahead_ = look(0), toLeft_ = look(0.38f), toRight_ = look(-0.38f);
    }
    const float reach = clampf(length(to - v.position()) / 400, 0.2f, 1);  // what is behind the goal does not matter
    if (std::min({ahead_, toLeft_, toRight_}) < 0.9f) {
        const float push = (toRight_ - toLeft_) * 1.4f + (ahead_ < 0.6f ? (toLeft_ > toRight_ ? -0.8f : 0.8f) : 0);
        side = clampf(side + push * reach, -1, 1);
        speed *= clampf(0.35f + ahead_, 0.35f, 1);
    }
    speed *= 1 - 0.55f * clampf(std::fabs(turn) - 0.35f, 0, 1);
    in.steer = side;
    const float now = v.speed();
    in.throttle = now > speed + 160 ? -0.8f : now > speed + 40 ? 0.0f : clampf(0.35f + (speed - now) / 220, 0, 1);
    in.boost = speed > v.spec().maxSpeed && std::fabs(turn) < 0.15f && ahead_ > 0.95f && v.boostLeft() > (v.boosting() ? 0.02f : 0.5f);
    // Behind it and close by: turn on the spot, backwards first.
    if (std::fabs(turn) > 2.0f && std::fabs(now) < 260 && speed > 60) in.throttle = -0.7f, in.steer = turn > 0 ? 0.9f : -0.9f;

    // Held up by something: back, with the wheels turned the other way.
    if (length(v.position() - last_) > 45) last_ = v.position(), still_ = 0, hopeless_ = std::max(0.0f, hopeless_ - 0.5f), backed_ = 0;
    else if (speed > 60) still_ += kDt, hopeless_ += kDt;
    if (back_ <= 0 && still_ > 1.1f) back_ = 0.9f + 0.35f * float(++backed_ % 3), still_ = 0, backTurn_ = backed_ % 4 == 3 ? 0 : (turn > 0 ? 0.9f : -0.9f);
    if (back_ > 0) {
        back_ -= kDt;
        in.throttle = backed_ % 5 == 4 ? 0.9f : -0.8f, in.steer = backTurn_, in.boost = false;
    }
}

void VehicleBrain::head(const Vehicle& v, Vec3 to, float speed, bool direct, DriveInput& in) {
    const Vec3 p = v.position();
    if (direct || roads_.empty()) {
        way_.clear(), due_ = 0;
        return steer(v, to, speed, in);
    }
    due_ -= kDt;
    if (due_ <= 0 && (way_.empty() || length(to - wayTo_) > 600)) {
        due_ = kReroute, wayTo_ = to, at_ = 0;
        way_ = roads_.route(p, to);
        // The road starts behind it, as often as not.
        while (at_ + 2 < way_.size() && dot(way_[at_ + 1].position - way_[at_].position, p - way_[at_].position) > 0 && length(way_[at_ + 1].position - p) < 1200) ++at_;
    }
    if (way_.empty()) return steer(v, to, speed, in);
    float best = FLT_MAX;
    size_t at = at_;
    for (size_t i = at_ > 2 ? at_ - 2 : 0; i < std::min(way_.size(), at_ + 10); ++i)
        if (const float d = length(way_[i].position - p); d < best) best = d, at = i;
    at_ = at;
    if (at_ + 1 >= way_.size() && flat(way_.back().position - p) < 400) return steer(v, to, speed, in);
    size_t k = at_;
    for (float left = 190 + 0.55f * std::fabs(v.speed()); k + 1 < way_.size() && left > 0; ++k) left -= length(way_[k + 1].position - way_[k].position);
    size_t far = k;
    for (float left = 700; far + 1 < way_.size() && left > 0; ++far) left -= length(way_[far + 1].position - way_[far].position);
    const Vec3 a = way_[k].position - way_[at_].position, b = way_[far].position - way_[k].position;
    const float bend = lengthSq(a) > 1 && lengthSq(b) > 1 ? std::fabs(std::remainder(std::atan2(b.y, b.x) - std::atan2(a.y, a.x), 2 * kPi)) : 0;
    steer(v, way_[k].position, speed * (1 - 0.5f * clampf(bend - 0.3f, 0, 1)), in);
}

// Past somebody on foot with a burst or two, then away from him and a rest, in which he can go on or shoot back.
void VehicleBrain::pass(const Sees& s, float distance, Wish& out) {
    const Vehicle& v = *s.self;
    const Vec3 p = v.position(), to = normalize(Vec3{s.at.x - p.x, s.at.y - p.y, 0}, v.forward());
    const Vec3 beside = s.at + cross(Vec3{0, 0, 1}, to) * (side_ * kPassBeside);
    const float top = v.spec().maxSpeed;
    if (rest_ > 0) {
        rest_ -= kDt;
        if (rest_ <= 0) fired_ = 0, side_ = -side_;
        if (distance > kPassAway) out.drive.handbrake = true, still_ = 0;
        else if (dot(v.forward(), to) > 0 && distance > kPassNear) steer(v, beside, top * 0.8f, out.drive);
        else steer(v, p + v.forward() * 600, top * 0.8f, out.drive);
        return;
    }
    out.fire = s.clear && distance < s.reach;
    if (out.fire) fired_ += kDt;
    if (fired_ > kPassFire || distance < kPassNear) {
        rest_ = kPassRest, ++tries_, way_.clear(), due_ = 0;
        return;
    }
    head(v, beside, clampf(distance, 500, top), s.clear && distance < kDirect * 1.6f, out.drive);
}

void VehicleBrain::send(Vec3 to) {
    if (orders_.mode != VehicleOrders::Mode::Errand) return;
    round_.points.assign(1, to), round_.back = 0, next_ = 0;
    if (provoked_ <= 0) calm();
    way_.clear(), due_ = 0;
}

void VehicleBrain::step(const Sees& s, Wish& out) {
    out = Wish();
    if (!s.self) return;
    const Vehicle& v = *s.self;
    out.drive.engine = true;
    provoked_ = std::max(0.0f, provoked_ - kDt), sinceTouch_ += kDt;
    const float top = v.spec().maxSpeed;
    const Vec3 p = v.position(), to = s.at - p;
    const float distance = flat(to);

    // Whether to go after it.
    const bool guards = !orders_.guards.empty(), errand = orders_.mode == VehicleOrders::Mode::Errand;
    if (errand && !round_.points.empty() && flat(round_.points[0] - p) < 150) round_.points.clear(), way_.clear();
    if (state_ != State::Attack) {
        const bool near = errand && !round_.points.empty() ? false : guards ? s.guarded || distance < 2500 : distance < kEngage;
        if (s.prey && (near || provoked_ > 0)) state_ = State::Attack, left_ = 0, attack_ = orders_.attacks.size(), way_.clear(), due_ = 0;
    } else if (!s.prey || (provoked_ <= 0 && (guards ? s.lost && distance > 3500 : distance > kDisengage))) {
        calm();
    }

    if (state_ != State::Attack) {
        const bool rounds = orders_.mode != VehicleOrders::Mode::Ambush && !round_.points.empty();
        state_ = rounds ? State::Round : State::Idle;
        if (!rounds) {
            out.drive.handbrake = true;
            still_ = 0;
            return;
        }
        next_ = std::min(next_, round_.points.size() - 1);
        const Vec3 goal = round_.points[next_];
        if (flat(goal - p) < kArrive && !errand) {
            if (orders_.random && round_.points.size() > 2) next_ = (next_ + 1 + random_() % (round_.points.size() - 1)) % round_.points.size();
            else next_ = next_ + 1 < round_.points.size() ? next_ + 1 : std::min(round_.back, round_.points.size() - 1);
            way_.clear(), due_ = 0;
        }
        head(v, goal, orders_.speedLimit > 0 ? std::min(orders_.speedLimit, top) : top * (errand ? 0.8f : 0.5f), flat(goal - p) < 500, out.drive);
        return;
    }

    const Vec3 course = normalize(Vec3{s.velocity.x, s.velocity.y, 0}, normalize(Vec3{to.x, to.y, 0}, {1, 0, 0}));
    const float speed = flat(s.velocity), mph = speed / kMilesPerHour;
    left_ -= kDt;
    const VehicleAttack* a = attack();
    if (a) {
        const bool fits = mph >= a->minSpeed - 5 && mph <= a->maxSpeed + 5 && (a->range <= 0 || distance < a->range * 1.5f);
        unfit_ = fits ? 0 : unfit_ + kDt;
    }
    if (!a ? left_ <= 0 : left_ <= 0 || unfit_ > 2.5f || (a->attempts > 0 && tries_ >= a->attempts)) choose(s, mph, distance), a = attack();

    const bool direct = s.clear && distance < kDirect * 1.6f;
    const Vec3 aside = cross(Vec3{0, 0, 1}, course) * side_;
    if (backOff_ > 0) {
        backOff_ -= kDt;
        out.drive.throttle = -0.9f, out.drive.steer = side_ * 0.5f;
        return;
    }
    using Kind = VehicleAttack::Kind;
    const Kind kind = a ? a->kind : Kind::ChaseShoot;
    if (s.onFoot && kind != Kind::Bomb) return pass(s, distance, out);
    out.fire = s.clear && distance < s.reach && kind != Kind::Bomb;
    switch (kind) {
    case Kind::RangeShoot:
        // Close enough it creeps on, so that its guns stay on the enemy.
        if (distance < kShootFrom && s.clear) {
            if (std::fabs(bearing(v, s.at)) > 0.5f || distance > 700) steer(v, s.at, 170, out.drive);
            else out.drive.handbrake = true, still_ = 0;
            // One burst from every place.
            if ((wander_ += kDt) > 4) wander_ = 0, ++tries_;
        } else {
            head(v, s.at, top * 0.8f, direct, out.drive);
        }
        break;
    case Kind::ChaseShoot: {
        const Vec3 goal = s.at - course * 420 + aside * 170;
        head(v, s.clear && distance < 900 && speed > 200 ? goal + s.velocity * 0.7f : s.at, clampf(speed + (distance - 450) * 0.7f, 200, top * 1.2f), direct, out.drive);
        break;
    }
    case Kind::SideBump: {
        // Up beside it, then across.
        const float along = dot(p - s.at, course), off = std::fabs(dot(p - s.at, aside));
        if (std::fabs(along) < 130 && off < 420) past_ = true;
        else if (std::fabs(along) > 420) past_ = false;
        const Vec3 goal = past_ ? s.at + s.velocity * 0.28f : s.at + aside * 230 + s.velocity * 0.5f;
        head(v, goal, clampf(speed + 260 - along, 200, top * 1.25f), direct, out.drive);
        break;
    }
    case Kind::RearBump:
    case Kind::Ram: head(v, s.at + s.velocity * clampf(distance / 1600, 0, 0.8f), top * 1.3f, direct, out.drive); break;
    case Kind::Strafe: {
        const float along = dot(p - s.at, normalize(Vec3{to.x, to.y, 0}, course)) * -1;
        if (distance < 420 && !past_) past_ = true;
        if (past_ && distance > 1500) past_ = false, ++tries_, side_ = -side_;
        const Vec3 line = cross(Vec3{0, 0, 1}, normalize(Vec3{to.x, to.y, 0}, course)) * side_;
        if (past_) steer(v, p + v.forward() * 600, top * 0.9f, out.drive);
        else head(v, s.at + line * 330, clampf(along, 500, top), direct, out.drive);
        break;
    }
    case Kind::Follow: {
        if ((wander_ -= kDt) <= 0) wander_ = 3.5f, side_ = -side_;
        head(v, s.at - course * 700 + aside * 380, clampf(speed + (distance - 700) * 0.5f, 250, top), direct, out.drive);
        break;
    }
    case Kind::Bomb:
        head(v, s.at + s.velocity * 0.2f, top, distance < 1200 && s.clear, out.drive);
        out.blow = distance < 95 && std::fabs(to.z) < 90;
        break;
    }
}

}  // namespace rage::game
