#include "engine/game/vehicle/vehicle.h"

namespace rage::game {
namespace {
constexpr float kWideApart = 1200;
constexpr size_t kMostWide = 32;
constexpr float kFarBack = 3000;    // a way that nobody wants to drive again
constexpr int kNothingHelps = 5;    // so often put back about here
constexpr int kPlacesEach = 3;      // asked about in one step by a car that helps itself; of up to 300
constexpr int kPlacesAsked = 24;    // the same when somebody wants it now

constexpr int kSubsteps = 2;
constexpr float kMinGroundZ = 0.35f;   // a wheel does not stand on what is steeper; or it would drive up walls
constexpr float kFastest = 2600;       // far less than what would skip through a wall in one substep
constexpr float kBodyFriction = 0.35f;
constexpr float kLeanFrom = 4 * kPi / 180, kLeanFull = 11 * kPi / 180;  // to the side; from there on grip leans it less, and not at all
constexpr float kSkin = 0.5f;          // the body may be this deep in something

float squareRoot(float v) { return v > 0 ? std::sqrt(v) : 0; }
float approach(float v, float target, float by) { return v < target ? std::min(target, v + by) : std::max(target, v - by); }

Quat upright(float yaw, Vec3 up) {
    // Turned by yaw, then tipped so that z is along `up`.
    const Vec3 z{0, 0, 1}, axis = cross(z, up);
    const float s = length(axis);
    const Quat turn = axisAngle(z, yaw);
    return s < 1e-4f ? turn : normalize(axisAngle(axis * (1 / s), std::atan2(s, up.z)) * turn);
}

}  // namespace

DriveInput driveFromStick(Vec2 stick) {
    DriveInput in;
    const float size = std::min(1.0f, length(stick));
    if (size < 0.05f) return in;
    // The last bit of the way to full lock is the coarsest: small corrections stay small.
    const float side = std::fabs(stick.x);
    in.steer = (stick.x < 0 ? -1.0f : 1.0f) * side * (0.45f + 0.55f * side);
    if (stick.y < -0.35f) in.throttle = -clampf((-stick.y - 0.25f) / 0.6f, 0, 1);
    // Straight to the side still drives, slowly. A thumb that slides from ahead to the side keeps most of the speed.
    else in.throttle = clampf(size * 1.15f, 0, 1) * clampf(0.55f + stick.y * 0.9f, 0, 1);
    return in;
}

Vehicle::Vehicle(const VehicleSpec& spec, const VehicleGround& ground) : spec_(spec), ground_(ground), wheels_(spec.wheels.size()) {
    // A layer of balls along each long side of the body and one along its middle on top.
    const Vec3 lo = spec.box.min, hi = spec.box.max, size = hi - lo;
    const float low = clampf(std::min(size.z, size.y) * 0.27f, 4, 40), top = clampf(std::min(size.z, size.y) * 0.4f, 4, 60);
    for (const float x : {lo.x + low, (lo.x + hi.x) * 0.5f, hi.x - low})
        for (const float y : {lo.y + low, hi.y - low}) balls_.push_back({{x, y, lo.z + low}, low});
    for (const float x : {lo.x + low, hi.x - low}) balls_.push_back({{x, (lo.y + hi.y) * 0.5f, lo.z + low}, low});
    for (const float x : {lo.x + top, (lo.x + hi.x) * 0.5f, hi.x - top}) balls_.push_back({{x, (lo.y + hi.y) * 0.5f, hi.z - top}, top});

    // A box of that size, heavier at the ends to make it calmer.
    const float k = 1.4f / 12;
    inverseInertia_ = {1 / (k * (size.y * size.y + size.z * size.z)), 1 / (k * (size.x * size.x + size.z * size.z)), 1 / (k * (size.x * size.x + size.y * size.y))};

    float front = -FLT_MAX, back = FLT_MAX;
    for (const WheelSpec& w : spec.wheels) front = std::max(front, w.hub.x), back = std::min(back, w.hub.x);
    if (front - back > 10) wheelbase_ = front - back;
    frontGrip_ = FLT_MAX;
    for (const WheelSpec& w : spec.wheels) frontGrip_ = std::min(frontGrip_, w.lateral(4));
    if (!(frontGrip_ > 0.1f && frontGrip_ < 10)) frontGrip_ = 1;
}

RigidTransform Vehicle::pose(float alpha) const {
    const Quat r = nlerp(previousRotation_, rotation_, alpha);
    return {r, lerp(previousCentre_, centre_, alpha) - rotate(r, spec_.centreOfMass)};
}

Vec3 Vehicle::middle() const { return toWorld(spec_.box.center()); }

float Vehicle::yaw() const {
    const Vec3 f = forward();
    if (f.x * f.x + f.y * f.y > 0.02f) return std::atan2(f.y, f.x);
    const Vec3 u = up() * (f.z > 0 ? -1.0f : 1.0f);  // standing on its nose or tail
    return std::atan2(u.y, u.x);
}

int Vehicle::groundedWheels() const {
    int n = 0;
    for (const Wheel& w : wheels_) n += w.grounded;
    return n;
}

Vec3 Vehicle::applyInverseInertia(Vec3 v) const {
    return rotate(rotation_, rotate(conjugate(rotation_), v) * inverseInertia_);
}

float Vehicle::massAlong(Vec3 arm, Vec3 d) const {
    const Vec3 a = cross(arm, d);
    return 1 / (1 + dot(a, applyInverseInertia(a)));
}

void Vehicle::push(Vec3 arm, Vec3 impulse) {
    velocity_ += impulse;
    spin_ += applyInverseInertia(cross(arm, impulse));
}

void Vehicle::bodyContacts(Vec3 middle, const Ball& b, Vec3 c, float margin, std::vector<SphereContact>& out) const {
    const size_t before = out.size();
    ground_.contacts(c, b.radius + margin, out);
    // Half way out it is not to be thrown.
    constexpr float kOutwards = 30;
    if (ground_.comesOut)
        out.erase(std::remove_if(out.begin() + std::ptrdiff_t(before), out.end(), [&](const SphereContact& k) {
            return k.vehiclesOnly && (dot(k.normal, middle - k.point) < 0 || dot(k.normal, velocity_) > kOutwards);
        }), out.end());
    // What lies between the middle and this ball has it completely on the wrong side, which is out of reach of a
    // contact with the ball.
    TraceHit hit;
    if (!ground_.trace(middle, c, hit)) return;
    if (ground_.comesOut && !(hit.contents & kContentsSolid) && dot(hit.normal, velocity_) > kOutwards && !ground_.trace(middle, c, hit, kContentsSolid)) return;
    SphereContact k;
    k.point = hit.position, k.surfaceType = hit.surfaceType;
    k.normal = dot(hit.normal, middle - c) < 0 ? -hit.normal : hit.normal;
    k.depth = b.radius + margin + dot(hit.position - c, k.normal);
    if (k.depth > b.radius * 2) out.push_back(k);
}

bool Vehicle::buried(Vec3 middle) const {
    TraceHit hit;
    return ground_.trace(middle, middle + Vec3{0, 0, 400}, hit) && hit.normal.z > 0.3f;
}

std::vector<Vehicle::Ball> Vehicle::body() const {
    std::vector<Ball> out = balls_;
    for (Ball& b : out) b.at = toWorld(b.at);
    return out;
}

void Vehicle::shove(Vec3 at, Vec3 impulse) {
    if (!isFinite(at) || !isFinite(impulse)) return;
    push(at - centre_, impulse);
    // Nothing makes it whirl like a top.
    if (const float s = length(spin_); s > 7) spin_ = spin_ * (7 / s);
}

float Vehicle::touching(Vec3 centre, Quat rotation) const {
    std::vector<SphereContact> found;
    const Vec3 middle = centre + rotate(rotation, spec_.box.center() - spec_.centreOfMass);
    for (const Ball& b : balls_) bodyContacts(middle, b, centre + rotate(rotation, b.at - spec_.centreOfMass), 0, found);
    float deepest = 0;
    for (const SphereContact& c : found) deepest = std::max(deepest, c.depth);
    return deepest;
}

bool Vehicle::standAt(Vec3 near, float yaw, Safe& out) const {
    TraceHit hit;
    const Quat turn = axisAngle({0, 0, 1}, yaw);
    // Under a roof or on it? Start low and go up only if that finds nothing.
    for (const float lift : {40.0f, 90.0f, 200.0f}) {
        if (!ground_.trace(near + Vec3{0, 0, lift}, near - Vec3{0, 0, 400}, hit) || hit.normal.z < 0.5f) continue;
        const Vec3 middle = hit.position;
        // The plane through where the wheels would be.
        Vec3 corner[4];
        const float x = wheelbase_ * 0.5f, y = (spec_.box.max.y - spec_.box.min.y) * 0.4f;
        const Vec3 local[4] = {{x, y, 0}, {-x, y, 0}, {-x, -y, 0}, {x, -y, 0}};
        for (int i = 0; i < 4; ++i) {
            const Vec3 p = middle + rotate(turn, local[i]);
            corner[i] = p;
            if (TraceHit h; ground_.trace(p + Vec3{0, 0, 40}, p - Vec3{0, 0, 80}, h) && h.normal.z > 0.3f) corner[i] = h.position;
        }
        const Vec3 up = normalize(cross(corner[0] - corner[2], corner[1] - corner[3]), {0, 0, 1});
        if (up.z < 0.6f) continue;
        const Vec3 ground = (corner[0] + corner[1] + corner[2] + corner[3]) * 0.25f;
        out.rotation = upright(yaw, up);
        const Vec3 base = {middle.x, middle.y, std::max(middle.z, ground.z)};
        for (const float raise : {1.0f, 6.0f, 14.0f, 24.0f, 34.0f}) {
            out.centre = base + rotate(out.rotation, spec_.centreOfMass + Vec3{0, 0, raise});
            if (touching(out.centre, out.rotation) < 1 && !buried(out.centre + rotate(out.rotation, spec_.box.center() - spec_.centreOfMass))) return true;
        }
    }
    return false;
}

void Vehicle::settleAt(const Safe& s) {
    centre_ = previousCentre_ = s.centre;
    rotation_ = previousRotation_ = s.rotation;
    velocity_ = spin_ = {};
    for (Wheel& w : wheels_) w = Wheel();
    droveIn_ = false, offFor_ = 0;
    airborne_ = fall_ = stuckFor_ = overFor_ = goneFor_ = sinceSafe_ = scraping_ = pocketFor_ = 0;
    turns_ = 0, pocketAt_ = s.centre;
    steer_ = previousSteer_ = 0;
    boosting_ = false;
    stuckAt_ = centre_;
    rescue_ = {};
}

bool Vehicle::place(Vec3 position, float yaw) {
    Safe s;
    const bool ok = standAt(position, yaw, s);
    if (!ok) s.rotation = upright(yaw, {0, 0, 1}), s.centre = position + rotate(s.rotation, spec_.centreOfMass);
    settleAt(s);
    start_ = s;
    safe_.clear(), wide_.clear(), bad_.clear(), again_ = 0;
    return ok;
}

void Vehicle::put(const RigidTransform& pose) { settleAt({pose.translation + rotate(pose.rotation, spec_.centreOfMass), pose.rotation}); }

bool Vehicle::fits(const Safe& s) const { return touching(s.centre, s.rotation) < 2 && !buried(s.centre + rotate(s.rotation, spec_.box.center() - spec_.centreOfMass)); }

bool Vehicle::runs(const Safe& s, float way) const {
    const Vec3 f = rotate(s.rotation, {1, 0, 0});
    const float yaw = std::atan2(f.y, f.x), step = way < 0 ? -110.0f : 110.0f;
    Vec3 at = s.centre;
    for (float d = 110; d <= std::fabs(way) + 1; d += 110) {
        Safe next;
        const Vec3 along{std::cos(yaw), std::sin(yaw), 0}, side{-along.y, along.x, 0};
        if (!standAt(at + along * step, yaw, next) || std::fabs(next.centre.z - at.z) > 70) return false;
        // Something thin may stand between two places.
        const float half = 0.45f * (spec_.box.max.y - spec_.box.min.y);
        for (int i = -2; i <= 2; ++i) {
            const Vec3 beside = side * (half * float(i) / 2) + Vec3{0, 0, 12};
            if (TraceHit hit; ground_.trace(at + beside, next.centre + beside, hit) && std::fabs(hit.normal.z) < 0.6f) return false;
        }
        at = next.centre;
    }
    return true;
}

Vehicle::Room Vehicle::room(const Safe& s) const {
    if (!fits(s)) return Room::None;
    if (!runs(s, 330)) return runs(s, 110) || runs(s, -110) ? Room::Some : Room::None;
    for (int i = 0; i < 8; ++i) {
        const float a = float(i) * kPi / 4;
        const Vec3 at = s.centre + Vec3{std::cos(a), std::sin(a), 0} * 170;
        TraceHit hit;
        if (!ground_.trace(at + Vec3{0, 0, 90}, at - Vec3{0, 0, 160}, hit)) return Room::Some;
    }
    return Room::Plenty;
}

bool Vehicle::wedged() const {
    const auto same = [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
    const Quat &q = rotation_, &was = stood_.rotation;
    const bool stands = stood_.known && !ground_.comesOut && same(centre_, stood_.centre) && q.x == was.x && q.y == was.y && q.z == was.z && q.w == was.w &&
                        std::equal(ground_.placed.begin(), ground_.placed.end(), stood_.placed.begin(), stood_.placed.end(), [&](const VehicleGround::Placed& a, const VehicleGround::Placed& b) {
                            return a.mesh == b.mesh && same(a.origin, b.origin) && same(a.axis.x, b.axis.x) && same(a.axis.y, b.axis.y) && same(a.axis.z, b.axis.z);
                        });
    if (!stands) stood_ = {centre_, rotation_, ground_.placed, true, room({centre_, rotation_}) == Room::None};
    return stood_.wedged;
}

bool Vehicle::isBad(Vec3 at) const {
    return std::any_of(bad_.begin(), bad_.end(), [&](Vec3 b) { return length(at - b) < 150; });
}

bool Vehicle::isFree(size_t safe, Room wish, Safe& out) const {
    out = safe_[safe];
    out.centre += rotate(out.rotation, {0, 0, 2});
    return !isBad(out.centre) && fits(out) && room(out) >= wish;
}

bool Vehicle::takeSafe(Safe& out, float least) {
    for (const Room wish : {Room::Plenty, Room::None})
        for (size_t i = safe_.size(); i-- > 0;)
            if (Safe s; length(safe_[i].centre - centre_) >= least && isFree(i, wish, s)) return safe_.resize(i), out = s, true;
    return false;
}

// The nearest of them that is not too near.
bool Vehicle::takeWide(Safe& out, float least) {
    float best = FLT_MAX;
    for (Safe s : wide_) {
        const float far = length(s.centre - centre_);
        s.centre += rotate(s.rotation, {0, 0, 2});
        if (far < least || far >= best || isBad(s.centre) || !fits(s) || room(s) != Room::Plenty) continue;
        best = far, out = s;
    }
    if (best == FLT_MAX) return false;
    return safe_.clear(), true;
}

void Vehicle::recover() {
    beginRescue();
    while (rescue_.on) goOnRescue(1 << 20);
}

void Vehicle::beginRescue() {
    again_ = int(std::count_if(bad_.begin(), bad_.end(), [&](Vec3 b) { return length(centre_ - b) < 400; }));
    // Where it is, if it only fell over. Being wedged needs to get away from here, and further each time.
    const bool wedged = (overFor_ <= 0 && up().z > 0.5f) || again_ > 1;
    if (wedged) {
        bad_.push_back(centre_);
        if (bad_.size() > 8) bad_.pop_front();
    }
    if (Safe s; !wedged && !buried(middle())) {
        TraceHit hit;
        if (standAt(middle(), yaw(), s) && !ground_.trace(middle(), s.centre + Vec3{0, 0, 20}, hit)) return rescued(s);
    }
    rescue_ = {};
    rescue_.on = true, rescue_.from = centre_;
    rescue_.least = wedged ? std::min(150.0f * float(1 + again_), 900.0f) : 0;
    // Not all the way back at once to a place that is far away. Only out of a pit, say, where nothing nearby helps.
    rescue_.patient = std::count_if(bad_.begin(), bad_.end(), [&](Vec3 b) { return length(centre_ - b) < 0.5f * kFarBack; }) < kNothingHelps;
}

void Vehicle::goOnRescue(int places) {
    using Look = Rescue::Look;
    Rescue& r = rescue_;
    const auto far = [&](const Safe& to) { return r.patient && length(to.centre - centre_) > kFarBack; };
    const auto around = [&](Look look, float least) { r.look = look, r.around = {}, r.around.from = middle(), r.around.least = least; };
    for (; places > 0 && (r.look == Look::Plenty || r.look == Look::Any);) {
        if (r.tried >= safe_.size()) {
            r.tried = 0;
            if (r.look == Look::Plenty) {
                r.look = Look::Any;
                continue;
            }
            // Where it began may be the very place where it is wedged, as after loading: then the nearest free ground.
            if (!far(start_) && fits(start_) && !isBad(start_.centre) && length(start_.centre - centre_) >= std::max(r.least, 60.0f)) return rescued(start_);
            around(Look::Away, r.least);
            break;
        }
        const size_t i = safe_.size() - ++r.tried;
        Safe s;
        if (length(safe_[i].centre - centre_) < r.least) continue;
        --places, ++placesAsked_;
        if (!isFree(i, r.look == Look::Plenty ? Room::Plenty : Room::None, s)) continue;
        safe_.resize(i);
        if (!far(s)) return rescued(s);
        r.known = s;
        around(Look::Away, r.least);
    }
    if (places <= 0) return;
    placesAsked_ += search(r.around, places);
    if (!r.around.done) return;
    if (r.around.found()) return rescued(*r.around.found());
    if (r.look == Look::Away && r.least > 0) return around(Look::Near, 0);
    rescued(r.known ? *r.known : start_);
}

void Vehicle::rescued(const Safe& to) {
    ++recoveries_;
    settleAt(Safe(to));  // which forgets the rescue, and that place may be of it
    event(VehicleEvent::Type::Recovered, 0, centre_);
}

int Vehicle::search(Search& s, int places) const {
    int asked = 0;
    constexpr float kAway[] = {90, 150, 220, 300, 400, 520, 700, 900};
    constexpr int kWays = 16, kAll = int(std::size(kAway)) * kWays;
    for (; places > 0 && !s.done; ++s.next) {
        if (s.next >= kAll) {
            s.done = true;
            break;
        }
        const float away = kAway[s.next / kWays];
        if (away < s.least) continue;
        --places, ++asked;
        const int i = s.next % kWays;
        const float a = yaw() + float(i % 2 ? -(i + 1) / 2 : i / 2) * kPi / 8;
        const Vec3 at = s.from + Vec3{std::cos(a), std::sin(a), 0} * away;
        TraceHit hit;
        bool open = true;
        // There has to be room to drive on; turned round if there is none ahead. At best with nothing in between; the
        // first of each other kind is kept meanwhile.
        for (const float turn : {0.0f, kPi}) {
            Safe here;
            if (!standAt(at, yaw() + turn, here) || std::fabs(here.centre.z - centre_.z) > 0.5f * away || isBad(here.centre)) break;
            open = open && !ground_.trace(s.from + Vec3{0, 0, 30}, here.centre + Vec3{0, 0, 30}, hit);
            if (!open && s.behind) break;
            const Room there = room(here);
            if (there == Room::None) continue;
            std::optional<Safe>& kind = there == Room::Plenty ? open ? s.best : s.behind : open ? s.some : s.someBehind;
            if (!kind) kind = here;
            if (s.best) {
                s.done = true;
                break;
            }
        }
    }
    return asked;
}

bool Vehicle::freeNear(Safe& out, float least) const {
    Search s;
    s.from = middle(), s.least = least;
    search(s, 1 << 20);
    if (s.found()) out = *s.found();
    return s.found().has_value();
}

void Vehicle::lookAround(int places) {
    if (!around_.on || length(around_.from - middle()) > 40) around_ = {}, around_.from = middle(), around_.on = true;
    search(around_, places);
}

bool Vehicle::makeRoom(bool plenty) {
    if (room({centre_, rotation_}) >= (plenty ? Room::Plenty : Room::Some)) return false;
    lookAround(1 << 20);
    const std::optional<Safe> known = std::exchange(around_, {}).found();
    Safe s;
    // Something may have come to stand there since.
    if (known && room(*known) != Room::None) s = *known;
    else if (!known || !freeNear(s)) return false;
    if (plenty && room(s) != Room::Plenty) return false;
    settleAt(s);
    start_ = s;
    safe_.clear(), wide_.clear();
    return true;
}

bool Vehicle::face(float yaw) {
    for (int i = 0; i < 9; ++i) {
        Safe s;
        const float a = yaw + float(i % 2 ? -(i + 1) / 2 : i / 2) * kPi / 12;
        if (!standAt(middle(), a, s) || std::fabs(s.centre.z - centre_.z) > 40 || !runs(s, 330)) continue;
        return settleAt(s), true;
    }
    return false;
}

bool Vehicle::moveTo(Vec3 at, float yaw) {
    Safe s;
    if (!standAt(at, yaw, s) || room(s) != Room::Plenty) return false;
    settleAt(s);
    return true;
}

void Vehicle::goBack(float distance) {
    Safe s;
    if (!takeSafe(s, distance) && !takeWide(s, distance)) {
        safe_.clear(), s = start_;
        // One can die at the start as well. But whoever died elsewhere, in a pit perhaps, is not to begin anew beside that.
        const bool here = length(start_.centre - centre_) < 200;
        if (const Room there = room(start_); there == Room::None || (here && there != Room::Plenty))
            if (Safe near; freeNear(near)) s = near;
    }
    settleAt(s);
    event(VehicleEvent::Type::Recovered, 0, centre_);
}

void Vehicle::feelGround() {
    const Vec3 up = this->up();
    for (size_t i = 0; i < wheels_.size(); ++i) {
        const WheelSpec& s = spec_.wheels[i];
        Wheel& w = wheels_[i];
        w.grounded = false;
        const float angle = steer_ * s.steering;
        const Vec3 ahead = rotate(rotation_, {std::cos(angle), std::sin(angle), 0});
        const Vec3 hub = toWorld(s.hub);
        const float above = 0.15f * s.radius;  // rays start here over the hub; what is higher is not for wheels
        float best = -FLT_MAX;
        // The bottom of the wheel at three places, so that it rolls over edges instead of jumping up them.
        for (const float x : {0.0f, 0.62f * s.radius, -0.62f * s.radius}) {
            const float lower = squareRoot(s.radius * s.radius - x * x);
            const Vec3 from = hub + ahead * x + up * above, to = hub + ahead * x - up * (s.down + lower);
            TraceHit hit;
            if (!ground_.trace(from, to, hit) || std::min(dot(hit.normal, up), hit.normal.z) < kMinGroundZ) continue;
            const float travel = dot(hit.position - hub, up) + lower;
            if (travel <= best) continue;
            best = travel;
            w.contact = hit.position, w.normal = hit.normal, w.surfaceType = hit.surfaceType;
        }
        w.grounded = best > -s.down;
        // Off the ground the spring pushes the wheel down, though not at once.
        w.travel = w.grounded ? std::min(best, s.up) : std::max(-s.down, w.travel - 1.2f);
        if (!w.grounded) w.load = w.slip = 0;
    }
}

void Vehicle::substep(float dt, const DriveInput& in) {
    const float weight = spec_.gravity;
    const float n = float(wheels_.size());
    velocity_ += Vec3{0, 0, -spec_.gravity} * dt;
    if (const float v = length(velocity_); v > kFastest) velocity_ = velocity_ * (kFastest / v);

    // ---- Steering. No more than what the front wheels can follow at this speed.
    const float along = speed(), fast = std::fabs(along);
    float most = radians(clampf(spec_.steerAngle(std::max(0.03f, fast / spec_.maxSpeed)), 1, 60));
    const float hold = 0.92f * frontGrip_ * weight * wheelbase_ / std::max(1.0f, along * along);
    if (!in.handbrake) most = std::min(most, std::atan(hold));
    const float wanted = in.engine ? -clampf(in.steer, -1, 1) * most : 0;
    steer_ = approach(steer_, wanted, radians(spec_.steerRate) * dt);

    feelGround();
    const Vec3 up = this->up();
    const int grounded = groundedWheels();

    // ---- Springs. At rest each carries its share with the wheel where the model has it.
    for (size_t i = 0; i < wheels_.size(); ++i) {
        Wheel& w = wheels_[i];
        if (!w.grounded) continue;
        const WheelSpec& s = spec_.wheels[i];
        const float share = weight / n, k = share / s.down;
        const float damping = 2 * 0.55f * std::sqrt(k / n);
        const Vec3 arm = w.contact - centre_;
        const float closing = -dot(pointVelocity(arm), w.normal);
        // The last third gets hard, for landings.
        const float over = std::max(0.0f, w.travel - s.up * 0.66f);
        const float force = clampf(k * (w.travel + s.down) + 5 * k * over + damping * closing, 0, 9 * share);
        w.load = force / share;
        push(arm, w.normal * (force * dt));
    }

    // ---- Engine and brakes, for all wheels together.
    float engine = 0, brake = 0;  // accelerations
    braking_ = false, throttle_ = 0;
    if (!in.engine) {
        brake = spec_.brake * 0.6f;
    } else {
        const float t = clampf(in.throttle, -1, 1);
        const bool against = (t > 0.02f && along < -40) || (t < -0.02f && along > 40);
        if (against) {
            brake = spec_.brake * std::fabs(t), braking_ = true;
        } else if (std::fabs(t) > 0.02f || boosting_) {
            const float wish = boosting_ ? 1.0f : t;
            const float top = wish < 0 ? spec_.maxSpeed * spec_.reverseSpeed : spec_.maxSpeed * (boosting_ ? spec_.boostSpeed : 1) * std::max(0.35f, std::fabs(wish));
            const float shape = spec_.torque(fast / top) / std::max(1e-3f, spec_.torque.highest());
            const float left = clampf((top - fast) / (0.08f * top), -0.6f, 1);  // fades out at the top speed, and holds it downhill
            engine = (wish < 0 ? -1.0f : 1.0f) * spec_.acceleration * (boosting_ ? spec_.boostAcceleration : 1) * std::min(1.0f, 0.35f + 0.65f * std::fabs(wish)) *
                     (left > 0 ? shape * left : left);
            throttle_ = std::fabs(wish);
        } else {
            brake = fast < 60 ? spec_.brake * 0.5f : 110;  // engine braking, then parked
        }
    }

    // ---- The body against the world.
    contacts_.clear();
    float hardest = 0;
    Vec3 hardestAt;
    scraping_ = 0;
    const Vec3 centre = middle();
    for (const Ball& b : balls_) {
        const Vec3 c = toWorld(b.at);
        found_.clear();
        bodyContacts(centre, b, c, 1, found_);
        for (const SphereContact& f : found_) {
            Contact k;
            k.arm = f.point - centre_, k.normal = f.normal;
            const Vec3 v = pointVelocity(k.arm);
            const float into = -dot(v, f.normal);
            const Vec3 slide = v + f.normal * into;
            k.side = normalize(slide, normalize(cross(f.normal, {0.3f, 0.8f, 0.5f})));
            // Not quite there yet: may come closer, but not further than that.
            k.target = f.depth < 1 ? -(1 - f.depth) / dt : 0;
            contacts_.push_back(k);
            if (into > hardest && f.depth > 0) hardest = into, hardestAt = f.point;
            if (f.depth > 0) scraping_ = std::max(scraping_, length(slide));
        }
    }

    // ---- Everything that holds, solved together. Wheels first in each round, then walls, which have the last word.
    struct Tyre {
        Vec3 arm, ahead, side;
        float massAhead, massSide, holdSide, holdAhead, brake, doneAhead = 0, doneSide = 0;
        bool used;
    };
    Tyre tyres[16];
    const size_t count = std::min(wheels_.size(), size_t(16));
    for (size_t i = 0; i < count; ++i) {
        Tyre& t = tyres[i];
        Wheel& w = wheels_[i];
        const WheelSpec& s = spec_.wheels[i];
        t.used = w.grounded && w.load > 0;
        if (!t.used) continue;
        const float angle = steer_ * s.steering;
        Vec3 ahead = rotate(rotation_, {std::cos(angle), std::sin(angle), 0});
        t.side = normalize(cross(w.normal, ahead));
        t.ahead = cross(t.side, w.normal);
        // Grip acts closer to the centre of mass than the ground is: it leans less in curves.
        const Vec3 arm = w.contact - centre_;
        // All the more once it leans, or good tyres would turn it over on level ground.
        const float lean = std::acos(clampf(dot(up, w.normal), -1, 1));
        const float level = spec_.rollStabilization + (1 - spec_.rollStabilization) * clampf((lean - kLeanFrom) / (kLeanFull - kLeanFrom), 0, 1);
        t.arm = arm - up * (dot(arm, up) * level);
        const Vec3 v = pointVelocity(t.arm);
        const float va = dot(v, t.ahead), vs = dot(v, t.side);
        const float slipAngle = std::atan2(std::fabs(vs), std::fabs(va) + 40) * (180 / kPi);
        const float surface = w.surfaceType == 6 || w.surfaceType == 20 ? 0.7f : 1.0f;  // liquid, sludge
        const float share = w.load * weight / n * dt;
        const bool locked = in.engine && in.handbrake && s.handbrake;
        t.holdAhead = s.longitudinal(slipAngle) * surface * share;
        t.holdSide = s.lateral(slipAngle) * surface * share * (locked && fast > 80 ? spec_.handbrakeGrip : 1);
        t.massAhead = massAlong(t.arm, t.ahead), t.massSide = massAlong(t.arm, t.side);
        t.brake = brake * dt / float(std::max(1, grounded));
        if (locked) t.brake = std::max(t.brake, spec_.handbrake * dt / float(std::max(1, grounded)) * 2);
        t.brake = std::min(t.brake, t.holdAhead);
        if (s.drive && !locked && engine != 0) {
            const float j = clampf(engine * dt / float(std::max(1, grounded)), -t.holdAhead, t.holdAhead);
            push(t.arm, t.ahead * j);
            t.holdSide *= squareRoot(1 - 0.5f * (j / t.holdAhead) * (j / t.holdAhead));
        }
        w.slip = std::fabs(vs);
        if (locked && fast > 80) w.slip = std::max(w.slip, fast), w.rate = 0;
        else w.rate = va / s.radius;
    }
    for (int round = 0; round < 8; ++round) {
        for (size_t i = 0; i < count; ++i) {
            Tyre& t = tyres[i];
            if (!t.used) continue;
            const float js = clampf(t.doneSide - dot(pointVelocity(t.arm), t.side) * t.massSide * 0.6f, -t.holdSide, t.holdSide) - t.doneSide;
            t.doneSide += js;
            push(t.arm, t.side * js);
            if (t.brake > 0) {
                const float ja = clampf(t.doneAhead - dot(pointVelocity(t.arm), t.ahead) * t.massAhead * 0.6f, -t.brake, t.brake) - t.doneAhead;
                t.doneAhead += ja;
                push(t.arm, t.ahead * ja);
            }
        }
        for (Contact& k : contacts_) {
            const float j = std::max(0.0f, k.pushed + (k.target - dot(pointVelocity(k.arm), k.normal)) * massAlong(k.arm, k.normal)) - k.pushed;
            k.pushed += j;
            push(k.arm, k.normal * j);
            const float hold = kBodyFriction * k.pushed;
            const float f = clampf(k.slid - dot(pointVelocity(k.arm), k.side) * massAlong(k.arm, k.side), -hold, hold) - k.slid;
            k.slid += f;
            push(k.arm, k.side * f);
        }
    }

    // ---- Staying upright: towards the ground's slope on the wheels, level in the air.
    Vec3 goal{0, 0, 1};
    if (grounded >= 2) {
        Vec3 sum;
        for (const Wheel& w : wheels_)
            if (w.grounded) sum += w.normal;
        goal = normalize(sum + Vec3{0, 0, 0.5f}, goal);
    }
    const Vec3 tip = cross(up, goal);
    const float lean = std::atan2(length(tip), dot(up, goal));
    if (up.z > -0.2f && in.engine) {
        const float free = grounded >= 3 ? 0.35f : 0.05f;  // no help needed within this
        if (lean > free) spin_ += normalize(tip) * ((lean - free) * (grounded ? 9.0f : 7.0f) * dt);
    }
    const Vec3 local = rotate(conjugate(rotation_), spin_);
    const float calm = grounded ? 1.2f : 2.2f;
    spin_ = rotate(rotation_, {local.x * std::exp(-calm * dt), local.y * std::exp(-calm * dt), local.z * std::exp(-0.8f * dt)});
    if (const float s = length(spin_); s > 12) spin_ = spin_ * (12 / s);

    // ---- Move. The middle of the body never passes through a surface, whatever else goes wrong.
    const Vec3 old = middle();
    centre_ += velocity_ * dt;
    const Quat turn{spin_.x * dt * 0.5f, spin_.y * dt * 0.5f, spin_.z * dt * 0.5f, 0};
    const Quat d = turn * rotation_;
    rotation_ = normalize(Quat{rotation_.x + d.x, rotation_.y + d.y, rotation_.z + d.z, rotation_.w + d.w});
    const Vec3 now = middle();
    TraceHit hit;
    if (lengthSq(now - old) > 1e-6f && ground_.trace(old, now, hit)) {
        Vec3 out = hit.normal;
        if (dot(out, now - old) > 0) out = -out;
        centre_ += hit.position + out * 2 - now;
        if (const float into = dot(velocity_, out); into < 0) hardest = std::max(hardest, -into), hardestAt = hit.position, velocity_ -= out * into;
    }
    // Out of what the body is in.
    for (int round = 0; round < 4; ++round) {
        found_.clear();
        for (const Ball& b : balls_) bodyContacts(middle(), b, toWorld(b.at), 0, found_);
        const SphereContact* worst = nullptr;
        for (const SphereContact& f : found_)
            if (f.depth > kSkin && (!worst || f.depth > worst->depth)) worst = &f;
        if (!worst) break;
        const Vec3 from = middle(), by = worst->normal * std::min(worst->depth - kSkin * 0.5f, 6.0f);
        if (ground_.trace(from, from + by, hit)) break;
        centre_ += by;
    }

    sinceCrash_ += dt;
    if (hardest > 160 && sinceCrash_ > 0.25f) event(VehicleEvent::Type::Crashed, hardest, hardestAt), sinceCrash_ = 0;

    for (Wheel& w : wheels_) {
        if (!w.grounded) {
            // The engine turns wheels that are in the air; otherwise they slowly stop.
            const float aim = in.engine && throttle_ > 0 ? (in.throttle < 0 ? -0.35f : 1.0f) * throttle_ * spec_.maxSpeed / 17 : 0;
            w.rate += (aim - w.rate) * std::min(1.0f, (aim != 0 ? 5.0f : 1.0f) * dt);
        }
        w.angle += w.rate * dt;
    }
    if (grounded == 0) {
        airborne_ += dt;
        fall_ = std::max(0.0f, -velocity_.z);
    } else {
        if (airborne_ > 0.2f && fall_ > 120) event(VehicleEvent::Type::Landed, fall_, position());
        airborne_ = fall_ = 0;
    }
}

void Vehicle::watch(const DriveInput& in) {
    const Aabb world = ground_.bounds();
    const bool lost = !isFinite(centre_) || !isFinite(velocity_) || !isFinite(spin_) || centre_.z < world.min.z - 200;
    if (lost) {
        if (!isFinite(centre_)) centre_ = start_.centre, rotation_ = start_.rotation;
        overFor_ = 0;
        velocity_ = spin_ = {};
        recover();
        return;
    }
    const int grounded = groundedWheels();
    if (rescue_.on) {
        recoverHeld_ = in.recover;
        // It may have got out by itself meanwhile.
        if (grounded >= 3 && length(centre_ - rescue_.from) > 150) rescue_ = {};
        else return goOnRescue(rescue_.each);
    }
    const float moving = length(velocity_);
    overFor_ = up().z < 0.45f && moving < 120 && grounded < 3 ? overFor_ + kStep : 0;
    if (length(centre_ - stuckAt_) > 45) stuckAt_ = centre_, stuckFor_ = 0, triedAhead_ = triedBack_ = false;
    else if (in.engine && (std::fabs(in.throttle) > 0.4f || in.boost)) {
        stuckFor_ += kStep;
        triedAhead_ |= in.throttle > 0.4f || in.boost, triedBack_ |= in.throttle < -0.4f;
    } else if (!in.engine) {
        stuckFor_ = 0;
    }
    // Between a post and a wall it may well move, and yet never get out.
    if (length(centre_ - pocketAt_) > 150) pocketAt_ = centre_, pocketFor_ = 0, turns_ = 0;
    else if (in.engine && std::fabs(in.throttle) > 0.4f) {
        pocketFor_ += kStep;
        if (const bool back = in.throttle < 0; back != wasBack_) wasBack_ = back, ++turns_;
    }
    const bool asked = in.recover && !recoverHeld_ && in.engine;
    recoverHeld_ = in.recover;
    // Inside of something, or over an edge with nothing to land on.
    // Not so a cave that it has driven into: rock has no underside, so its roof looks like the ground from below.
    TraceHit hit;
    offFor_ = grounded > 0 ? 0 : offFor_ + kStep;
    const bool under = buried(middle());
    if (!under) droveIn_ = grounded >= 3 || (droveIn_ && offFor_ < 0.2f);
    else if (offFor_ > 0.6f) droveIn_ = false;
    const bool gone = (under && !droveIn_) || (grounded == 0 && !ground_.trace(middle(), middle() - Vec3{0, 0, 1500}, hit));
    goneFor_ = gone ? goneFor_ + kStep : 0;
    if (asked || goneFor_ > 0.6f || (in.engine && overFor_ > 1.4f) || (stuckFor_ > 4 && triedAhead_ && triedBack_) || (pocketFor_ > 10 && turns_ >= 4)) {
        beginRescue();
        rescue_.each = asked ? kPlacesAsked : kPlacesEach;
        if (rescue_.on) goOnRescue(rescue_.each);
        return;
    }

    sinceSafe_ += kStep;
    if (sinceSafe_ > 0.5f && !gone && grounded == int(wheels_.size()) && up().z > 0.8f && scraping_ == 0 && in.engine) {
        bool flat = true;
        for (const Wheel& w : wheels_) flat &= w.normal.z > 0.75f && w.load > 0.2f;
        if (flat && (safe_.empty() || length(safe_.back().centre - centre_) > 60)) {
            safe_.push_back({centre_, rotation_});
            if (safe_.size() > 24) safe_.pop_front();
            sinceSafe_ = 0;
            const auto away = [&](const Safe& s) { return lengthSq(s.centre - centre_); };
            if (std::none_of(wide_.begin(), wide_.end(), [&](const Safe& s) { return away(s) < kWideApart * kWideApart; })) {
                wide_.push_back({centre_, rotation_});
                if (wide_.size() > kMostWide) wide_.erase(std::max_element(wide_.begin(), wide_.end(), [&](const Safe& a, const Safe& b) { return away(a) < away(b); }));
            }
        }
    }
}

void Vehicle::step(const DriveInput& in) {
    previousCentre_ = centre_, previousRotation_ = rotation_, previousSteer_ = steer_;
    for (Wheel& w : wheels_) w.previousTravel = w.travel, w.previousAngle = w.angle;

    // Boost: as long as the button is held and there is some; once empty it has to be pressed again.
    const bool wants = in.engine && in.boost && spec_.boostLevel > 0;
    if (!wants) boostSpent_ = false;
    const bool before = boosting_;
    boosting_ = wants && !boostSpent_ && (before ? boost_ > 0 : boost_ > 0.08f);
    if (boosting_) {
        boost_ = std::max(0.0f, boost_ - kStep / spec_.boostSeconds);
        sinceBoost_ = 0;
        if (!before) event(VehicleEvent::Type::BoostStarted, 0, centre_);
        if (boost_ <= 0) boostSpent_ = true, event(VehicleEvent::Type::BoostEmpty, 0, centre_);
    } else {
        if (before) event(VehicleEvent::Type::BoostEnded, 0, centre_);
        sinceBoost_ += kStep;
        if (sinceBoost_ > 1 && boost_ < 1) {
            boost_ = std::min(1.0f, boost_ + kStep / spec_.boostRefill);
            if (boost_ >= 1) event(VehicleEvent::Type::BoostFull, 0, centre_);
        }
    }

    // Parked and at rest there is nothing to work out.
    if (!in.engine && groundedWheels() >= 3 && lengthSq(velocity_) < 4 && lengthSq(spin_) < 0.0004f) {
        velocity_ = spin_ = {};
        throttle_ = scraping_ = 0;
        for (Wheel& w : wheels_) w.rate = w.slip = 0;
        return;
    }
    for (int i = 0; i < kSubsteps; ++i) substep(kStep / kSubsteps, in);
    watch(in);
    for (Wheel& w : wheels_)
        if (std::fabs(w.angle) > 1000) {
            const float turns = std::trunc(w.angle / (2 * kPi)) * 2 * kPi;
            w.angle -= turns, w.previousAngle -= turns;
        }
}

void Vehicle::shift(Vec3 by) {
    centre_ += by, stuckAt_ += by;
    for (Wheel& w : wheels_) w.contact += by;
}

bool Vehicle::canEnter(Vec3 feet) const { return up().z >= 0.3f && near(feet); }
bool Vehicle::canTurnOver(Vec3 feet) const { return up().z < 0.3f && near(feet); }

bool Vehicle::near(Vec3 feet) const {
    if (length(velocity_) > 150) return false;
    const Vec3 d = rotate(conjugate(rotation_), feet - pose().translation);
    const Vec3 c{clampf(d.x, spec_.box.min.x, spec_.box.max.x), clampf(d.y, spec_.box.min.y, spec_.box.max.y), clampf(d.z, 0, spec_.box.max.z)};
    return length(d - c) < 60;
}

bool Vehicle::findExit(const SolidQuery& solids, const Capsule& body, Vec3& feet) const {
    const float side = std::max(spec_.box.max.y, -spec_.box.min.y) + body.radius + 12;
    const float back = spec_.box.min.x - body.radius - 12, front = spec_.box.max.x + body.radius + 12;
    const Vec3 from = middle() + Vec3{0, 0, 10};
    const Quat flat = axisAngle({0, 0, 1}, yaw());
    const Vec3 places[] = {{0, side, 0}, {0, -side, 0}, {back, 0, 0}, {-30, side + 30, 0}, {-30, -side - 30, 0}, {front, 0, 0}, {back - 40, 0, 0}, {front + 40, 0, 0}};
    TraceHit hit;
    rage::Contact c;
    for (const Vec3& p : places) {
        const Vec3 over = from + rotate(flat, p);
        if (ground_.trace(from, over, hit, kContentsSolid | kContentsPlayerClip)) continue;
        if (!ground_.trace(over, over - Vec3{0, 0, 130}, hit, kContentsSolid | kContentsPlayerClip) || hit.normal.z < 0.7f) continue;
        for (const float lift : {1.0f, 6.0f, 14.0f}) {
            feet = hit.position + Vec3{0, 0, lift};
            if (!solids.deepest(body, feet, 0.5f, c)) return true;
        }
    }
    feet = toWorld({(spec_.box.min.x + spec_.box.max.x) * 0.5f, 0, spec_.box.max.z}) + Vec3{0, 0, 4};
    return !solids.deepest(body, feet, 0.5f, c);
}

}  // namespace rage::game
