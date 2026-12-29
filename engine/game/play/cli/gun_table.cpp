#include "engine/game/play/cli/gun_table.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <random>

#include "engine/game/vehicle/vehicle_combat.h"

namespace rage::game {
namespace {

constexpr float kTick = 1.0f / 60;
constexpr int kLongest = 60 * 12;
constexpr float kMetre = 39.37f;

class Bench {
public:
    explicit Bench(Game& game) : g_(game) {}

    void step(GameInput in = {}) {
        in.yaw = 0, in.pitch = 0;
        g_.step(in);
        sounds_ = g_.takeSounds();
    }
    void wait(float seconds) {
        for (int n = int(seconds / kTick); n > 0; --n) step();
    }
    // Ticks until it has fired; the trigger is pulled again and again, or held. -1: it does not.
    int untilShot(bool aim = false) {
        for (int n = 1; n < kLongest; ++n) {
            const int clip = g_.gun().clip();
            const std::string name = g_.gun().def().name;
            const bool held = g_.gun().def().automatic || g_.gun().def().chargeSeconds > 0;
            GameInput in;
            in.fire = held || n % 2 == 1, in.aim = aim;
            step(in);
            if (g_.gun().clip() < clip && g_.gun().def().name == name) return n;
        }
        return -1;
    }
    void full() {
        for (int n = 0; n < 6 && (g_.gun().clip() < g_.gun().def().clipSize || g_.gun().reloading()); ++n) {
            GameInput in;
            in.reload = !g_.gun().reloading();
            step(in);
            for (int k = 0; k < kLongest && g_.gun().reloading(); ++k) step();
        }
        wait(1.5f);
    }
    bool heard(const std::string& what) const {
        for (const SoundCue& c : sounds_)
            if (!what.empty() && c.sound == what) return true;
        return false;
    }

    void measure(const std::string& weapon, const std::string& ammo, const std::string& other) {
        g_.give(ammo, 500, true);
        if (!g_.selectWeapon(other)) return;
        wait(3);
        // From the choice to where it could fire. The clip must have something for that.
        if (!g_.selectWeapon(weapon)) return void(std::printf("GUN %s: not to be had\n", weapon.c_str()));
        wait(3);
        if (!g_.selectAmmo(ammo)) return void(std::printf("GUN %s %s: not to be loaded\n", weapon.c_str(), ammo.c_str()));
        wait(1);
        full();
        const WeaponDef w = g_.gun().def();
        g_.selectWeapon(other), wait(3);
        g_.selectWeapon(weapon);
        const float swap = float(untilShot()) * kTick;
        full();
        // One shot: when it is seen and heard after the touch, how high the view goes and when it is back.
        const float up0 = g_.view().pitch, side0 = g_.view().yaw;
        const int touch = untilShot();
        const bool sound = heard(w.shotSound) || heard(w.lastShotSound);
        float top = 0, side = 0, last = 0, topAt = 0;
        for (int n = 1; n < 180; ++n) {
            const float up = g_.view().pitch - up0, over = g_.view().yaw - side0;
            if (up > top + 1e-5f) top = up, topAt = float(n) * kTick;
            if (std::fabs(over) > std::fabs(side)) side = over;
            if (up > 1e-4f || std::fabs(over) > 1e-4f) last = float(n) * kTick;
            step();
        }
        full();
        // A whole clip.
        const float calm = g_.gun().spread(false, 0);
        const int first = g_.gun().clip();
        untilShot();
        int shots = 0, ticks = 0;
        while (g_.gun().clip() > 0 && shots < 12) {
            const int n = untilShot();
            if (n < 0) break;
            ticks += n, ++shots;
        }
        const float hot = g_.gun().spread(false, 0), rate = shots ? float(ticks) * kTick / float(shots) : 0;
        // Reloading: with a round left, and with none. To where the next shot can come.
        full();
        float some = 0, none = 0;
        if (w.clipSize > 1) {
            untilShot(), wait(1.5f);
            if (g_.gun().clip() > 0 && g_.gun().clip() < w.clipSize) {
                GameInput in;
                in.reload = true;
                step(in);
                int n = 1;
                for (; n < kLongest && g_.gun().reloading(); ++n) step();
                some = float(n) * kTick;
            }
        }
        for (int n = 0; n < 100 && g_.gun().clip() > 0; ++n)
            if (untilShot() < 0) break;
        for (int n = 1; n < kLongest; ++n) {
            step();
            if (g_.gun().clip() == w.clipSize && !g_.gun().reloading()) {
                none = float(n) * kTick;
                break;
            }
        }
        full();
        GameInput in;
        in.aim = true;
        int zoom = 0;
        while (zoom < 120 && g_.gun().zoom() < 1) step(in), ++zoom;
        const float aimed = g_.gun().spread(false, 0), aimedMoving = g_.gun().spread(false, 1), fov = g_.gun().zoomFov();
        wait(1);
        const auto deg = [](float r) { return double(r * 180 / kPi); };
        std::printf("GUN %s\t%s\tclip %d\trate %.3f s\tswap %.2f\treload some %.2f none %.2f\tcone %.2f moving %.2f crouched %.2f aimed %.2f/%.2f hot %.2f\t"
                    "kick %.2f up in %.2f, %.2f aside, still after %.2f\tzoom %.0f deg in %.2f\ttouch %d ticks, sound %s\tdamage %d x %.0f: ",
                    weapon.c_str(), ammo.c_str(), w.clipSize, double(rate), double(swap), double(some), double(none), deg(calm), deg(g_.gun().spread(false, 1)),
                    deg(g_.gun().spread(true, 0)), deg(aimed), deg(aimedMoving), deg(hot), deg(top), double(topAt), deg(side), double(last), deg(fov), double(zoom * kTick),
                    touch, sound ? "with it" : "LATE", w.pellets * w.burstShots, double(w.damage));
        for (const float m : {5.0f, 15.0f, 30.0f, 60.0f, 100.0f}) std::printf("%.0f%% ", m * kMetre > w.range ? 0.0 : 100.0 * double(damageAt(w, m * kMetre)));
        std::printf("reach %.0f m%s%s\n", double(w.range / kMetre), w.hitscan ? "" : " flies", first < w.clipSize ? " NOT FULL" : "");
    }

private:
    Game& g_;
    std::vector<SoundCue> sounds_;
};

}  // namespace

void printCarGunTable(DeclLibrary& decls) {
    constexpr int kSeconds = 24;
    std::mt19937 rng(1);
    for (const char* car : {"vehicle/class2/upgrades/machine_guns", "vehicle/class2/upgrades/rocket_launchers", "vehicle/class3/cuprino_orange", "vehicle/class3/monarch_player", "vehicle/class2/race_buggy", "vehicle/class2/ai/race_buggy",
                            "vehicle/class2/ghostbuggy", "vehicle/class2/gearheadsbuggy_saw", "vehicle/class2/wasted_eggbuggy_hstripe", "vehicle/class2/wasted/headlight_buggy_unclesam_rl", "vehicle/class2/scorcher_scarab_wing", "vehicle/scorcher/machine_gun_1",
                            "vehicle/scorcher/rocket_launcher_1", "vehicle/wasted/machine_gun_1", "vehicle/regime/predator"}) {
        std::map<int, std::vector<VehicleWeaponDef>> slots;
        VehicleWeaponDef w;
        for (const std::string& n : startingWeapons(decls, car))
            if (readVehicleWeapon(decls, n, w)) slots[w.slot].push_back(w);
            else std::printf("CARGUN %s: %s does not shoot\n", car, n.c_str());
        if (slots.empty()) std::printf("CARGUN %s: nothing\n", car);
        for (const auto& [slot, guns] : slots) {
            std::vector<const VehicleWeaponDef*> all;
            for (const VehicleWeaponDef& g : guns) all.push_back(&g);
            VehicleTrigger trigger;
            trigger.reset(all);
            int shots = 0, first = -1, last = 0;
            for (int n = 0; n < kSeconds * 60; ++n)
                if (trigger.step(kTick, true, -1).weapon >= 0) ++shots, last = n, first = first < 0 ? n : first;
            const VehicleWeaponDef& g = guns.front();
            double sum = 0, most = 0;
            for (int n = 0; n < 4000; ++n) {
                const double off = std::acos(clampf(dot(spreadDirection({1, 0, 0}, g.spread, rng), Vec3{1, 0, 0}), -1, 1)) * 180 / kPi;
                sum += off, most = std::max(most, off);
            }
            const float each = shots > 1 ? float(last - first) / 60 / float(shots - 1) : 0;
            std::printf("CARGUN %s slot %d: %zu x %s; every %.4f s, data %.4f, reload %.1f after %d; scatter %.2f, %.2f at most; hit %.0f to %.0f, near %.0f within %.1f m, %.0f a second; speed %.0f; lock %.2f s, to the side %.0f, up %.0f\n", car, slot, guns.size(), g.name.c_str() + 15, double(each),
                        double(g.interval), double(g.reload), g.clipSize, sum / 4000, most, double(g.damageLeast), double(g.damage), double(g.blast), double(g.blastRadius / kMetre), double(each > 0 ? (g.damage + g.blast) / each : 0), double(g.missile ? g.speed : 0), double(g.lockSeconds),
                        double(g.unlockYaw * 180 / kPi), double(g.maxPitch * 180 / kPi));
        }
    }
}

void printGunTable(Game& game) {
    Bench bench(game);
    static const char* const guns[] = {"weapon/pistol", "weapon/settlermachinegun", "weapon/regimemachinegun", "weapon/rifle", "weapon/crossbow",
                                       "weapon/doublebarrelshotgun", "weapon/regimeshotgun", "weapon/plasmarifle", "weapon/regimerocketlauncher"};
    for (const char* gun : guns) game.give(gun, 1, true);
    for (const char* gun : guns) {
        WeaponDef w;
        if (!game.assets().decls || !readWeapon(*game.assets().decls, gun, w)) continue;
        for (const WeaponDef::Load& l : w.loads) bench.measure(gun, l.ammo, gun == guns[0] ? guns[1] : guns[0]);
    }
}

}  // namespace rage::game
