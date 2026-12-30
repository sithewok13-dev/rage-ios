// What the base of the bomb cars has of its own, on top of world/entities_rcbase.h:
//
//   doors    models with joints, such as a blast door on its hinge; what one runs into hangs on the joints
//   stores   only the player's bomb car blows them up, and he gets to see it
//   cars     enemies' bomb cars: they wait, drive at the player and go off
//
// Guesses: how close a car wants to be, how long it warns, and how long one watches a store burn.
#include <algorithm>
#include <cmath>
#include <map>

#include "engine/game/play/gadget.h"
#include "engine/game/play/part.h"
#include "engine/game/world/entities_rcbase.h"

namespace rage::game {
namespace {

constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr float kWatch = 3.5f;       // seconds
constexpr float kLiftWide = 260;     // from its middle to its edge
constexpr float kGoOff = 95;         // units from the player's feet
constexpr float kGiveUp = 5;         // seconds that a car may get nowhere
constexpr float kBeep = 1.2f;        // seconds between two warnings
constexpr uint64_t kSoundBase = uint64_t(1) << 51;

float flat(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

const Field* editOf(DeclLibrary& decls, const char* type, const std::string& name) {
    const Field* d = name.empty() ? nullptr : decls.find(type, name);
    return d ? d->child("edit") : nullptr;
}

// The projectile whose blast a car has: its first weapon's ammunition.
std::string bombOf(DeclLibrary& decls, const std::string& vehicle) {
    const Field* car = decls.entityDef(vehicle);
    const std::vector<std::string> weapons = car ? car->names("edit.startingWeapons") : std::vector<std::string>();
    const Field* w = weapons.empty() ? nullptr : editOf(decls, "vehicleweapon", weapons[0]);
    const Field* ammo = w ? editOf(decls, "ammo", w->text("initialAmmoDecl")) : nullptr;
    return ammo ? ammo->text("projectileDecl") : std::string();
}

struct Door {
    struct Piece {
        size_t solid;
        int joint;
    };
    EntityId entity = kNoEntity;
    JointDoorLogic* logic = nullptr;
    const CharacterModel* model = nullptr;
    std::shared_ptr<const AnimClip> open, close;
    std::vector<Piece> pieces;
    std::vector<JointMatrix> joints;
    float posed = -1;
    bool closing = false;
};

class BombCar : public Target {
public:
    enum class Mode : uint8_t { Waiting, Going, Gone };
    BombCar(EntityId id, GameAssets::Car& what, const BcmModel& level) : id_(id), kind(what), spec(strong(what.spec)), ground(level), vehicle(spec, ground) {}
    static VehicleSpec strong(VehicleSpec s) { return s.acceleration *= 2.5f, s; }  // as the player's, see gadget_part.cpp

    EntityId id_;
    GameAssets::Car& kind;
    VehicleSpec spec;
    VehicleGround ground;
    Vehicle vehicle;
    Mode mode = Mode::Waiting;
    float health = 12, notice = 0, beep = 0, repath = 0, idle = 0;
    bool off = false;
    std::vector<Vec3> track;  // to be driven first
    size_t next = 0, corner = 1;
    NavPath path;
    std::string bomb, warning, engaged, trigger;

    EntityId entity() const override { return id_; }
    Vec3 middle() const override { return vehicle.middle(); }
    float radius() const override { return 24; }
    bool hitBy(Vec3 a, Vec3 b, float& fraction, Vec3& normal) const override {  // a ball is good enough for something so small
        const Vec3 d = b - a, m = a - middle();
        const float dd = dot(d, d), md = dot(m, d), c = dot(m, m) - 18 * 18;
        const float root = md * md - dd * c;
        if (dd < 1e-6f || root < 0) return false;
        const float t = c <= 0 ? 0 : (-md - std::sqrt(root)) / dd;
        if (t < 0 || t > 1) return false;
        fraction = t, normal = normalize(m + d * t, {0, 0, 1});
        return true;
    }
    bool electric() const override { return mode != Mode::Gone; }
    void struck(Game&, const Harm& harm, Vec3, Vec3, EntityId) override {
        if (mode != Mode::Gone && (health -= harm.damage) <= 0) off = true;
    }
};

class RcBasePart : public GamePart {
public:
    const char* name() const override { return "rcbase"; }

    void begin(Game& g) override {
        DeclLibrary& decls = *g.assets().decls;
        for (const char* item : {"vehicle/rcbombcontroller", "vehicle/rcbombcontroller_upgrade"})
            if (GadgetDef d; readGadget(decls, item, d) && !d.bomb.empty()) bombs_.push_back(lowerName(d.bomb));
        for (const Entity& e : g.world().entities()) {
            if (e.className == "idDoor_Animated") addDoor(g, e);
            if (e.className == "idVehicleAI") addCar(g, e);
            if (e.fields.text("scriptObject.type").compare(0, 19, "mover_roundElevator") == 0) addLift(g, e);
        }
        saved_.clear();
    }

    void step(Game& g, const GameInput&) override {
        if (watch_ > 0) watch_ -= kStep;
        for (Door& d : doors_) follow(g, d);
        for (const auto& c : cars_)
            if (watch_ <= 0) drive(g, *c);
    }

    void event(Game& g, const Event& e) override {
        if (e.type != Event::Type::Signal) return;
        if (e.text == "watch")
            if (const Entity* from = g.world().find(e.text2); from && g.playerAlive()) {
                eye_.eye = from->origin, eye_.yaw = std::atan2(from->axis.x.y, from->axis.x.x);
                eye_.pitch = std::asin(clampf(from->axis.x.z, -1, 1)), watch_ = kWatch;
            }
        // By itself, or by orders for several.
        const Entity* self = g.world().get(e.entity);
        if (self && (e.text == "vehicle ai" || e.text == "vehicle orders"))
            for (const auto& c : cars_)
                if (const Entity* car = g.world().get(c->id_); c->id_ == e.entity || (car && std::any_of(self->targets.begin(), self->targets.end(), [&](const std::string& t) { return sameName(t, car->name); }))) wake(g, *c);
    }

    const GameView* view(float) override { return watch_ > 0 ? &eye_ : nullptr; }

    void targets(Game& g, std::vector<Target*>& out) override {
        for (const auto& c : cars_)
            if (c->mode != BombCar::Mode::Gone && here(g, *c)) out.push_back(c.get());
    }

    void blast(Game& g, const ProjectileDef& def, Vec3 at, EntityId by) override {
        if (by == g.world().player() && std::find(bombs_.begin(), bombs_.end(), lowerName(def.name)) != bombs_.end())
            if (const int n = bombCarWentOff(g.world(), at, def.blastRadius * 0.5f, by)) g.log("the bomb car blew up " + std::to_string(n));
        if (def.blastRadius <= 0) return;
        for (const auto& c : cars_)  // one sets off the next
            if (by != g.world().player() && by != c->id_ && c->mode != BombCar::Mode::Gone && here(g, *c) && length(c->middle() - at) < def.blastRadius * 0.6f) c->off = true;
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        for (const Door& d : doors_) {
            const Entity* e = g.world().get(d.entity);
            if (!e || !e->present() || !d.model || d.model->mesh == kNone || d.joints.empty()) continue;
            skinningPalette(d.model->model.skeleton, d.joints, palette_);
            frame.pose(frame.add(d.model->mesh, placeOf(*e)), palette_.data(), palette_.size());
        }
        for (const auto& c : cars_)
            if (c->mode != BombCar::Mode::Gone && here(g, *c)) c->kind.model.draw(c->vehicle, ahead, false, frame);
    }

    void state(StateIo& io) override {
        uint8_t layout = 1;
        io.io(layout);
        if (layout != 1) return io.fail();
        // Written many times in one level: what is there now, and not all that ever was.
        std::vector<Saved> all;
        for (const auto& c : cars_) all.push_back({c->id_, c->mode, c->vehicle.position(), c->vehicle.yaw(), c->health, uint32_t(c->next)});
        uint32_t n = uint32_t(all.size());
        io.io(n);
        if (n > 256) return io.fail();
        all.resize(n);
        for (Saved& s : all) {
            io.io(s.entity), io.enumeration(s.mode, BombCar::Mode::Gone);
            io.io(s.at.x), io.io(s.at.y), io.io(s.at.z), io.io(s.yaw), io.io(s.health), io.io(s.next);
        }
        if (io.reading()) saved_ = std::move(all);
    }

private:
    // The script moves it from one place to the other; the way for the player leads over it.
    static void addLift(Game& g, const Entity& lift) {
        const Entity *low = g.world().find(lift.fields.text("scriptObject.downPos")), *high = g.world().find(lift.fields.text("scriptObject.upPos"));
        if (low && high) g.world().passages().push_back({low->origin, high->origin, kLiftWide, lift.id});
    }

    struct Saved {
        EntityId entity = kNoEntity;
        BombCar::Mode mode = BombCar::Mode::Waiting;
        Vec3 at;
        float yaw = 0, health = 12;
        uint32_t next = 0;
    };

    static Mat4 placeOf(const Entity& e) {
        Mat4 m = Mat4::translation(e.origin);
        m.m[0] = e.axis.x.x, m.m[1] = e.axis.x.y, m.m[2] = e.axis.x.z;
        m.m[4] = e.axis.y.x, m.m[5] = e.axis.y.y, m.m[6] = e.axis.y.z;
        m.m[8] = e.axis.z.x, m.m[9] = e.axis.z.y, m.m[10] = e.axis.z.z;
        return m;
    }

    // ---- Doors.
    void addDoor(Game& g, const Entity& e) {
        Door d;
        d.entity = e.id, d.logic = dynamic_cast<JointDoorLogic*>(e.logic.get());
        d.model = g.assets().model(e.fields.text("renderModelInfo.model"));
        if (!d.logic || !d.model) return;
        if (g.assets().anims) d.open = g.assets().anims(d.model->model.def, "open", 0), d.close = g.assets().anims(d.model->model.def, "close", 0);
        if (d.open) d.logic->setSeconds(d.open->seconds());
        for (const Field* p : e.fields.list("collisionParts")) {
            const int joint = d.model->model.skeleton.find(p->text("joint"));
            const std::shared_ptr<const SolidShape> shape = g.assets().shapes ? g.assets().shapes(p->text("clipModel")) : nullptr;
            if (joint >= 0 && shape) d.pieces.push_back({g.solids().addPiece(e.id, shape, p->boolean("isObstacle")), joint});
        }
        doors_.push_back(std::move(d));
        follow(g, doors_.back());
    }

    void follow(Game& g, Door& d) {
        const bool closing = d.logic->state() == DoorLogic::State::Closing;
        const float open = clampf(d.logic->angle(), 0, 1);
        if (open == d.posed && closing == d.closing) return;
        d.posed = open, d.closing = closing;
        const Skeleton& s = d.model->model.skeleton;
        Pose pose = s.bind;
        if (closing && d.close) d.close->sample((1 - open) * d.close->lastFrame(), s, pose);
        else if (d.open) d.open->sample(open * d.open->lastFrame(), s, pose);
        modelMatrices(s, pose, d.joints);
        const Entity& e = *g.world().get(d.entity);
        for (const Door::Piece& p : d.pieces) {
            const JointMatrix& m = d.joints[size_t(p.joint)];
            const Axis turned{e.axis.toWorld(normalize(transformVector(m, {1, 0, 0}))), e.axis.toWorld(normalize(transformVector(m, {0, 1, 0}))), e.axis.toWorld(normalize(transformVector(m, {0, 0, 1})))};
            g.solids().movePiece(p.solid, e.origin + e.axis.toWorld(transformPoint(m, {})), turned);
        }
    }

    // ---- Cars.
    static bool here(Game& g, const BombCar& c) {
        const Entity* e = g.world().get(c.id_);
        return e && e->present();
    }

    void addCar(Game& g, const Entity& e) {
        const std::string def = e.fields.text("setup.controlVehicle.vehicleDef");
        const auto kind = g.assets().bombCars.find(def);
        if (kind == g.assets().bombCars.end() || !g.assets().decls) return;
        auto c = std::make_unique<BombCar>(e.id, *kind->second, g.assets().solids.model());
        if (const Field* d = g.assets().decls->entityDef(def)) c->health = clampf(float(d->number("edit.health", 12)), 1, 10000);
        c->bomb = bombOf(*g.assets().decls, def);
        c->warning = e.fields.text("setup.engage.alertSound"), c->engaged = e.fields.text("setup.engage.trigger");
        c->trigger = e.fields.text("setup.death.trigger");
        if (e.fields.boolean("startActive"))
            for (const Field* w : e.fields.list("setup.engage.guard")) c->notice = std::max(c->notice, clampf(float(w->number("engageDist")), 0, 1e6f));
        if (const Entity* track = g.world().find(e.fields.text("setup.initialPath")))
            for (const Field* p : track->fields.list("controlPoints")) c->track.push_back({float(p->number("x")), float(p->number("y")), float(p->number("z"))});
        g.solids().near(e.origin, 500, c->ground.placed);
        c->vehicle.place(e.origin + Vec3{0, 0, 6}, std::atan2(e.axis.x.y, e.axis.x.x));
        // Mostly it stands somewhere along its track.
        float best = 1e9f;
        for (size_t i = 0; i + 1 < c->track.size(); ++i) {
            const Vec3 a = c->track[i], way = c->track[i + 1] - a;
            const float t = clampf(dot(e.origin - a, way) / std::max(dot(way, way), 1.0f), 0, 1), away = length(a + way * t - e.origin);
            if (away < best) best = away, c->next = i + 1;
        }
        for (const Saved& s : saved_)
            if (s.entity == e.id) {
                c->mode = s.mode, c->health = s.health, c->next = s.next;
                c->vehicle.place(s.at + Vec3{0, 0, 6}, s.yaw);
            }
        cars_.push_back(std::move(c));
    }

    static void wake(Game& g, BombCar& c) {
        if (c.mode != BombCar::Mode::Waiting) return;
        c.mode = BombCar::Mode::Going;
        g.log("a bomb car comes");
        if (!c.engaged.empty()) g.world().activateByName(c.engaged, g.world().player());
    }

    void drive(Game& g, BombCar& c) {
        if (c.mode == BombCar::Mode::Gone || !here(g, c)) return;
        const Vec3 at = c.vehicle.position(), player = g.playerFeet(), off = player - at;
        const bool sees = g.playerAlive() && g.solids().sees(c.middle() + Vec3{0, 0, 10}, player + Vec3{0, 0, 40});
        if (c.mode == BombCar::Mode::Waiting && c.notice > 0 && length(off) < c.notice && sees) wake(g, c);
        if (c.off || (c.mode == BombCar::Mode::Going && sees && length(off) < kGoOff)) return goOff(g, c);
        if (c.mode == BombCar::Mode::Waiting) return;

        if (c.beep -= kStep; c.beep <= 0 && length(off) < 1500) c.beep = kBeep, g.sound(c.warning, at, kSoundBase + uint64_t(c.id_));
        while (c.next < c.track.size() && flat(c.track[c.next] - at) < 60) ++c.next;
        Vec3 to = player;
        if (c.next < c.track.size()) {
            to = c.track[c.next];
        } else if (!g.assets().nav.empty()) {
            if ((c.repath -= kStep) <= 0) {
                thread_local NavScratch scratch;
                NavOptions options;
                options.obstacles = g.solids().obstacles().data(), options.obstacleCount = g.solids().obstacles().size();
                g.assets().nav.findPath(at, player, options, scratch, c.path);
                c.corner = 1, c.repath = g.random(0.4f, 0.6f);
            }
            while (c.corner < c.path.points.size() && flat(c.path.points[c.corner].position - at) < 40) ++c.corner;
            if (c.corner < c.path.points.size()) to = c.path.points[c.corner].position;
        }
        g.solids().near(at, 500, c.ground.placed);
        const float turn = std::remainder(std::atan2(to.y - at.y, to.x - at.x) - c.vehicle.yaw(), 2 * kPi);
        DriveInput d;
        d.engine = true;
        const bool behind = std::fabs(turn) > 2.2f && flat(to - at) < 260;  // no room to come about: back up
        d.throttle = behind ? -0.7f : std::fabs(turn) > 0.7f ? 0.45f : 1;
        d.steer = clampf(-turn * 1.8f, -1, 1) * (behind ? -1 : 1);
        c.vehicle.step(d);
        c.vehicle.takeEvents();
        c.idle = std::fabs(c.vehicle.speed()) < 20 ? c.idle + kStep : 0;
        if (c.idle > kGiveUp) c.off = true;
    }

    void goOff(Game& g, BombCar& c) {
        const Vec3 at = c.vehicle.middle();
        c.mode = BombCar::Mode::Gone;
        g.silence(kSoundBase + uint64_t(c.id_));
        g.log("a bomb car goes off");
        if (ProjectileDef bomb; readProjectile(*g.assets().decls, c.bomb, bomb)) g.explode(bomb, at, c.id_);
        if (!c.trigger.empty()) g.world().activateByName(c.trigger, g.world().player());
        g.world().remove(c.id_);
    }

    std::vector<std::string> bombs_;  // of the player's own cars
    std::vector<Door> doors_;
    std::vector<std::unique_ptr<BombCar>> cars_;
    std::vector<Saved> saved_;
    std::vector<JointMatrix> palette_;
    GameView eye_;
    float watch_ = 0;
};

}  // namespace

void wishRcBase(const std::string&, const Field& fields, DeclLibrary&, AssetWishes& out) { out.models.insert(lowerName(fields.text("renderModelInfo.model"))); }

std::unique_ptr<GamePart> makeRcBasePart() { return std::make_unique<RcBasePart>(); }

}  // namespace rage::game
