// Who is not its own master: shocked by electricity, or led by the player with a bolt of the crossbow.
#include "engine/game/play/deeds.h"
#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kControlFor = 25;       // seconds; not in the data
constexpr float kWalk = 68;               // as fast as the animation walks
constexpr float kPopAt = 0.45f;         // seconds into the last animation, if it does not say
constexpr const char* kInto = "mindcontrol/mindcontrol_into";
constexpr const char* kStand = "mindcontrol/mindcontrol_stand";
constexpr const char* kPop = "mindcontrol/mindcontrol_pop_fast";

}  // namespace

// ---- The person.

void Bandit::shock(Game& game, float seconds) {
    if (dead() || (sits_ && !stands_) || !(seconds > 0)) return;
    leave(game);  // his hands slip off the gun he stands at
    if (shock_ <= 0) {
        alias_.clear();
        play(game, named(game, "pain/shock"), true, 0.06f);
    }
    shock_ = std::max(shock_, std::min(seconds, 10.0f));
    reload_ = 0;
}

MindControl Bandit::mindControl(Game& game) const {
    const Entity* e = game.world().get(entity_);
    const std::string how = e ? e->fields.text("aiEditable.behaviors.decl") : "";
    const Field* b = how.empty() ? nullptr : game.assets().decls->find("aibehavior", how);
    const std::string type = b ? b->text("edit.mindControlType") : "";
    if (type == "AIMINDCONTROL_NONE") return MindControl::None;
    if (type == "AIMINDCONTROL_BERZERK" || type == "AIMINDCONTROL_RAGE") return MindControl::Rage;
    return MindControl::Led;
}

bool Bandit::canBeControlled(const Game& game) const { return !dead() && (!sits_ || stands_) && model_ && clip(game, kStand) && state_ != State::Enter; }

float Bandit::eventAt(const char* type, float fallback) const {
    const AnimEvents* list = player_.clip() && model_ ? model_->model.def.eventsOf(player_.clip()->name()) : nullptr;
    if (list)
        for (const AnimEvent& e : list->events)
            if (e.type == type) return clampf(float(e.frame) / float(std::max(1, player_.clip()->framesPerSecond())), 0, 10);
    return fallback;
}

void Bandit::control(Game& game, bool on) {
    if (on) leave(game);
    controlled_ = on;
    lead_ = {}, leadYaw_ = yaw_;
    shock_ = 0;
    if (on) enter(game, State::Idle), play(game, clip(game, kInto) ? kInto : kStand, false, 0.15f);
}

const char* Bandit::shockDeath(const Game& game) const {
    if (!(struckBy & kHarmElectric)) return nullptr;
    static const char* const names[] = {"death/electrocute", "death/electrocute2", "death/electrocute3"};
    for (size_t i = 0; i < 3; ++i)
        if (const char* n = names[(size_t(entity_) + i) % 3]; clip(game, n)) return n;
    return nullptr;
}

bool Bandit::held(Game& game, float dt) {
    if (shock_ <= 0 && !controlled_) return false;
    inState_ += dt;
    before_ = motion_.feet, yawBefore_ = yaw_;
    wish_ = {};
    if (controlled_) {
        wish_ = lead_;
        turnTo(leadYaw_, dt);
        if (performed() || alias_ != kInto) {
            const float speed = length(lead_);
            if (speed > 5) {
                const float a = std::remainder(std::atan2(lead_.y, lead_.x) - yaw_, 2 * kPi);
                const char* way = std::fabs(a) < 0.8f ? "forward" : std::fabs(a) > 2.35f ? "back" : a > 0 ? "left" : "right";
                const std::string walk = std::string("mindcontrol/mindcontrol_walk_") + way;
                play(game, clip(game, walk) ? walk : kStand, true);
            } else if (alias_ != kPop) {
                play(game, kStand, true);
            }
        } else {
            wish_ = {};
        }
    } else if ((shock_ -= dt) <= 0) {
        shock_ = 0, alias_.clear();
    }
    motion_.step(dt, wish_, 0, tuning_, LevelSolids::Query(game.solids(), Mover::Character, entity_));
    motion_.settle(dt);
    player_.update(dt);
    if (pain_ && (painFrame_ += dt * float(std::max(1, pain_->framesPerSecond()))) > pain_->lastFrame()) pain_ = nullptr;
    events(game);
    posed_ = false;
    if (shock_ > 0 && game.looks(0, 1) < 8 * dt) game.glow(chest() + Vec3{game.looks(-12, 12), game.looks(-12, 12), game.looks(-30, 30)}, 16, {0.4f, 0.65f, 1, 0.8f}, 0.12f);
    game.world().setTransform(entity_, motion_.feet, Axis::fromAngles(0, yaw_ * 180 / kPi, 0));
    return true;
}

// ---- The player who leads somebody: looks over his shoulder, walks him, and has him burst.

namespace {

class ControlPart : public GamePart {
public:
    const char* name() const override { return "control"; }

    bool control(Game& game, Bandit& who) override {
        const MindControl how = who.mindControl(game);
        if (how == MindControl::Rage && !who.dead() && who.quarry()) {
            // Nobody leads this one: it turns on everybody, its friends too. For how long the data do not say; here for good.
            const Entity* e = game.world().get(who.entity());
            const std::string side = "faction/berzerker";
            if (!e || game.sides().side(game.world(), who.entity()).faction == side) return false;
            game.sides().swap(who.entity(), {side, {}});
            game.sound("weapons/crossbow/posess_01", who.chest(), uint64_t(who.entity()));
            game.log("enrages " + e->name);
            return true;
        }
        if (who_ != kNoEntity || how == MindControl::None || !who.canBeControlled(game)) return false;
        who.control(game, true);
        who_ = who.entity(), age_ = 0, pop_ = -1, held_ = true;
        game.sound("weapons/crossbow/posess_01", who.chest(), uint64_t(who_));
        game.log("leads " + game.world().get(who_)->name);
        look(game, who);
        before_ = view_;
        return true;
    }

    void step(Game& game, const GameInput& in) override {
        if (who_ == kNoEntity) return;
        Bandit* who = game.banditAt(who_);
        const Entity* e = game.world().get(who_);
        // Shot by his friends, or the player was.
        if (!who || !e || !e->present() || who->dead() || !game.playerAlive()) return end(game, who);
        age_ += kStep;
        const bool press = in.fire || in.use || in.throwItem;
        const bool pull = press && !held_;
        held_ = press;
        if (pop_ < 0) {
            Vec3 way = forwardFromAngles(game.yaw(), 0) * clampf(in.forward, -1, 1) + rightFromYaw(game.yaw()) * clampf(in.right, -1, 1);
            if (const float l = length(way); l > 1) way = way * (1 / l);
            who->lead(way * kWalk, game.yaw());
            if ((pull && age_ > 0.8f) || age_ > kControlFor) {
                pop_ = 0;
                who->lead({}, game.yaw());
                who->perform(game, kPop, false, 0.08f);
                popAt_ = who->eventAt("ae_mindControlPop", kPopAt);
            }
        } else {
            pop_ += kStep;
            who->lead({}, game.yaw());
        }
        look(game, *who);
        if (pop_ > popAt_) burst(game, *who);
    }

    const GameView* seat(float ahead) override {
        if (who_ == kNoEntity) return nullptr;
        shown_ = view_;
        shown_.eye = lerp(before_.eye, view_.eye, ahead);
        return &shown_;
    }

    void hud(const Game&, HudState& h) override {
        if (who_ == kNoEntity) return;
        h.prompt = "Blow him up";
        h.scope = false, h.fists = true, h.aim = 1;
    }

private:
    static constexpr float kStep = 1.0f / kTicksPerSecond;

    void look(Game& game, const Bandit& who) {
        before_ = view_;
        const float yaw = game.yaw(), pitch = clampf(game.pitch(), -0.9f, 0.7f);
        const Vec3 dir = forwardFromAngles(yaw, pitch), head = who.eye() + Vec3{0, 0, 8};
        Vec3 eye = head - dir * 105 + rightFromYaw(yaw) * 22;
        TraceHit wall;
        if (game.solids().trace(head, eye, kShotContents, wall)) eye = lerp(head, wall.position, 0.9f);
        view_.eye = eye, view_.yaw = yaw, view_.pitch = pitch;
        view_.fovY = 2 * std::atan(std::tan(radians(80.0f) * 0.5f) * 9 / 16);
    }

    void end(Game& game, Bandit* who) {
        if (who) who->control(game, false);
        who_ = kNoEntity;
    }

    void burst(Game& game, Bandit& who) {
        DeclLibrary& decls = *game.assets().decls;
        ProjectileDef blast;
        blast.name = "led " + std::to_string(who.entity());
        const Field* d = decls.find("damage", "damage/mindcontrol/splash");
        blast.blast = d ? float(d->number("edit.maxDamage", 200)) : 200, blast.blastRadius = d ? clampf(float(d->number("edit.radius", 256)), 0, 2000) : 256;
        blast.blastHarm = kHarmHealth | kHarmExplosion;
        blast.breakSound = "weapon/regime_rocketlauncher/st_rocket_explosion_pitched_up";
        const Vec3 at = who.chest();
        const EntityId player = game.world().player();
        for (int i = 0; i < 6; ++i) game.blood(at + Vec3{game.looks(-16, 16), game.looks(-16, 16), game.looks(-30, 24)}, normalize(Vec3{game.looks(-1, 1), game.looks(-1, 1), game.looks(0, 1)}));
        who.control(game, false);
        who_ = kNoEntity;
        who.blownUp = true;
        const Means means(game, "his own bolt");
        game.strikeBody(who, nullptr, 1000, at, {0, 0, 1}, player, kHarmHealth | kHarmExplosion | kHarmGibs);
        const Means others(game, blast.name);
        game.explode(blast, at, player);
    }

    EntityId who_ = kNoEntity;
    float age_ = 0, pop_ = -1, popAt_ = kPopAt;
    bool held_ = false;
    GameView view_, before_, shown_;
};

}  // namespace

std::unique_ptr<GamePart> makeControlPart() { return std::make_unique<ControlPart>(); }

}  // namespace rage::game
