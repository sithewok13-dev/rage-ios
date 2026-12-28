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
    float mediumMelee = 0, longMelee = 0;         // of those with something long to hit with; 0: none
    float meleeWaitMin = 0, meleeWaitMax = 0;     // seconds between blows
    float leapLead = 0;                           // how much a leap allows for where the player is going, 0 to 1
    float leapChance = 0, leapMin = 0, leapMax = 0, leapWaitMin = 3, leapWaitMax = 6;
    float throwMin = 3, throwMax = 12;            // seconds between throws
    float throwError = 128;                       // units, at the most
    // Chances from 0 to 1: to dive forward when shot at, and to stop for a show of rage or triumph.
    float dives = 0, tauntsHit = 0, tauntsKill = 0, ragesHurt = 0;
    float divesAside = 0, flinches = 0;           // under fire, with no cover to run to: standing, and at a shot that goes past
    float dodgeMin = 2, dodgeMax = 5;             // seconds between two dives
    float aimedDives = 0, aimedAside = 0;         // the same when the player only takes aim at him
    bool flanks = false;                          // likes to come round the side
    bool fears = false;                           // may lose heart
    float fearsNear = 1;                          // how much more so when the enemy is close
    bool cowers = false;                          // from a grenade, where there is no room to dive
    float shuns = 0;                              // chance to dive away from a grenade
    // Below this share of their health so many run on as wounded men, if the level lets them.
    float woundedBelow = 0.6f, wounded = 1;
    // A hit that takes this share of the full health makes one stagger: standing, walking, running. 1: none does. Most
    // bandits say nothing; the game's own value is not known, and ours lies between those of the weak and the enforcers.
    float staggers[3] = {0.25f, 0.25f, 0.25f};
    float staggerWait = -1;                       // seconds until it may again; -1: not said
    float punch = 0, kick = 0;                    // damage of blows without a weapon; 0: unknown
    float punchPush = 0, kickPush = 0;            // and how they throw whom they meet

    float loseAfter = 9, searches = 0;            // seconds without seeing the enemy until it searches, and that it does so; 0: a few places
    bool minds = false;                           // goes to look at a dead comrade
    struct Line {
        std::string voiceOver, sound;             // one of the two
        float chance = 1, wait = 0, waitMost = 0;  // seconds until it may be said again, a random time between the two
        bool own = false;                         // each has his own time for it, and not the whole clan one
        bool alone = true;                        // said also when nobody is left to hear it
        int priority = 1;
    };
    std::map<std::string, Line> lines;            // "awareness.enemySighted"
    std::string clan;                             // the declaration these are from
};

// `edit` are the fields of an idAI2 entity, `prefix` says which gun it holds ("pistol", "rifle").
BanditTraits readTraits(DeclLibrary& decls, const Field& edit, const std::string& prefix, int skill = 1);

// Damage of a blow by the name of its decl; 0 if there is none.
float damageOf(DeclLibrary& decls, const std::string& name);
float pushOf(DeclLibrary& decls, const std::string& name);  // its knockBack; 0: none

// Whether it fights the player on sight. Characters that belong to nobody do.
bool hostileToPlayer(DeclLibrary& decls, const Field& edit);
// Settlers with a combat behaviour: their faction is at odds with the bandits and not with the player.
bool fightsBesidePlayer(DeclLibrary& decls, const Field& edit);

}  // namespace rage::game
