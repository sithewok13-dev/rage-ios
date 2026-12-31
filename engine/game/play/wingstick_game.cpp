// The training with wingsticks: targets come up one after the other, and enough of them have to be hit in time.
// The level says where the player stands, how long it takes and what it needs (idMiniGameVolume_Wingstick), and has
// the targets (idWingStickGameTarget). It starts when the level activates it, and again by its prompt.
#include <algorithm>
#include <cmath>

#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr const char* kSignal = "wingstick game";
constexpr float kDt = 1.0f / kTicksPerSecond;
constexpr float kReady = 2.5f;      // before the first target
constexpr float kNext = 0.35f;      // from one target to the next; longer than timeToIgnoreHit, so no hit counts twice
constexpr float kWarnFor = 5;       // the last seconds are counted
constexpr float kBetweenRemarks = 5;

JobState jobOf(World& world, const Field& f) {
    for (const Field* c : f.list("activateConditions"))
        if (const std::string job = c->text("jobDecl"); !job.empty()) return world.jobs().state(job);
    const std::string job = f.text("completionJob");
    return job.empty() ? JobState::None : world.jobs().state(job);
}

class VolumeLogic : public EntityLogic {
    // Not before somebody has asked for it.
    const char* prompt(World& world, const Entity& self) override {
        const JobState s = jobOf(world, self.fields);
        return s == JobState::Accepted || s == JobState::ReadyToTurnIn || s == JobState::Completed ? "Throw wingsticks" : nullptr;
    }
    void use(World& world, Entity& self, EntityId user) override { activate(world, self, user); }
    void activate(World& world, Entity& self, EntityId by) override { world.emit(Event::Type::Signal, self.id, by, kSignal); }
};
class TargetLogic : public EntityLogic {};

class WingstickPart : public GamePart {
public:
    const char* name() const override { return "wingsticks"; }

    void classes(World& world) override {
        world.registerClass("idMiniGameVolume_Wingstick", [] { return std::make_unique<VolumeLogic>(); });
        world.registerClass("idWingStickGameTarget", [] { return std::make_unique<TargetLogic>(); });
    }

    void event(Game& game, const Event& e) override {
        if (e.type != Event::Type::Signal) return;
        if (e.text == kSignal && !running_) start(game, e.entity);
        if (e.text == "dummy hit" && running_ && up_ != kNoEntity && e.entity == up_) hit(game);
    }

    void begin(Game& game) override {
        // Left over if the game was saved or the level left in the middle of it.
        const std::string stick = "throwable/wingstick_minigame";
        if (const int n = game.inventory().count(stick)) game.spend(stick, n);
        // And the target that was up lies down again.
        for (const Entity& e : game.world().entities()) {
            if (e.className != "idWingStickGameTarget") continue;
            const Axis unit;
            const Field* m = e.fields.find("spawnOrientation.mat");
            game.world().setTransform(e.id, e.origin, m ? Axis{m->vector("mat[0]", unit.x), m->vector("mat[1]", unit.y), m->vector("mat[2]", unit.z)} : unit);
        }
    }

    bool steer(Game& game, GameInput& in) override {
        if (!running_) return false;
        GameInput only;
        const float yaw = std::remainder(game.yaw() - yaw_, 2 * kPi);
        only.yaw = clampf(yaw + in.yaw, -maxYaw_, maxYaw_) - yaw;
        only.pitch = clampf(game.pitch() + in.pitch, -maxPitch_, maxPitch_) - game.pitch();
        // Whatever button one would throw or shoot with.
        only.throwItem = left_ > 0 && ready_ <= 0 && wait_ <= 0 && (in.fire || in.throwItem);
        if (only.throwItem) {
            if (game.inventory().count(stick_) == 0) game.give(stick_, 1, true);
            game.selectThrowable(stick_);
            wait_ = betweenThrows_;
        }
        in = only;
        return true;
    }

    std::string note() override {
        if (!running_) return {};
        if (ready_ > 0) return "Get ready";
        return std::to_string(points_) + " of " + std::to_string(goal_) + " points, " + std::to_string(int(std::ceil(std::max(0.0f, left_)))) + " seconds left";
    }

    void step(Game& game, const GameInput&) override {
        swing(game);
        if (!running_) return;
        const Entity* volume = game.world().get(volume_);
        if (!volume || !volume->present() || !game.playerAlive()) return stop(game);
        wait_ -= kDt, remark_ -= kDt;
        if (ready_ > 0) {
            if ((ready_ -= kDt) <= 0) say(game, "sndStartGame", true);
            return;
        }
        const float before = left_;
        left_ -= kDt;
        if (left_ <= 0) return finish(game);
        if (left_ < kWarnFor && std::ceil(before) != std::ceil(left_)) game.sound(volume->fields.text("sndTimeWarning"), game.playerEye());
        if (before > length_ * 0.4f && left_ <= length_ * 0.4f && points_ < goal_) say(game, "sndHurryUp", true);
        else if (thrown_ && !flying(game)) {
            thrown_ = false;
            if (!struck_) say(game, left_ < length_ / 2 ? "sndDoBetter" : "sndComeOn");
        }
        if (flying(game) && !thrown_) thrown_ = true, struck_ = false;
        if (up_ == kNoEntity && (next_ -= kDt) <= 0) raise(game);
    }

private:
    struct Target {
        EntityId entity = kNoEntity;
        Axis rest;            // lying down, as the level has it
        float angle = 90;     // it turns by this to stand
        int about = 0;        // axis: roll, pitch, yaw
        float upSpeed = 45, downSpeed = 35;  // degrees in a step
        float now = 0;
        Vec3 middle;          // of the board, from its hinge
        float radius = 26;
    };
    static Axis turned(const Target& t, float by) {
        const float a = t.angle < 0 ? -by : by;
        return t.rest * Axis::fromAngles(t.about == 1 ? a : 0, t.about == 2 ? a : 0, t.about == 0 ? a : 0);
    }

    void start(Game& game, EntityId id) {
        const Entity* v = game.world().get(id);
        if (!v || !game.playerAlive() || game.driving()) return;
        const Field& f = v->fields;
        std::vector<Target> targets;
        for (const std::string& n : f.names("targetPopup")) {
            const Entity* e = game.world().find(n);
            if (!e || !e->present()) continue;
            Target t;
            t.entity = e->id, t.rest = e->axis;
            // One that is still on its way down is known already.
            for (const Target& old : targets_)
                if (old.entity == e->id) t.rest = old.rest, t.now = old.now;
            t.angle = float(e->fields.number("popupAngle", 90));
            const std::string about = e->fields.text("popupAngleToRotateAround");
            t.about = about == "RA_YAW" ? 2 : about == "RA_ROLL" ? 0 : 1;
            t.upSpeed = clampf(float(e->fields.number("popupSettings.popupSpeed", 45)), 1, 90);
            t.downSpeed = clampf(float(e->fields.number("popupSettings.downSpeed", 35)), 1, 90);
            if (game.assets().shapes)
                if (const std::shared_ptr<const SolidShape> shape = game.assets().shapes(e->fields.text("clipModelInfo.clipModelName"))) {
                    const Aabb box = shape->mesh.bounds();
                    t.middle = box.center();
                    const Vec3 size = box.max - box.min;
                    t.radius = clampf(std::max({size.x, size.y, size.z}) / 2, 8, 60);
                    // It stands up, whichever way round that is.
                    if (turned(t, std::fabs(t.angle)).toWorld(t.middle).z < 0) t.angle = -t.angle;
                }
            targets.push_back(t);
        }
        if (targets.empty()) return game.log("no targets for " + v->name);
        volume_ = id, targets_ = std::move(targets);
        up_ = last_ = kNoEntity;
        stick_ = lowerName(f.text("wingStickDecl", "throwable/wingstick"));
        length_ = left_ = clampf(float(f.number("gameLength", 45)), 5, 600);
        goal_ = std::clamp(int(f.number("goalPoints", 10)), 1, 1000);
        betweenThrows_ = clampf(float(f.number("minDelayBetweenThrows", 1500)) / 1000, 0.3f, 10);
        maxYaw_ = radians(clampf(float(f.number("maxYaw", 45)), 5, 180)), maxPitch_ = radians(clampf(float(f.number("maxPitch", 45)), 5, 80));
        points_ = 0, ready_ = kReady, next_ = 0, wait_ = 0, remark_ = 0;
        thrown_ = struck_ = false;
        before_ = game.inventory().throwable();
        const Entity* at = game.world().find(f.text("bindTarget"));
        const Vec3 feet = at ? at->origin : v->origin;
        yaw_ = at ? std::atan2(at->axis.x.y, at->axis.x.x) : game.yaw();
        game.placePlayer(feet, yaw_);
        running_ = true;
        music_ = game.music();
        if (const std::string m = f.text("gameMusic"); !m.empty()) game.music(m, true);
        say(game, "sndInstructions", true);
        game.log("wingstick game starts");
    }

    void raise(Game& game) {
        // Not the same twice in a row.
        std::vector<size_t> which;
        for (size_t i = 0; i < targets_.size(); ++i)
            if (targets_.size() == 1 || targets_[i].entity != last_) which.push_back(i);
        if (which.empty()) return;
        const Target& t = targets_[which[game.rng()() % which.size()]];
        up_ = last_ = t.entity;
        if (const Entity* e = game.world().get(up_)) game.sound(e->fields.text("sndAccel"), e->origin);
    }

    void hit(Game& game) {
        const Entity* e = game.world().get(up_);
        const int points = e ? std::clamp(int(e->fields.number("points", 1)), 0, 1000) : 0;
        if (e) game.sound(e->fields.text("sndDamaged"), e->origin);
        up_ = kNoEntity, next_ = kNext, struck_ = true;
        points_ += points;
        game.log("wingstick game: " + std::to_string(points_) + " points");
        if (points_ >= goal_) return finish(game);
        say(game, "sndGoodJob");
    }

    void finish(Game& game) {
        const bool won = points_ >= goal_;
        const Entity* v = game.world().get(volume_);
        const std::string job = v ? v->fields.text("completionJob") : "";
        say(game, won ? "sndPass" : "sndFailed", true);
        stop(game);
        game.log(won ? "wingstick game won" : "wingstick game lost");
        if (won && !job.empty() && game.world().jobs().state(job) == JobState::Accepted) game.world().applyJob(job, JobState::ReadyToTurnIn);
    }

    void stop(Game& game) {
        running_ = false, up_ = kNoEntity;
        if (const int n = game.inventory().count(stick_)) game.spend(stick_, n);
        if (!before_.empty()) game.selectThrowable(before_);
        game.music(music_, true);
        const Entity* v = game.world().get(volume_);
        const Entity* back = v && v->fields.boolean("teleportPlayerBack") ? game.world().find(v->fields.text("teleportPos")) : nullptr;
        if (back && game.playerAlive()) game.placePlayer(back->origin, std::atan2(back->axis.x.y, back->axis.x.x));
    }

    // Moves the targets, and tells what a wingstick may turn to.
    void swing(Game& game) {
        game.dummies.clear();
        for (Target& t : targets_) {
            const Entity* e = game.world().get(t.entity);
            if (!e) continue;
            const float to = t.entity == up_ ? std::fabs(t.angle) : 0, was = t.now;
            t.now = t.now < to ? std::min(to, t.now + t.upSpeed) : std::max(to, t.now - t.downSpeed);
            if (t.now != was) {
                game.world().setTransform(t.entity, e->origin, turned(t, t.now));
            }
            if (t.entity == up_ && t.now >= to) game.dummies.push_back({t.entity, e->origin + e->axis.toWorld(t.middle), t.radius});
        }
    }

    bool flying(const Game& game) const {
        return std::any_of(game.flying().begin(), game.flying().end(), [](const Projectile& p) { return p.def().kind == ProjectileDef::Kind::Wingstick; });
    }

    // One line or one of several.
    void say(Game& game, const char* what, bool always = false) {
        const Entity* v = game.world().get(volume_);
        if (!v || (!always && remark_ > 0)) return;
        std::vector<std::string> lines = v->fields.names(what);
        if (lines.empty()) lines.push_back(v->fields.text(what));
        const std::string& line = lines[game.rng()() % lines.size()];
        if (line.empty() || line == "NULL") return;
        remark_ = kBetweenRemarks;
        const Entity* who = game.world().find(v->fields.text("trainer"));
        game.tell(line, who ? who->origin + Vec3{0, 0, 64} : v->origin, uint64_t(who ? who->id : v->id));
    }

    bool running_ = false, thrown_ = false, struck_ = false;
    EntityId volume_ = kNoEntity, up_ = kNoEntity, last_ = kNoEntity;
    std::vector<Target> targets_;
    std::string stick_, before_, music_;  // what is thrown; what was to be thrown, and what was playing
    float length_ = 0, left_ = 0, ready_ = 0, next_ = 0, wait_ = 0, remark_ = 0, betweenThrows_ = 1.5f;
    float yaw_ = 0, maxYaw_ = 0, maxPitch_ = 0;
    int points_ = 0, goal_ = 10;
};

}  // namespace

std::unique_ptr<GamePart> makeWingstickPart() { return std::make_unique<WingstickPart>(); }

}  // namespace rage::game
