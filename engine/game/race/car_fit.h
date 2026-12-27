// What is bolted to the player's vehicles and how they are painted: the parts he owns and has chosen in a garage. And
// what a level is to load on top of its own vehicles because of that, or because a race is run in it.
#pragma once
#include <map>
#include <string>
#include <vector>

#include "engine/game/vehicle/vehicle_spec.h"

namespace rage::game {

class Story;

struct CarPart {
    enum class Kind : uint8_t { Tires, Suspension, Booster, Engine, Paint, Armour, Grill };
    static constexpr int kKinds = 7;
    Kind kind = Kind::Tires;
    std::string item;                     // "inventory/vehicleupgrades/class2/dunebuster/tires_sticky"
    std::string name, description, icon;  // string ids and a material
    std::string entityDef;                // a vehicle that has it, from which its values are taken; may be empty
    std::vector<std::string> adds, removes;  // pieces, see VehicleSpec::worn
    int stage = 0;                        // how good it is among its kind
    bool standard = false;                // the vehicle came with it
};
// All there are for the vehicle of a key, "inventory/keys/dunebuster", kind after kind with the standard one first.
// Weapons are not among them: those are always on it, see car_combat.h.
std::vector<CarPart> carParts(DeclLibrary& decls, const std::string& key);

// What the player has chosen; kept among the extras of the Story. Where he has not, it is the best he owns - but the
// paint stays as it is.
class Garage {
public:
    Garage() = default;
    explicit Garage(Story& story);  // reads it
    void fit(const std::string& key, const CarPart& part);
    void keep(Story& story);
    const std::string& car() const { return car_; }  // key of the one that drives out of the garage; empty: he never said
    void setCar(const std::string& key) { car_ = key; }
    // The one of a kind that is on the vehicle; null: the vehicle has none of that kind. `parts` as carParts gives them.
    const CarPart* fitted(const std::vector<CarPart>& parts, const std::string& key, CarPart::Kind kind, const Story& story) const;

private:
    std::map<std::string, std::string> chosen_;  // by key and kind
    std::string car_;
};

// The changes to a vehicle that all of that makes.
struct CarFit {
    std::vector<std::pair<CarPart::Kind, std::string>> from;  // which values, of which vehicle
    std::vector<std::string> adds, removes;                   // pieces
    std::string grill;                                        // the one of them that is for ramming
    int boost = 0;                                            // 0: as it is
    bool operator==(const CarFit& o) const { return from == o.from && adds == o.adds && removes == o.removes && grill == o.grill && boost == o.boost; }
};
CarFit carFit(DeclLibrary& decls, Story& story, const std::string& key);
void applyFit(DeclLibrary& decls, const DeclLibrary::Reader& text, const CarFit& fit, VehicleSpec& spec);

// For loadGameAssets.
struct CarWishes {
    std::map<std::string, CarFit> fits;  // by key
    // Those out of a garage: key and entityDef. They stand nowhere in an open level, but he can drive there with them.
    std::vector<std::pair<std::string, std::string>> owned;
    // In a race only its own vehicles are there.
    std::string raceVehicle, raceKey;    // the player's; no key if it is lent
    std::vector<std::string> rivals;     // entityDefs
    std::vector<std::string> raceWeapons;  // that everybody has there
    bool operator==(const CarWishes& o) const { return fits == o.fits && owned == o.owned && raceVehicle == o.raceVehicle && raceKey == o.raceKey && rivals == o.rivals && raceWeapons == o.raceWeapons; }
};
CarWishes carWishes(DeclLibrary& decls, Story& story);

}  // namespace rage::game
