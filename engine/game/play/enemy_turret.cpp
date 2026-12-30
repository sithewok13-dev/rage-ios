// Guns that fire by themselves.
//
// The Authority's hide under a plate in the floor or the ceiling. All of them look around in an arc; who comes into view
// close enough makes them rise and turn there. They fire while they point near enough and nothing is in between, for a
// while also at where they saw somebody last, look around for some time and calm down again. An electric shock stops one
// for some seconds. Those of the player's side go for his enemies instead.
#include "engine/game/play/enemy_turret.h"

#include <algorithm>
#include <map>
#include <memory>

#include "engine/game/play/gun_fitting.h"
#include "engine/game/play/part.h"
#include "engine/game/world/entities_regime.h"

namespace rage::game {
namespace {

constexpr float kStep = 1.0f / kTicksPerSecond;
// Chosen by feel.
constexpr float kSenseEvery = 0.2f;                   // seconds between looks
constexpr float kFollow = 6;                          // of the point it aims at after who it shoots, per second
constexpr float kFirstSpread = 6, kSpread = 2.3f;     // degrees; on top of the weapon's own
constexpr float kFindRange = 2;                       // seconds of firing until it is as good as it gets
constexpr float kPauses = 2;                          // factor on how long the weapon rests between bursts
constexpr float kEmpStun = 6, kShockStun = 2.5f;      // seconds
constexpr float kHeard = 1500;                        // no further than this it is worth hearing one turn
constexpr float kDroop = 0.5f;                        // radians, without power
constexpr float kMostTilt = 1.4f;
constexpr float kFar = 400;                           // beyond its range by this much, one hardly lives
constexpr int kSleep = 16;                            // steps from one look to the next then
constexpr size_t kMost = 256;
constexpr float kSmokeFor = 45;                       // seconds a wreck smokes

// What the level and others tell it. The part below does the rest.
TurretLogic* logicOf(World& w, EntityId id) {
    Entity* e = w.get(id);
    return e ? dynamic_cast<TurretLogic*>(e->logic.get()) : nullptr;
}

// Those that the player put up belong to the town part, which has the things from his bag.
bool isOurs(const Entity& e) {
    const auto* l = dynamic_cast<const TurretLogic*>(e.logic.get());
    return l && l->ours;
}

class Turret : public Target {
public:
    enum class Mode : uint8_t { Watch, Attack, Search };

    Turret(Game& g, const Entity& e, size_t number) : id_(e.id), name_(e.name) {
        const GameAssets& a = g.assets();
        spec_ = readTurret(*a.decls, e.fields);
        friend_ = !hostileToPlayer(*a.decls, e.fields);
        fitted_ = readWeapon(*a.decls, spec_.weapon, weapon_);
        if (!fitted_) g.log("no weapon " + spec_.weapon + " for " + name_);
        health_ = spec_.health;
        shape_.model = a.model(spec_.model);
        if (shape_.model) {
            const Skeleton& s = shape_.model->model.skeleton;
            const Md6Def& def = shape_.model->model.def;
            shape_.yawJoint = s.find(spec_.turnJoint), shape_.pitchJoint = spec_.tiltJoint.empty() ? s.find("head") : s.find(spec_.tiltJoint);
            if (shape_.pitchJoint < 0) shape_.pitchJoint = shape_.yawJoint;
            const auto clip = [&](const std::string& alias) { return alias.empty() || !a.anims ? nullptr : a.anims(def, alias, 0); };
            raise_ = clip(spec_.raise), lower_ = clip(spec_.lower), broken_ = clip(spec_.broken);
            if (raise_ && raise_->seconds() < 0.05f) raise_ = nullptr;
            if (broken_ && broken_->seconds() < 0.05f) broken_ = nullptr;
            std::vector<JointMatrix> rest;
            modelMatrices(s, s.bind, rest);
            if (shape_.pitchJoint >= 0) pivot_ = toMat4(rest[size_t(shape_.pitchJoint)]).m[14] * Vec3{0, 0, 1};
        } else {
            g.log("no model " + spec_.model + " for " + name_);
        }
        up_ = raise_ ? 0.0f : 1.0f;
        sound_ = g.nextSoundOwner();
        sense_ = kSenseEvery * float(number % 7) / 7;  // not all in the same step
        before_ = at_;
    }

    void step(Game& g, uint64_t tick) {
        World& w = g.world();
        const Entity* e = w.get(id_);
        TurretLogic* logic = logicOf(w, id_);
        before_ = at_;
        if (!e || !logic || !e->present()) return hush(g);
        posed_ = false;
        place_ = placeOf(*e);
        const float away = length(g.playerFeet() - e->origin);
        if (dead_) return smoke(g, away);
        const bool works = logic->on && logic->power && fitted_ && stun_ <= 0;
        if (!works) {
            if (works_) stop(g);
            works_ = false, start_ = spec_.start;
            if (stun_ > 0) {
                stun_ -= kStep;
                if (away < kHeard * 2 && g.looks(0, 1) < 0.12f) g.glow(middle() + Vec3{g.looks(-14, 14), g.looks(-14, 14), g.looks(-14, 14)}, 16, {0.4f, 0.6f, 1, 1}, 0.12f);
            }
            // Down again, or hanging its head.
            if (raise_ && stun_ <= 0) up_ = std::max(0.0f, up_ - kStep / std::max(0.05f, lower_ ? lower_->seconds() : raise_->seconds()));
            at_.pitch = tiltTowards(at_.pitch, -kDroop, 1.5f * kStep);
            return;
        }
        if (!works_) {
            works_ = true;
            if (away < kHeard * 2) g.sound(spec_.readySound, middle());
            g.log("on " + name_);
        }
        const bool may = g.playerAlive() && (g.phase() == Game::Phase::Playing || g.phase() == Game::Phase::Complete);
        if (mode_ == Mode::Watch && away > spec_.range + kFar && (!friend_ || g.bandits().empty()) && (tick + uint64_t(id_)) % kSleep) return hush(g);
        if (start_ > 0) return start_ -= kStep, void();
        if (!may && !friend_ && mode_ != Mode::Watch) calm(g);

        if ((sense_ -= kStep) <= 0) sense_ += kSenseEvery, look(g, may);
        sinceSeen_ += kStep;
        inMode_ += kStep;
        const float turned = at_.yaw;
        if (mode_ == Mode::Attack) attack(g);
        else search(g);
        // Up to fire or to look around, down when all is quiet.
        if (raise_) {
            const bool up = mode_ != Mode::Watch;
            const float was = up_, seconds = up || !lower_ ? raise_->seconds() : lower_->seconds();
            up_ = clampf(up_ + (up ? 1 : -1) * kStep / std::max(0.05f, seconds), 0, 1);
            if (up && was == 0) sounds(g, *raise_);
            if (!up && was == 1 && lower_) sounds(g, *lower_);
            rising_ = up;
        }
        // The motor.
        still_ = std::fabs(turnBetween(turned, at_.yaw)) > 0.1f * kStep && up_ > 0 ? 0 : still_ + kStep;
        if (still_ == 0 && !humming_ && away < kHeard) humming_ = true, g.sound(spec_.turningSound, middle(), sound_, "motor");
        if (humming_ && (still_ > 0.3f || away > kHeard * 1.2f)) hush(g);
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) {
        const Entity* e = g.world().get(id_);
        if (!e || !e->present()) return;
        const Bearing now{before_.yaw + turnBetween(before_.yaw, at_.yaw) * ahead, before_.pitch + (at_.pitch - before_.pitch) * ahead};
        std::vector<JointMatrix> joints;
        poseAt(now, joints);
        const float light = dead_ ? 0.25f : works_ ? 1 : 0.6f;
        shape_.draw(frame, placeOf(*e), joints, {light, light, light, 1});
        const uint32_t beam = g.assets().effects.streak;
        if (!spec_.laser || !works_ || mode_ != Mode::Search || up_ < 1 || beam == kNone) return;
        Mat4 m = placeOf(*e) * shape_.tag(joints, "_info", "laser_pos", now, {20, 0, pivot_.z + 8}) ;
        // Along the barrel, whichever way the tag is turned.
        const Vec3 from = transformPoint(m, {}), way = direction(now);
        const Axis a = axisAlong(way);
        for (int r = 0; r < 3; ++r) m.m[r] = a.x[r] * beam_, m.m[4 + r] = a.y[r] * 1.2f, m.m[8 + r] = a.z[r] * 1.2f, m.m[12 + r] = from[r];
        frame.add(beam, m).tint = {1, 0.05f, 0.03f, 0.5f};
    }

    void hush(Game& g) {
        if (std::exchange(humming_, false)) g.silence(sound_);
    }
    // The player is gone.
    void calm(Game& g) {
        if (mode_ != Mode::Watch) turnMode(g, Mode::Watch);
        sinceSeen_ = 1e9f, seen_ = 0;
    }
    bool guards(const Game& g, Vec3 feet) const {
        if (friend_ || dead_ || !works_) return false;
        const Vec3 from = transformPoint(place_, pivot_ + Vec3{0, 0, 8});
        const auto open = [&](float up) {
            const Vec3 to = feet + Vec3{0, 0, up}, d = local(to) - pivot_;
            return length(d) <= spec_.range && std::fabs(bearingOf(d).yaw) <= spec_.arc && g.solids().sees(from, to) && g.solids().shootsPast(from, to);
        };
        return open(45) || open(64);
    }
    bool offers() const { return !dead_ && spec_.vulnerable && up_ > 0.25f; }

    // ---- Target.
    EntityId entity() const override { return id_; }
    Vec3 middle() const override { return transformPoint(place_, pivot_ + Vec3{0, 0, (up_ - 1) * hidden()}); }
    float radius() const override { return std::max(60.0f, length(spec_.size) * 0.6f); }
    bool hostile() const override { return !friend_ && works_; }
    bool electric() const override { return spec_.vulnerable; }
    const char* calledOut() const override { return "squadEnemyTracking.spottedTurret"; }
    bool ofPlayer() const override { return friend_ && works_ && !dead_; }
    bool hitBy(Vec3 a, Vec3 b, float& fraction, Vec3& normal) const override {
        if (dead_) return false;
        const Vec3 p = local(a), q = local(b);
        if (!shape_.model) return crossed({{-spec_.size.x / 2, -spec_.size.y / 2, 0}, {spec_.size.x / 2, spec_.size.y / 2, spec_.size.z}}, p, q, fraction, normal);
        if (!posed_) poseAt(at_, joints_), posed_ = true;
        if (!shape_.hitBy(joints_, p, q, fraction, normal)) return false;
        normal = normalize(a - b, {0, 0, 1});
        return true;
    }
    void struck(Game& g, const Harm& harm, Vec3 at, Vec3, EntityId by) override {
        if (dead_ || !spec_.vulnerable) return;
        const float most = harm.is(kHarmEmp) ? kEmpStun : harm.is(kHarmElectric | kHarmStuns) ? kShockStun : 0;
        if (most > 0) {
            if (stun_ <= 0) g.sound(spec_.haywireSound, middle(), sound_), g.log("stunned " + name_);
            stun_ = std::max(stun_, most);
            g.glow(middle(), 60, {0.4f, 0.6f, 1, 1}, 0.3f);
        }
        // A shock alone breaks nothing, however strong it is.
        if (harm.is(kHarmHealth | kHarmExplosion | kHarmPiercing | kHarmVehicle)) health_ -= std::max(0.0f, harm.damage);
        if (health_ <= 0) return die(g, by);
        g.glow(at, 9, {1, 0.7f, 0.3f, 1}, 0.08f);
        // It knows where that came from.
        if (friend_ || by != g.world().player() || mode_ == Mode::Attack || !works_) return;
        const float yaw = bearingOf(local(g.playerEye()) - pivot_).yaw;
        if (std::fabs(yaw) > spec_.arc) return;
        turnMode(g, Mode::Search);
        around_ = yaw, sweep_ = 0;
    }

    // ---- Saving. What it was about to do is not worth keeping: it sees again soon enough.
    struct Saved {
        bool on = true, power = true, dead = false, alarmed = false;
        float health = 0, yaw = 0, pitch = 0, stun = 0;
        void io(StateIo& io) { io.io(on), io.io(power), io.io(dead), io.io(alarmed), io.io(health), io.io(yaw), io.io(pitch), io.io(stun); }
    };
    const std::string& name() const { return name_; }
    Saved save(World& w) const {
        Saved s;
        if (const TurretLogic* l = logicOf(w, id_)) s.on = l->on, s.power = l->power;
        s.dead = dead_, s.alarmed = mode_ != Mode::Watch, s.health = health_, s.yaw = at_.yaw, s.pitch = at_.pitch, s.stun = std::max(0.0f, stun_);
        return s;
    }
    void restore(World& w, const Saved& s) {
        if (TurretLogic* l = logicOf(w, id_)) l->on = s.on, l->power = s.power, l->broken = s.dead;
        dead_ = s.dead, smoke_ = kSmokeFor;
        health_ = dead_ ? 0 : clampf(s.health, 1, spec_.health);
        at_ = before_ = {clampf(s.yaw, -kPi, kPi), clampf(s.pitch, -kMostTilt, kMostTilt)};
        stun_ = clampf(s.stun, 0, kEmpStun);
        if (s.alarmed) mode_ = Mode::Search, around_ = at_.yaw;
        if (dead_ || s.alarmed) up_ = 1;
        brokenFor_ = 1e3f;
        works_ = !dead_ && s.on && s.power;  // no sound for that
    }

private:
    static bool crossed(const Aabb& box, Vec3 a, Vec3 b, float& fraction, Vec3& normal) {
        if (!crossBox(box, a, b, fraction, normal)) return false;
        normal = normalize(a - b, {0, 0, 1});
        return true;
    }
    float hidden() const { return raise_ ? 50.0f : 0; }  // how deep it lies when it is down
    Vec3 local(Vec3 p) const { return localTo(place_, p); }
    Vec3 direction(Bearing b) const { return normalize(transformVector(place_, forwardFromAngles(b.yaw, b.pitch))); }
    void poseAt(Bearing b, std::vector<JointMatrix>& joints) const {
        const AnimClip* clip = nullptr;
        float frame = 0;
        if (dead_ && broken_) clip = broken_.get(), frame = brokenFor_ * float(broken_->framesPerSecond());
        else if (raise_ && (rising_ || !lower_ || up_ <= 0)) clip = raise_.get(), frame = up_ * raise_->lastFrame();
        else if (raise_) clip = lower_.get(), frame = (1 - up_) * lower_->lastFrame();
        shape_.pose(clip, frame, b, joints);
    }
    Vec3 muzzle() {
        if (!posed_) poseAt(at_, joints_), posed_ = true;
        return transformPoint(place_ * shape_.tag(joints_, "_info", "muzzle", at_, {30, 0, pivot_.z + 4}), {});
    }
    void sounds(Game& g, const AnimClip& clip) {
        if (const AnimEvents* list = shape_.model->model.def.eventsOf(clip.name()))
            for (const AnimEvent& e : list->events)
                if (e.type.compare(0, 8, "ae_sound") == 0 && e.parameters.size() == 1) g.sound(e.parameters[0].second, middle());
    }
    void stop(Game& g) {
        hush(g);
        mode_ = Mode::Watch, seen_ = 0, sinceSeen_ = 1e9f;
        g.log("off " + name_);
    }
    void turnMode(Game& g, Mode m) {
        if (mode_ == m) return;
        if (m == Mode::Attack && mode_ == Mode::Watch) g.sound(spec_.seenSound, middle());
        static const char* const names[] = {"calm", "attack", "search"};
        g.log(std::string("turret ") + names[size_t(m)] + " " + name_);
        if (m == Mode::Attack) ready_ = spec_.windup, burst_ = g.random(weapon_.burstMin, weapon_.burstMax), pause_ = 0, fired_ = 0, shot_ = 0;
        around_ = m == Mode::Search ? at_.yaw : 0;
        sweep_ = 0;
        mode_ = m, inMode_ = 0;
    }

    // ---- Who is there?
    bool within(Vec3 p, float range) const {
        const Vec3 d = local(p) - pivot_;
        const float yaw = bearingOf(d).yaw;
        if (length(d) > range || std::fabs(yaw) > spec_.arc) return false;
        return mode_ == Mode::Attack || std::fabs(turnBetween(at_.yaw, yaw)) <= spec_.view;
    }
    void look(Game& g, bool may) {
        const Vec3 from = transformPoint(place_, pivot_ + Vec3{0, 0, 8});
        bool sees = false;
        Vec3 at;
        const auto clear = [&](Vec3 to) { return g.solids().sees(from, to) && g.solids().shootsPast(from, to); };
        if (!friend_) {
            const Vec3 eye = g.playerEye(), body = g.playerFeet() + (eye - g.playerFeet()) * 0.7f;
            if (may && within(body, spec_.range) && (clear(body) || clear(eye))) sees = true, at = body, prey_ = g.world().player();
        } else {
            // The closest that can be seen; whom it has already is worth a look first.
            std::vector<std::pair<float, Bandit*>> all;
            for (const std::unique_ptr<Bandit>& b : g.bandits()) {
                const Entity* e = g.world().get(b->entity());
                if (e && e->present() && !b->dead() && within(b->chest(), spec_.range)) all.push_back({length(b->chest() - from) * (b->entity() == prey_ ? 0.5f : 1), b.get()});
            }
            std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            for (size_t i = 0; i < all.size() && i < 3 && !sees; ++i)
                if (clear(all[i].second->chest())) sees = true, at = all[i].second->chest(), prey_ = all[i].second->entity();
        }
        sees_ = sees;
        if (mode_ == Mode::Search && up_ >= 1 && spec_.laser) {
            const Vec3 end = from + direction(at_) * spec_.range;
            TraceHit hit;
            beam_ = g.solids().trace(from, end, kShotContents, hit) ? length(hit.position - from) : spec_.range;
        }
        if (!sees) return seen_ = 0, void();
        if (mode_ != Mode::Attack && ++seen_ < 2) return;  // a glimpse is not enough
        if (mode_ != Mode::Attack) aim_ = at, turnMode(g, Mode::Attack);
        last_ = at, sinceSeen_ = 0;
    }
    bool preyAt(Game& g, Vec3& at) {
        if (!friend_) return at = g.playerFeet() + (g.playerEye() - g.playerFeet()) * 0.7f, g.playerAlive();
        const Bandit* b = g.banditAt(prey_);
        return b && !b->dead() ? at = b->chest(), true : false;
    }

    void attack(Game& g) {
        Vec3 at;
        const bool there = preyAt(g, at);
        if (!there) sees_ = false;
        if (sees_) last_ = at;
        aim_ = lerp(aim_, last_, 1 - std::exp(-kFollow * kStep));
        const Vec3 want = local(aim_) - pivot_;
        Bearing to = bearingOf(want);
        to.pitch = clampf(to.pitch, -kMostTilt, kMostTilt);
        turn(to.yaw, spec_.turnSpeed);
        at_.pitch = tiltTowards(at_.pitch, to.pitch, spec_.tiltSpeed * 2 * kStep);
        if (sinceSeen_ > spec_.suppress || !there) return turnMode(g, Mode::Search);
        if (up_ < 1 || (ready_ -= kStep) > 0) return;
        const bool points = std::fabs(turnBetween(at_.yaw, to.yaw)) <= spec_.fireYaw && std::fabs(at_.pitch - to.pitch) <= spec_.firePitch;
        const bool close = length(want) <= spec_.fireRange;
        shot_ = std::max(shot_ - kStep, -kStep);
        if (pause_ > 0) {
            if ((pause_ -= kStep) <= 0) burst_ = g.random(weapon_.burstMin, weapon_.burstMax);
            return;
        }
        // Not through a wall: once it has lost sight the bullets hit whatever hides him.
        if (!points || !close) return fired_ = std::max(0.0f, fired_ - kStep), void();
        fired_ += kStep;
        while (shot_ <= 0) shot_ += std::max(kStep, weapon_.interval), fire(g, to);
        if ((burst_ -= kStep) <= 0) pause_ = kPauses * g.random(weapon_.pauseMin, weapon_.pauseMax);
    }
    void fire(Game& g, Bearing to) {
        const Vec3 from = muzzle();
        // The barrel is not where it turns about: what is left to turn counts, seen from the muzzle.
        const Bearing own = bearingOf(local(aim_) - local(from));
        const Vec3 way = direction({own.yaw + turnBetween(to.yaw, at_.yaw), own.pitch + at_.pitch - to.pitch});
        const float spread = radians(kSpread + (kFirstSpread - kSpread) * std::max(0.0f, 1 - fired_ / kFindRange)) + weapon_.spread;
        const Vec3 dir = spreadDirection(way, spread, g.rng());
        g.flash(from, 24);
        g.sound(weapon_.shotSound, from, sound_);
        if (!friend_) return g.shootAtPlayer(weapon_, from, dir, id_), void();
        const Vec3 end = from + dir * weapon_.range;
        TraceHit hit;
        const bool wall = g.solids().trace(from, end, kShotContents, hit);
        const Vec3 stop = wall ? hit.position : end;
        BodyHit body;
        Bandit* who = g.bodyOn(from, stop, body, kNoEntity);
        const Vec3 met = lerp(from, stop, who ? body.fraction : 1);
        g.tracer(from, met);
        if (who) g.strikeBody(*who, body.box, weapon_.damage * damageAt(weapon_, length(met - from)), met, dir, id_, weapon_.harm, weapon_.damageDecl);
        else if (wall) g.impact(hit);
    }

    // To and fro about a direction, or all the way round.
    void search(Game& g) {
        at_.pitch = tiltTowards(at_.pitch, 0, spec_.tiltSpeed * kStep);
        if (mode_ == Mode::Search && inMode_ > spec_.searchTime) turnMode(g, Mode::Watch);
        const float half = mode_ == Mode::Search ? std::min(spec_.searchArc, radians(60)) : spec_.searchArc;
        if (half >= kPi - 0.01f && spec_.arc >= kPi - 0.01f) return turn(at_.yaw + 0.5f, spec_.searchSpeed);
        if (sweep_ == 0) sweep_ = 1;
        const float goal = clampf(around_ + sweep_ * half, -spec_.arc, spec_.arc);
        turn(goal, spec_.searchSpeed);
        if (std::fabs(turnBetween(at_.yaw, goal)) < 0.02f) sweep_ = -sweep_;
    }
    void turn(float to, float speed) {
        const float step = speed * kStep;
        if (spec_.arc >= kPi - 0.01f) return at_.yaw = turnTowards(at_.yaw, to, step), void();
        // Never through its back.
        at_.yaw = tiltTowards(at_.yaw, clampf(std::remainder(to, 2 * kPi), -spec_.arc, spec_.arc), step);
    }

    void die(Game& g, EntityId by) {
        dead_ = true, health_ = 0, smoke_ = 0, brokenFor_ = 0;
        hush(g);
        works_ = false, at_.pitch = -kDroop;
        World& w = g.world();
        if (TurretLogic* l = logicOf(w, id_)) l->broken = true;
        const Vec3 at = middle();
        g.sound(spec_.dyingSound, at);
        g.log("destroyed " + name_);
        g.flash(at, 190);
        g.glow(at, 150, {1, 0.55f, 0.2f, 1}, 0.35f);
        for (int i = 0; i < 6; ++i) g.puff(at, {g.looks(-60, 60), g.looks(-60, 60), g.looks(20, 90)}, g.looks(50, 90), {0.16f, 0.15f, 0.14f, 0.8f}, g.looks(0.8f, 1.6f));
        for (int i = 0; i < 6; ++i) g.puff(at, {g.looks(-160, 160), g.looks(-160, 160), g.looks(20, 200)}, 7, {1, 0.7f, 0.25f, 1}, g.looks(0.3f, 0.6f));
        g.noise(at, 1200, nullptr);
        w.emit(Event::Type::Died, id_, by);
        if (const Entity* e = w.get(id_)) w.activateTargets(*e, by);
    }
    void smoke(Game& g, float away) {
        brokenFor_ += kStep;
        if (smoke_ >= kSmokeFor) return;
        smoke_ += kStep;
        if (away > 3000 || (puff_ -= kStep) > 0) return;
        puff_ = 0.3f;
        g.puff(middle(), {g.looks(-8, 8), g.looks(-8, 8), 38}, 34, {0.25f, 0.25f, 0.25f, 0.5f * (1 - smoke_ / kSmokeFor)}, 2);
    }

    EntityId id_;
    std::string name_;
    TurretSpec spec_;
    WeaponDef weapon_;
    TurningModel shape_;
    std::shared_ptr<const AnimClip> raise_, lower_, broken_;
    bool friend_ = false, fitted_ = false, works_ = false, dead_ = false;
    Vec3 pivot_{0, 0, 40};    // about where it turns, in its own space
    Mat4 place_;
    Bearing at_, before_;     // relative to how it stands
    Mode mode_ = Mode::Watch;
    float up_ = 1;            // 0 hidden .. 1 ready
    bool rising_ = true;
    float health_ = 0, stun_ = 0, start_ = 0, inMode_ = 0;
    // What it sees.
    float sense_ = 0, sinceSeen_ = 1e9f, beam_ = 0;
    int seen_ = 0;
    bool sees_ = false;
    EntityId prey_ = kNoEntity;
    Vec3 last_, aim_;
    float around_ = 0, sweep_ = 0;
    // The gun.
    float ready_ = 0, burst_ = 0, pause_ = 0, shot_ = 0, fired_ = 0;
    // The rest.
    uint64_t sound_ = 0;
    bool humming_ = false;
    float still_ = 1, smoke_ = kSmokeFor, puff_ = 0, brokenFor_ = 0;
    mutable std::vector<JointMatrix> joints_;
    mutable bool posed_ = false;  // joints_ are those of at_
};

class EnemyTurretPart : public GamePart {
public:
    const char* name() const override { return "enemy turrets"; }
    void classes(World& w) override {
        w.registerClass("idTurret", [] { return std::make_unique<TurretLogic>(); });
    }
    void begin(Game& g) override {
        world_ = &g.world();
        for (const Entity& e : g.world().entities())
            if (e.className == "idTurret" && !isOurs(e)) add(g, e);
    }
    void step(Game& g, const GameInput&) override {
        ++tick_;
        for (const auto& t : all_) t->step(g, tick_);
    }
    void event(Game& g, const Event& e) override {
        if (e.type != Event::Type::Spawned) return;
        const Entity* self = g.world().get(e.entity);
        if (self && self->className == "idTurret" && !isOurs(*self)) add(g, *self);
    }
    void targets(Game& g, std::vector<Target*>& out) override {
        for (const auto& t : all_)
            if (const Entity* e = g.world().get(t->entity()); e && e->present() && t->offers()) out.push_back(t.get());
    }
    bool guards(Game& g, Vec3 feet) override {
        return std::any_of(all_.begin(), all_.end(), [&](const auto& t) {
            const Entity* e = g.world().get(t->entity());
            return e && e->present() && t->guards(g, feet);
        });
    }
    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        for (const auto& t : all_) t->draw(g, frame, ahead);
    }
    void state(StateIo& io) override {
        uint8_t layout = 1;
        io.io(layout);
        if (layout != 1) return io.fail();
        std::map<std::string, Turret::Saved> list;
        if (!io.reading() && world_)
            for (const auto& t : all_) list[t->name()] = t->save(*world_);
        io.map(list, [&](Turret::Saved& s) { s.io(io); });
        if (io.reading()) saved_ = io.failed() ? decltype(list)() : std::move(list);
    }

private:
    void add(Game& g, const Entity& e) {
        if (all_.size() >= kMost || std::any_of(all_.begin(), all_.end(), [&](const auto& t) { return t->entity() == e.id; })) return;
        all_.push_back(std::make_unique<Turret>(g, e, all_.size()));
        if (const auto it = saved_.find(e.name); it != saved_.end()) all_.back()->restore(g.world(), it->second);
    }

    World* world_ = nullptr;
    std::vector<std::unique_ptr<Turret>> all_;
    std::map<std::string, Turret::Saved> saved_;
    uint64_t tick_ = 0;
};

}  // namespace

TurretSpec readTurret(DeclLibrary& decls, const Field& f) {
    TurretSpec t;
    t.model = f.text("renderModelInfo.model"), t.weapon = f.text("weapon.decl");
    t.readySound = f.text("soundDoneInit"), t.dyingSound = f.text("soundDying"), t.seenSound = f.text("soundTargetAquired");
    t.turningSound = f.text("soundTurnstart"), t.haywireSound = f.text("soundHaywire");
    t.raise = f.text("acquiredTargetAnimAlias"), t.lower = f.text("lostTargetAnimAlias"), t.broken = f.text("breakAnimAlias");
    t.turnJoint = f.text("nameRotation"), t.tiltJoint = f.text("namePitch");
    t.health = within(f, "health", 100, 1, 1e5);
    t.view = radians(within(f, "turretFOV", 45, 1, 180));
    t.arc = std::min(kPi, radians(within(f, "maxTurnAngle", 360, 1, 360)));
    t.searchArc = t.arc;
    t.fireYaw = radians(within(f, "maxFireAngle", 5, 0.5, 180)), t.firePitch = radians(within(f, "maxFirePitch", 5, 0.5, 180));
    t.turnSpeed = within(f, "turnSpeed", 1, 0.05, 20), t.tiltSpeed = within(f, "pitchSpeed", 1, 0.05, 20);
    t.searchSpeed = within(f, "searchSpeed", 0.5, 0.05, 20);
    t.range = within(f, "maxRange", 2048, 1, 20000);
    t.fireRange = std::min(t.range, within(f, "maxFireRange", double(t.range) * 0.75, 1, 20000));
    t.suppress = within(f, "suppresingFireTime", 2.5, 0, 60), t.searchTime = within(f, "searchTime", 6, 0, 120);
    t.windup = within(f, "windupTime", 30, 0, 10000) / 1000, t.start = within(f, "initTime", 0, 0, 20000) / 1000;
    t.startsOff = f.boolean("startOff");
    t.vulnerable = f.boolean("flags.takedamage", true) && f.boolean("targetable", true);
    const Vec3 size = f.vector("clipModelInfo.size", t.size);
    t.size = {clampf(size.x, 8, 400), clampf(size.y, 8, 400), clampf(size.z, 8, 400)};
    if (const Field* w = t.weapon.empty() ? nullptr : decls.find("weapon", t.weapon)) t.laser = w->boolean("edit.hasLaserUpgrade");
    return t;
}

bool setTurretPower(World& w, EntityId id, bool on) {
    TurretLogic* l = logicOf(w, id);
    if (l) l->power = on;
    return l != nullptr;
}
bool turretHasPower(World& w, EntityId id) {
    const TurretLogic* l = logicOf(w, id);
    return l && l->power;
}
bool turretWorks(World& w, EntityId id) {
    const TurretLogic* l = logicOf(w, id);
    return l && l->on && l->power && !l->broken;
}
bool turretDestroyed(World& w, EntityId id) {
    const TurretLogic* l = logicOf(w, id);
    return l && l->broken;
}

void wishEnemyTurret(const std::string& className, const Field& fields, DeclLibrary&, AssetWishes& out) {
    if (className != "idTurret") return;
    if (const std::string model = lowerName(fields.text("renderModelInfo.model")); !model.empty()) out.models.insert(model);
}

std::unique_ptr<GamePart> makeEnemyTurretPart() { return std::make_unique<EnemyTurretPart>(); }

}  // namespace rage::game
