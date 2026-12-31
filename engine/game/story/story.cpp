#include "engine/game/story/story.h"
#include "engine/game/story/action_script.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <sstream>
#include <tuple>

#include "engine/game/story/save_file.h"
#include "engine/game/world/entities.h"
#include "engine/game/world/entities_common2.h"

namespace rage::game {
namespace {

// The job that sets up a new game: it turns on the layers the campaign begins with.
constexpr const char* kStartJob = "jobs/support/support_game_start";
constexpr const char* kFirstTalk = "jobs/wasteland1/hagar/hidden/talk_to_dan_1";  // what the opening leaves accepted
constexpr size_t kMaxNotices = 64;
constexpr int kMostItems = 1000000000;
constexpr const char* kUntold = "untold";
constexpr const char* kTripPart = "job trip", *kCarPart = "car";  // among the extras; the car is where the campaign left it

// The decl of something that can be carried: "weapon/pistol" is of the type "weapon", "inventory/..." of one of
// several types.
const Field* itemDecl(DeclLibrary& decls, const std::string& name) {
    const std::string type = name.substr(0, name.find('/'));
    if (type == "vehicle") return decls.find("vehiclequickuseitem", name);
    if (type != "inventory") return decls.find(type, name);
    if (name.compare(0, 26, "inventory/vehicleupgrades/") == 0) return decls.find("vehicleupgrade", name);
    if (name.compare(0, 24, "inventory/collectorcard/") == 0) return decls.find("collectorcard", name);
    for (const char* t : {"inventoryitem", "health", "key", "authorityboost", "authorityboostupgrade"})
        if (const Field* d = decls.find(t, name)) return d;
    return nullptr;
}

const char* const kVisit = "visit", *const kFollowed = "followed", *const kPickedIn = "followed in", *const kEntered = "entrances", *const kUnwritten = "unwritten ", *const kUnwrittenEnd = "unwritten!", *const kNextOne = "next one", *const kBuild = "build";  // among the extras

int countOf(const Field& f) { return int(clampf(float(f.number("count", 1)), 0, 1e6f)); }

// Whether something comes along with this one.
bool brings(const Field& decl, const std::string& item) {
    for (const std::string& more : decl.names("edit.giveItemsOnReceive"))
        if (sameName(more, item)) return true;
    for (const Field* more : decl.list("edit.giveItemsOnRecieveWithCount"))
        if (sameName(more->text("item"), item)) return true;
    return false;
}

// The same name for a level that a job writes as "maps/game/x/y.map".
std::string levelOf(const std::string& written) {
    std::string map = lowerName(written);
    if (map.compare(0, 5, "maps/") == 0) map.erase(0, 5);
    return map.substr(0, map.find('.'));
}

// "deadcity1" and "deadcity2": parts of one place.
bool sameButNumber(const std::string& a, const std::string& b) {
    const auto stem = [](const std::string& s) { return s.substr(0, s.find_last_not_of("0123456789") + 1); };
    return stem(a) == stem(b);
}

}  // namespace

bool isOpenCountry(const std::string& map) {
    const size_t name = map.rfind('/');
    if (name == std::string::npos || name == 0) return false;
    const size_t folder = map.rfind('/', name - 1);
    return map.substr(name + 1) == map.substr(folder == std::string::npos ? 0 : folder + 1, name - (folder == std::string::npos ? 0 : folder + 1));
}

Story::Story(DeclLibrary& decls) : decls_(decls), jobs_(decls) {}

PlayerQuery Story::query() const {
    return {[this](const std::string& item) { return count(item); }, [this](const std::string& name) { return gameState(name); }};
}

void Story::newGame(const std::string& map, const std::string& spot) {
    jobs_.restore({}, {});
    map_ = map, spot_ = spot;
    next_.reset(), trip_.reset(), ahead_.reset(), visit_.reset(), visitNext_.reset(), settled_ = false;
    items_.clear(), gameState_.clear(), layers_.clear(), heard_.clear(), factions_.clear();
    levels_.clear(), extras_.clear(), resume_.clear(), notices_.clear();
    playSeconds_ = 0;
    for (const auto& [job, state] : {std::pair(kStartJob, JobState::Completed), std::pair(kFirstTalk, JobState::Accepted)})
        applyLayers(jobs_.setState(job, state, map));
}

void Story::newGameInArk() {
    newGame(kFirstMap, kArkSpot);
    // The level itself has this one accepted on arrival; nothing else has happened yet.
    jobs_.restore({}, {});
    layers_.clear(), items_.clear();
    applyLayers(jobs_.setState(kStartJob, JobState::Completed, map_));
}

void Story::startAt(const std::string& map, const std::string& spot, const std::vector<std::pair<std::string, JobState>>& jobs, const std::set<std::string>& layers) {
    newGame(map, spot);
    store_ = {};
    for (const auto& [job, state] : jobs) {
        const std::vector<JobChange> changes = jobs_.setState(job, state, map);
        applyLayers(changes);
        for (const JobChange& c : changes) handOver(c.job);
    }
    if (!layers.empty()) layers_ = layers;
}

// What a job asked for stays with whoever asked, once it is over, and so does what it lent if it is lost.
void Story::handOver(const std::string& name) {
    times_ = 1;
    const JobState state = jobs_.state(name);
    const Field* job = state == JobState::Completed || state == JobState::Failed ? decls_.find("job", name) : nullptr;
    if (!job) return;
    if (state == JobState::Failed) {  // what it lent goes back, for it is lent again with the next try
        for (const Field* r : job->list("edit.acceptRewards"))
            if (const std::string item = lowerName(r->text("inventoryDecl")); r->text("reward") == "JOBREWARD_ITEM" && item.rfind("inventory/jobitems/", 0) == 0)
                give(item, -std::min(count(item), std::max(1, int(clampf(float(r->number("count", 1)), 0, 1e6f)))));
        return;
    }
    for (const Field* c : job->list("edit.completion"))
        if (const std::string item = c->text("inventoryDecl"); c->boolean("removeInventory") && !item.empty()) {
            const int each = std::max(1, int(clampf(float(c->number("count", 1)), 0, 1e6f)));
            // A bounty pays for every one: all that there is goes at once.
            if (job->text("edit.jobType") == "JOBTYPE_REPEATING") times_ = std::max(1, count(item) / each);
            give(item, -std::min(count(item), each * times_));
        }
}

// As World::applyJob does it, for when there is no level.
void Story::applyLayers(const std::vector<JobChange>& changes) {
    for (auto c = changes.rbegin(); c != changes.rend(); ++c) {
        for (const std::string& l : c->layersOff) layers_.erase(lowerName(l));
        for (const std::string& l : c->layersOn) layers_.insert(lowerName(l));
    }
    for (const JobChange& c : changes)
        for (const JobReward& r : c.rewards) reward(r.kind, r.decl, r.count, false);
}

// The people of the first settlement leave once a letter is delivered elsewhere, and with them goes what two jobs of
// theirs need. Whoever has taken one of those finds them there until it is done; later the settlement is as it was meant.
static void keepSettlement(const JobLog& jobs, std::vector<std::string>& layers) {
    const char *const kPeople = "lay/job/outrigger/l1", *const kLater = "lay/job/outrigger/l2";
    if (jobs.state("jobs/wasteland1/hagar/dans_message") != JobState::Completed) return;
    const auto open = [&](const char* job) { return jobs.state(job) == JobState::Accepted || jobs.state(job) == JobState::ReadyToTurnIn; };
    const bool stay = open("jobs/wasteland1/outrigger/repair_radio_tower") || open("jobs/wasteland1/outrigger/signaling_the_guard_tower");
    const auto is = [&](const char* name) { return [name](const std::string& l) { return sameName(l, name); }; };
    layers.erase(std::remove_if(layers.begin(), layers.end(), is(stay ? kLater : kPeople)), layers.end());
    const char* const on = stay ? kPeople : kLater;
    if (std::none_of(layers.begin(), layers.end(), is(on))) layers.push_back(on);
}

WorldOptions Story::worldOptions() const {
    WorldOptions o;
    if (!resume_.empty()) {
        o.state = &resume_;
        o.resume = true;
    } else if (const auto it = levels_.find(map_); it != levels_.end() && !trip_ && !visit_) {
        o.state = &it->second;
    }
    if (trip_) o.layers = std::vector<std::string>(trip_->layers.begin(), trip_->layers.end());
    else if (!layers_.empty()) o.layers = std::vector<std::string>(layers_.begin(), layers_.end());
    if (o.layers && !trip_) keepSettlement(jobs_, *o.layers);
    // The number only has to differ from visit to visit.
    o.seed = uint32_t(hashBytes(map_.data(), map_.size())) ^ uint32_t(playSeconds_ * kTicksPerSecond);
    return o;
}

void Story::forget(const std::string& map) {
    const std::string end = " " + map;
    for (auto e = extras_.begin(); e != extras_.end();)
        e = e->first.size() > end.size() && e->first.compare(e->first.size() - end.size(), end.size(), end) == 0 ? extras_.erase(e) : std::next(e);
}

bool Story::entered(World& world, std::string* problem) {
    here_ = 0;
    if (problem) *problem = world.stateProblem();
    places_.clear(), placeAsked_.clear();  // other layers may be on this time
    barred_.clear(), wayOut_ = kNoEntity;
    // Of the level before, where the same numbers meant others. After loading there is none of it either.
    metGuide_.reset(), leftGuide_ = 0, foeAt_ = kNoEntity, foeSince_ = 0;
    world.setPlayerQuery(query());
    // A save whose level has changed since brings the player to where that level is entered.
    const bool there = !resume_.empty() && world.stateProblem().empty() && world.player() != kNoEntity;
    resume_.clear();
    if (there) return true;
    return world.spawnPlayer(spot_) != kNoEntity || world.spawnPlayer() != kNoEntity;
}

void Story::goTo(const std::string& map, const std::string& spot) {
    if (!map.empty()) next_ = Destination{lowerName(map), spot}, visitNext_.reset();
}

void Story::leave(World& world) {
    if (!next_) return;
    settle(world);
    if (visit_) {
        layers_ = world.nextLayers();
        for (const std::string& l : visit_->layers) layers_.erase(l);
        next_ = visit_->home;
    } else if (trip_) {
        endTrip(world);
    } else {
        keepNext(world);
        levels_[map_] = world.saveState();
        layers_ = world.nextLayers();
    }
    arrive();
}

// Who has the next job of the main story, for whoever leaves without it: elsewhere nothing would tell him.
void Story::keepNext(World& world) {
    const Objective o = nextGoal(world);
    const Field* const job = !o.job.empty() && !o.personKey.empty() && jobs_.state(o.job) == JobState::None ? decls_.find("job", o.job) : nullptr;
    if (!job || job->text("edit.jobType") != "JOBTYPE_REQUIRED") return void(extras_.erase(kNextOne));
    const std::string both = o.job + "\n" + o.personKey;
    extras_[kNextOne].assign(both.begin(), both.end());
}

bool Story::goThere() {
    if (!next_ || visit_ || trip_) return false;
    arrive();
    return true;
}

void Story::arrive() {
    visit_ = std::exchange(visitNext_, std::nullopt), settled_ = false;
    if (visit_)
        for (auto l = visit_->layers.begin(); l != visit_->layers.end();) l = layers_.insert(*l).second ? std::next(l) : visit_->layers.erase(l);
    keepVisit();
    if (next_->map != map_) extras_.erase(kPickedIn);
    map_ = next_->map, spot_ = next_->spot;
    if (next_->trip) beginTrip(std::move(*next_->trip));
    next_.reset(), ahead_.reset();
    dropLost();
}

// ---- Trips, see job_trip.h.

void Story::planTrip(const std::string& job, bool lost) {
    // One that was done before counts as done again when it is lost, but leads where a lost one does.
    const JobState s = lost && jobs_.state(job) == JobState::Completed ? JobState::Failed : jobs_.state(job);
    if (s == JobState::None || (s != JobState::Accepted && !(trip_ && trip_->job == job))) return;
    // One that is over in passing, as when being ready is all it takes, goes by its last state.
    if (const JobSpawn to = jobSpawn(decls_, job, s)) ahead_ = TripAhead{job, s, to.delay, false};
}

void Story::stepTrip(World& world) {
    if (!ahead_ || leaving()) return;
    TripAhead& a = *ahead_;
    if ((a.wait -= 1.0f / kTicksPerSecond) > 0) return;
    const std::string job = a.job;
    const JobSpawn to = jobSpawn(decls_, job, a.state);
    const JobState now = jobs_.state(job);
    if (!to || (now != a.state && !(a.state == JobState::Failed && now == JobState::Completed))) return void(ahead_.reset());
    if (!a.asked) {
        // As through a door, so that whoever knows why there is no going there can say so.
        a.asked = true, a.wait = 0;
        return world.emit(Event::Type::LevelTransition, world.player(), kNoEntity, to.map, to.spot);
    }
    // It cannot be. The job can be taken again.
    const JobState state = a.state;
    ahead_.reset();
    const Field* const d = decls_.find("job", job);
    if (state == JobState::Accepted && (!to.layers.empty() || (d && d->text("edit.jobType") == "JOBTYPE_JUSTGUI"))) world.applyJob(job, JobState::Failed);
}

void Story::beginTrip(JobTrip trip) {
    trip_ = std::move(trip);
    const std::string end = " " + trip_->map;
    for (auto it = extras_.begin(); it != extras_.end();) {
        const std::string name = lowerName(it->first);
        const bool his = name == kCarPart || (name.size() > end.size() && name.compare(name.size() - end.size(), end.size(), end) == 0);
        if (his) trip_->kept.insert(*it), it = extras_.erase(it);
        else ++it;
    }
}

void Story::endTrip(const World& world) {
    const JobTrip was = std::move(*trip_);
    trip_.reset();
    // What the job changed counts for the campaign.
    for (const std::string& l : was.layers)
        if (!world.nextLayers().count(l)) layers_.erase(l);
    for (const std::string& l : world.nextLayers())
        if (!was.layers.count(l)) layers_.insert(l);
    const std::string end = " " + was.map;
    for (auto it = extras_.begin(); it != extras_.end();) {
        const std::string name = lowerName(it->first);
        if (name == kCarPart || (name.size() > end.size() && name.compare(name.size() - end.size(), end.size(), end) == 0)) it = extras_.erase(it);
        else ++it;
    }
    for (const auto& [name, bytes] : was.kept) extras_[name] = bytes;
}

// Jobs that can only be done on a trip, when there is none. But whoever is where the job takes him, with all that it puts there, is at
// it: saved before there were trips.
void Story::dropLost() {
    const std::map<std::string, JobState> all = jobs_.states();
    for (const auto& [job, s] : all) {
        if (s != JobState::Accepted || (trip_ && trip_->job == job) || (ahead_ && ahead_->job == job)) continue;
        const JobSpawn to = jobSpawn(decls_, job, s);
        if (to.layers.empty() || (!trip_ && sameName(to.map, map_) && std::includes(layers_.begin(), layers_.end(), to.layers.begin(), to.layers.end()))) continue;
        applyLayers(jobs_.setState(job, JobState::Failed, map_));
    }
}

// What the player was not told yet, as when a job begins on the way to another level.
void Story::keepNotices() {
    if (notices_.empty()) return void(extras_.erase(kUntold));
    StateIo io;
    uint32_t n = uint32_t(notices_.size());
    io.io(n);
    for (Notice& x : notices_) {
        uint8_t kind = uint8_t(x.kind);
        io.io(kind), io.io(x.key), io.io(x.decl), io.io(x.count);
    }
    extras_[kUntold] = std::move(io.bytes());
}

void Story::readNotices() {
    notices_.clear();
    const auto it = extras_.find(kUntold);
    if (it == extras_.end()) return;
    StateIo io(it->second);
    uint32_t n = 0;
    io.io(n);
    for (uint32_t i = 0; i < n && !io.failed(); ++i) {
        uint8_t kind = 0;
        Notice x{};
        io.io(kind), io.io(x.key), io.io(x.decl), io.io(x.count);
        if (!io.failed() && kind <= uint8_t(Notice::Kind::Note)) x.kind = Notice::Kind(kind), notice(std::move(x));
    }
    extras_.erase(it);
}

void Story::keepTrip() {
    keepNotices();
    if (!trip_ && !ahead_) return void(extras_.erase(kTripPart));
    StateIo io;
    bool on = trip_.has_value(), ahead = ahead_.has_value();
    io.io(on);
    if (on) trip_->io(io);
    io.io(ahead);
    if (ahead) ahead_->io(io);
    extras_[kTripPart] = std::move(io.bytes());
}

void Story::readTrip() {
    trip_.reset(), ahead_.reset();
    if (const auto it = extras_.find(kTripPart); it != extras_.end()) {
        StateIo io(it->second);
        bool on = false, ahead = false;
        JobTrip trip;
        TripAhead next;
        io.io(on);
        if (on) trip.io(io);
        io.io(ahead);
        if (ahead) next.io(io), next.asked = false;
        if (!io.failed() && !io.left()) {
            if (on && trip.map == map_) trip_ = std::move(trip);
            if (ahead) ahead_ = std::move(next);
        }
    }
    dropLost();
}

void Story::visit(const std::string& map, const std::string& spot, const std::set<std::string>& layers, const std::string& home, const std::string& homeSpot) {
    if (map.empty() || home.empty() || visit_ || trip_) return;
    visitNext_ = Visit{{lowerName(home), homeSpot}, {}};
    for (const std::string& l : layers) visitNext_->layers.insert(lowerName(l));
    next_ = Destination{lowerName(map), spot};
}

void Story::endVisit(const std::string& spot) {
    if (!visit_) return;
    if (!spot.empty()) visit_->home.spot = spot;
    next_ = visit_->home;
}

void Story::keepVisit() {
    if (!visit_) return void(extras_.erase(kVisit));
    StateIo io;
    io.io(visit_->home.map), io.io(visit_->home.spot), io.io(visit_->layers);
    extras_[kVisit] = std::move(io.bytes());
}

// ---- Belongings.

int Story::count(const std::string& item) const {
    const std::string name = lowerName(item);
    if (store_.count) return store_.count(name);
    const auto it = items_.find(name);
    return it == items_.end() ? 0 : it->second;
}

void Story::give(const std::string& item, int n) {
    const std::string name = lowerName(item);
    if (name.empty() || n == 0) return;
    if (store_.give) return store_.give(name, n);
    const int now = int(std::min<int64_t>(int64_t(count(name)) + n, kMostItems));
    if (now > 0)
        items_[name] = now;
    else
        items_.erase(name);
}

int Story::gameState(const std::string& name) const {
    const auto it = gameState_.find(lowerName(name));
    return it == gameState_.end() ? 0 : it->second;
}

void Story::setGameState(const std::string& name, int value) {
    if (!name.empty()) gameState_[lowerName(name)] = value;
}

void Story::notice(Notice n) {
    if (notices_.size() < kMaxNotices) notices_.push_back(std::move(n));
}

void Story::reward(const std::string& kind, const std::string& decl, int n, bool tell) {
    const bool item = kind == "JOBREWARD_ITEM";
    if (item || kind == "JOBREWARD_ITEM_REMOVE") {
        if (item) receive(decl, n, tell);
        else give(decl, -n);
    } else if (kind == "JOBREWARD_GAMESTATEINT") {
        setGameState(decl, n);
    } else if (kind == "JOBREWARD_FACTION") {
        factions_.insert(lowerName(decl));
    }
}

void Story::receive(const std::string& item, int n, bool tell) {
    // What comes along may bring more, but none of it twice.
    std::vector<std::pair<std::string, int>> all{{lowerName(item), n}};
    std::set<std::string> seen;
    for (size_t i = 0; i < all.size() && i < 64; ++i) {
        const auto [name, count] = all[i];
        if (name.empty() || count <= 0 || !seen.insert(name).second) continue;
        give(name, count);
        const Field* d = itemDecl(decls_, name);
        if (tell) notice({Notice::Kind::Item, d ? d->text("edit.displayName") : std::string(), name, count});
        if (!d) continue;
        for (const std::string& more : d->names("edit.giveItemsOnReceive")) all.emplace_back(lowerName(more), 1);
        for (const Field* more : d->list("edit.giveItemsOnRecieveWithCount")) all.emplace_back(lowerName(more->text("item")), countOf(*more));  // spelled like that
    }
}

bool Story::canTake(const World& world, EntityId id) const {
    if (id < 0 || size_t(id) >= world.entities().size()) return false;
    const Entity& e = world.entities()[size_t(id)];
    if (!e.present() || (e.fields.text("inventoryDecl").empty() && e.className != "idProp_Loot")) return false;  // that one has a pool to draw from
    if (e.script && e.script->idle()) return false;
    const std::string job = e.fields.text("requiredJobDecl");
    const JobState s = jobs_.state(job);
    return job.empty() || (s != JobState::None && s != JobState::Failed);
}

bool Story::take(World& world, EntityId id) {
    if (!canTake(world, id)) return false;
    const Entity& e = *world.get(id);
    const std::string item = e.fields.text("inventoryDecl");
    if (item.empty()) return false;
    const int n = std::max(1, int(clampf(float(e.fields.number("inventoryCount", 1)), 1, 1e6f)));
    reward("JOBREWARD_ITEM", item, n, true);
    world.itemTaken(id);
    return true;
}

void Story::raceOver(const std::string& race, int place, World* world) {
    const Field* d = decls_.find("race", race);
    if (!d) return;
    const char* const counts[] = {"firstPlaceCount", "secondPlaceCount", "thirdPlaceCount"};
    const int certificates = place >= 1 && place <= 3 ? int(clampf(float(d->number(std::string("edit.raceCertificateRewards.") + counts[place - 1])), 0, 1e6f)) : 0;
    if (certificates > 0) {
        // One to pay with, one that counts all there ever were.
        reward("JOBREWARD_ITEM", d->text("edit.raceCertificateRewards.certificateType"), certificates, true);
        reward("JOBREWARD_ITEM", d->text("edit.raceCertificateRewards.tokenType"), certificates, false);
    }
    for (const Field* r : d->list("edit.raceRewards")) {
        if (r->text("conditionType") != (place == 1 ? "REWARD_CONDITION_WIN" : "REWARD_CONDITION_FAILED")) continue;
        const std::string kind = r->text("prizeType");
        if (const std::string item = r->text("inventoryDecl"); kind.empty() && !item.empty() && count(item) == 0) reward("JOBREWARD_ITEM", item, 1, true);
        const JobState to = kind == "RACE_PRIZE_GIVE_JOB" ? JobState::Accepted : kind == "RACE_PRIZE_READYTOTURNIN_JOB" ? JobState::ReadyToTurnIn : kind == "RACE_PRIZE_FAIL_JOB" ? JobState::Failed : JobState::None;
        if (to == JobState::None) continue;
        // Once it is won, losing it for fun changes nothing.
        if (to == JobState::Failed && jobs_.state(r->text("jobDecl")) != JobState::Accepted) continue;
        if (world)
            world->applyJob(r->text("jobDecl"), to);
        else
            applyLayers(jobs_.setState(r->text("jobDecl"), to, map_));
    }
}

// ---- Events.

void Story::handle(const std::vector<Event>& events) {
    for (const Event& e : events) switch (e.type) {
            case Event::Type::JobReward: reward(e.text, e.text2, int(e.value) * (e.entity == kNoEntity && lowerName(e.text2).rfind("inventory/currency/", 0) == 0 ? times_ : 1), true); break;
            case Event::Type::ItemGiven: reward("JOBREWARD_ITEM", e.text, int(e.value), true); break;
            case Event::Type::GameStateSet: setGameState(e.text, int(e.value)); break;
            case Event::Type::LevelTransition:
                goTo(e.text, e.text2);
                // Asked for by a job of its own.
                if (next_ && ahead_ && ahead_->asked)
                    if (const JobSpawn to = jobSpawn(decls_, ahead_->job, ahead_->state); to.map == next_->map && to.spot == next_->spot && ahead_->state == JobState::Accepted) {
                        if (!to.layers.empty()) next_->trip = JobTrip{ahead_->job, to.map, to.layers, to.hideVehicles, {}};
                        // Travelling is all there was to it, and may happen again.
                        else if (const Field* d = decls_.find("job", ahead_->job); d && d->text("edit.jobType") == "JOBTYPE_JUSTGUI") jobs_.setState(ahead_->job, JobState::Failed, map_);
                    }
                break;
            case Event::Type::NoteGiven: notice({Notice::Kind::Note, jobs_.noteText(e.text), e.text, 1}); break;
            case Event::Type::JobChanged: {
                // Jobs without a name are bookkeeping.
                const std::string name = jobs_.jobName(e.text);
                const bool lost = e.text2 == jobStateName(JobState::Failed);
                const JobState s = lost && jobs_.state(e.text) == JobState::Completed ? JobState::Failed : jobs_.state(e.text);
                if (!lost || jobs_.state(e.text) == JobState::Failed) handOver(e.text);
                planTrip(lowerName(e.text), lost);
                // A step of the main story without a note is still newer than what came off a board before it.
                if (const Field* d = s == JobState::Accepted ? decls_.find("job", e.text) : nullptr) {
                    const std::string type = d->text("edit.jobType");
                    const bool told = type == "JOBTYPE_REQUIRED" || (type == "JOBTYPE_SIMPLE" && (d->boolean("edit.normalFlowVars.showsGUI", true) || !d->text("edit.completeNPCName").empty()));
                    if (told && d->list("edit.jobNoteInfo.acceptJobNotes").empty()) extras_[kUnwritten + lowerName(e.text)] = {};
                    else if (type == "JOBTYPE_OPTIONAL_POSTED") extras_.erase(extras_.lower_bound(kUnwritten), extras_.lower_bound(kUnwrittenEnd));
                }
                if (name.empty() || s == JobState::None) break;
                notice({s == JobState::Accepted        ? Notice::Kind::JobAccepted
                        : s == JobState::ReadyToTurnIn ? Notice::Kind::JobReady
                        : s == JobState::Completed     ? Notice::Kind::JobCompleted
                                                       : Notice::Kind::JobFailed,
                        name, e.text, 1});
                break;
            }
            default: break;
        }
}

void Story::settle(World& world) {
    for (int i = 0; i < 8; ++i) {
        std::vector<Event> events = world.takeEvents();
        events.erase(std::remove_if(events.begin(), events.end(), [](const Event& e) { return e.type == Event::Type::LevelTransition; }), events.end());
        if (events.empty()) return;
        handle(events);
    }
}

void Story::step(World& world) {
    playSeconds_ += 1.0 / kTicksPerSecond;
    stepTrip(world);
    if (here_ < 2 * kTicksPerSecond && ++here_ == 2 * kTicksPerSecond) setOutAgain(world);
    if (world.tick() % (kTicksPerSecond / 4) != 0) return;
    if (world.tick() == 2 * kTicksPerSecond) giveLocalJob(world);
    std::vector<std::string> ready;
    const PlayerQuery player = query();
    for (const auto& [job, state] : jobs_.states()) {
        if (state != JobState::Accepted) continue;
        const Field* decl = decls_.find("job", job);
        if (!decl) continue;
        bool any = false, all = true;
        for (const Field* c : decl->list("edit.completion")) {
            const std::string kind = c->text("completion", c->text("jobDecl").empty() ? "" : "JOBCOMPLETE_JOB");
            if (kind == "JOBCOMPLETE_JUSTDISPLAY") continue;
            any = true;
            if (kind == "JOBCOMPLETE_ITEM")
                all &= player.itemCount(c->text("inventoryDecl")) >= std::max(1, int(clampf(float(c->number("count", 1)), 0, 1e6f)));
            else if (kind == "JOBCOMPLETE_GAMESTATEINT")
                all &= player.gameStateInt(c->text("gameStateIntDecl")) != 0;
            else if (kind == "JOBCOMPLETE_JOB")
                all &= jobs_.state(c->text("jobDecl")) == JobState::Completed;
            else if (const JobState s = jobs_.state(c->text("jobDecl")); kind == "JOBCOMPLETE_JOB_ACCEPTED")
                all &= s != JobState::None && s != JobState::Failed;
            else
                all = false;  // the level says when
        }
        if (any && all) ready.push_back(job);
    }
    for (const std::string& job : ready) world.applyJob(job, JobState::ReadyToTurnIn);
}

// Some jobs take the player to another level as soon as he takes them. When the files of that one were missing he is still
// here, with the job, and nothing would ever ask for it again.
void Story::setOutAgain(World& world) {
    if (leaving()) return;
    for (const Entity& e : world.entities()) {
        if (e.className != "idTarget_JobTriggered" || !e.present() || e.fields.text("jobStatus") != "JOBSTATUS_ACCEPTED" || jobs_.state(e.fields.text("jobDecl")) != JobState::Accepted) continue;
        for (const std::string& t : e.targets)
            if (const Entity* to = world.find(t); to && to->active && to->className == "idTarget_LevelTransition") return world.activate(to->id, world.player());
    }
}

// A place that a job for its own sake is all about gives that job at its entrance. In one of them nothing sets that off,
// and nobody would know what there is to do.
void Story::giveLocalJob(World& world) {
    std::string name;
    for (const Entity& e : world.entities()) {
        if (e.className != "idTarget_Job" || !e.present() || e.fields.text("action") != "TARGETJOB_ACCEPTED") continue;
        const std::string job = e.fields.text("jobDecl");
        const Field* d = jobs_.state(job) == JobState::None && jobs_.available(job, query()) ? decls_.find("job", job) : nullptr;
        const std::vector<std::string> about = d ? d->names("edit.relevantMaps") : std::vector<std::string>();
        if (about.size() == 1 && levelOf(about[0]) == map_ && d->text("edit.jobType").compare(0, 16, "JOBTYPE_OPTIONAL") == 0) name = job;
    }
    if (!name.empty()) world.applyJob(name, JobState::Accepted);
}

const Interactions& Story::interactions(const std::string& decl, const std::string& npcName) {
    const std::string name = lowerName(decl), key = name + "|" + npcName;
    const auto it = interactions_.find(key);
    if (it != interactions_.end()) return it->second;
    const Field* d = decls_.find("aiplayerinteraction", name);
    Interactions read = d ? readInteractions(*d) : Interactions();
    for (Interaction& i : read.list) i.name = name + "#" + i.name;  // as People does it
    markElsewhere(read, decls_, npcName);
    return interactions_[key] = std::move(read);
}

int Story::waitingFor(World& world, const std::string& job) {
    if (needsOf_ != world.map()) {
        needsOf_ = world.map(), needs_.clear();
        for (const Entity& e : world.entities()) {
            const std::string talks = e.fields.text("aiEditable.interactions.playerInteraction");
            if (talks.empty()) continue;
            for (const Interaction& i : interactions(talks, e.fields.text("npcName")).list) {
                const Field* d = i.job.empty() ? nullptr : decls_.find("job", i.job);
                if (!d || d->text("edit.jobType") == "JOBTYPE_OPTIONAL") continue;
                std::set<std::string>& first = needs_[lowerName(i.job)];
                for (const Field* p : d->list("edit.preconditions"))
                    if (const std::string other = p->text("jobDecl"); !other.empty()) first.insert(lowerName(other));
            }
        }
    }
    std::set<std::string> later{lowerName(job)};
    for (bool more = true; more;) {
        more = false;
        for (const auto& [name, first] : needs_)
            if (!later.count(name) && std::any_of(first.begin(), first.end(), [&](const std::string& f) { return later.count(f) != 0; })) more = later.insert(name).second;
    }
    return int(later.size()) - 1;
}

// The trigger or thing that in the end sets a job to done, by name: from the entity that does it backwards along what
// activates it. Empty if there is none.
const std::string& Story::placeOf(World& world, const std::string& job) {
    const std::string key = world.map() + " " + lowerName(job);
    const auto [it, fresh] = places_.try_emplace(key);
    if (!fresh && !placeIsOver(world, key, it->second)) return it->second;
    std::set<std::string> front;
    for (const Entity& e : world.entities()) {
        if (e.className != "idTarget_Job" || !e.active || !sameName(e.fields.text("jobDecl"), job)) continue;
        const std::string action = e.fields.text("action", "TARGETJOB_COMPLETED");
        if (action == "TARGETJOB_READYTOTURNIN" || action == "TARGETJOB_COMPLETED") front.insert(lowerName(e.name));
    }
    // Of all that have to fall, say, the next one; if there is none, what was there may yet come back.
    if (const std::string at = behind(world, std::move(front), !fresh); fresh || !at.empty()) it->second = at;
    return it->second;
}

// Whether that place has had its turn, so that another has to be looked for. Not at every step, as that takes a while.
bool Story::placeIsOver(World& world, const std::string& key, const std::string& name) {
    const Entity* e = name.empty() ? nullptr : world.find(name);
    if (!e || (e->present() && !(e->logic && e->logic->idle()) && !(e->actor && e->actor->dead))) return false;
    const auto [at, first] = placeAsked_.try_emplace(key, 0);
    if (!first && world.seconds() < at->second) return false;
    at->second = world.seconds() + 2;
    return true;
}

// The same for what makes a note give way to the next one of its job.
const std::string& Story::placeAfter(World& world, const std::string& note) {
    const std::string key = world.map() + " note " + lowerName(note);
    const auto [it, fresh] = places_.try_emplace(key);
    if (!fresh && !placeIsOver(world, key, it->second)) return it->second;
    std::set<std::string> front;
    for (const Entity& e : world.entities())
        if (e.className == "idTarget_GiveJobNote" && e.active)
            if (const Field* next = decls_.find("jobnotes", e.fields.text("jobNote")); next && sameName(next->text("edit.removeNote"), note)) front.insert(lowerName(e.name));
    // Of all that have to fall, say, the next one; if there is none, what was there may yet come back.
    if (const std::string at = behind(world, std::move(front), !fresh); fresh || !at.empty()) it->second = at;
    return it->second;
}

std::string Story::behind(World& world, std::set<std::string> front, bool again) {
    std::set<std::string> seen;
    for (int depth = 0; depth < 6 && !front.empty(); ++depth) {
        std::set<std::string> before;
        seen.insert(front.begin(), front.end());
        for (const Entity& e : world.entities()) {
            if (!e.active || seen.count(lowerName(e.name))) continue;
            const bool screen = e.className == "idGuiEntity" && e.fields.boolean("usable") && front.count(lowerName(e.fields.text("target"))) != 0;  // perhaps not yet
            // Or somebody whose death it is. While he is not there yet, whatever brings him.
            const bool falls = e.actor && !e.actor->dead && front.count(lowerName(e.fields.text("aiEditable.death.trigger"))) != 0;
            if (falls && e.present()) return e.name;
            if (falls) {
                before.insert(lowerName(e.name));
                continue;
            }
            const std::vector<std::string> ordered = orderedTriggers(e);
            const auto leads = [&](const std::string& t) { return front.count(lowerName(t)) != 0; };
            if (!screen && std::none_of(e.targets.begin(), e.targets.end(), leads) && std::none_of(ordered.begin(), ordered.end(), leads)) continue;
            if (e.className == "idAnimatedInteractable") continue;  // the makers' own way out, inside the walls
            if (again && e.logic && e.logic->idle()) continue;
            if (again && !e.present() && e.clip) {
                before.insert(lowerName(e.name));  // whatever brings it
                continue;
            }
            // A thing sets that off when it is taken.
            if (screen || e.clip || (e.present() && !e.fields.text("inventoryDecl").empty()) || world.promptOf(e)) return e.name;
            before.insert(lowerName(e.name));
        }
        front = std::move(before);
    }
    return {};
}

namespace {
// Where several things would do, the one that is best got at: the others are up in the rocks.
const std::vector<std::pair<const char*, const char*>> kEasiest = {{"jobs/wasteland2/subwaytown/comet_bloom", "prop_flower_comet_bloom_3"}};

// The levels that a job is about, as Story::map names them.
std::set<std::string> mapsOf(const Field& job) {
    std::set<std::string> maps;
    for (const std::string& map : job.names("edit.relevantMaps")) maps.insert(levelOf(map));
    return maps;
}

bool placeIs(const World& world, const Entity* e, Objective& o) {
    if (!e) return false;
    o.hasPlace = true, o.place = e->origin, o.entity = e->id;
    if (!e->clip || !e->clipBounds.valid()) return true;
    const Aabb& box = e->clipBounds;
    // Many reach down below the floor, so not right at the bottom.
    o.place = {box.center().x, box.center().y, std::min(box.min.z + 64, box.center().z)};
    // The space at a way out may reach down to a floor below; whoever comes in there stands on the right one.
    if (e->className != "idVolume_ShowGui_Leveltransition") return true;
    for (const Entity& s : world.entities())
        if (s.className == "idPlayerStart" && s.origin.z > box.min.z && s.origin.z < box.max.z && std::fabs(s.origin.x - o.place.x) < 80 && std::fabs(s.origin.y - o.place.y) < 80) return o.place.z = s.origin.z, true;
    return true;
}
// The way out that a mere mark hangs above, or before which one comes back.
const Entity* wayOutUnder(const World& world, const Entity& mark, bool back = false) {
    const Entity* best = nullptr;
    float least = 350;
    for (const Entity& e : world.entities())
        if ((mark.className == "idEntity" || (back && mark.className == "idPlayerStart")) && e.className == "idVolume_ShowGui_Leveltransition" && e.present() && e.clipBounds.valid())
            if (const float far = length(e.clipBounds.center() - mark.origin); far < least) best = &e, least = far;
    return best;
}
}  // namespace

std::set<std::string> Story::levelsOf(const std::string& job) const {
    const Field* d = decls_.find("job", job);
    return d ? mapsOf(*d) : std::set<std::string>();
}

bool Story::onlyHere(const World& world, const std::string& job) {
    const Field* d = decls_.find("job", job);
    const std::vector<std::string> about = d ? d->names("edit.relevantMaps") : std::vector<std::string>();
    return about.size() == 1 && levelOf(about[0]) == lowerName(world.map());
}

Story::Tally Story::tallyOf(const std::string& job) const {
    const Field* d = jobs_.state(job) == JobState::Accepted ? decls_.find("job", job) : nullptr;
    Tally t;
    if (d)
        for (const Field* c : d->list("edit.completion"))
            if (const int n = int(clampf(float(c->number("count", 1)), 0, 1e6f)); n > 1 && t.of == 0 && c->text("completion") == "JOBCOMPLETE_ITEM") t = {std::min(n, count(c->text("inventoryDecl"))), n};
    return t;
}

std::string Story::noteOf(const std::string& job) const {
    const JobState s = jobs_.state(job);
    std::string newest;
    if (job.empty() || (s != JobState::Accepted && s != JobState::ReadyToTurnIn)) return newest;
    for (const std::string& n : jobs_.notes())
        if (const Field* d = decls_.find("jobnotes", n); d && sameName(d->text("edit.jobDeclReference"), job)) newest = n;
    return newest;
}

std::string Story::personOf(const std::string& job) const {
    const JobState s = jobs_.state(job);
    const Field* d = s == JobState::Accepted || s == JobState::ReadyToTurnIn ? decls_.find("job", job) : nullptr;
    if (!d || !noteOf(job).empty() || silentOf(job)) return "";
    // What asks for more than a talk is to be done first.
    const std::vector<const Field*> asks = d->list("edit.completion");
    const bool talk = !asks.empty() && std::all_of(asks.begin(), asks.end(), [](const Field* c) { return c->text("completion") == "JOBCOMPLETE_JUSTDISPLAY"; });
    return talk || s == JobState::ReadyToTurnIn ? d->text("edit.completeNPCName") : "";
}

namespace {
// A challenge, such as a race, that begins at once when it is taken: whoever has lost it, or left it, takes it up again with
// whoever gave it. What runs by a clock of its own goes on where the player is.
bool isChallenge(const Field& job) {
    const std::vector<const Field*> asks = job.list("edit.completion");
    return job.text("edit.jobType") == "JOBTYPE_OPTIONAL" && !job.text("edit.completeNPCName").empty() && job.text("edit.jobTimerEvent").empty() && !asks.empty() &&
           std::all_of(asks.begin(), asks.end(), [](const Field* c) { return c->text("completion") == "JOBCOMPLETE_TRIGGER"; });
}
}  // namespace

const Field* Story::silentOf(const std::string& job) const {
    const JobState s = job.empty() ? JobState::None : jobs_.state(job);
    const Field* d = s == JobState::Accepted || s == JobState::ReadyToTurnIn ? decls_.find("job", job) : nullptr;
    if (!d || !d->list("edit.jobNoteInfo.acceptJobNotes").empty()) return nullptr;
    const std::string type = d->text("edit.jobType");
    // The main story leads on by itself.
    if (type != "JOBTYPE_OPTIONAL_POSTED" && type != "JOBTYPE_OPTIONAL" && type != "JOBTYPE_REPEATING" && type != "JOBTYPE_SIMPLE") return nullptr;
    // Where somebody only has to be talked to he comes before any mark, see personOf.
    const std::vector<const Field*> asks = d->list("edit.completion");
    if (type == "JOBTYPE_SIMPLE" && s == JobState::Accepted && !d->text("edit.completeNPCName").empty() && !asks.empty() &&
        std::all_of(asks.begin(), asks.end(), [](const Field* c) { return c->text("completion") == "JOBCOMPLETE_JUSTDISPLAY"; })) return nullptr;
    // One that is done ends with whoever it names, a mark on the map or not.
    if (s == JobState::ReadyToTurnIn && !d->text("edit.completeNPCName").empty()) return d;
    if (s == JobState::Accepted && isChallenge(*d)) return d;
    return d->names(s == JobState::Accepted ? "edit.acceptedMiniMapTravelEnt" : "edit.readyToTurnInMiniMapCompletionEnt").empty() ? nullptr : d;
}

void Story::follow(const std::string& job) {
    if (job.empty()) extras_.erase(kFollowed), extras_.erase(kPickedIn);
    else extras_[kFollowed].assign(job.begin(), job.end()), extras_[kPickedIn].assign(map_.begin(), map_.end());
}

std::string Story::followed() const {
    const auto it = extras_.find(kFollowed);
    const std::string job = it == extras_.end() ? "" : std::string(it->second.begin(), it->second.end());
    return canFollow(job) ? job : "";
}

bool Story::overHere() const {
    bool done = false;
    for (const auto& [name, state] : jobs_.states()) {
        const Field* job = state == JobState::None ? nullptr : decls_.find("job", name);
        if (!job || !mapsOf(*job).count(map_)) continue;
        if (state != JobState::Completed) return false;
        // What the main story had to do here long ago says nothing about now.
        done |= job->text("edit.jobType").compare(0, 16, "JOBTYPE_OPTIONAL") == 0;
    }
    return done;
}

constexpr float kByTheMark = 300;
const char* const kPlants = "inventory/ingredients/";
const char* const kFerries[] = {"jobs/travel/to_wellspring", "jobs/travel/to_subway"};  // from one open country to the town of the other

// "wasteland1" of "game/wasteland1/wellspring", and of "jobs/wasteland1/wellspring/x".
std::string landOf(const std::string& name) {
    const size_t from = name.find('/'), to = from == std::string::npos ? from : name.find('/', from + 1);
    return to == std::string::npos ? std::string() : name.substr(from + 1, to - from - 1);
}

constexpr float kUpAgain = 40;     // units above where no way led on from: he has got up out of there. A guess
constexpr float kBeforeGate = 300;  // from it

// A job of the other open country, for whoever has gone back to this one: nothing here is a place of it, and no way out leads
// there. Somebody in the town takes the player across, and who is outside has to go into the town first.
void Story::byFerry(World& world, Objective& o) {
    const Entity* const mark = world.get(o.entity);
    const std::string land = landOf(o.job), mine = landOf(map_);
    if (land.empty() || land == mine || (o.hasPlace && (!mark || mark->className != "idVolume_ShowGui_Leveltransition"))) return;
    std::string town, ferry;
    for (const char* const f : kFerries) {
        const Field* const d = decls_.find("job", f);
        const std::string to = d ? levelOf(d->text("edit.jobAutoTransitionInfo.acceptSpawnInfo.mapName")) : "";
        if (landOf(to) == mine) town = to;
        if (landOf(to) == land && jobs_.available(f, query(), true)) ferry = f;
    }
    if (town.empty() || ferry.empty()) return;
    if (isOpenCountry(map_)) {
        placeIs(world, wayOut(world, [&](const std::string& map) { return map == town; }), o);
        return;
    }
    if (map_ != town) return;
    for (const Entity& e : world.entities()) {
        const std::string talks = isFriendly(e) && e.present() && !(e.actor && e.actor->dead) ? e.fields.text("aiEditable.interactions.playerInteraction") : "";
        if (talks.empty()) continue;
        const Interactions& all = interactions(talks, e.fields.text("npcName"));
        if (std::none_of(all.list.begin(), all.list.end(), [&](const Interaction& i) { return sameName(i.job, ferry); }) || !placeIs(world, &e, o)) continue;
        o.personKey = e.fields.text("npcName");
        return;
    }
}

// One may have to wait for another that is under way as well: its own mark is before a level, and in there it would lead out
// again, back to that mark. Then to where the other one goes on.
void Story::byAnother(World& world, Objective& o) {
    // He who only says that it is not done yet is no goal either.
    const auto outside = [&](const Objective& a) {
        const Entity* const mark = world.get(a.entity);
        if (!a.hasPlace || (mark && mark->className == "idVolume_ShowGui_Leveltransition")) return true;
        const std::string talks = mark && isFriendly(*mark) ? mark->fields.text("aiEditable.interactions.playerInteraction") : "";
        if (talks.empty()) return false;
        const Interactions all = interactions(talks, mark->fields.text("npcName"));
        const TalkChoice t = chooseTalk(all, jobs_, query(), heard_);
        return t.what == TalkChoice::What::Progress && sameName(t.item->job, a.job);
    };
    if (o.job.empty() || jobs_.state(o.job) != JobState::Accepted || isOpenCountry(map_) || !outside(o)) return;
    std::vector<std::string> waits{lowerName(o.job)};
    for (size_t i = 0; i < waits.size() && i < 32; ++i) {
        const Field* const job = decls_.find("job", waits[i]);
        for (const char* const key : {"edit.completion", "edit.preconditions"}) {
            if (!job || (i == 0 && std::strcmp(key, "edit.preconditions") == 0)) continue;
            for (const Field* f : job->list(key))
                if (const std::string first = lowerName(f->text("jobDecl")); !first.empty() && jobs_.state(first) != JobState::Completed && std::find(waits.begin(), waits.end(), first) == waits.end()) waits.push_back(first);
        }
    }
    const std::map<std::string, std::vector<uint8_t>> was = extras_;
    for (size_t i = 1; i < waits.size(); ++i) {
        if (!canFollow(waits[i])) continue;
        follow(waits[i]);
        const Objective next = nextGoal(world);
        extras_ = was;
        if (!sameName(next.job, waits[i]) || outside(next)) continue;
        o.place = next.place, o.entity = next.entity, o.hasPlace = true;
        return;
    }
}

Objective Story::unpicked(World& world) {
    const std::map<std::string, std::vector<uint8_t>> was = extras_;
    extras_.erase(kFollowed), extras_.erase(kPickedIn);
    const Objective o = nextGoal(world);
    extras_ = was;
    return o;
}

// The main story may only have a mark in some other level. Whoever is done with a side job then needs the way out.
Objective Story::objective(World& world) {
    // Whom a job has put down where only that goes on has nothing else to do there, whatever he has picked.
    if (trip_ && !followed().empty() && !sameName(trip_->job, followed()) && jobs_.state(trip_->job) == JobState::Accepted) return unpicked(world);
    Objective o = nextGoal(world);
    byFerry(world, o);
    byAnother(world, o);
    // Somebody wants a plant, and the one that the mark is for has been picked long ago, and sold: then the nearest that still stands.
    if (const Field* const job = jobs_.state(o.job) == JobState::Accepted ? decls_.find("job", o.job) : nullptr; job && o.personKey.empty()) {
        const Entity *const mark = world.get(o.entity), *const p = world.get(world.player());
        const Vec3 from = mark ? mark->origin : p ? p->origin : Vec3{};
        for (const Field* c : job->list("edit.completion")) {
            const std::string item = c->text("completion") == "JOBCOMPLETE_ITEM" ? lowerName(c->text("inventoryDecl")) : "";
            if (item.compare(0, std::strlen(kPlants), kPlants) != 0) continue;
            const Entity* near = nullptr;
            for (const Entity& e : world.entities())
                if (e.className == "idProp_Flower" && e.present() && sameName(e.fields.text("inventoryDecl"), item) && (!near || lengthSq(e.origin - from) < lengthSq(near->origin - from))) near = &e;
            if (near && (!mark || length(near->origin - from) > kByTheMark)) placeIs(world, near, o);
        }
    }
    if (!o.hasPlace && !isOpenCountry(map_) && overHere()) {
        const Entity* out = wayOut(world, isOpenCountry);
        placeIs(world, out ? out : wayOut(world, [&](const std::string& map) { return map != map_; }), o);
    }
    // Where there is no way out until something has been done, that comes before what has been picked from elsewhere.
    if (!isOpenCountry(map_) && !followed().empty() && (o.hasPlace ? isBarred(world, o.entity) : !wayOut(world, [](const std::string&) { return true; }))) {
        const Objective first = unpicked(world);
        if (first.hasPlace && first.entity != o.entity) return first;
    }
    // The way out may be shut, and somebody before it who has it opened.
    const Entity* const mark = world.get(o.entity);
    const Entity* const gate = !mark || mark->className == "idVolume_ShowGui_Leveltransition" ? mark : wayOutUnder(world, *mark);
    if (!o.hasPlace || !gate || transitionAvailable(world, *gate)) return o;
    const Entity* guard = nullptr;
    float near = kBeforeGate;
    for (const Entity& e : world.entities()) {
        const std::string talks = isFriendly(e) && e.present() && !(e.actor && e.actor->dead) ? e.fields.text("aiEditable.interactions.playerInteraction") : "";
        const float far = length(e.origin - mark->origin);
        if (talks.empty() || far >= near) continue;
        const Interactions all = interactions(talks, e.fields.text("npcName"));
        const TalkChoice t = chooseTalk(all, jobs_, query(), heard_);
        const Field* const job = t.what == TalkChoice::What::Offer ? decls_.find("job", t.item->job) : nullptr;
        if (job && job->text("edit.jobType").compare(0, 16, "JOBTYPE_OPTIONAL") != 0) guard = &e, near = far;
    }
    if (guard && placeIs(world, guard, o)) o.personKey = guard->fields.text("npcName");
    return o;
}

Objective Story::nextGoal(World& world) {
    Objective o;
    const auto there = [&](const Entity* e) { return placeIs(world, e, o); };
    const auto firstOf = [&](const Field& job, const char* key) {
        for (const std::string& name : job.names(key))
            if (const Entity* e = world.find(name); e && e->present() && there(e)) return true;
        return false;
    };
    // Whoever has something to say for which `is` holds.
    const auto person = [&](const auto& is) -> const Entity* {
        for (const Entity& e : world.entities()) {
            if ((e.className != "idAI2" && e.className != "idAnimated_AnimWeb") || !e.present() || (e.actor && e.actor->dead)) continue;
            const std::string talks = e.fields.text("aiEditable.interactions.playerInteraction");
            if (!talks.empty() && is(interactions(talks, e.fields.text("npcName")))) return &e;
        }
        return nullptr;
    };
    // Who has the next job of the main story. When there are several, the one that most of the others wait for: the
    // rest is off the main path.
    const auto nextJob = [&](std::string& found, int& most) -> const Entity* {
        most = -1;
        const auto offered = [&](const Interactions& all) -> const std::string* {
            TalkChoice c = chooseTalk(all, jobs_, query(), heard_);
            // What is over on the way there hides what comes after it.
            Interactions rest;
            if (c.what == TalkChoice::What::Offer && byApproach(decls_, c.item->job)) {
                rest = all;
                const std::ptrdiff_t past = c.item - all.list.data() + 1;
                rest.list.erase(rest.list.begin(), rest.list.begin() + past);
                c = chooseTalk(rest, jobs_, query(), heard_);
                return c.what == TalkChoice::What::Offer ? &all.list[size_t(c.item - rest.list.data() + past)].job : nullptr;
            }
            return c.what == TalkChoice::What::Offer ? &c.item->job : nullptr;
        };
        const Entity* giver = nullptr;
        person([&, this](const Interactions& all) {
            const std::string* name = offered(all);
            const Field* job = name ? decls_.find("job", *name) : nullptr;
            if (!job || job->text("edit.jobType") != "JOBTYPE_REQUIRED") return false;
            if (const int n = waitingFor(world, *name); n > most) most = n, found = *name;
            return false;
        });
        if (most >= 0)
            giver = person([&](const Interactions& all) {
                const std::string* name = offered(all);
                return name && *name == found;
            });
        // A small one that others wait for may come without an offer, in what somebody goes on to say after the job before
        // it. He says it to whoever stays, or comes back.
        waitingFor(world, {});  // knows them all from then on
        std::set<std::string> silent;
        for (const auto& [name, first] : needs_)
            for (const std::string& f : first)
                if (!needs_.count(f) && jobs_.state(f) == JobState::None && jobs_.available(f, query())) silent.insert(f);
        for (const std::string& name : silent) {
            const Field* job = decls_.find("job", name);
            const int n = job && job->text("edit.jobType") == "JOBTYPE_SIMPLE" ? waitingFor(world, name) : -1;
            if (n <= most) continue;
            for (const Field* p : job->list("edit.preconditions")) {
                const Field* before = decls_.find("job", p->text("jobDecl"));
                const std::string who = before ? before->text("edit.completeNPCName") : "";
                for (const Entity& e : world.entities())
                    if (!who.empty() && isFriendly(e) && e.present() && !(e.actor && e.actor->dead) && e.fields.text("npcName") == who) giver = &e, most = n, found = name;
            }
        }
        return giver;
    };
    // Inside a place that an optional job is all about, without a note of its own, that comes first. Unless the player picked
    // another one in there.
    const std::string other = extras_.count(kPickedIn) ? followed() : "";
    for (const auto& [name, state] : jobs_.states()) {
        const Field* job = state == JobState::Accepted && (other.empty() || sameName(name, other)) ? decls_.find("job", name) : nullptr;
        if (!job || job->text("edit.jobType").compare(0, 16, "JOBTYPE_OPTIONAL") != 0 || !job->list("edit.jobNoteInfo.acceptJobNotes").empty()) continue;
        const std::vector<std::string> about = job->names("edit.relevantMaps");
        // One from a board does not say which level it is about: the one that sets it to done.
        const std::string& mine = name;
        const bool sets = about.empty() && job->text("edit.jobType") == "JOBTYPE_OPTIONAL_POSTED" && std::any_of(world.entities().begin(), world.entities().end(), [&](const Entity& e) { return e.className == "idTarget_Job" && e.active && sameName(e.fields.text("jobDecl"), mine); });
        if (!sets && (about.size() != 1 || levelOf(about[0]) != lowerName(world.map()))) continue;
        for (const Field* c : job->list("edit.completion"))
            if (o.noteKey.empty() && c->text("completion") == "JOBCOMPLETE_TRIGGER") o.noteKey = c->text("triggerMessage");
        if (o.noteKey.empty()) continue;
        o.job = name;
        if (const Entity* e = world.find(placeOf(world, name)); e && e->present() && !(e->logic && e->logic->idle())) there(e);
        return o;
    }
    // A job without a note of its own: one that is done leads to whom it names, and one that wants a thing to that,
    // where it lies here.
    const auto quietly = [&](bool things) -> bool {
        for (const auto& [name, state] : jobs_.states()) {
            const Field* job = state == JobState::ReadyToTurnIn || state == JobState::Accepted ? decls_.find("job", name) : nullptr;
            if (!job || job->text("edit.jobType") == "JOBTYPE_DATAMANAGEMENT" || job->text("edit.jobType").compare(0, 16, "JOBTYPE_OPTIONAL") == 0) continue;
            if (state == JobState::ReadyToTurnIn) {
                const std::string who = job->text("edit.completeNPCName");
                for (const Entity& e : world.entities())
                    if (!who.empty() && isFriendly(e) && e.present() && e.fields.text("npcName") == who) return o.job = name, o.personKey = who, there(&e);
                continue;
            }
            for (const Field* c : job->list("edit.completion")) {
                const std::string item = things && c->text("completion") == "JOBCOMPLETE_ITEM" ? c->text("inventoryDecl") : "";
                if (query().itemCount(item) >= std::max(1, int(clampf(float(c->number("count", 1)), 0, 1e6f)))) continue;
                for (const Entity& e : world.entities())
                    if (!item.empty() && e.present() && sameName(e.fields.text("inventoryDecl"), item)) return o.job = name, o.noteKey = c->text("triggerMessage"), there(&e);
            }
        }
        // One of the main story may go on with somebody who gives the job that ends it, or lead out of here.
        for (const auto& [name, state] : jobs_.states()) {
            const bool ready = state == JobState::ReadyToTurnIn;
            const Field* job = ready || state == JobState::Accepted ? decls_.find("job", name) : nullptr;
            if (!job || job->text("edit.jobType") != "JOBTYPE_REQUIRED" || !job->list("edit.jobNoteInfo.acceptJobNotes").empty()) continue;
            std::string who = ready ? job->text("edit.completeNPCName") : "";
            for (const Field* c : job->list("edit.completion"))
                if (const Field* last = !ready && who.empty() && jobs_.state(c->text("jobDecl")) == JobState::None ? decls_.find("job", c->text("jobDecl")) : nullptr) who = last->text("edit.completeNPCName");
            if (who.empty()) continue;
            for (const Entity& e : world.entities())
                if (isFriendly(e) && e.present() && !(e.actor && e.actor->dead) && e.fields.text("npcName") == who) return o.job = name, o.personKey = who, there(&e);
            const char* const marks = ready ? "edit.readyToTurnInMiniMapCompletionEnt" : "edit.acceptedMiniMapTravelEnt";
            if (firstOf(*job, marks) || (!isOpenCountry(map_) && !job->names(marks).empty() && there(wayOut(world, isOpenCountry)))) return o.job = name, o.personKey = who, true;
        }
        return false;
    };
    // The newest note, but a job may leave one about another that nobody took. The main story comes first: what is only
    // done for its own sake, sometimes taken without a question, must not lead away from it.
    std::string newest, aside;
    // Unless this is the level for it, and not for the other.
    const auto here = [&](const std::string& note) {
        const Field* d = decls_.find("jobnotes", note);
        const Field* job = d ? decls_.find("job", d->text("edit.jobDeclReference")) : nullptr;
        for (const std::string& m : job ? job->names("edit.relevantMaps") : std::vector<std::string>())
            if (const std::string map = lowerName(m); map == "maps/" + lowerName(world.map()) + ".map" && jobs_.state(d->text("edit.jobDeclReference")) == JobState::Accepted) return true;
        return false;
    };
    for (const std::string& n : jobs_.notes()) {
        const Field* d = decls_.find("jobnotes", n);
        if (!d) continue;  // a level names one that is not there
        const std::string job = d->text("edit.jobDeclReference");
        const JobState s = jobs_.state(job);
        if (!job.empty() && s != JobState::Accepted && s != JobState::ReadyToTurnIn) continue;
        const Field* about = job.empty() ? nullptr : decls_.find("job", job);
        (about && about->text("edit.jobType") == "JOBTYPE_OPTIONAL" ? aside : newest) = n;
    }
    // A job in the background may know with whom it goes on, or what to fetch.
    const auto background = [&](bool wanted) {
        // First those that go on with somebody, then those that bring another job. The rest only shows something and may
        // be a challenge that nobody has to take.
        // One that comes by itself in passing and says nothing about it is an errand off the way.
        const auto rank = [](const Field& job) {
            const bool silent = job.text("edit.jobType") == "JOBTYPE_SIMPLE" && !job.boolean("edit.normalFlowVars.showsGUI", true);
            if (!job.text("edit.completeNPCName").empty()) return silent ? 2 : 0;
            for (const Field* r : job.list("edit.rewards"))
                if (!r->text("jobDecl").empty()) return 1;
            return 3;
        };
        for (int n = 0; n < 4; ++n) for (const auto& [name, state] : jobs_.states()) {
            const Field* job = state == JobState::Accepted ? decls_.find("job", name) : nullptr;
            if (!job || rank(*job) != n || (wanted && waitingFor(world, name) == 0) || !firstOf(*job, "edit.acceptedMiniMapTravelEnt")) continue;
            o.job = name, o.personKey = job->text("edit.completeNPCName");
            if (o.personKey.empty())
                for (const Field* c : job->list("edit.completion"))
                    if (o.noteKey.empty() && (c->text("completion") == "JOBCOMPLETE_JUSTDISPLAY" || c->text("completion") == "JOBCOMPLETE_ITEM")) o.noteKey = c->text("triggerMessage");
            // A mark above a way in means that one, as for one that was picked.
            if (const Entity* mark = world.get(o.entity); mark && isOpenCountry(map_)) there(wayOutUnder(world, *mark, true));
            return true;
        }
        return false;
    };
    if (!aside.empty() && here(aside) && !here(newest)) newest = aside;
    if (!newest.empty() && !here(newest)) {
        const Field* about = decls_.find("job", decls_.find("jobnotes", newest)->text("edit.jobDeclReference"));
        const bool after = std::any_of(extras_.lower_bound(kUnwritten), extras_.lower_bound(kUnwrittenEnd), [&](const auto& e) {
            const JobState s = jobs_.state(e.first.substr(std::strlen(kUnwritten)));
            return s == JobState::Accepted || s == JobState::ReadyToTurnIn;
        });
        if (after && about && about->text("edit.jobType") == "JOBTYPE_OPTIONAL_POSTED") aside = newest, newest.clear();
    }
    if (const std::string picked = noteOf(followed()); !picked.empty()) newest = picked;
    // One without a note that the player picked: to where it is, to whom, or out of here.
    else if (const Field* job = silentOf(followed())) {
        o.job = followed();
        for (const Field* c : job->list("edit.completion"))
            if (o.noteKey.empty()) o.noteKey = c->text("triggerMessage");
        const bool ready = jobs_.state(o.job) == JobState::ReadyToTurnIn;
        const char* const marks = ready ? "edit.readyToTurnInMiniMapCompletionEnt" : "edit.acceptedMiniMapTravelEnt";
        const std::string who = job->text("edit.completeNPCName");
        const std::vector<const Field*> ends = job->list("edit.completion");
        // One that only sends to somebody says whom, also while he is elsewhere.
        const bool onlyTalk = !ends.empty() && std::all_of(ends.begin(), ends.end(), [](const Field* c) { return c->text("completion") == "JOBCOMPLETE_JUSTDISPLAY"; });
        if (ready || onlyTalk) o.personKey = who;
        for (const auto& [of, which] : kEasiest)
            if (const Entity* e = !ready && sameName(of, o.job) ? world.find(which) : nullptr; e && e->present() && there(e)) return o;
        const auto here = [&] {
            const Entity* found = nullptr;
            for (const Entity& e : world.entities())
                if (!found && !who.empty() && isFriendly(e) && e.present() && !(e.actor && e.actor->dead) && e.fields.text("npcName") == who) found = &e;
            return found;
        };
        if (onlyTalk && there(here())) return o;
        // What it asks for may lie in here, put there for it, while its mark is out in the open.
        for (const Field* c : ends) {
            const std::string item = !ready && c->text("completion") == "JOBCOMPLETE_ITEM" ? c->text("inventoryDecl") : "";
            if (item.empty() || query().itemCount(item) >= std::max(1, int(clampf(float(c->number("count", 1)), 0, 1e6f)))) continue;
            for (const Entity& e : world.entities())
                if (sameName(e.fields.text("inventoryDecl"), item) && sameName(e.fields.text("requiredJobDecl"), o.job) && canTake(world, e.id) && there(&e)) return o;
        }
        if (firstOf(*job, marks)) {
            if (const Entity* mark = world.get(o.entity)) there(wayOutUnder(world, *mark, true));
            return o;
        }
        // Without a mark he is where the job is from: "jobs/land/town/name" is one of the level "game/land/town".
        const bool again = !ready && isChallenge(*job);
        const bool unmarked = (ready || again) && job->names(marks).empty();
        // But whoever is sent back to him after losing it says better which level that is.
        const std::string back = levelOf(job->text("edit.jobAutoTransitionInfo.failSpawnInfo.mapName"));
        const auto from = [&](const std::string& map) {
            if (!back.empty()) return map == back;
            return lowerName(o.job).compare(0, map.size() + 1, "jobs" + map.substr(std::min<size_t>(4, map.size())) + "/") == 0;
        };
        if (isOpenCountry(map_) && !unmarked) return o;
        const auto to = [&](const Entity* e) {
            if (!there(e)) return false;
            return o.personKey = e->fields.text("npcName"), true;
        };
        // In here it may be somebody: who takes it, or who has what comes after it.
        const bool talk = std::any_of(ends.begin(), ends.end(), [](const Field* c) { return c->text("completion") == "JOBCOMPLETE_JUSTDISPLAY"; });
        // Such a place has a button of its own for beginning again.
        if (again)
            for (const Entity& e : world.entities())
                if (e.present() && sameName(e.fields.text("completionJob"), o.job) && there(&e)) return o;
        if (const Entity* e = ready || talk || again ? here() : nullptr) return to(e), o;
        // One that ends where it was given, such as a challenge.
        if (!ready && job->names(marks) == job->names("edit.readyToTurnInMiniMapCompletionEnt")) {
            const auto after = [&](const Interaction& i) {
                const Field* next = i.job.empty() || jobs_.state(i.job) != JobState::None ? nullptr : decls_.find("job", i.job);
                const std::vector<const Field*> needs = next ? next->list("edit.preconditions") : std::vector<const Field*>();
                return std::any_of(needs.begin(), needs.end(), [&](const Field* p) { return sameName(p->text("jobDecl"), o.job); });
            };
            if (to(person([&](const Interactions& all) { return std::any_of(all.list.begin(), all.list.end(), after); }))) return o;
            if (to(person([&](const Interactions& all) { return std::any_of(all.list.begin(), all.list.end(), [&](const Interaction& i) { return sameName(i.job, o.job); }); }))) return o;
        }
        // One that names nobody may be over with what somebody in here has to offer.
        const auto endsIt = [&](const Interaction& i) {
            const Field* const other = i.job.empty() || sameName(i.job, o.job) || jobs_.state(i.job) == JobState::Completed ? nullptr : decls_.find("job", i.job);
            if (!other || (jobs_.state(i.job) == JobState::None && !jobs_.available(i.job, query()))) return false;
            for (const char* const key : {"edit.acceptRewards", "edit.readyRewards", "edit.rewards"})
                for (const Field* r : other->list(key))
                    if (r->text("reward") == "JOBREWARD_JOBCOMPLETION" && sameName(r->text("jobDecl"), o.job)) return true;
            return false;
        };
        if (!isOpenCountry(map_) && to(person([&](const Interactions& all) { return std::any_of(all.list.begin(), all.list.end(), endsIt); }))) return o;
        if (unmarked && there(wayOut(world, from))) return o;
        // Some places only lead back into the town.
        if (!isOpenCountry(map_) && !there(wayOut(world, isOpenCountry))) there(wayOut(world, [&](const std::string& map) { return map != map_; }));
        return o;
    }
    // One without a note, that the player picked: to whoever it names, or to where he is to be found.
    if (const std::string picked = followed(), who = personOf(picked); !who.empty()) {
        o.job = picked, o.personKey = who;
        for (const Entity& e : world.entities())
            if (isFriendly(e) && e.present() && !(e.actor && e.actor->dead) && e.fields.text("npcName") == who && there(&e)) return o;
        const Field& job = *decls_.find("job", picked);
        if (firstOf(job, "edit.acceptedMiniMapTravelEnt")) return o;
        if (!isOpenCountry(map_) && !job.names("edit.acceptedMiniMapTravelEnt").empty() &&
            (there(wayOut(world, isOpenCountry)) || there(wayOut(world, [&](const std::string& map) { return map != map_; })))) return o;
        o = {};
    }
    if (newest.empty()) {
        if (background(true) || quietly(true)) return o;
        // Else somebody may have a job that the rest of the story waits for.
        std::string next;
        int waiting = -1;
        const Entity* e = nextJob(next, waiting);
        if (waiting <= 0 && background(false)) return o;
        if (e && !e->fields.text("npcName").empty()) return o.job = next, o.personKey = e->fields.text("npcName"), there(e), o;
        // Or it goes on by itself with somebody the player has to come back to, after what is done or under way.
        std::string then;
        const Entity* on = person([&](const Interactions& all) {
            const TalkChoice t = chooseTalk(all, jobs_, query(), heard_);
            const Field* job = t.what == TalkChoice::What::Offer && byApproach(decls_, t.item->job) ? decls_.find("job", t.item->job) : nullptr;
            const std::vector<const Field*> after = job ? job->list("edit.preconditions") : std::vector<const Field*>();
            if (std::none_of(after.begin(), after.end(), [&](const Field* p) { return !p->text("jobDecl").empty(); })) return false;
            return then = lowerName(t.item->job), true;
        });
        if (on && !on->fields.text("npcName").empty()) return o.job = then, o.personKey = on->fields.text("npcName"), there(on), o;
        // Or one of the main story that says nothing of where to go ends when he comes to whoever has the next one.
        for (const auto& [name, state] : jobs_.states()) {
            const Field* job = state == JobState::Accepted ? decls_.find("job", name) : nullptr;
            const std::vector<const Field*> ends = job && job->text("edit.jobType") == "JOBTYPE_REQUIRED" ? job->list("edit.completion") : std::vector<const Field*>();
            if (ends.empty() || !std::all_of(ends.begin(), ends.end(), [](const Field* c) { return c->text("completion") == "JOBCOMPLETE_TRIGGER"; })) continue;
            const Entity* after = person([&, n = name](const Interactions& all) {
                return std::any_of(all.list.begin(), all.list.end(), [&](const Interaction& i) {
                    const Field* next = i.job.empty() || jobs_.state(i.job) != JobState::None ? nullptr : decls_.find("job", i.job);
                    const std::vector<const Field*> needs = next && next->text("edit.jobType") == "JOBTYPE_REQUIRED" ? next->list("edit.preconditions") : std::vector<const Field*>();
                    return std::any_of(needs.begin(), needs.end(), [&](const Field* p) { return sameName(p->text("jobDecl"), n); });
                });
            });
            if (after && !after->fields.text("npcName").empty()) return o.job = name, o.personKey = after->fields.text("npcName"), there(after), o;
        }
        // Or somebody waits for him to come and listen.
        for (const Entity& s : world.entities())
            if (const SceneLogic* scene = isScene(s) ? sceneOf(world.get(s.id)) : nullptr)
                for (const std::string& name : scene->waiting())
                    if (const Entity* who = world.find(name); who && isFriendly(*who) && who->present() && !(who->actor && who->actor->dead) && !who->fields.text("npcName").empty())
                        return o.personKey = who->fields.text("npcName"), there(who), o;
        for (const Entity& s : world.entities())
            for (const EntityLogic* l : {s.active ? s.logic.get() : nullptr, s.active ? s.script.get() : nullptr})
                if (const char* const name = l ? l->waits() : nullptr)
                    if (const Entity* who = world.find(name); who && who->present() && !(who->actor && who->actor->dead)) return o.personKey = who->fields.text("npcName"), there(who), o;
        // Or the main story goes on by itself once he has come to some place: whoever has just arrived in the second town
        // has only been told to go there, and stands at the far end of a corridor.
        for (const auto& [name, state] : jobs_.states()) {
            const Field* job = state == JobState::Accepted ? decls_.find("job", name) : nullptr;
            if (!job || job->text("edit.jobType") != "JOBTYPE_REQUIRED") continue;
            const Entity* at = world.find(placeOf(world, name));
            if (!at || !at->present() || (at->logic && at->logic->idle())) continue;
            for (const Field* c : job->list("edit.completion"))
                if (o.noteKey.empty()) o.noteKey = c->text("triggerMessage");
            return o.job = name, there(at), o;
        }
        // Or he has left somebody who had more to say: back to him, by where the job before that one is handed in.
        if (const auto it = extras_.find(kNextOne); it != extras_.end()) {
            const std::string both(it->second.begin(), it->second.end()), name = both.substr(0, both.find('\n'));
            const Field* const job = jobs_.state(name) == JobState::None ? decls_.find("job", name) : nullptr;
            if (job && name.size() < both.size()) {
                o.job = name, o.personKey = both.substr(name.size() + 1);
                bool found = false;
                for (const Field* p : job->list("edit.preconditions"))
                    if (const Field* const before = found ? nullptr : decls_.find("job", p->text("jobDecl"))) found = firstOf(*before, "edit.readyToTurnInMiniMapCompletionEnt");
                if (!found) firstOf(*job, "edit.readyToTurnInMiniMapCompletionEnt");
                return o;
            }
        }
        if (aside.empty()) return o;
        newest = aside;
    }
    // Who does things out of order may be told last what is no longer needed: a job that is done says where to go with it.
    if (const Field* note = decls_.find("jobnotes", newest)) {
        const std::string name = lowerName(note->text("edit.jobDeclReference"));
        const Field* job = jobs_.state(name) == JobState::ReadyToTurnIn ? decls_.find("job", name) : nullptr;
        const std::vector<std::string> past = job ? job->names("edit.jobNoteInfo.readyJobNotesRemove") : std::vector<std::string>();
        const bool late = std::any_of(past.begin(), past.end(), [&](const std::string& n) { return sameName(n, newest); });
        for (const std::string& n : late ? job->names("edit.jobNoteInfo.readyJobNotes") : std::vector<std::string>())
            if (const auto is = std::find_if(jobs_.notes().begin(), jobs_.notes().end(), [&](const std::string& have) { return sameName(have, n); }); is != jobs_.notes().end()) newest = *is;
    }
    // Nor is what a job says first the news of somebody who has already been told what comes next.
    if (const Field* note = decls_.find("jobnotes", newest)) {
        const std::string name = lowerName(note->text("edit.jobDeclReference"));
        const Field* job = jobs_.state(name) == JobState::Accepted ? decls_.find("job", name) : nullptr;
        const std::vector<std::string> first = job ? job->names("edit.jobNoteInfo.acceptJobNotes") : std::vector<std::string>();
        const std::vector<std::string> last = job ? job->names("edit.jobNoteInfo.readyJobNotes") : std::vector<std::string>();  // not yet
        const auto in = [](const std::vector<std::string>& list, const std::string& n) { return std::any_of(list.begin(), list.end(), [&](const std::string& f) { return sameName(f, n); }); };
        if (in(first, newest))
            for (const std::string& n : jobs_.notes())
                if (const Field* other = in(first, n) || in(last, n) ? nullptr : decls_.find("jobnotes", n); other && sameName(other->text("edit.jobDeclReference"), name)) newest = n;
    }
    o = objectiveOf(world, newest);
    // The last one of all: to what ends the game.
    if (!o.hasPlace)
        for (const Entity& e : world.entities())
            if (e.className == "idTarget_CompleteGame" && e.active) {
                if (const Entity* last = world.find(behind(world, {lowerName(e.name)})); last && last->present()) there(last);
                break;
            }
    // It may be over with another job that somebody has yet to give. Or he gives one that has it for its reward: a sponsor
    // first, then his race.
    const auto leadsTo = [&](const std::string& job, const std::string& other) {
        const Field* first = decls_.find("job", job);
        const std::vector<const Field*> rewards = first ? first->list("edit.rewards") : std::vector<const Field*>();
        return std::any_of(rewards.begin(), rewards.end(), [&](const Field* r) { return r->text("reward") == "JOBREWARD_JOBACCEPT" && sameName(r->text("jobDecl"), other); });
    };
    if (const Field* job = o.hasPlace ? nullptr : decls_.find("job", o.job))
        for (const Field* c : job->list("edit.completion")) {
            const std::string other = c->text("jobDecl");
            if (o.hasPlace || other.empty() || (jobs_.state(other) != JobState::None && jobs_.state(other) != JobState::Failed)) continue;  // a lost one is to be had again
            there(person([&](const Interactions& all) {
                const TalkChoice t = chooseTalk(all, jobs_, query(), heard_);
                return t.what == TalkChoice::What::Offer && (sameName(t.item->job, other) || leadsTo(t.item->job, other));
            }));
            // Until it can be had there may be others to do first.
            std::string before;
            int waiting = -1;
            if (!o.hasPlace && !jobs_.available(other, query()) && waitingFor(world, other) >= 0)
                if (const Entity* giver = nextJob(before, waiting); giver && waiting > waitingFor(world, other)) there(giver);
            // Or will give it, once he has seen what the player brings.
            const Field* next = o.hasPlace ? nullptr : decls_.find("job", other);
            const std::string who = next ? next->text("edit.completeNPCName") : "";
            for (const Entity& e : world.entities())
                if (!o.hasPlace && !who.empty() && isFriendly(e) && e.present() && !(e.actor && e.actor->dead) && e.fields.text("npcName") == who) there(&e);
        }
    const auto raceFor = [&](const std::string& circuit, const std::string& job) {
        const Field* c = decls_.find("racecircuit", circuit);
        for (const std::string& race : c ? c->names("edit.circuitRaces") : std::vector<std::string>())
            if (const Field* d = decls_.find("race", race))
                for (const Field* r : d->list("edit.raceRewards"))
                    if (r->text("prizeType") == "RACE_PRIZE_READYTOTURNIN_JOB" && sameName(r->text("jobDecl"), job)) return true;
        return false;
    };
    // Or part of it is done, and somebody here waits to hear of that. What it takes are the jobs that it names, and those
    // under way that such a job comes from.
    std::vector<std::string> needed(1, o.job);
    for (size_t i = 0; i < needed.size() && needed.size() < 32 && !o.hasPlace; ++i) {
        const std::string job = needed[i];
        const auto need = [&](const std::string& name) {
            if (!name.empty() && std::none_of(needed.begin(), needed.end(), [&](const std::string& n) { return sameName(n, name); })) needed.push_back(name);
        };
        if (i > 0 && jobs_.state(job) == JobState::ReadyToTurnIn)
            there(person([&](const Interactions& all) { return std::any_of(all.list.begin(), all.list.end(), [&](const Interaction& t) { return sameName(t.job, job) && !t.elsewhere; }); }));
        // A race does it, and somebody here has that one.
        if (i > 0 && !o.hasPlace && jobs_.state(job) == JobState::Accepted)
            there(person([&](const Interactions& all) { return std::any_of(all.list.begin(), all.list.end(), [&](const Interaction& t) { return std::any_of(t.circuits.begin(), t.circuits.end(), [&](const std::string& c) { return raceFor(c, job); }); }); }));
        if (const Field* d = decls_.find("job", job))
            for (const Field* c : d->list("edit.completion")) need(c->text("jobDecl"));
        for (const auto& [name, state] : jobs_.states())
            if ((state == JobState::Accepted || state == JobState::ReadyToTurnIn) && leadsTo(name, job)) need(name);
    }
    // Or with one that is ready, and somebody closes that as soon as the player comes to him.
    if (const Field* job = o.hasPlace ? nullptr : decls_.find("job", o.job))
        for (const Field* c : job->list("edit.completion")) {
            const std::string other = c->text("jobDecl");
            if (o.hasPlace || other.empty() || jobs_.state(other) != JobState::ReadyToTurnIn) continue;
            there(person([&](const Interactions& all) {
                const TalkChoice t = chooseTalk(all, jobs_, query(), heard_);
                const Field* closes = t.what == TalkChoice::What::Offer && byApproach(decls_, t.item->job) ? decls_.find("job", t.item->job) : nullptr;
                const std::vector<const Field*> rewards = closes ? closes->list("edit.rewards") : std::vector<const Field*>();
                return std::any_of(rewards.begin(), rewards.end(), [&](const Field* r) { return r->text("reward") == "JOBREWARD_JOBCOMPLETION" && sameName(r->text("jobDecl"), other); });
            }));
        }
    if (!o.hasPlace) o = objectiveOf(world, newest, true);
    // It may wait for another job that is under way: then the way is that one's.
    const std::vector<std::string>& notes = jobs_.notes();
    for (auto n = notes.rbegin(); n != notes.rend() && !o.hasPlace; ++n)
        if (*n != newest)
            if (const Objective other = objectiveOf(world, *n); other.hasPlace && jobs_.state(other.job) == JobState::Accepted) o.hasPlace = true, o.place = other.place, o.entity = other.entity;
    // Or for a small one without a note, that only sends the player to somebody. It may be ready at once.
    for (const auto& [name, state] : jobs_.states()) {
        if (o.hasPlace || (state != JobState::Accepted && state != JobState::ReadyToTurnIn)) continue;
        const Field* job = decls_.find("job", name);
        if (job && job->text("edit.jobType") == "JOBTYPE_DATAMANAGEMENT" && !job->text("edit.completeNPCName").empty()) firstOf(*job, "edit.acceptedMiniMapTravelEnt");
    }
    // Or what it is about lies outside.
    if (const Field* job = o.hasPlace || jobs_.state(o.job) != JobState::Accepted ? nullptr : decls_.find("job", o.job)) {
        const std::vector<std::string> marks = job->names("edit.acceptedMiniMapTravelEnt");
        if (!marks.empty() && std::none_of(marks.begin(), marks.end(), [&](const std::string& m) { return world.find(m) != nullptr; })) there(wayOut(world, isOpenCountry));
    }
    // Or it takes another job first, and somebody here has that.
    std::string next;
    int waiting = -1;
    if (!o.hasPlace && !quietly(false)) there(nextJob(next, waiting));
    return o;
}

void Story::upAgain(float to) const {
    for (auto it = barred_.begin(); it != barred_.end();) {
        const bool over = it->second.door == kNoEntity && to > it->second.at.z + kUpAgain;
        if (over) wayOut_ = kNoEntity;  // that was only for as long
        it = over ? barred_.erase(it) : std::next(it);
    }
}

bool Story::isBarred(World& world, EntityId exit) const {
    const auto it = barred_.find(exit);
    if (it == barred_.end() || it->second.door == kNoEntity) return it != barred_.end();
    const Entity* const door = world.get(it->second.door);
    if (!door || !door->present()) return false;
    if (const DoorLogic* const d = dynamic_cast<const DoorLogic*>(door->logic.get())) return d->locked() && d->state() == DoorLogic::State::Closed;
    return lengthSq(door->origin - it->second.at) < 1;
}

// The way out to a map for which `is` holds.
const Entity* Story::wayOut(World& world, const std::function<bool(const std::string& map)>& is) const {
    // Whoever has a garage in town goes there, and leaves with his vehicle.
    // There are a handful among more than a thousand things: those are picked out once, not for each of the eight rounds below.
    std::vector<const Entity*> ways;
    for (const Entity& e : world.entities())
        if (transitionAvailable(world, e)) ways.push_back(&e);
    for (const Entity* const way : ways)
        for (const std::string& t : way->targets)
            if (const Entity* to = world.find(t); to && to->className == "idTownGarageCamera" && is(levelOf(to->fields.text("wastelandExitMap")))) return way;
    // Between the sign and the way there may be a test or two, such as whether the player has his vehicle here.
    // Of several, the nearest; but whoever is on the way to one is not sent back for another that is not much nearer.
    const Entity* player = world.get(world.player());
    if (player) upAgain(player->origin.z);
    // If all of them are, it is the nearest as before.
    for (const bool all : {false, true}) for (int between = 0; between < 4; ++between) {
        const Entity* best = nullptr;
        float least = 1e30f;
        for (const Entity* const way : ways) {
            const Entity& e = *way;
            if (!all && isBarred(world, e.id)) continue;
            std::set<std::string> next(e.targets.begin(), e.targets.end());
            for (int i = 0; i < between; ++i) {
                std::set<std::string> further;
                for (const std::string& t : next)
                    if (const Entity* to = world.find(t)) further.insert(to->targets.begin(), to->targets.end());
                next = std::move(further);
            }
            if (std::none_of(next.begin(), next.end(), [&](const std::string& t) {
                    const Entity* to = world.find(t);
                    return to && to->className == "idTarget_LevelTransition" && is(levelOf(to->fields.text("mapName")));
                }))
                continue;
            // Many floors up is a long way, and it may be shut behind him.
            const Vec3 d = player ? e.origin - player->origin : Vec3{};
            const float far = (std::hypot(d.x, d.y) + 3 * std::fabs(d.z)) * (e.id == wayOut_ ? 0.5f : 1);
            if (far < least) least = far, best = &e;
        }
        if (best) return wayOut_ = best->id, best;
    }
    return nullptr;
}

// Who goes ahead as long as this is the newest note, and waits for the player.
const std::vector<std::pair<const char*, const char*>> kGuides = {{"jobnote/wl1/wspr/prison/3_help", "ai_settlers_wellspring_marshall"}};
// What a note says is to be used, without a place that names it. Of several the first that can be used just now. With a
// star, whatever begins so: what is spawned gets a number.
const std::vector<std::pair<const char*, const char*>> kToUse = {
    {"jobnote/wl2/power/3_switch", "game_func_mover_3"},
    {"jobnote/wl2/mutant/4_detonator", "game_prop_useable_explosive_plunger_1"},
    {"jobnote/wl2/distil/4_fill1", "game_prop_inventory_jobitems_full_bottle_*"},
    {"jobnote/wl2/distil/4_fill1", "game_distil_switch"},
    {"jobnote/wl2/distil/4_fill1", "game_bottle_holder"},
    {"jobnote/wl2/distil/4_fill1", "game_prop_inventory_jobitems_empty_bottle_4"},
    {"jobnote/wl2/distil/4_fill1", "game_prop_inventory_jobitems_empty_bottle_3"},
    {"jobnote/wl2/distil/5_fill2", "game_prop_inventory_jobitems_full_bottle_*"},
    {"jobnote/wl2/distil/5_fill2", "game_distil_switch"},
    {"jobnote/wl2/distil/5_fill2", "game_bottle_holder"},
    {"jobnote/wl2/distil/5_fill2", "game_prop_inventory_jobitems_empty_bottle_4"},
    {"jobnote/wl2/distil/5_fill2", "game_prop_inventory_jobitems_empty_bottle_3"},
    {"jobnote/wl2/posted/distil/3_take", "game_prop_inventory_jobitems_empty_bottle_6"},
    {"jobnote/wl2/posted/distil/3_take", "game_prop_inventory_jobitems_empty_bottle_7"},
    {"jobnote/wl2/posted/distil/4_use1", "game_prop_inventory_jobitems_full_bottle_*"},
    {"jobnote/wl2/posted/distil/4_use1", "game_distil_switch"},
    {"jobnote/wl2/posted/distil/4_use1", "game_bottle_holder"},
    {"jobnote/wl2/posted/distil/4_use1", "game_prop_inventory_jobitems_empty_bottle_6"},
    {"jobnote/wl2/posted/distil/4_use1", "game_prop_inventory_jobitems_empty_bottle_7"},
    {"jobnote/wl2/posted/distil/5_use2", "game_prop_inventory_jobitems_full_bottle_*"},
    {"jobnote/wl2/posted/distil/5_use2", "game_distil_switch"},
    {"jobnote/wl2/posted/distil/5_use2", "game_bottle_holder"},
    {"jobnote/wl2/posted/distil/5_use2", "game_prop_inventory_jobitems_empty_bottle_6"},
    {"jobnote/wl2/posted/distil/5_use2", "game_prop_inventory_jobitems_empty_bottle_7"},
};
// And what stands where the thing is to be done that a note without a place of its own is about.
const std::vector<std::pair<const char*, const char*>> kWhere = {
    {"jobnote/wl2/distil/5_fill2", "game_target_jobs_givenote_usestil_2"},
    // The stairs that one came by have fallen in: out over the streets.
    {"jobnote/wl1/wspr/rdata/r_return", "volume_showgui_leveltransition_dc_streets"},
};
// Who has to fall before the guide goes on. The same one until he does, or until that has taken so long that there may be
// no way to him: then for a while on as if nobody were there.
const Entity* Story::foeAt(World& world, const Entity& guide) {
    constexpr float kFight = 2000, kFightHigh = 600;
    constexpr uint64_t kAfterHim = 120 * kTicksPerSecond, kLeaveHim = 60 * kTicksPerSecond;
    const auto fights = [&](const Entity* e) {
        if (!e || !e->present() || !e->actor || e->actor->kind != ActorKind::Ai || e->actor->dead || e->actor->enemy == kNoEntity) return false;
        const Vec3 d = e->origin - guide.origin;
        return (e->actor->enemy == guide.id || e->actor->enemy == world.player()) && std::hypot(d.x, d.y) < kFight && std::fabs(d.z) < kFightHigh;
    };
    const uint64_t now = world.tick();
    if (const Entity* e = world.get(foeAt_); fights(e)) {
        if (now - foeSince_ < kAfterHim) return e;
        if (now - foeSince_ < kAfterHim + kLeaveHim) return nullptr;
    }
    const Entity *best = nullptr, *player = world.get(world.player());
    for (const Entity& e : world.entities())
        if (player && fights(&e) && (!best || length(e.origin - player->origin) < length(best->origin - player->origin))) best = &e;
    foeAt_ = best ? best->id : kNoEntity, foeSince_ = now;
    return best;
}

constexpr float kWithGuide = 110, kGuideWent = 150, kLeftGuide = 1000;
constexpr float kBesideMark = 600, kChargesBeside = 500;

Objective Story::objectiveOf(World& world, const std::string& newest, bool outside) {
    Objective o;
    const auto there = [&](const Entity* e) { return placeIs(world, e, o); };
    const auto firstOf = [&](const Field& job, const char* key) {
        for (const std::string& name : job.names(key))
            if (const Entity* e = world.find(name); e && e->present() && there(e)) return true;
        return false;
    };
    // Whoever has something to say for which `is` holds.
    const auto person = [&](const auto& is) -> const Entity* {
        for (const Entity& e : world.entities()) {
            if ((e.className != "idAI2" && e.className != "idAnimated_AnimWeb") || !e.present() || (e.actor && e.actor->dead)) continue;
            const std::string talks = e.fields.text("aiEditable.interactions.playerInteraction");
            if (!talks.empty() && is(interactions(talks, e.fields.text("npcName")))) return &e;
        }
        return nullptr;
    };
    o.noteKey = jobs_.noteText(newest);
    const Field* note = decls_.find("jobnotes", newest);
    if (!note) return o;
    o.job = lowerName(note->text("edit.jobDeclReference"));
    // A mere mark may have something beside it that is to be used and brings another note of the job: then that.
    const auto beside = [&] {
        const Entity* const mark = world.get(o.entity);
        if (!mark || mark->className != "idEntity") return;
        std::set<std::string> givers;
        for (const Entity& g : world.entities())
            if (g.className == "idTarget_GiveJobNote" && g.active && !sameName(g.fields.text("jobNote"), newest))
                if (const Field* n = decls_.find("jobnotes", g.fields.text("jobNote")); n && sameName(n->text("edit.jobDeclReference"), o.job)) givers.insert(lowerName(g.name));
        const Entity* best = nullptr;
        float least = kBesideMark;
        for (const Entity& e : world.entities())
            if (const float far = length(e.origin - mark->origin); far < least && e.present() && std::any_of(e.targets.begin(), e.targets.end(), [&](const std::string& t) { return givers.count(lowerName(t)) != 0; }) && world.promptOf(e)) best = &e, least = far;
        // Or it hangs above a way out.
        there(best ? best : wayOutUnder(world, *mark));
    };
    const auto called = [&](const std::string& what) -> const Entity* {
        if (what.back() != '*') return world.find(what);
        for (const Entity& e : world.entities())
            if (e.present() && lowerName(e.name).compare(0, what.size() - 1, what, 0, what.size() - 1) == 0) return &e;
        return nullptr;
    };
    for (const auto& [of, what] : kToUse)
        if (const Entity* e = sameName(of, newest) ? called(what) : nullptr; e && e->present() && (world.promptOf(*e) || !e->fields.text("inventoryDecl").empty()) && there(e)) return o;
    for (const auto& [of, who] : kGuides) {
        const Entity *e = sameName(of, newest) ? world.find(who) : nullptr, *p = world.get(world.player());
        if (!e || !p || !e->present() || !e->actor || e->actor->dead) continue;
        // Once with him, what comes next, until he goes on.
        // But whoever has been driven off, by a fight for one, has to come back to him; should that be of no use, he gets
        // further the next time.
        const float far = length(e->origin - p->origin);
        if (metGuide_ && length(*metGuide_ - e->origin) >= kGuideWent) metGuide_.reset(), leftGuide_ = 0;
        if (far < kWithGuide) metGuide_ = e->origin;
        else if (metGuide_ && far > kLeftGuide * float(1 << std::min(leftGuide_, 4))) metGuide_.reset(), ++leftGuide_;
        if (!metGuide_ && there(e)) return o;
        // As long as somebody fights him or the player there he does not go on: then to them.
        if (there(foeAt(world, *e))) return o;
    }
    if (there(world.find(note->text("edit.waypointEntOverride")))) return beside(), o;
    const Field* job = decls_.find("job", o.job);
    if (!job) return o;
    const bool ready = jobs_.state(o.job) == JobState::ReadyToTurnIn;
    for (const auto& [of, where] : kWhere)
        if (const Entity* e = sameName(of, newest) ? world.find(where) : nullptr; e && e->present()) {
            // Unless he has come in again by the front door, and has that behind him: from there, too, nothing leads to the other.
            const Entity *front = e->className == "idVolume_ShowGui_Leveltransition" ? wayOut(world, isOpenCountry) : nullptr, *p = world.get(world.player());
            if (front && p && length(front->origin - p->origin) < length(e->origin - p->origin) && there(front)) return o;
            if (there(e)) return o;
        }
    if (firstOf(*job, ready ? "edit.readyToTurnInMiniMapCompletionEnt" : "edit.acceptedMiniMapTravelEnt")) return beside(), o;

    const std::set<std::string> maps = mapsOf(*job);  // it is about these
    // Ways out, by where they go.
    const auto wayOut = [&](const std::function<bool(const std::string&)>& is) { return there(this->wayOut(world, is)); };
    if (ready) {
        // Some jobs send the player on to somebody else before they are over.
        if (const std::string next = job->boolean("edit.doesFakeJob") ? job->text("edit.fakeJobCompleteNPC") : ""; !next.empty())
            for (const Entity& e : world.entities())
                if (isFriendly(e) && e.present() && e.fields.text("npcName") == next && there(&e)) return o;
        // Whoever takes it, here or outside.
        if (!there(person([&](const Interactions& all) {
                return std::any_of(all.list.begin(), all.list.end(), [&](const Interaction& i) { return i.job == o.job && !i.elsewhere; });
            }))) {
            // Or the one it names, though he has no lines of his own for it.
            const std::string who = job->text("edit.completeNPCName");
            for (const Entity& e : world.entities())
                if (!who.empty() && isFriendly(e) && e.present() && e.fields.text("npcName") == who) return there(&e), o;
            // A mission below a town leads back into the town: by what the job names, or else by any way there is.
            if (!wayOut(isOpenCountry) && !wayOut([&](const std::string& map) { return map != map_ && maps.count(map) != 0; })) wayOut([&](const std::string& map) { return map != map_; });
        }
        return o;
    }
    // A smaller job that came with it.
    for (const Field* r : job->list("edit.acceptRewards")) {
        const std::string part = r->text("reward") == "JOBREWARD_JOBACCEPT" ? r->text("jobDecl") : "";
        const JobState now = part.empty() ? JobState::None : jobs_.state(part);
        // Such a job may be ready at once, when all it takes is to bring something.
        const Field* other = now == JobState::Accepted || now == JobState::ReadyToTurnIn ? decls_.find("job", part) : nullptr;
        if (other && ((now == JobState::ReadyToTurnIn && firstOf(*other, "edit.readyToTurnInMiniMapCompletionEnt")) || firstOf(*other, "edit.acceptedMiniMapTravelEnt"))) return o;
    }
    const bool here = maps.count(map_) != 0;
    // In the level that it is all about: where it goes on, if one note comes after the other there.
    if (here)
        if (const Entity* e = world.find(placeAfter(world, newest)); e && e->present() && there(e)) {
            // The script may set that off once the charges beside it are laid.
            if (const Entity* p = world.get(world.player()); p && e->className == "idTrigger")
                if (const Entity* c = nextForCharges(world, p->origin); c && length(c->origin - e->origin) < kChargesBeside) there(c);
            return o;
        }
    // What it asks for, where that lies in this level.
    const PlayerQuery player = query();
    bool byTrigger = false, wants = false;
    for (const Field* c : job->list("edit.completion")) {
        const std::string item = c->text("completion") == "JOBCOMPLETE_ITEM" ? c->text("inventoryDecl") : "";
        byTrigger |= c->text("completion") == "JOBCOMPLETE_TRIGGER";
        if (item.empty() || player.itemCount(item) >= std::max(1, int(clampf(float(c->number("count", 1)), 0, 1e6f)))) continue;
        wants = true;
        for (const Entity& e : world.entities())
            if (e.present() && sameName(e.fields.text("inventoryDecl"), item) && there(&e)) return o;
        // Behind a lid it only shows once that is opened.
        if (here)
            for (const Entity& e : world.entities())
                if (e.active && e.hidden && sameName(e.fields.text("inventoryDecl"), item) && there(&e)) return o;
    }
    // It lies further on in a place of several levels, of which the job only names the first.
    if (here && wants && wayOut([&](const std::string& map) { return map != map_ && sameButNumber(map, map_); })) return o;
    if (const Entity* e = byTrigger ? world.find(placeOf(world, o.job)) : nullptr; e && e->present() && !(e->logic && e->logic->idle()) && there(e)) return o;
    // Something to blow up here.
    if (const Entity* p = world.get(world.player()); byTrigger && here && p && there(nextForCharges(world, p->origin))) return o;
    // Somebody lets the player choose something for it.
    if (there(person([&](const Interactions& all) {
            return std::any_of(all.list.begin(), all.list.end(), [&](const Interaction& i) { return i.outfitJob == o.job; });
        }))) return o;
    // Or sells what it takes, and if that is for certificates that the player has not won, somebody has races. The first
    // note still sends the player to the seller, who tells about them.
    const std::vector<std::string> first = job->names("edit.jobNoteInfo.acceptJobNotes");
    const bool fresh = std::any_of(first.begin(), first.end(), [&](const std::string& n) { return sameName(n, newest); });
    for (const Field* c : job->list("edit.completion")) {
        const std::string item = c->text("completion") == "JOBCOMPLETE_ITEM" ? c->text("inventoryDecl") : "";
        if (item.empty() || player.itemCount(item) > 0) continue;
        for (const Entity& e : world.entities()) {
            if (!e.present() || !isFriendly(e)) continue;
            for (const Field* list : e.fields.list("aiEditable.interactions.conditionalMerchantInventory"))
                for (const std::string& ware : list->names("merchantInventoryList")) {
                    const Field* w = decls_.find("vehicleupgrade", ware);
                    if (!w || !brings(*w, item)) continue;
                    if (!fresh && player.itemCount("inventory/currency/race_certificates") < int(clampf(float(w->number("edit.price")), 0, 1e6f)) && there(person([](const Interactions& all) {
                            return std::any_of(all.list.begin(), all.list.end(), [](const Interaction& i) { return !i.circuits.empty(); });
                        }))) return o;
                    there(&e);
                    return o;
                }
        }
    }
    // Where the note is given that takes the place of this one: whoever comes there has done what this one says.
    if (maps.count(map_))
        for (const Entity& giver : world.entities()) {
            const Field* next = giver.className == "idTarget_GiveJobNote" && giver.active ? decls_.find("jobnotes", giver.fields.text("jobNote")) : nullptr;
            if (!next || !sameName(next->text("edit.removeNote"), newest)) continue;
            for (const Entity& e : world.entities())
                if (e.present() && (e.clip || !e.fields.text("inventoryDecl").empty()) && std::any_of(e.targets.begin(), e.targets.end(), [&](const std::string& t) { return sameName(t, giver.name); }) && there(&e)) return o;
            return there(&giver), o;
        }
    // Not out of a level that has not brought yet what it is there for, whoever sent the player.
    for (const auto& [name, state] : jobs_.states())
        if (const Field* under = state == JobState::Accepted ? decls_.find("job", name) : nullptr; under && mapsOf(*under).count(map_)) return o;
    // The level it is about, unless this is the one.
    if (!here) wayOut([&](const std::string& map) { return maps.count(map) != 0; });
    // Or it names a place that is not here: then outside, unless something here is to come first. A level that it is about says itself what to do.
    if (const std::vector<std::string> to = job->names("edit.acceptedMiniMapTravelEnt"); outside && !here && !o.hasPlace && !isOpenCountry(map_) && !to.empty() && std::none_of(to.begin(), to.end(), [&](const std::string& n) { return world.find(n); }) && !wayOut(isOpenCountry)) wayOut([&](const std::string& map) { return map != map_; });  // some only lead back into a town
    return o;
}

// ---- Saving.

namespace {

constexpr uint16_t kStoryVersion = 1;

void infoState(StateIo& io, SaveInfo& info, bool& newer) {
    uint16_t version = kStoryVersion;
    io.io(version);
    if (version != kStoryVersion) io.fail();
    if (version > kStoryVersion) newer = true;
    io.io(info.map), io.io(info.jobKey), io.io(info.playSeconds), io.io(info.savedAt);
}

}  // namespace

namespace {
std::atomic<int> thisBuild{0};
}

void Story::setBuild(int build) { thisBuild = build > 1 ? build : 0; }  // 1: without a history of its own, see apple/version.cmake
int Story::build() { return thisBuild; }

void Story::state(StateIo& io) {
    if (!io.reading()) {
        StateIo own;
        int is = thisBuild;
        own.io(is);
        if (is > 0) extras_[kBuild] = std::move(own.bytes());
        else extras_.erase(kBuild);
    }
    io.io(spot_), io.io(playSeconds_);
    const auto number = [&](int& n) { io.io(n); };
    const auto bytes = [&](std::vector<uint8_t>& b) { io.io(b); };
    io.map(items_, number), io.map(gameState_, number);
    io.io(layers_), io.io(heard_), io.io(factions_);
    std::map<std::string, JobState> jobs = jobs_.states();
    std::vector<std::string> notes = jobs_.notes();
    io.map(jobs, [&](JobState& s) { io.enumeration(s, JobState::Failed); });
    io.io(notes);
    if (io.reading() && !io.failed()) jobs_.restore(std::move(jobs), std::move(notes));
    io.map(levels_, bytes), io.map(extras_, bytes);
    io.io(resume_);
}

SaveInfo Story::info(int64_t now) {
    SaveInfo info;
    info.map = map_, info.playSeconds = playSeconds_, info.savedAt = now;
    for (const auto& [job, s] : jobs_.states())
        if (s == JobState::Accepted || s == JobState::ReadyToTurnIn)
            if (const std::string name = jobs_.jobName(job); !name.empty()) info.jobKey = name;
    return info;
}

std::vector<uint8_t> Story::save(const World& world, int64_t now) {
    if (settled()) {
        const auto was = std::make_tuple(map_, spot_, layers_, extras_.at(kVisit));
        layers_ = world.nextLayers();
        for (const std::string& l : visit_->layers) layers_.erase(l);
        map_ = visit_->home.map, spot_ = visit_->home.spot;
        extras_.erase(kVisit);
        std::vector<uint8_t> bytes = save(now);
        std::tie(map_, spot_, layers_, extras_[kVisit]) = was;
        return bytes;
    }
    SaveInfo head = info(now);
    StateIo io;
    bool newer = false;
    infoState(io, head, newer);
    resume_ = world.saveState();
    // Layers of the level now, should its saved state not fit any more.
    const std::set<std::string> layers = layers_;
    if (!trip_) layers_ = world.nextLayers();
    keepTrip();
    state(io);
    layers_ = layers;
    resume_.clear();
    return std::move(io.bytes());
}

std::vector<uint8_t> Story::save(int64_t now) {
    SaveInfo head = info(now);
    StateIo io;
    bool newer = false;
    infoState(io, head, newer);
    keepTrip();
    state(io);
    return std::move(io.bytes());
}

std::vector<uint8_t> Story::enter(int64_t now, bool* fresh) {
    std::vector<Entrance> all = entrances();
    const bool is = !visit_ && (all.empty() || all[0].map != map_);
    if (fresh) *fresh = is;
    if (is) {
        all.insert(all.begin(), {map_, playSeconds_, now});
        if (all.size() > kEntrances) all.resize(kEntrances);
        StateIo io;
        for (Entrance& e : all) io.io(e.map), io.io(e.playSeconds), io.io(e.savedAt);
        extras_[kEntered] = std::move(io.bytes());
    }
    return save(now);
}

std::vector<Entrance> Story::entrances() const {
    std::vector<Entrance> all;
    const auto it = extras_.find(kEntered);
    if (it == extras_.end()) return all;
    StateIo io(it->second);
    while (io.left() && all.size() < kEntrances) {
        Entrance e;
        io.io(e.map), io.io(e.playSeconds), io.io(e.savedAt);
        if (io.failed()) break;
        all.push_back(std::move(e));
    }
    return all;
}

void Story::forgetEntrances() { extras_.erase(kEntered); }

std::vector<Entrance> Story::readEntrances(const std::vector<uint8_t>& bytes, bool* over, int* build) {
    if (over) *over = false;
    if (build) *build = 0;
    StateIo io(bytes);
    SaveInfo info;
    bool newer = false;
    infoState(io, info, newer);
    if (io.failed()) return {};
    DeclLibrary none;
    Story story(none);
    story.state(io);
    if (io.failed()) return {};
    if (over) *over = story.jobs_.state(kLastJob) == JobState::Completed;
    if (const auto it = story.extras_.find(kBuild); build && it != story.extras_.end()) {
        StateIo own(it->second);
        int is = 0;
        own.io(is);
        if (!own.failed() && is > 0) *build = is;
    }
    return story.entrances();
}

bool Story::load(const std::vector<uint8_t>& bytes, std::string& error) {
    StateIo io(bytes);
    SaveInfo info;
    bool newer = false;
    infoState(io, info, newer);
    if (newer) return error = kNewerSave, false;
    Story fresh(decls_);
    if (!io.failed()) fresh.state(io);
    if (io.failed() || io.left() || info.map.empty()) return error = "the save is damaged or from another version of the app", false;
    jobs_.restore(fresh.jobs_.states(), fresh.jobs_.notes());
    map_ = std::move(info.map), spot_ = std::move(fresh.spot_);
    next_.reset();
    items_ = std::move(fresh.items_), gameState_ = std::move(fresh.gameState_);
    layers_ = std::move(fresh.layers_), heard_ = std::move(fresh.heard_), factions_ = std::move(fresh.factions_);
    levels_ = std::move(fresh.levels_), extras_ = std::move(fresh.extras_), resume_ = std::move(fresh.resume_);
    playSeconds_ = fresh.playSeconds_;
    readNotices();
    readTrip();
    visit_.reset(), visitNext_.reset(), settled_ = false;
    if (const auto it = extras_.find(kVisit); it != extras_.end()) {
        StateIo own(it->second);
        Visit v;
        own.io(v.home.map), own.io(v.home.spot), own.io(v.layers);
        if (!own.failed() && !v.home.map.empty()) visit_ = std::move(v);
    }
    return true;
}

bool Story::readInfo(const std::vector<uint8_t>& bytes, SaveInfo& out, std::string& error) {
    StateIo io(bytes);
    SaveInfo info;
    bool newer = false;
    infoState(io, info, newer);
    if (newer) return error = kNewerSave, false;
    if (io.failed()) return error = "the save is damaged or from another version of the app", false;
    out = std::move(info);
    return true;
}

// ---- Entities.

bool isFriendly(const Entity& e) {
    if (e.className != "idAI2" && e.className != "idAnimated_AnimWeb") return false;
    if (!e.fields.text("aiEditable.interactions.playerInteraction").empty()) return true;
    // Some settlers fight; those have a combat behaviour.
    const std::string behaviour = e.fields.text("aiEditable.behaviors.decl");
    return e.className == "idAnimated_AnimWeb" ? lowerName(e.fields.text("renderModelInfo.model")).compare(0, 9, "settlers/") == 0
                                               : behaviour.compare(0, 19, "behaviors/settlers/") == 0 && behaviour.find("combat") == std::string::npos;
}

std::set<std::string> mapsBehind(World& world, const Entity& exit) {
    std::set<std::string> maps, seen, next(exit.targets.begin(), exit.targets.end());
    for (int step = 0; step < 4 && !next.empty(); ++step) {
        std::set<std::string> further;
        for (const std::string& t : next) {
            const Entity* to = seen.insert(t).second ? world.find(t) : nullptr;
            if (!to) continue;
            const std::string map = to->className == "idTownGarageCamera" ? to->fields.text("wastelandExitMap") : to->className == "idTarget_LevelTransition" ? to->fields.text("mapName") : "";
            if (!map.empty()) maps.insert(levelOf(map));
            further.insert(to->targets.begin(), to->targets.end());
        }
        next = std::move(further);
    }
    return maps;
}

EntityId transitionAt(World& world, Vec3 feet, float yaw, std::string* promptKey) {
    const Aabb body{feet + Vec3{-16, -16, 0}, feet + Vec3{16, 16, 88}};
    for (const Entity& e : world.entities()) {
        if (!e.clip || !transitionAvailable(world, e)) continue;
        if (!e.clipBounds.overlaps(body) || !e.clip->touches(e.origin, e.axis, body)) continue;
        // Workshops and the like only open a screen of their own, which there is none of here. Offering them would keep
        // the player from the vehicle that stands in one.
        if (!e.targets.empty() && std::all_of(e.targets.begin(), e.targets.end(), [&](const std::string& t) {
                const Entity* to = world.find(t);
                return to && to->className == "idTarget_ShowGui";
            }))
            continue;
        // One with something to face wants the player to look that way, within 60 degrees (guess).
        if (const Entity* to = world.find(e.fields.text("facingTarget"))) {
            const Vec3 d{to->origin.x - feet.x, to->origin.y - feet.y, 0};
            // What is overhead, a hatch at the end of a ladder, has no such way.
            const bool overhead = to->origin.z > feet.z + 70 && length(d) < 48;
            if (length(d) > 1 && !overhead && dot(normalize(d), Vec3{std::cos(yaw), std::sin(yaw), 0}) < 0.5f) continue;
        }
        if (promptKey) *promptKey = e.fields.text("guiSpecifics.guiString2");
        return e.id;
    }
    return kNoEntity;
}

}  // namespace rage::game
