// What sets apart those enemies that are more than a man with a gun: soldiers behind a shield, the big ones that walk
// through everything, machines. A Bandit asks its kind each step what to do and does that, in place of what it would
// decide by itself; it still sees, finds its way, plays the clips, fires and falls as any other.
//
// A kind knows nothing of the level, so it can be tried out without one: see tests/kind_tests.cpp.
#pragma once
#include <functional>
#include <memory>
#include <random>
#include <string>

#include "engine/game/play/weapon.h"
#include "engine/game/world/decl_library.h"

namespace rage::game {

// What it has before it.
struct KindSight {
    float dt = 1 / 60.0f;
    float distance = 1e9f;  // to the enemy, over the ground
    float angle = 0;        // of the enemy from where it faces, radians, left positive
    float rise = 0;         // how far the enemy stands above it
    bool sees = false;      // the way for a shot is free
    float unseen = 1e9f;    // seconds since it was
    bool straight = false;  // and that for walking there
    float health = 1;       // what is left, 1 to 0
    int members = 1;        // of its group, alive
    bool mayFire = true;    // not too many others do
    // Of the clip it was told to perform.
    bool done = false;
    int shots = 0;  // ordered by the clip itself in this step, by its events
};

struct KindOrder {
    enum class Do : uint8_t {
        AsUsual,   // whatever a bandit would do
        Stand,     // and turn to the enemy
        Approach,  // by the path data
        BackOff,   // straight away from the enemy, facing it
        Circle,    // sideways; see `side`
        Perform,   // play `clip` once, or on and on with `loop`
    };
    Do what = Do::AsUsual;
    uint32_t serial = 0;    // changes with each new clip to perform, also when it is the same one again
    std::string clip;       // a full alias
    std::string gait;       // where its walking clips are when not in the usual place: "shield/combat/crouch"
    bool loop = false;
    bool travels = false;   // the clip moves it
    float turn = 1;         // how fast it turns to the enemy, of what it can
    float spin = 0;         // while it stands: turns by itself, radians a second
    std::string spinClip;   // what it plays for that; may be empty
    float speed = 0;        // units a second; 0: as the kind of clip wants
    int side = 0;           // 1 left, -1 right
    bool fire = false;      // one shot now
    float spread = 0;       // degrees, on top of what the weapon has
    bool plain = false;     // aims no better than any soldier: worse at first, and at whoever runs
    float late = 0;         // the aim trails the enemy by about so many seconds: whoever runs across is missed
    float blow = 0;         // damage of what the clip hits with
    float reach = 0;        // and how far around it, when the clip does not say; 0: only what its events say
    bool low = false;       // crouched
};

class FighterKind {
public:
    virtual ~FighterKind() = default;
    virtual const char* name() const = 0;

    virtual const KindOrder& decide(const KindSight& sight, std::mt19937& rng) = 0;
    // It was hit: `damage` as a share of its full health. `part` is the pain group hit, or empty.
    virtual void hurt(float /*damage*/, bool /*front*/, const std::string& /*part*/, bool /*blast*/) {}
    virtual void shieldBroke() {}
    virtual void calm() {}  // the fight is over

    // What holds for the kind as a whole.
    bool takesCover = false, dives = false;  // as other bandits
    bool shielded = false;                   // the shield is up, on the left arm
    float renews = 0;                        // set when the shield comes back: the share of it; whoever acts on it clears it
    float turnRate = 0;                      // radians a second; 0: as usual
    float eases = 1;                         // so many times as long as its clip a turn on the spot takes, where the game is to be easier than the data
};

// What a kind needs to know of the model: whether it has a clip, and how long that is. 0: it has none.
using ClipSeconds = std::function<float(const std::string& alias)>;

// For somebody with these fields; null for ordinary bandits and soldiers.
std::unique_ptr<FighterKind> makeKind(DeclLibrary& decls, const Field& edit, const WeaponDef& weapon, const ClipSeconds& clips);

// One each, null if the fields are not those of such a one.
std::unique_ptr<FighterKind> makeShieldBearer(DeclLibrary& decls, const Field& edit, const WeaponDef& weapon, const ClipSeconds& clips);  // enforcer.cpp
std::unique_ptr<FighterKind> makeHeavy(DeclLibrary& decls, const Field& edit, const WeaponDef& weapon, const ClipSeconds& clips);         // heavy_kinds.cpp
std::unique_ptr<FighterKind> makeSentrybot(DeclLibrary& decls, const Field& edit, const WeaponDef& weapon, const ClipSeconds& clips);     // sentrybot.cpp
std::unique_ptr<FighterKind> makeLargeRanged(DeclLibrary& decls, const Field& edit, const WeaponDef& weapon, const ClipSeconds& clips);   // large_ranged.cpp

}  // namespace rage::game
