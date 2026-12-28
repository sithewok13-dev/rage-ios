#include "engine/game/race/car_fit.h"

#include <algorithm>
#include <tuple>

#include "engine/game/race/race_defs.h"

namespace rage::game {
namespace {

using Kind = CarPart::Kind;
const char* const kGarage = "garage";  // among the extras
const char* const kLists[CarPart::kKinds] = {"tireUpgrades", "suspensionUpgrades", "boosterUpgrades", "exhaustUpgrades", "themeUpgrades", "armorUpgrades", "frontGrillUpgrades"};
const char* const kGarageKeys[] = {"inventory/keys/dunebuster", "inventory/keys/cuprino", "inventory/keys/monarch", "inventory/keys/jetter"};
const char* const kKeys[] = {"inventory/keys/jetter", "inventory/keys/dunebuster", "inventory/keys/cuprino", "inventory/keys/monarch"};

std::string slot(const std::string& key, Kind kind) { return lowerName(key) + "|" + kLists[size_t(kind)]; }

}  // namespace

std::vector<CarPart> carParts(DeclLibrary& decls, const std::string& key) {
    std::vector<CarPart> all;
    const Field* k = key.empty() ? nullptr : decls.find("key", key);
    if (!k) return all;
    for (int i = 0; i < CarPart::kKinds; ++i) {
        const size_t first = all.size();
        for (const std::string& item : k->names(std::string("edit.validUpgradeLists.") + kLists[i])) {
            const Field* d = decls.find("vehicleupgrade", item);
            const Field* e = d ? d->find("edit") : nullptr;
            if (!e) continue;
            CarPart p;
            p.kind = Kind(i), p.item = lowerName(item);
            p.name = e->text("displayName"), p.description = e->text("description"), p.icon = lowerName(e->text("icon"));
            p.entityDef = lowerName(e->text("upgradedDef")), p.stage = int(clampf(float(e->number("stage")), 0, 100));
            for (const auto& [list, into] : {std::pair{"appendDecl", &p.adds}, std::pair{"removeDecl", &p.removes}})
                for (const std::string& n : e->names(list))
                    for (std::string& piece : piecesOf(decls, n))
                        if (into->size() < 64) into->push_back(std::move(piece));
            p.standard = all.size() == first;  // the lists begin with it
            all.push_back(std::move(p));
        }
        if (all.size() == first + 1) all.pop_back();  // nothing to choose from
    }
    return all;
}

Garage::Garage(Story& story) {
    const auto it = story.extras().find(kGarage);
    if (it == story.extras().end()) return;
    StateIo io(it->second);
    uint8_t version = 1;
    io.io(version);
    if (version != 1) return;
    std::map<std::string, std::string> chosen;
    std::string car;
    io.map(chosen, [&](std::string& item) { io.io(item); });
    io.io(car);
    if (!io.failed()) chosen_ = std::move(chosen), car_ = std::move(car);
}

void Garage::fit(const std::string& key, const CarPart& part) { chosen_[slot(key, part.kind)] = part.item; }

void Garage::keep(Story& story) {
    StateIo io;
    uint8_t version = 1;
    io.io(version);
    io.map(chosen_, [&](std::string& item) { io.io(item); });
    io.io(car_);
    story.extras()[kGarage] = std::move(io.bytes());
}

const CarPart* Garage::fitted(const std::vector<CarPart>& parts, const std::string& key, Kind kind, const Story& story) const {
    const auto chosen = chosen_.find(slot(key, kind));
    const CarPart *standard = nullptr, *best = nullptr;
    for (const CarPart& p : parts) {
        if (p.kind != kind) continue;
        if (p.standard) standard = &p;
        if (!p.standard && story.count(p.item) <= 0) continue;
        if (chosen != chosen_.end() && chosen->second == p.item) return &p;
        // Between two of a stage the one that changes how it drives, then the one with more to it, then the later one.
        const auto worth = [](const CarPart& c) { return std::tuple(c.stage, !c.standard, !c.entityDef.empty(), c.adds.size()); };
        if (!best || worth(p) >= worth(*best)) best = &p;
    }
    return kind == Kind::Paint ? standard : best;
}

CarFit carFit(DeclLibrary& decls, Story& story, const std::string& key) {
    CarFit fit;
    const std::vector<CarPart> parts = carParts(decls, key);
    const Garage garage(story);
    for (int i = 0; i < CarPart::kKinds; ++i) {
        const CarPart* p = garage.fitted(parts, key, Kind(i), story);
        if (!p) continue;
        // The one that it came with is one, though the vehicle's own values do not say so.
        if (p->kind == Kind::Booster) fit.boost = std::max(1, p->stage);
        else if (p->standard) continue;
        else {
            if (!p->entityDef.empty()) fit.from.emplace_back(p->kind, p->entityDef);
            fit.adds.insert(fit.adds.end(), p->adds.begin(), p->adds.end()), fit.removes.insert(fit.removes.end(), p->removes.begin(), p->removes.end());
            if (p->kind == Kind::Grill && !p->adds.empty()) fit.grill = p->adds[0];
        }
    }
    return fit;
}

void applyFit(DeclLibrary& decls, const DeclLibrary::Reader& text, const CarFit& fit, VehicleSpec& spec) {
    for (const auto& [kind, def] : fit.from) {
        if (kind == Kind::Paint) {
            if (const Field* d = decls.find("entitydef", def)) spec.skin = d->text("edit.normalSkin", spec.skin);
            continue;
        }
        if (kind == Kind::Armour) {
            // It comes on top of what is on already: the list of one kit lacks a piece that the vehicle comes with, and
            // would stand less than none at all. Nor does the health get less.
            std::vector<std::string> worn = wornBy(decls, def);
            for (const std::string& piece : spec.worn)
                if (std::find(worn.begin(), worn.end(), piece) == worn.end()) worn.push_back(piece);
            spec.worn = std::move(worn);
            const auto stands = [&](const std::string& name) {
                const Field* d = decls.find("entitydef", name);
                return d ? d->number("edit.health", 1000) / std::max(0.05, d->number("edit.overallDamageScale", 1)) : 0;
            };
            if (stands(def) > stands(spec.entityDef)) spec.hullDef = def;
            continue;
        }
        VehicleSpec other;
        std::string ignored;
        if (!readVehicleSpec(decls, text, def, other, ignored)) continue;
        if (kind == Kind::Engine) {
            // Where the vehicle has a body to weigh, that comes to the same; see VehicleSpec::weigh.
            if (spec.torque.highest() > 0) spec.acceleration *= clampf(other.torque.highest() / spec.torque.highest(), 0.5f, 2);
            spec.maxSpeed = other.maxSpeed, spec.torque = other.torque;
        } else if (kind == Kind::Tires) {
            // The data has less braking force with the better tyres, 600 in place of 2000 for the buggy. They grip better, so
            // whatever that means, it is not that they need twice as far to stop.
            spec.steerAngle = other.steerAngle, spec.brake = std::max(spec.brake, other.brake), spec.handbrakeGrip = other.handbrakeGrip;
            for (size_t i = 0; i < spec.wheels.size() && i < other.wheels.size(); ++i)
                spec.wheels[i].lateral = other.wheels[i].lateral, spec.wheels[i].longitudinal = other.wheels[i].longitudinal;
        } else if (kind == Kind::Suspension) {
            spec.rollStabilization = other.rollStabilization;
            for (size_t i = 0; i < spec.wheels.size() && i < other.wheels.size(); ++i) spec.wheels[i].up = other.wheels[i].up, spec.wheels[i].down = other.wheels[i].down;
        }
    }
    const auto off = [&](const std::string& piece) { spec.worn.erase(std::remove(spec.worn.begin(), spec.worn.end(), piece), spec.worn.end()); };
    for (const std::string& piece : fit.removes) off(piece);
    for (const std::string& piece : fit.adds) {
        // One of the lists forgets a tyre that the new one replaces.
        const size_t end = piece.size() > 8 && piece.compare(piece.size() - 8, 8, "_upgrade") == 0 ? piece.size() - 8 : piece.size();
        off(piece), off(piece.substr(0, end));
        spec.worn.push_back(piece);
    }
    spec.grill = fit.grill;
    dress(decls, spec);
    // The first is the one that a vehicle comes with, whatever its level: the better ones count from there. The data has
    // vehicles with the third for a class that only two are sold for.
    if (fit.boost > 0) spec.setBoost(std::max(spec.boostLevel, 1) + fit.boost - 1);
}

CarWishes carWishes(DeclLibrary& decls, Story& story) {
    CarWishes w;
    // Also those he has no key for yet: he may get it in the level.
    for (const char* key : kKeys) w.fits[key] = carFit(decls, story, key);
    for (const char* key : kGarageKeys)
        if (const Field* k = story.count(key) > 0 ? decls.find("key", key) : nullptr)
            if (const std::string def = lowerName(k->text("edit.vehicleDef")); !def.empty()) w.owned.emplace_back(key, def);
    if (const std::optional<RaceTicket> t = raceTicket(decls, story)) {
        w.raceVehicle = t->vehicle, w.raceKey = t->key;
        for (const RaceDef::Rival& r : t->rivals) w.rivals.push_back(r.vehicle);
        if (RaceDef race; readRace(decls, t->race, race))
            for (const RaceDef::Arms* a : {&race.arms, &race.rivalArms}) w.raceWeapons.insert(w.raceWeapons.end(), a->weapons.begin(), a->weapons.end());
    }
    return w;
}

}  // namespace rage::game
