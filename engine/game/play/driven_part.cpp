// Vehicles that drive by the level's orders while a job has the player somewhere for itself alone (story/job_trip.h):
// those that come and go as he shoots from a stand. What their orders are is in opening/ride.h. Whoever is bound to one
// rides along, and what is bound to one as cover moves with it. They can be shot to pieces.
#include <algorithm>
#include <cmath>

#include "engine/game/opening/opening_classes.h"
#include "engine/game/opening/ride.h"
#include "engine/game/play/part.h"
#include "engine/game/play/target.h"
#include "engine/game/vehicle/vehicle_ai.h"
#include "engine/game/vehicle/vehicle_combat.h"

namespace rage::game {
namespace {

constexpr const char* kBlastSound = "object_event/explosion/vehicle_s1";
constexpr float kBlast = 90, kBlastRadius = 220, kBombRadius = 320;
constexpr float kRunsDown = 160;  // slower than this it only pushes
constexpr float kSmall = 60;      // health below which it is a toy with a bomb

Axis axisOf(Quat q) { return {rotate(q, {1, 0, 0}), rotate(q, {0, 1, 0}), rotate(q, {0, 0, 1})}; }

// The level's triggers notice those that come with a posted job.
class OrdersLogic : public EntityLogic {
    void spawn(World&, Entity& self) override {
        if (onlyPosted(self.layers) && !self.fields.text("setup.controlVehicle.vehicleEnt").empty()) self.actor = vehicleActor();
    }
    void activate(World& w, Entity& self, EntityId by) override { w.emit(Event::Type::Signal, self.id, by, "vehicle ai"); }
};

class Driven : public Target {
public:
    Driven(EntityId id, GameAssets::Car& what, const BcmModel& level) : id_(id), car(what, level) {}

    EntityId entity() const override { return id_; }
    Vec3 middle() const override { return car.vehicle.middle(); }
    float radius() const override { return 90; }
    bool hitBy(Vec3 a, Vec3 b, float& fraction, Vec3& normal) const override {
        if (!segmentHits(car.vehicle, a, b, fraction)) return false;
        normal = normalize(a - b, {0, 0, 1});
        return true;
    }
    void struck(Game& game, const Harm& harm, Vec3, Vec3, EntityId by) override {
        const Entity* e = game.world().get(id_);
        if (!harm.is(kHarmHealth) || (e && e->actor && e->actor->unhurt)) return;
        if (settlers && by == game.world().player()) return;  // nothing that he does hurts a friend
        if ((health -= harm.damage) <= 0 && !over) over = true, killer = by;
    }
    bool hostile() const override { return foe && ride && ride->active(); }

    EntityId id_, orders = kNoEntity;
    Game::Car car;
    std::unique_ptr<Ride> ride;
    float health = 1000;
    bool foe = false, settlers = false, bomb = false;
    bool there = false, over = false, wreck = false;
    EntityId killer = kNoEntity;
    std::string trigger;
};

class DrivenPart : public GamePart {
public:
    const char* name() const override { return "rides"; }
    void classes(World& w) override {
        w.registerClass("idVehicleAI", [] { return std::make_unique<OrdersLogic>(); });
    }

    void begin(Game& g) override {
        const GameAssets& a = g.assets();
        if (!g.story() || !g.story()->trip() || a.rideCars.empty()) return;
        World& world = g.world();
        std::vector<RoadNetwork::Road> roads = pathsForVehicles(world);
        roads_.build(std::move(roads));
        for (const auto& [name, kind] : a.rideCars) {
            const Entity* e = world.find(name);
            if (!e || !e->active || !kind) continue;
            auto d = std::make_unique<Driven>(e->id, *kind, a.solids.model());
            d->car.entity = e->id;
            d->health = clampf(float(e->fields.number("health", 1000)), 1, 1e6f);
            d->bomb = d->health < kSmall;
            d->car.vehicle.place(e->origin, std::atan2(e->axis.x.y, e->axis.x.x));
            cars_.push_back(std::move(d));
        }
        for (const Entity& e : world.entities()) {
            RideOrders orders;
            if (e.className != "idVehicleAI" || !e.active || !readRideOrders(e.fields, orders)) continue;
            for (const auto& d : cars_) {
                const Entity* own = world.get(d->id_);
                if (d->ride || !own || !sameName(own->name, orders.vehicle)) continue;
                d->orders = e.id, d->ride = std::make_unique<Ride>(orders, world, roads_);
                d->trigger = e.fields.text("setup.death.trigger");
                const std::string whose = e.fields.text("setup.faction.myFaction");
                d->foe = whose.find("bandit") != std::string::npos, d->settlers = whose.find("settlers") != std::string::npos;
            }
        }
        for (const Saved& was : std::exchange(saved_, {})) {
            Driven* const d = was.car == kNoEntity ? nullptr : of(was.car);
            if (!d || d->id_ != was.car) continue;
            d->health = was.health, d->wreck = was.wreck, d->over = was.wreck || was.health <= 0;
            if (isFinite(was.at) && std::isfinite(was.yaw)) d->car.vehicle.place(was.at, was.yaw), d->there = true;
            StateIo io(was.ride);
            if (d->ride && !was.ride.empty()) {
                d->ride->state(io);
                if (io.failed()) g.log("ride " + std::to_string(was.car) + ": not as it was saved");
            }
        }
        g.log("rides: " + std::to_string(cars_.size()));
    }

    void event(Game& g, const Event& e) override {
        if (cars_.empty()) return;
        Driven* const d = of(e.entity);
        if (!d) return;
        if (e.type == Event::Type::Teleported && e.entity == d->id_) {
            if (const Entity* self = g.world().get(e.entity); self && !moving_) d->car.vehicle.place(self->origin, std::atan2(self->axis.x.y, self->axis.x.x));
        }
        if (e.type != Event::Type::Signal || d->wreck) return;
        if (e.text == "vehicle ai" && e.entity == d->orders && d->ride) {
            // Some are out of sight until then, and nothing else shows them.
            if (!d->ride->active() && !d->ride->over()) g.world().setHidden(d->id_, false);
            d->ride->trigger();
        }
        else if (e.text == "script blast" && d->there && !unhurt(g, *d)) d->over = true, d->killer = kNoEntity;
    }

    void step(Game& g, const GameInput&) override {
        World& world = g.world();
        for (const auto& c : cars_) {
            Driven& d = *c;
            const Entity* e = world.get(d.id_);
            const bool there = e && e->present();
            if (there && !d.there) d.car.vehicle.place(e->origin, std::atan2(e->axis.x.y, e->axis.x.x));
            d.there = there;
            if (!there) continue;
            if (d.over && !d.wreck) blowUp(g, d);
            if (d.wreck || !d.ride || !d.ride->active()) {
                d.car.vehicle.step({});
            } else {
                RideHooks hooks;
                hooks.fire = [&](const std::string& name) { world.activateByName(name, d.orders); };
                hooks.playerDistance = [&] { return length(g.playerFeet() - d.car.vehicle.position()); };
                hooks.left = [&](bool removed) {
                    if (removed) world.setHidden(d.id_, true);
                };
                d.ride->step(d.car.vehicle, hooks, false);
                d.car.driven = true;
                runDown(g, d);
            }
            d.car.trail.step(d.car.vehicle);
            for (const VehicleEvent& v : d.car.vehicle.takeEvents())
                if (d.car.events.size() < 32) d.car.events.push_back(v);
            const RigidTransform at = d.car.vehicle.pose();
            moving_ = true;
            world.setTransform(d.id_, at.translation, axisOf(at.rotation));
            if (d.orders != kNoEntity) world.setTransform(d.orders, at.translation, axisOf(at.rotation));
            moving_ = false;
            if (const Vec3 p = d.car.vehicle.middle(); d.orders != kNoEntity && !d.wreck) world.passes(d.orders, {p - Vec3{40, 40, 40}, p + Vec3{40, 40, 40}});
        }
    }

    void targets(Game&, std::vector<Target*>& out) override {
        for (const auto& d : cars_)
            if (d->there && !d->wreck) out.push_back(d.get());
    }
    void vehicles(std::vector<Game::Car*>& out) override {
        for (const auto& d : cars_)
            if (d->there && !d->wreck && d->ride && d->ride->active()) out.push_back(&d->car);
    }
    void silent(std::vector<Game::Car*>& out) override {
        for (const auto& d : cars_)
            if (d->there && !(d->wreck && d->bomb) && !(!d->wreck && d->ride && d->ride->active())) out.push_back(&d->car);
    }
    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        const Vec3 eye = g.view().eye;
        for (const auto& d : cars_) {
            if (!d->there || (d->wreck && d->bomb)) continue;
            d->car.kind->model.draw(d->car.vehicle, ahead, d->ride && !d->wreck && !d->bomb, frame);
            if (g.assets().effects.glow != kNone) d->car.trail.draw(d->car.kind->model, d->car.vehicle, ahead, eye, g.assets().effects.glow, frame);
        }
    }

    void state(StateIo& io) override {
        uint8_t layout = 1;
        io.io(layout);
        if (layout != 1) return io.fail();
        // Written many times in one level: what is there now, and not all that ever was.
        std::vector<Saved> all;
        if (!io.reading())
            for (const auto& d : cars_) {
                // One that is about to blow up has nothing left, and does it after loading.
                Saved s{d->id_, d->car.vehicle.position(), d->car.vehicle.yaw(), d->over ? 0 : d->health, d->wreck, {}};
                StateIo ride;
                if (d->ride) d->ride->state(ride), s.ride = ride.bytes();
                all.push_back(std::move(s));
            }
        const size_t n = io.count(all.size(), 24);
        if (n > 256) return io.fail();
        all.resize(n);
        for (Saved& s : all) io.io(s.car), io.io(s.at), io.io(s.yaw), io.io(s.health), io.io(s.wreck), io.io(s.ride);
        if (io.reading()) saved_ = std::move(all);
    }

private:
    struct Saved {
        EntityId car = kNoEntity;
        Vec3 at;
        float yaw = 0, health = 0;
        bool wreck = false;
        std::vector<uint8_t> ride;
    };

    Driven* of(EntityId id) {
        for (const auto& d : cars_)
            if (d->id_ == id || (id != kNoEntity && d->orders == id)) return d.get();
        return nullptr;
    }

    static bool unhurt(Game& g, const Driven& d) {
        const Entity* e = g.world().get(d.id_);
        return e && e->actor && e->actor->unhurt;
    }

    void blowUp(Game& g, Driven& d) {
        World& world = g.world();
        d.wreck = true, d.car.driven = false;
        const Vec3 at = d.car.vehicle.middle();
        g.log("ride " + world.get(d.id_)->name + " blows up");
        g.flash(at, 420);
        d.car.vehicle.shove(at + d.car.vehicle.forward() * 25, {g.random(-60, 60), g.random(-60, 60), 330});
        // Whoever sits on it does not outlive it.
        std::vector<EntityId> riders;
        for (const Entity& e : world.entities())
            if (e.bindParent == d.id_ && e.present() && e.actor && !e.actor->dead) riders.push_back(e.id);
        for (const EntityId id : riders) world.damage(id, 1e4f, d.killer);
        ProjectileDef blast;
        blast.name = "ride", blast.breakSound = d.car.kind->spec.sounds.explode;
        if (blast.breakSound.empty()) blast.breakSound = kBlastSound;
        blast.blast = d.bomb ? 260 : kBlast, blast.blastRadius = d.bomb ? kBombRadius : kBlastRadius;
        g.explode(blast, at, d.id_);
        if (!d.trigger.empty()) world.activateByName(d.trigger, world.player());
    }

    // Nobody it meets stops it, but he keeps clear of his own.
    void runDown(Game& g, const Driven& d) {
        if (std::fabs(d.car.vehicle.speed()) < kRunsDown) return;
        const Entity* const driver = g.world().get(d.orders);
        const Field* const setup = driver ? driver->fields.child("setup") : nullptr;
        const Side side = setup ? Factions::sideOf(*setup) : Side{};
        const Vec3 p = d.car.vehicle.middle();
        for (const std::unique_ptr<Bandit>& b : g.bandits()) {
            const Entity* e = g.world().get(b->entity());
            if (!e || !e->present() || b->dead() || e->bindParent != kNoEntity || d.foe == !b->friendly()) continue;
            if (length(b->chest() - p) < 70 && !g.sides().factions().friends(side, g.sides().side(g.world(), e->id))) g.world().damage(b->entity(), 1e4f, d.id_);
        }
    }

    RoadNetwork roads_;
    std::vector<std::unique_ptr<Driven>> cars_;
    bool moving_ = false;
    std::vector<Saved> saved_;  // until begin()
};

}  // namespace

std::unique_ptr<GamePart> makeDrivenPart() { return std::make_unique<DrivenPart>(); }

}  // namespace rage::game
