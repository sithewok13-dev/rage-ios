// The soldier of the Authority behind an energy shield. He walks up slowly, kneels behind it to fire, and is only to
// be hurt from the side or once the shield is gone. What explodes knocks him down from all sides, and he gets up without it.
#include <algorithm>
#include <cmath>
#include <utility>

#include "engine/game/play/fighter_kind.h"
#include "engine/game/play/kind_data.h"

namespace rage::game {
namespace {

constexpr float kTurns = kPi, kTurnsFree = 2.6f;  // radians a second: walking with the shield (bodyTurnRate.minRange), and without it. The second is a guess
constexpr float kDazed = 5;                        // seconds without it after a blast. Guess

class ShieldBearer : public FighterKind {
public:
    ShieldBearer(const KindData& d, const WeaponDef& weapon, const ClipSeconds& clips) : clips_(clips) {
        // So far he lets the enemy get off to the side before he turns on the spot.
        holds_ = std::clamp(d.turning(1, "maxAngle", 0.5f), 0.05f, 1.0f);
        shielded = true, turnRate = kTurns;
        range_ = std::min(weapon.range, 1024.0f);
        near_ = std::clamp(weapon.optimalMin, 120.0f, 400.0f), far_ = std::clamp(weapon.optimalMax, near_ + 60, 600.0f);
        restLeast_ = std::max(1.0f, weapon.pauseMin), restMost_ = std::max(restLeast_, weapon.pauseMax);
        close_ = std::clamp(d.number("closeMeleeDist", 90), 60.0f, 160.0f);
        blow_ = d.blow("closeMeleeKickDamage", 35);
        // The decl leaves out how long it takes. Guess: long enough to make use of it.
        back_ = 9, comesBack_ = d.number("shieldBackOnThreshold", 0.5f);
    }
    const char* name() const override { return "shield"; }

    void calm() override {
        doing_ = Doing::Nothing, order_.what = KindOrder::Do::AsUsual, order_.gait.clear(), order_.low = false;
        order_.blow = order_.reach = 0, order_.travels = false;
        next_.clear(), down_ = false;
        if (raises_) raise();
        if (gone_ > 0) gone_ = std::min(gone_, 0.01f);
    }
    void shieldBroke() override {
        if (!shielded) return;
        next_ = low_ && has("shield/combat/crouch/shieldgoesaway") ? "shield/combat/crouch/shieldgoesaway" : "shield/combat/sheildgoesaway";
        shielded = false, gone_ = back_, turnRate = kTurnsFree;
    }
    void hurt(float damage, bool front, const std::string& part, bool blast) override {
        if (doing_ == Doing::Down) return;
        if (blast && damage > 0.12f) {
            next_ = std::string("shield/pain/explosion/") + (front ? "front" : "back") + (low_ ? "_crouch" : "_a");
            down_ = true;
            return;
        }
        pain_ += damage;
        if (pain_ < 0.35f || shielded) return;
        pain_ = 0;
        next_ = std::string("shield/pain/stagger/") + (front ? "front/" : "back/") + (part.empty() ? "gut" : part);
        if (!has(next_)) next_ = std::string("shield/pain/stagger/") + (front ? "front" : "back") + "/gut";
    }

    const KindOrder& decide(const KindSight& s, std::mt19937& rng) override {
        order_.fire = false, order_.spread = 0, order_.plain = true;
        for (float* w : {&fireWait_, &strikeWait_, &kneelFor_}) *w = std::max(0.0f, *w - s.dt);
        if (gone_ > 0 && (gone_ -= s.dt) <= 0 && doing_ != Doing::Down) {
            gone_ = 0;
            next_ = "shield/combat/activateshield", raises_ = true;
        }
        if (!next_.empty()) {
            const std::string clip = std::exchange(next_, {});
            const bool down = std::exchange(down_, false);
            if (has(clip)) {
                perform(down ? Doing::Down : Doing::Other, clip, 0.3f, true);
                if (down) shielded = false;
                return order_;
            }
            if (raises_) raise();
        }
        if (doing_ != Doing::Nothing) {
            if (raises_ && s.done) raise();
            if (!s.done) return order_;
            // Whoever was knocked down fights without it for a while.
            if (doing_ == Doing::Down) {
                turnRate = kTurnsFree;
                if (gone_ < kDazed) gone_ = kDazed;
            }
            doing_ = Doing::Nothing, order_.blow = order_.reach = 0, order_.travels = false;
        }
        order_.turn = 1;
        if (!shielded) {
            // Without it he is a soldier like the others.
            order_.what = KindOrder::Do::AsUsual, order_.gait.clear(), order_.low = low_ = false;
            return order_;
        }
        if (s.sees && s.distance < close_ && std::fabs(s.rise) < 80 && strikeWait_ <= 0) {
            const float a = s.angle;
            const std::string clip = std::string("shield/combat/") + (std::fabs(a) < 0.7f ? (rng() % 2 ? "meleeforward" : "meleekick") : std::fabs(a) > 2.3f ? "meleeback" : a > 0 ? "meleeleft" : "meleeright");
            strikeWait_ = 1.4f;
            if (has(clip)) {
                perform(Doing::Other, clip, 0.3f, true);
                order_.blow = blow_, order_.reach = 60, order_.low = low_ = false;
                return order_;
            }
        }
        // Whoever steps out before him has a moment. Guess.
        if (s.sees && unseen_ > 1) fireWait_ = std::max(fireWait_, 0.6f);
        unseen_ = s.sees ? 0 : s.unseen;
        // Kneels when he stands still, and creeps on from there.
        if (kneelFor_ <= 0) kneels_ = !kneels_, kneelFor_ = std::uniform_real_distribution<float>(kneels_ ? 3 : 1.5f, kneels_ ? 5 : 3)(rng);
        const bool in = s.sees && s.distance <= far_;
        order_.what = !in ? KindOrder::Do::Approach : s.distance < 0.6f * near_ ? KindOrder::Do::BackOff : KindOrder::Do::Stand;
        order_.low = low_ = in && kneels_ && has("shield/combat/crouch/idle");
        order_.gait = low_ ? "shield/combat/crouch" : "shield/combat";
        // Near by he turns with the clips for it: to where the enemy was when the turn began, in the time of the clip
        // whatever the angle. So whoever runs round him close enough gets ahead of the shield. That reading is a guess.
        order_.turn = in ? 0 : 1;
        if (!in) turnFor_ = 0;
        else if (turnFor_ <= 0 && std::fabs(s.angle) > holds_) {
            order_.spinClip = order_.gait + (std::fabs(s.angle) > 2.1f ? "/turn157" : "/turn90") + (s.angle > 0 ? "left" : "right");
            turnFor_ = clips_(order_.spinClip);
            if (turnFor_ < 0.2f) turnFor_ = 0.55f, order_.spinClip.clear();
            turnFor_ *= eases;
            turnBy_ = s.angle / turnFor_;
        }
        order_.spin = turnFor_ > 0 ? turnBy_ : 0;
        turnFor_ -= s.dt;
        order_.speed = !in && s.distance > 1.6f * far_ ? 0 : 95;  // walks when near
        if (s.sees && s.mayFire && s.distance <= range_ && turnFor_ <= 0 && std::fabs(s.angle) < std::max(holds_, 0.25f) && fireWait_ <= 0) {
            order_.fire = true;
            fireWait_ = std::uniform_real_distribution<float>(restLeast_, restMost_)(rng);
        }
        return order_;
    }

private:
    enum class Doing : uint8_t { Nothing, Other, Down };
    bool has(const std::string& clip) const { return clips_(clip) > 0; }
    void raise() {
        raises_ = false, turnRate = kTurns, shielded = true, renews = comesBack_;
    }
    void perform(Doing what, const std::string& clip, float turn, bool travels) {
        doing_ = what, ++order_.serial;
        order_.what = KindOrder::Do::Perform, order_.clip = clip, order_.turn = turn, order_.travels = travels;
    }

    ClipSeconds clips_;
    KindOrder order_;
    Doing doing_ = Doing::Nothing;
    std::string next_;
    bool down_ = false, raises_ = false, low_ = false, kneels_ = false;
    float range_, near_, far_, restLeast_, restMost_, close_, blow_, back_, comesBack_;
    float holds_ = 0.5f;                // radians the enemy may be off before he turns
    float turnFor_ = 0, turnBy_ = 0;    // seconds left of the turn, and its radians a second
    float gone_ = 0, fireWait_ = 1, strikeWait_ = 0, kneelFor_ = 0, pain_ = 0, unseen_ = 1e9f;
};

}  // namespace

std::unique_ptr<FighterKind> makeShieldBearer(DeclLibrary& decls, const Field& edit, const WeaponDef& weapon, const ClipSeconds& clips) {
    if (edit.text("aiEditable.attachment.name").empty() || edit.number("maxShieldPoints") <= 0 || clips("shield/combat/walkforward") <= 0) return nullptr;
    return std::make_unique<ShieldBearer>(KindData(decls, edit), weapon, clips);
}

std::unique_ptr<FighterKind> makeKind(DeclLibrary& decls, const Field& edit, const WeaponDef& weapon, const ClipSeconds& clips) {
    for (const auto make : {makeShieldBearer, makeHeavy, makeSentrybot, makeLargeRanged})
        if (auto kind = make(decls, edit, weapon, clips)) return kind;
    return nullptr;
}

}  // namespace rage::game
