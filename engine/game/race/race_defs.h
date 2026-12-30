// What the decls say about races: the race, the circuits it belongs to, who takes part and what there is to win. And
// which race the campaign is about to run, for the level of the track.
#pragma once
#include <optional>
#include <string>
#include <vector>

#include "engine/game/story/story.h"

namespace rage::game {

struct RaceDef {
    std::string name;  // "races/dusty8/forward/timetrial"
    std::string track, kind, description, tip;  // string ids
    enum class Type : uint8_t { TimeTrial, Opponents, Rally, Other } type = Type::Other;
    bool weapons = false;     // one shoots
    // With what: all have the same for the race, and what the player owns stays out of it.
    struct Arms {
        std::vector<std::string> weapons;
        std::string ammo;
        int rounds = 0;
    } arms, rivalArms;
    std::string armsUpgrade;  // the player's own vehicle has to have this one
    int repairs = 0;          // how often one can repair it on the way
    // What else everybody is given for this race, whatever the player owns; see car_gadgets.h.
    struct Item {
        std::string item;
        int count = 1;
        bool playerOnly = false;
    };
    std::vector<Item> items;
    int points = 50;          // that win a rally
    int vehicleClass = 2;     // that one needs
    std::string map;
    std::vector<std::string> layers;
    float par = 0;            // seconds
    int certificates[3] = {0, 0, 0};
    std::string certificate, token;  // what those are; the token counts all there ever were
    std::vector<std::string> needs;  // jobs that must be completed
    std::vector<std::string> during;  // jobs that must be going on: these begin it, no list has it
    std::vector<std::string> atStake;  // jobs that are lost with it, and may then be offered again
    int laps = 3;                      // the data only names other numbers
    std::string key;                   // only with the vehicle of this one, if not empty
    std::string homeMap, homeSpot;     // where one comes back to, if they say so
    struct Prize {
        std::string item, job;
    };
    std::vector<Prize> prizes;  // things for the winner that are shown
    int opponents = 0;
    struct Rival {
        std::string name, vehicle;  // a string id and an entityDef
    };
    std::vector<Rival> rivals;  // to choose the opponents from
    bool ownVehicle = true;
    std::string lentVehicle;  // instead of the player's own
};
bool readRace(DeclLibrary& decls, const std::string& name, RaceDef& out);

constexpr int kNoPlace = 100;  // for whoever does not come to the finish

struct RaceCircuit {
    std::string name;     // a string id
    std::string token;    // a thing one must have had so many of
    int tokens = 0;
    std::vector<std::string> races;
    std::string availableJob, expiredJob;
};
bool readCircuit(DeclLibrary& decls, const std::string& name, RaceCircuit& out);

// The vehicle that the player would race with: the key's vehicle of the class the race wants. Null: he has none.
struct RaceKey {
    std::string key, vehicle;
};
std::optional<RaceKey> raceKey(DeclLibrary& decls, const Story& story, int vehicleClass, const std::string& only = {});

// One line of the list of races.
struct RaceEntry {
    RaceDef race;
    std::string circuit;  // a string id
    std::string why;      // it cannot be run now, for people; empty: it can
};
// Those of some circuits that the player knows of. Races of a kind that this engine does not know are left out, and
// circuits where nothing is left.
std::vector<RaceEntry> raceList(DeclLibrary& decls, Story& story, const std::vector<std::string>& circuits);

// What a level needs to know about the race that is run in it; kept among the extras of the Story.
struct RaceTicket {
    std::string race;
    std::string key, vehicle;  // the player's; no key if it is lent to him
    std::vector<RaceDef::Rival> rivals;
    void state(StateIo& io);
};
// Off to the track; the next Story::leave goes there. `home` and `spot`: where the player comes back to.
bool enterRace(DeclLibrary& decls, Story& story, const RaceDef& race, uint32_t seed, const std::string& home, const std::string& spot);
// Of the race that the level is visited for. There are other visits, such as to a show, and the ticket of the last race is
// still there then.
std::optional<RaceTicket> raceTicket(DeclLibrary& decls, Story& story);

}  // namespace rage::game
