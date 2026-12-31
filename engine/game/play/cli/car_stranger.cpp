#include "engine/game/play/cli/car_stranger.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <vector>

#include "engine/game/app/touch_layout.h"
#include "engine/game/play/car_combat.h"

namespace rage::game {
namespace {

using app::TouchButton;
constexpr const char* kKeys[] = {"inventory/keys/jetter", "inventory/keys/dunebuster", "inventory/keys/cuprino", "inventory/keys/monarch"};
constexpr const char* kUpgrades[] = {"inventory/vehicleupgrades/class2/dunebuster/weapons_machine_guns", "inventory/vehicleupgrades/class2/dunebuster/weapons_rocket_launchers"};
constexpr const char* kRounds[] = {"ammo/vehicle/bullet_chaingun", "ammo/vehicle/homing_c2", "ammo/vehicle/pulse"};
constexpr const char* kUsed[] = {"vehicle/quickuse/stickybomb", "vehicle/quickuse/shield", "vehicle/quickuse/roverbomb", "vehicle/quickuse/hoverturret", "vehicle/quickuse/aftershocker"};
constexpr const char* kRepair = "vehicle/quickuse/repairbot";
struct Press {
    TouchButton button;
    const char* name;
    bool GameInput::* what;
    bool held;
};
constexpr Press kAll[] = {{TouchButton::Fire, "fire", &GameInput::fire, true},       {TouchButton::Weapon, "weapon", &GameInput::nextWeapon, false}, {TouchButton::Throw, "use it", &GameInput::throwItem, false},
                          {TouchButton::NextThrow, "next", &GameInput::nextThrowable, false}, {TouchButton::Heal, "repair", &GameInput::heal, false},          {TouchButton::Boost, "boost", &GameInput::boost, true},
                          {TouchButton::Handbrake, "handbrake", &GameInput::handbrake, true}, {TouchButton::Use, "get off", &GameInput::use, false},           {TouchButton::Recover, "recover", &GameInput::recover, false}};

class Trial {
public:
    explicit Trial(CarStranger& s) : s_(s) {}

    int all() {
        if (s_.things) return lying(), wrecks(), odd_;
        if (!g().car()) return odd("no vehicle here"), odd_;
        stand_ = g().car()->vehicle.pose();
        for (const char* key : kKeys) {
            if (!bring(key)) continue;
            guns(key), gadgets(key), repair(key), leaving(key);
            if (s_.mixed) mixed(key);
        }
        return odd_;
    }

private:
    Game& g() { return s_.game(); }
    Vehicle& car() { return g().car()->vehicle; }

    // All that lies about: from some side one can take it.
    void lying() {
        std::vector<EntityId> all;
        for (const Entity& e : g().world().entities())
            if (e.present() && !e.fields.text("inventoryDecl").empty() && e.className.rfind("idProp_", 0) == 0) all.push_back(e.id);
        int taken = 0;
        out();
        for (const EntityId id : all) {
            const auto there = [&] {
                const Entity* e = g().world().get(id);
                return e && e->present();
            };
            if (!there()) {
                ++taken;
                continue;
            }
            const std::string name = g().world().get(id)->name, item = g().world().get(id)->fields.text("inventoryDecl");
            const Vec3 at = g().world().get(id)->origin;
            std::string said;
            for (int n = 0; n < 24 && there(); ++n) {
                const float way = float(n % 8) * kPi / 4, far = n < 8 ? 45 : n < 16 ? 80 : 20;
                const Vec3 from = at + Vec3{std::cos(way) * far, std::sin(way) * far, 50};
                g().placePlayer(from - Vec3{0, 0, 40}, way + kPi);
                run(0.4f);
                const Vec3 to = at - g().playerEye();
                g().face(std::atan2(to.y, to.x), std::atan2(to.z, std::hypot(to.x, to.y)));
                run(0.05f);
                if (!g().hud().prompt.empty()) said = g().hud().prompt;
                one(&GameInput::use), run(0.2f);
                out();
            }
            if (there()) odd(name + " (" + item + ") at " + std::to_string(int(at.x)) + " " + std::to_string(int(at.y)) + " " + std::to_string(int(at.z)) + " cannot be taken" + (said.empty() ? "" : ": \"" + said + "\""));
            else ++taken;
        }
        tell(std::to_string(taken) + " of " + std::to_string(all.size()) + " things that lie about can be taken");
    }

    // Each one of the others comes, is blown up, and that is the end of it: nothing of it is heard any more, and it lies still.
    void wrecks() {
        CarCombat* cars = CarCombat::of(g());
        if (!cars) return;
        using State = CarCombat::Foe::State;
        std::vector<std::string> names;
        for (const CarCombat::Foe& f : cars->foes()) names.push_back(f.name);
        const auto of = [&](const std::string& name) {
            for (const CarCombat::Foe& f : cars->foes())
                if (f.name == name) return f;
            return CarCombat::Foe();
        };
        int wrecked = 0, waits = 0;
        for (const std::string& name : names) {
            if (of(name).state == State::Waiting) cars->start(g(), name);
            run(0.3f);
            if (of(name).state != State::Driving) {
                ++waits;
                continue;
            }
            const std::map<uint64_t, std::string> before = on_;
            g().placePlayer(of(name).at + Vec3{900, 0, 200}, kPi);
            run(1.5f);
            ProjectileDef bang;
            bang.name = "wreck", bang.blast = 1e6f, bang.blastRadius = 300;
            for (int n = 0; n < 5 && of(name).state == State::Driving; ++n) g().explode(bang, of(name).at + Vec3{0, 0, 60}, g().world().player()), run(0.2f);
            if (of(name).state == State::Driving) odd(name + ": nothing wrecks it");
            run(6);
            const Vec3 at = of(name).at;
            run(2);
            if (of(name).state == State::Wreck && length(of(name).at - at) > 60) odd(name + ": its wreck does not come to rest");
            for (const auto& [owner, sound] : on_)
                if (!before.count(owner) && sound.compare(0, 6, "music/") != 0) tell(name + ": still heard: " + sound);
            if (!g().playerAlive()) dead(name);
            ++wrecked;
        }
        tell(std::to_string(wrecked) + " of " + std::to_string(names.size()) + " vehicles wrecked, " + std::to_string(waits) + " did not come");
    }

    bool bring(const std::string& key) {
        if (!g().assets().carFor(key)) return tell(key + ": not in this level"), false;
        if (g().inventory().count(key) == 0) g().give(key, 1, true);
        for (const char* u : kUpgrades)
            if (g().inventory().count(u) == 0) g().give(u, 1, true);
        out();
        EntityId spot = kNoEntity;
        for (const Entity& e : g().world().entities())
            if (e.present()) spot = e.id;
        g().world().emit(Event::Type::Signal, spot, kNoEntity, "vehicle", key);
        run(0.1f);
        if (!g().car() || g().car()->kind->key != key) return odd(key + ": did not come"), false;
        fill();
        if (!in()) return odd(key + ": cannot get on"), false;
        tell(key + ": the glass: " + shown() + "; stands " + std::to_string(int(g().hud().vehicleHealth)) + " of " + std::to_string(int(g().hud().vehicleMaxHealth)) + ", " + std::to_string(g().hud().vehicleWeapons) + " guns");
        return true;
    }
    void fill() {
        for (const char* r : kRounds) g().give(r, 500 - std::min(500, g().inventory().count(r)), true);
        for (const char* u : kUsed) g().give(u, 5 - std::min(5, g().inventory().count(u)), true);
        g().give(kRepair, 5 - std::min(5, g().inventory().count(kRepair)), true);
    }
    int count(const char* const (&all)[3]) {
        int n = 0;
        for (const char* r : all) n += g().inventory().count(r);
        return n;
    }
    int gadgetsLeft() {
        int n = 0;
        for (const char* u : kUsed) n += g().inventory().count(u);
        return n;
    }

    void home() {
        car().put(stand_);
        run(0.5f);
    }
    bool in() {
        if (g().driving()) return true;
        car().put(stand_);
        const Vec3 side = car().position() + Vec3{-std::sin(car().yaw()), std::cos(car().yaw()), 0} * 80 + Vec3{0, 0, 30};
        g().placePlayer(side, car().yaw() - kPi / 2);
        for (int n = 0; n < 5 && !g().driving(); ++n) {
            const Vec3 to = car().middle() - g().playerEye();
            g().face(std::atan2(to.y, to.x), std::atan2(to.z, std::hypot(to.x, to.y)));
            run(0.2f), one(&GameInput::use), run(0.3f);
        }
        return g().driving();
    }
    void out() {
        for (int n = 0; n < 40 && g().driving(); ++n) {
            GameInput slow;
            slow.handbrake = true;
            run(0.2f, slow), one(&GameInput::use), run(0.1f);
        }
    }

    void step(const GameInput& in) {
        g().step(in);
        g().takeLog();
        for (const SoundCue& c : g().takeSounds()) {
            using Kind = SoundCue::Kind;
            if (c.kind == Kind::Play && !c.sound.empty() && c.sound.compare(0, 6, "music/") != 0) heard_.insert(c.sound);
            // What goes on and on, by whose it is.
            if (c.kind == Kind::Play && c.loop) on_[c.owner] = c.sound;
            else if (c.kind == Kind::Play && on_.count(c.owner)) on_.erase(c.owner);
            else if (c.kind == Kind::Stop) on_.erase(c.owner);
        }
        if (Entity* self = g().world().get(g().world().player()); keep_ && self && self->actor && self->actor->health > 0) self->actor->health = self->actor->maxHealth;
    }
    void hit(float damage) { g().hurtPlayer(damage, car().middle() + car().forward() * 300, kNoEntity); }
    void run(float seconds, const GameInput& in = {}) {
        for (int n = std::max(1, int(seconds * 60)); n > 0; --n) step(in);
    }
    void one(bool GameInput::* what) {
        GameInput in;
        in.*what = true;
        run(0.05f, in);
    }

    void guns(const std::string& key) {
        const int slots = g().hud().vehicleWeapons;
        for (int i = 0; i < std::max(1, slots); ++i) {
            const HudState h = g().hud();
            if (slots == 0) {
                if (offered(TouchButton::Fire) || offered(TouchButton::Weapon)) odd(key + ": a trigger, and no gun");
                break;
            }
            const std::string how = key + " " + h.vehicleWeapon;
            GameInput fire;
            fire.fire = true;
            // Some seconds on the trigger, let go, and once more.
            const int before = g().hud().vehicleAmmo;
            heard_.clear();
            run(4, fire);
            const int gone = before - g().hud().vehicleAmmo;
            if (gone <= 0) odd(how + ": does not fire");
            const std::string sound = heard_.empty() ? "" : *heard_.begin();
            run(0.05f);
            const bool reloads = g().hud().vehicleReloading;
            run(4);
            quiet(how + ", let go");
            // By the way over the other gun and back: is it ready sooner than by waiting?
            if (slots > 1) {
                GameInput next;
                next.nextWeapon = true;
                const auto rounds = [&](bool change) {
                    const int had = g().hud().vehicleAmmo;
                    for (int n = 0; n < 60 * 12;) {
                        step(fire), ++n;
                        if (g().hud().vehicleReloading)
                            for (int k = 0; k < slots; ++k, n += 4) run(0.05f, change ? next : GameInput()), run(0.02f);
                    }
                    run(4);
                    return had - g().hud().vehicleAmmo;
                };
                fill();
                const int patient = rounds(false);
                fill();
                const int changing = rounds(true);
                if (changing > patient * 1.2f + 1) odd(how + ": who changes guns fires " + std::to_string(changing) + " for " + std::to_string(patient));
            }
            // None left.
            for (const char* r : kRounds) g().spend(r, g().inventory().count(r));
            run(0.1f);
            if (g().hud().vehicleAmmo != 0) odd(how + ": rounds that he does not have");
            heard_.clear();
            run(1, fire);
            const bool said = !heard_.empty();
            if (!said && g().hud().vehicleWeapon == h.vehicleWeapon) odd(how + ": empty, and nothing says so");
            run(0.5f);
            quiet(how + ", empty");
            fill();
            tell(how + ": " + std::to_string(gone) + " rounds in 4 s" + (reloads ? ", then reloads" : "") + ", " + sound + "; empty: " + (said ? "is heard" : "silent"));
            run(0.2f);
            one(&GameInput::nextWeapon), run(0.5f);
            if (slots > 1 && g().hud().vehicleWeapon == h.vehicleWeapon) odd(how + ": the next gun does not come");
            home();
        }
    }
    void gadgets(const std::string& key) {
        std::set<std::string> seen;
        for (size_t i = 0; i < std::size(kUsed); ++i) {
            const HudState h = g().hud();
            if (!offered(TouchButton::Throw)) {
                odd(key + ": nothing to use is shown, and he has " + std::to_string(gadgetsLeft()));
                break;
            }
            seen.insert(h.throwable);
            const int before = gadgetsLeft();
            heard_.clear();
            one(&GameInput::throwItem), run(1);
            const int gone = before - gadgetsLeft();
            if (gone != 1) odd(key + " " + h.throwable + ": " + std::to_string(gone) + " gone");
            // Again at once: what goes on already is not to be wasted.
            one(&GameInput::throwItem), run(0.2f);
            const int twice = before - gadgetsLeft();
            if (twice > 1 && (h.throwable.find("hield") != std::string::npos || h.throwable.find("Hover") != std::string::npos)) odd(key + " " + h.throwable + ": one more is gone while it goes on");
            tell(key + " " + h.throwable + ": " + std::to_string(before - gadgetsLeft()) + " gone after two presses, " + (heard_.empty() ? "silent" : *heard_.begin()));
            run(25);
            quiet(key + " " + h.throwable + ", long after");
            if (!g().playerAlive()) return dead(key + " " + h.throwable);
            home();
            one(&GameInput::nextThrowable), run(0.3f);
        }
        if (seen.size() != std::size(kUsed)) odd(key + ": of 5 things only " + std::to_string(seen.size()) + " come up");
        fill();
    }

    void repair(const std::string& key) {
        const HudState h = g().hud();
        if (h.vehicleMaxHealth <= 0) return tell(key + ": cannot be hurt");
        if (offered(TouchButton::Heal)) odd(key + ": whole, and repair is shown");
        hit(20);
        run(0.1f);
        const float left = g().hud().vehicleHealth;
        if (left >= h.vehicleHealth) return tell(key + ": what hurts him does not hurt it");
        if (!offered(TouchButton::Heal)) odd(key + ": hurt, and no repair is shown");
        const int before = g().inventory().count(kRepair);
        one(&GameInput::heal), run(0.3f);
        if (g().hud().vehicleHealth <= left || before - g().inventory().count(kRepair) != 1) odd(key + ": repair, " + std::to_string(left) + ">" + std::to_string(g().hud().vehicleHealth) + ", " + std::to_string(before - g().inventory().count(kRepair)) + " gone");
        else tell(key + ": repaired " + std::to_string(int(left)) + ">" + std::to_string(int(g().hud().vehicleHealth)));
    }

    // Off in the middle of something: nothing of it may go on without him, but for what drives or flies by itself.
    void leaving(const std::string& key) {
        for (const char* how : {"firing", "reloading", "shielded", "on the roof", "in the air", "at speed", "dead"}) {
            const std::string what = how, line = key + ", " + what;
            fill();
            if (!in()) return odd(line + ": cannot get on");
            home();
            GameInput fire, use;
            fire.fire = true, use.use = true;
            if (what == "firing") {
                run(1, fire), use.fire = true, run(0.05f, use);
            } else if (what == "reloading") {
                for (int n = 0; n < 300 && !g().hud().vehicleReloading; ++n) step(fire);
                run(0.05f, use);
            } else if (what == "shielded") {
                for (int n = 0; n < 6 && !chosen("hield"); ++n) one(&GameInput::nextThrowable), run(0.1f);
                one(&GameInput::throwItem), run(0.5f), run(0.05f, use);
            } else if (what == "on the roof") {
                car().put({axisAngle({1, 0, 0}, kPi * 0.95f), car().position() + Vec3{0, 0, 90}});
                run(4);
                const bool roof = car().up().z < 0.3f;
                if (roof && !offered(TouchButton::Recover) && !offered(TouchButton::Use)) odd(line + ": no way out is shown: " + shown());
                if (roof && offered(TouchButton::Recover)) {
                    one(&GameInput::recover), run(2);
                    if (car().up().z < 0.3f) odd(line + ": recover leaves it there");
                }
                tell(line + ": " + (roof ? "stays there until the button" : "rights itself"));
                run(0.05f, use);
            } else if (what == "in the air") {
                car().put({axisAngle({0, 0, 1}, car().yaw()), car().position() + Vec3{0, 0, 500}});
                run(0.3f), run(0.05f, use), run(2);
            } else if (what == "at speed") {
                GameInput go;
                go.forward = 1, go.boost = true;
                run(1.5f, go);
                use.forward = 1, run(0.05f, use);
            } else {
                run(0.5f, fire);
                keep_ = false;
                for (int n = 0; n < 200 && g().playerAlive(); ++n) hit(3000), step(fire);
                if (g().playerAlive()) odd(line + ": nothing kills him");
                run(1, fire);
                keep_ = true;
            }
            run(0.5f);
            const bool off = !g().driving();
            quiet(line, off);
            if (g().playerAlive()) tell(line + ": " + (off ? "is off" : "stays on") + ", glass: " + shown());
            else dead(line);
        }
        in(), home();
    }
    bool chosen(const char* part) { return g().hud().throwable.find(part) != std::string::npos; }

    void mixed(const std::string& key) {
        int tried = 0;
        for (const Press& a : kAll)
            for (const Press& b : kAll)
                for (const float after : {0.05f, 0.4f, 1.2f}) {
                    if (&a == &b) continue;
                    fill();
                    if (!in()) return odd(key + ": cannot get on again");
                    if (length(car().position() - stand_.translation) > 60 || car().up().z < 0.8f) home();
                    hit(20);
                    run(0.1f);
                    if (!offered(a.button)) continue;
                    const std::string how = key + ", " + a.name + " and after " + std::to_string(after).substr(0, 4) + " s " + b.name;
                    const int rounds = count(kRounds), used = gadgetsLeft(), mends = g().inventory().count(kRepair);
                    GameInput first, second;
                    first.*a.what = true, second.*b.what = true;
                    run(0.05f, first), run(after, a.held ? first : GameInput());
                    if (!offered(b.button)) continue;
                    ++tried;
                    if (a.held && b.held) second.*a.what = true;
                    run(b.held ? 0.5f : 0.05f, second), run(1);
                    const auto lost = [&](const char* what, int n, bool may) {
                        if (n < 0 || n > (may ? 1 : 0)) odd(how + ": " + std::to_string(n) + " " + what + " gone");
                    };
                    const bool fired = a.button == TouchButton::Fire || b.button == TouchButton::Fire;
                    if (const int n = rounds - count(kRounds); n < 0 || (n > 0 && !fired)) odd(how + ": " + std::to_string(n) + " rounds gone");
                    lost("things", used - gadgetsLeft(), a.button == TouchButton::Throw || b.button == TouchButton::Throw);
                    lost("repairs", mends - g().inventory().count(kRepair), a.button == TouchButton::Heal || b.button == TouchButton::Heal);
                    if (!g().playerAlive()) {
                        dead(how);
                        continue;
                    }
                    if (!in()) return odd(how + ": cannot get on again");
                    // It goes, and it fires.
                    run(a.button == TouchButton::Throw || b.button == TouchButton::Throw ? 0.1f : 0.5f);
                    const Vec3 at = car().position();
                    GameInput go;
                    go.forward = 1;
                    run(1, go);
                    if (length(car().position() - at) < 30) {
                        in(), home(), run(1, go);  // a jetter throws him off where it hits something
if (length(car().position() - stand_.translation) < 60) odd(how + ": does not drive any more, " + (g().driving() ? "at the wheel" : "on foot") + ", " + std::to_string(length(car().position() - stand_.translation)) + " away, roof " + std::to_string(car().up().z) + ", " + std::to_string(length(car().velocity())) + " fast");
                    }
                    if (g().hud().vehicleWeapons > 0) {
                        const int had = count(kRounds);
                        GameInput fire;
                        fire.fire = true;
                        for (int n = 0; n < 400 && count(kRounds) == had; ++n) step(fire);
                        if (count(kRounds) == had) odd(how + ": does not fire any more");
                    }
                    run(0.2f);
                }
        run(20);
        quiet(key + ", after all of it");
        tell(key + ": " + std::to_string(tried) + " pairs");
    }

    // Until he can go on, as whoever waits for it.
    void dead(const std::string& how) {
        for (int n = 0; n < 60 * 20 && !g().playerAlive(); ++n) step({});
        if (g().playerAlive()) return;
        tell(how + ": he is dead");
        ended_ = true;
        if (g().phase() == Game::Phase::Playing) odd(how + ": dead for 20 s, and nothing comes of it");
    }

    // The motor hums on while he drives; nothing else of the vehicle may.
    void quiet(const std::string& how, bool off = false) {
        for (const auto& [owner, sound] : on_) {
            if (!off && sound.find("engine") != std::string::npos) continue;
            const bool his = sound.find("vehicle") != std::string::npos && sound.find("drone") == std::string::npos && sound.compare(0, 6, "music/") != 0;
            if (his) odd(how + ": goes on and on: " + sound);
        }
    }
    std::string shown() {
        const app::TouchShown on = app::touchShown(g().hud());
        std::string all;
        for (const Press& p : kAll)
            if (on[size_t(p.button)]) all += (all.empty() ? "" : ", ") + std::string(p.name);
        if (!g().hud().prompt.empty()) all += " (\"" + g().hud().prompt + "\")";
        return all;
    }
    bool offered(TouchButton b) { return app::touchShown(g().hud())[size_t(b)]; }
    void tell(const std::string& what) { std::printf("TRY %s: %s\n", s_.place.c_str(), what.c_str()), std::fflush(stdout); }
    void odd(const std::string& what) { ++odd_, std::printf("ODD %s: %s\n", s_.place.c_str(), what.c_str()), std::fflush(stdout); }

    CarStranger& s_;
    RigidTransform stand_;
    std::set<std::string> heard_;
    std::map<uint64_t, std::string> on_;
    bool keep_ = true, ended_ = false;
    int odd_ = 0;
};

}  // namespace

int CarStranger::tryAll() {
    const int odd = Trial(*this).all();
    std::printf("TRY %s: %d odd\n", place.c_str(), odd);
    return odd;
}

}  // namespace rage::game
