#include "engine/game/play/cli/stranger.h"

#include <cmath>
#include <cstdio>
#include <set>
#include <vector>

#include "engine/game/app/touch_layout.h"
#include "engine/game/play/projectile.h"

namespace rage::game {
namespace {

using app::TouchButton;
constexpr const char* kButtons[app::kTouchButtons] = {"fire", "aim", "reload", "jump", "crouch", "use", "heal", "weapon", "throw", "next throw", "ammo", "melee", "scope", "gadget", "boost", "handbrake", "recover", "accept", "decline"};
constexpr const char* kGuns[] = {"weapon/fists", "weapon/pistol", "weapon/settlermachinegun", "weapon/regimemachinegun", "weapon/rifle", "weapon/crossbow",
                                 "weapon/doublebarrelshotgun", "weapon/regimeshotgun", "weapon/plasmarifle", "weapon/regimerocketlauncher"};
constexpr const char* kThrown[] = {"throwable/wingstick", "throwable/wingstick_multitarget", "throwable/grenade/highexplosive", "throwable/grenade/emp", "throwable/grenade/cluster", "throwable/grenade/befuddler"};
constexpr const char* kUsed[] = {"deployable/turret", "deployable/turretfull", "deployable/sentrybot", "deployable/sentrybotupgrade", "vehicle/rcbombcontroller", "vehicle/rcbombcontroller_upgrade",
                                 "damageboost/damageboost", "inventory/health/bandages", "inventory/health/health_regen_pack", "inventory/health/adrenaline_boost"};

GameInput pressed(TouchButton b) {
    GameInput in;
    switch (b) {
        case TouchButton::Fire: in.fire = true; break;
        case TouchButton::Aim: in.aim = true; break;
        case TouchButton::Reload: in.reload = true; break;
        case TouchButton::Jump: in.jump = true; break;
        case TouchButton::Crouch: in.crouch = true; break;
        case TouchButton::Use: in.use = true; break;
        case TouchButton::Heal: in.heal = true; break;
        case TouchButton::Weapon: in.nextWeapon = true; break;
        case TouchButton::Throw: in.throwItem = true; break;
        case TouchButton::NextThrow: in.nextThrowable = true; break;
        case TouchButton::Ammo: in.nextAmmo = true; break;
        case TouchButton::Melee: in.melee = true; break;
        case TouchButton::Scope: in.nextScope = true; break;
        case TouchButton::Gadget: in.gadget = true; break;
        case TouchButton::Boost: in.boost = true; break;
        case TouchButton::Handbrake: in.handbrake = true; break;
        case TouchButton::Recover: in.recover = true; break;
        case TouchButton::Accept: in.accept = true; break;
        case TouchButton::Decline: in.decline = true; break;
        case TouchButton::Count: break;
    }
    return in;
}
bool isHeld(TouchButton b) { return b == TouchButton::Aim || b == TouchButton::Crouch || b == TouchButton::Boost || b == TouchButton::Handbrake; }

class Trial {
public:
    explicit Trial(Stranger& s) : s_(s) {}

    int all() {
        feet_ = g().playerFeet(), yaw_ = g().yaw(), pitch_ = g().pitch();
        crouched_ = g().playerCrouching();
        rest(1);
        tell("the glass here: " + shown());
        std::set<std::string> done;
        for (const char* gun : kGuns) {
            if (std::string(gun) != "weapon/fists") g().give(gun, 1, true);
            WeaponDef w;
            if (!g().readArm(gun, w, "")) {
                tell(std::string(gun) + ": not there");
                continue;
            }
            if (w.loads.empty()) with(gun, "");
            for (const WeaponDef::Load& l : w.loads) with(gun, l.ammo);
        }
        if (s_.pockets)
            for (const char* t : kThrown) thrown(t);
        for (const char* u : kUsed) used(u);
        // What has nothing to do with what is in the hands.
        for (const TouchButton b : {TouchButton::Jump, TouchButton::Crouch, TouchButton::Weapon, TouchButton::NextThrow, TouchButton::Throw, TouchButton::Boost, TouchButton::Handbrake}) press(b, "by itself", 0.5f), rest(1);
        if (g().seated() || g().driving())
            for (const TouchButton b : {TouchButton::Fire, TouchButton::Heal}) press(b, "in it", 0.5f), rest(0.5f);
        return odd_;
    }

    // Every button in the middle of what every other one began. Nothing of what he carries may get lost or more by that, and
    // the gun in his hands has to be of use again.
    int mixed() {
        feet_ = g().playerFeet(), yaw_ = g().yaw(), pitch_ = g().pitch();
        rest(1);
        const TouchButton all[] = {TouchButton::Fire, TouchButton::Aim, TouchButton::Reload, TouchButton::Jump, TouchButton::Crouch, TouchButton::Heal, TouchButton::Weapon,
                                   TouchButton::Throw, TouchButton::NextThrow, TouchButton::Ammo, TouchButton::Melee, TouchButton::Gadget, TouchButton::Use};
        for (const char* gun : kGuns) {
            if (std::string(gun) != "weapon/fists") g().give(gun, 1, true);
            WeaponDef w;
            if (!g().readArm(gun, w, "")) continue;
            for (const WeaponDef::Load& l : w.loads) g().give(l.ammo, 60, true);
            int tried = 0;
            for (const WeaponDef::Load& l : w.loads)
                for (const TouchButton a : all)
                    for (const TouchButton b : all)
                        for (const float after : {0.05f, 0.3f, 0.9f}) {
                            if (a == b || (after > 0.5f && a != TouchButton::Reload && a != TouchButton::Fire && a != TouchButton::Weapon && a != TouchButton::Ammo)) continue;
                            tried += pair(gun, l.ammo, a, b, after);
                        }
            tell(std::string(gun) + ": " + std::to_string(tried) + " pairs");
        }
        return odd_;
    }

private:
    Game& g() { return s_.game(); }

    // All that he has of a kind, in the guns or not.
    int rounds() {
        int n = 0;
        for (const Inventory::Weapon& w : g().inventory().weapons()) n += w.name == g().gun().def().name ? g().gun().clip() : w.clip;
        for (const auto& [item, count] : g().inventory().state().items)
            if (item.rfind("ammo/", 0) == 0) n += count;
        return n;
    }
    int things(const char* folder) {
        int n = 0;
        for (const auto& [item, count] : g().inventory().state().items)
            if (item.rfind(folder, 0) == 0) n += count;
        return n;
    }
    bool pair(const std::string& gun, const std::string& ammo, TouchButton a, TouchButton b, float after) {
        const std::string how = gun + (ammo.empty() ? "" : " " + ammo) + ", " + kButtons[int(a)] + " and after " + std::to_string(after).substr(0, 4) + " s " + kButtons[int(b)];
        // As at first: this gun with these rounds, some of them gone, and enough of all else.
        if (g().driving() || g().seated()) run(0.05f, pressed(TouchButton::Use)), run(1.5f);
        if (g().hud().remote) run(0.05f, pressed(TouchButton::Fire)), run(3);
        if (!ammo.empty() && g().inventory().count(ammo) < 20) g().give(ammo, 60, true);
        for (const char* t : {"throwable/wingstick", "throwable/grenade/highexplosive", "inventory/health/bandages", "deployable/turret"})
            if (g().inventory().count(t) < 2) g().give(t, 2, true);
        if (g().gun().def().name != gun || g().gun().def().ammo != ammo) {
            if (!g().choose(gun, ammo)) return false;
            for (int n = 0; n < 80 && !(g().gun().def().name == gun && g().gun().def().ammo == ammo); ++n) run(0.1f);
            run(1);
            if (g().gun().def().name != gun) return odd(how + ": the gun did not come"), false;
        }
        ready(8);
        g().placePlayer(feet_, yaw_), g().face(yaw_, pitch_);
        if (Entity* self = g().world().get(g().world().player()); self && self->actor) self->actor->health = self->actor->maxHealth * 0.6f;
        run(0.3f);
        if (g().gun().clip() == g().gun().def().clipSize && !g().gun().def().melee) run(g().gun().def().chargeSeconds > 0 ? g().gun().def().chargeSeconds + 0.3f : 0.05f, pressed(TouchButton::Fire)), run(1.2f), ready(8), run(0.3f);
        const int rounds0 = rounds(), thrown0 = things("throwable/"), bandages0 = things("inventory/health/"), put0 = things("deployable/");
        if (!offered(a)) return false;
        const GameInput first = pressed(a), second = pressed(b);
        run(0.05f, first);
        run(after, isHeld(a) ? first : GameInput());
        if (!offered(b)) return run(1), false;
        run(isHeld(b) ? 0.5f : 0.05f, second);
        run(1.5f);
        const bool fired = a == TouchButton::Fire || b == TouchButton::Fire;
        if (g().driving() || g().seated()) run(0.05f, pressed(TouchButton::Use)), run(1.5f);
        if (g().hud().remote) run(0.05f, pressed(TouchButton::Fire)), run(3);
        if (!ready(10)) odd(how + ": still busy");
        // More is right for what "use" picks up, and for bolts that are pulled out again.
        const auto lost = [&](const char* what, int before, int now, int most) {
            if (before - now > most || (now > before && b != TouchButton::Use && gun != "weapon/crossbow")) odd(how + ": " + what + " " + std::to_string(before) + ">" + std::to_string(now));
        };
        lost("rounds", rounds0, rounds(), fired ? 12 : 0);
        lost("thrown things", thrown0, things("throwable/"), a == TouchButton::Throw || b == TouchButton::Throw);
        lost("bandages", bandages0, things("inventory/health/"), a == TouchButton::Heal || b == TouchButton::Heal);
        lost("turrets", put0, things("deployable/"), a == TouchButton::Gadget || b == TouchButton::Gadget);
        for (int n = 0; n < 20 && (g().hud().aim > 0.05f || g().hud().crouching); ++n) run(0.1f);
        const HudState h = g().hud();
        if (h.aim > 0.05f || h.crouching) odd(how + ": aims or crouches on and on");
        // And it fires, or strikes.
        const int before = rounds();
        hands_.clear();
        const float charge = g().gun().def().chargeSeconds;
        for (int n = 0; n < 40 && rounds() == before && hands_.empty(); ++n) run(charge > 0 ? charge + 0.3f : 0.05f, pressed(TouchButton::Fire)), run(0.2f);
        if (rounds() == before && hands_.empty()) odd(how + ": does not fire any more");
        return true;
    }

    // What a player can see or hear of what he has done.
    struct State {
        int clip, reserve, bandages, throwables, gadgets, vehicleAmmo, repairs, scope;
        std::string weapon, ammo, throwable, gadget, prompt, text, vehicleWeapon;
        float health, aim;
        bool reloading, crouching, driving, seated, remote, offer;
        std::string hands;
    };
    State now() {
        const HudState h = g().hud();
        return {h.clip, h.reserve, h.bandages, h.throwables, h.gadgets, h.vehicleAmmo, h.repairs, h.scopeLevel, h.weapon, h.ammo, h.throwable, h.gadget, h.prompt, h.text, h.vehicleWeapon,
                h.health, h.aim, h.reloading, h.crouching, h.driving, h.seated, h.remote, h.offer, g().handsDo()};
    }
    void note(const State& a, const State& b) {
        const auto num = [&](const char* what, double x, double y) {
            char text[80];
            if (std::fabs(x - y) > 0.01) std::snprintf(text, sizeof(text), "%s %g>%g", what, std::round(x * 10) / 10, std::round(y * 10) / 10), happened_.insert(text);
        };
        const auto word = [&](const char* what, const std::string& x, const std::string& y) {
            if (x != y && !y.empty()) happened_.insert(std::string(what) + " \"" + y + "\"");
        };
        num("clip", a.clip, b.clip), num("reserve", a.reserve, b.reserve), num("bandages", a.bandages, b.bandages), num("throwables", a.throwables, b.throwables);
        num("gadgets", a.gadgets, b.gadgets), num("car rounds", a.vehicleAmmo, b.vehicleAmmo), num("repairs", a.repairs, b.repairs), num("scope", a.scope, b.scope);
        if (b.health > a.health + 0.5f) happened_.insert("healed");
        if (b.health < a.health - 0.5f) happened_.insert("hurt");
        num("aims", a.aim > 0.5f, b.aim > 0.5f), num("reloads", a.reloading, b.reloading), num("crouches", a.crouching, b.crouching);
        if (g().playerFeet().z - from_.z > 8 || length(Vec3{g().playerFeet().x - from_.x, g().playerFeet().y - from_.y, 0}) > 60) happened_.insert("moves");
        num("drives", a.driving, b.driving), num("sits", a.seated, b.seated), num("steers", a.remote, b.remote);
        word("weapon", a.weapon, b.weapon), word("ammo", a.ammo, b.ammo), word("to throw", a.throwable, b.throwable), word("gadget", a.gadget, b.gadget), word("says", a.text, b.text), word("car's", a.vehicleWeapon, b.vehicleWeapon);
        if (a.hands != b.hands && b.hands != "idle" && b.hands.compare(0, 4, "rest") != 0 && b.hands != "move") hands_.insert(b.hands);
    }

    void step(GameInput in) {
        const State before = now();
        g().step(in);
        g().takeLog();
        for (const SoundCue& c : g().takeSounds())
            if (c.sound.find("step") == std::string::npos && c.sound.find("amb") == std::string::npos) sounds_.insert(c.sound);
        note(before, now());
    }
    void run(float seconds, GameInput in = {}) {
        in.crouch = in.crouch || crouched_;
        for (int n = int(seconds * 60); n > 0; --n) step(in);
    }
    // Back to where and how it began.
    void rest(float seconds) {
        const HudState h = g().hud();
        if (h.remote) run(0.1f, pressed(TouchButton::Fire)), run(4);
        run(seconds);
        if (s_.stay && !g().driving() && !g().seated() && !g().climbing() && !g().riding()) {
            if (length(g().playerFeet() - feet_) > 8) g().placePlayer(feet_, yaw_);
            g().face(yaw_, pitch_);
        }
        if (Entity* self = g().world().get(g().world().player()); self && self->actor && self->actor->health > 0) self->actor->health = self->actor->maxHealth;
        happened_.clear(), sounds_.clear();
    }
    std::string shown() {
        const app::TouchShown on = app::touchShown(g().hud());
        std::string all;
        for (int b = 0; b < app::kTouchButtons; ++b)
            if (on[size_t(b)]) all += (all.empty() ? "" : ", ") + std::string(kButtons[b]);
        const HudState h = g().hud();
        if (!h.prompt.empty()) all += " (\"" + h.prompt + "\")";
        return all;
    }
    bool offered(TouchButton b) { return app::touchShown(g().hud())[size_t(b)]; }

    void tell(const std::string& what) { std::printf("TRY %s: %s\n", s_.place.c_str(), what.c_str()); }
    void odd(const std::string& what) { ++odd_, std::printf("ODD %s: %s\n", s_.place.c_str(), what.c_str()); }

    // One press, as a finger does it, and what came of it within a moment.
    void press(TouchButton b, const std::string& how, float after = 1) {
        if (!offered(b)) return;
        happened_.clear(), sounds_.clear(), hands_.clear(), from_ = g().playerFeet();
        const WeaponDef& gun = g().gun().def();
        const bool full = b == TouchButton::Reload && g().gun().clip() >= gun.clipSize;  // nobody expects anything
        run(isHeld(b) ? 0.6f : b == TouchButton::Fire && gun.chargeSeconds > 0 ? gun.chargeSeconds + 0.3f : 0.07f, pressed(b));
        run(after);
        std::string all;
        for (const std::string& h : happened_) all += (all.empty() ? "" : ", ") + h;
        if (happened_.empty() && !hands_.empty()) all = "only the hands: " + *hands_.begin();
        else if (happened_.empty() && !sounds_.empty()) all = "only heard: " + *sounds_.begin();
        if (all.empty() && full) all = "full";
        const std::string line = how + ", " + kButtons[int(b)] + ": ";
        if (all.empty()) odd(line + "nothing");
        else tell(line + all);
        if (!g().playerAlive()) odd(line + "he is dead");
    }

    bool ready(float most) {
        for (float t = 0; t < most; t += 0.1f) {
            const HudState h = g().hud();
            if (!h.reloading && !g().gun().bursting()) return true;
            run(0.1f);
        }
        return false;
    }

    void with(const std::string& gun, const std::string& ammo) {
        const std::string how = gun + (ammo.empty() ? "" : " " + ammo) + (s_.pockets ? "" : ", none left");
        if (!ammo.empty()) g().give(ammo, 500, true);
        if (g().driving() || g().hud().remote) return;
        if (!g().choose(gun, ammo)) return tell(how + ": cannot be chosen here");
        run(2.5f);
        if (!ready(8)) odd(how + ": never ready");
        if (g().gun().def().name != gun && !g().seated()) odd(how + ": in the hand is " + g().gun().def().name);
        if (!s_.pockets) {
            // All that is in it is fired, and there is no more. He has nothing else either.
            g().emptyBag();
            for (int n = 0; n < 600 && g().gun().clip() > 0; ++n) run(0.05f, n % 2 ? GameInput() : pressed(TouchButton::Fire));
            if (g().gun().clip() > 0 && !g().seated()) odd(how + ": cannot be emptied");
            run(2);
            if (g().gun().def().name != gun) tell(how + ": changes to " + g().gun().def().name);
        }
        for (const TouchButton b : {TouchButton::Fire, TouchButton::Aim, TouchButton::Melee, TouchButton::Reload, TouchButton::Ammo}) {
            press(b, how);
            if (!ready(12)) odd(how + ", " + kButtons[int(b)] + ": still busy after 12 s");
            rest(0.5f);
            if (g().gun().def().name != gun && !g().seated()) g().choose(gun, s_.pockets ? ammo : ""), run(2), ready(8);
        }
        // Through a scope there is one button more.
        run(1, pressed(TouchButton::Aim));
        if (offered(TouchButton::Scope)) {
            happened_.clear();
            GameInput in = pressed(TouchButton::Aim);
            in.nextScope = true;
            run(0.02f, in), run(0.3f, pressed(TouchButton::Aim));
            if (happened_.empty()) odd(how + ", scope: nothing");
        }
        rest(1);
        if (g().hud().aim > 0.05f) odd(how + ": still aims");
    }

    void thrown(const std::string& item) {
        g().give(item, 5, true);
        if (g().inventory().count(item) <= 0) return tell(item + ": not to be had");
        if (!g().selectThrowable(item)) return tell(item + ": cannot be chosen here");
        run(0.5f);
        press(TouchButton::Throw, item, 2);
        rest(6);
        press(TouchButton::NextThrow, item, 0.3f);
        rest(0.5f);
    }

    void used(const std::string& item) {
        if (s_.pockets) g().give(item, 1, true);
        const std::string what = g().usable(item);
        if (Entity* self = g().world().get(g().world().player()); self && self->actor) self->actor->health = self->actor->maxHealth * 0.4f;
        run(0.1f);
        if (item == "inventory/health/bandages") {
            press(TouchButton::Heal, item, 2);
            return rest(1);
        }
        if (what.empty()) return tell(item + ": is not offered");
        const int before = g().inventory().count(item);
        happened_.clear(), sounds_.clear();
        const State was = now();
        const bool did = g().useItem(item);
        note(was, now());
        run(2);
        std::string all;
        for (const std::string& h : happened_) all += (all.empty() ? "" : ", ") + h;
        const int after = g().inventory().count(item);
        const std::string line = item + " \"" + what + "\", " + std::to_string(before) + ">" + std::to_string(after) + ": " + (did ? "done " : "refused ") + all;
        if (did ? after >= before && all.empty() : all.empty() && sounds_.empty()) odd(line);
        else tell(line);
        rest(3);
        press(TouchButton::Gadget, item + " again");
        rest(3);
    }

    Stranger& s_;
    Vec3 feet_, from_;
    float yaw_ = 0, pitch_ = 0;
    bool crouched_ = false;
    std::set<std::string> happened_, sounds_, hands_;
    int odd_ = 0;
};

}  // namespace

int Stranger::tryAll() {
    Trial t(*this);
    const int odd = mixed ? t.mixed() : t.all();
    std::printf("TRY %s: %d odd\n", place.c_str(), odd);
    return odd;
}

}  // namespace rage::game
