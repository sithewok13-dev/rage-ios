// What can be hit besides people: the machines of a GamePart, see part.h.
#pragma once
#include <cstdint>

#include "engine/game/world/world.h"

namespace rage::game {

class Game;

// What a weapon does to what it hits: the damageTypes of a damage decl.
enum HarmKind : uint32_t {
    kHarmHealth = 1, kHarmExplosion = 2, kHarmElectric = 4, kHarmEmp = 8, kHarmPiercing = 16, kHarmVehicle = 32, kHarmTower = 64,
    kHarmStuns = 128,  // `stuns` of the decl
    // How it may take a body apart: `causesGibs`, `causesDismemberment` and `causesDecapitation` of the decl.
    kHarmGibs = 256, kHarmDismembers = 512, kHarmBeheads = 1024,
};
struct Harm {
    float damage = 0;
    uint32_t kinds = kHarmHealth;
    bool is(uint32_t kind) const { return (kinds & kind) != 0; }
};
Harm readHarm(DeclLibrary& decls, const std::string& damageDecl);  // nothing at all if there is no such decl

class Target {
public:
    virtual ~Target() = default;
    virtual EntityId entity() const = 0;
    virtual Vec3 middle() const = 0;            // where to aim, and what a blast has to reach
    virtual float radius() const { return 40; }  // of all of it, about
    // A segment in the world against it. `fraction` is how far along it is hit.
    virtual bool hitBy(Vec3 a, Vec3 b, float& fraction, Vec3& normal) const = 0;
    // For a blast the damage is what is left of it at middle(). Kinds without kHarmHealth are for it to judge.
    virtual void struck(Game& game, const Harm& harm, Vec3 at, Vec3 direction, EntityId by) = 0;
    virtual bool hostile() const { return true; }  // worth helping the player's aim
    virtual bool electric() const { return false; }  // a pulse against machines does something to it
    virtual const char* calledOut() const { return nullptr; }  // what enemies shout that see it: a line of their voices
    virtual bool ofPlayer() const { return false; }  // fights for the player by itself, so that enemies turn on it
};

}  // namespace rage::game
