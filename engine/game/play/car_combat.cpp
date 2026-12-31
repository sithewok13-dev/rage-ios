#include "engine/game/play/car_combat.h"

#include <algorithm>
#include <cfloat>

#include "engine/game/play/car_gadgets.h"
#include "engine/game/play/flight_trail.h"
#include "engine/game/play/projectile.h"
#include "engine/game/world/script_acts.h"
#include "engine/render/particles.h"

namespace rage::game {
namespace {

constexpr float kMostSmoke = 0.8f;    // of the picture by that of rockets, each pixel counted as often as it is drawn (guess, for phones)
constexpr float kDt = 1.0f / kTicksPerSecond;
constexpr uint64_t kGunSound = (1ull << 42) + (1ull << 40);

// Chosen by feel; the data has nothing for these.
constexpr float kAimHelp = 16 * kPi / 180, kRocketHelp = 28 * kPi / 180, kGunReach = 5200, kRocketReach = 9000;
constexpr float kPitchHelp = 14 * kPi / 180;               // his weapons go this much farther up and down than their decls say
constexpr float kNumberFrom = 6000;                        // so near an enemy's number is shown,
constexpr size_t kNumbers = 4;                             // of so many
constexpr float kWarnFrom = 6000;                          // so near a rocket is heard to follow
constexpr float kWarnRings = 0.32f;                        // seconds after the last one: a beep is that long, and none is cut
constexpr float kMissileTurn = 2.6f;                       // radians per second
constexpr float kMendAfter = 9, kMendRate = 0.035f;        // it recovers by itself: seconds without a hit; share per second
constexpr float kBumpFrom = 170, kBumpDamage = 0.32f;      // speed that does not hurt yet; damage for what is above
constexpr const char* kLostDrives = "own/lost_drives";  // a state of the campaign: how often he fell in the last drive
constexpr int kManyLostDrives = 3;
constexpr float kEasedHarm = 0.5f;
constexpr float kSpikeReach = 45, kSpikeLeast = 1, kSpikeMost = 3;  // inches; damage/vehicle/spikes
constexpr float kOnFoot = 0.25f;                           // factor on what guns of vehicles do to someone on foot
constexpr float kRunOver = 40;                             // the most that one does who drives into somebody on foot
constexpr float kFootHurt = 30, kFootPeace = 8;            // so much from vehicles at a time, on foot, and then seconds without
constexpr float kPeaceInCar = 4, kSoonAgain = 60;          // the longer the more often he fell in the same fight, as on foot
constexpr float kPeaceOnFoot = 12, kPeaceAfterBlast = 20;  // seconds after coming back, and after the player's charge went off
constexpr float kWreckFor = 25, kFarOff = 3500;
constexpr float kBombMass = 0.06f;
constexpr int kSpoils = 60;                                // rounds from the wreck of one that was armed
constexpr const char* kBlastSound = "weapon/vehicle/rocket/explode_01";  // of one that has none of its own
constexpr uint64_t kWarnSound = kGunSound + (1ull << 38);
constexpr const char* kUpgrades[] = {"weapons_machine_guns", "weapons_rocket_launchers"};
constexpr const char* kRepairs[] = {"vehicle/quickuse/health", "vehicle/quickuse/repairbot"};

float flat(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }
float yawOf(Vec3 v) { return std::atan2(v.y, v.x); }
Mat4 facing(Vec3 at, Vec3 eye, float size) {
    const Vec3 x = normalize(eye - at, {1, 0, 0}), y = normalize(cross(std::fabs(x.z) > 0.99f ? Vec3{1, 0, 0} : Vec3{0, 0, 1}, x)), z = cross(x, y);
    Mat4 m;
    for (int r = 0; r < 3; ++r) m.at(r, 0) = x[r], m.at(r, 1) = y[r] * size, m.at(r, 2) = z[r] * size, m.at(r, 3) = at[r];
    return m;
}
Mat4 matrixOf(const RigidTransform& t) { return toMat4(toMatrix(t)); }

// Says what happens to it to the part, which cannot be called from here.
class TellLogic : public EntityLogic {
public:
    explicit TellLogic(std::string what) : what_(std::move(what)) {}
    void activate(World& w, Entity& self, EntityId by) override { w.emit(Event::Type::Signal, self.id, by, what_); }

private:
    std::string what_;
};

// Weapons on a vehicle, by slot, and where they point.
struct Mounted {
    std::vector<VehicleWeaponDef> all;
    std::vector<int> slots;  // in order
    size_t chosen = 0;
    VehicleTrigger trigger;
    std::vector<VehicleTrigger> triggers;  // of all slots; that of the chosen one is `trigger`
    std::vector<const VehicleWeaponDef*> firing;  // those of the chosen slot
    float yaw = 0, pitch = 0;  // against the vehicle
    float spin = 0;
    uint64_t sound = 0;

    void set(std::vector<VehicleWeaponDef> weapons) {
        all = std::move(weapons), slots.clear();
        for (const VehicleWeaponDef& w : all)
            if (std::find(slots.begin(), slots.end(), w.slot) == slots.end()) slots.push_back(w.slot);
        std::sort(slots.begin(), slots.end());
        triggers.assign(slots.size(), {});
        for (size_t i = 0; i < slots.size(); ++i) triggers[i].reset(of(i));
        chosen = std::min(chosen, slots.empty() ? 0 : slots.size() - 1);
        firing = of(chosen), trigger = slots.empty() ? VehicleTrigger() : triggers[chosen];
    }
    std::vector<const VehicleWeaponDef*> of(size_t slot) const {
        std::vector<const VehicleWeaponDef*> out;
        for (const VehicleWeaponDef& w : all)
            if (slot < slots.size() && w.slot == slots[slot]) out.push_back(&w);
        return out;
    }
    // What has to reload is not ready any sooner for having been put away.
    void choose(size_t slot) {
        triggers[chosen] = trigger;
        chosen = slot, firing = of(slot), trigger = triggers[slot];
        trigger.rest(0);
    }
    void restOthers(float dt) {
        for (size_t i = 0; i < triggers.size(); ++i)
            if (i != chosen) triggers[i].rest(dt);
    }
    const VehicleWeaponDef* main() const { return firing.empty() ? nullptr : firing[0]; }
};

struct Missile {
    VehicleWeaponDef def;
    EntityId by = kNoEntity, target = kNoEntity;
    float scale = 1;  // of its damage
    Vec3 at, before, velocity;
    float flown = 0;
    uint64_t sound = 0;
    FlightTrail::Way way;
    bool follows = false;  // the player
};

struct Puff {
    Vec3 at, drift;
    float age = 0, life = 1, size = 40;
    Vec3 colour;
};

// A piece of armour that has come off.
struct Scrap {
    uint32_t mesh;
    Vec3 at, before, velocity;
    Vec3 axis;
    float turn = 0, age = 0;
};

class CarCombatPart : public CarCombat {
public:
    const char* name() const override { return "vehicles"; }

    void classes(World& w) override {
        w.registerClass("idVehicleAI", [] { return std::make_unique<TellLogic>("vehicle ai"); });
        w.registerClass("idTarget_VehicleAi", [] { return std::make_unique<TellLogic>("vehicle orders"); });
        w.registerClass("idTarget_UpdateVehicleKey", [] { return std::make_unique<TellLogic>("vehicle upgrade"); });
        w.registerClass("idTarget_DynamicVehicleAiController", [] { return std::make_unique<TellLogic>(""); });
    }

    void begin(Game& g) override {
        std::vector<RoadNetwork::Road> roads = g.assets().roads.roads();
        roads.erase(std::remove_if(roads.begin(), roads.end(), [](const RoadNetwork::Road& r) { return r.onFoot; }), roads.end());
        if (!g.assets().foes.empty())
            for (RoadNetwork::Road& r : pathsForVehicles(g.world())) roads.push_back(std::move(r));
        roads_.build(std::move(roads));
        find(g);
        // The vehicle is the same wherever he comes with it, and mends on the way as it does here. Earlier versions kept that with each level.
        story_ = g.story() && !g.story()->visiting() ? g.story() : nullptr;
        if (story_)
            if (const auto it = story_->extras().find(kWithHim); it != story_->extras().end()) {
                StateIo io(it->second);
                std::string kind;
                float share = 0;
                double when = 0;
                uint32_t slot = 0;
                io.io(kind), io.io(share), io.io(when), io.io(slot);
                if (!io.failed() && std::isfinite(share) && std::isfinite(when)) {
                    savedKind_ = kind, savedHealth_ = 0, guns_.chosen = slot;
                    savedShare_ = share > 0 ? clampf(share + kMendRate * float(clampf(float(story_->playSeconds() - when) - kMendAfter, 0, 3600)), 0, 1) : 0;
                }
            }
        if (!g.world().resumed()) under_.clear();  // of a level that he has left since
        if (Story* s = g.story(); s && s->gameState(kLostDrives) > 0 && !hunt()) s->setGameState(kLostDrives, 0);  // he got through
        if (!g.assets().foes.empty()) g.log("vehicles: " + std::to_string(g.assets().foes.size()) + " kinds, " + std::to_string(riders_.size()) + " about, " + std::to_string(roads_.roads().size()) + " roads");
    }

    void event(Game& g, const Event& e) override {
        if (e.type == Event::Type::Spawned || e.type == Event::Type::LayerOn) search_ = true;
        if (e.type == Event::Type::Died && e.entity == g.world().player() && g.story() && riderOf(e.other) && hunt())
            g.story()->setGameState(kLostDrives, std::min(g.story()->gameState(kLostDrives) + 1, 1000));
        if (e.type != Event::Type::Signal) return;
        const Entity* self = g.world().get(e.entity);
        if (!self) return;
        if (e.text == kChargeLaid) {
            // Whoever has just blown up a barricade may look at it.
            spared_ = std::max(spared_, e.value + kPeaceAfterBlast);
        } else if (e.text == "vehicle ai") {
            if (Rider* r = riderOf(e.entity); r && r->state == Foe::State::Waiting) r->wait = std::min(r->wait, 0.0f), r->asked = true;
        } else if (e.text == "vehicle orders") {
            const bool come = self->fields.text("state") != "DYNJOB_ENEMY_GONE";
            for (const std::string& t : self->targets)
                for (Squad& s : squads_)
                    if (const Entity* c = g.world().get(s.entity); c && sameName(c->name, t) && s.active != come) s.active = come, s.wait = 0, g.log(std::string(come ? "vehicles come: " : "vehicles leave: ") + c->name);
        } else if (e.text == "vehicle upgrade") {
            const std::string key = self->fields.text("keyDecl");
            if (!key.empty() && g.inventory().count(lowerName(key)) == 0) g.give(key);
            for (const std::string& u : self->fields.names("upgradeDecls"))
                if (g.inventory().count(lowerName(u)) == 0) g.give(u);
        }
    }

    void step(Game& g, const GameInput& in) override {
        ++ticks_, guarded_ = std::max(0.0f, guarded_ - kDt);
        if (search_) search_ = false, find(g);
        if (!under_.empty()) goOn(g);
        ease(g);
        solids_ = &g.solids();
        own(g, in);
        for (Squad& s : squads_) command(g, s);
        for (const std::unique_ptr<Rider>& r : riders_) ride(g, *r);
        for (size_t i = 0; i < racers_.size(); ++i) duel(g, i);
        meet(g);
        trails_.step(kDt);
        for (size_t i = 0; i < missiles_.size();) {
            if (fly(g, missiles_[i])) ++i;
            else g.silence(missiles_[i].sound), missiles_.erase(missiles_.begin() + std::ptrdiff_t(i));
        }
        warn(g);
        for (Puff& p : puffs_) p.age += kDt, p.at += p.drift * kDt, p.drift = p.drift * 0.98f;
        puffs_.erase(std::remove_if(puffs_.begin(), puffs_.end(), [](const Puff& p) { return p.age >= p.life; }), puffs_.end());
        for (Scrap& s : scraps_) {
            s.before = s.at, s.age += kDt, s.turn += 7 * kDt;
            s.velocity.z -= 1066 * kDt;
            TraceHit hit;
            const Vec3 to = s.at + s.velocity * kDt;
            if (solids_->trace(s.at, to, kContentsSolid, hit)) {
                s.velocity = (s.velocity - hit.normal * (1.4f * dot(s.velocity, hit.normal))) * 0.6f, s.at = hit.position + hit.normal;
                if (lengthSq(s.velocity) < 60 * 60) s.velocity = {}, s.turn -= 7 * kDt;
            } else {
                s.at = to;
            }
        }
        scraps_.erase(std::remove_if(scraps_.begin(), scraps_.end(), [](const Scrap& s) { return s.age > 8; }), scraps_.end());
    }

    // ---- What Game asks.

    float onWay(Vec3 a, Vec3 b) override {
        float first = 2;
        struck_ = nullptr, struckRacer_ = -1;
        for (const std::unique_ptr<Rider>& r : riders_)
            if (float along; r->solid() && segmentHits(r->car.vehicle, a, b, along) && along < first) first = along, struck_ = r.get();
        for (size_t i = 0; i < racers_.size(); ++i)
            if (float along; segmentHits(racers_[i].car->vehicle, a, b, along) && along < first) first = along, struck_ = nullptr, struckRacer_ = int(i);
        return first;
    }
    bool hasVehicles() const override { return true; }
    void struck(Game& g, Vec3 at, Vec3 direction, float damage, EntityId by) override {
        if (struckRacer_ >= 0) spark(g, at, direction), hurtRacer(g, size_t(struckRacer_), at, damage, by);
        if (!struck_) return;
        spark(g, at, direction);
        hurt(g, *struck_, at, damage, by);
    }
    void blast(Game& g, const ProjectileDef& def, Vec3 at, EntityId by) override {
        for (size_t i = 0; i < racers_.size(); ++i) {
            Vehicle& v = racers_[i].car->vehicle;
            const float d = distanceTo(v, at) / def.blastRadius;
            if (racers_[i].entity == by || d >= 1 || !g.solids().sees(at + Vec3{0, 0, 10}, v.middle())) continue;
            const float share = 1 - 0.85f * d;
            v.shove(v.middle(), normalize(v.middle() - at, {0, 0, 1}) * (90 * share) + Vec3{0, 0, 50 * share});
            hurtRacer(g, i, at, def.blast * share, by, true);
        }
        for (const std::unique_ptr<Rider>& r : riders_) {
            if (!r->solid() || r->entity == by) continue;
            const float d = distanceTo(r->car.vehicle, at) / def.blastRadius;
            if (d >= 1 || !g.solids().sees(at + Vec3{0, 0, 10}, r->car.vehicle.middle())) continue;
            const float share = 1 - 0.85f * d;
            r->car.vehicle.shove(r->car.vehicle.middle(), normalize(r->car.vehicle.middle() - at, {0, 0, 1}) * (90 * share) + Vec3{0, 0, 50 * share});
            hurt(g, *r, at, def.blast * share, by, true);
        }
    }
    void marks(Game&, std::vector<Game::Mark>& out) override {
        for (const std::unique_ptr<Rider>& r : riders_)
            if (r->state == Foe::State::Driving) out.push_back({r->entity, r->car.vehicle.middle(), r->car.vehicle.velocity(), true});
        for (const Driver& d : racers_)
            if (!d.out) out.push_back({d.entity, d.car->vehicle.middle(), d.car->vehicle.velocity(), true});
    }
    void fire(Game& g, const VehicleWeaponDef& gun, Vec3 from, Vec3 way) override { bullet(g, gun, from, way, g.world().player(), 1, true); }
    void fling(Game& g, Vec3 at, float radius, float speed, float damage, EntityId by) override {
        const EntityId who = by == kNoEntity ? g.world().player() : by;
        const auto toss = [&](Vehicle& v, float d) {
            const Vec3 away = normalize(Vec3{v.middle().x - at.x, v.middle().y - at.y, 0}, {1, 0, 0});
            // Below its middle and to one side, so that it turns over.
            v.shove(v.middle() + v.forward() * 20 - Vec3{0, 0, 10}, (away * 0.7f + Vec3{0, 0, 1}) * (speed * (1 - 0.5f * d)));
        };
        for (size_t i = 0; i < racers_.size() && !held_; ++i) {
            Vehicle& v = racers_[i].car->vehicle;
            const float d = distanceTo(v, at) / std::max(1.0f, radius);
            if (racers_[i].entity == who || racers_[i].out || racers_[i].guarded > 0 || d >= 1) continue;
            toss(v, d);
            hurtRacer(g, i, v.middle(), damage * (1 - 0.5f * d), who, true);
        }
        if (who != g.world().player() && g.car() && !out_ && !held_ && guarded_ <= 0)
            if (const float d = distanceTo(g.car()->vehicle, at) / std::max(1.0f, radius); d < 1) toss(g.car()->vehicle, d);
        for (const std::unique_ptr<Rider>& r : riders_) {
            const float d = r->solid() ? distanceTo(r->car.vehicle, at) / std::max(1.0f, radius) : 1;
            if (d >= 1) continue;
            Vehicle& v = r->car.vehicle;
            toss(v, d);
            hurt(g, *r, v.middle(), damage * (1 - 0.5f * d), who, true);
        }
    }
    bool shield(Game& g, float amount, Vec3 from, EntityId by) override {
        const Game::Car* car = g.car();
        if (racing_ && (out_ || held_)) return true;
        if (!car || hull_.maxHealth <= 0 || hull_.wrecked()) return false;
        const Vehicle& v = car->vehicle;
        // Where it comes in.
        float along = 0;
        const Vec3 at = segmentHits(v, from, v.middle(), along) ? lerp(from, v.middle(), along) : v.middle();
        std::vector<VehicleHull::Piece> lost;
        hull_.hit(toLocal(v, at), amount * toughness_, &lost);
        shed(g, v, lost), sinceHurt_ = 0;
        if (g.looks(0, 1) < 0.35f) spark(g, at, normalize(v.middle() - from));
        if (hull_.wrecked()) {
            g.log("the player's vehicle is a wreck");
            burst(g, v);
            if (racing_) out_ = true, target_ = kNoEntity, wrecked_.push_back({0, racerOf(by)});
            else g.world().damage(g.world().player(), 1e6f, by);
        }
        return true;
    }
    void hud(const Game& g, HudState& h) override {
        if (!g.driving() || !const_cast<Game&>(g).car()) return;
        h.vehicleHealth = hull_.health + hull_.armour(), h.vehicleMaxHealth = hull_.maxHealth + hull_.fullArmour();
        if (racing_) h.repairs = arms_.repairs;
        else for (const char* r : kRepairs) h.repairs += g.inventory().count(r);
        if (!racing_) numbers(g, h);
        const VehicleWeaponDef* w = guns_.main();
        if (!w) return;
        h.vehicleWeapons = int(guns_.slots.size());
        h.vehicleWeapon = w->displayName.empty() ? "" : g.assets().strings.get(w->displayName);
        if (h.vehicleWeapon.empty()) h.vehicleWeapon = w->missile ? "Rockets" : "Machine guns";
        h.vehicleAmmo = racing_ ? arms_.rounds : g.inventory().count(w->ammo);
        h.vehicleReloading = guns_.trigger.reloadLeft() > 0;
        h.vehicleLock = !w->missile || target_ == kNoEntity ? 0 : w->lockSeconds > 0 ? clampf(lock_ / w->lockSeconds, 0, 1) : 1;
    }
    // How dangerous those are who are after him, over their roofs.
    void numbers(const Game& g, HudState& h) const {
        const GameView v = g.view();
        std::vector<std::pair<float, const Rider*>> near;
        for (const std::unique_ptr<Rider>& r : riders_)
            if (const float d = length(r->car.vehicle.position() - v.eye); r->state == Foe::State::Driving && r->fights() && r->unseen < 1 && r->brain.orders().rating > 0 && d < kNumberFrom) near.emplace_back(d, r.get());
        std::sort(near.begin(), near.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (size_t i = 0; i < near.size() && i < kNumbers; ++i) {
            const Vec3 d = near[i].second->car.vehicle.middle() + Vec3{0, 0, 70} - v.eye;
            const float yaw = std::remainder(std::atan2(d.y, d.x) - v.yaw, 2 * kPi);
            const float pitch = std::atan2(d.z, length(Vec3{d.x, d.y, 0})) - v.pitch;
            if (std::fabs(yaw) < 1.2f && std::fabs(pitch) < 1.2f) h.rivals.push_back({yaw, pitch, near[i].second->brain.orders().rating});
        }
    }
    bool fighting() override {
        // One that circles outside while the player sits indoors must not keep him from saving for good.
        return !missiles_.empty() || std::any_of(riders_.begin(), riders_.end(), [&](const auto& r) { return r->fights() && r->unseen < 8 && lengthSq(r->car.vehicle.position() - player_) < 7000.0f * 7000; });
    }
    void vehicles(std::vector<Game::Car*>& out) override {
        for (const std::unique_ptr<Rider>& r : riders_)
            if (r->solid()) out.push_back(&r->car);
    }

    // ---- Races.
    void race(Game& g, const RaceArms& arms, const std::vector<Racer>& rivals) override {
        for (const Missile& m : missiles_) g.silence(m.sound);
        missiles_.clear(), trails_.clear(), racers_.clear(), wrecked_.clear();
        racing_ = held_ = true, out_ = false, arms_ = arms, full_ = arms.rounds, armed_ = "?";
        hull_.repair(), kind_ = nullptr, savedHealth_ = savedShare_ = 0;
        DeclLibrary& decls = *g.assets().decls;
        racers_.reserve(rivals.size());
        for (const Racer& r : rivals) {
            Driver d;
            d.entity = r.entity, d.name = r.name, d.car = r.car, d.rounds = arms.rivalRounds;
            d.hull = d.fresh = readHull(decls, r.car->kind->spec, r.car->kind->model.body().def, r.car->kind->model.body().skeleton);
            std::vector<VehicleWeaponDef> guns;
            VehicleWeaponDef w;
            for (const std::string& n : arms.rivalWeapons)
                if (readVehicleWeapon(decls, n, w)) guns.push_back(w);
            d.guns.set(std::move(guns));
            d.guns.sound = kGunSound + 1 + uint64_t(r.entity);
            d.pause = g.random(1, 5);
            racers_.push_back(std::move(d));
        }
    }
    void hold(bool fire) override { held_ = fire; }
    std::vector<Racer> racers() const override {
        std::vector<Racer> out;
        for (const Driver& d : racers_) out.push_back({d.entity, d.name, d.car});
        return out;
    }
    float health(size_t racer) const override {
        const VehicleHull* h = racer == 0 ? &hull_ : racer <= racers_.size() ? &racers_[racer - 1].hull : nullptr;
        return h ? clampf(h->health / std::max(1.0f, h->maxHealth), 0, 1) : 0;
    }
    void guard(size_t racer, float seconds) override {
        if (racer == 0) guarded_ = seconds;
        else if (racer <= racers_.size()) racers_[racer - 1].guarded = seconds;
    }
    bool wrecked(size_t racer) const override { return racer == 0 ? out_ : racer <= racers_.size() && racers_[racer - 1].out; }
    void whole(size_t racer) override {
        if (racer == 0) hull_.repair(), out_ = false, kind_ = nullptr, spared_ = 3, arms_.rounds = std::max(arms_.rounds, full_ / 2);
        else if (racer <= racers_.size()) racers_[racer - 1].hull = racers_[racer - 1].fresh, racers_[racer - 1].car->vehicle.setLost({}), racers_[racer - 1].out = false, racers_[racer - 1].rounds = std::max(racers_[racer - 1].rounds, arms_.rivalRounds / 2);
    }
    void reload(size_t racer, const std::string& ammo, int rounds) override {
        if (racer > racers_.size() || (!ammo.empty() && !sameName(ammo, arms_.ammo))) return;
        (racer == 0 ? arms_.rounds : racers_[racer - 1].rounds) += rounds;
    }
    std::vector<Wrecked> takeWrecked() override { return std::exchange(wrecked_, {}); }

    // ---- For tools.
    std::vector<Foe> foes() const override {
        std::vector<Foe> out;
        for (const std::unique_ptr<Rider>& r : riders_) {
            const VehicleAttack* a = r->brain.attack();
            out.push_back({r->name, r->state, r->brain.state(), a ? a->name : "", r->hull.health, r->solid() ? r->car.vehicle.position() : r->home});
        }
        return out;
    }
    const VehicleHull& hull() const override { return hull_; }
    bool start(Game& g, const std::string& foe) override {
        for (const std::unique_ptr<Rider>& r : riders_)
            if (sameName(r->name, foe)) return appear(g, *r, r->home, r->homeYaw), true;
        return false;
    }

    void send(const std::string& foe, Vec3 to) override {
        for (const std::unique_ptr<Rider>& r : riders_)
            if (sameName(r->name, foe)) r->brain.send(to);
    }

    void renew() override {
        hull_.repair(), missiles_.clear(), trails_.clear();
        for (const std::unique_ptr<Rider>& r : riders_) r->brain.calm();
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        const uint32_t glow = g.assets().effects.glow;
        const Vec3 eye = g.view().eye;
        const auto near = [&](Vec3 p, float d) { return lengthSq(p - eye) < d * d; };
        if (const Game::Car* car = g.car()) gear(g, car->kind->model, car->vehicle, hull_, guns_, ahead, frame);
        for (const std::unique_ptr<Rider>& r : riders_) {
            if (!r->solid() || !near(r->car.vehicle.position(), 16000)) continue;
            const bool wreck = r->state == Foe::State::Wreck;
            const Vec4 tint = wreck ? Vec4{0.1f, 0.09f, 0.08f, 1} : Vec4{1, 1, 1, 1};
            r->car.kind->model.draw(r->car.vehicle, ahead, !wreck, frame, tint);
            if (near(r->car.vehicle.position(), 7000)) gear(g, r->car.kind->model, r->car.vehicle, r->hull, r->guns, ahead, frame, tint);
            if (glow != kNone && near(r->car.vehicle.position(), 9000)) r->car.trail.draw(r->car.kind->model, r->car.vehicle, ahead, eye, glow, frame);
        }
        for (const Driver& d : racers_)
            if (near(d.car->vehicle.position(), 7000)) gear(g, d.car->kind->model, d.car->vehicle, d.hull, d.guns, ahead, frame, d.out ? Vec4{0.1f, 0.09f, 0.08f, 1} : Vec4{1, 1, 1, 1});
        for (const Missile& m : missiles_) {
            const auto it = g.assets().props.find(lowerName(m.def.missileModel));
            const Vec3 at = lerp(m.before, m.at, ahead);
            if (it != g.assets().props.end() && it->second != kNone) {
                const Axis a = Axis::fromAngles(-std::atan2(m.velocity.z, flat(m.velocity)) * 180 / kPi, yawOf(m.velocity) * 180 / kPi, 0);
                Mat4 t;
                for (int r = 0; r < 3; ++r) t.at(r, 0) = a.x[r], t.at(r, 1) = a.y[r], t.at(r, 2) = a.z[r], t.at(r, 3) = at[r];
                frame.add(it->second, t);
            }
            if (trails_.knows(g.assets().effectDecls, g.assets().particles, m.def.missileFx)) trails_.draw(m.def.missileFx, m.way, at, m.velocity, ahead * kDt, frame, g.sun());
            else if (glow != kNone) frame.add(glow, facing(at - normalize(m.velocity) * 18, eye, 34)).tint = {1, 0.7f, 0.35f, 1};
        }
        const size_t before = frame.sprites.size();
        trails_.drawSmoke(eye, ahead * kDt, frame, g.sun());
        limitCover(frame.sprites, before, eye, forwardFromAngles(g.view().yaw, g.view().pitch), g.view().fovY, kMostSmoke);
        for (const Scrap& s : scraps_) {
            const Quat q = axisAngle(s.axis, s.turn);
            frame.add(s.mesh, matrixOf({q, lerp(s.before, s.at, ahead)}));
        }
        if (glow == kNone) return;
        for (const Puff& p : puffs_) {
            const float t = p.age / p.life;
            const float close = clampf((length(p.at - eye) - 50) / 120, 0, 1);
            frame.add(glow, facing(p.at, eye, p.size * (0.5f + 1.2f * t))).tint = {p.colour.x, p.colour.y, p.colour.z, 0.6f * (1 - t) * close};
        }
        // What the next rocket goes for, or the guns.
        if (g.driving() && target_ != kNoEntity && guns_.main()) {
            const bool ready = guns_.main()->missile && lock_ >= guns_.main()->lockSeconds;
            const Vec3 at = targetAt_ + Vec3{0, 0, 62};
            frame.add(glow, facing(at, eye, clampf(length(at - eye) * 0.016f, 9, 90))).tint = ready ? Vec4{1, 0.08f, 0.05f, 0.95f} : Vec4{1, 0.75f, 0.2f, 0.75f};
        }
    }

    void state(StateIo& io) override {
        uint8_t layout = 2;
        io.io(layout);
        if (layout != 1 && layout != 2) return io.fail();
        // The player's vehicle. One that comes back from elsewhere had time to be repaired; see begin.
        std::string kind = kind_ ? kind_->key : savedKind_;
        float health = kind_ ? hull_.health : savedHealth_;
        uint32_t slot = uint32_t(guns_.chosen);
        io.io(kind), io.io(health), io.io(slot);
        std::map<std::string, Past> past = past_;
        if (!io.reading()) {
            for (const std::unique_ptr<Rider>& r : riders_) past[r->name] = {uint8_t(r->state == Foe::State::Wreck || r->state == Foe::State::Gone), r->again};
            for (const Squad& s : squads_) past[s.name] = {uint8_t(s.active), s.killed};
        }
        uint32_t n = uint32_t(past.size());
        io.io(n);
        if (n > 2000) return io.fail();
        if (io.reading()) {
            past.clear();
            for (uint32_t i = 0; i < n && !io.failed(); ++i) {
                std::string who;
                Past p;
                io.io(who), io.io(p.over), io.io(p.count);
                past[who] = p;
            }
        } else {
            for (auto& [who, p] : past) {
                std::string text = who;
                io.io(text), io.io(p.over), io.io(p.count);
            }
        }
        if (!io.reading() && story_ && kind_) {
            StateIo own;
            float share = hull_.health / std::max(1.0f, hull_.maxHealth);
            double when = story_->playSeconds();
            own.io(kind), own.io(share), own.io(when), own.io(slot);
            story_->extras()[kWithHim] = std::move(own.bytes());
        }
        std::map<std::string, Under> under;
        if (!io.reading()) {
            // Until the first step nobody has gone on yet.
            under = under_;
            if (under.empty())
                for (const std::unique_ptr<Rider>& r : riders_)
                    if (under.size() < kMostUnder && (r->state == Foe::State::Driving || r->state == Foe::State::Waiting)) under[r->name] = underWay(*r);
        }
        if (layout > 1) {
            io.map(under, [&](Under& u) { u.io(io); });
            if (under.size() > kMostUnder) return io.fail();
        }
        if (io.reading() && !io.failed()) under_ = std::move(under);
        if (io.failed() || !io.reading()) return;
        past_ = std::move(past), savedKind_ = kind, savedHealth_ = std::isfinite(health) ? health : 0, guns_.chosen = slot;
    }

private:
    struct Rider {
        Rider(GameAssets::Car& kind, const BcmModel& level, VehicleBrain b) : car(kind, level), brain(std::move(b)) {}
        EntityId entity = kNoEntity;
        std::string name;
        Game::Car car;
        VehicleBrain brain;
        VehicleHull hull;
        Mounted guns;
        std::vector<KillReward> rewards;
        struct Spot {
            Vec3 at;
            float engage, disengage;
        };
        std::vector<Spot> guards;
        Vec3 home;
        float homeYaw = 0;
        Vec3 from;  // where it came
        float fromYaw = 0;
        bool came = false;  // not known of one that a save brought back
        Foe::State state = Foe::State::Waiting;
        float wait = 0;        // until it appears
        bool asked = false;    // something wants it here
        bool followed = false;  // the next one knows that it is its turn
        bool led = false;      // by a controller
        int again = 0;         // how often it still comes back
        bool fell = false;     // it was a wreck before
        float since = 0;       // it became a wreck
        bool clear = false;
        float pause = 1, burst = 0, smoke = 0, sinceBump = 9, alert = 0;
        float unseen = 0;  // seconds since it could see the player
        bool solid() const { return state == Foe::State::Driving || state == Foe::State::Wreck; }
        bool fights() const { return state == Foe::State::Driving && brain.state() == VehicleBrain::State::Attack; }
    };
    // Somebody else in a race. Whoever runs it drives for them.
    struct Driver {
        EntityId entity = kNoEntity, target = kNoEntity;
        std::string name;
        Game::Car* car = nullptr;
        VehicleHull hull, fresh;
        Mounted guns;
        int rounds = 0;
        bool out = false;
        float pause = 1, burst = 0, smoke = 0, guarded = 0;
    };
    // Vehicles that a controller sends, and the job that counts them.
    struct Squad {
        EntityId entity = kNoEntity;
        std::string name, job;
        std::vector<std::string> first, special, after;
        std::vector<Vec3> places;
        int normal = 1;  // how many of the usual ones come in all
        bool specialLast = true;
        bool active = false;
        int killed = 0;
        float wait = 0;
    };
    struct Past {
        uint8_t over = 0;
        int count = 0;
    };
    // One that is about, or has been called, as the level is saved.
    struct Under {
        bool drives = false, asked = false;
        float wait = 0, yaw = 0, health = 0;
        Vec3 at;
        std::vector<float> armour;  // what each piece still stands, in the order of VehicleHull::whole
        void io(StateIo& io) {
            io.io(drives), io.io(asked), io.io(wait), io.io(yaw), io.io(health), io.io(at);
            armour.resize(io.count(armour.size(), sizeof(float)));
            for (float& a : armour) io.io(a);
            if (!io.failed() && !(std::isfinite(wait) && std::isfinite(yaw) && std::isfinite(health) && isFinite(at))) io.fail();
        }
    };
    static constexpr size_t kMostUnder = 500;
    static constexpr float kLooksAbout = 4;  // seconds of peace for whoever goes on with a save
    static Under underWay(const Rider& r) {
        Under u;
        u.drives = r.state == Foe::State::Driving, u.asked = r.asked, u.wait = r.wait;
        if (!u.drives) return u;
        u.at = r.car.vehicle.position(), u.yaw = r.car.vehicle.yaw(), u.health = r.hull.health;
        size_t next = 0;
        for (const VehicleHull::Piece& p : r.hull.whole) {
            const bool on = next < r.hull.pieces.size() && r.hull.pieces[next].item == p.item && r.hull.pieces[next].part == p.part && r.hull.pieces[next].joint == p.joint;
            u.armour.push_back(on ? r.hull.pieces[next++].left : 0);
        }
        return u;
    }
    // Those who were about when the game was saved are where they were, as battered as they were, and have lost sight of him.
    void goOn(Game& g) {
        for (const std::unique_ptr<Rider>& r : riders_) {
            const auto it = under_.find(r->name);
            if (it == under_.end() || r->state != Foe::State::Waiting) continue;
            const Under& u = it->second;
            r->asked = u.asked, r->wait = clampf(u.wait, 0, 3600);
            if (!u.drives || u.health <= 0) continue;
            appear(g, *r, u.at, u.yaw);
            r->hull.health = std::min(u.health, r->hull.maxHealth);
            if (u.armour.size() == r->hull.whole.size()) {
                r->hull.pieces.clear(), r->hull.gone.clear();
                for (size_t i = 0; i < u.armour.size(); ++i) {
                    VehicleHull::Piece p = r->hull.whole[i];
                    if (u.armour[i] > 0) p.left = std::min(u.armour[i], p.left), r->hull.pieces.push_back(std::move(p));
                    else if (p.part >= 0) r->hull.gone.push_back(p.part);
                }
                r->car.vehicle.setLost(r->hull.gone);
            }
            spared_ = std::max(spared_, kLooksAbout);
        }
        under_.clear();
    }

    Rider* riderOf(EntityId id) {
        for (const std::unique_ptr<Rider>& r : riders_)
            if (r->entity == id) return r.get();
        return nullptr;
    }
    Rider* riderOf(const std::string& name) {
        for (const std::unique_ptr<Rider>& r : riders_)
            if (sameName(r->name, name)) return r.get();
        return nullptr;
    }

    // Everybody the level has now.
    void find(Game& g) {
        World& w = g.world();
        DeclLibrary& decls = *g.assets().decls;
        riders_.erase(std::remove_if(riders_.begin(), riders_.end(), [&](const auto& r) {
            const Entity* e = w.get(r->entity);
            return !e || !e->active;
        }), riders_.end());
        squads_.erase(std::remove_if(squads_.begin(), squads_.end(), [&](const Squad& s) {
            const Entity* e = w.get(s.entity);
            return !e || !e->active;
        }), squads_.end());
        struck_ = nullptr;
        std::set<std::string> led;
        for (const Entity& e : w.entities()) {
            if (e.className != "idTarget_DynamicVehicleAiController" || !e.active) continue;
            for (const char* list : {"firstVehicles", "specialVehicles", "afterVehicles"})
                for (const std::string& n : e.fields.names(list)) led.insert(lowerName(n));
            if (std::any_of(squads_.begin(), squads_.end(), [&](const Squad& s) { return s.entity == e.id; })) continue;
            Squad s;
            s.entity = e.id, s.name = e.name, s.job = lowerName(e.fields.text("dynamicJob"));
            s.first = e.fields.names("firstVehicles"), s.special = e.fields.names("specialVehicles"), s.after = e.fields.names("afterVehicles");
            s.normal = int(clampf(float(e.fields.number("numNormalVehicles", double(s.first.size()))), 0, 50));
            s.specialLast = e.fields.boolean("allnormalDeadBeforSpecial", true);
            for (const std::string& p : e.fields.names("spawnPositions"))
                if (const Entity* spot = w.find(p)) s.places.push_back(spot->origin);
            if (const auto it = past_.find(s.name); it != past_.end()) s.active = it->second.over != 0, s.killed = it->second.count;
            squads_.push_back(std::move(s));
        }
        for (const Entity& e : w.entities()) {
            if (e.className != "idVehicleAI" || !e.active || riderOf(e.id)) continue;
            VehicleOrders o;
            if (!readVehicleOrders(decls, e.fields, o)) continue;
            const auto kind = g.assets().foes.find(o.vehicleDef);
            if (kind == g.assets().foes.end() || !kind->second) continue;
            VehicleRound round = roundFrom(w, o.waypoint);
            auto r = std::make_unique<Rider>(*kind->second, g.assets().solids.model(), VehicleBrain(o, roads_, std::move(round), uint32_t(g.rng()())));
            r->entity = e.id, r->name = e.name, r->car.entity = e.id, r->car.ground.comesOut = true;
            r->home = e.origin, r->homeYaw = std::atan2(e.axis.x.y, e.axis.x.x);
            for (const VehicleOrders::Guard& at : o.guards)
                if (const Entity* spot = w.find(at.entity)) {
                    Vec3 p = spot->origin;
                    if (const auto points = spot->fields.list("controlPoints"); !points.empty()) p = points[points.size() / 2]->vector("", p);
                    r->guards.push_back({p, at.engage, at.disengage});
                }
            arm(g, *r);
            r->led = led.count(lowerName(r->name)) != 0;
            r->asked = o.startActive && !r->led;
            r->wait = g.random(o.startMin, std::max(o.startMin, o.startMax));
            r->again = o.respawns;
            if (const auto it = past_.find(r->name); it != past_.end()) {
                // Whoever was beaten for good stays away. Older saves have those who come for ever as such, too.
                if (o.respawns >= 0) r->again = it->second.count;
                if (it->second.over && !r->led) r->state = Foe::State::Gone, r->wait = o.respawnMin;
            }
            riders_.push_back(std::move(r));
        }
        for (const auto& r : riders_)
            if (Rider* o = riderOf(r->brain.orders().next); o && o != r.get() && !r->followed && o->state == Foe::State::Waiting) o->asked = false;
    }
    void arm(Game& g, Rider& r) {
        DeclLibrary& decls = *g.assets().decls;
        const std::string& def = r.brain.orders().vehicleDef;
        r.hull = readHull(decls, r.car.kind->spec, r.car.kind->model.body().def, r.car.kind->model.body().skeleton);
        r.rewards = killRewards(decls, def);
        std::vector<VehicleWeaponDef> guns;
        VehicleWeaponDef w;
        for (const std::string& n : startingWeapons(decls, def))
            if (readVehicleWeapon(decls, n, w)) guns.push_back(w);
        r.guns.set(std::move(guns));
        r.guns.sound = kGunSound + 1 + uint64_t(r.entity);
    }

    // ---- The controllers.

    void command(Game& g, Squad& s) {
        World& w = g.world();
        if ((s.wait -= kDt) > 0) return;
        s.wait = 1;
        const bool done = !s.job.empty() && w.jobs().state(s.job) == JobState::Completed;
        const auto each = [&](const std::vector<std::string>& names, auto&& fn) {
            for (const std::string& n : names)
                if (Rider* r = riderOf(n)) fn(*r);
        };
        if (!s.active) {
            // They give up once he is far enough.
            for (const auto* list : {&s.first, &s.special, &s.after})
                each(*list, [&](Rider& r) {
                    if (r.state == Foe::State::Driving && length(r.car.vehicle.position() - player_) > kFarOff) vanish(g, r);
                });
            return;
        }
        int about = 0;
        const auto count = [&](Rider& r) { about += r.state == Foe::State::Driving; };
        each(s.first, count), each(s.special, count), each(s.after, count);
        const auto send = [&](const std::vector<std::string>& names, int most) {
            each(names, [&](Rider& r) {
                if (most <= 0 || r.state == Foe::State::Driving || (r.state == Foe::State::Wreck && r.since < 6)) return;
                --most;
                comeFrom(g, s, r);
            });
        };
        if (done) {
            // The road stays unsafe, but nobody counts any more. Each of them comes once.
            each(s.after, [&](Rider& r) {
                if (r.state == Foe::State::Waiting) comeFrom(g, s, r);
            });
            return;
        }
        if (s.killed < s.normal) send(s.first, s.normal - s.killed - about);
        if (!s.special.empty() && (s.killed >= s.normal || !s.specialLast)) send(s.special, s.normal + int(s.special.size()) - s.killed - about);
    }
    void comeFrom(Game& g, const Squad& s, Rider& r) {
        Vec3 at = r.home;
        float yaw = r.homeYaw, best = FLT_MAX;
        const auto good = [&](Vec3 p) { return length(p - player_) > 2800 && (length(p - player_) > 6500 || !g.solids().sees(g.view().eye, p + Vec3{0, 0, 60})); };
        // Those with places of their own just wait somewhere out of the way.
        if (!s.places.empty() || !good(at))
            for (Vec3 p : s.places) {
                const float d = length(p - player_);
                if (!good(p) || d >= best || std::any_of(riders_.begin(), riders_.end(), [&](const auto& o) { return o->solid() && length(o->car.vehicle.position() - p) < 400; })) continue;
                best = d, at = p, yaw = yawOf(player_ - p);
            }
        if (length(at - player_) < 1500 || (!s.places.empty() && best == FLT_MAX)) return;  // later
        // Along the road to him.
        if (best < FLT_MAX) {
            float left = 500;
            Vec3 from = at;
            for (const RoadPoint& q : roads_.route(at, player_)) {
                yaw = yawOf(q.position - at);
                if ((left -= length(q.position - from)) <= 0) break;
                from = q.position;
            }
        }
        appear(g, r, at, yaw);
        r.brain.provoke();
    }

    // ---- Coming and going.

    void appear(Game& g, Rider& r, Vec3 at, float yaw) {
        if (!r.hull.wrecked() && r.state == Foe::State::Driving) return;
        arm(g, r);
        set(g, r, at, yaw), r.car.driven = true;
        r.from = at, r.fromYaw = yaw, r.came = true;
        r.brain.calm(), r.brain.moved();
        r.state = Foe::State::Driving, r.since = 0, r.pause = g.random(0.5f, 2), r.burst = 0, r.alert = 0;
        if (Entity* e = g.world().get(r.entity); e && e->hidden) g.world().setHidden(r.entity, false);
        g.log("vehicle " + r.name + " comes");
    }
    // Back to where it came from, if that is farther from the player than it is now. What it has suffered stays.
    void goHome(Game& g, Rider& r) {
        Vehicle& v = r.car.vehicle;
        if (!r.came || r.state != Foe::State::Driving || r.brain.orders().mode == VehicleOrders::Mode::Errand) return;
        const float now = length(v.position() - player_);
        // A job may count on those that it sent.
        for (const Squad& s : squads_)
            for (const std::vector<std::string>* names : {&s.first, &s.special, &s.after})
                if (!s.job.empty() && std::any_of(names->begin(), names->end(), [&](const std::string& n) { return sameName(n, r.name); })) return;
        const auto good = [&](Vec3 at) {
            return length(at - player_) > now + 400 && !seen(g, at) &&
                   std::none_of(riders_.begin(), riders_.end(), [&](const auto& o) { return o.get() != &r && o->solid() && length(o->car.vehicle.position() - at) < 300; });
        };
        Vec3 to = r.from;
        float yaw = r.fromYaw;
        // Where the player would see it as he gets up it does not appear, but on the road from there to where it was.
        if (!good(to)) {
            const std::vector<RoadPoint> way = roads_.route(r.from, v.position());
            const auto at = std::find_if(way.begin(), way.end(), [&](const RoadPoint& p) { return good(p.position); });
            if (at == way.end()) return;
            to = at->position + Vec3{0, 0, 20}, yaw = yawOf(player_ - to);
        }
        set(g, r, to, yaw);
        r.brain.moved();
        g.log("vehicle " + r.name + " is back at its place");
    }
    void set(Game& g, Rider& r, Vec3 at, float yaw) {
        solids_ = &g.solids();
        solids_->near(at, 500, r.car.ground.placed);
        if (!r.car.vehicle.place(at, yaw)) r.car.vehicle.put({axisAngle({0, 0, 1}, yaw), at});
        r.car.trail.clear(), r.car.events.clear();
    }
    void vanish(Game& g, Rider& r) {
        if (r.guns.trigger.firing()) g.silence(r.guns.sound);
        r.guns.trigger.reset(r.guns.firing);
        r.car.driven = false;
        r.state = Foe::State::Gone;
        g.world().setHidden(r.entity, true);
    }

    // ---- Help for who does not get through where one gang after the other comes out of its gates, the last drive.
    bool hunt() const {
        return std::any_of(riders_.begin(), riders_.end(), [](const std::unique_ptr<Rider>& r) { return !r->brain.orders().next.empty() && (r->asked || r->state != Foe::State::Waiting); });
    }
    void ease(Game& g) {
        const bool was = eased_;
        eased_ = g.helps() && g.skill() < Bandit::kHard && g.story() && g.story()->gameState(kLostDrives) >= kManyLostDrives && hunt();
        if (eased_ && !was) g.log("help: the vehicles hit less hard, one after the other");
        if (eased_ && !toldEased_ && g.playerAlive()) toldEased_ = true, g.message({}, "Help: they hit less hard", 4);
    }
    // Another one is already after him.
    bool taken(const Rider& r) const {
        return std::any_of(riders_.begin(), riders_.end(), [&](const std::unique_ptr<Rider>& o) {
            return o.get() != &r && o->state == Foe::State::Driving && length(o->car.vehicle.position() - player_) < o->brain.orders().dormancy;
        });
    }
    float harm(const Rider& r) const { return r.brain.orders().damageScale * (eased_ ? kEasedHarm : 1); }

    void ride(Game& g, Rider& r) {
        r.sinceBump += kDt;
        Vehicle& v = r.car.vehicle;
        if (r.state == Foe::State::Gone) {
            if (r.again == 0 && !r.led && !std::exchange(r.followed, true))
                if (Rider* o = riderOf(r.brain.orders().next); o && o->state == Foe::State::Waiting) o->asked = true, o->wait = r.brain.orders().nextAfter;
            if (r.again == 0 || r.led || (r.wait -= kDt) > 0) return;
            if (r.again > 0) --r.again;
            r.state = Foe::State::Waiting, r.asked = true, r.wait = 0;
        }
        if (r.state == Foe::State::Waiting) {
            if (!r.asked || (r.wait -= kDt) > 0) return;
            if (eased_ && taken(r)) return r.wait = 1, void();
            // The map has some twice in the same place, for an easy and a hard game.
            for (const std::unique_ptr<Rider>& o : riders_)
                if (o.get() != &r && o->solid() && length(o->car.vehicle.position() - r.home) < 180) return r.wait = 10, void();
            const float d = length(r.home - player_);
            if (d > r.brain.orders().dormancy || (ticks_ > 120 && d < 1500) || (r.fell && (d < r.brain.orders().backFrom || seen(g, r.home)))) return r.wait = 1, void();
            // Some are only kept there, inside of a mountain, until a group fetches them to places of its own.
            if (TraceHit hit; g.solids().trace(r.home + Vec3{0, 0, 80}, r.home + Vec3{0, 0, 4000}, kContentsSolid, hit) && hit.normal.z > 0.3f) return r.asked = false, g.log("vehicle " + r.name + " stays inside of the ground");
            return appear(g, r, r.home, r.homeYaw);
        }
        const float distance = length(v.position() - player_);
        if (r.state == Foe::State::Wreck) {
            r.since += kDt;
            if (distance < 6000 && r.since < 12) step(g, r, {});
            if ((r.smoke += kDt) > 0.12f && distance < 6000) r.smoke = 0, puff(v.middle() + Vec3{g.looks(-20, 20), g.looks(-20, 20), 20}, {0, 0, 90}, 70, 1.6f, {0.05f, 0.045f, 0.04f}), flame(g, v.middle());
            if (r.since > kWreckFor || (r.since > 6 && distance > kFarOff)) {
                vanish(g, r);
                r.wait = g.random(r.brain.orders().respawnMin, r.brain.orders().respawnMax), r.fell = true;
            }
            return;
        }
        if (distance > r.brain.orders().dormancy && !r.led) return;

        const Game::Car* mine = g.driving() ? g.car() : nullptr;
        const Vec3 at = mine ? mine->vehicle.middle() : g.playerEye() - Vec3{0, 0, 22};
        VehicleBrain::Sees s;
        s.self = &v;
        s.prey = g.playerAlive() && g.phase() == Game::Phase::Playing && spared_ <= 0;
        s.at = mine ? mine->vehicle.position() : g.playerFeet(), s.velocity = mine ? mine->vehicle.velocity() : g.playerVelocity();
        if ((ticks_ + uint64_t(r.entity)) % 8 == 0) r.clear = distance < 9000 && g.solids().sees(v.middle() + Vec3{0, 0, 14}, at);
        s.clear = r.clear;
        r.unseen = r.clear ? 0 : r.unseen + kDt;
        s.lost = !r.guards.empty();
        for (const Rider::Spot& p : r.guards) {
            const float d = length(p.at - s.at);
            s.guarded |= d < p.engage, s.lost &= d > p.disengage;
        }
        s.onFoot = !mine;
        s.reach = r.guns.main() ? std::min(r.guns.main()->range, r.guns.main()->missile ? 5000.0f : 3400.0f) : 0;
        const bool fought = r.fights();
        VehicleBrain::Wish wish;
        r.brain.step(s, wish);
        if (r.fights() && !fought) {
            g.log("vehicle " + r.name + " attacks");
            g.sound(r.brain.orders().alertSound, v.position(), uint64_t(r.entity));
            // The others of its group hear of it.
            for (const std::string& n : r.brain.orders().group)
                if (Rider* o = riderOf(n); o && o->state == Foe::State::Driving && length(o->car.vehicle.position() - s.at) < 6000) o->brain.provoke();
        }
        if (wish.blow) return wreck(g, r, kNoEntity);
        step(g, r, wish.drive);
        r.car.trail.step(v);
        if (r.brain.hopeless() && distance > 1500 && !seen(g, v.position())) {
            // Somewhere on the road, as if nothing had been.
            if (const RoadNetwork::Place p = roads_.nearest(v.position())) v.place(p.position + Vec3{0, 0, 20}, yawOf(s.at - p.position));
            r.brain.moved();
        }
        const float left = r.hull.health / std::max(1.0f, r.hull.maxHealth);
        if (left < 0.5f && distance < 6000 && (r.smoke += kDt) > 0.1f) {
            r.smoke = 0;
            puff(v.middle() - v.forward() * 60 + Vec3{0, 0, 15}, v.velocity() * 0.3f + Vec3{0, 0, 60}, 40, 1.1f, left < 0.25f ? Vec3{0.05f, 0.05f, 0.05f} : Vec3{0.3f, 0.3f, 0.3f});
            if (left < 0.25f) flame(g, v.middle() - v.forward() * 60);
        }
        shoot(g, r, s, wish.fire && !mercy(g) && (mine || footPeace_ <= 0));
    }
    // Nobody shoots at someone who has only just come back.
    bool mercy(const Game&) const { return spared_ > 0; }
    bool seen(Game& g, Vec3 at) const {
        const GameView v = g.view();
        return std::fabs(std::remainder(yawOf(at - v.eye) - v.yaw, 2 * kPi)) < 0.9f && length(at - v.eye) < 7000 && g.solids().sees(v.eye, at + Vec3{0, 0, 50});
    }
    void step(Game& g, Rider& r, const DriveInput& in) {
        if ((ticks_ + uint64_t(r.entity)) % 10 == 0) g.solids().near(r.car.vehicle.position(), 700, r.car.ground.placed);
        r.car.vehicle.step(in);
        for (const VehicleEvent& e : r.car.vehicle.takeEvents())
            if (r.car.events.size() < 32) r.car.events.push_back(e);
    }

    // ---- Shooting.

    static Vec3 clampAim(const Vehicle& v, Vec3 from, Vec3 at, float swing, const VehicleWeaponDef& w, float& yaw, float& pitch, bool& on, float more = 0) {
        const Vec3 local = rotate(conjugate(v.pose().rotation), at - from);
        const float y = yawOf(local), p = std::atan2(local.z, flat(local));
        const float yy = clampf(y, -swing, swing), pp = clampf(p, w.minPitch - more, w.maxPitch + more);
        on = std::fabs(y - yy) < 0.06f && std::fabs(p - pp) < 0.06f;
        yaw = yy, pitch = pp;
        return rotate(v.pose().rotation, {std::cos(yy) * std::cos(pp), std::sin(yy) * std::cos(pp), std::sin(pp)});
    }
    // Where a weapon ends, in the world.
    Vec3 muzzle(const Game& g, const VehicleModel& model, const Vehicle& v, const VehicleWeaponDef& w, float yaw) const {
        const RigidTransform at = v.pose();
        const JointTag* t = model.body().def.tag(w.model, "");
        if (!t) return at.translation + rotate(at.rotation, {40, 0, 58});
        std::vector<JointMatrix>& joints = scratch_;
        model.animate(v, 1, joints);
        const RigidTransform mount = at * tagTransform(*t, model.body().skeleton, joints);
        float reach = 40;
        Vec3 up{0, 0, 4};
        if (const CharacterModel* m = g.assets().model(w.model))
            if (const JointTag* tip = m->model.def.tag("_info", "muzzle")) reach = std::max(10.0f, tip->offset.translation.x + 6), up.z = tip->offset.translation.z;
        const Vec3 way = rotate(at.rotation, {std::cos(yaw), std::sin(yaw), 0});
        return mount.translation + way * reach + rotate(at.rotation, up);
    }

    void shoot(Game& g, Rider& r, const VehicleBrain::Sees& s, bool want) {
        const VehicleWeaponDef* w = r.guns.main();
        if (!w) return;
        const Vehicle& v = r.car.vehicle;
        const float distance = length(s.at - v.position());
        // Bursts with rests. It leads a moving target, more or less.
        r.pause -= kDt;
        if (r.burst > 0) r.burst -= kDt;
        else if (r.pause <= 0 && want) r.burst = g.random(w->fireMin, w->fireMax), r.pause = r.burst + g.random(w->waitMin, w->waitMax);
        const Vec3 aim = s.at + Vec3{0, 0, g.driving() ? 34.0f : 48.0f} + s.velocity * clampf(distance / (w->missile ? w->speed : 9000), 0, 0.6f) * 0.8f;
        const Vec3 from = muzzle(g, r.car.kind->model, v, *w, r.guns.yaw);
        bool on = false;
        const Vec3 way = clampAim(v, from, aim, w->swing, *w, r.guns.yaw, r.guns.pitch, on);
        const VehicleTrigger::Result t = r.guns.trigger.step(kDt, r.burst > 0 && want && on, -1);
        if (t.began) burstSound(g, w->fireLoop, from, r.guns.sound, r.entity);
        if (t.ended) g.silence(r.guns.sound), g.sound(w->fireEnd, from, r.guns.sound + (1ull << 39));
        if (t.weapon < 0) return;
        const VehicleWeaponDef& one = *r.guns.firing[size_t(t.weapon)];
        const Vec3 start = muzzle(g, r.car.kind->model, v, one, r.guns.yaw);
        const float scale = harm(r);
        if (one.missile) return launch(g, one, start, way, r.entity, g.world().player(), scale, v.velocity());
        g.flash(start, 26);
        bullet(g, one, start, way, r.entity, scale, t.weapon == 0);
    }

    // His own guns are at his ear and would drown everything else.
    static void burstSound(Game& g, const std::string& name, Vec3 at, uint64_t owner, EntityId with) {
        if (name.empty()) return;
        SoundCue c;
        c.sound = name, c.position = at, c.owner = owner, c.positioned = with != kNoEntity, c.follows = with;
        c.volumeDb = with == kNoEntity ? -8.0f : 0.0f;
        g.sound(std::move(c));
    }

    void bullet(Game& g, const VehicleWeaponDef& w, Vec3 from, Vec3 way, EntityId by, float scale, bool shown) {
        const Vec3 dir = spreadDirection(way, w.spread, g.rng()), end = from + dir * std::min(w.range, 12000.0f);
        const float amount = w.damageLeast < w.damage ? g.random(w.damageLeast, w.damage) : w.damage;
        TraceHit wall;
        const bool stopped = g.solids().trace(from, end, kShotContents, wall);
        Vec3 stop = stopped ? wall.position : end;
        const bool own = by == g.world().player();
        if (own) {
            BodyHit body;
            Bandit* who = g.bodyOn(from, stop, body, kNoEntity);
            float along = 1;
            GamePart* p = g.partOn(from, stop, along);
            if (p && (!who || along < body.fraction)) {
                stop = lerp(from, stop, along);
                p->struck(g, stop, dir, amount, by);
            } else if (who) {
                stop = lerp(from, stop, body.fraction);
                g.strikeBody(*who, body.box, amount, stop, dir, by);
            } else if (stopped) {
                g.impact(wall, g.random(0, 1) < 0.7f);
            }
        } else {
            float along = 1;
            if (const int who = racing_ ? racerOn(g, from, stop, by, along) : -1; who >= 0) {
                stop = lerp(from, stop, along);
                if (who == 0) g.hurtPlayer(amount * scale, from, by);
                else hurtRacer(g, size_t(who) - 1, stop, amount * scale, by);
            } else if (const Game::Car* car = g.driving() ? g.car() : nullptr; car && segmentHits(car->vehicle, from, stop, along)) {
                stop = lerp(from, stop, along);
                g.hurtPlayer(amount * scale, from, by);
            } else if (!car && g.playerOn(from, stop, 17, &along)) {
                stop = from + dir * along;
                hurtWalker(g, amount * scale * kOnFoot, from, by);
            } else if (stopped && length(stop - player_) < 3000) {
                g.impact(wall, g.random(0, 1) < 0.7f);
            }
        }
        if (shown) g.tracer(from, stop);
    }

    // Several of them together must leave him time as well.
    void hurtWalker(Game& g, float amount, Vec3 from, EntityId by) {
        if (footPeace_ > 0) return;  // what was on its way already
        g.hurtPlayer(amount, from, by);
        if ((footHurt_ += amount) > kFootHurt) footHurt_ = 0, footPeace_ = kFootPeace;
    }

    // What bursts near him counts like what hits him.
    void burstNear(Game& g, ProjectileDef blast, Vec3 at, EntityId by) {
        const bool walks = by != g.world().player() && !g.driving() && g.playerAlive();
        if (walks) blast.blastOnPlayer = footPeace_ > 0 ? 0 : kOnFoot;
        const float before = g.hud().health;
        g.explode(blast, at, by);
        if (walks && (footHurt_ += std::max(0.0f, before - g.hud().health)) > kFootHurt) footHurt_ = 0, footPeace_ = kFootPeace;
    }

    void launch(Game& g, const VehicleWeaponDef& w, Vec3 from, Vec3 way, EntityId by, EntityId target, float scale, Vec3 carried) {
        if (missiles_.size() >= 24) return;
        Missile m;
        m.def = w, m.by = by, m.target = target, m.scale = scale;
        m.at = m.before = from, m.velocity = way * (w.speed + std::max(0.0f, dot(carried, way)));
        m.sound = g.nextSoundOwner() + (1ull << 43), m.way.seed = uint32_t(m.sound);
        g.sound(w.fireSound, from, m.sound, "fire");
        g.sound(w.flySound, from, m.sound, "fly");
        g.flash(from, 60);
        missiles_.push_back(std::move(m));
    }

    // As long as a rocket is after the player's vehicle.
    void warn(Game& g) {
        const bool there = g.driving() && g.car() && g.playerAlive();
        const bool follows = there && std::any_of(missiles_.begin(), missiles_.end(), [&](const Missile& m) { return m.follows && length(m.at - g.car()->vehicle.middle()) < kWarnFrom; });
        rings_ = follows ? kWarnRings : there ? rings_ - kDt : 0;
        const bool hunted = rings_ > 0;
        if (hunted == warned_) return;
        warned_ = hunted;
        if (hunted) g.sound(g.car()->kind->spec.sounds.lockedOn, g.playerEye(), kWarnSound, "warning");
        else g.silence(kWarnSound);
    }
    static const std::string& blastOf(const Game::Car& c) {
        static const std::string other = kBlastSound;
        return c.kind->spec.sounds.explode.empty() ? other : c.kind->spec.sounds.explode;
    }

    bool fly(Game& g, Missile& m) {
        const bool own = m.by == g.world().player();
        const float speed = length(m.velocity);
        Vec3 dir = m.velocity * (1 / std::max(1.0f, speed));
        // After its target as long as that is ahead.
        Vec3 goal;
        bool follows = false;
        if (own && m.target != kNoEntity) {
            for (const Game::Mark& k : g.marks())
                if (k.entity == m.target) goal = k.at + k.velocity * clampf(length(k.at - m.at) / speed, 0, 1), follows = true;
            if (const Bandit* b = follows ? nullptr : g.banditAt(m.target); b && !b->dead()) goal = b->chest(), follows = true;
        } else if (racing_ && !own) {
            // Whoever it was aimed at.
            for (const Driver& d : racers_)
                if (d.entity == m.target && !d.out) goal = d.car->vehicle.middle(), follows = true;
            if (m.target == g.world().player() && g.car() && !out_) goal = g.car()->vehicle.middle(), follows = true;
        } else if (!own && g.playerAlive()) {
            goal = g.driving() && g.car() ? g.car()->vehicle.middle() : g.playerEye() - Vec3{0, 0, 30}, follows = true;
        }
        if (follows) {
            const Vec3 to = normalize(goal - m.at, dir);
            const float angle = std::acos(clampf(dot(to, dir), -1, 1)), most = (own ? kMissileTurn : kMissileTurn * 0.45f) * kDt;
            m.follows = !own && angle < 1.3f && (!racing_ || m.target == g.world().player());
            if (angle < 1.3f && angle > 1e-4f) dir = normalize(lerp(dir, to, std::min(1.0f, most / angle)));
        }
        m.velocity = dir * speed;
        m.before = m.at;
        const Vec3 to = m.at + m.velocity * kDt;
        TraceHit wall;
        const bool stopped = g.solids().trace(m.at, to, kShotContents, wall);
        const Vec3 end = stopped ? wall.position : to;
        m.flown += speed * kDt;
        if (trails_.knows(g.assets().effectDecls, g.assets().particles, m.def.missileFx)) trails_.moved(m.def.missileFx, m.way, m.at, end, kDt, g.looks(0, 1));
        else puff(m.at, {0, 0, 14}, 20, 0.7f, {0.55f, 0.52f, 0.5f});
        ProjectileDef blast;
        blast.name = m.def.name, blast.breakSound = m.def.explodeSound;
        blast.blast = m.def.blast * m.scale, blast.blastRadius = m.def.blastRadius, blast.sparesFriends = true;
        float along = 1;
        if (own) {
            BodyHit body;
            Bandit* who = g.bodyOn(m.at, end, body, kNoEntity);
            GamePart* p = g.partOn(m.at, end, along);
            if (!p && !who) {
                m.at = end;
            } else if (p && (!who || along < body.fraction)) {
                m.at = lerp(m.at, end, along);
                p->struck(g, m.at, dir, m.def.damage, m.by);
                return burstNear(g, blast, m.at - dir * 8, m.by), false;
            } else {
                m.at = lerp(m.at, end, body.fraction);
                g.strikeBody(*who, body.box, m.def.damage, m.at, dir, m.by);
                return burstNear(g, blast, m.at - dir * 8, m.by), false;
            }
        } else if (racing_) {
            if (const int who = racerOn(g, m.at, end, m.by, along, 6); who >= 0) {
                const Vec3 from = m.at - dir * 200;
                m.at = lerp(m.at, end, along);
                if (who == 0) g.hurtPlayer(m.def.damage * m.scale, from, m.by);
                else hurtRacer(g, size_t(who) - 1, m.at, m.def.damage * m.scale, m.by);
                return burstNear(g, blast, m.at - dir * 8, m.by), false;
            }
            m.at = end;
        } else {
            const Game::Car* car = g.driving() ? g.car() : nullptr;
            if (car ? segmentHits(car->vehicle, m.at, end, along, 6) : g.playerOn(m.at, end, 20)) {
                const Vec3 from = m.at - dir * 200;
                m.at = lerp(m.at, end, car ? along : 0.5f);
                car ? g.hurtPlayer(m.def.damage * m.scale, from, m.by) : hurtWalker(g, m.def.damage * m.scale * kOnFoot, from, m.by);
                return burstNear(g, blast, m.at - dir * 8, m.by), false;
            }
            m.at = end;
        }
        if (stopped) return burstNear(g, blast, end + wall.normal * 8, m.by), false;
        if (m.flown > std::min(m.def.range, 14000.0f)) return burstNear(g, blast, end, m.by), false;
        return true;
    }

    // ---- The player's vehicle.

    void own(Game& g, const GameInput& in) {
        const bool alive = g.playerAlive();
        player_ = g.playerFeet(), me_ = g.world().player();
        sinceHurt_ += kDt, sinceBack_ += kDt, spared_ = std::max(0.0f, spared_ - kDt);
        footHurt_ = std::max(0.0f, footHurt_ - 2 * kDt), footPeace_ = std::max(0.0f, footPeace_ - kDt);
        if (alive && !wasAlive_) {
            // Back on the road, with a whole vehicle and some peace.
            again_ = sinceBack_ < kSoonAgain ? std::min(again_ + 1, 3) : 1, sinceBack_ = 0;
            hull_.repair(), spared_ = g.driving() ? kPeaceInCar * float(again_) : kPeaceOnFoot;
            footHurt_ = footPeace_ = 0;
            const bool apart = !g.helpedUp() && !hunt();
            for (const std::unique_ptr<Rider>& r : riders_) {
                r->brain.calm();
                if (apart) goHome(g, *r);  // as those on foot do
            }
            for (const Missile& m : missiles_) g.silence(m.sound);
            missiles_.clear(), trails_.clear();
        }
        wasAlive_ = alive;
        Game::Car* car = g.car();
        if (!car) return;
        DeclLibrary& decls = *g.assets().decls;
        if (car->kind != kind_) {
            const bool first = !kind_;
            kind_ = car->kind;
            hull_ = readHull(decls, kind_->spec, kind_->model.body().def, kind_->model.body().skeleton);
            if (first && savedKind_ == kind_->key && savedHealth_ > 0) hull_.health = std::min(savedHealth_, hull_.maxHealth);
            if (first && savedKind_ == kind_->key && savedShare_ > 0) hull_.health = savedShare_ * hull_.maxHealth;
            const Field* f = decls.find("entitydef", kind_->spec.hullDef.empty() ? kind_->spec.entityDef : kind_->spec.hullDef);
            toughness_ = f ? clampf(float(f->number("edit.overallDamageScale", 1)), 0.05f, 5) : 1;
            armed_ = "?";
        }
        car->vehicle.setLost(hull_.gone);
        if (ticks_ % 15 == 1 || armed_ == "?") outfit(g, decls);
        if (sinceHurt_ > kMendAfter && !hull_.wrecked()) hull_.health = std::min(hull_.maxHealth, hull_.health + hull_.maxHealth * kMendRate * kDt);
        const float left = hull_.health / std::max(1.0f, hull_.maxHealth);
        const Vehicle& v = car->vehicle;
        if (left < 0.35f && (smoke_ += kDt) > 0.12f) {
            smoke_ = 0;
            puff(v.middle() - v.forward() * 50 + Vec3{0, 0, 10}, v.velocity() * 0.4f + Vec3{0, 0, 60}, 34, 0.9f, {0.08f, 0.08f, 0.08f});
        }
        const bool here = alive && g.driving() && g.phase() == Game::Phase::Playing && !(racing_ && (out_ || held_));
        const bool heal = in.heal && !healHeld_, next = (in.nextWeapon || in.previousWeapon) && !nextHeld_;
        healHeld_ = in.heal, nextHeld_ = in.nextWeapon || in.previousWeapon;
        if (here && heal && racing_ && arms_.repairs > 0 && hull_.damaged()) --arms_.repairs, hull_.repair(), g.log("repaired in the race");
        else if (here && heal && hull_.damaged() && !racing_)
            for (const char* item : kRepairs)
                if (g.spend(item, 1)) {
                    hull_.repair();
                    const Field* d = findItem(decls, item);
                    g.sound(d ? d->text("useSound") : "", g.playerEye());
                    g.log(std::string("repaired with ") + item);
                    break;
                }
        const VehicleWeaponDef* w = guns_.main();
        if (!w) return;
        guns_.restOthers(kDt);
        if (!here) {
            if (guns_.trigger.firing()) g.silence(kGunSound);
            guns_.trigger.rest(kDt);
            unlock(g), target_ = kNoEntity;
            return;
        }
        if (next && guns_.slots.size() > 1) {
            if (guns_.trigger.firing()) g.silence(kGunSound);
            guns_.choose((guns_.chosen + 1) % guns_.slots.size());
            unlock(g), w = guns_.main(), target_ = kNoEntity;
        }
        takeAim(g, v, *w);
        const Vec3 from = muzzle(g, kind_->model, v, *w, guns_.yaw);
        const float yaw = std::remainder(g.view().yaw - v.yaw(), 2 * kPi);
        const float swing = w->unlockYaw;
        // Without a target straight ahead, as far to the side as he looks.
        const float side = clampf(yaw, -swing, swing);
        const Vec3 ahead = rotate(v.pose().rotation, {std::cos(side) * 4000, std::sin(side) * 4000, 60});
        bool on = false;
        Vec3 aim = from + ahead;
        if (target_ != kNoEntity) aim = targetAt_ + targetVelocity_ * clampf(length(targetAt_ - from) / (w->missile ? w->speed : 20000), 0, 0.8f);
        const Vec3 way = clampAim(v, from, aim, swing, *w, guns_.yaw, guns_.pitch, on, kPitchHelp);
        const int rounds = racing_ ? arms_.rounds : g.inventory().count(w->ammo);
        const VehicleTrigger::Result t = guns_.trigger.step(kDt, in.fire, rounds);
        if (t.dry) g.sound(w->drySound.empty() ? "weapon/vehicle/empty_01" : w->drySound, g.playerEye());  // may go on and on, so it is nobody's
        // At the ear, so that it comes along.
        if (t.began) burstSound(g, w->fireLoop, g.playerEye(), kGunSound, kNoEntity);
        if (t.ended) g.silence(kGunSound), g.sound(w->fireEnd, g.playerEye(), kGunSound + (1ull << 39));
        if (t.weapon < 0) return;
        if (racing_) --arms_.rounds;
        else g.spend(w->ammo, 1);
        const VehicleWeaponDef& one = *guns_.firing[size_t(t.weapon)];
        const Vec3 start = muzzle(g, kind_->model, v, one, guns_.yaw);
        const EntityId me = g.world().player();
        g.noise(start, 2600, nullptr);
        if (one.missile) return launch(g, one, start, way, me, lock_ >= one.lockSeconds ? target_ : kNoEntity, 1, v.velocity());
        g.flash(start, 22);
        bullet(g, one, start, way, me, 1, true);
    }

    // The weapons go by what he owns.
    void outfit(Game& g, DeclLibrary& decls) {
        std::vector<std::string> names = startingWeapons(decls, kind_->spec.entityDef);
        if (racing_) names = arms_.weapons;
        else for (const auto& [item, n] : g.inventory().state().items)
            if (n > 0 && isUpgradeFor(item, kind_->key))
                for (std::string& w : weaponsOfUpgrade(decls, item))
                    if (std::find(names.begin(), names.end(), w) == names.end()) names.push_back(std::move(w));
        std::string all;
        for (const std::string& n : names) all += n + ";";
        if (all == armed_) return;
        armed_ = all;
        std::vector<VehicleWeaponDef> guns;
        VehicleWeaponDef w;
        for (const std::string& n : names)
            if (readVehicleWeapon(decls, n, w)) guns.push_back(w);
        if (!guns.empty()) g.log("the vehicle has " + std::to_string(guns.size()) + " weapons");
        guns_.set(std::move(guns));
        guns_.sound = kGunSound;
    }

    // The tone of a target that is held goes on until it is lost.
    void unlock(Game& g) {
        if (lock_ > 0) g.silence(kGunSound + 2);
        lock_ = 0;
    }

    // One thumb steers and the other holds the trigger, so the guns find their target by themselves.
    void takeAim(Game& g, const Vehicle& v, const VehicleWeaponDef& w) {
        const Vec3 eye = v.middle() + Vec3{0, 0, 30};
        const float view = g.view().yaw, reach = w.missile ? kRocketReach : kGunReach, help = w.missile ? kRocketHelp : kAimHelp;
        const EntityId before = target_;
        float best = FLT_MAX;
        Game::Mark found;
        std::vector<Game::Mark> all = g.marks();
        for (const std::unique_ptr<Bandit>& b : g.bandits())
            if (const Entity* e = g.world().get(b->entity()); e && e->present() && !b->dead() && !b->friendly()) all.push_back({b->entity(), b->chest(), {}});
        for (const Game::Mark& m : all) {
            const Vec3 d = m.at - eye;
            const float far = length(d);
            if (far > reach || far < 60) continue;
            const Vec3 local = rotate(conjugate(v.pose().rotation), d);
            const float off = std::min(std::fabs(std::remainder(yawOf(d) - view, 2 * kPi)), std::fabs(yawOf(local)));
            if (off > help * (m.entity == before ? 1.5f : 1.0f) + 60 / far || std::fabs(yawOf(local)) > w.unlockYaw) continue;
            const float pitch = std::atan2(local.z, flat(local));
            if (pitch < w.minPitch - kPitchHelp || pitch > w.maxPitch + kPitchHelp) continue;
            const float score = off + far / 12000 - (m.entity == before ? 0.12f : 0);
            if (score < best && (m.entity == before && ticks_ % 6 ? true : g.solids().sees(eye, m.at))) best = score, found = m;
        }
        target_ = found.entity, targetAt_ = found.at, targetVelocity_ = found.velocity;
        if (target_ == kNoEntity || target_ != before) unlock(g);
        if (target_ == kNoEntity || !w.missile) return;
        const bool was = lock_ >= w.lockSeconds;
        if (lock_ == 0) g.sound(w.acquiring, g.playerEye(), kGunSound + 2);
        lock_ += kDt;
        if (!was && lock_ >= w.lockSeconds) g.sound(w.locked, g.playerEye(), kGunSound + 2);
    }

    // ---- The others in a race.

    int racerOf(EntityId id) const {
        for (size_t i = 0; i < racers_.size(); ++i)
            if (racers_[i].entity == id) return int(i) + 1;
        return id == me_ ? 0 : -1;
    }
    // The first one that something of somebody else's meets.
    int racerOn(Game& g, Vec3 a, Vec3 b, EntityId by, float& along, float margin = 0) const {
        int who = -1;
        float at = 1;
        along = 2;
        if (g.car() && segmentHits(g.car()->vehicle, a, b, at, margin)) along = at, who = 0;
        for (size_t i = 0; i < racers_.size(); ++i)
            if (racers_[i].entity != by && segmentHits(racers_[i].car->vehicle, a, b, at, margin) && at < along) along = at, who = int(i) + 1;
        return who;
    }
    void duel(Game& g, size_t index) {
        Driver& d = racers_[index];
        const Vehicle& v = d.car->vehicle;
        const float left = d.hull.health / std::max(1.0f, d.hull.maxHealth);
        d.guarded = std::max(0.0f, d.guarded - kDt);
        if (left < 0.5f && (d.smoke += kDt) > 0.12f && length(v.position() - player_) < 6000) {
            d.smoke = 0, puff(v.middle(), v.velocity() * 0.3f + Vec3{0, 0, 60}, d.out ? 70 : 40, 1.2f, {0.08f, 0.08f, 0.08f});
            if (d.out) flame(g, v.middle());
        }
        const VehicleWeaponDef* w = d.guns.main();
        if (!w) return;
        const bool may = !held_ && !d.out;
        const Vec3 eye = v.middle() + Vec3{0, 0, 14};
        if ((ticks_ + index * 3) % 12 == 0) {
            // Whoever is before him, nearest first; not only the player.
            float best = std::min(w->range, w->missile ? 4500.0f : 3200.0f);
            d.target = kNoEntity;
            const auto look = [&](EntityId id, const Vehicle& o) {
                const Vec3 to = o.middle() - eye, local = rotate(conjugate(v.pose().rotation), to);
                const float far = length(to);
                if (far < best && far > 250 && std::fabs(yawOf(local)) < w->swing + 0.12f && g.solids().sees(eye, o.middle())) best = far, d.target = id;
            };
            for (const Driver& o : racers_)
                if (&o != &d && !o.out) look(o.entity, o.car->vehicle);
            if (g.car() && !out_ && spared_ <= 0) look(g.world().player(), g.car()->vehicle);
        }
        const Vehicle* prey = d.target == kNoEntity ? nullptr : d.target == g.world().player() ? &g.car()->vehicle : nullptr;
        for (const Driver& o : racers_)
            if (d.target != kNoEntity && o.entity == d.target) prey = &o.car->vehicle;
        d.pause -= kDt;
        if (d.burst > 0) d.burst -= kDt;
        else if (d.pause <= 0 && prey && may) d.burst = g.random(w->fireMin, w->fireMax), d.pause = d.burst + g.random(w->waitMin, w->waitMax) * (w->missile ? 2.5f : 1.5f);
        const Vec3 from = muzzle(g, d.car->kind->model, v, *w, d.guns.yaw);
        bool on = false;
        Vec3 way = v.forward();
        if (prey) {
            const Vec3 aim = prey->middle() + prey->velocity() * clampf(length(prey->position() - v.position()) / (w->missile ? w->speed : 9000), 0, 0.6f) * 0.8f;
            way = clampAim(v, from, aim, w->swing, *w, d.guns.yaw, d.guns.pitch, on, kPitchHelp);
        }
        const VehicleTrigger::Result t = d.guns.trigger.step(kDt, may && prey && d.burst > 0 && on, d.rounds);
        if (t.began) burstSound(g, w->fireLoop, from, d.guns.sound, d.entity);
        if (t.ended) g.silence(d.guns.sound), g.sound(w->fireEnd, from, d.guns.sound + (1ull << 39));
        if (t.weapon < 0) return;
        --d.rounds;
        const VehicleWeaponDef& one = *d.guns.firing[size_t(t.weapon)];
        const Vec3 start = muzzle(g, d.car->kind->model, v, one, d.guns.yaw);
        if (one.missile) return launch(g, one, start, way, d.entity, d.target, arms_.skill, v.velocity());
        g.flash(start, 26);
        bullet(g, one, start, way, d.entity, arms_.skill, t.weapon == 0);
    }
    void hurtRacer(Game& g, size_t index, Vec3 at, float damage, EntityId by, bool all = false) {
        Driver& d = racers_[index];
        if (d.out || held_ || d.guarded > 0) return;
        std::vector<VehicleHull::Piece> lost;
        if (all) d.hull.blast(damage, &lost);
        else d.hull.hit(toLocal(d.car->vehicle, at), damage, &lost);
        shed(g, d.car->vehicle, lost), d.car->vehicle.setLost(d.hull.gone);
        const bool own = by == g.world().player();
        if (own) g.markHit(d.hull.wrecked());
        if (!d.hull.wrecked()) return;
        d.out = true;
        if (d.guns.trigger.firing()) g.silence(d.guns.sound);
        d.guns.trigger.reset(d.guns.firing);
        burst(g, d.car->vehicle);
        g.sound(blastOf(*d.car), d.car->vehicle.middle());
        d.car->vehicle.shove(d.car->vehicle.middle() + d.car->vehicle.forward() * 25, {g.random(-60, 60), g.random(-60, 60), 330});
        wrecked_.push_back({index + 1, racerOf(by)});
        g.log(d.name + " is a wreck");
    }

    // ---- Damage.

    void hurt(Game& g, Rider& r, Vec3 at, float damage, EntityId by, bool all = false) {
        if (r.state == Foe::State::Wreck) return;
        const bool own = by == g.world().player();
        const VehicleOrders& o = r.brain.orders();
        if (!o.takesDamage || r.hull.wrecked()) return;
        if (own) r.brain.provoke();
        std::vector<VehicleHull::Piece> lost;
        damage *= std::max(0.05f, o.damageTakenScale);
        if (all) r.hull.blast(damage, &lost);
        else r.hull.hit(toLocal(r.car.vehicle, at), damage, &lost);
        shed(g, r.car.vehicle, lost), r.car.vehicle.setLost(r.hull.gone);
        if (own) g.markHit(r.hull.wrecked());
        if (r.hull.wrecked()) wreck(g, r, by);
    }

    void wreck(Game& g, Rider& r, EntityId by) {
        Vehicle& v = r.car.vehicle;
        if (r.guns.trigger.firing()) g.silence(r.guns.sound);
        r.guns.trigger.reset(r.guns.firing);
        r.hull.health = 0;
        r.car.driven = false;
        const bool bomb = r.brain.orders().mode == VehicleOrders::Mode::Bomb, own = by == g.world().player();
        if (own) g.deed("RAGE_STAT_VEHICLE_KILLS");
        r.state = Foe::State::Wreck, r.since = bomb ? kWreckFor : 0;  // of a bomb nothing is left
        g.log("vehicle " + r.name + " is a wreck");
        std::vector<VehicleHull::Piece> lost;
        r.hull.strip(&lost);
        if (lost.size() > 6) lost.resize(6);
        shed(g, v, lost), v.setLost(r.hull.gone);
        burst(g, v);
        v.shove(v.middle() + v.forward() * 25, {g.random(-60, 60), g.random(-60, 60), 330});
        // A bomb does what it was made for; the others only frighten.
        ProjectileDef blast;
        blast.name = r.name, blast.breakSound = blastOf(r.car), blast.sparesFriends = !own;
        blast.blast = 40, blast.blastRadius = 260;
        if (bomb) {
            VehicleWeaponDef w;
            blast.blast = 260, blast.blastRadius = 320;
            for (const std::string& n : startingWeapons(*g.assets().decls, r.brain.orders().vehicleDef))
                if (readVehicleWeapon(*g.assets().decls, n, w) && w.blast > 0) blast.blast = w.blast, blast.blastRadius = std::max(150.0f, w.blastRadius);
        }
        g.explode(blast, v.middle(), own ? g.world().player() : r.entity);
        if (const Entity* e = g.world().get(r.entity)) g.world().activateTargets(*e, g.world().player());
        if (!own) return;
        for (const KillReward& k : r.rewards) {
            const JobState s = g.world().jobs().state(lowerName(k.job));
            // Every one counts, also those after the first, until the bounty is fetched.
            if (k.job.empty() || s == JobState::Accepted || s == JobState::ReadyToTurnIn) g.give(k.item, k.count);
        }
        const VehicleWeaponDef* mine = guns_.main();
        if (mine && !mine->missile && !bomb && r.guns.main()) g.give(mine->ammo, kSpoils);
        for (Squad& s : squads_) {
            if (!s.active || s.job.empty() || g.world().jobs().state(s.job) == JobState::Completed) continue;
            const auto has = [&](const std::vector<std::string>& l) { return std::any_of(l.begin(), l.end(), [&](const std::string& n) { return sameName(n, r.name); }); };
            if (!has(s.first) && !has(s.special)) continue;
            ++s.killed, s.wait = 5;
            int needed = s.normal + int(s.special.size());
            if (const Field* job = g.assets().decls->find("job", s.job))
                for (const Field* c : job->list("edit.completion"))
                    if (c->text("completion") == "JOBCOMPLETE_TRIGGER") needed = std::max(1, int(c->number("count", needed)));
            if (s.killed >= needed) g.world().applyJob(s.job, JobState::Completed);
        }
    }

    // Those that touch.
    void meet(Game& g) {
        Game::Car* mine = g.car();
        const auto mass = [](const Rider& r) { return r.brain.orders().mode == VehicleOrders::Mode::Bomb ? kBombMass : 1.0f; };
        for (size_t i = 0; i < riders_.size(); ++i) {
            Rider& r = *riders_[i];
            if (!r.solid() || length(r.car.vehicle.position() - player_) > 9000) continue;
            Collision c;
            for (size_t k = i + 1; k < riders_.size(); ++k)
                if (riders_[k]->solid()) collide(r.car.vehicle, riders_[k]->car.vehicle, mass(r), mass(*riders_[k]), c);
            Vehicle& v = r.car.vehicle;
            if (mine && collide(v, mine->vehicle, mass(r), 1, c)) {
                if (r.state != Foe::State::Driving || !g.driving()) continue;
                if (r.brain.orders().mode == VehicleOrders::Mode::Bomb && r.fights()) {
                    wreck(g, r, kNoEntity);
                    continue;
                }
                slash(g, r, *mine, c.at);
                if (c.speed < kBumpFrom || r.sinceBump < 0.4f) continue;
                r.sinceBump = 0;
                r.brain.touched();
                // Guess: what counts as soft and hard.
                const VehicleSpec::Sounds& heard = v.spec().sounds;
                if (const std::string& force = heard.impact[c.speed < 350 ? 0 : c.speed < 800 ? 1 : 2]; !force.empty()) g.sound(force, c.at);
                if (!heard.crashCar.empty()) g.sound(heard.crashCar, c.at);
                spark(g, c.at, c.normal);
                // Whoever drives into the other has the better of it, more so with a ram in front.
                const float damage = (c.speed - kBumpFrom) * kBumpDamage;
                const float his = clampf(-dot(v.velocity(), c.normal), 0, 3000), ours = clampf(dot(mine->vehicle.velocity(), c.normal), 0, 3000);
                const float share = clampf(ours / std::max(1.0f, his + ours), 0.25f, 0.75f);
                const auto ram = [&](const VehicleHull& h, const Vehicle& of) {
                    float most = 1;
                    for (const VehicleHull::Piece& p : h.pieces)
                        if (length(p.at - toLocal(of, c.at)) < 60) most = std::max(most, p.scale);
                    return most;
                };
                g.log("vehicles collide at " + std::to_string(int(c.speed)));
                g.hurtPlayer(damage * (1 - share) * std::min(2.0f, ram(r.hull, v)) * (eased_ ? kEasedHarm : 1), v.middle(), r.entity);
                hurt(g, r, c.at, damage * share * std::min(3.0f, ram(hull_, mine->vehicle)), g.world().player());
            } else if (!g.driving() && g.playerAlive() && r.state == Foe::State::Driving && r.sinceBump > 3 && spared_ <= 0 && footPeace_ <= 0 && length(v.velocity()) > 220) {
                const float d = distanceTo(v, g.playerFeet() + Vec3{0, 0, 30});
                if (d < 22 && dot(v.velocity(), g.playerFeet() - v.position()) > 0) r.sinceBump = 0, hurtWalker(g, std::min(kRunOver, length(v.velocity()) * 0.06f), v.middle(), r.entity);
            }
        }
    }

    // The spikes on his wheels cut whoever they touch for as long as they do. The data has 1 to 3 for it, past all armour;
    // that this is for each spike and a sixtieth of a second is our guess.
    void slash(Game& g, Rider& r, const Game::Car& mine, Vec3 at) {
        if (!r.brain.orders().takesDamage || r.hull.wrecked()) return;
        int touching = 0;
        const Vec3 local = toLocal(mine.vehicle, at);
        for (const VehicleHull::Piece& p : hull_.pieces) touching += p.spike && length(p.at - local) < kSpikeReach;
        if (!touching) return;
        r.hull.health = std::max(0.0f, r.hull.health - float(touching) * g.random(kSpikeLeast, kSpikeMost));
        if (ticks_ % 6 == 0) spark(g, at, normalize(r.car.vehicle.middle() - at)), g.markHit(r.hull.wrecked());
        if (r.hull.wrecked()) wreck(g, r, g.world().player());
    }

    // ---- What it looks like.

    void spark(Game& g, Vec3 at, Vec3 direction) {
        TraceHit hit;
        hit.position = at, hit.normal = normalize(-direction, {0, 0, 1});
        g.flash(at - direction * 2, 12);
        if (g.looks(0, 1) < 0.4f) puff(at, hit.normal * 40, 12, 0.35f, {0.35f, 0.32f, 0.3f});
        if (g.looks(0, 1) < 0.3f) g.sound("projectile/impacts/bullet/metal_01", at);
    }
    void puff(Vec3 at, Vec3 drift, float size, float life, Vec3 colour) {
        if (puffs_.size() < 260) puffs_.push_back({at, drift, 0, life, size, colour});
    }
    void flame(Game& g, Vec3 at) { puff(at + Vec3{g.looks(-12, 12), g.looks(-12, 12), 8}, {0, 0, 110}, 34, 0.4f, {1, 0.45f, 0.1f}); }
    void burst(Game& g, const Vehicle& v) {
        g.flash(v.middle(), 420);
        for (int i = 0; i < 14; ++i) {
            const Vec3 way{g.looks(-1, 1), g.looks(-1, 1), g.looks(0, 1)};
            puff(v.middle() + way * 40, way * g.looks(80, 260), g.looks(90, 170), g.looks(0.3f, 0.7f), {1, g.looks(0.35f, 0.6f), 0.1f});
            puff(v.middle() + way * 50, way * g.looks(60, 160) + Vec3{0, 0, 70}, g.looks(120, 220), g.looks(1.2f, 2.4f), {0.07f, 0.06f, 0.055f});
        }
    }
    void shed(Game& g, const Vehicle& v, const std::vector<VehicleHull::Piece>& lost) {
        for (const VehicleHull::Piece& p : lost) {
            const auto it = g.assets().props.find(lowerName(p.model));
            if (it == g.assets().props.end() || it->second == kNone || scraps_.size() > 30) continue;
            const Vec3 at = v.pose().translation + rotate(v.pose().rotation, p.at);
            const Vec3 out = normalize(at - v.middle(), {0, 0, 1});
            scraps_.push_back({it->second, at, at, v.velocity() * 0.7f + out * g.looks(120, 260) + Vec3{0, 0, g.looks(160, 320)},
                               normalize(Vec3{g.looks(-1, 1), g.looks(-1, 1), 0.2f}, {1, 0, 0}), 0, 0});
        }
    }

    // Armour and weapons on a vehicle.
    void gear(const Game& g, const VehicleModel& model, const Vehicle& v, const VehicleHull& hull, const Mounted& guns, float ahead, DynamicFrame& frame, Vec4 tint = {1, 1, 1, 1}) const {
        if (hull.pieces.empty() && guns.all.empty()) return;
        const GameAssets& a = g.assets();
        const Skeleton& s = model.body().skeleton;
        std::vector<JointMatrix> joints;
        model.animate(v, ahead, joints);
        const RigidTransform at = v.pose(ahead);
        const auto prop = [&](const std::string& name) {
            const auto it = a.props.find(lowerName(name));
            return it == a.props.end() ? kNone : it->second;
        };
        for (const VehicleHull::Piece& p : hull.pieces) {
            if (model.carries(p.part)) continue;  // it is drawn with the body
            const uint32_t mesh = prop(p.model);
            const int joint = s.find(p.joint);
            if (mesh == kNone || joint < 0) continue;
            frame.add(mesh, matrixOf(at) * toMat4(joints[size_t(joint)] * toMatrix(p.offset))).tint = tint;
        }
        std::set<std::string> drawn;  // two weapons can be one model
        for (const VehicleWeaponDef& w : guns.all) {
            const JointTag* t = w.model.empty() ? nullptr : model.body().def.tag(w.model, "");
            if (!t || !drawn.insert(lowerName(w.model)).second) continue;
            const Mat4 mount = matrixOf(at * tagTransform(*t, s, joints));
            if (const uint32_t mesh = prop(w.model); mesh != kNone) {
                frame.add(mesh, mount).tint = tint;
                continue;
            }
            const CharacterModel* m = a.model(w.model);
            if (!m || m->mesh == kNone) continue;
            const Skeleton& own = m->model.skeleton;
            Pose pose = own.bind;
            const int barrel = own.find(w.pitchJoint);
            if (barrel >= 0) turnJoints(own, pose, {{barrel, 1}}, axisAngle({0, 0, 1}, guns.yaw) * axisAngle({0, 1, 0}, -guns.pitch));
            std::vector<JointMatrix> posed, palette;
            modelMatrices(own, pose, posed);
            skinningPalette(own, posed, palette);
            DynamicInstance& i = frame.add(m->mesh, mount);
            i.tint = tint;
            frame.pose(i, palette.data(), palette.size());
        }
    }

    RoadNetwork roads_;
    std::vector<std::unique_ptr<Rider>> riders_;
    std::vector<Squad> squads_;
    std::map<std::string, Past> past_;
    std::map<std::string, Under> under_;  // from a save, until the first step
    bool eased_ = false, toldEased_ = false;
    std::vector<Missile> missiles_;
    FlightTrail trails_;
    std::vector<Puff> puffs_;
    std::vector<Scrap> scraps_;
    LevelSolids* solids_ = nullptr;
    Rider* struck_ = nullptr;
    int struckRacer_ = -1;
    std::vector<Driver> racers_;
    std::vector<Wrecked> wrecked_;
    RaceArms arms_;
    bool warned_ = false;
    float rings_ = 0;
    float guarded_ = 0;  // seconds that nothing throws the player's vehicle about
    bool racing_ = false, held_ = false, out_ = false;  // out_: the player's vehicle is a wreck in a race
    int full_ = 0;
    EntityId me_ = kNoEntity;
    bool search_ = false;
    uint64_t ticks_ = 0;
    Vec3 player_;
    mutable std::vector<JointMatrix> scratch_;

    // The player's.
    GameAssets::Car* kind_ = nullptr;
    VehicleHull hull_;
    Mounted guns_;
    std::string armed_, savedKind_;
    static constexpr const char* kWithHim = "vehicle with him";
    Story* story_ = nullptr;  // not on a visit: that is not his own vehicle
    float sinceBack_ = 1e9f;
    int again_ = 0;  // how often he came back into the same fight
    float savedShare_ = 0, savedHealth_ = 0, toughness_ = 1, sinceHurt_ = 1e9f, spared_ = 0, footHurt_ = 0, footPeace_ = 0, smoke_ = 0, lock_ = 0;
    EntityId target_ = kNoEntity;
    Vec3 targetAt_, targetVelocity_;
    bool wasAlive_ = true, healHeld_ = false, nextHeld_ = false;
};

}  // namespace

std::set<std::string> vehicleGear(DeclLibrary& decls, const GameAssets& assets, const std::set<std::string>& upgrades, const std::vector<std::string>& weapons, std::set<std::string>* effects) {
    std::set<std::string> out, all = upgrades;
    const auto weapon = [&](const std::string& name) {
        VehicleWeaponDef w;
        if (!readVehicleWeapon(decls, name, w)) return;
        for (const std::string& m : {w.model, w.missileModel})
            if (!m.empty()) out.insert(lowerName(m));
        if (effects && !w.missileFx.empty()) effects->insert(w.missileFx);
    };
    const auto vehicle = [&](const GameAssets::Car& c) {
        for (const std::string& m : armourModels(decls, c.spec)) out.insert(lowerName(m));
        for (const std::string& w : startingWeapons(decls, c.spec.entityDef)) weapon(w);
    };
    const auto own = [&](const GameAssets::Car& c) {
        vehicle(c);
        // "vehicle/class2/buggy_player" and "inventory/keys/dunebuster"
        const std::string& def = c.spec.entityDef;
        const size_t a = def.find('/'), b = a == std::string::npos ? a : def.find('/', a + 1), k = c.key.rfind('/');
        if (b == std::string::npos || k == std::string::npos) return;
        for (const char* u : kUpgrades) all.insert("inventory/vehicleupgrades/" + def.substr(a + 1, b - a - 1) + c.key.substr(k) + "/" + u);
    };
    for (const std::string& w : weapons) weapon(w);
    if (assets.car) own(*assets.car);
    for (const auto& c : assets.laterCars) own(*c);
    for (const auto& [name, c] : assets.borrowed) vehicle(*c);
    for (const auto& [name, c] : assets.foes) vehicle(*c);
    for (const std::string& u : all)
        for (const std::string& w : weaponsOfUpgrade(decls, u)) weapon(w);
    if (assets.car)
        for (const std::string& m : carGadgetModels(decls)) out.insert(m);
    return out;
}

std::unique_ptr<GamePart> makeCarCombatPart() { return std::make_unique<CarCombatPart>(); }

}  // namespace rage::game
