#include "engine/game/race/race_defs.h"

#include <algorithm>
#include <random>

namespace rage::game {
namespace {

const char* const kTicket = "race";  // among the extras
constexpr size_t kMostRivals = 7;

int whole(const Field& f, const std::string& path, int fallback, int most) {
    const double v = f.number(path, fallback);
    return v >= 0 && v <= most ? int(v) : fallback;
}

}  // namespace

bool readRace(DeclLibrary& decls, const std::string& name, RaceDef& out) {
    out = RaceDef();
    out.name = lowerName(name);
    const Field* d = name.empty() ? nullptr : decls.find("race", name);
    const Field* race = d ? d->find("edit") : nullptr;
    const Field* a = race ? decls.find("racedescription", race->text("raceDescription")) : nullptr;
    const Field* about = a ? a->find("edit") : nullptr;
    if (!about) return false;
    out.track = about->text("raceName"), out.kind = about->text("raceTypeName"), out.description = about->text("description"), out.tip = about->text("raceTip");
    const std::string type = about->text("raceType");
    out.type = type == "RACETYPE_TIMETRIAL" || type == "RACETYPE_DURAR_TIMETRIAL" ? RaceDef::Type::TimeTrial : type == "RACETYPE_AIRACE" || type == "RACETYPE_STARKY" ? RaceDef::Type::Opponents : type == "RACETYPE_RALLY" ? RaceDef::Type::Rally : RaceDef::Type::Other;
    out.weapons = about->boolean("weaponsRace") || about->boolean("rocketRace");
    const auto arms = [&](RaceDef::Arms& of, const char* who) {
        const std::string at = std::string("raceWeaponInfo.") + who;
        for (const std::string& w : race->names(at + "Weapons")) of.weapons.push_back(lowerName(w));
        of.ammo = lowerName(race->text(at + "Ammo")), of.rounds = whole(*race, at + "AmmoCount", 0, 100000);
    };
    if (out.weapons) arms(out.arms, "player"), arms(out.rivalArms, "ai"), out.armsUpgrade = lowerName(race->text("raceWeaponInfo.requiredWeaponUpgrade"));
    for (const Field* i : race->list("raceItemInfo")) {
        const std::string item = lowerName(i->text("declItem"));
        const int count = whole(*i, "itemCount", 1, 100);
        if (item == "vehicle/quickuse/repairbot") out.repairs = count;
        else if (!item.empty() && count > 0 && out.items.size() < 16) out.items.push_back({item, count, i->boolean("playerOnly")});
    }
    out.points = std::max(1, whole(*race, "rallyWinCount", 50, 100000));
    if (const std::string c = about->text("vehicleClass"); c.size() == 14 && c.compare(0, 13, "VEHICLE_CLASS") == 0 && c[13] >= '1' && c[13] <= '9') out.vehicleClass = c[13] - '0';
    out.map = lowerName(about->text("mapName"));
    for (const std::string& l : about->names("raceLayers")) out.layers.push_back(lowerName(l));
    out.par = clampf(float(race->number("parTimeMS")) / 1000, 0, 3600);
    const char* const counts[] = {"firstPlaceCount", "secondPlaceCount", "thirdPlaceCount"};
    for (int i = 0; i < 3; ++i) out.certificates[i] = whole(*race, std::string("raceCertificateRewards.") + counts[i], 0, 100000);
    out.certificate = lowerName(race->text("raceCertificateRewards.certificateType")), out.token = lowerName(race->text("raceCertificateRewards.tokenType"));
    // Those of Starky name a number and not of what: nothing is paid, so nothing is to be promised.
    if (out.certificate.empty()) std::fill(std::begin(out.certificates), std::end(out.certificates), 0);
    for (const Field* r : race->list("raceRequirements"))
        if (const std::string job = r->text("jobDecl"); !job.empty()) (r->text("requirementType") == "REQ_TYPE_JOB_ACCEPTED_ONLY" ? out.during : out.needs).push_back(lowerName(job));
    for (const Field* r : race->list("raceRewards"))
        if (const std::string job = r->text("jobDecl"); !job.empty() && r->text("conditionType") == "REWARD_CONDITION_FAILED" && r->text("prizeType") == "RACE_PRIZE_FAIL_JOB") out.atStake.push_back(lowerName(job));
    for (const Field* r : race->list("raceRewards"))
        if (const std::string item = r->text("inventoryDecl"); !item.empty() && r->text("conditionType") == "REWARD_CONDITION_WIN" && r->text("prizeType").empty() && r->boolean("showPrize", true))
            out.prizes.push_back({lowerName(item), lowerName(r->text("jobDecl"))});
    for (const Field* r : race->list("raceContestants"))
        if (const std::string v = r->text("contestantVehicle"); !v.empty()) out.rivals.push_back({r->text("racerName"), lowerName(v)});
    if (const std::string v = race->text("raceDebugVars.fallbackAIVehicle"); out.rivals.empty() && !v.empty()) out.rivals.push_back({"", lowerName(v)});
    out.opponents = out.type != RaceDef::Type::TimeTrial && !out.rivals.empty() ? std::min(whole(*race, "numOpponents", 3, 100), int(kMostRivals)) : 0;
    out.laps = std::clamp(int(clampf(float(race->number("numLaps", 3)), 1, 20)), 1, 20);
    out.key = lowerName(race->text("specificKey")), out.homeMap = lowerName(about->text("returnMapName")), out.homeSpot = about->text("returnSpawnSpot");
    out.ownVehicle = race->boolean("usePlayerKey", true);
    out.lentVehicle = lowerName(race->text("raceDebugVars.fallbackPlayerVehicle"));
    return !out.map.empty() && !out.layers.empty();
}

bool readCircuit(DeclLibrary& decls, const std::string& name, RaceCircuit& out) {
    out = RaceCircuit();
    const Field* d = name.empty() ? nullptr : decls.find("racecircuit", name);
    const Field* e = d ? d->find("edit") : nullptr;
    if (!e) return false;
    out.name = e->text("circuitName"), out.token = lowerName(e->text("tokenType")), out.tokens = whole(*e, "tokensRequired", 0, 1000000);
    for (const std::string& r : e->names("circuitRaces")) out.races.push_back(lowerName(r));
    out.availableJob = lowerName(e->text("availableJobDecl")), out.expiredJob = lowerName(e->text("expiredJobDecl"));
    return true;
}

std::optional<RaceKey> raceKey(DeclLibrary& decls, const Story& story, int vehicleClass, const std::string& only) {
    const std::string wanted = "VEHICLE_CLASS" + std::to_string(vehicleClass);
    for (const char* name : {"inventory/keys/dunebuster", "inventory/keys/cuprino", "inventory/keys/monarch"}) {
        if (!only.empty() && only != name) continue;
        const Field* d = story.count(name) > 0 ? decls.find("key", name) : nullptr;
        if (!d) continue;
        const std::string is = d->text("edit.vehicleClass"), vehicle = lowerName(d->text("edit.vehicleDef"));
        // The class is only written where it is not the usual one, that of the buggies.
        if ((is.empty() ? "VEHICLE_CLASS2" : is) == wanted && !vehicle.empty()) return RaceKey{name, vehicle};
    }
    return std::nullopt;
}

std::vector<RaceEntry> raceList(DeclLibrary& decls, Story& story, const std::vector<std::string>& circuits) {
    std::vector<RaceEntry> all;
    JobLog& jobs = story.jobs();
    for (const std::string& name : circuits) {
        RaceCircuit c;
        if (!readCircuit(decls, name, c)) continue;
        if (!c.availableJob.empty() && jobs.state(c.availableJob) == JobState::None) continue;
        if (!c.expiredJob.empty() && jobs.state(c.expiredJob) == JobState::Completed) continue;
        const int missing = c.tokens - story.count(c.token);
        for (const std::string& r : c.races) {
            RaceEntry e;
            if (!readRace(decls, r, e.race) || e.race.type == RaceDef::Type::Other || (e.race.weapons && e.race.arms.weapons.empty())) continue;
            if (!e.race.during.empty()) continue;  // a job begins those
            e.circuit = c.name;
            const bool ready = std::all_of(e.race.needs.begin(), e.race.needs.end(), [&](const std::string& j) { return jobs.state(j) == JobState::Completed; });
            if (missing > 0) e.why = "Win " + std::to_string(missing) + (missing == 1 ? " more certificate first" : " more certificates first");
            else if (!ready) e.why = "Not open to you yet";
            else if (e.race.ownVehicle && !raceKey(decls, story, e.race.vehicleClass, e.race.key)) e.why = e.race.vehicleClass == 2 ? "You need a buggy for this" : "You need a better vehicle for this";
            else if (e.race.ownVehicle && !e.race.armsUpgrade.empty() && story.count(e.race.armsUpgrade) == 0) e.why = e.race.armsUpgrade.find("rocket") != std::string::npos ? "You need rocket launchers for this" : "Your vehicle needs other weapons for this";
            all.push_back(std::move(e));
        }
    }
    return all;
}

void RaceTicket::state(StateIo& io) {
    uint8_t version = 1;
    io.io(version);
    if (version != 1) return io.fail();
    io.io(race), io.io(key), io.io(vehicle);
    const size_t n = io.count(rivals.size(), 8);
    if (n > kMostRivals) return io.fail();
    if (io.reading()) rivals.assign(n, {});
    for (RaceDef::Rival& r : rivals) io.io(r.name), io.io(r.vehicle);
}

bool enterRace(DeclLibrary& decls, Story& story, const RaceDef& race, uint32_t seed, const std::string& home, const std::string& spot) {
    RaceTicket t;
    t.race = race.name;
    if (race.ownVehicle) {
        const std::optional<RaceKey> own = raceKey(decls, story, race.vehicleClass, race.key);
        if (!own) return false;
        t.key = own->key, t.vehicle = own->vehicle;
    } else {
        t.vehicle = race.lentVehicle;
    }
    if (t.vehicle.empty() || race.map.empty()) return false;
    std::vector<RaceDef::Rival> pool = race.rivals;
    std::mt19937 rng(seed);
    for (int i = 0; i < race.opponents; ++i) {
        if (pool.empty()) pool = race.rivals;  // more places than names
        const size_t k = rng() % pool.size();
        t.rivals.push_back(pool[k]);
        pool.erase(pool.begin() + std::ptrdiff_t(k));
    }
    StateIo io;
    t.state(io);
    story.extras()[kTicket] = std::move(io.bytes());
    story.visit(race.map, "", {race.layers.begin(), race.layers.end()}, home, spot);
    return true;
}

std::optional<RaceTicket> raceTicket(DeclLibrary& decls, Story& story) {
    if (!story.visiting()) return std::nullopt;
    const auto& extras = story.extras();
    const auto it = extras.find(kTicket);
    if (it == extras.end()) return std::nullopt;
    StateIo io(it->second);
    RaceTicket t;
    t.state(io);
    if (io.failed() || t.race.empty()) return std::nullopt;
    if (RaceDef race; readRace(decls, t.race, race) && lowerName(race.map) != story.map()) return std::nullopt;
    return t;
}

}  // namespace rage::game
