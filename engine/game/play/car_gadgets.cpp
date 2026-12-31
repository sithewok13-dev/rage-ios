#include "engine/game/play/car_gadgets.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <map>

#include "engine/game/play/bomb_car.h"
#include "engine/game/play/car_combat.h"
#include "engine/game/play/inventory.h"
#include "engine/game/play/part.h"
#include "engine/game/play/projectile.h"
#include "engine/game/race/race_part.h"

namespace rage::game {
namespace {

using Kind = CarGadgetDef::Kind;

constexpr float kDt = 1.0f / kTicksPerSecond;
constexpr uint64_t kSound = 1ull << 47;

// The data does not say any of these but how far a bomb sees; they are by feel.
constexpr float kBetween = 0.7f;                                  // seconds between two uses
constexpr float kShieldFor = 10, kShieldRound = 100;  // seconds; how far out its plates are
constexpr float kOnceMore = 2;                        // so long before the end of a shield or of the gun one may have the next
constexpr int kPlates = 4;
constexpr float kMineSleeps = 0.7f, kMineFor = 90, kMineNear = 150;  // until it is live; until it is gone; how near one comes
constexpr float kBombFor = 20, kBombNear = 120, kBombSpeed = 100 * kMilesPerHour;
constexpr float kGunFor = 30, kGunSees = 4500, kGunHigh = 105, kGunAside = 75;
constexpr float kGunBurst = 1.4f, kGunRests = 0.6f;
constexpr float kShockUp = 620, kShockDamage = 9000;
constexpr size_t kMostMines = 12, kMostBombs = 9;  // twice as many in a race
constexpr int kBombsAtOnce = 3;  // the data only speaks of several

// How the others in a race use theirs is a guess, the data only says that they have them: mines for whoever is close
// behind, the shield when they have just been hit and are no longer whole, bombs for whoever is before them.
constexpr float kRivalWaits = 7, kRivalWaitsMost = 18;  // seconds between two things
constexpr float kFollowsFrom = 300, kFollowsTo = 1300, kFollowsAside = 220;
constexpr float kRivalShields = 0.4f, kRivalShieldRests = 30;  // of its health; seconds between two, or nobody could ever stop who is ahead

const struct {
    const char* item;
    Kind kind;
} kKinds[] = {{"vehicle/quickuse/stickybomb", Kind::Mine}, {"vehicle/quickuse/shield", Kind::Shield}, {"vehicle/quickuse/roverbomb", Kind::Bomb},
              {"vehicle/quickuse/hoverturret", Kind::Gun}, {"vehicle/quickuse/aftershocker", Kind::Shock}};

float flatLength(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

// A model with joints that is somewhere by itself.
struct Shown {
    const CharacterModel* model = nullptr;
    ClipPlayer player;

    void set(Game& g, const std::string& name, const char* alias, bool loop) {
        model = name.empty() ? nullptr : g.assets().model(name);
        if (!name.empty() && !model) g.log("no picture of " + name);
        if (!model || !alias || !g.assets().anims) return;
        if (std::shared_ptr<const AnimClip> clip = g.assets().anims(model->model.def, alias, 0)) player.play(std::move(clip), loop, 0);
    }
    void draw(DynamicFrame& frame, const Mat4& at, Vec4 tint = {1, 1, 1, 1}) {
        if (!model || model->mesh == kNone) return;
        const Skeleton& s = model->model.skeleton;
        Pose pose = s.bind;
        if (player.clip()) player.pose(s, pose);
        std::vector<JointMatrix> joints, palette;
        modelMatrices(s, pose, joints);
        skinningPalette(s, joints, palette);
        DynamicInstance& i = frame.add(model->mesh, at);
        i.tint = tint;
        frame.pose(i, palette.data(), palette.size());
    }
};

struct Mine {
    CarGadgetDef def;
    EntityId by = kNoEntity;
    Shown shown;
    Vec3 at, normal{0, 0, 1};
    float yaw = 0, age = 0, fall = 0;
};

struct Bomb {
    Bomb(const CarGadgetDef& d, EntityId whose, GameAssets::Car& what, const BcmModel& level)
        : def(d), by(whose), kind(what), floor(bomb_car::floorOf(what.spec)), spec(fast(what.spec, floor)), ground(level), vehicle(spec, ground) {}
    static VehicleSpec fast(const VehicleSpec& s, float floor) {
        VehicleSpec out = bomb_car::raised(s, floor);
        out.maxSpeed = std::max(out.maxSpeed, kBombSpeed);
        return out;
    }
    CarGadgetDef def;
    EntityId by = kNoEntity;
    GameAssets::Car& kind;
    float floor;
    EntityId after = kNoEntity;
    VehicleSpec spec;
    VehicleGround ground;
    Vehicle vehicle;
    float age = 0, stuck = 0;
};

struct Gun {
    CarGadgetDef def;
    VehicleWeaponDef weapon;
    Shown shown;
    Vec3 at, before, velocity;
    float yaw = 0, yawBefore = 0, pitch = 0, age = 0, wait = 0, phase = 0;
    int look = 0;
    Game::Mark target;
};

// Somebody else in a race.
struct Rival {
    CarCombat::Racer who;
    std::map<std::string, int> stock;
    float wait = 0, shield = 0, rests = 0, health = 1;
};

class CarGadgetPart : public CarGadgets {
public:
    const char* name() const override { return "vehicle gadgets"; }

    void step(Game& g, const GameInput& in) override {
        const bool use = in.throwItem && !useHeld_, next = in.nextThrowable && !nextHeld_;
        useHeld_ = in.throwItem, nextHeld_ = in.nextThrowable;
        wait_ -= kDt, shield_ = std::max(0.0f, shield_ - kDt);
        const bool here = g.playerAlive() && g.driving() && g.phase() == Game::Phase::Playing && may(g);
        for (size_t i = 0; i < rivals_.size(); ++i) act(g, i);
        if (here) {
            choose(g, next);
            if (use && wait_ <= 0 && !chosen_.empty()) useIt(g);
        }
        if (shield_ > 0) {
            if (!here || shield_ <= kDt) shield_ = 0, g.silence(kSound), g.log("the shield is gone");
        }
        if (shell_.player.clip()) shell_.player.update(kDt);
        for (size_t i = 0; i < mines_.size();)
            if (lie(g, mines_[i])) ++i;
            else mines_.erase(mines_.begin() + std::ptrdiff_t(i));
        for (size_t i = 0; i < bombs_.size();)
            if (roll(g, *bombs_[i])) ++i;
            else bombs_.erase(bombs_.begin() + std::ptrdiff_t(i));
        if (gun_ && !fly(g, *gun_, here)) {
            g.silence(kSound + 1);
            g.sound(gun_->def.endSound, gun_->at);
            for (int i = 0; i < 5; ++i) g.puff(gun_->at, {g.looks(-40, 40), g.looks(-40, 40), g.looks(10, 60)}, 40, {0.25f, 0.25f, 0.25f, 0.7f}, g.looks(0.6f, 1.2f));
            gun_.reset();
        }
    }

    // Asked before the vehicle takes it.
    bool shield(Game& g, float, Vec3 from, EntityId) override {
        if (shield_ <= 0 || !g.car()) return false;
        const Vec3 middle = g.car()->vehicle.middle();
        g.glow(middle + normalize(from - middle, {0, 0, 1}) * 70, 46, {0.35f, 0.7f, 1, 0.8f}, 0.18f);
        return true;
    }

    void hud(const Game& g, HudState& h) override {
        if (!g.driving()) return;
        h.throwable.clear(), h.throwables = h.throwableKinds = 0;
        if (!racing_ && Race::of(const_cast<Game&>(g))) return;
        for (const auto& k : kKinds) h.throwableKinds += have(g, k.item) > 0;
        const auto def = defs_.find(chosen_);
        if (def == defs_.end() || have(g, chosen_) == 0) return;
        h.throwable = g.assets().strings.get(def->second.name), h.throwables = have(g, chosen_);
        if (h.throwable.empty()) h.throwable = chosen_.substr(chosen_.rfind('/') + 1);
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        const auto dome = [&](const Vehicle& v, float left) {
            // It flickers when it is about to end.
            const bool on = left > 2 || std::fmod(left, 0.3f) > 0.12f;
            // The model is one plate that stands at the edge of a circle: some of them go round the vehicle.
            const CharacterModel* plate = on ? shell_.model : nullptr;
            const float size = plate ? kShieldRound / std::max(1.0f, plate->model.bindBounds.max.x) : 0;
            for (int i = 0; i < kPlates && plate; ++i)
                shell_.draw(frame, toMat4(toMatrix(v.pose(ahead))) * Mat4::rotationZ(left * 2.2f + 2 * kPi * float(i) / kPlates) * Mat4::scale({size, size, size}), {0.6f, 0.85f, 1, 1});
        };
        if (shield_ > 0 && g.car()) dome(g.car()->vehicle, shield_);
        for (const Rival& r : rivals_)
            if (r.shield > 0) dome(r.who.car->vehicle, r.shield);
        for (Mine& m : mines_) {
            m.shown.draw(frame, Mat4::translation(m.at) * Mat4::rotationZ(m.yaw));
            if (m.age > kMineSleeps && std::fmod(m.age, 1.0f) < 0.12f) frame.add(g.assets().effects.glow, Mat4::translation(m.at + Vec3{0, 0, 10}) * Mat4::scale({12, 12, 12})).tint = {1, 0.15f, 0.1f, 0.9f};
        }
        for (const auto& b : bombs_) {
            const size_t first = frame.world.size();
            b->kind.model.draw(b->vehicle, ahead, false, frame);
            for (size_t i = first; i < frame.world.size(); ++i) frame.world[i].transform = frame.world[i].transform * Mat4::translation({0, 0, -b->floor});
        }
        if (gun_) {
            const float yaw = gun_->yawBefore + std::remainder(gun_->yaw - gun_->yawBefore, 2 * kPi) * ahead;
            gun_->shown.draw(frame, Mat4::translation(lerp(gun_->before, gun_->at, ahead)) * Mat4::rotationZ(yaw) * toMat4(toMatrix(RigidTransform{axisAngle({0, 1, 0}, -gun_->pitch), {}})) * Mat4::scale({2, 2, 2}));
        }
    }

    void race(Game& g, const std::vector<RaceDef::Item>& items) override {
        racing_ = true, stock_.clear(), rivals_.clear(), mines_.clear(), bombs_.clear(), chosen_.clear();
        if (shield_ > 0) shield_ = 0, g.silence(kSound);
        wait_ = 0;
        for (const RaceDef::Item& i : items)
            if (find(g, i.item)) stock_[i.item] += i.count;
            else g.log("nobody can use " + i.item);
        if (CarCombat* c = CarCombat::of(g))
            for (CarCombat::Racer& r : c->racers()) {
                Rival one;
                one.who = std::move(r), one.wait = g.random(kRivalWaits, kRivalWaitsMost);
                for (const RaceDef::Item& i : items)
                    if (!i.playerOnly && find(g, i.item)) one.stock[i.item] += i.count;
                rivals_.push_back(std::move(one));
            }
    }
    int left(size_t racer, const std::string& item) const override {
        if (racer > rivals_.size()) return 0;
        const std::map<std::string, int>& all = racer == 0 ? stock_ : rivals_[racer - 1].stock;
        const auto it = all.find(item);
        return it == all.end() ? 0 : it->second;
    }

    // What lies and flies about is gone after a pause; the shield's time and the choice are not worth more.
    void state(StateIo& io) override {
        io.io(chosen_);
        // It is the same vehicle in every level; the first of these is of earlier versions. In a race he has others.
        if (io.reading() || !story_ || racing_) return;
        StateIo own;
        own.io(chosen_);
        story_->extras()[kWithHim] = std::move(own.bytes());
    }
    void begin(Game& g) override {
        story_ = g.story();
        if (!story_) return;
        const auto it = story_->extras().find(kWithHim);
        if (it == story_->extras().end()) return;
        StateIo io(it->second);
        std::string chosen;
        io.io(chosen);
        if (!io.failed()) chosen_ = chosen;
    }

private:
    static constexpr const char* kWithHim = "vehicle gadget with him";
    Story* story_ = nullptr;
    const CarGadgetDef* find(Game& g, const std::string& item) {
        const auto [it, fresh] = defs_.try_emplace(item);
        if (fresh && !readCarGadget(*g.assets().decls, item, it->second)) it->second.item.clear();
        return it->second.item.empty() ? nullptr : &it->second;
    }

    int have(const Game& g, const std::string& item) const { return racing_ ? left(0, item) : g.inventory().count(item); }
    bool may(Game& g) const {
        const Race* race = Race::of(g);
        return !race || (racing_ && race->phase() == Race::State::Running && CarCombat::of(g) && !CarCombat::of(g)->wrecked(0));
    }

    void choose(Game& g, bool next) {
        const auto has = [&](const std::string& item) { return !item.empty() && have(g, item) > 0 && find(g, item); };
        if (!next && has(chosen_)) return;
        constexpr size_t n = std::size(kKinds);
        size_t at = n - 1;
        for (size_t i = 0; i < n; ++i)
            if (chosen_ == kKinds[i].item) at = i;
        for (size_t i = 1; i <= n; ++i)
            if (const std::string item = kKinds[(at + i) % n].item; has(item)) return void(chosen_ = item);
        chosen_.clear();
    }

    void useIt(Game& g) {
        const CarGadgetDef def = *find(g, chosen_);
        const Vehicle& v = g.car()->vehicle;
        GameAssets::Car* toy = def.kind == Kind::Bomb ? toyOf(g) : nullptr;
        if (def.kind == Kind::Bomb && !toy) return;
        // It would be gone for nothing: there is only one of these at a time.
        if ((def.kind == Kind::Shield && shield_ > kOnceMore) || (def.kind == Kind::Gun && gun_ && gun_->age < kGunFor - kOnceMore)) {
            wait_ = kBetween;
            return g.message({}, def.kind == Kind::Shield ? "The shield is still up" : "The hover turret still flies along", 1.5f);
        }
        VehicleWeaponDef weapon;
        if (def.kind == Kind::Gun && !readVehicleWeapon(*g.assets().decls, def.weapon, weapon)) return;
        if (racing_) {
            if (int& n = stock_[def.item]; n-- <= 0) return void(n = 0);
        } else if (!g.spend(def.item, 1)) {
            return;
        }
        wait_ = kBetween;
        g.log("used " + def.item);
        g.sound(def.sound, g.playerEye(), def.kind == Kind::Shield ? kSound : kSound + 2);  // that of a shield goes on until it is gone
        const EntityId me = g.world().player();
        switch (def.kind) {
        case Kind::Mine: drop(g, def, v, me); break;
        case Kind::Shield:
            shield_ = kShieldFor;
            shell(g, def);
            if (CarCombat* c = CarCombat::of(g)) c->guard(0, kShieldFor);
            break;
        case Kind::Shock: {
            const Vec3 at = v.middle();
            g.glow(at, def.reach * 0.9f, {0.35f, 0.6f, 1, 0.8f}, 0.45f), g.glow(at, def.reach * 0.35f, {1, 1, 1, 0.9f}, 0.25f);
            if (CarCombat* c = CarCombat::of(g)) c->fling(g, at, def.reach, kShockUp, kShockDamage);
            break;
        }
        case Kind::Bomb: send(g, def, *toy, v, me); break;
        case Kind::Gun:
            gun_ = std::make_unique<Gun>();
            gun_->def = def, gun_->weapon = weapon;
            gun_->at = gun_->before = v.middle() + Vec3{0, 0, 60}, gun_->yaw = gun_->yawBefore = v.yaw(), gun_->velocity = v.velocity();
            gun_->shown.set(g, def.model, nullptr, false);
            if (!def.humSound.empty()) g.sound({SoundCue::Kind::Play, def.humSound, gun_->at, true, kSound + 1, {}, true, -8});
            break;
        }
    }

    void shell(Game& g, const CarGadgetDef& def) {
        shell_ = {};
        shell_.set(g, def.model, "mp_quickuse/mp_shield_spin", true);
    }
    static Vec3 behind(const Vehicle& v) { return v.middle() - v.forward() * 85; }
    void drop(Game& g, const CarGadgetDef& def, const Vehicle& v, EntityId by) {
        if (mines_.size() >= kMostMines * (racing_ ? 2 : 1)) mines_.erase(mines_.begin());
        Mine m;
        m.def = def, m.by = by, m.at = behind(v), m.yaw = v.yaw();
        m.shown.set(g, def.model, "shared/extend_mine_legs", false);
        mines_.push_back(std::move(m));
    }
    void send(Game& g, const CarGadgetDef& def, GameAssets::Car& toy, const Vehicle& v, EntityId by) {
        const Vec3 back = behind(v);
        const Game::Mark to = nearest(enemies(g, by), back, def.sees);
        const float yaw = to.entity == kNoEntity ? v.yaw() : std::atan2(to.at.y - back.y, to.at.x - back.x);
        for (int i = 0; i < kBombsAtOnce && bombs_.size() < kMostBombs * (racing_ ? 2 : 1); ++i) {
            auto b = std::make_unique<Bomb>(def, by, toy, g.assets().solids.model());
            b->vehicle.place(back + Vec3{-std::sin(v.yaw()), std::cos(v.yaw()), 0} * (45.0f * float(i - kBombsAtOnce / 2)) - Vec3{0, 0, 20}, yaw);
            bombs_.push_back(std::move(b));
        }
    }

    void act(Game& g, size_t index) {
        Rival& r = rivals_[index];
        CarCombat* c = CarCombat::of(g);
        const Race* race = Race::of(g);
        r.shield = std::max(0.0f, r.shield - kDt), r.rests -= kDt;
        if (!c || !race || race->phase() != Race::State::Running || c->wrecked(index + 1)) return void(r.shield = 0);
        const float health = c->health(index + 1);
        const bool hit = health < r.health;
        r.health = health;
        const Vehicle& v = r.who.car->vehicle;
        const auto take = [&](const char* item) -> const CarGadgetDef* {
            const auto it = r.stock.find(item);
            const CarGadgetDef* def = it != r.stock.end() && it->second > 0 ? find(g, item) : nullptr;
            if (!def) return nullptr;
            --it->second;
            r.wait = g.random(kRivalWaits, kRivalWaitsMost);
            g.log(r.who.name + " used " + item);
            g.sound(def->sound, v.middle(), uint64_t(r.who.entity));
            return def;
        };
        if (hit && health < kRivalShields && r.rests <= 0)
            if (const CarGadgetDef* def = take("vehicle/quickuse/shield")) {
                r.shield = kShieldFor, r.rests = kRivalShieldRests, c->guard(index + 1, kShieldFor);
                if (!shell_.model) shell(g, *def);
            }
        if ((r.wait -= kDt) > 0) return;
        r.wait = 0.25f;
        bool follows = false, before = false;
        for (const Game::Mark& m : enemies(g, r.who.entity)) {
            const Vec3 to = rotate(conjugate(v.pose().rotation), m.at - v.middle());
            follows |= to.x < -kFollowsFrom && to.x > -kFollowsTo && std::fabs(to.y) < kFollowsAside;
            before |= to.x > 600 && to.x < 6000 && std::fabs(to.y) < to.x;
        }
        if (follows)
            if (const CarGadgetDef* def = take("vehicle/quickuse/stickybomb")) return drop(g, *def, v, r.who.entity);
        if (GameAssets::Car* toy = before ? toyOf(g) : nullptr)
            if (const CarGadgetDef* def = take("vehicle/quickuse/roverbomb")) send(g, *def, *toy, v, r.who.entity);
    }

    // The bomb car of the workbench is there in every level; the one of the open country may be.
    static GameAssets::Car* toyOf(Game& g) {
        auto& all = g.assets().bombCars;
        for (const char* n : {"vehicle/special/rcbombcar_outside", "vehicle/special/rcbombcar"})
            if (const auto it = all.find(n); it != all.end() && it->second) return it->second.get();
        for (const auto& [name, car] : all)
            if (car) return car.get();
        return nullptr;
    }

    // Of the player, or of another one in a race: whoever is in it but himself.
    static std::vector<Game::Mark> enemies(Game& g, EntityId of) {
        std::vector<Game::Mark> all = g.marks();
        if (of != g.world().player()) {
            all.erase(std::remove_if(all.begin(), all.end(), [&](const Game::Mark& m) { return m.entity == of; }), all.end());
            const CarCombat* c = CarCombat::of(g);
            if (g.car() && c && !c->wrecked(0)) all.push_back({g.world().player(), g.car()->vehicle.middle(), g.car()->vehicle.velocity()});
            return all;
        }
        for (const std::unique_ptr<Bandit>& b : g.bandits()) {
            const Entity* e = g.world().get(b->entity());
            if (e && e->present() && !b->dead() && !b->friendly()) all.push_back({b->entity(), b->chest(), {}});
        }
        return all;
    }
    static Game::Mark nearest(const std::vector<Game::Mark>& all, Vec3 to, float within) {
        Game::Mark best;
        for (const Game::Mark& m : all)
            if (const float d = length(m.at - to); d < within) within = d, best = m;
        return best;
    }

    // With more of it for whoever is right there.
    void goOff(Game& g, const CarGadgetDef& def, Vec3 at, EntityId by) {
        ProjectileDef p;
        if (!readProjectile(*g.assets().decls, def.projectile, p)) return;
        if (by == g.world().player()) p.blastOnPlayer = 0;  // he has just let go of it
        p.blastHarm |= kHarmExplosion;
        if (CarCombat* c = CarCombat::of(g)) c->fling(g, at, kMineNear * 1.3f, 260, p.damage, by);
        g.explode(p, at + Vec3{0, 0, 12}, by);
    }

    bool lie(Game& g, Mine& m) {
        m.age += kDt;
        if (m.shown.player.clip()) m.shown.player.update(kDt);
        TraceHit hit;
        const float step = (m.fall += 1066 * kDt) * kDt;
        if (g.solids().trace(m.at + Vec3{0, 0, 8}, m.at - Vec3{0, 0, step}, kContentsSolid | kContentsVehicleClip, hit)) m.at = hit.position, m.fall = 0;
        else m.at.z -= step;
        if (m.age > kMineFor || m.fall > 4000) return false;
        if (m.age < kMineSleeps || nearest(enemies(g, m.by), m.at + Vec3{0, 0, 30}, kMineNear).entity == kNoEntity) return true;
        goOff(g, m.def, m.at, m.by);
        return false;
    }

    bool roll(Game& g, Bomb& b) {
        b.age += kDt;
        const Vec3 at = b.vehicle.middle();
        const std::vector<Game::Mark> all = enemies(g, b.by);
        Game::Mark to = nearest(all, at, b.def.sees);
        if (to.entity == kNoEntity)
            for (const Game::Mark& m : all)
                if (m.entity == b.after && length(m.at - at) < b.def.loses) to = m;
        b.after = to.entity;
        DriveInput in;
        in.engine = true;
        if (to.entity != kNoEntity) {
            const float far = length(to.at - at);
            const Vec3 way = to.at + to.velocity * clampf(far / kBombSpeed, 0, 0.7f) - at;
            const float off = std::remainder(std::atan2(way.y, way.x) - b.vehicle.yaw(), 2 * kPi);
            in.steer = clampf(-off * 2.2f, -1, 1);
            // At full speed it would only ever drive in circles.
            const float most = std::fabs(off) < 0.2f ? kBombSpeed : std::fabs(off) < 0.6f ? 650 : 240, speed = b.vehicle.speed();
            in.throttle = speed > most * 1.25f ? -1.0f : speed > most ? 0.0f : 1.0f;
            if (far < kBombNear) b.age = kBombFor;
        }
        b.stuck = in.throttle > 0 && flatLength(b.vehicle.velocity()) < 40 ? b.stuck + kDt : 0;
        if (b.stuck > 1.2f) {
            // Out of what holds it, with a hop.
            b.stuck = 0;
            b.vehicle.shove(at, Vec3{0, 0, 260} + b.vehicle.forward() * 120);
        }
        in.recover = b.vehicle.stuck();
        b.vehicle.step(in);
        if (b.age < kBombFor) return true;
        goOff(g, b.def, at, b.by);
        return false;
    }

    bool fly(Game& g, Gun& k, bool here) {
        k.age += kDt, k.before = k.at, k.yawBefore = k.yaw;
        if (!here || k.age > kGunFor) return false;
        const Vehicle& v = g.car()->vehicle;
        const Vec3 side{-std::sin(v.yaw()), std::cos(v.yaw()), 0};
        const Vec3 to = v.middle() + side * kGunAside + Vec3{0, 0, kGunHigh + 6 * std::sin(k.age * 2.3f)};
        // On a spring, so that it swings behind in the bends.
        k.velocity += ((to - k.at) * 60.0f + (v.velocity() - k.velocity) * 13.0f) * kDt;
        k.at += k.velocity * kDt;
        if (lengthSq(k.at - to) > 1500.0f * 1500) k.at = k.before = to, k.velocity = v.velocity();
        if (k.look-- <= 0) {
            k.look = 12;
            std::vector<Game::Mark> all = enemies(g, g.world().player());
            all.erase(std::remove_if(all.begin(), all.end(), [&](const Game::Mark& m) { return length(m.at - k.at) > kGunSees || !g.solids().sees(k.at, m.at); }), all.end());
            k.target = nearest(all, k.at, kGunSees);
        } else if (k.target.entity != kNoEntity) {
            k.target.at += k.target.velocity * kDt;
        }
        const Vec3 way = k.target.entity != kNoEntity ? k.target.at - k.at : v.forward() * 1000;
        const float off = std::remainder(std::atan2(way.y, way.x) - k.yaw, 2 * kPi), turn = 5 * kDt;
        k.yaw += clampf(off, -turn, turn);
        k.pitch += clampf(std::atan2(way.z, flatLength(way)) - k.pitch, -turn, turn);
        k.wait = k.wait > 0 ? k.wait - kDt : 0;
        if (k.target.entity == kNoEntity || std::fabs(off) > 0.15f) return k.phase = 0, true;
        if ((k.phase += kDt) > kGunBurst + kGunRests) k.phase = 0;
        if (k.phase > kGunBurst || k.wait > 1e-4f) return true;
        k.wait += std::max(0.05f, k.weapon.interval);
        const Vec3 aim = normalize(way, v.forward()), from = k.at + aim * 24 - Vec3{0, 0, 12};
        g.flash(from, 16);
        g.sound(k.weapon.fireSound, from, kSound + 3);
        if (CarCombat* c = CarCombat::of(g)) c->fire(g, k.weapon, from, aim);
        return true;
    }

    std::map<std::string, CarGadgetDef> defs_;
    std::string chosen_;
    std::map<std::string, int> stock_;  // in a race: what is left of what it hands out
    std::vector<Rival> rivals_;
    std::vector<Mine> mines_;
    std::vector<std::unique_ptr<Bomb>> bombs_;
    std::unique_ptr<Gun> gun_;
    Shown shell_;
    float shield_ = 0, wait_ = 0;
    bool useHeld_ = false, nextHeld_ = false, racing_ = false;
};

}  // namespace

bool readCarGadget(DeclLibrary& decls, const std::string& item, CarGadgetDef& out) {
    out = {};
    const auto kind = std::find_if(std::begin(kKinds), std::end(kKinds), [&](const auto& k) { return sameName(k.item, item); });
    const Field* d = kind == std::end(kKinds) ? nullptr : decls.find("vehiclequickuseitem", item);
    if (d) d = d->find("edit");
    if (!d) return false;
    out.kind = kind->kind, out.item = kind->item;
    out.name = d->text("displayName"), out.sound = d->text("useSound");
    const auto thing = [&](const std::string& name) -> const Field* {
        const Field* e = name.empty() ? nullptr : decls.entityDef(name);
        return e ? e->find("edit") : nullptr;
    };
    switch (out.kind) {
    case Kind::Shield: out.model = d->text("thirdPersonMD6"); break;
    case Kind::Shock: {
        const Field* damage = decls.find("damage", d->text("damageDecl"));
        out.reach = clampf(damage ? float(damage->number("edit.radius", 1000)) : 1000, 100, 4000);
        break;
    }
    case Kind::Mine: {
        // By way of the weapon that it is and what that is loaded with.
        const Field* weapon = decls.find("vehicleweapon", d->text("weaponDecl"));
        const Field* ammo = weapon ? decls.find("ammo", weapon->text("edit.initialAmmoDecl")) : nullptr;
        out.projectile = ammo ? ammo->text("edit.projectileDecl") : "";
        const Field* p = decls.find("projectile", out.projectile);
        if (const Field* e = p ? thing(p->text("edit.notHitscanInfo.entityDef")) : nullptr) out.model = e->text("renderModelInfo.model");
        if (!p) return false;
        break;
    }
    case Kind::Bomb:
        out.projectile = "projectile/vehicle/rcbomb";
        if (!decls.find("projectile", out.projectile)) return false;
        // The same words as those of the cars that guard a place.
        if (const Field* e = thing(d->text("entityDef")))
            for (const Field* g : e->list("setup.engage.guard")) {
                out.sees = clampf(float(g->number("engageDist", out.sees)), 0, 1e5f);
                out.loses = clampf(float(g->number("disengageDist", out.loses)), out.sees, 1e5f);
            }
        break;
    case Kind::Gun: {
        const Field* e = thing(d->text("entityDef"));
        if (!e) return false;
        out.model = e->text("renderModelInfo.model"), out.weapon = e->text("declWeapon");
        out.humSound = e->text("sound_thrusters"), out.endSound = e->text("sound_death");
        break;
    }
    }
    return true;
}

std::vector<std::string> carGadgetModels(DeclLibrary& decls) {
    std::vector<std::string> out;
    CarGadgetDef d;
    for (const auto& k : kKinds)
        if (readCarGadget(decls, k.item, d) && !d.model.empty()) out.push_back(lowerName(d.model));
    return out;
}

std::unique_ptr<GamePart> makeCarGadgetPart() { return std::make_unique<CarGadgetPart>(); }

}  // namespace rage::game
