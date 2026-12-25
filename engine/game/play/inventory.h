// What the player carries: weapons with what is in their clips, and everything else by number. Names are
// those of the decls, "weapon/pistol", "ammo/pistol/standard", "throwable/wingstick", in lower case.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "engine/game/world/decl_library.h"

namespace rage::game {

// The decl of anything that can be carried, with its `edit` block; null if there is none.
const Field* findItem(DeclLibrary& decls, const std::string& name);
bool isItem(const std::string& name);  // by its name, whether or not there is such a decl
bool isWeapon(const std::string& name);
bool isAmmo(const std::string& name);
bool isThrowable(const std::string& name);
bool isBandage(const std::string& name);

class Inventory {
public:
    struct Weapon {
        std::string name;
        std::string ammo;  // the kind that is loaded
        int clip = 0;
    };
    // All of it, to save and to bring along to the next level.
    struct State {
        std::vector<Weapon> weapons;
        std::map<std::string, int> items;
        std::string held, throwable;
        bool operator==(const State& o) const;
    };

    // Adds things up to the most one may have. Returns how many were taken. A weapon comes with a full clip;
    // a second one of a kind is its rounds.
    int give(DeclLibrary& decls, const std::string& item, int count = 1);
    bool take(const std::string& item, int count = 1);  // false, and nothing changes, if there are not enough
    int count(const std::string& item) const;
    void set(const std::string& item, int count);
    int bandages() const;
    bool useBandage();

    const std::vector<Weapon>& weapons() const { return state_.weapons; }  // in the order of their slots
    Weapon* weapon(const std::string& name);
    Weapon* held() { return weapon(state_.held); }
    const std::string& heldName() const { return state_.held; }
    bool hold(const std::string& name);  // false if there is no such weapon here
    // The weapon `steps` further on, going round; empty if there is just the one.
    std::string next(int steps) const;

    // The kind to throw next: the one chosen as long as there are any, else another. Empty: none.
    std::string throwable() const;
    void nextThrowable();
    bool chooseThrowable(const std::string& name);  // false if there is none

    const State& state() const { return state_; }
    void restore(State state) { state_ = std::move(state); }

private:
    State state_;
};

}  // namespace rage::game
