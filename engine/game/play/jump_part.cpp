// The small drones of the Authority that hover over the wasteland where a hill makes a ramp (idProp_VehicleJump). Who
// drives into one breaks it, gets what its specialevent gives, and sees it from farther away while time goes slowly.
//
// Guesses: a drone is as large as its box, with the middle of the box where the drone is, and the vehicle a ball around
// its middle; how long the slow time lasts is meant for real time; none can be broken during a race.
#include <algorithm>
#include <cmath>
#include <set>

#include "engine/game/play/part.h"
#include "engine/game/race/race_part.h"

namespace rage::game {
namespace {

constexpr float kDt = 1.0f / kTicksPerSecond;
constexpr float kHeard = 2500;       // no farther than that
constexpr float kVehicle = 55;       // from its middle to its sides, about
constexpr float kMiddle = 40;        // and that above the ground
constexpr uint64_t kHumKey = 0x4a554d5000000000ull;
constexpr const char* kExplosion = "regime/scout/explode";

float smooth(float t) {
    t = clampf(t, 0, 1);
    return t * t * (3 - 2 * t);
}

struct JumpDrone {
    EntityId id = kNoEntity;
    std::string name, event, hum, sound;
    Vec3 home, half{50, 50, 75};
    Axis axis;
    float wide = 0, high = 0, seconds = 8;  // of its hovering
};

// What a cameratrigger says about such a view.
struct Look {
    Vec3 from{-500, 0, 300};  // of the vehicle: ahead, left, up
    float there = 2, going = 1, returning = 1;  // seconds: until it goes back, and of the ways
    float slow = 0.3f, slowFor = 4, wakes = 2;  // times the usual speed, for how long, and until it is as usual again
};

Look readLook(DeclLibrary& decls, const std::string& name) {
    Look out;
    const Field* d = name.empty() ? nullptr : decls.find("cameratrigger", name);
    const Field* all = d ? d->find("edit.triggers") : nullptr;
    if (!all) return out;
    if (const Field* f = all->find("item[0]")) {
        const Vec3 v = f->vector("movement.entityOffset", out.from);
        if (std::isfinite(lengthSq(v)) && lengthSq(v) < 4e6f) out.from = v;
        out.there = clampf(float(f->number("movement.timing.duration", 2)), 0, 10);
        out.going = clampf(float(f->number("movement.frameLerp.duration", 1)), 0, 10);
        out.slow = clampf(float(f->number("timeScale.scale", 0.3)), 0.1f, 1);
    }
    if (const Field* f = all->find("item[1]")) out.returning = clampf(float(f->number("movement.frameLerp.duration", 1)), 0, 10), out.slowFor = out.there + clampf(float(f->number("movement.timing.duration", 2)), 0, 10);
    if (const Field* f = all->find("item[2]")) out.wakes = clampf(float(f->number("timeScale.timing.duration", 2)), 0, 10);
    return out;
}

class JumpPart : public GamePart {
public:
    const char* name() const override { return "vehicle jumps"; }

    void begin(Game& g) override {
        drones_.clear(), time_ = -1;
        for (const Entity& e : g.world().entities()) {
            // One without an event is no more than the flag of a race.
            if (e.className != "idProp_VehicleJump" || e.fields.text("specialEvent").empty()) continue;
            if (broken_.count(e.name)) {
                g.world().setHidden(e.id, true);
                continue;
            }
            JumpDrone d;
            d.id = e.id, d.name = e.name, d.event = e.fields.text("specialEvent"), d.hum = e.fields.text("sound_spawn"), d.sound = e.fields.text("sound_pickup");
            d.home = e.origin, d.axis = e.axis;
            const Vec3 size = e.fields.vector("clipModelInfo.size", {100, 100, 150});
            for (int i = 0; i < 3; ++i) (&d.half.x)[i] = clampf((&size.x)[i] / 2, 10, 400);
            d.wide = clampf(float(e.fields.number("yScale")), 0, 200), d.high = clampf(float(e.fields.number("zScale")), 0, 200);
            d.seconds = clampf(float(e.fields.number("zLength", 8)), 1, 60);
            drones_.push_back(std::move(d));
        }
    }

    void step(Game& g, const GameInput&) override {
        look(g);
        const Vec3 me = g.driving() ? g.car()->vehicle.position() + Vec3{0, 0, kMiddle} : g.playerFeet();
        const double now = g.seconds();
        for (size_t i = 0; i < drones_.size(); ++i) {
            const JumpDrone& d = drones_[i];
            const Entity* e = g.world().get(d.id);
            if (!e || !e->present()) continue;
            // Slowly up and down, and a little to the sides; each at a time of its own.
            const float turn = float(std::fmod(now / double(d.seconds) + double(i) * 0.37, 1.0)) * 2 * kPi;
            const Vec3 at = d.home + d.axis.y * (d.wide * 0.25f * std::sin(turn * 2)) + Vec3{0, 0, -d.high * 0.5f * std::sin(turn)};
            const Vec3 to = me - at;
            if (lengthSq(to) > kHeard * kHeard * 16) continue;
            g.world().setTransform(d.id, at, d.axis);
            if (!d.hum.empty() && lengthSq(to) < kHeard * kHeard) g.hum(kHumKey + uint64_t(d.id), d.hum, at, 0, 0);
            if (!g.driving() || !g.playerAlive() || Race::of(g)) continue;
            const Vec3 local{dot(to, d.axis.x), dot(to, d.axis.y), dot(to, d.axis.z)};
            const Vec3 out{std::max(0.0f, std::fabs(local.x) - d.half.x), std::max(0.0f, std::fabs(local.y) - d.half.y), std::max(0.0f, std::fabs(local.z) - d.half.z)};
            if (lengthSq(out) > kVehicle * kVehicle) continue;
            const JumpDrone hit = d;
            drones_.erase(drones_.begin() + std::ptrdiff_t(i));
            take(g, hit, at);
            break;
        }
    }

    void camera(const Game& g, GameView& v, float ahead) const override {
        if (time_ < 0 || !g.driving()) return;
        const float t = time_ + ahead * kDt * look_.slow;
        const float share = t < look_.there ? smooth(look_.going > 0 ? t / look_.going : 1) : 1 - smooth(look_.returning > 0 ? (t - look_.there) / look_.returning : 1);
        if (share <= 0) return;
        const Vehicle& car = g.car()->vehicle;
        const Vec3 about = car.pose(ahead).translation + Vec3{0, 0, kMiddle}, forward = forwardFromAngles(yaw_, 0), left{-forward.y, forward.x, 0};
        Vec3 eye = lerp(v.eye, about + forward * look_.from.x + left * look_.from.y + Vec3{0, 0, look_.from.z}, share);
        TraceHit wall;
        if (car.ground().trace(about, eye, wall, kContentsSolid)) eye = lerp(about, eye, std::max(0.1f, wall.fraction - 0.06f));
        const Vec3 to = about - eye;
        const float yaw = std::atan2(to.y, to.x), pitch = std::atan2(to.z, length(Vec3{to.x, to.y, 0}));
        v.eye = eye;
        v.yaw += std::remainder(yaw - v.yaw, 2 * kPi) * share, v.pitch += (pitch - v.pitch) * share;
    }

    void state(StateIo& io) override {
        uint32_t n = uint32_t(broken_.size());
        io.io(n);
        if (n > 1000) return io.fail(), broken_.clear();
        std::vector<std::string> all(broken_.begin(), broken_.end());
        all.resize(n);
        for (std::string& s : all) io.io(s);
        if (io.reading()) broken_ = io.failed() ? std::set<std::string>() : std::set<std::string>(all.begin(), all.end());
    }

private:
    void take(Game& g, const JumpDrone& d, Vec3 at) {
        broken_.insert(d.name);
        g.world().setHidden(d.id, true);
        g.log("jumped into " + d.name);
        if (!d.sound.empty()) g.sound({SoundCue::Kind::Play, d.sound, {}, false, 0, {}, false});
        if (!g.burst(kExplosion, at)) g.glow(at, 260, {1, 0.5f, 0.15f, 0.9f}, 0.4f);
        g.flash(at, 220);
        for (int i = 0; i < 8; ++i) {
            const Vec3 way{g.looks(-1, 1), g.looks(-1, 1), g.looks(-0.2f, 1)};
            g.puff(at + way * 12, way * (i < 4 ? 150.0f : 60.0f), i < 4 ? 40 : 90, {0.12f, 0.11f, 0.1f, 0.7f}, g.looks(0.6f, 1.4f));
        }
        const Field* event = g.assets().decls->find("specialevent", d.event);
        if (event) event = event->find("edit");
        if (!event) return g.log("no such event: " + d.event);
        for (const Field* r : event->list("rewards")) {
            const std::string item = r->text("inventoryDecl");
            const int count = int(clampf(float(r->number("count", 1)), 1, 100));
            if (!item.empty()) g.give(item, count, lowerName(item) == "vehicle/vehiclejump");
        }
        g.message(g.assets().strings.get(event->text("eventHudText"), ""), "", 4);
        const std::vector<const Field*> cameras = event->list("cameras");
        const auto which = size_t(clampf(float(event->number("cameraIndex")), 0, 100));
        look_ = readLook(*g.assets().decls, which < cameras.size() ? cameras[which]->text("") : "");
        time_ = 0, yaw_ = g.car()->vehicle.yaw();
    }

    void look(Game& g) {
        if (time_ < 0) return;
        const float whole = std::max(look_.slowFor + look_.wakes, look_.there + look_.returning);
        if (!g.driving() || !g.playerAlive() || g.watching() || time_ >= whole) {
            time_ = -1;
            g.pace(1);
            return;
        }
        const float pace = time_ < look_.slowFor || look_.wakes <= 0 ? look_.slow : look_.slow + (1 - look_.slow) * smooth((time_ - look_.slowFor) / look_.wakes);
        g.pace(pace);
        time_ += kDt / pace;
    }

    std::vector<JumpDrone> drones_;
    std::set<std::string> broken_;
    Look look_;
    float time_ = -1;  // real seconds since the last one was hit; below 0: long ago
    float yaw_ = 0;   // of the vehicle then
};

}  // namespace

std::unique_ptr<GamePart> makeJumpPart() { return std::make_unique<JumpPart>(); }

}  // namespace rage::game
