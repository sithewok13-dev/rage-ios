// Guns on a stand.
//
// The player takes one with the use button and lets go of it with the same. He looks over it, turns it as far as it goes
// and fires for as long as he likes, but it gets hot, and one that is too hot has to cool down first.
//
// Nothing in the levels says who of his enemies fires one. They do what is at hand: somebody in a fight who is close to a
// free one that points about where the player is runs there and fires it in bursts, until the player is out of its arc for
// a while. Whoever falls leaves it to the next, or to the player.
#include "engine/game/play/weapon_mounted.h"

#include <algorithm>
#include <map>
#include <memory>

#include "engine/game/play/gun_fitting.h"
#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kStep = 1.0f / kTicksPerSecond;
// Chosen by feel.
constexpr Vec3 kEye{-46, 0, 10.5f};                   // of the player, from where the gun tilts
constexpr float kBehind = 40, kFurthest = 76;      // where one stands
constexpr float kLeftBehind = 200;                 // further away than this nobody is at the gun any more
constexpr float kFar = 8000;                       // where the crosshair points if there is nothing
constexpr float kAssistTo = 3000;
constexpr float kFov = 74;                         // degrees across a 16:9 picture
constexpr float kHireEvery = 0.5f, kLookEvery = 0.2f;  // seconds
constexpr float kLongestWay = 14;                  // seconds he may take to get there
constexpr float kArrived = 34;
constexpr float kGiveUp = 4, kForget = 12;         // seconds: out of the arc, and out of sight
constexpr float kClose = 500, kTurnRound = 0.7f;
constexpr float kNotAgain = 10;                    // seconds until the next one tries
constexpr float kMenFirst = 5, kMenSpread = 1.7f;  // degrees; at first, and once he has found the range
constexpr float kMenFind = 2.5f;                   // seconds of firing until then
constexpr float kMenInterval = 0.1f;               // seconds between their shots at least
constexpr float kMenPoint = 0.12f;                 // radians
constexpr float kWorst = 1.2f;                     // radians of tilt at most
constexpr size_t kMost = 128, kMostShields = 8;
constexpr Vec3 kPivot{0, 0, 57}, kMuzzle{52, 0, 60};   // without a model

// What the level and the use button tell it. The part below does the rest.
class GunLogic : public EntityLogic {
public:
    const char* prompt(World&, const Entity&) override { return free ? "Use the gun" : nullptr; }
    void use(World& w, Entity&, EntityId user) override { wanted = wanted || (free && user == w.player()); }

    bool free = false, wanted = false;
};
// The prison sends somebody for its gun, once.
class SendGunner : public EntityLogic {
public:
    void called(World& w, Entity&, EntityId) override {
        for (const char* name : {"turret_gunner_spawn", "turret_gunner_relay_disable"}) w.activateByName(name, w.player());
    }
};
GunLogic* logicOf(World& w, EntityId id) {
    Entity* e = w.get(id);
    return e ? dynamic_cast<GunLogic*>(e->logic.get()) : nullptr;
}

class MountedWeapon : public Target {
public:
    // Stops what comes from its side; holds a good deal, but not for ever.
    class Shield : public Target {
    public:
        const MountedWeapon* gun = nullptr;
        std::string model;
        uint32_t mesh = kNone;
        Aabb box;
        float health = 0;
        Mat4 at;

        bool there() const { return health > 0; }
        EntityId entity() const override { return gun->entity(); }
        Vec3 middle() const override { return transformPoint(at, (box.min + box.max) * 0.5f); }
        float radius() const override { return length(box.max - box.min) * 0.5f; }
        bool hostile() const override { return false; }
        bool hitBy(Vec3 a, Vec3 b, float& fraction, Vec3& normal) const override {
            if (!crossBox(box, localTo(at, a), localTo(at, b), fraction, normal)) return false;
            normal = normalize(transformVector(at, normal), {0, 0, 1});
            return true;
        }
        void struck(Game& g, const Harm& harm, Vec3, Vec3, EntityId) override {
            if (!there() || (health -= std::max(0.0f, harm.damage)) > 0) return;
            g.log("shield gone " + gun->name());
            for (int i = 0; i < 4; ++i) g.puff(middle(), {g.random(-90, 90), g.random(-90, 90), g.random(10, 90)}, 8, {1, 0.7f, 0.3f, 1}, 0.4f);
        }
    };

    MountedWeapon(Game& g, const Entity& e) : id_(e.id), name_(e.name) {
        const GameAssets& a = g.assets();
        spec_ = readMountedWeapon(*a.decls, e.fields);
        fitted_ = readWeapon(*a.decls, spec_.weapon, weapon_);
        if (!fitted_) g.log("no weapon " + spec_.weapon + " for " + name_);
        weapon_.hitscan = true, weapon_.automatic = true, weapon_.melee = false, weapon_.animPrefix = "rifle";
        weapon_.interval = clampf(weapon_.interval, 0.03f, 2);
        weapon_.lastShotSound.clear();
        shape_.model = a.model(spec_.model);
        if (shape_.model) shape_.yawJoint = shape_.model->model.skeleton.find("disk"), shape_.pitchJoint = shape_.model->model.skeleton.find("gun");
        else g.log("no model " + spec_.model + " for " + name_);
        std::vector<JointMatrix> rest;
        shape_.pose(nullptr, 0, {}, rest);
        if (shape_.pitchJoint >= 0) pivot_ = transformPoint(toMat4(rest[size_t(shape_.pitchJoint)]), {});
        const auto mesh = [&](const std::string& model) {
            const auto it = a.props.find(lowerName(model));
            // Without a picture nothing has a mesh.
            if (!model.empty() && shape_.model && shape_.model->mesh != kNone && (it == a.props.end() || it->second == kNone)) g.log("no model " + model + " for " + name_);
            return it == a.props.end() ? kNone : it->second;
        };
        if (spec_.health > 0) wreck_ = mesh(spec_.wreck);
        for (const MountedGunSpec::Shield& s : spec_.shields) {
            Shield& made = *shields_.emplace_back(std::make_unique<Shield>());
            made.gun = this, made.model = s.model, made.health = s.health, made.mesh = mesh(s.model);
            const std::shared_ptr<const SolidShape> shape = a.shapes ? a.shapes(s.model) : nullptr;
            made.box = shape ? shape->mesh.bounds() : Aabb{{-3, -16, -16}, {3, 16, 16}};
        }
        health_ = spec_.health;
        fireSound_ = g.nextSoundOwner(), turnSound_ = g.nextSoundOwner();
        hire_ = g.random(0, kHireEvery);
        place_ = placeOf(e);
    }

    void step(Game& g, const GameInput& in) {
        World& w = g.world();
        const Entity* e = w.get(id_);
        GunLogic* logic = logicOf(w, id_);
        before_ = at_;
        posed_ = false;
        if (!e || !logic || !e->present() || broken_) {
            if (logic) logic->free = logic->wanted = false;
            if (byPlayer_) letGo(g);
            if (man_ != kNoEntity) dismiss(g);
            return quiet(g);
        }
        place_ = placeOf(*e);
        const bool may = g.playerAlive() && !g.driving() && (g.phase() == Game::Phase::Playing || g.phase() == Game::Phase::Complete);
        if (std::exchange(logic->wanted, false) && may && !byPlayer_) take(g, in);
        else if (byPlayer_ && (leaving_ || !may || length(g.playerFeet() - e->origin) > kLeftBehind)) letGo(g);
        if (byPlayer_) byPlayer(g, in);
        else if (man_ != kNoEntity) byMan(g);
        else idle(g);
        // Nobody else gets to a gun that somebody is at.
        logic->free = !byPlayer_ && !seated_ && spec_.forPlayer && fitted_;
        // The motor.
        still_ = std::fabs(turnBetween(before_.yaw, at_.yaw)) + std::fabs(at_.pitch - before_.pitch) > 0.15f * kStep ? 0 : still_ + kStep;
        if (still_ == 0 && !humming_) humming_ = true, g.sound(spec_.turning, pivot(), turnSound_, "motor");
        if (humming_ && still_ > 0.2f) humming_ = false, g.silence(turnSound_);
        smoke(g);
    }

    const GameView* seat(float ahead) {
        if (!byPlayer_) return nullptr;
        const Bearing now = between(ahead);
        const Mat4 turn = Mat4::rotationZ(now.yaw);
        const Vec3 dir = transformVector(place_, forwardFromAngles(now.yaw, now.pitch));
        // It turns about the stand and looks over the gun; tilting moves the eye less than the gun.
        const Vec3 off = transformVector(turn, {kEye.x * room_ * std::cos(now.pitch * 0.7f), 0, kEye.z + kEye.x * room_ * std::sin(now.pitch * 0.7f)});
        view_.eye = transformPoint(place_, pivot_ + off);
        const Bearing look = bearingOf(dir);
        view_.yaw = look.yaw, view_.pitch = clampf(look.pitch + shake_ * 0.004f, -1.5f, 1.5f);
        view_.fovY = 2 * std::atan(std::tan(radians(kFov) / 2) * 9 / 16);
        return &view_;
    }

    void hud(HudState& h) const {
        if (!byPlayer_) return;
        h.prompt = "Let go";
        h.weapon = heat_.over ? "Too hot" : "Mounted gun", h.heat = heat_.share();
        h.charge = h.lock = 0, h.scope = false, h.scopeLevels = 0;
        h.fists = true, h.weapons = 0, h.ammo.clear(), h.ammoKinds = 0, h.clip = h.reserve = 0;
        h.throwable.clear(), h.throwables = h.throwableKinds = 0;
        h.reloading = h.crouching = false, h.aim = 0, h.spread = weapon_.spread;
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) {
        const Entity* e = g.world().get(id_);
        if (!e || !e->present()) return;
        const Mat4 place = placeOf(*e);
        if (broken_) {
            if (wreck_ != kNone) frame.add(wreck_, place);
            return;
        }
        const Bearing now = between(ahead);
        std::vector<JointMatrix> joints;
        shape_.pose(nullptr, 0, now, joints);
        const float hot = heat_.over ? 1 : heat_.share() * 0.5f;
        shape_.draw(frame, place, joints, {1 + hot * 0.5f, 1, 1, 1});
        for (const auto& s : shields_)
            if (s->there() && s->mesh != kNone) frame.add(s->mesh, place * shape_.tag(joints, s->model.c_str(), "default", now, pivot_));
    }

    void targets(Game& g, std::vector<Target*>& out) {
        const Entity* e = g.world().get(id_);
        // Only what the player can shoot at now is worth working out where it is.
        if (!e || !e->present() || broken_ || length(g.playerEye() - e->origin) > kFar) return;
        if (spec_.health > 0) out.push_back(this);
        if (shields_.empty() || byPlayer_) return;  // he is behind them
        poseNow();
        for (const auto& s : shields_)
            if (s->there()) s->at = place_ * shape_.tag(joints_, s->model.c_str(), "default", at_, pivot_), out.push_back(s.get());
    }

    // ---- Target: only those that the level gives health.
    EntityId entity() const override { return id_; }
    const std::string& name() const { return name_; }
    Vec3 middle() const override { return pivot(); }
    float radius() const override { return 60; }
    bool hostile() const override { return seated_; }
    bool hitBy(Vec3 a, Vec3 b, float& fraction, Vec3& normal) const override {
        const Vec3 p = localTo(place_, a), q = localTo(place_, b);
        if (!crossBox({{-26, -26, 0}, {26, 26, pivot_.z + 14}}, p, q, fraction, normal)) return false;
        normal = normalize(a - b, {0, 0, 1});
        return true;
    }
    void struck(Game& g, const Harm& harm, Vec3, Vec3, EntityId by) override {
        if (broken_ || byPlayer_ || (health_ -= std::max(0.0f, harm.damage)) > 0) return;
        broken_ = true, health_ = 0;
        g.log("destroyed " + name_);
        g.flash(pivot(), 170), g.glow(pivot(), 140, {1, 0.55f, 0.2f, 1}, 0.35f);
        for (int i = 0; i < 6; ++i) g.puff(pivot(), {g.random(-50, 50), g.random(-50, 50), g.random(20, 80)}, g.random(40, 80), {0.16f, 0.15f, 0.14f, 0.8f}, g.random(0.8f, 1.6f));
        g.world().emit(Event::Type::Died, id_, by);
    }

    // ---- Saving.
    struct Saved {
        bool byPlayer = false, seated = false, told = false, broken = false, over = false;
        std::string man;
        float yaw = 0, pitch = 0, heat = 0, health = 0;
        std::vector<std::string> gone;  // shields, by number
        void io(StateIo& io) {
            io.io(byPlayer), io.io(seated), io.io(told), io.io(broken), io.io(over), io.io(man), io.io(yaw), io.io(pitch), io.io(heat), io.io(health), io.io(gone);
        }
    };
    Saved save(World& w) const {
        Saved s;
        s.byPlayer = byPlayer_, s.seated = seated_, s.told = told_, s.broken = broken_, s.over = heat_.over;
        if (const Entity* e = seated_ ? w.get(man_) : nullptr) s.man = e->name;
        s.yaw = at_.yaw, s.pitch = at_.pitch, s.heat = heat_.heat, s.health = health_;
        for (size_t i = 0; i < shields_.size(); ++i)
            if (!shields_[i]->there()) s.gone.push_back(std::to_string(i));
        return s;
    }
    void restore(Game& g, const Saved& s) {
        told_ = s.told, broken_ = s.broken && spec_.health > 0;
        health_ = broken_ ? 0 : clampf(s.health, std::min(1.0f, spec_.health), spec_.health);
        for (size_t i = 0; i < shields_.size(); ++i)
            if (std::find(s.gone.begin(), s.gone.end(), std::to_string(i)) != s.gone.end()) shields_[i]->health = 0;
        aim({std::remainder(clampf(s.yaw, -kPi, kPi), 2 * kPi), clampf(s.pitch, -kWorst, kWorst)}, spec_.yaw);
        before_ = at_;
        heat_ = spec_.heat;
        heat_.heat = clampf(s.heat, 0, heat_.most), heat_.over = s.over && heat_.most > 0;
        if (broken_ || !fitted_) return;
        if (s.byPlayer && spec_.forPlayer && g.playerAlive() && !g.driving() && length(g.playerFeet() - Vec3{place_.m[12], place_.m[13], place_.m[14]}) < kLeftBehind) {
            byPlayer_ = held_ = true;
            face(g, {});
        } else if (const Entity* e = s.seated ? g.world().find(s.man) : nullptr) {
            Bandit* who = g.banditAt(e->id);
            if (!who || who->dead() || !e->present()) return;
            man_ = e->id, seated_ = true, phase_ = 0, reached_ = who->feet(), outside_ = unseen_ = 0;
            readClips(g, *e);
            heat_.perSecond = spec_.heatOfMen.perSecond, heat_.cooling = spec_.heatOfMen.cooling;
            who->arm(weapon_, "");
            who->sit(g, standAt(g, kBehind), yawNow(), true);
        }
    }

    bool byPlayer() const { return byPlayer_; }
    EntityId man() const { return man_; }

private:
    Vec3 pivot() const { return transformPoint(place_, pivot_); }
    Vec3 direction(Bearing b) const { return normalize(transformVector(place_, forwardFromAngles(b.yaw, b.pitch))); }
    float yawNow() const { return bearingOf(direction({at_.yaw, 0})).yaw; }
    Bearing between(float ahead) const { return {before_.yaw + turnBetween(before_.yaw, at_.yaw) * ahead, before_.pitch + (at_.pitch - before_.pitch) * ahead}; }
    void poseNow() {
        if (!posed_) shape_.pose(nullptr, 0, at_, joints_), posed_ = true;
    }
    Vec3 muzzle() {
        poseNow();
        return transformPoint(place_ * shape_.tag(joints_, "_info", "muzzle", at_, kMuzzle), {});
    }
    void aim(Bearing to, float most) {
        at_.yaw = most >= kPi - 0.01f ? std::remainder(to.yaw, 2 * kPi) : clampf(to.yaw, -most, most);
        at_.pitch = clampf(to.pitch, -spec_.pitch, spec_.pitch);
        posed_ = false;
    }
    // On the ground behind it.
    Vec3 standAt(Game& g, float behind) const {
        const float c = std::cos(at_.yaw), s = std::sin(at_.yaw);
        return Bandit::standing(g, transformPoint(place_, {pivot_.x - c * behind, pivot_.y - s * behind, 0}));
    }

    // ---- The trigger.
    void fireLoop(Game& g, bool on) {
        if (on == roars_) return;
        roars_ = on;
        if (on) {
            if (weapon_.shotSound.empty()) g.sound(spec_.firing, pivot(), fireSound_, "fire");
        } else {
            g.silence(fireSound_);
            g.sound(spec_.stopped, pivot(), fireSound_);
        }
    }
    void getHot(Game& g, bool fires) {
        if (!heat_.step(kStep, fires)) return;
        g.sound(spec_.overheated, pivot(), fireSound_);
        g.log("too hot " + name_);
    }
    void smoke(Game& g) {
        if (!heat_.over || (puff_ -= kStep) > 0) return;
        puff_ = 0.12f;
        g.puff(muzzle(), {g.random(-6, 6), g.random(-6, 6), 40}, 12, {0.6f, 0.6f, 0.6f, 0.4f}, 1.1f);
    }
    void quiet(Game& g) {
        fireLoop(g, false);
        if (std::exchange(humming_, false)) g.silence(turnSound_);
    }

    // ---- The player.
    void take(Game& g, const GameInput& in) {
        if (man_ != kNoEntity) dismiss(g);
        byPlayer_ = true, held_ = true, leaving_ = false, wait_ = 0.15f, shake_ = 0;
        heat_.perSecond = spec_.heat.perSecond, heat_.cooling = spec_.heat.cooling, heat_.most = spec_.heat.most, heat_.ready = spec_.heat.ready;
        g.log("takes " + name_);
        g.sound(spec_.used, pivot());
        // He looks where it points, or it where he looks if it goes that far.
        const float turn = lookScale(g);
        const Bearing to = bearingOf(localDirection(forwardFromAngles(g.yaw() + in.yaw * turn, g.pitch())));
        aim(to, spec_.yaw);
        face(g, in);
        beside_ = {1e9f, 0, 0};
    }
    void letGo(Game& g) {
        byPlayer_ = leaving_ = false;
        quiet(g);
        g.log("lets go of " + name_);
    }
    Vec3 localDirection(Vec3 d) const { return localTo(place_, d + Vec3{place_.m[12], place_.m[13], place_.m[14]}); }
    static float lookScale(const Game& g) { return 1 + (g.gun().zoomTurn() - 1) * g.gun().zoom(); }
    // Game adds what is in `in` after this.
    void face(Game& g, const GameInput& in) {
        const Bearing look = bearingOf(direction(at_));
        const float turn = lookScale(g);
        g.face(std::remainder(look.yaw - in.yaw * turn, 2 * kPi), look.pitch - in.pitch * turn);
    }
    void byPlayer(Game& g, const GameInput& in) {
        const float turn = lookScale(g);
        aim(bearingOf(localDirection(forwardFromAngles(g.yaw() + in.yaw * turn, clampf(g.pitch() + in.pitch * turn, -1.5f, 1.5f)))), spec_.yaw);
        stand(g);
        face(g, in);
        // His head stays on this side of a wall behind him.
        const Vec3 over = pivot() + Vec3{0, 0, kEye.z}, back = -direction({at_.yaw, at_.pitch * 0.7f});
        TraceHit wall;
        room_ = g.solids().trace(over, over + back * (-kEye.x + 8), kShotContents, wall) ? clampf((length(wall.position - over) - 8) / -kEye.x, 0.25f, 1) : 1;
        // The next press lets go, once Game has seen this one.
        if (in.use && !held_) leaving_ = true;
        held_ = in.use;

        const bool fires = in.fire && !heat_.over && !leaving_;
        wait_ = std::max(wait_ - kStep, -kStep);
        shake_ *= 0.8f;
        fireLoop(g, fires);
        if (fires) {
            for (int n = 0; wait_ <= 0 && n < 4; ++n) wait_ += weapon_.interval, shoot(g);
            if ((noise_ -= kStep) <= 0) noise_ = 0.4f, g.noise(pivot(), 2200, nullptr);
        }
        getHot(g, fires);
    }
    void shoot(Game& g) {
        const Vec3 from = muzzle(), eye = seat(1)->eye, ahead = direction(at_);
        // To what is in the middle of the picture, though the gun is below it.
        const Vec3 start = eye + ahead * std::max(0.0f, dot(from - eye, ahead)), end = start + ahead * kFar;
        TraceHit wall;
        const Vec3 stop = g.solids().trace(start, end, kShotContents, wall) ? wall.position : end;
        BodyHit body;
        Game::TargetHit thing;
        float f = 1;
        if (g.bodyOn(start, stop, body, kNoEntity)) f = body.fraction;
        if (g.targetOn(start, stop, thing)) f = std::min(f, thing.fraction);
        const Vec3 at = lerp(start, stop, f);
        Vec3 dir = dot(at - from, ahead) > 40 ? normalize(at - from) : ahead;
        dir = g.assisted(from, dir, 1, kAssistTo);
        const Vec3 met = g.fireRays(weapon_, from, dir, weapon_.spread);
        if (++shots_ % 2 == 0 || weapon_.interval > 0.05f) g.tracer(from, met);
        g.flash(from, g.random(18, 30));
        if (!weapon_.shotSound.empty()) g.sound(weapon_.shotSound, from, fireSound_);
        shake_ = g.random(-1, 1);
    }
    // His body goes round with the gun, where there is room for it.
    void stand(Game& g) {
        const float c = std::cos(at_.yaw), s = std::sin(at_.yaw);
        const Vec3 want = transformPoint(place_, {pivot_.x - c * kBehind, pivot_.y - s * kBehind, 0});
        if (length(want - beside_) < 6) return;
        beside_ = want;
        const LevelSolids::Query solid(g.solids(), Mover::Player, g.world().player());
        const Capsule body{16, Game::kStandHeight};
        for (float behind = kBehind; behind <= kFurthest; behind += 12) {
            const Vec3 feet = standAt(g, behind) + Vec3{0, 0, 1};
            Contact c1;
            if (solid.deepest(body, feet, 1, c1) || !solid.support(body, feet, 18, 0.7f)) continue;
            // Not to the other side of a wall.
            if (!g.solids().sees(feet + Vec3{0, 0, 60}, pivot() + Vec3{0, 0, 12})) continue;
            return g.placePlayer(feet, g.yaw());
        }
    }

    // ---- His enemies.
    bool inReach(Vec3 player, float slack) const {
        const Vec3 d = localTo(place_, player) - pivot_;
        const float far = length(d);
        return far > spec_.minRange * (1 - slack) && far < spec_.maxRange * (1 + slack) && std::fabs(bearingOf(d).yaw) < spec_.yawOfMen + slack && std::fabs(bearingOf(d).pitch) < spec_.pitch + slack;
    }
    static Vec3 aimAt(const Game& g) { return g.playerFeet() + (g.playerEye() - g.playerFeet()) * 0.7f; }
    void idle(Game& g) {
        fireLoop(g, false);
        getHot(g, false);
        if ((hire_ -= kStep) > 0) return;
        hire_ = kHireEvery;
        if (!fitted_ || spec_.maxRange <= 0 || spec_.reserve <= 0 || !g.playerAlive() || g.driving() || g.phase() != Game::Phase::Playing) return;
        const Vec3 at = pivot(), player = g.playerFeet();
        const float far = length(player - at);
        if (!inReach(aimAt(g), 0)) return;
        Bandit* best = nullptr;
        float least = spec_.reserve;
        for (const std::unique_ptr<Bandit>& b : g.bandits()) {
            const float way = length(b->feet() - at);
            if (way > least || way * (1 + spec_.hurry) > far || std::fabs(b->feet().z - place_.m[14]) > 250) continue;
            const Entity* e = g.world().get(b->entity());
            if (!e || !e->present() || !willing(g, *b, *e)) continue;
            best = b.get(), least = way;
        }
        // It is no use where nobody can be seen from it.
        if (!best || !(g.solids().sees(at + Vec3{0, 0, 14}, g.playerEye()) || g.solids().sees(at + Vec3{0, 0, 14}, aimAt(g)))) return;
        man_ = best->entity(), seated_ = false, phase_ = 0;
        g.log("goes to " + name_ + ": " + g.world().get(man_)->name);
    }
    static bool willing(Game& g, const Bandit& b, const Entity& e) {
        using S = Bandit::State;
        const S s = b.state();
        if (s != S::Chase && s != S::Shoot && s != S::Cover && s != S::Notice) return false;
        if (b.sitting() || b.busy() || b.shocked() || b.controlled() || b.weapon().melee || e.bindParent != kNoEntity) return false;
        const std::string how = e.fields.text("aiEditable.behaviors.decl");
        const Field* behaviour = how.empty() ? nullptr : g.assets().decls->find("aibehavior", how);
        return !behaviour || behaviour->boolean("edit.usesTurrets", true);
    }
    void readClips(Game& g, const Entity& e) {
        const CharacterModel* m = g.assets().model(e.fields.text("renderModelInfo.model"));
        const auto first = [&](std::initializer_list<const char*> names, float least) {
            for (const char* n : names)
                if (const auto c = m && g.assets().anims ? g.assets().anims(m->model.def, n, 0) : nullptr; c && c->seconds() > least) return std::make_pair(std::string(n), c->seconds());
            return std::make_pair(std::string(), 0.0f);
        };
        std::tie(into_, intoFor_) = first({"rifle/combat/turret_into", "rifle/combat/toturret", "pistol/combat/toturret"}, 0.2f);
        std::tie(out_, outFor_) = first({"rifle/combat/turret_out"}, 0.2f);
        hold_ = first({"rifle/combat/turret_idle", "turret_c"}, 0.2f).first;
        if (hold_.empty()) hold_ = "rifle/combat/idle";
    }
    void byMan(Game& g) {
        Bandit* who = g.banditAt(man_);
        const Entity* e = g.world().get(man_);
        phase_ += kStep;
        // Dead, or somebody else has him: a shock, a bolt that leads him.
        if (!who || !e || !e->present() || who->dead() || who->shocked() || who->controlled() || (seated_ && !who->sitting())) {
            g.log("gun free " + name_);
            return dismiss(g);
        }
        const bool ready = g.playerAlive() && g.phase() == Game::Phase::Playing;
        const Vec3 target = aimAt(g);
        if (!seated_) {
            const Vec3 goal = standAt(g, kBehind), d = goal - who->feet();
            if (!ready || phase_ > kLongestWay || !inReach(target, 0.2f)) return dismiss(g);
            if (std::sqrt(d.x * d.x + d.y * d.y) > kArrived || std::fabs(d.z) > 60) return who->errand(g, &goal);
            readClips(g, *e);
            seated_ = true, going_ = false, phase_ = 0, reached_ = who->feet();
            outside_ = unseen_ = fired_ = burst_ = 0, pause_ = 0.4f, look_ = 0, aimed_ = target;
            heat_.perSecond = spec_.heatOfMen.perSecond, heat_.cooling = spec_.heatOfMen.cooling, heat_.most = spec_.heatOfMen.most, heat_.ready = spec_.heatOfMen.ready;
            who->arm(weapon_, "");
            who->sit(g, reached_, yawNow(), true);
            g.log("at the gun " + name_ + ": " + e->name);
            // What the level has to say about it.
            if (const Entity* self = std::exchange(told_, true) ? nullptr : g.world().get(id_)) g.world().activateTargets(*self, man_);
        }
        if (!ready) return dismiss(g);
        const float moved = clampf(phase_ / 0.4f, 0, 1);
        who->sit(g, lerp(reached_, standAt(g, kBehind), moved), yawNow(), true);
        if (going_) {
            fireLoop(g, false), getHot(g, false);
            if (phase_ > outFor_) dismiss(g);
            return;
        }
        const bool settled = phase_ > intoFor_;
        who->perform(g, settled || into_.empty() ? hold_ : into_, settled || into_.empty());

        if ((look_ -= kStep) <= 0) {
            look_ = kLookEvery;
            const Vec3 from = pivot() + Vec3{0, 0, 14};
            sees_ = inReach(target, 0.05f) && (g.solids().sees(from, g.playerEye()) || g.solids().sees(from, target));
        }
        outside_ = inReach(target, 0.1f) ? 0 : outside_ + kStep;
        unseen_ = sees_ ? 0 : unseen_ + kStep;
        who->attend(g, unseen_ < 3);
        // Whoever comes round the side is dealt with by hand.
        if (outside_ > (length(target - pivot()) < kClose ? kTurnRound : kGiveUp) || unseen_ > kForget) {
            going_ = true, phase_ = 0.4f;
            outFor_ += 0.4f;
            if (!out_.empty()) who->perform(g, out_, false);
            return;
        }
        if (sees_) aimed_ = lerp(aimed_, target, 1 - std::exp(-7 * kStep));
        const Vec3 want = localTo(place_, aimed_) - pivot_;
        const Bearing to = bearingOf(want);
        const float fast = spec_.turnOfMen * kStep;
        if (settled) aim({spec_.yawOfMen >= kPi - 0.01f ? turnTowards(at_.yaw, to.yaw, fast) : tiltTowards(at_.yaw, to.yaw, fast), tiltTowards(at_.pitch, to.pitch, fast)}, spec_.yawOfMen);

        // Bursts, also for a moment at where he saw him last, and until it is too hot.
        const bool points = std::fabs(turnBetween(at_.yaw, to.yaw)) < kMenPoint && std::fabs(at_.pitch - to.pitch) < kMenPoint;
        bool fires = settled && points && unseen_ < 1.5f && !heat_.over;
        if (pause_ > 0) {
            fires = false;
            if ((pause_ -= kStep) <= 0) burst_ = g.random(1, 2.4f) * std::max(0.5f, weapon_.burstMin);
        } else if (fires && (burst_ -= kStep) <= 0) {
            pause_ = g.random(0.5f, 1.2f);
        }
        fired_ = fires ? fired_ + kStep : std::max(0.0f, fired_ - 0.5f * kStep);
        fireLoop(g, fires);
        getHot(g, fires);
        wait_ = std::max(wait_ - kStep, -kStep);
        if (!fires || wait_ > 0) return;
        wait_ += std::max(kMenInterval, weapon_.interval);
        const Vec3 from = muzzle();
        const Bearing own = bearingOf(localTo(place_, aimed_) - localTo(place_, from));
        const Vec3 way = direction({own.yaw + turnBetween(to.yaw, at_.yaw), own.pitch + at_.pitch - to.pitch});
        who->fireFrom(g, from, from + way * std::max(100.0f, length(aimed_ - from)), kMenSpread + (kMenFirst - kMenSpread) * std::max(0.0f, 1 - fired_ / kMenFind));
    }
    void dismiss(Game& g) {
        if (Bandit* who = g.banditAt(man_)) {
            who->errand(g, nullptr);
            if (seated_) who->leave(g);
        }
        if (seated_) g.log("left " + name_);
        man_ = kNoEntity, seated_ = going_ = false;
        hire_ = kNotAgain;
        fireLoop(g, false);
    }

    EntityId id_;
    std::string name_;
    MountedGunSpec spec_;
    WeaponDef weapon_;
    TurningModel shape_;
    uint32_t wreck_ = kNone;
    std::vector<std::unique_ptr<Shield>> shields_;
    bool fitted_ = false, broken_ = false;
    float health_ = 0;
    Vec3 pivot_ = kPivot;
    Mat4 place_;
    Bearing at_, before_;  // relative to how it stands
    std::vector<JointMatrix> joints_;
    bool posed_ = false;   // joints_ are those of at_
    GunHeat heat_;
    float wait_ = 0, still_ = 1, puff_ = 0, noise_ = 0;
    int shots_ = 0;
    uint64_t fireSound_ = 0, turnSound_ = 0;
    bool roars_ = false, humming_ = false;
    // The player.
    bool byPlayer_ = false, held_ = false, leaving_ = false;
    float shake_ = 0, room_ = 1;  // room_: how much of the way back his head has
    Vec3 beside_{1e9f, 0, 0};  // where he was last asked to stand
    GameView view_;
    // Somebody else.
    EntityId man_ = kNoEntity;  // on his way, or there
    bool seated_ = false, going_ = false, sees_ = false, told_ = false;
    float hire_ = 0, phase_ = 0, outside_ = 0, unseen_ = 0, look_ = 0, burst_ = 0, pause_ = 0, fired_ = 0, intoFor_ = 0, outFor_ = 0;
    Vec3 reached_, aimed_;
    std::string into_, hold_, out_;
};

class MountedGunPart : public GamePart {
public:
    const char* name() const override { return "mounted guns"; }
    void classes(World& w) override {
        w.registerClass("idProp_WeaponStatic", [] { return std::make_unique<GunLogic>(); });
        w.registerScript("spawnTurretGunner", [] { return std::make_unique<SendGunner>(); });
    }
    void begin(Game& g) override {
        world_ = &g.world();
        for (const Entity& e : g.world().entities())
            if (e.className == "idProp_WeaponStatic") add(g, e);
    }
    void step(Game& g, const GameInput& in) override {
        for (const auto& m : all_) m->step(g, in);
    }
    void event(Game& g, const Event& e) override {
        if (e.type != Event::Type::Spawned) return;
        const Entity* self = g.world().get(e.entity);
        if (self && self->className == "idProp_WeaponStatic") add(g, *self);
    }
    void targets(Game& g, std::vector<Target*>& out) override {
        for (const auto& m : all_) m->targets(g, out);
    }
    const GameView* seat(float ahead) override {
        for (const auto& m : all_)
            if (const GameView* v = m->seat(ahead)) return v;
        return nullptr;
    }
    void hud(const Game&, HudState& h) override {
        if (!h.film && !h.dead)
            for (const auto& m : all_) m->hud(h);
    }
    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        for (const auto& m : all_) m->draw(g, frame, ahead);
    }
    void state(StateIo& io) override {
        uint8_t layout = 1;
        io.io(layout);
        if (layout != 1) return io.fail();
        std::map<std::string, MountedWeapon::Saved> list;
        if (!io.reading() && world_)
            for (const auto& m : all_) list[m->name()] = m->save(*world_);
        io.map(list, [&](MountedWeapon::Saved& s) { s.io(io); });
        if (io.reading()) saved_ = io.failed() ? decltype(list)() : std::move(list);
    }

private:
    void add(Game& g, const Entity& e) {
        if (all_.size() >= kMost || std::any_of(all_.begin(), all_.end(), [&](const auto& m) { return m->entity() == e.id; })) return;
        all_.push_back(std::make_unique<MountedWeapon>(g, e));
        const auto it = saved_.find(e.name);
        if (it == saved_.end()) return;
        // One player, and nobody at two guns.
        MountedWeapon::Saved s = it->second;
        for (const auto& m : all_) {
            s.byPlayer = s.byPlayer && !m->byPlayer();
            if (const Entity* who = g.world().find(s.man); who && m->man() == who->id) s.seated = false;
        }
        all_.back()->restore(g, s);
    }

    World* world_ = nullptr;
    std::vector<std::unique_ptr<MountedWeapon>> all_;
    std::map<std::string, MountedWeapon::Saved> saved_;
};

}  // namespace

bool GunHeat::step(float dt, bool fires) {
    if (most <= 0) return heat = 0, over = false;
    heat = clampf(heat + (fires ? perSecond : -cooling) * dt, 0, most);
    if (over && heat <= ready) over = false;
    if (over || !fires || heat < most) return false;
    return over = true;
}

MountedGunSpec readMountedWeapon(DeclLibrary& decls, const Field& f) {
    MountedGunSpec m;
    m.model = f.text("renderModelInfo.model"), m.weapon = f.text("weapon.decl"), m.wreck = f.text("deadModel");
    m.turning = f.text("sndTurning"), m.firing = f.text("sndFireLoop"), m.stopped = f.text("sndFireStop"), m.overheated = f.text("sndOverheat"), m.used = f.text("sound_use");
    m.yaw = radians(within(f, "maxYaw", 60, 0, 360)), m.pitch = std::min(kWorst, radians(within(f, "maxPitch", 40, 0, 90)));
    m.yawOfMen = std::min(m.yaw, radians(within(f, "maxAIYaw", 45, 0, 360)));
    if (m.yaw >= kPi - 0.01f) m.yaw = kPi;
    if (m.yawOfMen >= kPi - 0.01f) m.yawOfMen = kPi;
    m.minRange = within(f, "minRange", 0, 0, 20000), m.maxRange = within(f, "maxRange", 0, 0, 20000);
    m.reserve = within(f, "reserveRadiusFeet", 0, 0, 500) * 12;
    m.hurry = within(f, "travelSafetyMargin", 0.5, 0, 10);
    m.turnOfMen = within(f, "turnSpeed", 1, 0.1, 10);
    m.health = within(f, "health", 0, 0, 1e6);
    m.forPlayer = f.boolean("isUsable", true);
    const auto heat = [&](const char* up, const char* down, const char* most, const char* ready) {
        GunHeat h;
        h.perSecond = within(f, up, 0, 0, 1e4), h.cooling = within(f, down, 0, 0, 1e4), h.most = within(f, most, 0, 0, 1e5);
        h.ready = std::min(h.most * 0.95f, within(f, ready, 0, 0, 1e5));
        if (h.perSecond <= 0 || h.cooling <= 0) h.most = 0;  // it would never cool down
        return h;
    };
    m.heat = heat("heatPerSecFiring", "heatCooledPerSec", "maxHeat", "coolHeat");
    m.heatOfMen = heat("aiHeatPerSecFiring", "aiHeatCooledPerSec", "aiMaxHeat", "aiCoolHeat");
    for (const Field* a : f.list("attachmentDefs")) {
        const std::string name = a->text("entityDef").empty() ? a->text("text").empty() ? a->value : a->text("text") : a->text("entityDef");
        const Field* def = name.empty() ? nullptr : decls.entityDef(name);
        if (!def || m.shields.size() >= kMostShields) continue;
        MountedGunSpec::Shield s;
        s.model = def->text("edit.renderModelInfo.model");
        s.health = within(*def, "edit.health", 1000, 1, 1e6);
        if (!s.model.empty()) m.shields.push_back(std::move(s));
    }
    return m;
}

void wishMountedGun(const std::string& className, const Field& fields, DeclLibrary& decls, AssetWishes& out) {
    if (className != "idProp_WeaponStatic") return;
    const MountedGunSpec m = readMountedWeapon(decls, fields);
    if (!m.model.empty()) out.models.insert(lowerName(m.model));
    for (const MountedGunSpec::Shield& s : m.shields) out.props.insert(lowerName(s.model));
    if (m.health > 0 && !m.wreck.empty()) out.props.insert(lowerName(m.wreck));
}

std::unique_ptr<GamePart> makeMountedGunPart() { return std::make_unique<MountedGunPart>(); }

}  // namespace rage::game
