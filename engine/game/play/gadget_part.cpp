// The player's own machines in the level, and what else he puts to use; see gadget.h for what the decls say.
//
//   turret     stands where he puts it and fires at whoever it sees
//   bot        the same on legs: it stays near him and goes after those who fight
//   bomb car   he steers it from where he stands, and sets it off
//   boost      for a while his weapons do more
//   monocular  brings things near, until he fires or puts it away
//
// Where the data says nothing, it is a guess: how a bot keeps to him, that a car goes off where the signal ends, and how
// far a bot's shots go astray, how often it strikes. What enemies fire at them and
// what goes off nearby damages them.
#include <algorithm>
#include <cmath>
#include <map>

#include "engine/game/play/deeds.h"
#include "engine/game/play/bomb_car.h"
#include "engine/game/play/enemy_turret.h"
#include "engine/game/play/gadget.h"
#include "engine/game/play/part.h"
#include "engine/game/town/goods.h"
#include "engine/game/town/town_part.h"
#include "engine/game/vehicle/chase_camera.h"

namespace rage::game {
namespace {

constexpr float kApart = 45;  // between two turrets
constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr size_t kMostSentries = 16;
constexpr float kPutAt = 75, kPickUpFrom = 90;  // units in front of the player
constexpr float kGoneAfter = 12;                // seconds that a wreck lies there
constexpr float kUnaware = 1500;                // it leaves alone who is further off and not in a fight yet, or it would wake all of a level. Guess
constexpr float kLoud = 900;                    // how far off a sentry is heard
constexpr float kNear = 170, kFar = 260, kGoAfter = 1100, kKeepOff = 330;  // a bot: from the player, and from whom it fights
constexpr uint64_t kSoundBase = uint64_t(1) << 50;

using Kind = GadgetDef::Kind;

float turnTo(float from, float to, float most) { return std::remainder(from + clampf(std::remainder(to - from, 2 * kPi), -most, most), 2 * kPi); }
float flat(Vec3 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

// A segment against an upright box.
bool meets(Vec3 a, Vec3 b, Vec3 feet, float half, float height, float& fraction, Vec3& normal) {
    const float from[3] = {a.x - feet.x, a.y - feet.y, a.z - feet.z}, way[3] = {b.x - a.x, b.y - a.y, b.z - a.z};
    const float lo[3] = {-half, -half, 0}, hi[3] = {half, half, height};
    float in = 0, out = 1;
    int axis = -1;
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(way[i]) < 1e-6f) {
            if (from[i] < lo[i] || from[i] > hi[i]) return false;
            continue;
        }
        float t0 = (lo[i] - from[i]) / way[i], t1 = (hi[i] - from[i]) / way[i];
        if (t0 > t1) std::swap(t0, t1);
        if (t0 > in) in = t0, axis = i;
        out = std::min(out, t1);
        if (in > out) return false;
    }
    fraction = in;
    float n[3] = {};
    if (axis >= 0) n[axis] = way[axis] > 0 ? -1.0f : 1.0f;
    normal = axis >= 0 ? Vec3{n[0], n[1], n[2]} : normalize(a - b, {0, 0, 1});
    return true;
}

class Placed : public Target {
public:
    GadgetDef def;
    Sentry sentry;
    const CharacterModel* model = nullptr;
    ClipPlayer player;
    std::string playing;
    CharacterMotion motion;
    MotionTuning tuning;
    Vec3 before;
    float yaw = 0;   // of the feet of a turret
    float facing = 0;  // where a bot looks
    float health = 100, dead = -1, shown = 0, opens = 1, power = 1;  // dead: seconds since; -1 is alive; opens: seconds that it unfolds
    std::vector<JointMatrix> joints;
    std::vector<Sentry::Foe> foes;
    NavPath path;
    size_t next = 0;
    float repath = 0, look = 0;
    const BotBlow* blow = nullptr;  // under way, on `victim`
    EntityId victim = kNoEntity;
    float blowFor = 0, blowWait = 0, leapWait = 0;
    bool landed = false;
    float lost = 0, reelWait = 0;   // of its health since it reeled last
    std::string reels;              // the clip, until it is over
    Vec3 leapWay;                   // units a second
    uint64_t sound = 0;

    bool bot() const { return def.kind == Kind::Bot; }
    float height() const { return bot() ? 48.0f : 64.0f; }
    float half() const { return bot() ? 24.0f : 12.0f; }
    Vec3 eye() const { return motion.feet + Vec3{0, 0, bot() ? 26.0f : 46.0f}; }
    float heading() const { return bot() ? sentry.yaw() : yaw + sentry.yaw(); }

    EntityId entity() const override { return kNoEntity; }  // so that the player's shots pass
    Vec3 middle() const override { return motion.feet + Vec3{0, 0, height() * 0.6f}; }
    float radius() const override { return height() * 0.7f; }
    bool hostile() const override { return false; }
    const char* calledOut() const override { return bot() ? "squadEnemyTracking.spottedSentry" : "squadEnemyTracking.spottedTurret"; }
    bool ofPlayer() const override { return dead < 0; }
    bool hitBy(Vec3 a, Vec3 b, float& fraction, Vec3& normal) const override { return meets(a, b, motion.feet, half(), height(), fraction, normal); }
    // The part of a bot that is hit; null: of something that has no parts, or by a blast.
    const HitBox* part(Vec3 at, Vec3 way) const {
        if (!bot() || !model || joints.empty() || lengthSq(way) < 1e-6f) return nullptr;
        const float c = std::cos(sentry.yaw()), s = std::sin(sentry.yaw());
        const auto local = [&](Vec3 v) { return v -= motion.feet, Vec3{v.x * c + v.y * s, -v.x * s + v.y * c, v.z}; };
        BodyHit hit;
        const Vec3 d = normalize(way) * 90;
        return hitBody(model->hitBoxes, joints, local(at - d), local(at + d), hit) ? hit.box : nullptr;
    }
    // Enough at once makes it reel, as the hostile ones do.
    void hurt(Game& g, float damage, const HitBox* where, Vec3 way) {
        lost += damage / std::max(def.health, 1.0f);
        if (!bot() || !model || !g.assets().anims || def.staggerShare <= 0 || lost < def.staggerShare || reelWait > 0 || !reels.empty() || shown < opens) return;
        const bool behind = dot(way, forwardFromAngles(sentry.yaw(), 0)) > 0;
        const std::string part = where && where->painGroup.find("left") != std::string::npos ? "leftleg" : where && where->painGroup.find("right") != std::string::npos ? "rightleg" : "head";
        const std::string clip = std::string("pain/stagger/") + (behind ? "back/" : "front/") + part;
        play(g, clip.c_str(), false);
        if (playing == clip) reels = clip, blow = nullptr, lost = 0, reelWait = def.staggerWait, g.log("the bot reels");
    }
    void struck(Game& g, const Harm& harm, Vec3 at, Vec3 way, EntityId by) override {
        if (dead >= 0 || by == g.world().player() || !(harm.is(kHarmHealth) || harm.is(kHarmEmp))) return;
        g.glow(at, 14, {1, 0.8f, 0.4f, 1}, 0.15f);
        const HitBox* const where = part(at, way);
        const auto takes = where ? def.takes.find(where->damageGroup) : def.takes.end();
        const float damage = harm.damage * (takes == def.takes.end() ? 1 : takes->second);
        health -= damage;
        if (health > 0) return hurt(g, damage, where, way);
        dead = 0;
        g.sound(def.deathSound, middle(), sound);
        for (int i = 0; i < 4; ++i) g.puff(middle(), {g.looks(-25, 25), g.looks(-25, 25), g.looks(20, 60)}, 50, {0.2f, 0.2f, 0.2f, 0.7f}, g.looks(0.8f, 1.6f));
        g.log("lost " + def.item);
    }

    void play(const Game& g, const char* alias, bool loop) {
        if (!model || !g.assets().anims || (loop && playing == alias)) return;
        std::shared_ptr<const AnimClip> clip = g.assets().anims(model->model.def, alias, 0);
        if (!clip) return;
        playing = alias;
        player.speed = 1;
        player.play(std::move(clip), loop, 0.15f);
    }
    void pose() {
        if (!model) return;
        const Skeleton& s = model->model.skeleton;
        Pose p;
        if (player.clip()) player.pose(s, p);
        else p = s.bind;
        if (dead < 0) {
            const Quat up = axisAngle({0, 1, 0}, -sentry.pitch());
            if (bot()) {
                if (!model->aim.empty()) turnJoints(s, p, model->aim, up);
            } else if (const int head = s.find(def.head); head >= 0) {
                turnJoints(s, p, {{head, 1}}, up);
                turnJoints(s, p, {{head, 1}}, axisAngle({0, 0, 1}, sentry.yaw()));
            }
        }
        modelMatrices(s, p, joints);
    }
    Mat4 at(float ahead) const { return Mat4::translation(lerp(before, motion.feet, ahead)) * Mat4::rotationZ(bot() ? sentry.yaw() : yaw); }
    Vec3 muzzle() const {
        if (model && !joints.empty())
            if (const JointTag* t = model->model.def.tag("_info", "muzzle")) return transformPoint(at(1), tagTransform(*t, model->model.skeleton, joints).translation);
        return eye() + forwardFromAngles(heading(), sentry.pitch()) * 20;
    }
};

// The car while the player steers it.
class Remote : public Target {
public:
    Remote(const GadgetDef& d, GameAssets::Car& what, const BcmModel& level) : def(d), kind(what), floor(bomb_car::floorOf(what.spec)), spec(raised(what.spec, floor)), ground(level), vehicle(spec, ground) {
        camera.contents = kContentsSolid | kContentsMoveableClip;  // see room()
        camera.nearClearance = 6;
    }
    // The data has the camera so low that every stone hides the car. All of this is chosen by feel.
    static VehicleSpec raised(VehicleSpec s, float floor) {
        s = bomb_car::raised(std::move(s), floor);
        s.camera.height = std::max(s.camera.height, 40.0f), s.camera.pitch = std::max(s.camera.pitch, 14.0f);
        return s;
    }
    void draw(DynamicFrame& frame, float ahead) {
        const size_t first = frame.world.size();
        kind.model.draw(vehicle, ahead, false, frame);
        for (size_t i = first; i < frame.world.size(); ++i) frame.world[i].transform = frame.world[i].transform * Mat4::translation({0, 0, -floor});
    }
    GadgetDef def;
    GameAssets::Car& kind;
    float floor;
    VehicleSpec spec;
    VehicleGround ground;
    Vehicle vehicle;
    ChaseCamera camera;
    float health = 12, signal = 1, playerYaw = 0;
    std::vector<VehicleEvent> events;  // for the sound
    bool off = false;  // it is about to go off

    EntityId entity() const override { return kNoEntity; }
    Vec3 middle() const override { return vehicle.middle(); }
    float radius() const override { return 30; }
    bool hostile() const override { return false; }
    // Not ofPlayer(): with all of them aiming at it, it never got to anybody.
    bool hitBy(Vec3 a, Vec3 b, float& fraction, Vec3& normal) const override { return meets(a, b, vehicle.position(), 14, 22, fraction, normal); }
    void struck(Game& g, const Harm& harm, Vec3, Vec3, EntityId by) override {
        if (by != g.world().player() && (health -= harm.damage) <= 0) off = true;
    }
};

class GadgetPart : public GamePart {
public:
    const char* name() const override { return "gadgets"; }

    void begin(Game& g) override {
        // What works in the player and which gadget he has chosen goes with him from level to level. Earlier versions kept that with each.
        story_ = g.story();
        if (story_)
            if (const auto it = story_->extras().find(kWithHim); it != story_->extras().end()) {
                StateIo io(it->second);
                withHim(io);
                if (io.failed()) chosen_.clear(), boost_ = 1, boostLeft_ = 0, wasOut_.clear();
            }
        // Earlier versions kept the player's own turrets as entities of the level.
        std::vector<EntityId> old;
        for (const Entity& e : g.world().entities()) {
            const auto* t = dynamic_cast<const TurretLogic*>(e.logic.get());
            if (!t || !t->ours || e.removed) continue;
            saved_.push_back({e.fields.text("disassembleLoot.lootBoxes.item[0].loot.item[0].item", "deployable/turret"), e.origin, std::atan2(e.axis.x.y, e.axis.x.x), clampf(t->health, 1, 1e6f)});
            old.push_back(e.id);
        }
        for (const EntityId id : old) g.world().remove(id);
        for (const Saved& s : saved_) {
            const GadgetDef* def = find(g, s.item);
            if (!def || (def->kind != Kind::Turret && def->kind != Kind::Bot)) continue;
            Placed& p = put(g, *def, s.feet, s.yaw);
            if (s.better || s.health > def->health) improve(p);  // earlier versions told it by the health alone
            p.health = std::min(s.health, p.def.health), p.sentry.wake(), p.playing.clear(), p.shown = 10;
        }
        for (std::string* const s : {&owed_, &wasOut_})
            if (!s->empty()) g.give(*s, 1, true), s->clear();
        if (boostLeft_ > 0) g.setPlayerDamage(boost_);
    }

    void step(Game& g, const GameInput& in) override {
        spent_.clear();
        const bool use = in.gadget && !held_, pressed = in.use && !useHeld_;
        held_ = in.gadget, useHeld_ = in.use;
        const bool free = this->free(g);
        const bool remote = remote_ != nullptr;
        if (remote_) steerCar(g, in, use || pressed || (in.fire && !fireHeld_) || !g.playerAlive());
        fireHeld_ = in.fire;
        choose(g);
        if (use && !remote) useItem(g, chosen_);

        if (boostLeft_ > 0 && (boostLeft_ -= kStep) <= 0) boostLeft_ = 0, g.setPlayerDamage(1), g.log("the boost is over");

        if (looking_ && (!free || in.fire || in.throwItem || in.melee || g.seated())) looking_ = false;
        const float to = looking_ ? 1.0f : 0.0f;
        raised_ += clampf(to - raised_, -kStep / lens_.zoomSeconds, kStep / lens_.zoomSeconds);
        if (raised_ > 0 || lensOn_) g.lookThrough(lens_.zoomFov, lens_.zoomTurn, raised_), lensOn_ = raised_ > 0;

        placed_.erase(std::remove_if(placed_.begin(), placed_.end(), [](const auto& p) { return p->dead > kGoneAfter; }), placed_.end());
        for (const auto& p : placed_) run(g, *p);
        // One within reach can be taken along.
        reach_ = nullptr;
        if (!free || remote || g.seated() || g.useTarget() != kNoEntity) return;
        for (const auto& p : placed_) {
            const Vec3 d = p->middle() - g.playerEye();
            if (p->dead < 0 && length(d) < kPickUpFrom + 20 && dot(normalize(d), forwardFromAngles(g.yaw(), g.pitch())) > 0.8f) reach_ = p.get();
        }
        if (!reach_ || !pressed) return;
        for (const LootItem& i : takeApart(*g.assets().decls, reach_->def, reach_->health / reach_->def.health, g.rng())) g.give(i.item, i.count);
        g.log("took back " + reach_->def.item);
        Placed* const gone = reach_;
        reach_ = nullptr;
        const auto it = std::find_if(placed_.begin(), placed_.end(), [gone](const auto& p) { return p.get() == gone; });
        spent_.push_back(std::move(*it));
        placed_.erase(it);
    }

    std::string usable(Game& g, const std::string& item) override {
        const GadgetDef* def = isGadget(item) && g.inventory().count(item) > 0 ? find(g, lowerName(item)) : nullptr;
        if (!def) return {};
        switch (def->kind) {
        case Kind::None: break;
        case Kind::Turret:
        case Kind::Bot: return "Set it up";
        case Kind::BombCar: return "Send it out";
        case Kind::DamageBoost: return "Use";
        case Kind::Monocular: return "Look through it";
        }
        return {};
    }
    bool useItem(Game& g, const std::string& item) override {
        if (usable(g, item).empty() || !free(g) || remote_ || g.seated()) return false;
        const GadgetDef& def = *find(g, lowerName(item));
        if (!apply(g, def)) return false;
        chosen_ = def.item;
        return true;
    }

    void targets(Game&, std::vector<Target*>& out) override {
        for (const auto& p : placed_)
            if (p->dead < 0) out.push_back(p.get());
        if (remote_) out.push_back(remote_.get());
    }
    void blast(Game& g, const ProjectileDef& def, Vec3 at, EntityId by) override {
        if (by == g.world().player() || def.blastRadius <= 0) return;
        const auto hit = [&](Target& t) {
            const float d = length(t.middle() - at) / def.blastRadius;
            if (d < 1 && g.solids().sees(at + Vec3{0, 0, 8}, t.middle())) t.struck(g, {def.blast * (1 - 0.85f * d), def.blastHarm}, t.middle(), {}, by);
        };
        for (const auto& p : placed_) hit(*p);
        if (remote_) hit(*remote_);
    }

    const GameView* seat(float ahead) override {
        if (!remote_) return nullptr;
        const CameraView c = remote_->camera.view(ahead);
        view_.eye = c.eye, view_.yaw = c.yaw, view_.pitch = c.pitch, view_.fovY = c.fovY;
        return &view_;
    }
    const Vehicle* steered(std::vector<VehicleEvent>& happened) override {
        if (!remote_) return nullptr;
        happened = std::exchange(remote_->events, {});
        return &remote_->vehicle;
    }

    void hud(const Game&, HudState& h) override {
        h.gadget = shownName_, h.gadgets = shownCount_, h.stronger = boostLeft_;
        if (reach_ && h.prompt.empty()) h.prompt = "Pick it up";
        if (!remote_) return;
        h.remote = true, h.signal = remote_->signal, h.prompt = "Blow it up";
        h.speed = std::fabs(remote_->vehicle.speed()) / 39.37f * 3.6f, h.boost = remote_->vehicle.boostLeft();
        h.remoteBoost = remote_->spec.boostLevel > 0;
        h.remoteHandbrake = std::any_of(remote_->spec.wheels.begin(), remote_->spec.wheels.end(), [](const auto& w) { return w.handbrake; });
        h.fade = std::max(h.fade, 0.75f * (1 - remote_->signal));
    }

    void draw(Game&, DynamicFrame& frame, float ahead) override {
        for (const auto& p : placed_) {
            if (!p->model || p->model->mesh == kNone || p->joints.empty()) continue;
            skinningPalette(p->model->model.skeleton, p->joints, palette_);
            frame.pose(frame.add(p->model->mesh, p->at(ahead)), palette_.data(), palette_.size());
        }
        if (remote_) remote_->draw(frame, ahead);
    }

    void state(StateIo& io) override {
        const auto better = [](const Placed& p) { return p.dead < 0 && !p.def.engineerEntity.empty() && p.def.entity == p.def.engineerEntity; };
        uint8_t layout = std::any_of(placed_.begin(), placed_.end(), [&](const auto& p) { return better(*p); }) ? 2 : 1;
        io.io(layout);
        if (layout < 1 || layout > 2) return io.fail();
        std::string owed = io.reading() || story_ ? std::string() : out();
        io.io(chosen_), io.io(owed), io.io(boost_), io.io(boostLeft_);
        std::vector<Saved> all;
        for (const auto& p : placed_)
            if (p->dead < 0) all.push_back({p->def.item, p->motion.feet, p->bot() ? p->facing : p->yaw, p->health, better(*p)});
        uint32_t n = uint32_t(all.size());
        io.io(n);
        if (n > kMostSentries) return io.fail(), forget();
        all.resize(n);
        for (Saved& s : all) {
            io.io(s.item), io.io(s.feet.x), io.io(s.feet.y), io.io(s.feet.z), io.io(s.yaw), io.io(s.health);
            if (layout > 1) io.io(s.better);
        }
        if (io.failed()) return forget();
        if (!io.reading()) {
            if (!story_) return;
            StateIo own;
            withHim(own);
            story_->extras()[kWithHim] = std::move(own.bytes());
            return;
        }
        saved_ = std::move(all), owed_ = std::move(owed);
        bound();
        for (Saved& s : saved_) s.health = clampf(s.health, 1, 1e6f);
    }

private:
    struct Saved {
        std::string item;
        Vec3 feet;
        float yaw = 0, health = 1;
        bool better = false;  // built by an engineer
    };
    static constexpr const char* kWithHim = "gadgets with him";
    std::string out() const { return remote_ ? remote_->def.item : wasOut_.empty() ? owed_ : wasOut_; }
    void bound() { boostLeft_ = clampf(boostLeft_, 0, 3600), boost_ = clampf(boost_, 1, 1000); }
    void withHim(StateIo& io) {
        uint8_t layout = 1;
        io.io(layout);
        if (layout != 1) return io.fail();
        std::string was = io.reading() ? std::string() : out();
        io.io(chosen_), io.io(boost_), io.io(boostLeft_), io.io(was);
        if (io.reading()) bound(), wasOut_ = std::move(was);
    }
    void forget() { saved_.clear(), owed_.clear(), chosen_.clear(), boost_ = 1, boostLeft_ = 0; }

    const GadgetDef* find(Game& g, const std::string& item) {
        const auto [it, fresh] = defs_.try_emplace(item);
        if (fresh) readGadget(*g.assets().decls, item, it->second);
        return it->second.kind == Kind::None ? nullptr : &it->second;
    }

    static bool free(const Game& g) { return g.playerAlive() && g.phase() == Game::Phase::Playing && !g.driving() && !g.riding(); }

    // What the button for it does: the same as the last time, or if none of that is left, something else.
    void choose(Game& g) {
        std::vector<std::string> have;
        for (const auto& [item, n] : g.inventory().state().items)
            if (n > 0 && isGadget(item) && find(g, item)) have.push_back(item);
        if (std::find(have.begin(), have.end(), chosen_) == have.end()) chosen_ = have.empty() ? std::string() : have.front();
        if (chosen_ != named_) {
            named_ = chosen_;
            const GadgetDef* def = chosen_.empty() ? nullptr : find(g, chosen_);
            shownName_ = !def ? "" : g.assets().strings.get(def->name);
            // Two of the boosters have no name in the data.
            if (def && (shownName_.empty() || shownName_[0] == '#')) shownName_ = def->kind == Kind::DamageBoost ? "Damage boost" : chosen_;
        }
        shownCount_ = chosen_.empty() ? 0 : g.inventory().count(chosen_);
    }

    static bool noRoom(Game& g) {
        g.message({}, "There is no room for it here", 2.5f);
        return false;
    }
    bool apply(Game& g, const GadgetDef& def) {
        switch (def.kind) {
        case Kind::None: break;
        case Kind::Monocular:
            lens_ = def, looking_ = !looking_;
            g.log(looking_ ? "looks through the monocular" : "puts the monocular away");
            return true;
        case Kind::DamageBoost:
            if (!def.needs.empty() && g.inventory().count(def.needs) == 0) return false;
            if (!g.spend(def.item, 1)) return false;
            boost_ = def.factor, boostLeft_ = def.seconds;
            if (def.engineerSeconds > 0 && g.engineer()) boostLeft_ = def.engineerSeconds;
            g.setPlayerDamage(boost_);
            g.sound(def.useSound, g.playerEye());
            g.log("hits harder");
            return true;
        case Kind::Turret:
        case Kind::Bot: {
            Vec3 spot;
            if (placed_.size() >= kMostSentries || !room(g, def.kind == Kind::Bot ? kContentsMonsterClip : kContentsMoveableClip, spot)) return noRoom(g);
            // Not into another one.
            for (const auto& other : placed_)
                if (def.kind == Kind::Turret && !other->bot() && length(other->motion.feet - spot) < kApart) return noRoom(g);
            if (!g.spend(def.item, 1)) return false;
            Placed& p = put(g, def, spot, g.yaw());
            if (g.engineer()) improve(p);
            if (boostLeft_ > 0) p.power = boost_;
            g.sound(def.useSound, spot);
            g.log("put down " + def.item);
            return true;
        }
        case Kind::BombCar: {
            Vec3 spot;
            const auto car = g.assets().bombCars.find(def.entity);
            if (car == g.assets().bombCars.end() || !room(g, kContentsVehicleClip, spot)) return noRoom(g);
            if (!g.spend(def.item, 1)) return false;
            looking_ = false;
            remote_ = std::make_unique<Remote>(def, *car->second, g.assets().solids.model());
            remote_->health = g.engineer() ? std::max(def.health, def.engineerHealth) : def.health, remote_->playerYaw = g.yaw();
            g.solids().near(spot, 500, remote_->ground.placed);
            remote_->vehicle.place(spot + Vec3{0, 0, 4}, g.yaw());
            remote_->camera.reset(remote_->vehicle);
            g.log("sent " + def.item);
            return true;
        }
        }
        return false;
    }

    // Even ground in front of the player with nothing in the way. In many places the ground is no solid thing but one
    // surface for each kind that stands on it, the one for loose things being the closest to what one sees.
    static bool room(Game& g, uint32_t stands, Vec3& spot) {
        const Vec3 eye = g.playerEye(), over = g.playerFeet() + forwardFromAngles(g.yaw(), 0) * kPutAt + Vec3{0, 0, 50};
        TraceHit hit;
        if (!g.playerGrounded() || !g.solids().sees(eye, over) || !g.solids().trace(over, over - Vec3{0, 0, 110}, kContentsSolid | stands, hit) || hit.normal.z < 0.7f) return false;
        spot = hit.position;
        // To all sides, so that it does not stand in a wall.
        for (const Vec3 d : {Vec3{18, 0, 0}, {-18, 0, 0}, {0, 18, 0}, {0, -18, 0}})
            if (!g.solids().sees(spot + Vec3{0, 0, 30}, spot + d + Vec3{0, 0, 30})) return false;
        return true;
    }

    // As an engineer builds it: it takes more, and more of it is left.
    static void improve(Placed& p) {
        if (p.def.engineerEntity.empty()) return;
        p.def.entity = p.def.engineerEntity, p.def.health = p.health = p.def.engineerHealth;
    }

    Placed& put(Game& g, const GadgetDef& def, Vec3 feet, float yaw) {
        Placed& p = *placed_.emplace_back(std::make_unique<Placed>());
        p.def = def, p.sentry = Sentry(sentryTuning(*g.assets().decls, def));
        p.model = g.assets().model(def.model);
        p.motion.feet = p.before = feet, p.motion.grounded = true;
        p.tuning.capsule.radius = p.half(), p.tuning.capsule.height = p.height();
        p.tuning.stepHeight = 20, p.tuning.gravity = 1066, p.tuning.walkSpeed = 100;
        p.yaw = yaw, p.health = def.health, p.sound = kSoundBase + g.nextSoundOwner();
        if (p.bot()) p.sentry.face(yaw), p.facing = yaw;
        p.play(g, p.bot() ? "misc/drop" : "drop", false);
        if (p.bot() && p.player.clip()) p.opens = clampf(p.player.clip()->seconds(), 0.1f, 5);
        return p;
    }

    void run(Game& g, Placed& p) {
        p.before = p.motion.feet;
        p.shown += kStep;
        p.player.update(kStep);
        if (p.dead >= 0) {
            if (p.dead == 0) p.play(g, p.bot() ? "death/heavy/front/collapse" : "break", false);
            p.dead += kStep;
            p.pose();
            return;
        }
        if (g.phase() == Game::Phase::Cinematic) return p.pose();
        if (p.look <= 0) p.look = 0.1f, search(g, p);
        p.look -= kStep;
        for (Sentry::Foe& f : p.foes)
            if (const Bandit* b = g.banditAt(f.id)) f.at = b->chest(), f.clear = f.clear && !b->dead() && b->quarry();
        const Sentry::Did did = p.sentry.step(kStep, p.eye(), p.bot() ? 0 : p.yaw, p.foes);
        if (did.woke) g.sound(p.def.readySound, p.eye(), p.sound);
        if (did.found) g.sound(p.def.foundSound, p.eye(), p.sound, "voice");
        const bool strikes = p.bot() && (reel(g, p) || strike(g, p));
        if (p.bot() && !strikes) walk(g, p);
        p.pose();
        for (int i = 0; i < did.shots && !strikes; ++i) fire(g, p);
    }

    void search(Game& g, Placed& p) {
        p.foes.clear();
        const float range = p.sentry.tuning().range;
        for (const auto& b : g.bandits()) {
            const Entity* e = g.world().get(b->entity());
            if (!e || !e->present() || b->dead() || !b->quarry() || length(b->chest() - p.eye()) > (b->fighting() ? range : std::min(range, kUnaware))) continue;
            p.foes.push_back({b->entity(), b->chest(), g.solids().sees(p.eye(), b->chest()) && g.solids().shootsPast(p.eye(), b->chest())});
        }
        for (const Target* t : g.targets())
            if (t->hostile() && t->entity() != kNoEntity && length(t->middle() - p.eye()) < std::min(range, kUnaware)) p.foes.push_back({t->entity(), t->middle(), g.solids().sees(p.eye(), t->middle())});
    }

    // Nor does it do anything while it reels.
    static bool reel(Game& g, Placed& p) {
        p.reelWait = std::max(0.0f, p.reelWait - kStep);
        if (p.reels.empty()) return false;
        if (p.playing == p.reels && !p.player.finished()) {
            const LevelSolids::Query solid(g.solids(), Mover::Character, kNoEntity);
            p.motion.step(kStep, {}, 0, p.tuning, solid);
            return true;
        }
        p.reels.clear(), p.playing.clear();
        return false;
    }

    // While it leaps or strikes it does nothing else.
    bool strike(Game& g, Placed& p) {
        p.blowWait -= kStep, p.leapWait -= kStep;
        const auto way = [&](const Bandit& b) { return Vec3{b.feet().x - p.motion.feet.x, b.feet().y - p.motion.feet.y, 0}; };
        const auto side = [&](Vec3 d) { return std::remainder(std::atan2(d.y, d.x) - p.sentry.yaw(), 2 * kPi); };
        if (!p.blow) {
            if (p.blowWait > 0 || p.shown < p.opens || !p.motion.grounded) return false;
            const Bandit* who = nullptr;
            float best = 1e9f;
            for (const Sentry::Foe& f : p.foes) {
                const Bandit* b = f.clear ? g.banditAt(f.id) : nullptr;
                if (!b || b->dead() || std::fabs(b->feet().z - p.motion.feet.z) > 80) continue;
                if (const float d = flat(way(*b)); d < best) best = d, who = b;
            }
            if (!who) return false;
            const float a = side(way(*who));
            std::vector<const BotBlow*> fit;
            for (const BotBlow& b : p.def.blows)
                if (best >= b.least && best <= b.most && a >= b.from && a <= b.to && (!b.leaps || (p.leapWait <= 0 && open(g, p.motion.feet, who->feet())))) fit.push_back(&b);
            if (fit.empty()) return false;
            const BotBlow* const does = fit[size_t(g.random(0, 0.999f) * float(fit.size()))];
            if (does->chance < 1 && g.random(0, 1) >= does->chance) return p.leapWait = g.random(2, 5), false;
            p.blow = does, p.victim = who->entity(), p.blowFor = 0, p.landed = false;
            p.playing.clear();
            p.play(g, p.blow->clip.c_str(), false);
            p.leapWay = p.blow->leaps ? normalize(way(*who), {1, 0, 0}) * ((best - 45) / std::max(0.1f, contact(p).first)) : Vec3{};
        }
        p.blowFor += kStep;
        const auto [from, to] = contact(p);
        const Bandit* seen = g.banditAt(p.victim);
        const float away = seen ? flat(way(*seen)) : 1e9f;
        const LevelSolids::Query solid(g.solids(), Mover::Character, kNoEntity);
        MotionTuning quick = p.tuning;
        quick.walkSpeed = std::max(quick.walkSpeed, flat(p.leapWay));
        p.motion.step(kStep, p.blowFor < to && away > 45 ? p.leapWay : Vec3{}, 0, quick, solid);
        // The head follows whom it aims at anyway; the feet go with it.
        p.facing = p.sentry.yaw();
        if (Bandit* b = g.banditAt(p.victim); b && !b->dead() && b->quarry() && !p.landed && p.blowFor >= from && p.blowFor <= to && away < 60 + p.half() + 25 && std::fabs(b->feet().z - p.motion.feet.z) < 80) {
            p.landed = true;
            const Means means(g, "bot " + std::to_string(p.sound));
            g.strikeBody(*b, nullptr, p.blow->damage * p.power, b->chest(), normalize(way(*b), {1, 0, 0}), kNoEntity);
            g.log(p.blow->leaps ? "the bot leaps" : "the bot strikes");
        }
        if (p.blowFor < lasts(p)) return true;
        p.leapWait = p.blow->leaps ? g.random(2, 5) : p.leapWait, p.blowWait = g.random(p.def.blowWaitLeast, p.def.blowWaitMost);
        p.blow = nullptr, p.playing.clear();
        return true;
    }
    static float lasts(const Placed& p) { return p.player.clip() && p.player.clip()->seconds() > 0.2f ? p.player.clip()->seconds() : 0.9f; }
    // When its clip hits, in seconds.
    static std::pair<float, float> contact(const Placed& p) {
        const AnimClip* c = p.player.clip();
        const AnimEvents* list = c && p.model ? p.model->model.def.eventsOf(c->name()) : nullptr;
        const float all = lasts(p), a_picture = c && c->lastFrame() > 0 ? all / float(c->lastFrame()) : 0;
        if (list && a_picture > 0)
            for (const AnimEvent& e : list->events)
                if (e.type.compare(0, 18, "ae_startMeleeTrace") == 0 || e.type == "ae_meleePunch" || e.type == "ae_meleeKick") return {float(e.frame) * a_picture, float(e.frame + 5) * a_picture};
        return {0.4f * all, 0.6f * all};
    }
    static bool open(Game& g, Vec3 from, Vec3 to) {
        if (!g.solids().sees(from + Vec3{0, 0, 26}, to + Vec3{0, 0, 26})) return false;
        return g.assets().nav.empty() || g.assets().nav.walkStraight(from, to).reached;
    }

    void walk(Game& g, Placed& p) {
        const Vec3 feet = p.motion.feet;
        // After those who fight, but not far from the player; otherwise with him.
        Vec3 goal = g.playerFeet();
        float stop = p.motion.velocity.x * p.motion.velocity.x + p.motion.velocity.y * p.motion.velocity.y > 100 ? kNear : kFar, best = kGoAfter;
        if (g.phase() != Game::Phase::Dead)
            for (const auto& b : g.bandits()) {
                const Entity* e = g.world().get(b->entity());
                if (!e || !e->present() || !b->fighting() || b->dead() || !b->quarry() || length(b->feet() - g.playerFeet()) > kGoAfter) continue;
                if (const float d = length(b->feet() - feet); d < best) best = d, goal = b->feet(), stop = p.def.blows.empty() ? kKeepOff : 0.6f * p.def.blows[0].most;
            }
        bool blocked = false;
        if (best < kGoAfter) blocked = !g.solids().sees(p.eye(), goal + Vec3{0, 0, 60});
        Vec3 wish;
        if (flat(goal - feet) > stop || blocked) wish = toward(g, p, goal) * p.def.speed;
        const LevelSolids::Query solid(g.solids(), Mover::Character, kNoEntity);
        p.motion.step(kStep, wish, 0, p.tuning, solid);
        if (p.motion.feet.z < g.assets().solids.solid().bounds().min.z - 400) p.dead = kGoneAfter + 1;
        const float speed = flat(p.motion.velocity);
        if (speed > 25) p.sentry.face(turnTo(p.sentry.yaw(), std::atan2(p.motion.velocity.y, p.motion.velocity.x), p.sentry.tuning().turnRate * kStep));
        else p.sentry.face(p.facing);
        p.facing = p.sentry.yaw();
        if (p.shown < p.opens) return;  // it unfolds first
        if (speed < 25) return p.play(g, "combat/idle", true);
        const float a = std::remainder(std::atan2(p.motion.velocity.y, p.motion.velocity.x) - p.sentry.yaw(), 2 * kPi);
        p.play(g, std::fabs(a) < 0.8f ? "combat/runforward" : std::fabs(a) > 2.35f ? "combat/runback" : a > 0 ? "combat/runleft" : "combat/runright", true);
        if (const AnimClip* c = p.player.clip(); c && c->seconds() > 0)
            if (const float natural = flat(c->endRoot().translation) / c->seconds(); natural > 10) p.player.speed = clampf(speed / natural, 0.5f, 2);
    }

    static Vec3 toward(Game& g, Placed& p, Vec3 goal) {
        const NavMesh& nav = g.assets().nav;
        const Vec3 feet = p.motion.feet;
        if (!nav.empty() && (p.repath -= kStep) <= 0) {
            thread_local NavScratch scratch;
            NavOptions options;
            options.maxDrop = 320;
            options.obstacles = g.solids().obstacles().data(), options.obstacleCount = g.solids().obstacles().size();
            nav.findPath(feet, goal, options, scratch, p.path);
            p.next = 1, p.repath = g.random(0.35f, 0.55f);
        }
        Vec3 to = goal;
        while (p.next < p.path.points.size() && flat(p.path.points[p.next].position - feet) < 18) ++p.next;
        if (p.next < p.path.points.size()) {
            to = p.path.points[p.next].position;
            if (p.path.points[p.next].move == NavMove::BarrierUp && p.motion.grounded && to.z > feet.z + p.tuning.stepHeight && flat(to - feet) < 60)
                p.motion.velocity.z = std::sqrt(2 * p.tuning.gravity * (to.z - feet.z + 14)), p.motion.grounded = false;
        }
        return normalize(Vec3{to.x - feet.x, to.y - feet.y, 0}, {});
    }

    static void fire(Game& g, Placed& p) {
        const WeaponDef& w = p.def.weapon;
        const Means means(g, (p.bot() ? "bot " : "turret ") + std::to_string(p.sound));
        const Vec3 from = p.muzzle(), eye = p.eye();
        g.sound(w.shotSound, from, p.sound, "weapon");
        g.flash(from, 22);
        g.noise(p.eye(), kLoud, nullptr);
        // It aims from the middle of its head; the shots seem to come out of the barrel.
        const Vec3 aim = forwardFromAngles(p.heading(), p.sentry.pitch());
        for (int n = 0; n < std::max(1, w.pellets); ++n) {
            const Vec3 way = spreadDirection(aim, w.spread, g.rng()), end = eye + way * w.range;
            TraceHit wall;
            const bool stopped = g.solids().trace(eye, end, kShotContents, wall);
            const Vec3 stop = stopped ? wall.position : end;
            BodyHit body;
            Game::TargetHit met;
            Bandit* who = g.bodyOn(eye, stop, body, kNoEntity);
            Target* what = g.targetOn(eye, stop, met);
            if (what && who && body.fraction < met.fraction) what = nullptr;
            const Vec3 at = lerp(eye, stop, what ? met.fraction : who ? body.fraction : 1);
            if (n < 2) g.tracer(from, at);
            const float damage = w.damage * damageAt(w, length(at - eye)) * p.power;
            if (what) g.strikeTarget(*what, {damage, w.harm}, at, way, kNoEntity);
            else if (who && who->quarry()) g.strikeBody(*who, body.box, damage, at, way, kNoEntity, w.harm);
            else if (who) continue;  // as with the player's own shots: a friend who gets in the way is not hurt
            else if (stopped) g.impact(wall, n > 0);
        }
    }

    void steerCar(Game& g, const GameInput& in, bool off) {
        Remote& r = *remote_;
        g.solids().near(r.vehicle.position(), 500, r.ground.placed);
        DriveInput d = driveFromStick({clampf(in.right, -1, 1), clampf(in.forward, -1, 1)});
        if (in.throttle != 0) d.throttle = clampf(in.throttle, -1, 1), d.steer = clampf(in.right, -1, 1);
        d.engine = true, d.handbrake = in.handbrake, d.boost = in.boost;
        r.vehicle.step(d);
        for (const VehicleEvent& e : r.vehicle.takeEvents()) {
            if (e.type == VehicleEvent::Type::Recovered) r.camera.reset(r.vehicle);
            if (r.events.size() < 64) r.events.push_back(e);  // nobody may listen
        }
        r.camera.step(r.vehicle, {in.yaw, in.pitch});
        const float away = length(r.vehicle.position() - g.playerFeet());
        r.signal = 1 - clampf((away - (r.def.range - r.def.noise)) / std::max(1.0f, r.def.noise), 0, 1);
        if (!off && !r.off && r.signal > 0) return;
        const Vec3 at = r.vehicle.middle();
        const float yaw = r.playerYaw, heading = std::atan2(r.vehicle.forward().y, r.vehicle.forward().x);
        const std::string scraps = r.def.scraps;
        ProjectileDef bomb;
        const bool goesOff = readProjectile(*g.assets().decls, r.def.bomb, bomb);
        g.log(r.signal > 0 ? "set off the car" : "lost the car");
        spent_.push_back(std::move(remote_));
        g.placePlayer(g.playerFeet(), yaw);
        const Means means(g, "bomb car " + std::to_string(g.world().tick()));
        if (goesOff) g.explode(bomb, at, g.world().player());
        // What is left lies there to be taken, also after loading: it is a thing of the level from now on.
        if (TraceHit ground; !scraps.empty() && g.solids().trace(at, at - Vec3{0, 0, 400}, kContentsSolid | kContentsMoveableClip, ground)) {
            Axis lies;
            lies.x = {std::cos(heading), std::sin(heading), 0}, lies.y = {-lies.x.y, lies.x.x, 0};
            g.world().spawn(scraps, ground.position, lies);
        }
    }

    std::map<std::string, GadgetDef> defs_;
    std::vector<std::unique_ptr<Placed>> placed_;
    std::unique_ptr<Remote> remote_;
    std::vector<std::unique_ptr<Target>> spent_;  // gone, but Game::targets() may name them until the next step
    std::vector<Saved> saved_;
    std::string owed_, wasOut_;  // a car that was out when the game was saved; the first of an earlier version, which gave it back in that level only
    Placed* reach_ = nullptr;
    GadgetDef lens_;
    std::string chosen_, named_ = "?", shownName_;
    int shownCount_ = 0;
    Story* story_ = nullptr;
    float boost_ = 1, boostLeft_ = 0, raised_ = 0;
    bool looking_ = false, lensOn_ = false, held_ = false, useHeld_ = false, fireHeld_ = false;
    GameView view_;
    std::vector<JointMatrix> palette_;
};

}  // namespace

std::unique_ptr<GamePart> makeGadgetPart() { return std::make_unique<GadgetPart>(); }

}  // namespace rage::game
