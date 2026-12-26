#include "engine/game/race/car_fit.h"

#include <algorithm>

#include "engine/game/race/race_defs.h"

namespace rage::game {
namespace {

using Kind = CarPart::Kind;
const char* const kGarage = "garage";  // among the extras
const char* const kLists[CarPart::kKinds] = {"tireUpgrades", "suspensionUpgrades", "boosterUpgrades", "exhaustUpgrades", "themeUpgrades"};
const char* const kGarageKeys[] = {"inventory/keys/dunebuster", "inventory/keys/cuprino", "inventory/keys/monarch"};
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
        // Between two of a stage the one that changes how it drives.
        if (!best || p.stage > best->stage || (p.stage == best->stage && best->entityDef.empty() && !p.entityDef.empty())) best = &p;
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
        else if (!p->entityDef.empty()) fit.from.emplace_back(p->kind, p->entityDef);
    }
    return fit;
}

void applyFit(DeclLibrary& decls, const DeclLibrary::Reader& text, const CarFit& fit, VehicleSpec& spec) {
    for (const auto& [kind, def] : fit.from) {
        if (kind == Kind::Paint) {
            if (const Field* d = decls.find("entitydef", def)) spec.skin = d->text("edit.normalSkin", spec.skin);
            continue;
        }
        VehicleSpec other;
        std::string ignored;
        if (!readVehicleSpec(decls, text, def, other, ignored)) continue;
        if (kind == Kind::Engine) {
            spec.maxSpeed = other.maxSpeed, spec.torque = other.torque, spec.acceleration *= 1.1f;
        } else if (kind == Kind::Tires) {
            spec.steerAngle = other.steerAngle, spec.brake = other.brake, spec.handbrakeGrip = other.handbrakeGrip;
            for (size_t i = 0; i < spec.wheels.size() && i < other.wheels.size(); ++i)
                spec.wheels[i].lateral = other.wheels[i].lateral, spec.wheels[i].longitudinal = other.wheels[i].longitudinal;
        } else if (kind == Kind::Suspension) {
            spec.rollStabilization = other.rollStabilization;
            for (size_t i = 0; i < spec.wheels.size() && i < other.wheels.size(); ++i) spec.wheels[i].up = other.wheels[i].up, spec.wheels[i].down = other.wheels[i].down;
        }
    }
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
