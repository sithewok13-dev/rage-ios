// Things that the player builds and puts to use: a sentry turret, a sentry bot, a car with a bomb on it, a syringe that
// makes him hit harder, and the monocular. Here is what the decls say about them, and how a sentry aims.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "engine/game/play/loot.h"
#include "engine/game/play/weapon.h"
#include "engine/game/world/world.h"

namespace rage::game {

// A bot strikes whoever is close, and leaps at who is a little further off.
struct BotBlow {
    std::string clip;
    float least = 0, most = 110;     // units from its enemy
    float from = -0.7f, to = 0.7f;   // where he is, radians, left positive
    float damage = 50;
    bool leaps = false;
    float chance = 1;                // that it does so when it could
};

struct GadgetDef {
    enum class Kind : uint8_t { None, Turret, Bot, BombCar, DamageBoost, Monocular };
    Kind kind = Kind::None;
    std::string item, name;       // name: a string id
    std::string entity;           // the entityDef that comes into the level
    std::string useSound;         // when it is dropped or taken
    float health = 100;           // of a sentry
    std::string engineerEntity;   // the better one that an engineer builds; empty: the same
    float engineerHealth = 0;
    std::string model;            // an md6 def
    WeaponDef weapon;             // of a sentry
    float factor = 1, seconds = 0;          // DamageBoost: on the player's damage, and how long
    float engineerSeconds = 0;              // the same for who wears what makes an engineer of him; 0: no difference
    std::string needs;                      // and it does nothing without this item; may be empty
    float zoomFov = 0, zoomTurn = 1, zoomSeconds = 0.3f;  // Monocular; the angle in radians, across the picture
    // BombCar: how far it may go, in units. The picture gets worse over the last part of it.
    float range = 0, noise = 0;
    std::string bomb;             // the projectile decl whose blast it has
    std::string readySound, foundSound, deathSound;  // of a sentry
    std::string head;             // the joint of a turret that turns
    float speed = 260;            // of a Bot at a run
    std::vector<BotBlow> blows;   // and what it hits with
    float blowWaitLeast = 0.5f, blowWaitMost = 0.5f;  // seconds between two of them
    std::map<std::string, float> takes;     // what a hit on a part of it does, by the names of its model; the others: 1
    float staggerShare = 0, staggerWait = 2;  // it reels when it has lost so much of its health since the last time, but not again within these seconds; 0: never
    std::string scraps;           // of a BombCar: the entityDef of what is left when it has gone off
};
bool isGadget(const std::string& item);  // by its name
// False if there is no such thing, or if it is something else.
bool readGadget(DeclLibrary& decls, const std::string& item, GadgetDef& out);

// What the player gets back for taking a sentry apart that has this share of its health left.
std::vector<LootItem> takeApart(DeclLibrary& decls, const GadgetDef& gadget, float health, std::mt19937& rng);

// How the head of a sentry turns, finds somebody and fires. Angles in radians, the pitch is positive upwards.
struct SentryTuning {
    float turnRate = 1, pitchRate = 1;     // per second
    float maxTurn = kPi, maxPitch = 0.9f;  // from where its feet point
    float view = 0.8f;                     // half the angle in which it notices somebody
    float fireWithin = 0.09f;
    float range = 1500;                    // units
    float ready = 0, windup = 0.3f;        // seconds until it works, and from finding somebody to the first shot
    float interval = 0.1f;                 // between shots
    float forget = 1.5f;                   // seconds that it goes on looking where somebody was
    float suppress = 0;                    // and that it fires there, while he hides
    float burstLeast = 0, burstMost = 0;   // seconds that it fires on end, 0: as long as it likes
    float restLeast = 0, restMost = 0;     // and then rests
};
SentryTuning sentryTuning(DeclLibrary& decls, const GadgetDef& gadget);

class Sentry {
public:
    struct Foe {
        EntityId id = kNoEntity;
        Vec3 at;            // what to hit
        bool clear = true;  // nothing is in between
    };
    struct Did {
        int shots = 0;
        bool found = false, lost = false, woke = false;
    };
    Sentry() = default;
    explicit Sentry(const SentryTuning& tuning) : tuning_(tuning) {}

    Did step(float dt, Vec3 eye, float feetYaw, const std::vector<Foe>& foes);
    float yaw() const { return yaw_; }  // from where the feet point
    float pitch() const { return pitch_; }
    EntityId target() const { return target_; }
    bool awake() const { return age_ >= tuning_.ready; }
    const SentryTuning& tuning() const { return tuning_; }
    // Where it looks while it has nobody to look at, for one that walks.
    void face(float yaw) { if (target_ == kNoEntity) yaw_ = yaw; }
    void wake() { age_ = tuning_.ready; }  // one that was there before

private:
    SentryTuning tuning_;
    EntityId target_ = kNoEntity;
    Vec3 last_;
    float yaw_ = 0, pitch_ = 0, age_ = 0, aimed_ = 0, wait_ = 0, unseen_ = 0, sweep_ = 0, burst_ = 0, rest_ = 0;
    std::minstd_rand rng_;
};

}  // namespace rage::game
