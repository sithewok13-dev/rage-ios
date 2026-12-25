// What the decls say about how a kind of character fights and what it calls out.
#pragma once
#include <map>
#include <string>

#include "engine/game/world/decl_library.h"

namespace rage::game {

struct BanditTraits {
    // Roles, from the order of preference.
    bool charges = false, throws = false, defends = false;
    bool takesCover = false;
    // What it can do behind something low (crouched) and something high.
    struct Cover {
        bool left = false, right = false, over = false;
        bool blindLeft = false, blindRight = false, blindOver = false;
    } low, high;
    float hideMin = 1.5f, hideMax = 3;            // seconds behind cover at a time
    float closeMelee = 80, movingMelee = 0;       // blows from a stand, and on the run, from this far
    float leapChance = 0, leapMin = 0, leapMax = 0, leapWaitMin = 3, leapWaitMax = 6;
    float throwMin = 3, throwMax = 12;            // seconds between throws
    float throwError = 128;                       // units, at the most
    float punch = 0, kick = 0;                    // damage of blows without a weapon; 0: unknown

    struct Line {
        std::string voiceOver, sound;             // one of the two
        float chance = 1, wait = 0;               // seconds until it may be said again
        int priority = 1;
    };
    std::map<std::string, Line> lines;            // "awareness.enemySighted"
};

// `edit` are the fields of an idAI2 entity, `prefix` says which gun it holds ("pistol", "rifle").
BanditTraits readTraits(DeclLibrary& decls, const Field& edit, const std::string& prefix);

// Whether it fights the player on sight. Characters that belong to nobody do.
bool hostileToPlayer(DeclLibrary& decls, const Field& edit);

}  // namespace rage::game
