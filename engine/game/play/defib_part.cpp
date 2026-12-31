// The defibrillator of the player's suit. Whoever falls while it is charged has some seconds to get up again where he
// lies: each thumb follows its own arrows, which charges it, and then he taps when a light is on its mark. The more charge
// and the better the aim, the more health he gets, and whoever stands close gets the shock. Without a charge, or after what
// the data excludes, it is a death like any; once it has begun he gets up in any case.
//
// From the data: how long it takes to recharge, the damage of the shock and its reach, the upgrades, the sounds, and what
// it is no help against (ignoreDefib). From the original's own screen for it (swf/defib): all the numbers under "its rules".
// There a stick is pushed and then its trigger is pulled, and at last both triggers at once; here a swipe is enough for the
// first and any thumb for the last, as there is nothing to feel on glass, and some have one hand only. How long he waits
// before it begins, how slow all else goes and how he is spared afterwards are guesses.
#include <algorithm>
#include <cmath>

#include "engine/game/play/bandit.h"
#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kSlow = 0.35f;                      // how fast all else goes on meanwhile
constexpr float kSecond = 1.0f / kTicksPerSecond / kSlow;  // of the player's time, in each step
constexpr float kFull = 100;                        // of the charge that one time takes
constexpr float kFall = 0.7f, kFirstFall = 8.0f;    // until the arrows come; the first time there is something to read, and a swipe ends that
// Its rules.
constexpr float kArrows = 8;                        // seconds for charging, or until it is full
constexpr float kRight = 0.08f, kWrong = 0.04f;     // of a full charge: what a right way adds and a wrong one takes
constexpr float kIdle = 2;                          // whoever adds nothing for so long loses as much as by a wrong one
constexpr float kPlaces = 50, kPace = 60;           // the light goes to and fro over so many, so many a second
constexpr float kNear = 5, kFar = 25;               // so many beside the mark: all of the charge, most of it, and beyond half
constexpr float kMost = 0.75f, kHalf = 0.5f;
constexpr float kWaits = 2, kFades = 0.6f;          // then the charge goes, so much a second
constexpr float kLeast = 0.1f;                      // of the health

constexpr float kReady = 0.4f;                      // the last swipe is no tap yet
constexpr float kFlash = 0.18f, kWrongFor = 0.4f;   // how long a right and a wrong way are to be seen
constexpr float kPeace = 1.5f;                      // on his feet again, nobody hits him for a moment
constexpr float kShocked = 3;                       // how long those who live through it are out of it
constexpr uint64_t kBeat = 1ull << 55;  // owner of its sound
constexpr const char* kRightSound = "ui/defib/select";
constexpr const char* kUsed = "engine/defib_used";  // kept with the campaign, as nothing there means a full one
constexpr const char* kKnown = "engine/defib_known";

class DefibPart : public GamePart {
    const char* name() const override { return "defibrillator"; }

    void begin(Game& g) override {
        DeclLibrary& decls = *g.assets().decls;
        const Field* player = decls.find("entitydef", "player");
        const Field* values = player ? player->find("edit.defibValues") : nullptr;
        if (!values) return;
        recharge_ = clampf(float(values->number("rechargeTime", 360)), 1, 36000);
        const std::string shock = values->text("dmgDefib");
        if (const Field* d = shock.empty() ? nullptr : decls.find("damage", shock)) {
            damage_ = clampf(float(d->number("edit.maxDamage")), 0, 10000);
            reach_ = clampf(float(d->number("edit.radius")), 0, 2000);
        }
        const auto sound = [&](const char* key, const char* otherwise) {
            const Field* props = decls.find("playerprops", player->text("edit.playerProps", "player/default"));
            if (!props) return std::string(otherwise);
            for (const char* at : {"edit.sounds.", "edit.playerSounds.", "edit."})
                if (const std::string s = props->text(std::string(at) + key); !s.empty()) return s;
            return std::string(otherwise);
        };
        beep_ = sound("sndDefibHeart", "items/defib/heartbeep"), zap_ = sound("sndDefibZap", "items/defib/zap");
        there_ = true;
        if (g.story()) used_ = clampf(float(g.story()->gameState(kUsed)), 0, 1000);
    }

    void event(Game& g, const Event& e) override {
        if (!there_ || e.type != Event::Type::Died || e.entity != g.world().player() || stage_ != Stage::None) return;
        look(g);
        if (g.driving() || g.failed() || most_ - used_ < kFull || !helps(g, e.other)) return;
        const bool known = g.story() ? g.story()->gameState(kKnown) != 0 : known_;
        enter(Stage::Fall, known ? kFall : kFirstFall);
        first_ = !known, known_ = true;
        if (g.story()) g.story()->setGameState(kKnown, 1);
        charge_ = 0, idle_ = 0;
        for (int i = 0; i < 2; ++i) before_[i] = way_[i] = 0, good_[i] = wrong_[i] = 0, turn(g, i);
        g.rising(true, kSlow);
        g.sound(beep_, g.playerEye(), kBeat);  // it goes on by itself
        g.log("defibrillator: begins");
    }

    void step(Game& g, const GameInput& in) override {
        if (!there_) return;
        if (stage_ == Stage::None) {
            if (used_ <= 0 || !g.playerAlive()) return;
            const int was = int(std::ceil(used_));
            if (ticks_++ % 60 == 0) look(g);
            used_ = std::max(0.0f, used_ - kFull / recharging_ / kTicksPerSecond);
            if (g.story() && int(std::ceil(used_)) != was) g.story()->setGameState(kUsed, int(std::ceil(used_)));
            return;
        }
        if (g.playerAlive()) return end(g);  // somebody else brought him back
        left_ -= kSecond;
        for (float* t : {&good_[0], &good_[1], &wrong_[0], &wrong_[1]}) *t = std::max(0.0f, *t - kSecond);
        const uint8_t now[2] = {in.riseLeft, in.riseRight};
        switch (stage_) {
        case Stage::None: break;
        case Stage::Fall:
            if (left_ <= 0 || (whole_ - left_ > kFall && (now[0] || now[1]))) enter(Stage::Arrows, kArrows);
            break;
        case Stage::Arrows:
            idle_ += kSecond;
            for (int i = 0; i < 2; ++i) {
                // A stick has to come back before it counts again.
                if (now[i] == 0 || now[i] == before_[i]) continue;
                if (now[i] == way_[i]) add(kRight), idle_ = 0, good_[i] = kFlash, wrong_[i] = 0, turn(g, i), g.sound(kRightSound, g.playerEye());
                else add(-kWrong), wrong_[i] = kWrongFor;
            }
            if (idle_ > kIdle) add(-kWrong), idle_ = 0;
            if (left_ <= 0 && charge_ <= 0) return rise(g, kLeast);  // nothing to aim for
            if (charge_ >= 1 || left_ <= 0) {
                enter(Stage::Aim, 1);
                began_ = g.riseTime(), g.takeRiseTap();
                mark_ = float(1 + g.rng()() % uint32_t(kPlaces));
            }
            break;
        case Stage::Aim: {
            const float tap = float(g.takeRiseTap() - began_), time = float(g.riseTime() - began_);
            if (tap >= kReady) fire(g, tap);
            else if (chargeAt(time) <= 0) fire(g, time);  // he waited for too long
            break;
        }
        }
        before_[0] = now[0], before_[1] = now[1];
    }

    bool wakes() override { return stage_ != Stage::None; }
    bool busy() override { return stage_ != Stage::None; }

    void hud(const Game& g, HudState& h) override {
        if (!there_) return;
        h.defibs = int((most_ - used_) / kFull + 1e-3f);
        h.defib = h.defibs > 0 ? 1 : clampf((most_ - used_) / kFull, 0, 1);
        if (stage_ == Stage::None || g.playerAlive()) return;
        HudState::Rise& r = h.rise;
        const float time = float(g.riseTime() - began_);
        r.on = true, r.arrows = stage_ == Stage::Arrows, r.aiming = stage_ == Stage::Aim;
        r.left = way_[0], r.right = way_[1], r.leftDone = good_[0] > 0, r.rightDone = good_[1] > 0, r.leftWrong = wrong_[0] > 0, r.rightWrong = wrong_[1] > 0;
        r.time = clampf(left_ / whole_, 0, 1), r.charge = r.aiming ? chargeAt(time) : charge_;
        if (r.aiming) r.light = lightAt(time) / kPlaces, r.mark = mark_ / kPlaces;
        h.title = "Defibrillator";
        if (stage_ == Stage::Aim) h.text = "Tap when the light is in the ring", h.textPad = "Pull a trigger when the light is in the ring";
        else h.text = "Swipe with both thumbs the way the arrows point", h.textPad = "Push both sticks the way the arrows point";
        if (stage_ == Stage::Fall && first_) {
            for (std::string* t : {&h.text, &h.textPad}) *t = "Your suit can bring you back. " + *t + ", again and again. That charges it. Then " + (t == &h.text ? "tap" : "pull a trigger") + " when the light is in the ring.";
        }
    }

    enum class Stage : uint8_t { None, Fall, Arrows, Aim };

    void enter(Stage s, float seconds) { stage_ = s, left_ = whole_ = seconds; }
    void end(Game& g) {
        stage_ = Stage::None;
        g.silence(kBeat);
        g.rising(false, 1);
    }
    void add(float share) { charge_ = clampf(charge_ + share, 0, 1); }

    // Never the same way again: his thumb is there already.
    void turn(Game& g, int side) {
        const uint8_t was = way_[side];
        while (way_[side] == was) way_[side] = uint8_t(1 + g.rng()() % 4);
    }

    // So many seconds after the light began.
    static float lightAt(float time) {
        const float way = std::fmod(std::max(0.0f, time) * kPace, 2 * kPlaces);
        return way > kPlaces ? 2 * kPlaces - way : way;
    }
    float chargeAt(float time) const { return std::max(0.0f, charge_ - std::max(0.0f, time - kWaits) * kFades); }

    void fire(Game& g, float time) {
        const float off = std::fabs(lightAt(time) - mark_);
        rise(g, std::max(kLeast, chargeAt(time) * (off <= kNear ? 1 : off < kFar ? kMost : kHalf)));
    }

    // What he has by now.
    void look(Game& g) {
        most_ = kFull, recharging_ = recharge_;
        DeclLibrary& decls = *g.assets().decls;
        for (const char* n : {"defibupgrade/doublecharge", "defibupgrade/doublerecharge"}) {
            const Field* d = g.inventory().count(n) > 0 ? decls.find("defibupgrade", n) : nullptr;
            if (!d) continue;
            most_ = std::max(most_, clampf(float(d->number("edit.maxCharge")), 0, 10 * kFull));
            if (const float t = float(d->number("edit.rechargeTime")); t >= 1) recharging_ = std::min(recharging_, t);
        }
    }

    // Not after a fall, nor what the data says so of. Only who did it is known here, so that is asked for what it does.
    static bool helps(Game& g, EntityId killer) {
        const Entity* by = g.world().get(killer);
        if (!by) return false;
        for (const char* key : {"damageDecl", "crushDamage"})
            if (const std::string n = by->fields.text(key); !n.empty())
                if (const Field* d = g.assets().decls->find("damage", n); d && d->boolean("edit.ignoreDefib", false)) return false;
        // Nor where the same would take him again at once, such as a current that he lies in.
        if (by && by->className == "idTrigger_Hurt" && by->present() && !by->hidden && by->clipBounds.valid()) {
            const Vec3 feet = g.playerFeet();
            if (by->clipBounds.overlaps({feet - Vec3{16, 16, 0}, feet + Vec3{16, 16, 40}})) return false;
        }
        return true;
    }

    void rise(Game& g, float share) {
        used_ += kFull;
        if (g.story()) g.story()->setGameState(kUsed, int(std::ceil(used_)));
        end(g);
        g.sound(zap_, g.playerEye());
        g.rise(share, kPeace);
        const Vec3 at = g.playerFeet() + Vec3{0, 0, 40};
        g.glow(at, reach_ * 0.6f, {0.4f, 0.7f, 1, 0.8f}, 0.35f);
        for (const std::unique_ptr<Bandit>& b : g.bandits()) {
            // Friends do not mind it, nor does anybody who is no enemy yet: the story may need them.
            const Entity* e = g.world().get(b->entity());
            if (!e || !e->present() || b->dead() || b->friendly() || !g.hostile(b->entity(), g.world().player())) continue;
            if (length(b->chest() - at) > reach_ + b->capsule().radius || !g.solids().sees(g.playerEye(), b->chest())) continue;
            g.world().damage(b->entity(), damage_, g.world().player());
            if (!b->dead()) b->shock(g, kShocked);
        }
        g.log("defibrillator: up again with " + std::to_string(int(share * 100 + 0.5f)) + " %");
    }

    bool there_ = false, known_ = false, first_ = false;
    float recharge_ = 360, damage_ = 0, reach_ = 0;
    float most_ = kFull, recharging_ = 360, used_ = 0;
    uint32_t ticks_ = 0;
    std::string beep_, zap_;
    Stage stage_ = Stage::None;
    float left_ = 0, whole_ = 1, charge_ = 0, idle_ = 0, mark_ = 0;
    double began_ = 0;  // when the light did
    uint8_t way_[2] = {}, before_[2] = {};
    float good_[2] = {}, wrong_[2] = {};
};

}  // namespace

std::unique_ptr<GamePart> makeDefibPart() { return std::make_unique<DefibPart>(); }

}  // namespace rage::game
