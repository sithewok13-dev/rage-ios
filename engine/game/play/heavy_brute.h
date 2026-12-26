// The way of fighting that everything big shares: it walks up, fires from the distance its weapon likes, and has a
// few heavy attacks that show well before they land. What it can do is a table; heavy_kinds.cpp, sentrybot.cpp and
// large_ranged.cpp fill it in from the decls.
#pragma once
#include <vector>

#include "engine/game/play/fighter_kind.h"

namespace rage::game {

struct BruteTable {
    // Something to hit with. Those that fit the distance and direction and have rested are drawn by weight.
    struct Attack {
        std::string clip;
        float least = 0, most = 90;       // distance at the start
        float from = -0.6f, to = 0.6f;    // where the enemy is, radians, left positive
        float damage = 20, reach = 0;
        float weight = 1;
        float waitLeast = 0, waitMost = 0;  // seconds until the next of this kind
        bool travels = false, straight = false;  // moves; needs a free way
        float turn = 0.25f;               // how far it still turns after the enemy meanwhile: little, so one can step aside
        float wait = 0;                   // now
    };
    std::vector<Attack> attacks;
    float breathLeast = 0.7f, breathMost = 1.4f;  // after any of them

    // The weapon. With `shoot` each shot is a clip, whose events fire it, or else it goes off at `shootAt`; with
    // `cycle` it fires on and on, after `into` and before `out`; with neither it fires while standing or walking.
    std::string shoot, into, cycle, out;
    float shootAt = 0.3f;
    float range = 0, near_ = 0, far_ = 0;    // of the weapon, and the distance it likes; range 0: no weapon
    float least = 0;                         // closer it does not fire
    float interval = 0.05f;                  // between shots in a burst
    float burstLeast = 2, burstMost = 3;     // seconds
    float restLeast = 1, restMost = 2;       // after a shot or burst
    float wide = 4, narrow = 1.5f, settle = 1.5f;  // degrees of spread at first, and after so many seconds
    float late = 0;                          // see KindOrder
    float stray = 0;                         // shots of a burst go at least so many units wide at the enemy

    // To walk about.
    bool backsOff = false;   // when closer than near_
    bool circles = false;
    std::string dodgeLeft, dodgeRight;
    float dodgeChance = 0, dodgeLeastWait = 1, dodgeMostWait = 3;

    // Rage: a show that costs time.
    std::vector<std::string> rages;
    float rageLeast = 10, rageMost = 20;
    // Pain: after this share of its health it staggers, not more often than so.
    float staggerShare = 0.12f, staggerWait = 4;
    std::string staggerFront, staggerBack;   // what comes before the part, "heavy/pain/stagger/front/"
    float turnRate = 0;
};

class Brute : public FighterKind {
public:
    Brute(const char* name, BruteTable table, ClipSeconds clips);
    const char* name() const override { return name_; }
    const KindOrder& decide(const KindSight& sight, std::mt19937& rng) override;
    void hurt(float damage, bool front, const std::string& part, bool blast) override;
    void calm() override;
    const BruteTable& table() const { return table_; }

private:
    enum class Doing : uint8_t { Nothing, Attack, Shoot, Into, Cycle, Out, Rage, Stagger, Dodge };
    void perform(Doing what, const std::string& clip, bool travels, float turn, bool loop = false);
    bool attack(const KindSight& sight, std::mt19937& rng);
    void move(const KindSight& sight, std::mt19937& rng);
    void burst(const KindSight& sight);
    float between(float a, float b, std::mt19937& rng) { return std::uniform_real_distribution<float>(a, std::max(a, b))(rng); }

    const char* name_;
    BruteTable table_;
    ClipSeconds clips_;
    KindOrder order_;
    Doing doing_ = Doing::Nothing;
    float in_ = 0;                       // seconds into it
    float fireWait_ = 0, burstFor_ = 0, sinceShot_ = 0, rageWait_ = 0, staggerWait_ = 0, dodgeWait_ = 0, breath_ = 0;
    float pain_ = 0;                     // since the last stagger
    bool shot_ = false, awake_ = false;
    std::string stagger_;                // to come
    float sideFor_ = 0;
    int side_ = 1;
};

}  // namespace rage::game
