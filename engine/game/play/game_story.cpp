// The part of Game that belongs to the campaign: settlers, ways out, the vehicle, where to go, and what is kept
// from one visit of a level to the next.
#include <sstream>

#include "engine/game/opening/opening_classes.h"
#include "engine/game/play/deeds.h"
#include "engine/game/play/part.h"
#include "engine/game/play/way_out.h"
#include "engine/game/town/goods.h"
#include "engine/game/town/town_part.h"
#include "engine/game/world/entities.h"

namespace rage::game {
namespace {

constexpr int kBehindAgain = 40;       // times the way is looked for until it is asked again what opens from the other side
constexpr float kShotFrom = 1500;  // so near somebody can be hit whom no way leads to
constexpr float kDeepSlide = 200, kDeepest = 1500, kChuteWide = 80;  // of a chute. Guess

// The level alone, without what stands about in it.
class GroundQuery : public SolidQuery {
public:
    explicit GroundQuery(const SolidWorld& world) : a_(world.solid()), b_(world.clip(Mover::Player)) {}
    bool deepest(const Capsule& c, Vec3 feet, float tolerance, Contact& out) const override {
        Contact other;
        const bool one = a_.deepest(c, feet, tolerance, out), two = b_.deepest(c, feet, tolerance, other);
        if (two && (!one || other.depth > out.depth)) out = other;
        return one || two;
    }
    bool support(const Capsule& c, Vec3 feet, float reach, float minZ) const override { return a_.support(c, feet, reach, minZ) || b_.support(c, feet, reach, minZ); }

private:
    BvhQuery a_, b_;
};

constexpr int kBarSeen = 8;  // looks, half a second each: that long the player stands before what does not open
constexpr float kBarAway = 400;
constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr float kTakeReach = 120;         // of the use button, for things on tables
constexpr float kDoorReach = 110;
constexpr float kClutter = 50;            // what stands around on a counter does not matter
constexpr float kSeesMark = 500, kBesideMark = 350;  // from the mark of a goal to the machine that it stands for (guesses)
constexpr float kOnLadder = 110;         // so near is the way that somebody on a ladder is on it
constexpr float kCounter = 100;           // nor does what keeps the player from climbing onto it
constexpr float kJumpsOver = 80;       // so far below him is still what he stands on, in a jump
constexpr float kInSight = 400;          // so near the goal nobody has to be led out of anything
constexpr float kInTheThing = 60;         // what the goal is in may reach that far
constexpr float kLookAbout = 3;           // seconds that somebody has who goes on with a saved game
constexpr float kSaveEvery = 60;          // seconds
constexpr float kSpareEvery = 30;  // of play between two for an end without warning
constexpr float kFitToGoOn = 0.4f;         // of the health: with less nobody goes on in the middle of a fight
constexpr float kJumpBack = 200, kDropBack = 120;  // of whoever is saved in the air
constexpr float kCarBack = 4000;           // the same of a vehicle
constexpr float kGetOffSpeed = 150;       // units per second
constexpr float kRunOverSpeed = 260;
constexpr float kThrownOff = 480;          // so much speed lost at once is a crash that throws one off, 27 mph. Guess
constexpr float kThrownFrom = 850;         // and nobody is thrown who was slower, 48 mph. Guess: who brakes late before a gate is
                                           // slower, and the field goals want a run-up that gives 900 and more
constexpr float kThrownUp = 0.4f;         // of the speed. Guess: enough to clear the guard rails before the field goals
constexpr float kToCar = 900;               // from there on one is likely to get into it
constexpr int kPlacesAStep = 3;
constexpr float kRoadAhead = 1100, kLooksAhead = 1.5f;  // how far along the road the arrow points: at least, and in seconds
constexpr float kLadderHigh = 80, kAtFoot = 24;  // a stretch as high as that is climbed, and so near he is at its foot. Guess
constexpr size_t kPartsNear = 12;         // parts of one thing, in the list of all. Guess
constexpr float kWalkAhead = 260;        // the same on foot, indoors
constexpr int kSearch = 800;                 // rays a step for the way over the ground: about half a millisecond here
constexpr int kSearchLost = 5 * kSearch / 2;  // as long as there is no arrow at all
constexpr int kLostLong = 3 * 60, kSearchLostLong = 6 * kSearch;  // and after so many steps without
constexpr float kLineAbove = 350, kLineWide = 70;  // the floor below the end of a zipline; how near one has to be
constexpr float kBlockedNear = 250;
constexpr float kNearGoal = 1500;         // closer than that it points straight at it
constexpr float kCoreSeen = 1200, kCoreWide = 40;  // from how far one is shot; half as wide as it is, and a bit
constexpr uint64_t kViewAgain = 5 * uint64_t(kTicksPerSecond);
constexpr int kViewTries = 24;
constexpr float kViewCut = 120, kCoreSide = 22;
constexpr float kBeforeField = 70;
constexpr float kBombNear = 180;         // no nearer to what blows up when it is shot
constexpr float kOnDeck = 300;           // from before a lift to the middle of it
constexpr float kUpHere = 5000;          // a goal at the upper end of a lift, not one far off that only lies as high
constexpr float kGateHere = 500;          // a closed gate that one stands before, about
constexpr float kBesideRungs = 48;        // what hangs on a ladder
constexpr float kPlunge = 380, kByLadder = 110;  // a deeper fall hurts
constexpr float kBody = 16;               // half of somebody who climbs
const Vec3 kBeforePanel{112, -69, -69}, kFallen{10, -35, -1176};  // from the panel of a lift to where one stands, and where it comes down
constexpr float kPlatform = 220;  // half as wide as one that takes a vehicle
constexpr float kShortDrop = 130;
constexpr float kUnreached = 20;                        // seconds below such a one until a last magazine turns up. A guess
constexpr float kBeforeLock = 200, kSaysLocked = 70;    // units; seconds before a door that stays locked, which may only wait for something. Guesses
constexpr float kShutBehind = 20;                      // seconds before a part of a machine, until something else comes first. A guess
constexpr float kSaysNoWay = 20, kSaysNoWayAgain = 160;  // seconds without an arrow, though there is something to go to. Guesses
constexpr uint64_t kChecks = 15 * uint64_t(kTicksPerSecond);  // so long there is no way rather than one that goes round everything
constexpr float kWallAhead = 600, kWallSame = 60, kWallHigh = 120, kWaist = 50;
constexpr float kLongRound = 4000;       // indoors, a way that may have been taken round a gap in the paths
constexpr float kRoundHouse = 2500;      // on foot, in open country
constexpr float kCarAgain = 400, kCarGoal = 2500;  // a way for the bomb car is looked for again after so far, so near its goal
constexpr float kRoundAll = 12000;       // so long a one is not even shown before a shorter one has been looked for
constexpr int kStandRounds = 10;           // guess
constexpr float kStraightTo = 1500;       // so near a lift one just goes to its switch
constexpr float kGateFar = 900;           // how far from a gate in the open that which opens it may be. Guess
constexpr float kSlantedField = 150;      // none is as thick as that
constexpr int kLiftRuns = 20 * kTicksPerSecond;  // so long its switch may offer nothing
constexpr float kShutAhead = 4000;        // so far along the road one looks for what stands in it
constexpr size_t kShutWalls = 8;
constexpr float kRoundAWall = 40000;      // no longer way round it than that
constexpr float kRoadEnds = 400;          // no more way than that is left
constexpr uint64_t kInHollow = 30 * kTicksPerSecond;  // long enough to find the way out oneself
constexpr float kOutOfHollow = 200;
constexpr float kLongWalk = 7000;         // to a goal further away than that one drives
constexpr float kShaft = 24;              // of a lift, wider than its platform by
constexpr float kBeforeLift = 60;         // where one stands before getting on
constexpr float kApart = 24;              // of the places around it that are tried
constexpr int kAround = 8;                // so many to each side
constexpr int kFlickers = 2;             // a fire that has been lit more often than that may be lit again,
constexpr double kStaysOff = 10;         // unless it has been out for so many seconds
constexpr float kDetour = 1.15f;          // the known way is so much longer: is there nothing between him and the goal?
constexpr float kNoDrive = 2500;          // nor to one that is closer in a straight line, however the road winds
constexpr float kRolls = 30;                 // a vehicle that moves so fast does not lie there
constexpr float kOnLift = 100;    // so far above or below its floor is where one gets on
constexpr int kTracesAtAnEdge = 3 * kTracesPerStep;  // before he has gone over it
constexpr float kPitDeep = 400;              // so far below the top of what kills in a pit nobody gets to it
constexpr float kHitLately = 5;              // seconds
constexpr float kNoCamp = 1200;              // from where somebody hostile stands, for a vehicle that is brought
constexpr float kGarageNear = 1500;  // from a town's gate to where its garage lets one out
constexpr float kCarFar = 4000, kCarNear = 1500;  // from the player: the vehicle left behind, and one that waits here
constexpr int kInVain = 3;           // so often put back about the same place
constexpr float kRoadNear = 900;  // so near a vehicle that got caught is put on it
constexpr const char* kOlderDoors = "walked through doors";
constexpr uint8_t kPlayerState = 1, kCarState = 2, kLevelState = 1;  // versions

const char* const kPlayerPart = "player";
const char* const kCarPart = "car";
bool garageDoor(const Entity& start) { return start.name.find("_vehicle") != std::string::npos; }
const char* const kBlasts[] = {"expl", "blast", "grenade"};  // in the names of effects

struct CarState {
    std::string map, key;  // key: which vehicle it is
    Vec3 at;
    float yaw = 0, boost = 1;
    bool driven = false, started = false;
    void io(StateIo& s) {
        uint8_t version = kCarState;
        s.io(version);
        if (version < 1 || version > kCarState) s.fail();
        s.io(map), s.io(at), s.io(yaw), s.io(boost), s.io(driven), s.io(started);
        if (version > 1) s.io(key);  // before there was only one
    }
};

void inventoryState(StateIo& io, Inventory::State& s) {
    const size_t n = io.count(s.weapons.size(), 12);
    if (io.reading()) s.weapons.assign(n, {});
    for (Inventory::Weapon& w : s.weapons) io.io(w.name), io.io(w.ammo), io.io(w.clip);
    io.map(s.items, [&](int& count) { io.io(count); });
    io.io(s.held), io.io(s.throwable);
}

}  // namespace

std::string Game::itemName(const std::string& item) const {
    const Field* d = findItem(*assets_.decls, item);
    if (d) return assets_.strings.get(d->text("displayName"));
    d = findGoods(*assets_.decls, item);
    return d ? assets_.strings.get(d->text("displayName")) : std::string();
}

std::vector<Game::Thing> Game::things() const {
    std::vector<Thing> all;
    for (const Inventory::Weapon& w : inventory_.weapons()) {
        const std::string name = itemName(w.name);
        all.push_back({w.name, name.empty() ? w.name : name, 1, sameName(w.name, inventory_.heldName())});
    }
    for (const auto& [item, n] : inventory_.state().items)
        if (std::string name = n > 0 ? itemName(item) : ""; !name.empty()) all.push_back({item, std::move(name), n, isThrowable(item) && item == inventory_.throwable()});
    return all;
}

std::vector<Game::OpenJob> Game::openJobs() const {
    std::vector<OpenJob> all;
    if (!world_) return all;
    JobLog& jobs = world_->jobs();
    for (const auto& [job, state] : jobs.states()) {
        if (state != JobState::Accepted && state != JobState::ReadyToTurnIn) continue;
        std::string title = assets_.strings.get(jobs.jobName(job));
        std::string text = assets_.strings.get(jobs.jobSummary(job));
        if (const Story::Tally t = options_.story ? options_.story->tallyOf(job) : Story::Tally(); t.of > 0) text += (text.empty() ? "" : "\n") + std::string("You have ") + std::to_string(t.have) + " of " + std::to_string(t.of) + ".";
        if (!title.empty()) all.push_back({std::move(title), std::move(text), state == JobState::ReadyToTurnIn, job, options_.story && options_.story->canFollow(job)});
    }
    return all;
}

// ---- Coming in and going out.

void Game::beginStory() {
    Story& story = *options_.story;
    const auto part = [&](const std::string& name, const std::function<void(StateIo&)>& read) {
        const auto it = story.extras().find(name);
        if (it == story.extras().end()) return false;
        StateIo io(it->second);
        read(io);
        return !io.failed() && io.left() == 0;
    };
    // Who starts out has nothing.
    Inventory::State things;
    float health = 0;
    if (part(kPlayerPart, [&](StateIo& io) {
            uint8_t version = kPlayerState;
            io.io(version);
            if (version != kPlayerState) io.fail();
            io.io(health);
            inventoryState(io, things);
        }))
        options_.inventory = std::move(things), health_ = health;
    else
        options_.inventory = Inventory::State(), health_ = 0;

    // Older saves do not say how doors are.
    const auto& kept = story.extras();
    const auto older = kept.find(kOlderDoors);
    olderDoors_ = older != kept.end() ? std::string(older->second.begin(), older->second.end()) == assets_.map : kept.count("level " + assets_.map) > 0;
    // How the level was left, as far as the World does not know it.
    std::set<std::string> opened, searched;
    std::vector<Travel> travels;
    if (!story.visiting() && part("level " + assets_.map, [&](StateIo& io) {
            uint8_t version = kLevelState;
            io.io(version);
            if (version != kLevelState) io.fail();
            io.io(opened), io.io(searched), io.io(music_);
            for (size_t n = io.count(0, 40); n > 0 && !io.failed(); --n) {
                Travel t;
                std::string name;
                io.io(name), io.io(t.script), io.io(t.time), io.io(t.offset), io.io(t.axis.x), io.io(t.axis.y), io.io(t.axis.z), io.io(t.yaw);
                const Entity* e = world_->find(name);
                const auto flight = assets_.flights.find(t.script);
                const Entity* path = flight == assets_.flights.end() ? nullptr : world_->find(flight->second.path);
                if (!e || !path) continue;
                std::vector<Vec3> points;
                for (const Field* p : path->fields.list("controlPoints")) points.push_back({float(p->number("x")), float(p->number("y")), float(p->number("z"))});
                if (points.size() < 2) continue;
                t.entity = e->id, t.flight = flight->second, t.curve = Curve(points);
                travels.push_back(std::move(t));
            }
        }))
        opened_ = std::move(opened), searched_ = std::move(searched), travels_ = std::move(travels);
    if (part("sides " + assets_.map, [&](StateIo& io) { sides_->state(io); })) mix();
    if (!music_.empty()) sounds_.push_back({SoundCue::Kind::Play, music_, {}, false, 1ull << 41, {}, true});

    if (assets_.game && assets_.clips) {
        PeopleSources s = peopleFromGame(assets_.game, assets_.clips, *assets_.decls, [this](const std::string& key) { return assets_.strings.get(key); });
        s.model = [this](const std::string& def) {
            const CharacterModel* m = assets_.model(def);
            return m ? &m->model : nullptr;
        };
        s.way = [this](Vec3 from, Vec3 to) {
            NavOptions options;
            options.moves = kNavWalkOnly;
            NavScratch scratch;
            NavPath path;
            std::vector<Vec3> way;
            if (!assets_.nav.empty() && assets_.nav.findPath(from, to, options, scratch, path) && path.complete)
                for (const NavPoint& p : path.points) way.push_back(p.position);
            return way;
        };
        s.floor = [this](Vec3 at, float& height) { return floorAt(at, height, kContentsSolid | kContentsPlayerClip | kContentsIkClip, 30); };
        s.ground = [this](Vec3 at, float& height) { return groundUnder(at, height); };
        people_ = std::make_unique<People>(std::move(s), story, *assets_.decls, options_.seed);
    } else {
        PeopleSources s;
        s.text = [this](const std::string& key) { return assets_.strings.get(key); };
        people_ = std::make_unique<People>(std::move(s), story, *assets_.decls, options_.seed);
    }
    people_->enter(*world_);

    carFollows_.reset();
    if (assets_.car && !onFootHere()) {
        CarState c;
        const bool kept = part(kCarPart, [&](StateIo& io) { c.io(io); }), known = kept && c.map == assets_.map;
        if (kept && !known && c.started && !assets_.roads.empty()) carFollows_ = c.key;
        GameAssets::Car* kind = known && !c.key.empty() ? assets_.carFor(c.key) : nullptr;
        if (!kind) kind = assets_.car.get();
        const Entity* e = world_->find(kind->entity);
        if (known || (e && e->present())) {
            car_ = std::make_unique<Car>(*kind, assets_.solids.model());
            if (!known) c.at = e->origin, c.yaw = std::atan2(e->axis.x.y, e->axis.x.x);
            car_->entity = e ? e->id : kNoEntity;
            solids_->near(c.at, 500, car_->ground.placed);
            car_->vehicle.place(c.at, c.yaw);
            car_->vehicle.setBoost(c.boost);
            car_->driven = c.driven, car_->started = c.started;
        }
    }
    parked_.clear();
    for (const Entity& e : world_->entities()) {
        const std::string key = e.className == "idVehicle_Car" && !assets_.isOwnCar(e.name) ? lowerName(e.fields.text("keys")) : "";
        if (GameAssets::Car* kind = key.empty() ? nullptr : assets_.carFor(key)) parked_.push_back({e.id, std::make_unique<Car>(*kind, assets_.solids.model())});
    }
    saveWish_ = true;
    if (health_ > 0) sparedFor_ = kLookAbout;
}

void Game::stepParked() {
    for (Parked& p : parked_) {
        const Entity* e = world_->get(p.entity);
        const bool there = e && e->present();
        if (there && !p.there) {
            Vehicle& v = p.car->vehicle;
            solids_->near(e->origin, 500, p.car->ground.placed);
            v.place(e->origin, std::atan2(e->axis.x.y, e->axis.x.x));
            for (int i = 0; i < 60; ++i) v.step({});
            v.takeEvents();
        }
        p.there = there;
    }
}

std::map<std::string, int> Game::belongingsIn(Story& story) {
    std::map<std::string, int> all;
    const auto it = story.extras().find(kPlayerPart);
    if (it == story.extras().end()) return all;
    StateIo io(it->second);
    uint8_t version = kPlayerState;
    float health = 0;
    Inventory::State things;
    io.io(version);
    if (version != kPlayerState) return all;
    io.io(health);
    inventoryState(io, things);
    if (io.failed()) return all;
    for (const auto& [item, n] : things.items) all[lowerName(item)] = n;
    for (const Inventory::Weapon& w : things.weapons) all[lowerName(w.name)] = 1;
    return all;
}

void Game::store() {
    if (!options_.story || !world_) return;
    keepCount();
    std::map<std::string, std::vector<uint8_t>>& extras = options_.story->extras();
    {
        StateIo io;
        uint8_t version = kPlayerState;
        // Whoever lies dead as the level changes gets up in the next one as he would have here.
        const Actor& self = *world_->get(world_->player())->actor;
        float health = self.dead ? self.maxHealth : std::max(1.0f, self.health);
        // Nor is it any use to go on with the last bit of health in the middle of a fight.
        if (!unsettled(true) && !calm()) health = std::max(health, kFitToGoOn * self.maxHealth);
        Inventory::State things = inventory_.state();
        // A bandage works on, and a wingstick that is on its way back finds him, wherever he goes.
        if (!self.dead) health = std::min(self.maxHealth, health + std::max(0.0f, healing_));
        for (const Projectile& p : flying_)
            if (p.thrower() == world_->player() && p.def().kind == ProjectileDef::Kind::Wingstick && !p.def().item.empty()) ++things.items[p.def().item];
        io.io(version), io.io(health);
        inventoryState(io, things);
        extras[kPlayerPart] = std::move(io.bytes());
    }
    // The level in which he may still be behind one of them, or none.
    const std::string older = olderDoors_ ? assets_.map : "";
    extras[kOlderDoors] = {older.begin(), older.end()};
    // Nothing of a level that is only visited is kept, and what stands there is not where he left his vehicle.
    if (options_.story->visiting()) return storeParts();
    {
        StateIo io;
        uint8_t version = kLevelState;
        io.io(version), io.io(opened_), io.io(searched_), io.io(music_);
        io.count(travels_.size(), 40);
        for (Travel& t : travels_) {
            const Entity* e = world_->get(t.entity);
            std::string name = e ? e->name : "";
            io.io(name), io.io(t.script), io.io(t.time), io.io(t.offset), io.io(t.axis.x), io.io(t.axis.y), io.io(t.axis.z), io.io(t.yaw);
        }
        extras["level " + assets_.map] = std::move(io.bytes());
    }
    {
        StateIo io;
        sides_->state(io);
        extras["sides " + assets_.map] = std::move(io.bytes());
    }
    storeParts();
    if (car_) {
        StateIo io;
        CarState c;
        c.map = assets_.map, c.at = car_->vehicle.position(), c.yaw = car_->vehicle.yaw(), c.boost = car_->vehicle.boostLeft();
        if (const std::optional<Vec3> stood = driving() ? stoodLast() : std::nullopt) c.at = *stood, c.yaw = carStood_.yaw;
        c.driven = car_->driven, c.started = car_->started, c.key = car_->kind->key;
        c.io(io);
        extras[kCarPart] = std::move(io.bytes());
    }
}

// Nothing if it can be saved now, else why not.
const char* Game::unsettled(bool leaves) const {
    // Then nothing of this level goes into the save.
    if (world_ && options_.story && options_.story->settled()) return options_.story->leaving() ? "leaving" : nullptr;
    if (!world_ || phase_ != Phase::Playing) return "not playing";
    if (!playerAlive()) return "dead";
    if (film_.running || director_) return "a film";
    if (seat_) return seat_->name();
    if (!leaves && !ride_.empty()) return "on a zipline";
    if (!leaves && (!switchTo_.empty() || throwFor_ > 0)) return "his hands are busy";
    // A bolt in a wall does nothing any more, and it stays there for a long time.
    if (!leaves && std::any_of(flying_.begin(), flying_.end(), [](const Projectile& p) { return !p.harmless(); })) return "something flies";
    if (options_.story && options_.story->leaving()) return "leaving";
    for (const auto& p : parts_)
        if (p->failing() || (p->busy() && !(leaves && p->mayLeave()))) return p->name();
    if (driving()) return carStands() || (leaves && stoodLast()) ? nullptr : "the vehicle is off the ground";
    return (motion_.grounded && ride_.empty()) || (leaves && stoodLast()) ? nullptr : "in the air";
}

bool Game::carStands() const { return car_->vehicle.groundedWheels() >= 3 && !car_->vehicle.stuck(); }

std::optional<Vec3> Game::stoodLast() const {
    if (!world_ || seat_) return {};
    if (driving()) {
        // With all of a jump before it once more.
        if (carStands() || !carStood_.known || length(car_->vehicle.position() - carStood_.at) > kCarBack) return {};
        return carStood_.at;
    }
    if (!stoodKnown_ || (motion_.grounded && ride_.empty())) return {};
    Vec3 at = stood_;
    if (stoodOn_ != kNoEntity) {
        const Entity* on = world_->get(stoodOn_);
        if (!on || !on->present()) return {};
        at = on->origin + on->axis.toWorld(stoodLocal_);
    }
    // From there he can ride down once more.
    if (!ride_.empty()) return at;
    // Further on something may have shut behind him.
    const Vec3 d = motion_.feet - at;
    if (std::hypot(d.x, d.y) > kJumpBack || std::fabs(d.z) > kDropBack) return {};
    return at;
}

bool Game::calm() const {
    if (unsettled(false)) return false;
    return (options_.story && options_.story->settled()) || !fights();
}

bool Game::fights() const {
    for (const auto& p : parts_)
        if (p->fighting()) return true;
    for (const std::unique_ptr<Bandit>& b : bandits_)
        if (!b->dead() && b->threatens() && world_->entities()[size_t(b->entity())].present()) return true;
    return false;
}

bool Game::takeSaveWish() {
    if ((!saveWish_ && sinceSave_ < kSaveEvery) || !calm()) return false;
    saveWish_ = false;
    sinceSave_ = sinceSpare_ = 0;
    return true;
}

bool Game::takeSpareWish() {
    if (sinceSpare_ < kSpareEvery || !canLeave()) return false;
    sinceSpare_ = 0;
    return true;
}

// ---- Every step.

void Game::digest() {
    std::vector<Event> events = world_->takeEvents();
    Story* const story = options_.story;
    if (story) {
        if (options_.noWayTo)
            for (size_t i = 0; i < events.size();) {
                const std::string why = events[i].type == Event::Type::LevelTransition ? options_.noWayTo(lowerName(events[i].text)) : "";
                if (why.empty()) {
                    ++i;
                    continue;
                }
                message({}, why, 6);
                log("no way to " + events[i].text);
                // Through a door one can go again.
                const std::string map = lowerName(events[i].text);
                const auto& all = world_->entities();
                if (std::none_of(all.begin(), all.end(), [&](const Entity& e) {
                        if (!e.clip) return false;
                        const auto behind = mapsBehind(*world_, e);
                        return std::find(behind.begin(), behind.end(), map) != behind.end();
                    }))
                    storyWaits_ = map;
                events.erase(events.begin() + std::ptrdiff_t(i));
            }
        story->handle(events);
    }
    for (const Event& e : events) {
        handle(e);
        for (const auto& p : parts_) p->event(*this, e);
    }
    if (story && story->leaving()) {
        log("leaving");
        ride_.clear();
        silence(uint64_t(world_->player()));
    }
}

void Game::passSpeech() {
    for (SpeechCue& c : people_->takeCues()) {
        SoundCue s;
        s.kind = SoundCue::Kind::Speech;
        s.sound = std::move(c.sample), s.position = c.mouth, s.positioned = true, s.owner = uint64_t(c.speaker);
        s.loudspeaker = onlyHeard(c.speaker), s.task = c.task && !s.loudspeaker, s.follows = c.follows;
        if (s.loudspeaker) s.channel = world_->get(c.speaker)->name;
        sounds_.push_back(std::move(s));
    }
}

// Nobody can leave a stand to get more, and whoever has fired his last round there could neither win nor lose. Whether the
// original hands out any is not known; this is only for those who have none at all.
void Game::stepStand() {
    if (!stand_ || !playerAlive() || gun_.clip() + gun_.reserve() > 0) return;
    for (const Entity& e : world_->entities()) {
        const std::string ammo = e.className == "idTarget_EquipItem" && e.active ? e.fields.text("ammoDecl") : "";
        if (ammo.empty() || gun_.def().name != lowerName(e.fields.text("itemToEquip")) || inventory_.count(ammo) > 0) continue;
        if (give(ammo, kStandRounds, true) > 0) return log("more rounds for the stand");
    }
}

void Game::stepStory(const GameInput& in) {
    sinceSave_ += kStep, sinceSpare_ += kStep;
    Listener who;
    who.feet = motion_.feet, who.eye = playerEye(), who.yaw = yaw_;
    // Some stand in what only keeps the enemies from seeing them; that is no wall.
    who.sees = [this](Vec3 a, Vec3 b) { return solids_->sees(a, b) || !solids_->blocked(a, b, kContentsSolid | kShotContents); };
    if (people_) {
        people_->step(*world_, who);
        const bool answered = in.accept || in.decline;
        if (answered && !acceptHeld_ && people_->offer() && playerAlive()) people_->answer(*world_, in.accept);
        acceptHeld_ = answered;
        passSpeech();
    }
    // Whatever pushed it rolls out.
    if (car_ && !car_->driven && lengthSq(car_->vehicle.position() - motion_.feet) < 2500.0f * 2500) {
        solids_->near(car_->vehicle.position(), 500, car_->ground.placed);  // it may stand on a lift
        car_->vehicle.step({});
        car_->trail.step(car_->vehicle);
        for (const VehicleEvent& e : car_->vehicle.takeEvents()) car_->events.push_back(e);
    }
    // A lift takes it along.
    if (Vec3 by; car_ && solids_->lifts(car_->vehicle.middle(), by)) car_->vehicle.shift(by);
    if (outSearch_.state() == WayOutSearch::State::Searching) outSearch_.step(assets_.solids.model(), assets_.nav, outSearch_.toPlaces() ? kTracesAtAnEdge : kTracesPerStep);
    const bool looks = arrowLooks();
    seekRounds();
    if (ticks_ % 30 == 16 && askAside_) std::exchange(askAside_, nullptr)();
    if (looks) askAside_ = nullptr, findCar(), findWay(), holdArrow(), watchArrow(), missWay(), lastGrinder(), stepParked();
    // Where to put it if it stands in something is known before he gets in.
    if (car_ && (driving() ? carWedged_ : length(car_->vehicle.position() - motion_.feet) < kToCar)) {
        Vehicle& v = car_->vehicle;
        if (looks || carWedged_) solids_->near(v.position(), 1200, car_->ground.placed);
        if (looks) carWedged_ = v.wedged();
        if (carWedged_) v.lookAround(driving() ? 2 * kPlacesAStep : kPlacesAStep);
        if (carWedged_ && driving() && v.looked()) carWedged_ = false, readyCar(true);
    }
    // Nobody should stand about in a new level without an arrow for long.
    lost_ = wayKnown_ || !floorWay_->seeking() ? 0 : lost_ + 1;
    // Beside the game: nobody looks at them before the next step.
    if (!looks) {
        const Vec3 feet = motion_.feet;
        const int work = wayKnown_ ? kSearch : lost_ > kLostLong ? kSearchLostLong : kSearchLost;
        if (floorWay_->seeking()) floorWay_.go([feet, work](FloorWay& w) { w.step(feet, work); });
        if (lastStretch_->seeking()) lastStretch_.go([feet](LastStretch& w) { w.step(feet, kSearch); });
    }
    tellNews();
}

// A job that is all about this place, with nothing that says where in it, or only the way out: not there, but to what sets off its end, or
// to what that waits for.
void Game::toWhatEndsIt(Objective& o) {
    const Entity* const out = world_->get(o.entity);
    // Who gives the next note may lie anywhere: what the player has to shoot for it does not.
    if (out && out->className == "idTarget_GiveJobNote") {
        if (std::exchange(endsJob_, o.job) != o.job) endsAt_ = motion_.feet;
        if (const Entity* const core = world_->get(openers_.find(*world_, *out, endsAt_)); core && Openers::isShot(*world_, *core)) o.entity = core->id, o.place = endsAt_ = core->origin;
        return;
    }
    if (o.job.empty() || (o.hasPlace && (!out || out->className != "idVolume_ShowGui_Leveltransition")) || world_->jobs().state(o.job) != JobState::Accepted) return;
    if (!options_.story->onlyHere(*world_, o.job)) return;
    // What was chosen before stays, or he would run to and fro between two of them.
    if (std::exchange(endsJob_, o.job) != o.job) endsAt_ = motion_.feet;
    for (const Entity& e : world_->entities()) {
        if (e.className != "idTarget_Job" || !e.active || !sameName(e.fields.text("jobDecl"), o.job) || e.fields.text("action") != "TARGETJOB_READYTOTURNIN") continue;
        if (const Entity* const next = world_->get(openers_.find(*world_, e, endsAt_)); next && next->id != world_->player()) {
            endsAt_ = next->origin;
            o.hasPlace = true, o.entity = next->id, o.place = next->actor ? next->origin : next->clipBounds.valid() ? next->clipBounds.center() : next->origin;
            return;
        }
    }
}

void Game::findWay() {
    // On the way to the first talk somebody else drives, and the only door leads there: no more than the way to him.
    const bool opening = openingUnderWay(world_->jobs(), assets_.map);
    Objective o = opening ? Objective() : options_.story->objective(*world_);
    bool hurry = false;
    for (const auto& p : parts_)
        if (p->goal(*this, o.place)) o.hasPlace = true, o.entity = p->goalThing(), hurry = p->hurries();
    if (opening && !o.hasPlace) return objective_.clear(), wayKnown_ = wayAsked_ = false, guide_.clear();
    guide_.hurry(hurry);
    if (!opening) toWhatEndsIt(o);
    objective_ = o.noteKey.empty() ? "" : assets_.strings.get(o.noteKey);
    if (const std::string who = o.personKey.empty() ? "" : assets_.strings.get(o.personKey); !who.empty()) objective_ = "Talk to " + who;
    const bool wantedCar = std::exchange(wayToCar_, false);
    wayFoe_ = false;
    wayKnown_ = wayAsked_ = o.hasPlace;
    if (!o.hasPlace) return floorWay_->clear(), lastStretch_->clear(), guide_.clear();
    // Halfway up a ladder there is no floor to look for a way from: the one that leads up it holds.
    if (climbing_ && assets_.roads.empty() && guide_.known() && wayFor_ == o.entity && lengthSq(wayForPlace_ - o.place) < 1)
        if (const Vec3 on = guide_.ahead(motion_.feet, 0); lengthSq(on - motion_.feet) < kOnLadder * kOnLadder) {
            way_ = guide_.ahead(motion_.feet, kWalkAhead) + Vec3{0, 0, 40};
            return;
        }
    // It is open again, or gone.
    const auto isGone = [this](const ShutRoad& r) {
        const Entity* const gate = world_->get(r.by);
        return !gate || !gate->present() || lengthSq(solids_->boxOf(r.by).min - r.box.min) > 1;
    };
    if (shutRoad_.by != kNoEntity && isGone(shutRoad_)) shutRoad_ = {};
    shutWalls_.erase(std::remove_if(shutWalls_.begin(), shutWalls_.end(), isGone), shutWalls_.end());
    guide_.barred(shutPieces());
    wayFor_ = o.entity, wayForPlace_ = o.place;
    way_ = wayTo_ = o.place;
    if (!driving())
        for (const auto& p : parts_)
            if (Vec3 at; p->foe(*this, at)) {
                way_ = wayTo_ = at, wayFoe_ = true;
                wayOpener_ = wayDoor_ = wayLever_ = kNoEntity, wayOnto_.reset(), wayOut_.clear();
                return floorWay_->clear(), lastStretch_->clear(), guide_.clear();
            }
    if (car_) {
        const Vec3 car = car_->vehicle.position();
        const float far = length(o.place - motion_.feet);
        if (driving()) carLeftFor_ = kNoEntity;
        if (o.entity != kNoEntity && o.entity == car_->entity) way_ = wayTo_ = car;  // wherever it was left
        // First to the vehicle, if that is worth the way.
        else if (!driving() && (far > kLongWalk || (far > kNoDrive && !assets_.roads.empty())) && (car_->kind->key.empty() || inventory_.count(car_->kind->key) > 0)) {
            // By time, as a road may end far below the goal, or lead a long way round to it. Not to and fro when both take
            // about as long.
            float walk = roadEffort(motion_.feet, o.place, false, wantedCar), ride = roadEffort(car, o.place, true);
            if (!assets_.roads.empty()) liftTo(o.place, walk), liftTo(o.place, ride, &car);
            ride += WayGuide::effort(assets_.roads, motion_.feet, car, false);
            // Who has turned back from it once would do so again: the way there is longer than it seemed.
            const bool before = carLeftFor_ == o.entity && lengthSq(carLeftGoal_ - o.place) < 1 && length(carLeftAt_ - car) < 100;
            if (std::max(far, walk) > kLongWalk && ride < walk * (wantedCar ? 1.1f : before ? 0.6f : 0.9f)) way_ = wayTo_ = car, wayToCar_ = true;
            else if (wantedCar) carLeftFor_ = o.entity, carLeftGoal_ = o.place, carLeftAt_ = car;
        } else if (driving() && !assets_.roads.empty()) {
            // The road that ends nearest to the goal may do so far above or below it, and a lift begin elsewhere.
            float ride = roadEffort(motion_.feet, o.place, true);
            if (const Entity* lever = liftTo(o.place, ride, &motion_.feet)) way_ = wayTo_ = lever->origin;
        }
    }
    // What waits on a ladder, such as the way out of a shaft: to its foot first, and then up.
    const Ladder* rungs = nullptr;
    if (assets_.roads.empty())
        for (const Ladder& l : solids_->ladders())
            if (o.place.x > l.box.min.x - kBesideRungs && o.place.x < l.box.max.x + kBesideRungs && o.place.y > l.box.min.y - kBesideRungs && o.place.y < l.box.max.y + kBesideRungs && o.place.z > l.foot.z + 100 && o.place.z < l.box.max.z) rungs = &l;
    Vec3 onLadder = rungs ? Vec3{rungs->box.center().x, rungs->box.center().y, o.place.z} : Vec3{}, foot = rungs ? rungs->foot : Vec3{};
    if (rungs) wayTo_ = foot;
    const auto ground = [this](Vec3 p, float& z) {
        // Between two points of a road the ground may be well above or below the line.
        return floorAt(p, z) || floorAt(p + Vec3{0, 0, 200}, z) || floorAt(p - Vec3{0, 0, 200}, z);
    };
    if (assets_.roads.empty()) {
        std::vector<Vec3> doors;
        for (const EntityId id : world_->doors()) {
            const Entity& e = *world_->get(id);
            const DoorLogic* const door = e.present() ? doorOf(world_->get(id)) : nullptr;
            if (door && !door->locked() && (door->usable() || door->state() != DoorLogic::State::Closed)) doors.push_back(e.clipBounds.valid() ? e.clipBounds.center() : e.origin), doors.back().z = e.origin.z;
        }
        guide_.doors(std::move(doors));
    }
    guide_.legs([this](Vec3 from, Vec3& to) {
        const float height = to.z;
        const bool free = walksTo([this](Vec3 a, Vec3 b, TraceHit& hit) { return solids_->trace(a, b, kContentsSolid | kContentsPlayerClip, hit); }, from, to, [this](Vec3 p) { return hasRoom(p); });
        return free && std::fabs(to.z - height) < 200;
    });
    // On foot, round what is closed and round vehicles, which may well have been left before a door.
    std::vector<Aabb> parked;
    if (!driving()) {
        const auto keepOff = [&](const Vehicle& v) {
            if (length(v.position() - wayTo_) < 1) return;
            const Vec3 at = v.position(), f = v.forward(), half{std::fabs(f.x) * 28 + 30, std::fabs(f.y) * 28 + 30, 46};
            parked.push_back({at - half, at + half});
        };
        if (car_) keepOff(car_->vehicle);
        for (const Parked& p : parked_)
            if (p.there && (!car_ || p.entity != car_->entity)) keepOff(p.car->vehicle);
    }
    // The paths are for characters, who are wider: the player also gets through gaps that are too narrow for them.
    const float spare = std::max(0.f, assets_.nav.agentRadius() - tuning_.capsule.radius);
    watchFires();
    std::vector<Aabb> narrow = solids_->obstacles(Mover::Player), walls = solids_->walls();
    for (std::vector<Aabb>* all : {&narrow, &walls}) {
        const std::vector<Aabb> whole = *all;
        for (size_t i = 0; i < whole.size(); ++i)
            for (const int k : {0, 1}) {
                Aabb& b = (*all)[i];
                const Aabb& w = whole[i];
                // Not where the next part of the same thing goes on, or there would be a gap between them. Those are side by side here, too.
                bool before = false, after = false;
                for (size_t n = i > kPartsNear ? i - kPartsNear : 0; n < std::min(whole.size(), i + kPartsNear + 1); ++n) {
                    const Aabb& o = whole[n];
                    const int side = 1 - k;
                    if (n == i || o.min[side] >= w.max[side] || o.max[side] <= w.min[side] || o.min.z >= w.max.z || o.max.z <= w.min.z) continue;
                    before |= std::fabs(o.max[k] - w.min[k]) < 2, after |= std::fabs(o.min[k] - w.max[k]) < 2;
                }
                const float by = std::min(spare, (w.max[k] - w.min[k]) / 2);
                if (!before) b.min[k] += by;
                if (!after) b.max[k] -= by;
            }
    }
    // The bridge that he stands on is not in the way, though its road leads right through its box.
    if (!assets_.roads.empty() && !driving()) {
        TraceHit hit;
        EntityId on = kNoEntity;
        const Vec3 feet = motion_.feet;
        if (solids_->trace(feet + Vec3{0, 0, 10}, feet - Vec3{0, 0, kJumpsOver}, kContentsSolid | kContentsPlayerClip, hit, &on) && on != kNoEntity && hit.normal.z > 0.6f)
            for (std::vector<Aabb>* all : {&narrow, &walls})
                all->erase(std::remove_if(all->begin(), all->end(), [&](const Aabb& b) { return solids_->ownerOf(b) == on; }), all->end());
    }
    const Locks locks = locksOnTheWay();
    std::vector<Aabb> shut;
    for (const FloorWay::Shut& l : locks.shut)
        if (l.forGood) shut.push_back(l.box);
    // Nor does a gate open that nothing ever touches. Else the way would lead through it as soon as anything else has to be passed.
    std::set<EntityId> untouched;
    if (assets_.roads.empty() && !driving())
        for (const Aabb& b : walls)
            if (const Entity* const e = world_->get(solids_->ownerOf(b)); e && openers_.untouched(*world_, *e)) shut.push_back(b), untouched.insert(e->id);
    const size_t firm = shut.size();
    for (const auto& k : locks.keys) shut.push_back(k.first);
    if (std::exchange(byGoalFor_, o.entity) != o.entity) byGoal_.clear();
    for (size_t k = 0; k < locks.doors.size(); ++k)
        if (byGoal_.count(locks.doors[k]) && !locks.shut[k].forGood) shut.push_back(locks.shut[k].box);
    const auto planPast = [&](const std::vector<Aabb>& beyond, const Vec3* from = nullptr) {
        std::vector<Aabb> all = beyond;
        all.insert(all.end(), shut.begin(), shut.end());
        guide_.locked(std::move(all), beyond.size() + firm);
        guide_.plan(assets_.roads, assets_.nav, from ? *from : motion_.feet, wayTo_, driving(), ground, solids_->ladders(), narrow, parked, walls);
    };
    const auto plan = [&] { planPast({}); };
    // On a lift under way nothing can be told yet.
    const Entity* floor = world_->get(solids_->under(tuning_.capsule, motion_.feet));
    wayStill_ = !floor || lengthSq(floor->origin - wayFloorAt_) < 1, wayFloorAt_ = floor ? floor->origin : Vec3{};
    const EntityId ahead = assets_.roads.empty() && !driving() && guide_.known() ? blockedBy(guide_.line()) : kNoEntity;  // on the way shown until now
    if (assets_.roads.empty() && !driving()) planPast(gatesToAvoid());
    else plan();
    if (std::exchange(wayNoneFor_, o.entity) != o.entity) wayNone_ = false;
    wayNone_ = wayNone_ && assets_.roads.empty() && !driving() && !guide_.known();
    const Entity* const trap = wayNone_ ? carriedTo(wayTo_) : nullptr;
    if (trap) way_ = wayTo_ = trap->clipBounds.center(), plan();
    bool direct = false;
    beyondGap_.clear();
    if (straightOn()) wayOut_.clear(), guide_.follow({motion_.feet, wayTo_}, ground);
    else if (const std::vector<Vec3> over = overLand(); over.size() > 1) wayOut_.clear(), guide_.follow(over, ground);
    else if (Vec3 on; ontoRoad(on, direct)) {
        wayOut_.clear();
        if (direct) wayToCar_ = true, way_ = wayTo_ = on, guide_.follow({motion_.feet, on}, ground);
        else planPast({}, &on), guide_.begin(motion_.feet, {on}, ground);
    }
    else if (leaveShed()) planPast({}, &wayOut_.back()), guide_.begin(motion_.feet, wayOut_, ground);
    // The floor nearest to some places on a lift belongs to a ledge beside its shaft. But where one gets on it is known.
    else if (floor && assets_.roads.empty() && !driving() && !guide_.known()) {
        const Aabb deck = solids_->boxOf(floor->id);
        const auto onDeck = [&](Vec3 at) { return deck.valid() && at.x > deck.min.x && at.x < deck.max.x && at.y > deck.min.y && at.y < deck.max.y && std::fabs(at.z - motion_.feet.z) < kOnLift; };
        for (const World::Passage& p : world_->passages()) {
            const bool a = onDeck(p.a);
            if (guide_.known() || (!a && (p.down || !onDeck(p.b)))) continue;
            // Off it here, or else where it goes.
            const Vec3 here = a ? p.a : p.b, there = a ? p.b : p.a;
            if (planPast({}, &here); guide_.known()) guide_.begin(motion_.feet, {here}, ground);
            else if (planPast({}, &there); guide_.known()) guide_.begin(motion_.feet, {here, there}, ground);
        }
    }
    if (assets_.roads.empty() && !driving()) lookForGates(narrow);
    if (assets_.roads.empty() && !driving()) {
        // A key that lies about comes before the door that it is for.
        const Entity* key = world_->get(wayKey_);
        if (wayKeyFor_ != o.entity || !key || !key->present()) wayKey_ = kNoEntity, key = nullptr;
        if (!key && guide_.known() && (wayKey_ = locks.keyFor(guide_.line())) != kNoEntity) wayKeyFor_ = o.entity, key = world_->get(wayKey_);
        // As does whoever opens a door that only the mission opens, once it is known that nothing leads round it.
        const auto stays = [&](EntityId id) {
            const Entity* e = world_->get(id);
            const Aabb box = e && e->present() && !e->hidden ? solids_->boxOf(id) : Aabb();  // a script may have taken it away
            return wayDoorBox_.valid() && box.valid() && lengthSq(box.min - wayDoorBox_.min) + lengthSq(box.max - wayDoorBox_.max) < 1;
        };
        if ((std::find(locks.doors.begin(), locks.doors.end(), wayDoor_) == locks.doors.end() && !stays(wayDoor_)) || wayDoorFor_ != o.entity) wayDoor_ = kNoEntity;
        // Nor is one waited for that was only on the way while something else was closed: the guide has the way to the goal itself here.
        if (wayDoor_ != kNoEntity && !key && stays(wayDoor_) && guide_.known() && guide_.closed().empty() && !locks.on(guide_.line(), false) && !plunges(guide_.line()) && !throughWall(guide_.line())) {
            const std::vector<Vec3>& line = guide_.line();
            bool through = false;
            for (size_t i = 1; i < line.size() && !through; ++i) {
                through = FloorWay::crosses(line[i - 1], line[i], wayDoorBox_);
                for (const EntityId id : blockers_) {
                    const Entity* e = world_->get(id);
                    const Aabb box = e && e->present() && !e->hidden ? solids_->boxOf(id) : Aabb();
                    through |= box.valid() && FloorWay::crosses(line[i - 1], line[i], box);
                }
            }
            if (!through) wayDoor_ = kNoEntity;
        }
        if (wayDoor_ != kNoEntity && std::exchange(openedFor_, wayDoor_) != wayDoor_) openedFrom_ = motion_.feet;
        const Entity* opener = key || wayDoor_ == kNoEntity ? nullptr : world_->get(openerOf(*world_->get(wayDoor_)));
        // If that is the goal itself, the door says nothing new, and another one on the way there may have to open first.
        if (opener && opener->id == o.entity) {
            if (std::find(locks.doors.begin(), locks.doors.end(), wayDoor_) != locks.doors.end() && openers_.find(*world_, *world_->get(wayDoor_), motion_.feet, {o.entity}) == kNoEntity && byGoal_.insert(wayDoor_).second)
                log("only what he is after opens " + world_->get(wayDoor_)->name + ": looks for a way round");
            wayDoor_ = kNoEntity, opener = nullptr;
        }
        // And whoever comes to a flame, or to a gate with a valve of its own, has to turn that first, or the one that turns it.
        if (const Entity* flame = key || opener ? nullptr : world_->get(wayFlame_)) {
            const Entity *gate = Openers::gateOf(*world_, *flame), *valve = world_->get(wayValve_);
            const Aabb box = gate ? solids_->boxOf(gate->id) : Aabb();
            const std::vector<Aabb> on = guide_.closed();
            if (!gate) wayFlame_ = wayValve_ = kNoEntity;
            else if (valve && world_->promptOf(*valve) && box.valid() && std::any_of(on.begin(), on.end(), [&](const Aabb& b) { return b.overlaps(box); })) opener = valve;
        }
        // What stands in the way right here comes before all that.
        if (std::exchange(barsFor_, o.entity) != o.entity) bars_.clear();
        for (size_t i = 0; i < bars_.size(); ++i) {
            const Aabb box = solids_->boxOf(bars_[i].id);
            const Entity* bar = world_->get(bars_[i].id);
            const EntityId by = bar && bar->present() && box.valid() && lengthSq(box.min - bars_[i].box.min) + lengthSq(box.max - bars_[i].box.max) < 1 ? openerOfBar(bars_[i].id) : kNoEntity;
            if (by == kNoEntity) bars_.resize(i);
            else opener = world_->get(by), key = nullptr;
        }
        // What has to be shot is not walked up to, whatever it is for.
        if (const Entity* const shot = key || opener ? nullptr : world_->get(o.entity); shot && Openers::isShot(*world_, *shot)) opener = shot;
        if (!key && !opener) opener = toUseAt(o);
        // A screen that is not on yet: first whatever switches it on. And what only passes something on, once a group has
        // fallen, say: to them, or to what brings them.
        if (const Entity* e = key || opener || trap ? nullptr : world_->get(o.entity); e && !world_->promptOf(*e) && (e->className == "idGuiEntity" || (e->className.compare(0, 9, "idTarget_") == 0 && !e->clip))) opener = world_->get(openerOf(*e));
        wayOpener_ = opener ? opener->id : trap ? trap->id : kNoEntity;
        if (opener) key = opener;
        if (key) way_ = wayTo_ = opener && opener->clipBounds.valid() ? opener->clipBounds.center() : key->origin;
        // Or a trigger that one only gets into by climbing.
        if (opener && opener->className == "idTrigger" && opener->clipBounds.valid())
            for (const Ladder& l : solids_->ladders())
                if (const Aabb& box = opener->clipBounds; box.min.z > l.foot.z + 20 && box.min.z < l.box.max.z && l.box.min.x - kBody < box.max.x && l.box.max.x + kBody > box.min.x && l.box.min.y - kBody < box.max.y && l.box.max.y + kBody > box.min.y) {
                    rungs = &l, foot = l.foot, onLadder = {l.box.center().x, l.box.center().y, std::min(box.center().z, l.box.max.z)};
                    way_ = wayTo_ = foot;
                    break;
                }
        if (key) plan();
        // On the way there may be another gate, right here, which has to be opened before.
        EntityId shotAt = kNoEntity;  // the gate that this one opens, if it is not the first
        for (int n = 0; n < 3 && opener; ++n) {
            const Entity* gate = nullptr;
            const Entity* const first = openerOnTheWay(&gate);
            if (!first || first == opener) break;
            shotAt = gate->id;
            key = opener = first, wayOpener_ = first->id;
            way_ = wayTo_ = first->clipBounds.valid() ? first->clipBounds.center() : first->origin, plan();
        }
        // From where that is shot the gate itself may be a good way off.
        if (const Entity *bomb = world_->get(wayBomb_), *gate = world_->get(wayBombGate_); opener && !Openers::isShot(*world_, *opener) && bomb && gate && Openers::isBomb(*world_, *bomb) && gate->present() && !behindIt_[wayBombGate_].count(wayBomb_))
            key = opener = bomb, wayOpener_ = wayBomb_, shotAt = wayBombGate_, way_ = wayTo_ = bomb->origin, plan();
        if (opener && Openers::isBomb(*world_, *opener)) wayBomb_ = opener->id, wayBombGate_ = shotAt == kNoEntity ? wayDoor_ : shotAt;
        // A core is shot, often from this side of the very field that it feeds: to where it can be seen from, and once
        // it can, straight at it.
        if (opener) keepCount();  // the gun in the hand counts its rounds itself
        const Entity* rounds = opener && Openers::isTarget(*world_, *opener) ? world_->get(shotFor(*opener).lying) : nullptr;
        if (!rounds && opener && !driving() && (Openers::shot(*opener) || Openers::isShot(*world_, *opener))) rounds = world_->get(lastRounds(*opener));
        if (const Entity* const store = key || opener || driving() ? nullptr : world_->get(o.entity); store && store->className == "idTrigger_RcBombcar_Damage" && store->activatable) rounds = world_->get(lastBombCar(*store));
        if (rounds) {
            // First what it is shot with.
            key = opener = rounds, wayOpener_ = rounds->id;
            way_ = wayTo_ = rounds->origin, plan();
            getsToRounds(*rounds);
        }
        // Some triggers also want him to look somewhere: once he is in one, that way.
        if (const Entity* const sees = opener ? opener : key ? nullptr : world_->get(o.entity); sees && sees->className == "idTrigger_Facing" && sees->clipBounds.valid() && !driving()) {
            const Vec3 feet = motion_.feet;
            const Entity* const at = world_->find(sees->fields.text("facingTarget"));
            if (at && sees->clipBounds.overlaps({feet - Vec3{kBody, kBody, 0}, feet + Vec3{kBody, kBody, kStandHeight}})) {
                guide_.follow({feet, at->origin}, ground);
                wayOnto_.reset(), wayLever_ = kNoEntity, way_ = wayTo_ = at->origin;
                return;
            }
        }
        if (opener && Openers::isShot(*world_, *opener)) {
            if (const std::optional<Vec3> at = coreInView(*opener, playerEye()); at && !driving() && !inFire(motion_.feet)) {
                guide_.follow({motion_.feet, opener->origin}, ground);
                wayOnto_.reset(), wayLever_ = kNoEntity, way_ = wayTo_ = *at;
                return;
            }
            const std::vector<Vec3>& line = guide_.line();
            bool open = guide_.known() && !locks.on(line, false);
            for (const Aabb& b : guide_.closed())
                for (size_t i = 1; i < line.size() && open; ++i) open = !FloorWay::crosses(line[i - 1], line[i], b);
            const bool bomb = Openers::isBomb(*world_, *opener);
            if (!open || bomb) {
                const std::optional<Vec3> from = viewOf(*opener);
                if (from) way_ = wayTo_ = *from, plan();
                // Of several that do the same, one that can be hit from here.
                else if (bomb && wayBombGate_ != kNoEntity) behindIt_[wayBombGate_].insert(opener->id);
            }
        }
        // The floor of the characters may have gaps where a person just walks on, and its paths go through every door.
        const bool dead = !guide_.known() || locks.on(guide_.line(), true);
        const EntityId neverOpens = dead ? locks.doorOn(guide_.line(), true) : kNoEntity;
        // Or the way leads through what else is closed, perhaps for good, and the player may climb over rubble instead.
        std::vector<Aabb> now = guide_.known() ? guide_.closed() : std::vector<Aabb>();
        // Whoever stands before something slanted is within its box, which the guide then takes for no obstacle.
        if (guide_.known())
            for (const Aabb& b : narrow) {
                const Vec3 at = motion_.feet;
                if (at.x < b.min.x || at.x > b.max.x || at.y < b.min.y || at.y > b.max.y || at.z + kBody < b.min.z || at.z > b.max.z) continue;
                const FloorWay::Shut it{b, true, solids_->askew(solids_->ownerOf(b))};
                const std::vector<Vec3>& line = guide_.line();
                for (size_t i = 1; it.thing.shape && i < line.size(); ++i)
                    if (FloorWay::meets(line[i - 1], line[i], it, false)) {
                        now.push_back(b);
                        break;
                    }
            }
        // Or in the hollow of a slab, whose pieces are then all behind him or beside him.
        bool hollow = false;
        if (guide_.known())
            for (const EntityId id : untouched) {
                const Aabb b = solids_->boxOf(id);
                const Vec3 at = motion_.feet;
                if (!solids_->stays(id) || at.x < b.min.x || at.x > b.max.x || at.y < b.min.y || at.y > b.max.y || at.z + kBody < b.min.z || at.z > b.max.z) continue;
                const FloorWay::Shut it{b, true, solids_->askew(id, true)};
                const std::vector<Vec3>& line = guide_.line();
                for (size_t i = 1; it.thing.shape && i < line.size(); ++i)
                    if (FloorWay::meets(line[i - 1], line[i], it, false)) {
                        now.push_back(b), hollow = true;
                        break;
                    }
            }
        if (!hollow) hollow_ = 0;
        // The ground search knows nothing of what stands on the ground: what its way ran into just now.
        if (wayBlocked_ != kNoEntity) now.push_back(solids_->boxOf(wayBlocked_));
        std::vector<Aabb> still = narrow;
        for (const EntityId id : blockers_) still.push_back(solids_->boxOf(id));
        std::set<EntityId> of;
        const std::vector<FloorWay::Shut> lifts = liftsAbove(of);
        for (std::vector<Aabb>* boxes : {&now, &still}) boxes->erase(std::remove_if(boxes->begin(), boxes->end(), [&](const Aabb& b) { return aroundMovingLift(b) || (!of.empty() && of.count(solids_->ownerOf(b))); }), boxes->end());
        wholeGates(now, still);
        std::vector<Aabb> closed = staysShut_.look(now, still, wayTo_, motion_.feet, 0.5f);
        // What only opens from the other side is closed before anybody has stood there.
        for (const Aabb& b : openFromBehind(now, o.entity))
            if (std::none_of(closed.begin(), closed.end(), [&](const Aabb& c) { return lengthSq(c.min - b.min) + lengthSq(c.max - b.max) < 1; })) closed.push_back(b);
        wayBlocked_ = kNoEntity;
        const bool round = !closed.empty();
        // The search for a way round may take long: a switch for it is worth the way.
        // And it may be without power at first, so that is asked again.
        barsWait_ = round ? barsWait_ + 1 : 0;
        if ((closed.size() != std::exchange(barsLooked_, closed.size()) || barsWait_ % kBarSeen == 0) && round && bars_.size() < 5)
            if (const EntityId id = switchedOff(closed); id != kNoEntity) bars_.push_back({id, solids_->boxOf(id)});
        // Something large that stands askew has a box that the player is within already: that counts as open. But it holds up.
        barSeen_ = ahead != kNoEntity && !of.count(ahead) && !aroundMovingLift(solids_->boxOf(ahead)) && ahead == std::exchange(barAhead_, ahead) ? barSeen_ + 1 : 0;
        if (barSeen_ > 0 && barSeen_ % kBarSeen == 0 && bars_.size() < 5 && std::none_of(bars_.begin(), bars_.end(), [&](const Bar& b) { return b.id == ahead; }) && openerOfBar(ahead) != kNoEntity) bars_.push_back({ahead, solids_->boxOf(ahead)});
        // To a store of bombs the bomb car goes, through where nobody walks.
        const Entity* goal = world_->get(o.entity);
        // What did not go from afar may well go from close by.
        if (wayNoCar_ != kNoEntity && length(motion_.feet - wayNoCarFrom_) > kCarAgain && length(wayTo_ - motion_.feet) < kCarGoal) wayNoCar_ = kNoEntity;
        const bool store = !key && goal && goal->className == "idTrigger_RcBombcar_Damage", car = store && wayNoCar_ != o.entity;
        // Or they lead a long way round, as they have a gap where the player just walks through.
        const float known = dead ? 0 : guide_.length();
        const bool long_ = !dead && !car && known > kLongRound && known > 4 * length(wayTo_ - motion_.feet);
        // Once a much shorter one is found it stays, although from elsewhere the other may look less long.
        const bool shorter = wayShort_ && lengthSq(wayShortTo_ - wayTo_) < 1, detour = !round && (long_ || (shorter && !dead && !car));
        // Mutants climb down shafts that nobody else survives.
        const bool plunge = !dead && !round && !car && plunges(guide_.line());
        // Or they lead through what is a wall for the player.
        const bool walled = !dead && !car && throughWall(guide_.line());
        bool framed = false;
        for (size_t i = 1; i < guide_.line().size() && !framed; ++i) framed = std::fabs(guide_.line()[i].z - guide_.line()[i - 1].z) < 100 && std::any_of(lifts.begin(), lifts.end(), [&](const FloorWay::Shut& l) { return FloorWay::meets(guide_.line()[i - 1], guide_.line()[i], l, false); });
        const bool boards = (framed || walled) && !dead && !car && !round && !plunge && wayAboard(lifts, of);
        if (boards) wayBlocked_ = kNoEntity;
        else if (dead || car || round || detour || plunge || walled || framed || locks.on(guide_.line(), false)) {
            std::vector<FloorWay::Shut> all = locks.shut;
            // Where all who open it stand behind it, nobody waits for them: he may get there with a jump, and else it is as before.
            for (size_t k = 0; k < locks.doors.size(); ++k) {
                const EntityId id = locks.doors[k];
                const auto by = behindIt_.find(id);
                all[k].forGood |= byGoal_.count(id) > 0;
                if (all[k].forGood || by == behindIt_.end() || by->second.empty() || openerOf(*world_->get(id)) != kNoEntity) continue;
                all[k].forGood = true;
                // Whom the way through there led to for another door, that now has to be found out anew.
                if (allBehind_.insert(id).second)
                    for (auto& [other, those] : behindIt_)
                        if (!allBehind_.count(other)) those.clear();
            }
            for (const Aabb& leaf : locks.open) all.push_back({leaf, false});
            if (key)
                for (const auto& k : locks.keys) all.push_back({k.first, false});
            // On the way for the car, what somebody opens is not closed for good.
            // A gate may have a hundred pieces, and to find out takes long: once for each gate.
            std::map<EntityId, bool> opened;
            const auto opens = [&](const Aabb& b) {
                const Entity* const it = car ? world_->get(solids_->ownerOf(b)) : nullptr;
                if (!it) return false;
                const auto [known, fresh] = opened.try_emplace(it->id);
                if (fresh) known->second = openerOf(*it) != kNoEntity;
                return known->second;
            };
            // Boards are shot to pieces, though not where the way round is short.
            const auto breaks = [&](const Aabb& b) {
                const Entity* const it = driving() || car ? nullptr : world_->get(solids_->ownerOf(b));
                return it && ((it->className == "idProp_Breakable" && it->fields.number("health") > 0) || it->className == "idDamageableEntity");
            };
            // What never moves the search knows as ground, which one may get over.
            for (const Aabb& b : closed)
                if (!solids_->stays(solids_->ownerOf(b))) all.push_back({b, !opens(b) && !breaks(b), solids_->askew(solids_->ownerOf(b))});
            for (const EntityId id : untouched)
                if (!solids_->stays(id)) all.push_back({solids_->boxOf(id), true, solids_->askew(id, true)});
            // A gate that keeps the player out does not open for the car either, so he need not stand before it first.
            if (std::exchange(carShutFor_, o.entity) != o.entity) carShut_.clear();
            if (car)
                for (const Aabb& b : carShut_)
                    if (solids_->ownerOf(b) != kNoEntity) all.push_back({b, !opens(b), solids_->askew(solids_->ownerOf(b))});
            // Nobody goes through steam and fire who can go round it. Some of it comes and goes, but the way need not.
            for (const EntityId id : world_->ofClass("idTrigger_Hurt"))
                if (const Entity& e = *world_->get(id); mayBurn(e)) all.push_back({e.clipBounds, false});
            all.insert(all.end(), lifts.begin(), lifts.end());
            // What a shorter way was found to lead through, and nobody gets through.
            if (lengthSq(shortShutTo_ - wayTo_) > 1) shortShut_.clear(), shortShutTo_ = wayTo_;
            for (const EntityId id : shortShut_)
                if (const Entity* const e = world_->get(id); e && e->present() && solids_->boxOf(id).valid()) all.push_back({solids_->boxOf(id), true, solids_->askew(id)});
            // One can talk to somebody over a counter or a fence.
            const bool behind = !key && goal && isFriendly(*goal);
            // What hangs on a pillar or on a wall is reached from the floor beside it.
            const NavHit beside = !round && !plunge && !opener && !car ? NavHit() : assets_.nav.nearest(wayTo_, 200);
            // The level's own ladders it knows.
            FloorWay::Links links = world_->passages();
            const std::vector<Ladder>& ladders = solids_->ladders();
            for (size_t i = assets_.solids.ladders().size(); i < ladders.size(); ++i) links.push_back({ladders[i].foot, ladders[i].landing, 48});
            floorWay_->seek(assets_.solids, beside ? beside.position : wayTo_, links, all, car ? FloorWay::To::ByCar : store || behind ? FloorWay::To::Near : FloorWay::To::There, solids_.get());
            std::vector<Vec3> line = floorWay_->way(motion_.feet);
            if (car && line.empty() && !floorWay_->seeking()) wayNoCar_ = o.entity, wayNoCarFrom_ = motion_.feet;  // something has to open first
            const bool found = !line.empty();
            // Also while it is only asked again for the car, or he would turn back each time.
            if (line.empty()) line = floorWay_->meanwhile(motion_.feet);
            // He slipped in between, and only a jump at the right place gets him out. Whoever does not find it stands there for good.
            // The search is right beside him all the while, but gets no nearer.
            const auto fits = [&](Vec3 at) {
                Vec3 other;
                bool stuck = false;
                return !solids_->freePlace(Mover::Player, tuning_.capsule, at, world_->player(), other, &stuck) && !stuck;
            };
            Vec3 to;
            if (!line.empty() || !hollow || !floorWay_->nearest(motion_.feet, kOutOfHollow, to)) hollow_ = 0;
            else if (!hollow_) hollow_ = ticks_;
            else if (ticks_ - hollow_ > kInHollow && playerAlive() && !driving() && !seat_ && ride_.empty() && floorWay_->nearest(motion_.feet, kOutOfHollow, to, fits)) {
                hollow_ = 0;
                log("out of the hollow to " + std::to_string(int(to.x)) + " " + std::to_string(int(to.y)) + " " + std::to_string(int(to.z)));
                placePlayer(to, yaw_);
                news_.push_back({"", "You were stuck there. You are out again.", 5});
                return wayKnown_ = false, guide_.clear();
            }
            if (detour && !plunge && !locks.on(guide_.line(), false)) {
                float far = 0;
                bool falls = false;  // that is for where nothing else leads
                for (size_t i = 1; i < line.size(); ++i) {
                    const Vec3 d = line[i] - line[i - 1];
                    far += length(d), falls |= -d.z > std::max(kShortDrop, 1.2f * length(Vec3{d.x, d.y, 0}));
                }
                if (falls || far * (shorter ? 1.1f : 2.0f) > known || locks.on(line, false)) line.clear();
                // Nor is it shorter through a rock, unless the search that knew of it found nothing round it. What moves may well open when he comes.
                else if (const EntityId in = blockedBy(line); in != kNoEntity && world_->get(in)->className != "idMover" && !doorOf(world_->get(in)) &&
                                                             (std::find(shortShut_.begin(), shortShut_.end(), in) == shortShut_.end() || !found)) {
                    line.clear(), wayShort_ = false;
                    if (std::find(shortShut_.begin(), shortShut_.end(), in) == shortShut_.end()) shortShut_.push_back(in);
                } else if (!line.empty()) wayShort_ = true, wayShortTo_ = wayTo_;
            }
            // Whoever follows the long one meanwhile only has to come back.
            if (long_ && lengthSq(wayCheckedTo_ - wayTo_) > 1) wayCheckedTo_ = wayTo_, wayChecks_ = ticks_ + kChecks;
            if (known > kRoundAll && long_ && line.empty() && floorWay_->seeking() && ticks_ < wayChecks_) return wayKnown_ = false, guide_.hide();
            if (!key && (wayKey_ = locks.keyFor(line)) != kNoEntity) wayKeyFor_ = o.entity;
            // Meanwhile, or if there is no other way: up to the door, which may open by then.
            if (dead || (line.size() > 1 && (car || round || plunge || !locks.on(line, false)))) guide_.follow(line, ground);
            // Right before what is shut the paths may know no way round it, though they do from some steps away. Until the search is through.
            if (!round || dead || car || key || line.size() > 1 || !floorWay_->seeking()) aside_.reset();
            else {
                const auto past = [this, locks, closed](const WayGuide& by) {
                    const std::vector<Vec3>& way = by.line();
                    if (!by.known() || locks.on(way, true) || throughWall(way)) return false;
                    for (size_t i = 1; i < way.size(); ++i)
                        if (std::any_of(closed.begin(), closed.end(), [&](const Aabb& b) { return FloorWay::crosses(way[i - 1], way[i], b); })) return false;
                    return true;
                };
                constexpr int kForgets = 30 * 60;  // ticks. Something may have opened by then
                const bool other = lengthSq(asideTo_ - wayTo_) > 1, leadsPast = past(guide_);
                if (leadsPast || other || (aside_ && length(*aside_ - motion_.feet) < kBody * 2)) aside_.reset(), asideTo_ = wayTo_;
                if (other || length(asideFrom_ - motion_.feet) > kBody * 2 || ticks_ - asideSince_ > kForgets) asideTried_ = 0, asideFrom_ = motion_.feet, asideSince_ = ticks_;
                if (other) asideGuide_ = guide_, asideGuide_.rested();  // what it knows of the level
                if (!leadsPast) {
                    if (aside_) guide_.follow(asideGuide_.line(), ground), guide_.begin(motion_.feet, {*aside_}, ground);
                    // Each takes a whole search, so it is one each time, in a step of its own, and none again that led nowhere.
                    askAside_ = [this, past, ground, shut, firm, narrow, parked, walls] {
                        const std::optional<Vec3> at = aside_ ? aside_ : stepsAside();
                        aside_.reset();
                        if (!at) return;
                        asideGuide_.locked(shut, firm);
                        asideGuide_.plan(assets_.roads, assets_.nav, *at, wayTo_, driving(), ground, solids_->ladders(), narrow, parked, walls);
                        if (past(asideGuide_)) aside_ = at;
                    };
                }
            }
            if (car) shutForCar(line);
            if ((dead || round || plunge) && line.size() > 1) wayBlocked_ = blockedBy(line);
            wayNone_ |= dead && !key && !car && !floorWay_->seeking() && line.empty();
            // Of several ways out one may stay locked this time: then another.
            if (neverOpens != kNoEntity && !key && !car && goal && goal->className == "idVolume_ShowGui_Leveltransition")
                if (const std::vector<Vec3> found = floorWay_->way(motion_.feet); found.empty() ? !floorWay_->seeking() : locks.on(found, true))
                    options_.story->exitIsBarred(goal->id, neverOpens);
            if (!key && !car && !detour && !floorWay_->seeking() && line.empty()) wayDoor_ = locks.doorOn(guide_.line()), wayDoorFor_ = o.entity;
            if (!key && line.size() > 1) wayDoor_ = locks.doorOn(line), wayDoorFor_ = o.entity, wayDoorBox_ = {};
            const auto byGoal = [&](EntityId id) { return id != kNoEntity && o.entity != kNoEntity && openerOf(*world_->get(id)) == o.entity; };
            // Right before something that is known to be opened nobody waits for the search, which takes long in a large level.
            if (!key && wayDoor_ == kNoEntity && round && !dead && !car && !detour && line.empty() && floorWay_->seeking())
                if (const Entity* gate = nullptr; openerOnTheWay(&gate, true) && !byGoal(gate->id) && !(behind_.count(gate->id) && behind_.at(gate->id).from)) wayDoor_ = gate->id, wayDoorBox_ = solids_->boxOf(gate->id), wayDoorFor_ = o.entity;
            // The way over the ground leads through a gate only where none leads round it.
            if (!key && wayDoor_ == kNoEntity && round && !dead)
                for (size_t i = 1; i < line.size() && wayDoor_ == kNoEntity; ++i)
                    for (const Aabb& b : closed)
                        if (FloorWay::crosses(line[i - 1], line[i], b) && (!car || opens(b)) && !breaks(b) && !byGoal(solids_->ownerOf(b)) && (wayDoor_ = solids_->ownerOf(b)) != kNoEntity) {
                            wayDoorBox_ = solids_->boxOf(wayDoor_), wayDoorFor_ = o.entity;
                            break;
                        }
            // Or something else that a script puts there and takes away, such as a gate or a flame. That the way leads
            // through it means that there is none round it; so does that none was found.
            const std::vector<Vec3>& through = dead ? line : guide_.line();
            if (!key && wayDoor_ == kNoEntity && (dead || (round && !car && !detour && !floorWay_->seeking() && line.empty())))
                for (const EntityId id : blockers_) {
                    const Aabb box = solids_->boxOf(id);
                    const auto same = [&](const Aabb& b) { return lengthSq(b.min - box.min) + lengthSq(b.max - box.max) < 1; };
                    if (std::none_of(closed.begin(), closed.end(), same) || byGoal(id)) continue;
                    for (size_t i = 1; i < through.size() && wayDoor_ == kNoEntity; ++i)
                        if (FloorWay::crosses(through[i - 1], through[i], box)) wayDoor_ = id, wayDoorBox_ = box, wayDoorFor_ = o.entity;
                }
        }
    }
    // In open country only the floor of the characters is known, and it may lead into a house by nothing but a door that
    // never opens, while the player walks round to the other one.
    else if (!driving() && guide_.known() && lengthSq(wayTo_ - motion_.feet) < kRoundHouse * kRoundHouse && locks.on(guide_.line(), true)) {
        std::vector<FloorWay::Shut> all = locks.shut;
        for (const Aabb& leaf : locks.open) all.push_back({leaf, false});
        for (const EntityId id : blockers_)
            if (!solids_->stays(id)) all.push_back({solids_->boxOf(id), true, solids_->askew(id)});
        const NavHit beside = assets_.nav.nearest(wayTo_, 200);
        const Entity* const goal = world_->get(o.entity);
        floorWay_->seek(assets_.solids, beside ? beside.position : wayTo_, world_->passages(), all, goal && isFriendly(*goal) ? FloorWay::To::Near : FloorWay::To::There, solids_.get());
        std::vector<Vec3> line = floorWay_->way(motion_.feet);
        if (line.empty()) line = floorWay_->meanwhile(motion_.feet);
        if (line.size() > 1 && !locks.on(line, true)) guide_.follow(line, ground);
    }
    // What opens it is no use on the other side of it: then whoever sets that off.
    if (std::find(locks.doors.begin(), locks.doors.end(), wayDoor_) != locks.doors.end() && wayOpener_ != kNoEntity && guide_.known() && (!floorWay_->seeking() || floorWay_->way(motion_.feet).size() > 1) && !Openers::isShot(*world_, *world_->get(wayOpener_))) {
        const std::vector<Vec3>& line = guide_.line();
        bool behind = false;
        for (size_t k = 0; k < locks.doors.size(); ++k)
            for (size_t i = 1; locks.doors[k] == wayDoor_ && i < line.size() && !behind; ++i) behind = FloorWay::crosses(line[i - 1], line[i], locks.shut[k].box);
        if (behind) behindIt_[wayDoor_].insert(wayOpener_);
    }
    // Up to a field that nobody knows how to open, and not into it.
    if (!locks.fields.empty() && guide_.known()) {
        std::vector<Vec3> line = guide_.line();
        for (size_t i = 1; i < line.size(); ++i) {
            const Vec3 from = line[i - 1], d = line[i] - from;
            const float far = length(d);
            const auto into = [&](float t) {
                return std::any_of(locks.fields.begin(), locks.fields.end(), [&](const std::pair<Aabb, EntityId>& f) {
                    const Aabb& b = f.first;
                    if (!FloorWay::crosses(from, from + d * t, b)) return false;
                    // One that is slanted leaves most of its box free.
                    const Entity* const field = world_->get(f.second);
                    if (const Vec3 waist{0, 0, 45}; field && field->clip && std::min(b.max.x - b.min.x, b.max.y - b.min.y) > kSlantedField) return field->clip->crosses(field->origin, field->axis, from + waist, from + d * t + waist);
                    // Whoever stands right beside it may well go away from there, and it need not fill its box.
                    if (!FloorWay::crosses(from, from, b)) return true;
                    TraceHit hit;
                    const Vec3 up{0, 0, 45};
                    return solids_->trace(from + up, from + d * t + up, kContentsSolid | kContentsPlayerClip, hit) && b.overlaps({hit.position - Vec3{8, 8, 8}, hit.position + Vec3{8, 8, 8}});
                });
            };
            if (far < 1 || !into(1)) continue;
            float t = 0;
            while (t < 1 && !into(t + 16 / far)) t += 16 / far;
            line.resize(i), line.push_back(from + d * std::max(0.0f, t - kBeforeField / far));
            guide_.follow(line, ground);
            // Known from afar, so nobody has to drive up to it first.
            if (const Vec3 at = line.back(); !assets_.roads.empty() && !wayToCar_ && shutRoad_.by == kNoEntity && length(at - fieldAsked_) > 100) fieldAsked_ = at, shutRoad_ = shutOnRoad(at, wayTo_, kStraightTo);
            break;
        }
    }
    // No way on, and the goal is far away all the same: the road goes on behind something that is shut.
    if (!wayToCar_ && !assets_.roads.empty() && guide_.known() && guide_.length() < kRoadEnds && length(wayTo_ - motion_.feet) > kNoDrive && shutRoad_.by == kNoEntity) shutRoad_ = shutOnRoad(motion_.feet, wayTo_, kStraightTo);
    // Or through what is part of the level and stands there for good, like the back door of a garage: if another way gets
    // there, that. Seen from afar, so that nobody has to turn round before it.
    if (!wayToCar_ && !assets_.roads.empty() && guide_.known() && shutRoad_.by == kNoEntity && length(motion_.feet - wallAsked_) > (driving() ? 500 : 100)) {
        wallAsked_ = motion_.feet;
        ShutRoad wall = shutOnRoad(motion_.feet, wayTo_, kShutAhead);
        if (const Entity* const by = world_->get(wall.by); by && by->className == "idDynamicEntity" && shutWalls_.size() < kShutWalls) {
            // All of it, or the next way leads through another part.
            if (wall.pieces.size() == 1)
                for (const Aabb& box : solids_->obstacles(Mover::Player))
                    if (solids_->ownerOf(box) == wall.by && lengthSq(box.min - wall.pieces[0].min) > 1) wall.pieces.push_back(box);
            shutWalls_.push_back(std::move(wall));
            if (roadEffort(motion_.feet, wayTo_, driving()) > kRoundAWall) shutWalls_.pop_back();
            else log("the road is shut by " + by->name), wallAsked_ = {1e9f, 0, 0};  // there may be another one on the way round
        }
    }
    // Before a closed gate in the open: to what opens it. In a vehicle, too, as one has to get off there.
    if (!assets_.roads.empty()) {
        // Up on a platform the vehicle has to be brought down first; the roads are all below.
        bool rides = false;
        const Entity* const target = world_->get(o.entity);
        const Vec3 aim = target ? target->origin : wayTo_;
        const Entity* const down = driving() || wayToCar_ ? liftDown(aim, rides) : nullptr;
        if (rides) return wayToCar_ = wayKnown_ = false, wayOpener_ = kNoEntity, guide_.clear();
        const Entity *gate = wayToCar_ || down ? nullptr : gateAhead(), *opener = nullptr;
        // To look for that takes a while, so only once for each.
        if (gate && gate->id != wayGate_) wayGate_ = gate->id, wayGateKey_ = openers_.find(*world_, *gate, motion_.feet);
        if (gate) opener = world_->get(wayGateKey_);
        if (down) opener = down, wayToCar_ = false;
        const bool there = opener && opener->present() && world_->promptOf(*opener);
        wayOpener_ = there ? opener->id : kNoEntity;
        // Or a lift that left without him, perhaps with his vehicle on it.
        const std::vector<Vec3>& line = guide_.line();
        // A road below or above the goal does not lead there.
        const bool reached = guide_.known() && !line.empty() && std::fabs(line.back().z - wayTo_.z) < 300 && std::fabs(guide_.roadEnd().z - wayTo_.z) < 300;
        // Nor does anybody need a lift to what is right here, which has no way that would be known.
        const Vec3 off = wayTo_ - motion_.feet;
        float now = reached ? guide_.length() / 1.5f : length(off) < kStraightTo && std::fabs(off.z) < 150 ? length(off) : FLT_MAX;
        const Entity* call = there || down || driving() ? nullptr : liftTo(wayTo_, now);
        if (call) opener = call, wayOpener_ = call->id;
        if (call && world_->promptOf(*call)) liftCalled_ = {call->id, uint64_t(ticks_)};
        if (there || call) {
            way_ = wayTo_ = opener->origin;
            // Straight there, unless something is between.
            const float left = length(wayTo_ - motion_.feet);
            Vec3 before = left > kTakeReach ? lerp(wayTo_, motion_.feet, 0.8f * kTakeReach / left) : motion_.feet;
            const bool straight = left <= kStraightTo && walksTo([this](Vec3 a, Vec3 b, TraceHit& hit) { return solids_->trace(a, b, kContentsSolid | kContentsPlayerClip, hit); }, motion_.feet, before);
            if (!straight) plan();
            if (straight || !guide_.known()) guide_.follow({motion_.feet, wayTo_}, ground);
        }
    }
    if (rungs && guide_.known() && lengthSq(wayTo_ - foot) < 1) {
        std::vector<Vec3> up = guide_.line();
        if (!up.empty() && lengthSq(up.back() - foot) < 80 * 80) up.push_back(onLadder), guide_.follow(up, ground), way_ = wayTo_ = onLadder;
    }
    // Onto what stands before him, and not up to it: the deck of a lift is an obstacle to the paths, and its switch is on it.
    if (const Entity* on = world_->get(wayOpener_); on && !driving() && assets_.roads.empty() && guide_.known() && on->className == "idTrigger" && on->clipBounds.valid() && !world_->promptOf(*on) && !Openers::isShot(*world_, *on)) {
        const Aabb& pad = on->clipBounds;
        const auto onto = [&](Vec3 from, Vec3& to) {
            to = {pad.center().x, pad.center().y, from.z};
            const float left = length(to - from);
            return left > 1 && left < kOnDeck && from.z > pad.min.z - 60 && from.z < pad.max.z && walksTo([this](Vec3 a, Vec3 b, TraceHit& hit) { return solids_->trace(a, b, kContentsSolid | kContentsPlayerClip, hit); }, from, to, wayFits());
        };
        std::vector<Vec3> line = guide_.line();
        const Vec3 end = line.back();
        // From here, or from where that way ends. Its first bit may lead back.
        if (Vec3 to; onto(motion_.feet, to)) guide_.follow({motion_.feet, to}, ground), wayTo_ = to;
        else if (!pad.overlaps({end - Vec3{kBody, kBody, 0}, end + Vec3{kBody, kBody, kStandHeight}}) && onto(end, to)) line.push_back(to), guide_.follow(line, ground), wayTo_ = to;
    }
    // The lever of the lift he stands on, that the paths know nothing of.
    if (const Entity* lever = world_->get(wayOpener_); lever && floor && assets_.roads.empty() && !driving() && !guide_.known()) {
        const Aabb deck = solids_->boxOf(floor->id);
        const Vec3 at = lever->origin;
        if (deck.valid() && lengthSq(at - wayTo_) < 1 && at.x > deck.min.x - kBody && at.x < deck.max.x + kBody && at.y > deck.min.y - kBody && at.y < deck.max.y + kBody && at.z > motion_.feet.z - 20 && at.z < motion_.feet.z + 2 * kStandHeight)
            guide_.follow({motion_.feet, {at.x, at.y, motion_.feet.z}}, ground);
    }
    // Whoever has to die stands where nobody gets to, and too far away to be hit: up to the door that he keeps shut, or to below him.
    if (const Bandit* const man = assets_.roads.empty() && !assets_.nav.empty() && !guide_.known() && !driving() ? wayMan() : nullptr; man && length(man->feet() - motion_.feet) >= kShotFrom) {
        const Vec3 feet = motion_.feet, at = man->feet(), back = normalize(Vec3{feet.x - at.x, feet.y - at.y, 0}, {1, 0, 0});
        std::vector<Vec3> places;
        if (const Aabb door = solids_->boxOf(wayDoor_); wayDoor_ != kNoEntity && door.valid()) places.push_back({door.center().x, door.center().y, door.min.z});
        for (const float off : {0.0f, 300.0f, 600.0f}) places.push_back({at.x + back.x * off, at.y + back.y * off, feet.z});
        for (size_t i = 0; i < places.size() && !guide_.known(); ++i) wayTo_ = places[i], plan();
        if (!guide_.known()) wayTo_ = at;
    }
    // Indoors a straight line through the walls would only mislead.
    // On a lift under way he cannot follow it anywhere, and it tells how far there is to go.
    if (assets_.roads.empty() && !assets_.nav.empty() && !guide_.known()) {
        guide_.hide(), wayLever_ = kNoEntity, wayOnto_.reset();
        // The way out behind him is no use to whoever has jumped down from there: then another one.
        if (const Entity* const out = world_->get(o.entity); out && wayNone_ && wayStill_ && playerGrounded() && wayDoor_ == kNoEntity && wayOpener_ == kNoEntity && !driving() && out->className == "idVolume_ShowGui_Leveltransition")
            options_.story->exitIsBarred(out->id, kNoEntity, motion_.feet);
        // But whoever has to die is only to be hit, and may stand where nobody gets to.
        if (const Bandit* const man = wayMan(); man && length(man->feet() - motion_.feet) < kShotFrom) way_ = man->chest(), wayTo_ = man->feet();
        else if (wayStill_ || driving()) wayKnown_ = false;
        return;
    }
    const auto onRoad = [&] { return guide_.aheadOnRoad(motion_.feet, kRoadAhead, std::max(kRoadAhead, kLooksAhead * std::fabs(car_->vehicle.speed()))); };
    if (length(wayTo_ - motion_.feet) > kNearGoal || (!driving() && guide_.known())) way_ = (driving() ? onRoad() : wayAhead(kWalkAhead)) + Vec3{0, 0, 40};
    wayOnto_.reset();
    wayLever_ = driving() ? kNoEntity : leverOnTheWay(wayOnto_);
    if (wayLever_ != kNoEntity) way_ = gripOf(*world_->get(wayLever_));
    else if (wayOnto_) way_ = *wayOnto_ + Vec3{0, 0, 40};
}

// A gate may be made of many slats, and the way leads now through these and now through those. What belongs to the same
// thing, or is moved by the same function of the script, is closed as one.
void Game::wholeGates(std::vector<Aabb>& closed, const std::vector<Aabb>& all) const {
    std::set<EntityId> owners, looked;
    std::set<std::string> functions;
    const auto& known = openers_.functions();
    for (const Aabb& b : closed)
        // Only what opens at all: a large piece of a building has dozens of parts, and most of them are in nobody's way.
        if (const Entity* e = world_->get(solids_->ownerOf(b)); e && looked.insert(e->id).second && (e->className == "idMover" || openers_.scripted(*world_, *e) || openerOf(*e) != kNoEntity) && owners.insert(e->id).second)
            if (const auto f = known.find(lowerName(e->name)); f != known.end()) functions.insert(f->second.begin(), f->second.end());
    if (owners.empty()) return;
    for (const auto& [name, by] : known)
        if (!functions.empty() && std::any_of(by.begin(), by.end(), [&](const std::string& f) { return functions.count(f) > 0; }))
            if (const Entity* e = world_->find(name)) owners.insert(e->id);
    // Whose each one is takes a while to find out, and most are nowhere near these.
    std::vector<Aabb> theirs;
    for (const EntityId id : owners) solids_->boxesOf(id, theirs);
    for (const Aabb& b : all)
        if (std::any_of(theirs.begin(), theirs.end(), [&](const Aabb& t) { return LevelSolids::holds(t, b); }) && owners.count(solids_->ownerOf(b)) && std::none_of(closed.begin(), closed.end(), [&](const Aabb& c) { return lengthSq(c.min - b.min) + lengthSq(c.max - b.max) < 1; })) closed.push_back(b);
}

std::vector<Aabb> Game::shutPieces() const {
    std::vector<Aabb> all = shutRoad_.pieces;
    for (const ShutRoad& r : shutWalls_) all.insert(all.end(), r.pieces.begin(), r.pieces.end());
    return all;
}

Game::ShutRoad Game::shutOnRoad(Vec3 from, Vec3 goal, float ahead) const {
    constexpr float kPiece = 48;
    const std::vector<RoadPoint> road = assets_.roads.route(from, goal, driving() ? RoadNetwork::Use::DriveThenWalk : RoadNetwork::Use::Walk, 200, shutPieces());
    const EntityId on = solids_->under(tuning_.capsule, motion_.feet);
    float far = 0;
    for (size_t i = 0; i < road.size() && far < ahead; ++i) {
        // The nearest road may begin on the other side.
        const Vec3 a = i ? road[i - 1].position : from, b = road[i].position;
        for (const Aabb& box : solids_->obstacles(Mover::Player)) {
            if (box.max.z - box.min.z < 60 || box.min.x > std::max(a.x, b.x) || box.max.x < std::min(a.x, b.x) || box.min.y > std::max(a.y, b.y) || box.max.y < std::min(a.y, b.y)) continue;
            const EntityId owner = solids_->ownerOf(box);
            const FloorWay::Shut it{box, true, solids_->askew(owner, true)};
            if (owner == kNoEntity || owner == on || (car_ && owner == car_->entity) || !FloorWay::meets(a, b, it, false)) continue;
            ShutRoad out{owner, solids_->boxOf(owner), {}};
            if (!it.thing.shape || std::min(box.max.x - box.min.x, box.max.y - box.min.y) < kSlantedField) return out.pieces.push_back(box), out;
            for (float x = box.min.x; x < box.max.x; x += kPiece)
                for (float y = box.min.y; y < box.max.y; y += kPiece) {
                    const Vec3 lo{x, y, box.min.z}, dx{kPiece, 0, 0}, dy{0, kPiece, 0};
                    if (FloorWay::meets(lo, lo + dx + dy, it, false) || FloorWay::meets(lo + dx, lo + dy, it, false)) out.pieces.push_back({lo, lo + dx + dy + Vec3{0, 0, box.max.z - box.min.z}});
                }
            return out;
        }
        far += length(b - a);
    }
    return {};
}

// The switch of a lift near here that brings one there, whether it has to be called first or not, if that takes less than
// `least`, which it then sets.
const Entity* Game::liftTo(Vec3 goal, float& least, const Vec3* car) const {
    const Entity* best = nullptr;
    for (const World::Passage& p : world_->passages()) {
        const Entity* lever = p.down ? nullptr : world_->get(p.lever);
        if (!lever || !lever->present() || lever->className == "idProp_Zipline") continue;
        // One that is on its way comes back: nobody leaves for that.
        if (!world_->promptOf(*lever) && (car || liftCalled_.first != lever->id || ticks_ > liftCalled_.second + kLiftRuns)) continue;
        const float far = length(lever->origin - motion_.feet), away = car ? roadEffort(*car, lever->origin, true) : far < kStraightTo ? far : roadEffort(motion_.feet, lever->origin, false);
        if (away >= least) continue;
        for (const auto& [here, there] : {std::pair{p.a, p.b}, std::pair{p.b, p.a}}) {
            const float up = gripOf(*lever).z - here.z;
            if (up < -60 || up > 140 || std::fabs(there.z - here.z) < 200) continue;
            // Close by, at his own height; further away, at least at the end that lies more like where he is.
            // Whoever drives gets to it at any height.
            if (const float off = std::fabs(here.z - motion_.feet.z); car ? false : far < kStraightTo ? off > 150 : off > std::fabs(there.z - motion_.feet.z)) continue;
            if (car && length(there - goal) > length(here - goal)) continue;
            const float d = length(there - goal), by = away + (d < kLongWalk ? d : WayGuide::effort(assets_.roads, there, goal, false));
            if (by < least) least = by, best = lever;
        }
    }
    return best;
}

// The characters' paths go through walls that are only there for the player, and under rubble that was put there later.
// Where that was found it is remembered, or the arrow would lead back there from further away.
bool Game::throughWall(const std::vector<Vec3>& line) {
    float far = 0;
    for (size_t i = 1; i < line.size(); ++i) {
        const Vec3 d = line[i] - line[i - 1];
        const float l = length(d);
        if (l < 1) continue;
        for (const Vec3& p : walls_) {
            const Vec3 off = line[i - 1] + d * clampf(dot(p - line[i - 1], d) / (l * l), 0, 1) - p;
            if (std::hypot(off.x, off.y) < kWallSame && std::fabs(off.z) < kWallHigh) return true;
        }
        for (const TriangleBvh* b : {&assets_.solids.clip(Mover::Player), &assets_.solids.solid()}) {
            RayHit hit;
            if (far > kWallAhead || b->empty() || !b->raycast(line[i - 1] + Vec3{0, 0, kWaist}, d * (1 / l), std::min(l, kWallAhead - far), &hit)) continue;
            if (walls_.size() < 64) walls_.push_back(line[i - 1] + d * (hit.distance / l));
            return true;
        }
        far += l;
    }
    return false;
}

// Such as a trap that somebody has to walk into: the player wakes up elsewhere, and the mission goes on there.
const Entity* Game::carriedTo(Vec3 goal) {
    for (const Entity& e : world_->entities()) {
        NavPath path;
        if (e.className != "idTarget_Teleport" || !e.active || !e.fields.boolean("targetActivator") || !assets_.nav.findPath(e.origin, goal, {}, wayScratch_, path) || !path.complete) continue;
        const Entity* const by = world_->get(openers_.find(*world_, e, motion_.feet));
        if (by && by->className == "idTrigger" && by->clipBounds.valid()) return by;
    }
    return nullptr;
}

const Entity* Game::openerOnTheWay(const Entity** which, bool any) const {
    const std::vector<Vec3>& line = guide_.line();
    const std::vector<Aabb> closed = guide_.known() ? guide_.closed() : std::vector<Aabb>();
    float far = 0;
    for (size_t i = 1; i < line.size() && far < kGateHere; far += length(line[i] - line[i - 1]), ++i)
        for (const Aabb& b : closed) {
            if (!FloorWay::crosses(line[i - 1], line[i], b) || length(b.center() - motion_.feet) > kGateHere) continue;
            const Entity* const gate = world_->get(solids_->ownerOf(b));
            const Entity* const opener = gate ? world_->get(openerOf(*gate)) : nullptr;
            if (!opener || (!any && !world_->promptOf(*opener) && !Openers::isBomb(*world_, *opener) && !Openers::isLiveCore(*world_, *opener))) continue;
            if (which) *which = gate;
            return opener;
        }
    return nullptr;
}

std::optional<Vec3> Game::coreInView(const Entity& core, Vec3 eye) const {
    const bool target = core.className == "idTrigger_TakeDamage";
    if (Openers::isBomb(*world_, core)) {
        // Through a grille, too, but not from right beside it.
        const Aabb box = solids_->boxOf(core.id);
        const Vec3 at = box.valid() ? box.center() : core.origin + Vec3{0, 0, 20}, d = at - eye;
        const Vec3 on = normalize(d, {1, 0, 0}), aside = Vec3{-on.y, on.x, 0} * 4.0f;
        if (length(d) < kBombNear || length(d) > kCoreSeen) return std::nullopt;
        for (const float k : {0.0f, 1.0f, -1.0f}) {
            // Nothing stands before it.
            TraceHit hit;
            EntityId what = kNoEntity;
            if (solids_->trace(eye + aside * k, at + aside * k, kShotContents, hit, &what) && what != core.id) return std::nullopt;
        }
        return at;
    }
    // Something may stand before the middle of it.
    for (const float off : {0.0f, kCoreSide / 2, -kCoreSide / 2, kCoreSide, -kCoreSide})
        for (const float high : {90.0f, 40.0f}) {
            const Vec3 middle = target ? core.clipBounds.center() : core.origin + Vec3{0, 0, high}, to = normalize(middle - eye, {1, 0, 0}), across{-to.y, to.x, 0};
            const Vec3 at = middle + across * (target ? 0 : off), d = at - eye;
            // Its own glow is no obstacle, and not just past an edge.
            const Vec3 on = normalize(d, {1, 0, 0}), aside = Vec3{-on.y, on.x, 0} * 6.0f;
            if (length(d) >= kCoreSeen || !solids_->sees(eye + aside, at - on * kCoreWide) || !solids_->sees(eye - aside, at - on * kCoreWide)) continue;
            // Some rubble hides nothing from the enemies and stops shots all the same.
            TraceHit hit;
            EntityId what = kNoEntity;
            if (!solids_->trace(eye, at - on * kCoreWide, kShotContents, hit, &what) || what != kNoEntity) return at;
        }
    return std::nullopt;
}

std::optional<Vec3> Game::viewOf(const Entity& core) {
    if (viewFor_ == core.id && ticks_ - viewSince_ < kViewAgain) return viewFrom_;
    const float eye = playerEye().z - motion_.feet.z;
    const bool same = viewFor_ == core.id;
    viewFor_ = core.id, viewSince_ = ticks_;
    // Nobody aims at it from inside the beams that it feeds, or goes there through them.
    std::vector<Aabb> closed = solids_->obstacles(Mover::Player);
    const size_t solid = closed.size();
    for (const EntityId id : world_->ofClass("idTrigger_Hurt"))
        if (const Entity& e = *world_->get(id); burns(e)) closed.push_back(e.clipBounds);
    if (same && viewFrom_ && !inFire(*viewFrom_) && coreInView(core, *viewFrom_ + Vec3{0, 0, eye})) return viewFrom_;  // no going to and fro
    viewFrom_.reset();
    std::vector<Vec3> from;
    for (float away = 150; away < kCoreSeen; away += 100)
        for (int i = 0; i < 24; ++i)
            for (const float up : {0.0f, 150.0f}) {
                const float a = float(i) * kPi / 12;
                Vec3 p = core.origin + Vec3{std::cos(a) * away, std::sin(a) * away, up};
                if (floorAt(p, p.z)) from.push_back(p);
            }
    std::sort(from.begin(), from.end(), [&](Vec3 a, Vec3 b) { return lengthSq(a - motion_.feet) < lengthSq(b - motion_.feet); });
    NavOptions o;
    o.maxDrop = 250, o.snapDistance = 40, o.within = 60;
    // Who stands in them gets out first.
    if (inFire(motion_.feet)) closed.resize(solid);
    o.obstacles = closed.data(), o.obstacleCount = closed.size();
    float best = 1e30f;
    int tries = 0;
    std::vector<Vec3> cut;  // what lies behind the barrier does, all of it
    for (const Vec3 p : from) {
        if (length(p - motion_.feet) >= best) break;
        if (std::any_of(cut.begin(), cut.end(), [&](Vec3 c) { return length(c - p) < kViewCut; })) continue;
        // To look from all of them takes longest, and most lie further off than the one that is taken.
        if (inFire(p) || !coreInView(core, p + Vec3{0, 0, eye})) continue;
        if (++tries > kViewTries) break;
        NavPath way;
        if (!assets_.nav.findPath(motion_.feet, p, o, viewScratch_, way) || way.points.empty() || length(way.points.back().position - p) > o.within) {
            cut.push_back(p);
            continue;
        }
        float far = 0;
        for (size_t i = 1; i < way.points.size(); ++i) far += length(way.points[i].position - way.points[i - 1].position);
        if (far < best) best = far, viewFrom_ = p;
    }
    return viewFrom_;
}

const Entity* Game::liftDown(Vec3 goal, bool& rides) const {
    if (!car_) return nullptr;
    const Vec3 car = car_->vehicle.position();
    const Entity* best = nullptr;
    float near = 1e9f;
    for (const World::Passage& p : world_->passages()) {
        const Entity* const console = world_->get(p.lever);
        const Entity* const deck = console ? world_->find(console->fields.text("scriptObject.plat_ref")) : nullptr;
        if (!deck || !deck->present()) continue;
        const Aabb box = solids_->boxOf(deck->id);
        const Vec3 low = p.a.z < p.b.z ? p.a : p.b, high = p.a.z < p.b.z ? p.b : p.a;
        if (!box.valid() || car.x < box.min.x || car.x > box.max.x || car.y < box.min.y || car.y > box.max.y || car.z < box.min.z || car.z > box.max.z + 100) continue;
        if (deck->origin.z < low.z + 10) continue;
        if (deck->origin.z < high.z - 10) return rides = true, nullptr;
        // Not from where he wants to be: up on a bridge, say.
        if (length(goal - car) < kUpHere && std::fabs(goal.z - high.z) < std::fabs(goal.z - low.z)) continue;
        const float far = length(console->origin - motion_.feet);
        if (console->present() && world_->promptOf(*console) && far < near) near = far, best = console;
    }
    return best;
}

// The way leads through it, not far from here, and it is closed.
const Entity* Game::gateAhead() {
    if (!gatesKnown_) {
        gatesKnown_ = true;
        for (const Entity& e : world_->entities())
            if (const std::string clip = e.fields.text("scriptObject.pclip"); !clip.empty())
                if (const Entity* gate = world_->find(clip)) gates_.push_back(gate->id);
    }
    const std::vector<Vec3>& line = guide_.line();
    for (const EntityId id : gates_) {
        const Entity* gate = world_->get(id);
        const Aabb box = gate && gate->present() ? solids_->boxOf(id) : Aabb();
        if (!box.valid() || length(box.center() - motion_.feet) > kGateFar) continue;
        float far = 0;
        for (size_t i = 1; i < line.size() && far < 2 * kGateFar; far += length(line[i] - line[i - 1]), ++i)
            if (FloorWay::crosses(line[i - 1], line[i], box)) return gate;
    }
    return nullptr;
}

EntityId Game::openerOfBar(EntityId bar) const {
    const Entity* const e = world_->get(bar);
    if (!e) return kNoEntity;
    Vec3& from = barFrom_.try_emplace(bar, motion_.feet).first->second;
    if (length(from - motion_.feet) > kBarAway) from = motion_.feet;
    const Entity* const by = world_->get(openers_.find(*world_, *e, from));
    if (!by) return kNoEntity;
    if (!by->actor && (Openers::shot(*by) || world_->promptOf(*by))) return by->id;
    // Whoever has to die is in sight, or one gets there; as to anything else that is no switch. It may well lie behind the bar.
    if (by->actor && solids_->sees(playerEye(), by->origin + Vec3{0, 0, 60})) return by->id;
    NavOptions o;
    o.snapDistance = 100, o.moves |= navMoveBit(NavMove::Door) | navMoveBit(NavMove::Stairs);
    // Without the boxes that the player is within, or there is no way out of them.
    std::vector<Aabb> boxes = solids_->obstacles(Mover::Player);
    const Aabb body{motion_.feet - Vec3{20, 20, 0}, motion_.feet + Vec3{20, 20, 80}};
    // But whoever only touches the bar is not through it: that one gets a little smaller instead.
    for (Aabb& b : boxes)
        if (b.overlaps(body) && solids_->ownerOf(b) == bar)
            for (const int k : {0, 1}) {
                const float by = std::min(21.0f, std::max(0.0f, (b.max[k] - b.min[k]) / 2 - 1));
                b.min[k] += by, b.max[k] -= by;
            }
    boxes.erase(std::remove_if(boxes.begin(), boxes.end(), [&](const Aabb& b) { return b.overlaps(body); }), boxes.end());
    o.obstacles = boxes.data(), o.obstacleCount = boxes.size();
    NavPath path;
    NavScratch scratch;
    // To within reach will do.
    const Vec3 there = by->clipBounds.valid() ? by->clipBounds.center() : by->origin;
    if (!assets_.nav.findPath(motion_.feet, there, o, scratch, path) && path.points.empty()) return kNoEntity;
    return length(path.points.back().position - there) < kTakeReach ? by->id : kNoEntity;
}

// Of what is closed on the way: what something or a script opens, but by something that is not there yet or that nobody gets to from
// here. Once known it stays so while the
// goal does, or until it moves; also when the way no longer leads there.
std::vector<Aabb> Game::openFromBehind(const std::vector<Aabb>& closed, EntityId goal) {
    if (std::exchange(behindFor_, goal) != goal) behind_.clear();
    ++behindTurn_;
    bool asked = false;
    for (const Aabb& b : closed) {
        const Entity* const e = world_->get(solids_->ownerOf(b));
        if (!e || doorOf(world_->get(e->id)) || aroundMovingLift(b)) continue;
        const auto known = behind_.find(e->id);
        // One at a time, as each takes a while; and what cannot be got to now may be later.
        if (asked || (known != behind_.end() && behindTurn_ < known->second.again)) continue;
        asked = true;
        // Not if a trigger for it lies on this side, though it may yet have to be woken.
        const Aabb box = solids_->boxOf(e->id);
        const Vec3 middle = box.center(), size = box.max - box.min, across = size.x < size.y ? Vec3{1, 0, 0} : Vec3{0, 1, 0};
        const std::vector<EntityId> by = openers_.callers(*world_, *e);
        const bool here = std::any_of(by.begin(), by.end(), [&](EntityId id) { return dot(world_->get(id)->clipBounds.center() - middle, across) * dot(motion_.feet - middle, across) > 0; });
        // Nor if it is a core: that is shot from here, through the very rays that it feeds.
        const EntityId opens = openers_.find(*world_, *e, motion_.feet);
        const bool core = opens != kNoEntity && Openers::isLiveCore(*world_, *world_->get(opens));
        behind_[e->id] = {box, !here && !core && (openers_.scripted(*world_, *e) || opens != kNoEntity) && openerOfBar(e->id) == kNoEntity, behindTurn_ + kBehindAgain};
    }
    std::vector<Aabb> out;
    for (auto i = behind_.begin(); i != behind_.end();) {
        const Aabb box = solids_->boxOf(i->first);
        const Vec3 middle = i->second.box.center();
        if (!world_->get(i->first) || !world_->get(i->first)->present() || !box.valid() || length(box.center() - middle) > 4) {
            i = behind_.erase(i);
            continue;
        }
        // All its parts, as the way would lead through the next one.
        if (i->second.from)
            for (const Aabb& part : solids_->obstacles(Mover::Player))
                if (box.overlaps(part) && solids_->ownerOf(part) == i->first) out.push_back(part);
        ++i;
    }
    return out;
}

// Which of the things that stay closed right here opens by a switch, or by what gives that power. The boxes are those of the paths,
// a little smaller than the things.
EntityId Game::switchedOff(const std::vector<Aabb>& closed) const {
    const Aabb here{motion_.feet - Vec3{130, 130, 0}, motion_.feet + Vec3{130, 130, 100}};
    for (const Entity& e : world_->entities()) {
        if (!e.present() || doorOf(world_->get(e.id)) || std::any_of(bars_.begin(), bars_.end(), [&](const Bar& b) { return b.id == e.id; })) continue;
        const Aabb box = solids_->boxOf(e.id);
        if (!box.valid() || !box.overlaps(here) || std::none_of(closed.begin(), closed.end(), [&](const Aabb& b) {
                const Vec3 less = (box.max - box.min) - (b.max - b.min);
                return lengthSq(b.center() - box.center()) < 1 && less.x > -1 && less.y > -1 && std::fabs(less.z) < 1 && less.x < 60 && less.y < 60;
            })) continue;
        if (openerOfBar(e.id) != kNoEntity) return e.id;
    }
    return kNoEntity;
}

// Some goals are only a mark beside a machine that the level's script runs: what is to be used there just now.
const Entity* Game::toUseAt(const Objective& o) {
    const Entity* mark = world_->get(o.entity);
    if (!mark || mark->className.compare(0, 8, "idTarget") != 0 || length(o.place - motion_.feet) > kSeesMark) return nullptr;
    const Entity* best = nullptr;
    float least = kBesideMark;
    for (const Entity& e : world_->entities()) {
        const float far = length((e.clipBounds.valid() ? e.clipBounds.center() : e.origin) - o.place);
        if (far >= least || !e.present() || doorOf(world_->get(e.id))) continue;
        // Or a thing for the job that lies there.
        if ((e.script && world_->promptOf(e)) || e.fields.text("inventoryDecl").compare(0, 19, "inventory/jobitems/") == 0) least = far, best = &e;
    }
    return best;
}

// What stands across the first steps of that way, no matter whether it may go some time.
void Game::shutForCar(const std::vector<Vec3>& line) {
    for (size_t i = 1; i < line.size(); ++i)
        for (const float up : {45.0f, 26.0f}) {  // a gate may have windows
            TraceHit hit;
            EntityId id = kNoEntity;
            if (!solids_->trace(line[i - 1] + Vec3{0, 0, up}, line[i] + Vec3{0, 0, up}, kContentsSolid | kContentsPlayerClip, hit, &id) || id == kNoEntity) continue;
            if (doorOf(world_->get(id))) continue;  // of locks and keys the search knows
            // Of what is large, only the piece that is there.
            const auto away = [&](const Aabb& b) { return length(Vec3{std::max({b.min.x - hit.position.x, hit.position.x - b.max.x, 0.0f}), std::max({b.min.y - hit.position.y, hit.position.y - b.max.y, 0.0f}), std::max({b.min.z - hit.position.z, hit.position.z - b.max.z, 0.0f})}); };
            for (const Aabb& b : solids_->obstacles(Mover::Player))
                if (away(b) < 2 && solids_->ownerOf(b) == id && carShut_.size() < 40 && std::none_of(carShut_.begin(), carShut_.end(), [&](const Aabb& o) { return lengthSq(o.min - b.min) + lengthSq(o.max - b.max) < 1; })) carShut_.push_back(b);
        }
}

EntityId Game::blockedBy(const std::vector<Vec3>& line) {
    float far = 0;
    if (!wayStill_) return kNoEntity;
    for (size_t i = 1; i < line.size() && far < kBlockedNear; far += length(line[i] - line[i - 1]), ++i) {
        TraceHit hit;
        EntityId id = kNoEntity;
        if (!solids_->trace(line[i - 1] + Vec3{0, 0, 45}, line[i] + Vec3{0, 0, 45}, kContentsSolid | kContentsPlayerClip, hit, &id) || id == kNoEntity) continue;
        if (const DoorLogic* door = doorOf(world_->get(id)); door && !door->locked() && door->usable()) continue;  // it is opened by hand
        if (std::find(blockers_.begin(), blockers_.end(), id) == blockers_.end()) {
            if (blockers_.size() > 30) blockers_.erase(blockers_.begin());
            blockers_.push_back(id);
        }
        return id;
    }
    return kNoEntity;
}

std::optional<Vec3> Game::stepsAside() {
    constexpr int kWays = 8;
    constexpr float kFar[] = {150, 300, 450};
    constexpr int kAll = kWays * int(std::size(kFar));
    for (int i = 0; i < kAll; ++i) {
        const int n = asideNext_++ % kAll;
        if (asideTried_ & 1u << n) continue;
        asideTried_ |= 1u << n;
        const float a = float(n % kWays) * 2 * kPi / kWays;
        Vec3 at = motion_.feet + Vec3{std::cos(a), std::sin(a), 0} * kFar[n / kWays];
        TraceHit hit;
        float z = at.z;
        bool free = true;
        for (const float up : {30.0f, 60.0f}) free = free && !solids_->trace(motion_.feet + Vec3{0, 0, up}, at + Vec3{0, 0, up}, kContentsSolid | kContentsPlayerClip, hit);
        if (!free || !treadAt(at, z) || std::fabs(z - at.z) > 40) continue;
        at.z = z;
        return at;
    }
    return std::nullopt;
}

// What carries the player on: ziplines, one way, and the lift that hangs on a chain.
void Game::addRide(EntityId lever, Vec3 from, Vec3 to) {
    const auto floorBy = [&](Vec3& p) {
        // The end of a line may hang just beyond the edge.
        for (const float r : {0.f, 40.f, 80.f, 120.f})
            for (int i = 0; i < (r > 0 ? 8 : 1); ++i) {
                const Vec3 at = p + Vec3{std::cos(float(i) * kPi / 4), std::sin(float(i) * kPi / 4), 0} * r;
                TraceHit hit;
                if (solids_->trace(at, at - Vec3{0, 0, kLineAbove}, kContentsSolid | kContentsPlayerClip, hit) && hit.normal.z > 0.6f) return p = hit.position, true;
            }
        return false;
    };
    if (floorBy(from) && floorBy(to)) world_->passages().push_back({from, to, kLineWide, lever, true});
}

void Game::addPassages() {
    for (const Entity& e : world_->entities()) {
        if (e.className == "idProp_Zipline") {
            const Entity* path = world_->find(e.fields.text("ziplinePathParams.travelPath"));
            const std::vector<const Field*> points = path ? path->fields.list("controlPoints") : std::vector<const Field*>();
            const auto point = [](const Field* p) { return Vec3{float(p->number("x")), float(p->number("y")), float(p->number("z"))}; };
            if (points.size() > 1) addRide(e.id, point(points.front()), point(points.back()));
        } else if (sameName(e.fields.text("scriptObject.type"), "hang_elevator")) {
            const Entity *low = world_->find(e.fields.text("scriptObject.e_basePos")), *high = world_->find(e.fields.text("scriptObject.e_topPos"));
            if (low && high) world_->passages().push_back({low->origin, high->origin, kLineWide, e.id});
        } else if (sameName(e.fields.text("scriptObject.type"), "elevator") && e.fields.find("scriptObject.e_F1_Pos")) {
            // It is called to one floor, and from there it goes up and then down for good. Its places are those of its body, which has its origin elsewhere.
            const Entity *body = world_->find(e.fields.text("scriptObject.e_Body")), *floor = world_->find(e.fields.text("scriptObject.e_F3_Pos"));
            const Field *from = body ? body->fields.find("spawnPosition") : nullptr, *panel = e.fields.find("spawnPosition");
            if (!from || !panel || !floor) continue;
            const auto place = [](const Field& f) { return Vec3{float(f.number("x")), float(f.number("y")), float(f.number("z"))}; };
            const Vec3 on = place(*panel) + floor->origin - place(*from) + kBeforePanel;
            world_->passages().push_back({on, on + kFallen, kLineWide, e.id, true});
        }
    }
    // Boards over a hole that break once somebody comes near, and where one slides to from there: further down than one drops.
    const GroundQuery ground(assets_.solids);
    for (const Entity& e : world_->entities()) {
        if (!e.active || e.className != "idTarget_ApplyExplosionImpulse") continue;
        const float radius = clampf(float(e.fields.number("radius.value")), 0, 400);
        Aabb boards;
        for (const Entity& b : world_->entities())
            if (b.present() && b.className == "idProp_Breakable" && length(b.origin - e.origin) < radius) boards.add(b.origin);
        if (!boards.valid()) continue;
        // They may lie over firm ground, too: the nearest place where it goes down.
        const Vec3 middle = boards.center();
        Vec3 top, bottom;
        float least = radius + 1;
        for (float x = -radius; x <= radius; x += 32)
            for (float y = -radius; y <= radius; y += 32) {
                const float off = std::hypot(x, y);
                if (off >= least) continue;
                CharacterMotion falls;
                falls.feet = middle + Vec3{x, y, 10};
                for (int i = 0, still = 0; i < 10 * kTicksPerSecond && still < 20; ++i) falls.step(kStep, {}, 0, tuning_, ground), still = falls.grounded ? still + 1 : 0;
                const float deep = middle.z - falls.feet.z;
                if (falls.grounded && deep > kDeepSlide && deep < kDeepest) least = off, top = middle + Vec3{x, y, 0}, bottom = falls.feet;
            }
        if (least <= radius) world_->passages().push_back({top, bottom, kChuteWide, kNoEntity, true});
    }
    // What goes up and down by a height that only the script knows, and all the levers that set it off.
    for (const Entity& e : world_->entities()) {
        const auto lift = openers_.lifts().find(lowerName(e.fields.text("scriptObject.type")));
        const Aabb box = lift == openers_.lifts().end() ? Aabb() : solids_->boxOf(e.id);
        if (!box.valid()) continue;
        const Vec3 start = e.fields.vector("spawnPosition"), up{0, 0, lift->second};
        std::vector<EntityId> levers;
        for (const Entity& c : world_->entities())
            if (std::any_of(c.targets.begin(), c.targets.end(), [&](const std::string& t) { return sameName(t, e.name); })) levers.push_back(c.id);
        // Machines may stand on it: where there is room for somebody, nearest to the middle of each side.
        const Vec3 middle = box.center(), half = box.extent();
        std::array<std::pair<float, Vec3>, 4> spots;
        spots.fill({1e30f, {}});
        for (float x = box.min.x + 20; !levers.empty() && x < box.max.x - 19; x += 16)
            for (float y = box.min.y + 20; y < box.max.y - 19; y += 16) {
                const Vec3 at{x, y, e.origin.z};
                TraceHit hit;
                EntityId id = kNoEntity;
                if (!solids_->trace(at + Vec3{0, 0, 90}, at - Vec3{0, 0, 40}, kContentsSolid | kContentsPlayerClip, hit, &id) || id != e.id || hit.normal.z < 0.7f) continue;
                const Vec3 feet = hit.position;
                bool room = true;
                for (const float h : {24.0f, 80.0f})
                    for (const Vec3 d : {Vec3{20, 0, 0}, Vec3{0, 20, 0}}) room = room && !solids_->trace(feet + d + Vec3{0, 0, h}, feet - d + Vec3{0, 0, h}, kContentsSolid | kContentsPlayerClip, hit);
                for (size_t i = 0; room && i < spots.size(); ++i) {
                    const Vec3 side{i == 0 ? half.x : i == 1 ? -half.x : 0, i == 2 ? half.y : i == 3 ? -half.y : 0, 0};
                    if (const float d = std::hypot(middle.x + side.x - x, middle.y + side.y - y); d < spots[i].first) spots[i] = {d, feet + (start - e.origin)};
                }
            }
        for (const auto& [d, low] : spots)
            for (const auto& [also, high] : spots)
                for (const EntityId lever : levers)
                    if (d < 1e30f) world_->passages().push_back({low, high + up, std::min(half.x, half.y), lever, false, e.id});
    }
    // Lifts that start by themselves with whoever steps onto them, and a platform that then goes up to its first stop.
    for (const Entity& e : world_->entities()) {
        const auto place = [&](const char* key) { return world_->find(e.fields.text(std::string("scriptObject.") + key)); };
        const Entity *const low = place("down_pos"), *const high = place("up_pos"), *const first = place("first_pos");
        const bool lift = low && high && place("lift_trigger");
        const Aabb box = lift || first ? solids_->boxOf(e.id) : Aabb();
        if (!box.valid()) continue;
        const Vec3 start = e.fields.vector("spawnPosition"), at = box.center() - e.origin, half = box.extent();
        // Something may stand in the very middle.
        TraceHit hit;
        EntityId id = kNoEntity;
        bool found = false;
        for (const Vec3 by : {Vec3{}, Vec3{half.x / 2, 0, 0}, Vec3{-half.x / 2, 0, 0}, Vec3{0, half.y / 2, 0}, Vec3{0, -half.y / 2, 0}}) {
            const Vec3 above = e.origin + Vec3{at.x + by.x, at.y + by.y, 90};
            found = solids_->trace(above, above - Vec3{0, 0, 180}, kContentsSolid, hit, &id) && id != kNoEntity && (id == e.id || world_->get(id)->bindParent == e.id) && hit.normal.z > 0.7f;
            if (found) break;
        }
        if (!found) continue;
        const Vec3 deck{at.x, at.y, hit.position.z - e.origin.z};
        world_->passages().push_back({(lift ? low->origin : start) + deck, (lift ? high : first)->origin + deck, lift ? std::min(half.x, half.y) : std::max(half.x, half.y), kNoEntity, !lift, e.id});
        if (!lift) solids_->walkedOn(*world_, e.id);
    }
    // Platforms of the level's script that go between two places, each with several consoles.
    for (const Entity& e : world_->entities()) {
        const std::string bottom = e.fields.text("scriptObject.e_bot_pos");
        const Entity* const low = bottom.empty() ? nullptr : world_->find(bottom);
        const Entity* const high = low ? world_->find(e.fields.text("scriptObject.e_top_pos")) : nullptr;
        if (!high) continue;
        for (const Entity& c : world_->entities())
            if (sameName(c.fields.text("scriptObject.plat_ref"), e.name)) world_->passages().push_back({low->origin, high->origin, kPlatform, c.id});
    }
}

bool Game::wayLow() const {
    if (driving() || !playerAlive()) return false;
    if (floorWay_->low(motion_.feet)) return true;
    if (!guide_.known()) return false;
    // The paths also go where only a crouching person fits. Going by what he stands on, as they may lie below it.
    for (const float d : {30.0f, 55.0f}) {
        const Vec3 to = guide_.ahead(motion_.feet, d);
        if (std::fabs(to.z - motion_.feet.z) > kBody * 4) return false;
        const Vec3 p{to.x, to.y, std::max(to.z, motion_.feet.z)};
        TraceHit hit;
        // Not where the way goes on through a wall or a door.
        if (solids_->trace(motion_.feet + Vec3{0, 0, kCrouchHeight - 6}, p + Vec3{0, 0, kCrouchHeight - 6}, kContentsSolid | kContentsPlayerClip, hit)) return false;
        if (solids_->trace(p + Vec3{0, 0, kCrouchHeight - 6}, p + Vec3{0, 0, kStandHeight + 2}, kContentsSolid | kContentsPlayerClip, hit)) return true;
    }
    return false;
}

bool Game::plunges(const std::vector<Vec3>& line) const {
    for (size_t i = 1; i < line.size(); ++i) {
        const Vec3 a = line[i - 1], b = line[i];
        const float down = a.z - b.z;
        if (down < kPlunge || std::hypot(a.x - b.x, a.y - b.y) > down) continue;
        const auto by = [&](Vec3 p, float wide) { return std::min(std::hypot(p.x - a.x, p.y - a.y), std::hypot(p.x - b.x, p.y - b.y)) < wide; };
        const bool ladder = std::any_of(solids_->ladders().begin(), solids_->ladders().end(), [&](const Ladder& l) { return by(l.box.center(), kByLadder) && l.box.max.z > b.z && l.box.min.z < a.z; });
        const bool lift = std::any_of(world_->passages().begin(), world_->passages().end(), [&](const World::Passage& p) { return by(p.a, p.radius + kByLadder) || by(p.b, p.radius + kByLadder); });
        if (!ladder && !lift) return true;
    }
    return false;
}

Vec3 Game::wayAhead(float distance) const {
    const std::vector<Vec3>& line = guide_.line();
    const auto at = [](Vec3 p, Vec3 end, float near) { return std::fabs(p.z - end.z) < 60 && std::hypot(p.x - end.x, p.y - end.y) < near; };
    for (size_t i = 0; i + 1 < line.size() && length(line[i] - motion_.feet) < distance; ++i)
        for (const World::Passage& p : world_->passages())
            if (p.down && p.lever != kNoEntity && at(line[i], p.a, kLineWide) && at(line[i + 1], p.b, 2 * kLineWide)) return p.a;  // the line leaves out what one need not walk to
    const Vec3 feet = motion_.feet;
    const auto flat = [](Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.y - b.y); };
    // To the foot of a ladder before up to its top, which one may see from anywhere below.
    for (size_t i = 0; i + 1 < line.size() && flat(line[i], feet) < distance; ++i)
        if (i > 0 && line[i + 1].z - line[i].z > std::max(kLadderHigh, 1.5f * flat(line[i], line[i + 1])) && std::fabs(line[i].z - feet.z) < 60 && flat(line[i], feet) > kAtFoot) {
            distance = 0;
            for (size_t k = 0; k < i; ++k) distance += length(line[k + 1] - (k ? line[k] : feet));
            break;
        }
    // And only as far as one gets in a straight line, or whoever follows it runs into the corner.
    const auto free = [&](Vec3 to) {
        const Vec3 d = to - feet, side = Vec3{-d.y, d.x, 0} * (kBody * 0.75f / std::max(1.0f, flat(to, feet)));
        TraceHit hit;
        for (const float s : {-1.0f, 1.0f})
            if (solids_->trace(feet + side * s + Vec3{0, 0, 40}, to + side * s + Vec3{0, 0, 40}, kContentsSolid | kContentsPlayerClip, hit)) return false;
        return true;
    };
    for (float d = distance; d > 40; d *= 0.7f)
        if (const Vec3 to = guide_.ahead(feet, d); free(to)) return to;
    return guide_.ahead(motion_.feet, distance);
}

// Some have a rail or a hatch that is shut as long as they move.
bool Game::aroundMovingLift(const Aabb& box) const {
    for (const World::Passage& p : world_->passages()) {
        const Entity* const lift = world_->get(p.floor);
        if (!lift || std::fabs(lift->origin.z - p.a.z) < 40 || std::fabs(lift->origin.z - p.b.z) < 40) continue;
        for (const Vec3 end : {p.a, p.b})
            if (box.overlaps({end - Vec3{p.radius, p.radius, 60}, end + Vec3{p.radius, p.radius, 120}})) return true;
    }
    return false;
}

// Nobody falls down a shaft while the lift is up there and fills it. Its rails, and what else it brings along, stand in
// the way like walls. `of`: all that belongs to one.
std::vector<FloorWay::Shut> Game::liftsAbove(std::set<EntityId>& of) const {
    std::vector<FloorWay::Shut> out;
    std::set<EntityId> asked;
    for (const World::Passage& p : world_->passages()) {
        const Entity* const lift = world_->get(p.floor);
        const float high = std::max(p.a.z, p.b.z);
        if (!lift || p.down || std::fabs(p.a.z - p.b.z) < 150 || std::fabs(lift->origin.z - high) > 30 || !asked.insert(p.floor).second) continue;
        const Aabb deck = solids_->boxOf(p.floor);
        if (!deck.valid()) continue;
        out.push_back({{{deck.min.x - kShaft, deck.min.y - kShaft, high - 120}, {deck.max.x + kShaft, deck.max.y + kShaft, high - 80}}, true});
        for (const Entity& e : world_->entities()) {
            const Entity* by = e.present() ? &e : nullptr;
            for (int n = 0; n < 8 && by && by->id != p.floor; ++n) by = world_->get(by->bindParent);
            if (!by) continue;
            of.insert(e.id);
            if (const LevelSolids::Standing thing = solids_->askew(e.id, true); thing.shape) out.push_back({thing.box, true, thing});
        }
    }
    return out;
}

// Onto a lift that is there, by the side where nothing is in the way. The characters' paths know nothing of its rails.
bool Game::wayAboard(const std::vector<FloorWay::Shut>& lifts, const std::set<EntityId>& of) {
    const std::vector<Vec3> line = guide_.line();
    const auto wall = [&](const Vec3& a, const Vec3& b) { return std::fabs(a.z - b.z) < 100 && std::any_of(lifts.begin(), lifts.end(), [&](const FloorWay::Shut& l) { return FloorWay::meets(a, b, l, false); }); };
    for (size_t i = 1; i < line.size(); ++i)
        for (const World::Passage& p : world_->passages()) {
            const Vec3 a = line[i - 1], b = line[i], high = p.a.z > p.b.z ? p.a : p.b;
            if (p.floor == kNoEntity || !of.count(p.floor) || a.z - b.z < 100 || std::fabs(a.z - high.z) > 60 || std::hypot(a.x - high.x, a.y - high.y) > p.radius + 40) continue;
            // Once for each: from which places around it one gets on, straight or by the next place. What moves comes and
            // goes with it, and there are walls that are only there for the player.
            const auto free = [&](const Vec3& f, const Vec3& to) {
                Vec3 t = to;
                return !wall(f, to) && walksTo([this](Vec3 g, Vec3 h, TraceHit& hit) { return solids_->trace(g, h, kContentsSolid | kContentsPlayerClip, hit); }, f, t, [this](Vec3 q) { return hasRoom(q); }) && std::fabs(t.z - to.z) < 40;
            };
            const auto [known, fresh] = boarding_.try_emplace(p.floor);
            std::vector<Boarding>& places = known->second;
            if (fresh) {
                places.push_back({high, 0, 0});
                for (int x = -kAround; x <= kAround; ++x)
                    for (int y = -kAround; y <= kAround; ++y) {
                        if (std::max(std::abs(x), std::abs(y)) < 2) continue;
                        // Between the frame and a wall there may be just enough room.
                        for (const Vec3& by : {Vec3{0, 0, 0}, Vec3{0, -10, 0}, Vec3{0, 10, 0}, Vec3{-10, 0, 0}, Vec3{10, 0, 0}}) {
                            Vec3 at = high + Vec3{float(x), float(y), 0} * kApart + by;
                            TraceHit hit;  // some floors are only there for the player, too
                            if (!solids_->trace(at + Vec3{0, 0, 40}, at - Vec3{0, 0, 60}, kContentsSolid | kContentsPlayerClip, hit) || hit.normal.z < 0.7f || std::fabs(hit.position.z - high.z) > 40 || !hasRoom({at.x, at.y, hit.position.z})) continue;
                            at.z = hit.position.z, places.push_back({at, FLT_MAX, 0});
                            break;
                        }
                    }
                std::vector<bool> done(places.size());
                for (size_t round = 0; round < places.size(); ++round) {
                    size_t c = places.size();
                    for (size_t k = 0; k < places.size(); ++k)
                        if (!done[k] && places[k].left < FLT_MAX && (c == places.size() || places[k].left < places[c].left)) c = k;
                    if (c == places.size()) break;
                    done[c] = true;
                    for (size_t k = 1; k < places.size(); ++k) {
                        const float far = length(places[k].at - places[c].at);
                        if (done[k] || far > (c == 0 ? p.radius + kBeforeLift : 1.8f * kApart) || places[c].left + far >= places[k].left || !free(places[k].at, places[c].at)) continue;
                        places[k].left = places[c].left + far, places[k].next = c;
                    }
                }
            }
            std::vector<Vec3> best;
            size_t first = 0;
            float least = FLT_MAX;
            const auto upTo = [&](size_t k) {
                for (; k != 0; k = places[k].next) best.push_back(places[k].at);
            };
            for (size_t k = 1; k < places.size(); ++k)
                if (const float far = length(places[k].at - motion_.feet); places[k].left < FLT_MAX && far < 2.5f * kApart && far + places[k].left < least && free(motion_.feet, places[k].at)) first = k, least = far + places[k].left;
            if (first != 0) {
                best.push_back(motion_.feet), upTo(first);
            } else {
                // From further away the characters' paths lead there, to the place from where it is the shortest.
                NavOptions options;
                options.snapDistance = 200;
                options.moves = kNavDefaultMoves | navMoveBit(NavMove::Door) | navMoveBit(NavMove::Stairs);
                std::vector<std::pair<float, size_t>> near;
                for (size_t k = 1; k < places.size(); ++k)
                    if (places[k].left < FLT_MAX) near.push_back({length(places[k].at - motion_.feet) + places[k].left, k});
                std::sort(near.begin(), near.end());
                // Those lead through what is a wall for the player, too, so to several that lie apart.
                std::vector<Vec3> tried;
                for (size_t k = 0; k < near.size() && tried.size() < 5; ++k) {
                    const Vec3 at = places[near[k].second].at;
                    if (std::any_of(tried.begin(), tried.end(), [&](const Vec3& t) { return length(t - at) < 4 * kApart; })) continue;
                    tried.push_back(at);
                    NavPath path;
                    if (!assets_.nav.findPath(motion_.feet, at, options, wayScratch_, path) || !path.complete) continue;
                    best.push_back(motion_.feet);
                    for (const NavPoint& q : path.points) best.push_back(q.position);
                    if (!throughWall(best)) {
                        upTo(near[k].second);
                        break;
                    }
                    best.clear();
                }
            }
            if (best.empty()) return false;
            best.push_back(high), best.insert(best.end(), line.begin() + std::ptrdiff_t(i), line.end());
            guide_.follow(std::move(best), [this](Vec3 q, float& z) { return floorAt(q, z); });
            return true;
        }
    return false;
}

// Whoever stands on a lift that is on the way has to set it going.
EntityId Game::leverOnTheWay(std::optional<Vec3>& onto) const {
    const auto near = [](Vec3 p, Vec3 end, float radius) { return std::fabs(p.z - end.z) < 60 && lengthSq(Vec3{p.x - end.x, p.y - end.y, 0}) < radius * radius; };
    const std::vector<Vec3>& line = guide_.line();
    // Some have one below, one above and one on them: the one at this height.
    EntityId best = kNoEntity;
    float height = 1e9f;
    for (const World::Passage& p : world_->passages()) {
        const Entity* lever = world_->get(p.lever);
        if (!lever || !lever->present() || (lever->className != "idProp_Zipline" && !world_->promptOf(*lever))) continue;
        for (const auto& [here, there] : {std::pair{p.a, p.b}, std::pair{p.b, p.a}}) {
            // One that is away is called from beside it, and not from under it.
            const Entity* const away = world_->get(p.floor);
            const bool calls = away && std::fabs(away->origin.z - here.z) > 60 && near(motion_.feet, {gripOf(*lever).x, gripOf(*lever).y, here.z}, kTakeReach);
            for (size_t i = 0; i + 1 < line.size() && (calls || near(motion_.feet, here, p.radius)); ++i)
                if ((near(line[i], here, p.radius) || (calls && i == 0)) && near(line[i + 1], there, 2 * p.radius)) {  // the line leaves out what one need not walk to
                    // On the edge beside it one can reach the switch, too, and is left behind.
                    if (const Entity* lift = world_->get(p.floor); lift && std::fabs(lift->origin.z - here.z) < 30) {
                        EntityId on = solids_->under(tuning_.capsule, motion_.feet);
                        for (int n = 0; n < 8 && on != p.floor && on != kNoEntity; ++n) on = world_->get(on) ? world_->get(on)->bindParent : kNoEntity;
                        if (on != p.floor) {
                            onto = here;
                            continue;
                        }
                    }
                    // And whoever takes the one beside it, too. That is for calling it.
                    const Vec3 grip = gripOf(*lever);
                    const Aabb deck = solids_->boxOf(p.floor);
                    const Entity* const lift = world_->get(p.floor);
                    const bool beside = lift && std::fabs(lift->origin.z - here.z) < 30 && deck.valid() && (grip.x < deck.min.x || grip.x > deck.max.x || grip.y < deck.min.y || grip.y > deck.max.y);
                    if (const float up = std::fabs(grip.z - motion_.feet.z - 50) + (beside ? 1000 : 0); up < height) best = p.lever, height = up;
                }
        }
    }
    if (best != kNoEntity) onto.reset();
    return best;
}

std::vector<Aabb> Game::gatesToAvoid() {
    if (!switchesKnown_) {
        switchesKnown_ = true;
        for (const Entity& e : world_->entities())
            if (e.fields.find("scriptObject.playerClip")) switches_.push_back(e.id);
    }
    std::vector<EntityId> closed;
    for (const EntityId id : switches_)
        if (const Entity* e = world_->get(id); e && Openers::gateOf(*world_, *e)) closed.push_back(id);
    // Whatever was found out holds until a gate opens or closes, and that there is no other way only around here.
    if (closed != beyond_.closed || lengthSq(wayTo_ - beyond_.goal) > 1 || (beyond_.noOther && length(motion_.feet - beyond_.from) > 800)) beyond_ = {std::move(closed), {}, wayTo_, motion_.feet, false, 0};
    std::vector<Aabb> out;
    for (const EntityId id : beyond_.avoided) out.push_back(solids_->boxOf(Openers::gateOf(*world_, *world_->get(id))->id));
    return out;
}

void Game::lookForGates(const std::vector<Aabb>& closed) {
    if (beyond_.closed.empty() || beyond_.noOther || !guide_.known() || --beyond_.wait > 0) return;
    beyond_.wait = 6;
    const auto walks = [&](Vec3 to, const std::vector<Aabb>& round) {
        NavOptions options;
        options.snapDistance = 200;
        options.moves = kNavDefaultMoves | navMoveBit(NavMove::Door) | navMoveBit(NavMove::Stairs);
        options.obstacles = round.data(), options.obstacleCount = round.size();
        NavPath path;
        return assets_.nav.findPath(motion_.feet, to, options, wayScratch_, path) && path.complete;
    };
    // One at a time, as each takes a while.
    for (size_t i = 0; i < beyond_.avoided.size(); ++i)
        if (walks(world_->get(beyond_.avoided[i])->origin, closed)) {
            beyond_.avoided.erase(beyond_.avoided.begin() + std::ptrdiff_t(i)), beyond_.wait = 0;
            return;
        }
    const std::vector<Aabb> onTheWay = guide_.closed();
    for (const EntityId id : beyond_.closed) {
        const Entity& e = *world_->get(id);
        const Aabb box = solids_->boxOf(Openers::gateOf(*world_, e)->id);
        if (!box.valid() || std::none_of(onTheWay.begin(), onTheWay.end(), [&](const Aabb& b) { return b.overlaps(box); })) continue;
        if (std::find(beyond_.avoided.begin(), beyond_.avoided.end(), id) != beyond_.avoided.end()) continue;
        const EntityId other = openers_.find(*world_, e, motion_.feet);
        if (other != kNoEntity || walks(e.origin, closed)) {
            // What turned it may be a line that he has crossed already: then it is its own valve that turns it back.
            wayValve_ = other != kNoEntity && (world_->promptOf(*world_->get(other)) || !world_->promptOf(e)) ? other : id, wayFlame_ = id;
            continue;
        }
        std::vector<Aabb> round{box};
        for (const EntityId other : beyond_.avoided) round.push_back(solids_->boxOf(Openers::gateOf(*world_, *world_->get(other))->id));
        beyond_.avoided.push_back(id), beyond_.wait = 0;
        if (!walks(wayTo_, round)) beyond_.noOther = true, beyond_.avoided.clear(), beyond_.from = motion_.feet;
        if (beyond_.noOther) wayValve_ = wayFlame_ = id;
        return;
    }
}

EntityId Game::openerOf(const Entity& door) const {
    if (const EntityId lock = lockOn(door, true); lock != kNoEntity) return lock;
    const auto behind = behindIt_.find(door.id);
    return openers_.find(*world_, door, door.id == openedFor_ ? openedFrom_ : motion_.feet, behind == behindIt_.end() ? std::set<EntityId>() : behind->second);
}

// Which of the player's guns, with which rounds, sets that switch off. No gun: none of them, or only with rounds that
// lie about, which are `lying` then.
Game::Shot Game::shotFor(const Entity& target) const {
    if (!Openers::isTarget(*world_, target)) return {};
    std::vector<std::string> wanted = target.fields.names("alternativeDamageDefs");
    if (const std::string one = target.fields.text("damageDef"); !one.empty()) wanted.push_back(one);
    Shot found;
    const auto does = [&](const std::string& weapon, const std::string& ammo) {
        WeaponDef def;
        ProjectileDef flies;
        if (!readArm(weapon, def, ammo) || def.melee) return false;
        const std::string damage = !def.projectile.empty() && readProjectile(*assets_.decls, def.projectile, flies) ? flies.damageDecl : def.damageDecl;
        return wanted.empty() || std::any_of(wanted.begin(), wanted.end(), [&](const std::string& w) { return sameName(w, damage); });
    };
    for (const Inventory::Weapon& w : inventory_.weapons()) {
        WeaponDef gun;
        if (!readArm(w.name, gun, w.ammo) || gun.melee) continue;
        for (const WeaponDef::Load& l : gun.loads) {
            const int count = inventory_.count(l.ammo) + (sameName(l.ammo, w.ammo) ? w.clip : 0);
            if (l.clipSize <= 0 || (count <= 0 && found.lying != kNoEntity)) continue;
            if (count > 0) {
                if (does(w.name, l.ammo)) return {w.name, l.ammo, kNoEntity};
                continue;
            }
            for (const EntityId id : openers_.boxesWith(*world_, l.ammo))
                if (const Entity& e = *world_->get(id); e.present() && !outOfReach(e.id) && world_->promptOf(e) && does(w.name, l.ammo)) {
                    found.lying = e.id;
                    break;
                }
        }
    }
    return found;
}

EntityId Game::lockOn(const Entity& door, bool orMakes) const {
    return Openers::lockOn(*world_, door, [&](const std::string& item) { return inventory_.count(item) > 0 || (orMakes && canMake(*this, item)); });
}

bool Game::burns(const Entity& e) {
    return e.className == "idTrigger_Hurt" && e.present() && e.activatable && e.touchable && e.clip && e.clipBounds.valid() && e.fields.boolean("playerCanActivate", true) && !(e.logic && e.logic->idle());
}

bool Game::inFire(Vec3 feet) const {
    const Aabb who{feet - Vec3{kBody, kBody, 0}, feet + Vec3{kBody, kBody, kStandHeight}};
    const std::vector<EntityId>& hurt = world_->ofClass("idTrigger_Hurt");
    return std::any_of(hurt.begin(), hurt.end(), [&](EntityId id) { const Entity& e = *world_->get(id); return burns(e) && e.clipBounds.overlaps(who); });
}

// What somebody has turned off is no longer in the way. But where it comes and goes by itself, the way does not.
void Game::watchFires() {
    for (const EntityId id : world_->ofClass("idTrigger_Hurt")) {
        const Entity& e = *world_->get(id);
        const bool now = burns(e);
        Fire& f = fires_[e.id];
        if (now && !std::exchange(f.on, now)) ++f.lit;
        if (f.on = now; now) f.last = seconds();
    }
}

bool Game::mayBurn(const Entity& e) const {
    if (e.className != "idTrigger_Hurt") return false;
    if (burns(e)) return true;
    const auto it = fires_.find(e.id);
    return it != fires_.end() && it->second.lit > kFlickers && seconds() - it->second.last < kStaysOff;
}

// Of those with a key, some take it at a button beside them. And a script may leave one shut, but not locked.
static bool opensByHand(const World& world, const Entity& self, const DoorLogic& door) {
    if (door.locked() && !door.hasKey(world, self)) return false;
    return door.usable();
}

Game::Locks Game::locksOnTheWay() {
    Locks out;
    const std::deque<Entity>& all = world_->entities();
    const auto lying = [&](const std::string& item) {
        for (const EntityId id : openers_.things(*world_, item))
            if (world_->get(id)->present()) return id;
        return kNoEntity;
    };
    // One that says it is locked, and that nobody here has to do with, stays like that.
    std::unordered_set<std::string_view, NameHash, SameName> aimedAt;
    const auto forGood = [&](const Entity& door, const DoorLogic& d) {
        if (!d.usable()) return false;
        if (aimedAt.empty())
            for (const Entity& e : all)
                if (e.active)
                    aimedAt.insert(e.targets.begin(), e.targets.end());
        return aimedAt.count(door.name) == 0;
    };
    // A blast door is made of several pieces, and past one of them stands the next.
    std::vector<Aabb> pieces;
    for (const EntityId id : world_->doors()) {
        const Entity& e = *world_->get(id);
        const DoorLogic* const d = e.present() ? dynamic_cast<const DoorLogic*>(e.logic.get()) : nullptr;
        if (!d) continue;
        pieces.clear(), solids_->boxesOf(e.id, pieces);
        if (pieces.empty()) continue;
        if (d->state() == DoorLogic::State::Open) out.open.insert(out.open.end(), pieces.begin(), pieces.end());
        if (d->state() != DoorLogic::State::Closed || opensByHand(*world_, e, *d)) continue;
        EntityId key = !d->locked() || d->hasKey(*world_, e) ? kNoEntity : lying(e.fields.text("requiredKey"));
        bool never = key == kNoEntity && forGood(e, *d) && lockOn(e, true) == kNoEntity;
        // What grinds the lock off may lie about as well. If not, whoever stands before it for a while finds a last one.
        if (never)
            if (const Entity* const lock = world_->get(Openers::lockOn(*world_, e, [](const std::string&) { return true; })))
                key = lying(lock->fields.text("requiredInvDecl", "inventory/lockgrinder")), never = false;
        for (const Aabb& box : pieces)
            if (key != kNoEntity) out.keys.push_back({box, key});
            else out.shut.push_back({box, never}), out.doors.push_back(e.id);
    }
    // A force field may have nothing solid about it. Which of them something opens is found out one by one, and again
    // from time to time; as long as there is such a one, the others stay.
    std::vector<EntityId> fields;
    for (const EntityId id : world_->ofClass("idTrigger_Hurt"))
        if (const Entity& e = *world_->get(id); burns(e) && lowerName(e.fields.text("damageDecl")).find("regimefield") != std::string::npos) fields.push_back(e.id);
        else if (burns(e) && sameName(e.fields.text("damageDecl"), "damage/crossbow/electric_shock")) fields.push_back(e.id);  // a fence of the same kind
    for (auto it = fields_.begin(); it != fields_.end();) it = std::find(fields.begin(), fields.end(), it->first) == fields.end() ? fields_.erase(it) : std::next(it);
    if (!fields.empty()) {
        const auto unknown = std::find_if(fields.begin(), fields.end(), [&](EntityId id) { return !fields_.count(id); });
        const EntityId ask = unknown != fields.end() ? *unknown : fields[fieldsAsked_++ % fields.size()];
        fields_[ask] = openerOf(*world_->get(ask)) != kNoEntity;
    }
    const bool some = std::any_of(fields_.begin(), fields_.end(), [](const auto& f) { return f.second; });
    for (const EntityId id : fields) {
        const auto known = fields_.find(id);
        const Aabb& box = world_->get(id)->clipBounds;
        out.shut.push_back({box, some && known != fields_.end() && !known->second}), out.doors.push_back(id), out.fields.push_back({box, id});
    }
    return out;
}

EntityId Game::Locks::doorOn(const std::vector<Vec3>& line, bool forGood) const {
    for (size_t i = 0; i + 1 < line.size(); ++i)
        for (size_t k = 0; k < shut.size(); ++k)
            if (shut[k].forGood == forGood && FloorWay::crosses(line[i], line[i + 1], shut[k].box)) return doors[k];
    return kNoEntity;
}

EntityId Game::Locks::keyFor(const std::vector<Vec3>& line) const {
    for (size_t i = 0; i + 1 < line.size(); ++i)
        for (const auto& [box, key] : keys)
            if (FloorWay::crosses(line[i], line[i + 1], box)) return key;
    return kNoEntity;
}

bool Game::Locks::on(const std::vector<Vec3>& line, bool forGood) const {
    for (size_t i = 0; i + 1 < line.size(); ++i)
        for (const FloorWay::Shut& s : shut)
            if ((s.forGood || !forGood) && FloorWay::crosses(line[i], line[i + 1], s.box)) return true;
    return false;
}

// Whether the level itself leaves the player room there, but for what he steps over.
bool Game::hasRoom(Vec3 feet) const {
    constexpr float kOver = 24, kDeep = 3;
    const Capsule body{14, kStandHeight - kOver - 6};
    Contact c;
    feet.z += kOver;
    return !deepestContact(assets_.solids.solid(), body, feet, kDeep, c) && !deepestContact(assets_.solids.clip(Mover::Player), body, feet, kDeep, c);
}

// Where he may be led: there is room, and nothing that would kill him.
Fits Game::wayFits() const {
    std::vector<Aabb> hurts;
    for (const EntityId id : world_->ofClass("idTrigger_Hurt"))
        if (const Entity& e = *world_->get(id); mayBurn(e)) hurts.push_back(e.clipBounds);
    return [this, hurts = std::move(hurts)](Vec3 p) { return hasRoom(p) && std::none_of(hurts.begin(), hurts.end(), [&](const Aabb& b) { return b.overlaps({p + Vec3{-16, -16, 0}, p + Vec3{16, 16, kStandHeight}}); }); };
}

// Outdoors nobody walks round by the road, or climbs the wall beside it, if nothing at all is between him and the goal.
bool Game::openGround() const {
    if (driving() || assets_.roads.empty() || !playerAlive()) return false;
    const float far = length(wayTo_ - motion_.feet);
    if (far < 2 * kBeforeGoal || far > kOpenTo || (guide_.known() && guide_.length() < kDetour * far)) return false;
    Vec3 before = lerp(wayTo_, motion_.feet, kBeforeGoal / far);
    if (!walksTo([this](Vec3 a, Vec3 b, TraceHit& hit) { return solids_->trace(a, b, kContentsSolid | kContentsPlayerClip, hit); }, motion_.feet, before, wayFits())) return false;
    return std::fabs(before.z - wayTo_.z) <= kLevelWith;
}

// If it is not free after all a few steps on, it is not tried again from there: else the arrow leads to and fro between two places.
bool Game::straightOn() {
    if (lengthSq(wayTo_ - straightTo_) > 1) straightTo_ = wayTo_, straight_ = notStraight_ = false;
    if (notStraight_ && lengthSq(motion_.feet - notFrom_) < 400 * 400) return false;
    const bool open = openGround();
    if (straight_ && !open && !driving()) notStraight_ = true, notFrom_ = motion_.feet;
    return straight_ = open;
}

// To a door on a slope that no road and no path leads to, see last_stretch.h.
std::vector<Vec3> Game::overLand() {
    if (driving() || wayToCar_ || assets_.roads.empty() || !playerAlive()) return {};
    const bool was = lastStretch_->needed();
    std::vector<Vec3> way = lastStretch_->look(assets_.solids, solids_.get(), [this](Vec3 a, Vec3 b, TraceHit& hit) { return solids_->trace(a, b, kContentsSolid | kContentsPlayerClip, hit); }, guide_.line(), motion_.feet, wayTo_, world_->passages());
    if (!was && lastStretch_->needed()) log("nothing leads straight there: looks for a way over the ground");
    return way;
}

// Nothing else is to be done first for it, such as to fetch a key.
bool Game::atHand() const {
    return useTarget_ != kNoEntity && useTarget_ == wayFor_ && wayOpener_ == kNoEntity && wayKey_ == kNoEntity && !wayToCar_ && !driving();
}

// See arrow_sway.h.
void Game::holdArrow() {
    // Across a counter the way there ends at some corner beside him.
    if (wayKnown_ && atHand()) {
        way_ = wayTo_ = wayForPlace_;
        guide_.follow({motion_.feet, wayTo_}, [this](Vec3 at, float& height) { return floorAt(at, height); });
        return hold_.drop();
    }
    if (!wayKnown_ || driving() || climbing_ || !guide_.known()) return hold_.drop();
    const bool held = hold_.holds();
    // Not where it leads now to one thing and now to another, such as to what is to be shot and to where that is seen from.
    const std::vector<Vec3> way = hold_.look(motion_.feet, way_, wayTo_, guide_.line(), length(wish_) > 0.3f);
    if (way.empty()) return;
    if (!held) log("the arrow turns round and round: it stays with one way");
    guide_.follow(way, [this](Vec3 at, float& height) { return floorAt(at, height); });
    way_ = wayAhead(kWalkAhead) + Vec3{0, 0, 40};
}

// Out of a trailer or round a rock first, see way_out.h. False if there is no need or no way.
// Everything that was found out while the player went about here, and that a saved game does not hold either.
void Game::watchArrow() {
    if (!wayKnown_ || driving() || climbing_ || atHand()) return sway_.drop(), noCar_.drop(), void(missed_ = 0);
    missCar();
    if (!sway_.look(motion_.feet, way_, wayForPlace_, length(wish_) > 0.3f)) return;
    log("the arrow points to and fro: looks afresh");
    staysShut_.forget(), floorWay_->clear(), lastStretch_->clear(), guide_.clear();
    bars_.clear(), behind_.clear(), carShut_.clear();
    wayDoor_ = wayBlocked_ = wayKey_ = wayNoCar_ = kNoEntity;
    wayShort_ = wayNone_ = false;
    wayOut_.clear(), outSearch_.drop(), tries_.drop(), searchOut_ = 0;
}

// Every half second. Somewhere that nobody was meant to get to there may be no way on at all, and then no arrow comes. That there is
// something in the menu for it is said once all has been looked through and it has been quiet for a while.
void Game::missWay() {
    // Somebody has to fall first, and stands where no way leads to him: up on a gallery, say. Fists do nothing there.
    if (!wayMan() || guide_.known()) unreached_ = 0;
    else if (playerAlive() && (unreached_ += 0.5f) >= kUnreached) unreached_ = 0, lastMagazine();
    // Or he is before some part of a machine that has shut behind him, which nothing is known to open again: that way out is none for now.
    const Entity* const part = wayKnown_ && wayDoorFor_ == wayFor_ && wayOpener_ == kNoEntity && wayKey_ == kNoEntity && !wayMan() ? world_->get(wayDoor_) : nullptr;
    const Entity* const exit = part && part->present() && (part->className == "idMover" || part->className == "idDynamicEntity") ? world_->get(wayFor_) : nullptr;
    const Aabb& shut = wayDoorBox_;
    const Vec3 at = motion_.feet, beside = shut.valid() ? Vec3{std::clamp(at.x, shut.min.x, shut.max.x), std::clamp(at.y, shut.min.y, shut.max.y), std::clamp(at.z, shut.min.z, shut.max.z)} : at;
    if (!exit || exit->className != "idVolume_ShowGui_Leveltransition" || driving() || foughtHere() || length(beside - at) > kBeforeLock) beforePart_ = 0;
    else if ((beforePart_ += 0.5f) >= kShutBehind) beforePart_ = 0, options_.story->exitIsBarred(exit->id, part->id, part->origin);
    // Or he stands before a door that has locked for good, and the arrow only leads up to it.
    const Entity* const door = wayKnown_ && wayOpener_ == kNoEntity && wayKey_ == kNoEntity && !wayMan() ? world_->get(wayDoor_) : nullptr;
    const DoorLogic* const lock = door && door->present() ? doorOf(world_->get(wayDoor_)) : nullptr;
    const bool before = lock && lock->locked() && lockOn(*door) == kNoEntity && length(door->origin - motion_.feet) < kBeforeLock;
    if ((wayKnown_ && !before) || !wayAsked_ || options_.story->visiting()) return void(noWayFor_ = std::min(noWayFor_, 0.0f));
    if (driving() || climbing_ || !playerAlive() || !playerGrounded() || (floorWay_->seeking() && !before) || phase_ != Phase::Playing || foughtHere()) return;
    if ((noWayFor_ += 0.5f) < (before ? kSaysLocked : kSaysNoWay)) return;
    noWayFor_ = -kSaysNoWayAgain;
    news("No way on from here?", "The menu has “Stuck? Back to the start of this place”.", 9);
    log("no way on from here: tells of the menu");
}

bool Game::foughtHere() const {
    if (sinceHurt_ < kHitLately) return true;
    return std::any_of(bandits_.begin(), bandits_.end(), [&](const auto& b) {
        const Entity* const e = b->dead() || !b->threatens() ? nullptr : world_->get(b->entity());
        return e && e->present() && length(b->feet() - motion_.feet) < kCarNear;
    });
}

// It rolled into a pit that kills whoever climbs or jumps after it: well below the top of what does that, and in the open.
bool Game::carInPit() const {
    const Vehicle& v = car_->vehicle;
    if (length(v.velocity()) > kRolls) return false;
    const Vec3 at = v.position();
    return std::any_of(world_->entities().begin(), world_->entities().end(), [&](const Entity& e) {
        if (!e.present() || e.className != "idTrigger_Hurt" || !e.clipBounds.valid() || !e.fields.boolean("playerCanActivate", true)) return false;
        const Vec3 &lo = e.clipBounds.min, &hi = e.clipBounds.max;
        if (at.x < lo.x || at.x > hi.x || at.y < lo.y || at.y > hi.y || at.z > hi.z - kPitDeep) return false;
        TraceHit hit;
        return at.z > lo.z || !solids_->trace(at + Vec3{0, 0, 100}, {at.x, at.y, lo.z}, kContentsSolid, hit);
    });
}

void Game::missCar() {
    if (!wayToCar_ || !car_) return noCar_.drop(), void(missed_ = 0);
    if (playerAlive() && carInPit()) return fetchCar(true);
    const Vehicle& v = car_->vehicle;
    if (v.canEnter(motion_.feet) || v.canTurnOver(motion_.feet)) return noCar_.drop(), void(missed_ = 0);
    if (length(v.velocity()) > kRolls) return noCar_.drop();
    if (foughtHere() || !noCar_.look(motion_.feet, v.position(), wish_)) return;
    // Where the floor leads up to it he may only have looked about here. But then not twice.
    NavScratch scratch;
    NavPath path;
    NavOptions how;
    how.maxDrop = 320;
    const bool leads = !assets_.nav.empty() && assets_.nav.findPath(motion_.feet, v.position(), how, scratch, path) && path.complete && !path.points.empty() && v.canEnter(path.points.back().position);
    if (++missed_ > 1 || !leads) fetchCar(true);
}

// The nearest place of the road may be the middle of a bridge, and between him and that a gorge. Then to the nearest one that
// he simply walks to. If there is none, as on the run-up of a leap, only his vehicle gets him on: `toCar`.
bool Game::ontoRoad(Vec3& on, bool& toCar) {
    beyondGap_.clear();
    constexpr float kNear = 1500, kFar = 4000, kBeside = 150, kHole = 72, kApart = 120, kLevel = 60, kDeep = 170;  // the last: too deep to be climbed out of again
    constexpr int kTries = 24;
    const std::vector<Vec3>& line = guide_.line();
    if (driving() || assets_.roads.empty() || !motion_.grounded || line.size() < 3) return false;
    const Vec3 feet = motion_.feet;
    const Traces trace = [this](Vec3 a, Vec3 b, TraceHit& hit) { return solids_->trace(a, b, kContentsSolid | kContentsPlayerClip, hit); };
    const auto onRoad = [&](Vec3 p) {
        for (const RoadNetwork::Road& r : assets_.roads.roads())
            for (size_t i = 0; i + 1 < r.points.size(); ++i) {
                const Vec3 a = r.points[i].position, d = r.points[i + 1].position - a;
                if (const float l = lengthSq(d); l > 0 && lengthSq(a + d * clampf(dot(p - a, d) / l, 0, 1) - p) < kBeside * kBeside) return true;
            }
        return false;
    };
    // The stretch before the road, and whether there is a hole in it.
    float hole = 0, along = 0, most = 0;
    TraceHit hit;
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        const Vec3 a = line[i], d = line[i + 1] - a;
        const float far = std::hypot(d.x, d.y);
        if ((along += far) > kFar) return false;
        for (float at = 0; at < far; at += 24) {
            const Vec3 p = a + d * (at / far);
            hole = trace(p + Vec3{0, 0, 80}, p - Vec3{0, 0, kDeep}, hit) ? 0 : hole + std::min(24.0f, far - at);
            most = std::max(most, hole);
        }
        if (onRoad(line[i + 1])) break;
    }
    if (most < kHole || walksAlong(trace, line, along, wayFits())) return false;
    const std::vector<Vec3> places = roadNear(feet, kNear, kApart);
    std::vector<Vec3> tried;
    for (const Vec3& p : places) {
        if (std::any_of(tried.begin(), tried.end(), [&](Vec3 t) { return lengthSq(t - p) < 0.8f * kApart * kApart; })) continue;
        if (int(tried.size()) >= kTries) break;
        tried.push_back(p);
        Vec3 to = p;
        if (!walksTo(trace, feet, to, wayFits()) || std::fabs(to.z - p.z) >= kLevel) continue;
        // One that only vehicles leap off leads nobody on: on foot the way begins on another road.
        const std::vector<RoadPoint> way = assets_.roads.route(p, wayTo_, RoadNetwork::Use::Walk);
        if (!way.empty() && length(way.front().position - p) < kBeside) return on = to, true;
    }
    beyondGap_ = places;
    if (!car_ || !car_->started || onFootHere() || (!car_->kind->key.empty() && inventory_.count(car_->kind->key) == 0)) return false;
    // As far as its side: it is in the way itself.
    const Vec3 car = car_->vehicle.position();
    const float left = length(car - feet);
    if (car_->vehicle.canEnter(feet)) on = car, toCar = true;
    else if (Vec3 to = lerp(car, feet, std::min(1.0f, kBeside / std::max(1.0f, left))); left < kNear && walksTo(trace, feet, to, wayFits()) && std::fabs(to.z - car.z) < kLevel + 20) on = car, toCar = true;
    return toCar;
}

constexpr float kRoadIsFree = 600;  // so far one has to get along a road, for it to be a way round

bool Game::leaveShed() {
    const BcmModel& solid = assets_.solids.model();
    const Vec3 feet = motion_.feet;
    // Round a gorge no floor of the paths is needed.
    const bool edge = !beyondGap_.empty() || outSearch_.toPlaces();
    if (driving() || assets_.roads.empty() || (assets_.nav.empty() && !edge)) return wayOut_.clear(), false;
    const auto away = [&](Vec3 p) { return std::hypot(p.x - feet.x, p.y - feet.y); };
    // The goal is before him already. It may be inside of a gate or a chest, so the last bit does not count.
    if (const float left = length(wayTo_ - feet); left < kInSight && (left < kInTheThing || wayIsFree(solid, {feet, lerp(wayTo_, feet, kInTheThing / left)}, kInSight))) return wayOut_.clear(), false;
    // On to the next corner as soon as nothing is between him and it, or he would have to go back to one that he cut.
    const Fits fits = wayFits();
    while (!wayOut_.empty() && (away(wayOut_.front()) < 30 || (wayOut_.size() > 1 && away(wayOut_[1]) < 130 && walksAlong(solid, {feet, wayOut_[1]}, 200, fits)))) wayOut_.erase(wayOut_.begin()), tries_.onwards();
    constexpr float kAstray = 200;
    if (!wayOut_.empty() && away(wayOut_.front()) > kAstray) wayOut_.clear();
    tries_.at(feet);
    // Past the obstacle the arrow's own way holds again; and a way round on which one gets stuck is none. The search only
    // knows the level itself: the leaf of an open door may be before a corner.
    if (!wayOut_.empty() && tries_.stuck()) tries_.giveUp(wayOut_.front(), ticks_), wayOut_.clear(), log("in vain that way round");
    if (!wayOut_.empty() && !outOfShed_ && !downMountain_ && walksAlong(solid, guide_.line(), 500, fits) && !(obstacle_ && comesBy(guide_.line(), *obstacle_, 40))) wayOut_.clear();
    if (!wayOut_.empty()) return true;
    if (outSearch_.state() == WayOutSearch::State::Searching) return false;  // soon
    if (outSearch_.state() == WayOutSearch::State::Found && lengthSq(outSearch_.from() - feet) < 200.0f * 200) {
        wayOut_ = outSearch_.corners(), downMountain_ = outSearch_.far();
        cutShort(solid, feet, wayOut_, kAstray - 10, fits);
    }
    const auto leads = [this, &solid, fits, to = wayTo_](Vec3 p) {
        const std::vector<RoadPoint> way = assets_.roads.route(p, to, RoadNetwork::Use::Walk);
        if (way.empty() || length(way.front().position - p) >= 150) return false;
        // Not back to the same railing, which the roads for people may lead through.
        std::vector<Vec3> on;
        for (const RoadPoint& r : way) on.push_back(r.position);
        return walksAlong(solid, on, kRoadIsFree, fits);
    };
    if (outSearch_.state() == WayOutSearch::State::None) {
        log("no way round found");
        constexpr float kFar = 10000, kApart = 300;
        const bool narrow = std::exchange(outNarrow_, false);
        if (outSearch_.far()) {
            farBefore_.looked(feet);
            // Its squares are larger than the way out of a narrow place may be.
            if (outSearch_.shutIn()) return outNarrow_ = true, outSearch_.onto(feet, roadNear(feet, kFar, kApart), leads, fits), false;
        } else if (outSearch_.toPlaces() && !narrow) gapBefore_.looked(feet);
        // High up on a mountain the nearest road is below a cliff, and the way down to another begins far from here.
        if (!outSearch_.far() && !narrow && !outOfShed_ && !assets_.roads.empty() && farBefore_.counts(feet)) {
            return outSearch_.onto(feet, roadNear(feet, kFar, kApart), leads, fits, false, true), false;
        }
    }
    outSearch_.drop();
    if (!wayOut_.empty() && tries_.vain(wayOut_.front(), ticks_)) wayOut_.clear();
    if (!wayOut_.empty()) return tries_.onwards(), log("a way round, by " + std::to_string(wayOut_.size()) + " corners"), true;
    if (ticks_ < searchOut_) return false;
    // Or somebody gets no further, as before a pipe that the paths know nothing of.
    const bool shed = !assets_.nav.empty() && hasRoof(solid, feet) && isCutOff(solid, assets_.nav, feet) && !wayIsFree(solid, guide_.line());
    const bool walled = wallBefore_.counts(feet) && guide_.known() && !wayIsFree(solid, guide_.line(), 300);
    // Nor has anybody to fall into a gorge first, that the way leads round in a curve.
    const bool gap = !beyondGap_.empty() && gapBefore_.counts(feet);
    if (!shed && !gap && ((!tries_.stuck() && !walled) || !guide_.known() || walksAlong(solid, guide_.line(), 300, fits))) return false;
    searchOut_ = ticks_ + 4 * uint64_t(kTicksPerSecond);  // it takes a moment
    outOfShed_ = shed, outNarrow_ = false;
    obstacle_.reset();
    if (walled && !tries_.stuck()) wallBefore_.looked(feet);
    if (gap) return outSearch_.onto(feet, beyondGap_, leads, fits), false;
    if (Vec3 at; walled && wayMeets(solid, guide_.line(), 300, at)) obstacle_ = at;
    outSearch_.begin(feet, wayTo_, shed ? std::vector<Vec3>() : guide_.line(), fits, [this](Vec3 a, Vec3 b, TraceHit& hit) { return solids_->trace(a, b, kContentsSolid | kContentsPlayerClip, hit); });
    return false;
}

// What one can stand on, near a point that is about on the ground.
bool Game::floorAt(Vec3 at, float& height, uint32_t contents, float above) const {
    TraceHit hit;
    if (!solids_->trace(at + Vec3{0, 0, above}, at - Vec3{0, 0, 160}, contents, hit) || hit.normal.z < 0.5f) return false;
    height = hit.position.z;
    return true;
}

bool Game::groundUnder(Vec3 at, float& height) const {
    TraceHit hit;
    if (!solids_->trace(at + Vec3{0, 0, 16}, at - Vec3{0, 0, 16}, kContentsSolid | kContentsIkClip, hit) || hit.normal.z < 0.6f) return false;
    height = hit.position.z;
    return true;
}

const std::string& Game::lacking(const std::string& job) const {
    const auto [it, fresh] = lacking_.try_emplace(lowerName(job));
    if (fresh && !job.empty() && options_.story)
        for (const std::string& map : options_.story->levelsOf(job))
            if (it->second.empty() && map != lowerName(world_->map())) it->second = noWayTo(map);
    return it->second;
}

// A place without its files: once for each, when the job leads there and when its door is near.
void Game::warnOfMissing() {
    constexpr float kNear = 1200, kNearDriving = 5000, kFloors = 400;
    if (!options_.notHere || ticks_ % kTicksPerSecond != 0 || ticks_ < 3 * kTicksPerSecond) return;
    const auto say = [&](const std::string& why) {
        if (!warned_.insert(why).second) return;
        news_.push_back({"", why, 9}), log("says " + why);
    };
    if (!exitsKnown_) {
        exitsKnown_ = true;
        std::map<std::string, std::string> known;
        for (const Entity& e : world_->entities())
            if (e.clip)
                for (const std::string& map : mapsBehind(*world_, e)) {
                    const auto [it, fresh] = known.try_emplace(map);
                    if (fresh) it->second = options_.notHere(map);
                    if (!it->second.empty()) notHere_.push_back({e.id, it->second});
                }
    }
    if (const std::string job = options_.story->objective(*world_).job; !job.empty()) {
        const std::string& why = lacking(job);
        if (!why.empty()) say(why);
    }
    const Vec3 at = playerFeet();
    for (const auto& [id, why] : notHere_) {
        const Entity* e = world_->get(id);
        if (!e || warned_.count(why) || !transitionAvailable(*world_, *e)) continue;
        const Vec3 d = (e->clipBounds.min + e->clipBounds.max) * 0.5f - at;
        if (std::hypot(d.x, d.y) < (driving() ? kNearDriving : kNear) && std::fabs(d.z) < kFloors) say(why);
    }
}

constexpr float kSaidAll = 0.6f;  // seconds; between two sentences it is quiet for a moment
constexpr float kJobWaits = 60;

void Game::tellNews() {
    warnOfMissing();
    using Kind = Notice::Kind;
    bool things = false, money = true;
    // What a new job is about waits until whoever gave it has said all, as there may be no room for both.
    saidNothing_ = people_ && !people_->subtitle().text.empty() ? 0 : saidNothing_ + kStep;
    // The words may begin a moment after the job, and while another message is still up.
    const bool later = newJobFor_ < kSaidAll || ((saidNothing_ < kSaidAll || messageFor_ > 0 || !news_.empty()) && newJobFor_ < kJobWaits);
    const float waited = std::exchange(newJobFor_, 0);
    std::set<std::string> waiting;
    for (Notice& n : options_.story->takeNotices()) {
        if ((n.kind == Kind::JobAccepted && later) || (n.kind == Kind::JobReady && waiting.count(n.decl))) {
            waiting.insert(n.decl);
            if (waited <= 0 && newJobFor_ <= 0) sound("ui/event/job_updated", playerEye());
            newJobFor_ = waited + kStep;
            options_.story->tellLater(std::move(n));
            continue;
        }
        if (const JobState s = world_->jobs().state(n.decl); n.kind == Kind::JobAccepted && s != JobState::Accepted && s != JobState::ReadyToTurnIn) continue;  // over in the meantime
        const std::string name = n.key.empty() ? "" : assets_.strings.get(n.key);
        switch (n.kind) {
        case Kind::JobAccepted:
            news_.push_back({name, assets_.strings.get(world_->jobs().jobSummary(n.decl)), 7});
            log("tells of " + n.decl);
            // Rather now than at the door.
            if (const std::string& why = lacking(n.decl); !why.empty()) warned_.insert(why), news_.push_back({name, why, 9}), log("says " + why);
            if (waited <= 0) sound("ui/event/job_updated", playerEye());
            break;
        case Kind::JobReady:
            news_.push_back({"Ready to hand in", name, 6});
            sound("ui/event/job_readytoturnin", playerEye());
            break;
        case Kind::JobCompleted:
            news_.push_back({"Job complete", name, 6});
            sound("ui/event/job_completed", playerEye());
            break;
        case Kind::JobFailed: news_.push_back({"Job failed", name, 6}); break;
        case Kind::Item:
            got(n.decl, n.count);
            things = true, money &= sameName(n.decl, "inventory/currency/currency_unit");
            break;
        case Kind::Note: break;  // the objective shows it
        }
        log("news " + n.decl);
    }
    if (things) sound(money ? "ui/pickup/money" : "ui/pickup/item", playerFeet());
    if (messageFor_ > 0 || news_.empty()) return;
    message(news_.front().title, news_.front().text, news_.front().seconds);
    news_.pop_front();
}

bool Game::useStory(const GameInput&, bool pressed) {
    const Vec3 eye = playerEye(), ahead = forwardFromAngles(yaw_, pitch_);
    if (people_ && people_->offer()) return true;
    const auto facingTo = [&](Vec3 p, float height) {  // height: how much that counts
        const Vec3 d = p - eye;
        return dot(normalize(Vec3{d.x, d.y, d.z * height}), normalize(Vec3{ahead.x, ahead.y, ahead.z * height}));
    };
    // What lies out of reach of the feet, on a counter or a shelf.
    size_t best = pickups_.size(), tooMuch = best;
    float facing = -1, seen = -1;
    for (size_t i = 0; i < pickups_.size(); ++i) {
        const Entity* e = world_->get(pickups_[i].entity);
        if (!e || !e->present() || !options_.story->canTake(*world_, e->id)) continue;
        const Vec3 d = e->origin - eye;
        if (d.x * d.x + d.y * d.y > kTakeReach * kTakeReach || std::fabs(d.z) > 100) continue;
        const float f = facingTo(e->origin, 1);
        // It would be gone, and he would have nothing of it. Unless something waits for that.
        const bool full = !canCarryMore(pickups_[i].item) && !world_->takingCounts(e->id);
        if (f <= (full ? seen : facing) || facingTo(e->origin, 0.4f) < 0.85f || !canReach(eye, e->origin + Vec3{0, 0, 4}, e->id, kClutter, kCounter) || behindHatch(*e)) continue;
        if (full) seen = f, tooMuch = i;
        else facing = f, best = i;
    }
    // Somebody behind the counter must not keep the player from what lies on it.
    Person* p = people_ && people_->usable() != kNoEntity ? people_->find(people_->usable()) : nullptr;
    if (p && (best == pickups_.size() || facingTo(p->head(), 1) > facing)) {
        useTarget_ = p->entity();
        prompt_ = p->talking() ? "Continue" : !p->name().empty() ? "Talk to " + p->name() : "Talk";
        if (pressed) people_->use(*world_);
        return true;
    }
    std::string key;
    // The vehicle may stand right before a way out: then it is the one of the two that the player looks at.
    const auto looksAtCar = [&](EntityId way) {
        if (!car_ || !(car_->vehicle.canEnter(motion_.feet) || car_->vehicle.canTurnOver(motion_.feet))) return false;
        const Entity& e = *world_->get(way);
        const float car = facingTo(car_->vehicle.middle(), 0.3f);
        return car > 0.8f && car > facingTo(e.clipBounds.valid() ? e.clipBounds.center() : e.origin, 0.3f);
    };
    if (const EntityId way = transitionAt(*world_, motion_.feet, yaw_, &key); way != kNoEntity && !looksAtCar(way)) {
        prompt_ = key.empty() ? "" : assets_.strings.get(key);
        if (prompt_.empty()) prompt_ = "Continue";
        useTarget_ = way;
        if (pressed) world_->use(way, world_->player());
        return true;
    }
    if (best < pickups_.size()) {
        const std::string name = itemName(pickups_[best].item);
        prompt_ = name.empty() ? "Take" : "Take " + name;
        useTarget_ = pickups_[best].entity;
        if (pressed) take(best);
        return true;
    }
    // A lever or a door beside the vehicle, when that is what the player looks at.
    const auto looksAtThing = [&] {
        const float vehicle = facingTo(car_->vehicle.middle(), 0.3f);
        for (const Entity& e : world_->entities()) {
            if (!e.present() || lengthSq(e.origin - eye) > 200 * 200) continue;
            const bool door = e.className == "idDoor_Parametric";
            if (!door && !world_->promptOf(e)) continue;
            const Vec3 at = gripOf(e), d = at - eye;
            if (d.x * d.x + d.y * d.y > (door ? kDoorReach * kDoorReach : 160.0f * 160) || std::fabs(d.z) > 140) continue;
            if (const float f = facingTo(at, 0.3f); f > 0.9f && f > vehicle && canReach(eye, at, e.id, door ? 30 : 70)) return true;
        }
        return false;
    };
    if (const bool over = car_ && car_->vehicle.canTurnOver(motion_.feet); (over || (car_ && car_->vehicle.canEnter(motion_.feet))) && !looksAtThing()) {
        const std::string& need = car_->kind->key;
        if (!need.empty() && inventory_.count(need) == 0) {
            prompt_ = "The key is missing";
            return false;
        }
        prompt_ = over ? "Turn it over and drive" : "Drive";
        if (pressed) {
            if (over) car_->vehicle.recover();
            enterCar();
        }
        return true;
    }
    if (tooMuch < pickups_.size()) prompt_ = "You cannot carry more of this";
    return false;
}

// ---- What some classes of the level tell; see world/entities_effects.cpp.

void Game::signal(const Event& e) {
    const Entity* self = world_->get(e.entity);
    if (!self) return;
    if (e.text == "power off") {
        silence(uint64_t(e.entity));  // the hum of what works
    } else if (e.text == "vehicle") {
        bringCar(e);
    } else if (e.text == "area") {
        if (const std::string name = assets_.strings.get(e.text2); !name.empty() && name != area_) area_ = name, news_.push_back({"", name, 4});
    } else if (e.text == "voice" && self->fields.text("voiceOver").empty()) {  // else the scenes say it
        tell(e.text2, self->origin, uint64_t(self->id), true);
    } else if (e.text == "board" && people_) {
        people_->readBoard(*world_, e.entity);
    } else if (e.text == "equip") {
        selectWeapon(e.text2);
    } else if (e.text == "effect off") {
        silence(uint64_t(self->id));
    } else if (e.text == "effect" || e.text == "effect on") {
        const std::string name = lowerName(e.text2);
        // What is known of it is shown as it is; see level_effects.cpp.
        if (assets_.particles.find(name)) return;
        if (const auto fx = self->className == "idEntityFx" ? assets_.effectDecls.fx(name) : nullptr)
            if (std::any_of(fx->parts.begin(), fx->parts.end(), [&](const FxPart& p) { return !p.particle.empty() && assets_.particles.find(p.particle); })) return;
        const bool blast = std::any_of(std::begin(kBlasts), std::end(kBlasts), [&](const char* b) { return name.find(b) != std::string::npos; });
        if (!blast || lengthSq(self->origin - playerEye()) > 6000.0f * 6000) return;
        if (burst(self->origin, true)) return;
        for (int i = 0; i < 9; ++i) {
            const Vec3 way{looks(-1, 1), looks(-1, 1), looks(0.1f, 1)};
            effects_.push_back({Effect::Kind::Dust, self->origin + way * 60, way * 220, 0, looks(1.2f, 2.4f), looks(150, 280)});
        }
        effects_.push_back({Effect::Kind::Flash, self->origin + Vec3{0, 0, 30}, {}, 0, 0.16f, 520});
    }
}

// ---- The vehicle.

void Game::bringCar(const Event& e) {
    const Entity* spot = world_->get(e.entity);
    GameAssets::Car* kind = assets_.carFor(e.text2);
    if (!kind || !spot || driving()) return;
    if (!car_ || car_->kind != kind) {
        car_ = std::make_unique<Car>(*kind, assets_.solids.model());
        const Entity* own = world_->find(kind->entity);
        car_->entity = own ? own->id : kNoEntity;
    }
    car_->vehicle.place(spot->origin, std::atan2(spot->axis.x.y, spot->axis.x.x));
    car_->trail.clear();
    saveWish_ = true;
    log("the vehicle is at " + spot->name);
}

// Where a mission ends far from where one left the vehicle, the level has another waiting outside, and a target to hand
// it over that nothing sets off. There is only one here, so that one comes.
void Game::findCar() {
    if (!car_ || driving() || lengthSq(car_->vehicle.position() - motion_.feet) < kCarFar * kCarFar) return;
    for (const Entity& e : world_->entities()) {
        if (e.className != "idTarget_AssignVehicle" || !e.present() || e.targets.empty()) continue;
        const Entity* spare = world_->find(e.targets[0]);
        const std::string key = lowerName(e.fields.text("keyDecl"));
        if (!spare || spare->className != "idVehicle_Car" || !spare->present() || assets_.isOwnCar(spare->name)) continue;
        if (key != car_->kind->key || inventory_.count(key) == 0 || lengthSq(spare->origin - motion_.feet) > kCarNear * kCarNear) continue;
        const EntityId taken = spare->id;
        world_->activate(e.id, world_->player());
        world_->setHidden(taken, true);
        return;
    }
}

// The one he chose in the garage, or the best that he has.
GameAssets::Car* Game::garageCar() const {
    GameAssets::Car* kind = assets_.carFor(Garage(*options_.story).car());
    if (kind && inventory_.count(kind->key) <= 0) kind = nullptr;
    for (const char* key : {"inventory/keys/monarch", "inventory/keys/cuprino", "inventory/keys/dunebuster"})
        if (!kind && inventory_.count(key) > 0) kind = assets_.carFor(key);
    return kind;
}

void Game::takeCar(GameAssets::Car& kind) {
    car_ = std::make_unique<Car>(kind, assets_.solids.model());
    const Entity* own = world_->find(kind.entity);
    car_->entity = own ? own->id : kNoEntity;
}

// Who last drove in the other open country and came here by another way, as with a ferryman, would find none: it comes to
// the road near him, like one that he left far away.
void Game::carFollows() {
    if (!carFollows_ || (car_ && car_->driven)) return;
    GameAssets::Car* kind = !carFollows_->empty() && inventory_.count(*carFollows_) > 0 ? assets_.carFor(*carFollows_) : nullptr;
    if (!kind) kind = garageCar();
    if (!kind) return;
    std::unique_ptr<Car> before = std::move(car_);
    takeCar(*kind);
    car_->started = true;
    Vec3 far = motion_.feet;
    for (const RoadNetwork::Road& road : assets_.roads.roads())
        for (const RoadPoint& p : road.points)
            if (lengthSq(p.position - motion_.feet) > lengthSq(far - motion_.feet)) far = p.position;
    car_->vehicle.put({Quat(), far});
    fetchCar();
    if (lengthSq(car_->vehicle.position() - motion_.feet) > kCarFar * kCarFar) car_ = std::move(before);  // no road here
}

// Out of a town's garage one comes driving, to a place that is named for it.
void Game::arriveByCar() {
    if (onFootHere()) return;
    const Entity* spot = options_.story ? world_->find(options_.story->spot()) : nullptr;
    if (!spot || spot->className != "idPlayerStart" || !garageDoor(*spot)) return;
    if (std::hypot(spot->origin.x - motion_.feet.x, spot->origin.y - motion_.feet.y) > 60) return;  // the campaign goes on somewhere else
    GameAssets::Car* kind = garageCar();
    if (!car_ || (kind && car_->kind != kind)) {
        if (!kind) return;
        takeCar(*kind);
    }
    if (!car_->kind->key.empty() && inventory_.count(car_->kind->key) == 0) return;
    car_->vehicle.place(spot->origin, std::atan2(spot->axis.x.y, spot->axis.x.x));
    car_->driven = car_->started = true;
}

bool Game::onFootHere() const {
    const JobTrip* trip = options_.story ? options_.story->trip() : nullptr;
    return trip && trip->hideVehicles;
}

bool Game::lend(const std::string& vehicle, Vec3 at, float yaw) {
    const auto kind = assets_.borrowed.find(vehicle);
    if (kind == assets_.borrowed.end()) return false;
    car_ = std::make_unique<Car>(*kind->second, assets_.solids.model());
    solids_->near(at, 500, car_->ground.placed);
    car_->vehicle.place(at, yaw);
    car_->started = true;
    motion_ = CharacterMotion();
    motion_.feet = before_ = car_->vehicle.position(), motion_.grounded = true;
    enterCar();
    yaw_ = car_->camera.view().yaw, pitch_ = 0;
    return true;
}

// Who fell a long way from it might never get back to it: gates shut, and the road is long. Nor does anybody who got out of
// it up on a steep rock.
bool Game::isBarrier(EntityId id) const {
    const Entity* const e = world_->get(id);
    return e && e->className == "idDynamicEntity" && e->bindParent == kNoEntity;  // no gate, which may open yet
}

// Whether the arrow leads all the way to where he goes over what one can walk on. The characters' paths know little of the
// open country, and a road may run below the bridge that he crosses.
bool Game::walksOn(float most) const {
    constexpr float kStep = 20, kRise = 40, kClose = 200;
    const Vec3 to = wayTo_;
    if (length(to - motion_.feet) > most) return false;
    const auto flat = [](Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.y - b.y); };
    Vec3 at = motion_.feet;
    if (!treadAt(at, at.z)) return false;
    std::vector<Vec3> way = guide_.line();
    // Not back to where the line began.
    size_t first = 0;
    for (size_t i = 0; i < way.size(); ++i)
        if (flat(way[i], at) < flat(way[first], at)) first = i;
    way.erase(way.begin(), way.begin() + std::ptrdiff_t(std::min(first + 1, way.size())));
    way.push_back(to);
    for (const Vec3& p : way)
        for (int n = 0; flat(p, at) > kStep && flat(to, at) > kClose; ++n) {
            Vec3 on = at + normalize(Vec3{p.x - at.x, p.y - at.y, 0}, {1, 0, 0}) * kStep;
            TraceHit hit;
            if (n > int(most / kStep) || !treadAt(on, on.z) || std::fabs(on.z - at.z) > kRise || solids_->trace(at + Vec3{0, 0, 50}, on + Vec3{0, 0, 50}, kContentsSolid | kContentsPlayerClip, hit)) return false;
            at = on;
        }
    return true;
}

bool Game::barsCars(const std::vector<RoadPoint>& way, size_t from, float further, bool level) const {
    constexpr float kStep = 20, kHalf = 160, kCarWide = 145, kWalk = 5000;
    float along = 0;
    for (size_t i = from; i + 1 < way.size() && along < further; ++i) {
        const Vec3 a = way[i].position, b = way[i + 1].position;
        const float l = std::hypot(b.x - a.x, b.y - a.y);
        along += l;
        if (l < 10) continue;
        const Vec3 side{(a.y - b.y) / l, (b.x - a.x) / l, 0};
        float free = 0, widest = 0;
        EntityId by = kNoEntity;
        for (float o = -kHalf; o <= kHalf; o += kStep) {
            TraceHit hit;
            EntityId what = kNoEntity;
            const Vec3 up{0, 0, 45};
            const bool open = !solids_->trace(a + side * o + up, b + side * o + up, kContentsSolid | kContentsVehicleClip, hit, &what) || (what == kNoEntity && hit.normal.z > 0.6f);
            if (!open && isBarrier(what)) by = what;
            free = open ? free + kStep : 0, widest = std::max(widest, free);
        }
        if ((by == kNoEntity && !level) || widest >= kCarWide) continue;
        if (by == kNoEntity) return walksOn(kWalk);
        if (assets_.nav.empty()) return false;
        NavScratch scratch;
        NavPath path;
        NavOptions how;
        const std::vector<Aabb> things = solids_->obstacles(Mover::Player);
        how.maxDrop = 320, how.obstacles = things.data(), how.obstacleCount = things.size();
        const Vec3 behind = way[std::min(i + 2, way.size() - 1)].position;
        return assets_.nav.findPath(a, behind, how, scratch, path) && path.complete;
    }
    return false;
}

void Game::fetchCar(bool anyway) {
    if (!car_ || driving() || assets_.roads.empty() || onFootHere()) return;
    if (!car_->started || (!car_->kind->key.empty() && inventory_.count(car_->kind->key) == 0)) return;  // not his yet
    Vehicle& v = car_->vehicle;
    const auto flat = [&](Vec3 a) { return std::hypot(a.x - motion_.feet.x, a.y - motion_.feet.y); };
    if (!anyway && flat(v.position()) < kCarFar) return;
    // By a town it stands where the garage lets one out.
    for (const Entity& e : world_->entities()) {
        if (anyway || e.className != "idPlayerStart" || !garageDoor(e) || flat(e.origin) < 200 || flat(e.origin) > kGarageNear || std::fabs(e.origin.z - motion_.feet.z) > 300) continue;
        solids_->near(e.origin, 500, car_->ground.placed);
        if (!v.moveTo(e.origin, std::atan2(e.axis.x.y, e.axis.x.x))) continue;
        v.beginHere();
        return log("the vehicle is brought near, to " + e.name);
    }
    Vec3 to = v.position();
    if (options_.story)
        if (const Objective o = options_.story->objective(*world_); o.hasPlace) to = o.place;
    solids_->near(motion_.feet, 2000, car_->ground.placed);
    const std::vector<RoadPoint> way = assets_.roads.route(motion_.feet, to);
    const Vec3 eye = motion_.feet + Vec3{0, 0, 60};
    for (size_t i = 0; i + 1 < way.size() && flat(way[i].position) < (anyway ? 3000 : 1500); ++i) {
        const Vec3 at = way[i].position, d = way[i + 1].position - at;
        if (std::fabs(at.z - motion_.feet.z) > 300 || std::hypot(d.x, d.y) < 10) continue;
        TraceHit hit;
        EntityId what = kNoEntity;
        if (solids_->trace(eye, at + Vec3{0, 0, 60}, kContentsSolid | kContentsPlayerClip | kContentsVehicleClip, hit, &what) && what != kNoEntity && !isBarrier(what)) break;
        // Not to where it could never leave again.
        if (barsCars(way, i)) continue;
        if (anyway && std::any_of(bandits_.begin(), bandits_.end(), [&](const auto& b) {
                const Entity* const e = b->dead() || b->friendly() ? nullptr : world_->get(b->entity());
                return e && e->present() && length(b->feet() - at) < kNoCamp;
            })) continue;
        float z = at.z;
        if (flat(at) < 200 || !floorAt(at + Vec3{0, 0, 60}, z) || !v.moveTo({at.x, at.y, z}, std::atan2(d.y, d.x))) continue;
        v.beginHere();
        if (anyway) news_.push_back({"", "Your vehicle was out of reach. It is now on the road nearby.", 6}), missed_ = 0;
        return log("the vehicle is brought near, to " + std::to_string(int(at.x)) + " " + std::to_string(int(at.y)));
    }
}

// It may have been left with its nose against a door, or a post of the level may stand right in it, which was not there yet
// when the level began.
void Game::readyCar(bool turn) {
    Vehicle& v = car_->vehicle;
    solids_->near(v.position(), 1200, car_->ground.placed);
    const bool wedged = v.wedged();
    if (assets_.roads.empty() && wedged && v.makeRoom()) log("the vehicle has room now");
    if (assets_.roads.empty() || (!turn && !wedged && v.freeAhead())) return;
    Vec3 to = v.position() + v.forward() * 3000;
    if (options_.story)
        if (const Objective o = options_.story->objective(*world_); o.hasPlace) to = o.place;
    const std::vector<RoadPoint> way = assets_.roads.route(v.position(), to);
    const Vec3 was = v.position();
    // Who has been put back time and again before such a narrow place comes out behind it. That is near where he got stuck, and
    // he stands well before that now, maybe far above it.
    constexpr size_t kPointsPast = 40;
    const bool past = driving() && putBack_ >= kInVain, narrow = past && barsCars(way, 0);
    const Vec3 about = narrow ? putBackAt_ : was;
    const auto flat = [](Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.y - b.y); };
    // Best on the road, which leads past what is deep and what stands about.
    for (size_t i = 0; i + 1 < way.size() && (narrow ? i < kPointsPast : flat(way[i].position, was) < kRoadNear); ++i) {
        const Vec3 at = way[i].position, d = way[i + 1].position - at;
        if (std::fabs(at.z - about.z) > 150 || flat(at, about) >= kRoadNear || flat(at, way[i + 1].position) < 10) continue;
        if ((!car_->driven && flat(at, motion_.feet) < 200) || v.gotStuckAt(at)) continue;
        // Not through a gate that is shut: he would stand on the other side of it.
        TraceHit hit;
        EntityId what = kNoEntity;
        if (solids_->trace(about + Vec3{0, 0, 50}, at + Vec3{0, 0, 50}, kContentsSolid | kContentsPlayerClip | kContentsVehicleClip, hit, &what) && what != kNoEntity && what != car_->entity && !(past && isBarrier(what))) break;
        if (past && barsCars(way, i)) continue;
        float z = at.z;
        if (!floorAt(at + Vec3{0, 0, 60}, z)) continue;
        if (v.moveTo({at.x, at.y, z}, std::atan2(d.y, d.x))) {
            if (wedged) v.beginHere();
            return log("the vehicle stands on the road");
        }
    }
    // While he drives it, that is looked for over some steps.
    if (wedged && driving() && !v.looked()) return void(carWedged_ = true);
    if (wedged && v.makeRoom()) log("the vehicle has room now");
    for (const RoadPoint& p : way)
        if (flat(p.position, was) > 400) {
            if (v.face(std::atan2(p.position.y - was.y, p.position.x - was.x))) log("the vehicle faces the way");
            return;
        }
}

// A gap that only people get through looks as if one might just make it, and the arrow leads right through.
void Game::tellNarrow(float pedal) {
    constexpr float kSlow = 80, kTries = 3, kAhead = 700, kOnce = 3000, kAbout = 600;
    constexpr int kLong = 4;  // so often before what is built is taken for too narrow: that one may well be mistaken in
    const Vehicle& v = car_->vehicle;
    if (assets_.roads.empty() || !wayKnown_ || length(v.position() - narrowAt_) < kOnce) return void(slowFor_ = 0);
    slowFor_ = std::fabs(pedal) < 0.3f ? 0 : slowFor_ + (length(v.velocity()) < kSlow ? kStep : 0);
    if (slowFor_ < kTries) return;
    slowFor_ = 0;
    if (length(v.position() - slowAt_) > kAbout) slowAt_ = v.position(), slowTimes_ = 0;
    if (!barsCars(assets_.roads.route(v.position(), wayTo_), 0, kAhead, ++slowTimes_ >= kLong)) return;
    slowTimes_ = 0;
    narrowAt_ = v.position();
    message({}, "Vehicles cannot get through here. Get off and walk", 5);
    log("too narrow for a vehicle: on foot from here");
}

void Game::seat(GameAssets::Car& kind, Vec3 at, float yaw) {
    if (!car_ || car_->kind != &kind) car_ = std::make_unique<Car>(kind, assets_.solids.model());
    solids_->near(at, 500, car_->ground.placed);
    if (!car_->vehicle.place(at, yaw)) car_->vehicle.put({axisAngle({0, 0, 1}, yaw), at});
    car_->vehicle.setBoost(1);
    car_->trail.clear(), car_->started = true;
    enterCar();
    motion_ = CharacterMotion();
    motion_.feet = before_ = car_->vehicle.position(), motion_.grounded = true;
    world_->setTransform(world_->player(), motion_.feet, playerAxis());
}

void Game::enterCar() {
    Car& c = *car_;
    c.driven = true;
    gun_.stopReload();
    keepCount();
    spare_ = nullptr;
    blowFor_ = throwFor_ = 0;
    carLook_ = {};
    c.camera.reset(c.vehicle);
    if (crouching_) crouching_ = false, tuning_.capsule.height = kStandHeight;
    eyeHeight_ = eyeBefore_ = 60;
    log("got into the vehicle");
    // What getting in sets off comes the first time. In earlier versions it could be left out, and the goal stayed what it was.
    if (const Entity* e = world_->get(c.entity)) {
        const bool missed = std::any_of(e->targets.begin(), e->targets.end(), [&](const std::string& t) {
            const Entity* note = world_->find(t);
            return note && note->className == "idTarget_GiveJobNote" && note->present() && world_->jobs().isNext(note->fields.text("jobNote"));
        });
        if (!c.started || missed) world_->activateTargets(*e, world_->player());
    }
    c.started = true;
    placeBodies();
}

bool Game::leaveCar() {
    Car& c = *car_;
    Vec3 feet;
    Capsule tall = tuning_.capsule;
    tall.height = kStandHeight;
    if (!c.vehicle.findExit(LevelSolids::Query(*solids_, Mover::Player, world_->player()), tall, feet)) {
        message({}, "There is no room to get off here", 2.5f);
        return false;
    }
    offCar(feet);
    checkpoint();
    log("got out of the vehicle");
    return true;
}

void Game::offCar(Vec3 feet) {
    car_->driven = false;
    placePlayer(feet, car_->vehicle.yaw());
    eyeHeight_ = eyeBefore_ = standEye_;
    equip(inventory_.heldName());
    // Whoever had the vehicle in his sights does not have him yet.
    for (const auto& b : bandits_) b->aimAnew();
}

// The vehicle stops at what it ran into, and who sits on it, not in it, flies on. That is how the field goals are scored.
bool Game::thrownOff(Vec3 went) {
    const Vehicle& v = car_->vehicle;
    const Vec3 along{went.x, went.y, 0}, way = normalize(along, {});
    if (!v.spec().throwsDriver || length(along) < kThrownFrom || dot(went - v.velocity(), way) < kThrownOff || dot(way, v.forward()) < 0.5f) return false;
    const Vec3 top = v.position() + Vec3{0, 0, v.spec().box.max.z + 4};
    Capsule tall = tuning_.capsule;
    tall.height = kStandHeight;
    Contact c;
    if (LevelSolids::Query(*solids_, Mover::Player, world_->player()).deepest(tall, top, 0.5f, c)) return log("no room to be thrown"), false;
    const float speed = length(along);
    offCar(top);
    motion_.velocity = way * speed + Vec3{0, 0, speed * kThrownUp};
    motion_.grounded = false;
    thrownFor_ = kStep, thrownFrom_ = top;
    log("thrown off the vehicle at " + std::to_string(int(speed)) + ", still " + std::to_string(int(dot(v.velocity(), way))) + ", at " + std::to_string(int(top.x)) + " " + std::to_string(int(top.y)) + " " + std::to_string(int(top.z)));
    return true;
}

bool Game::drive(const GameInput& in) {
    Car& c = *car_;
    useTarget_ = kNoEntity;
    prompt_.clear();
    solids_->near(c.vehicle.position(), 500, c.ground.placed);
    DriveInput d = driveFromStick({clampf(in.right, -1, 1), clampf(in.forward, -1, 1)});
    if (in.triggers || in.throttle != 0) d.throttle = clampf(in.throttle, -1, 1), d.steer = clampf(in.right, -1, 1);
    d.engine = true, d.boost = in.boost, d.handbrake = in.handbrake;
    d.recover = in.recover && !recoverHeld_;
    recoverHeld_ = in.recover;
    const Vec3 was = c.vehicle.position(), went = c.vehicle.velocity();
    bool held = false;
    for (const auto& p : parts_) held |= p->drives(*this, d);
    c.vehicle.step(d);
    bool jumped = false;
    for (const VehicleEvent& e : c.vehicle.takeEvents()) {
        jumped |= e.type == VehicleEvent::Type::Recovered;
        if (c.events.size() < 64) c.events.push_back(e);
    }
    if (jumped && !held) putBack_ = length(was - putBackAt_) < kRoadNear ? putBack_ + 1 : 1, putBackAt_ = was;
    if (!jumped && !held && thrownOff(went)) return false;
    if (jumped && !held) readyCar(c.vehicle.caught() || length(c.vehicle.position() - was) > 150);
    if (jumped) c.camera.reset(c.vehicle), c.trail.clear(), log("the vehicle was put back from " + std::to_string(int(was.x)) + " " + std::to_string(int(was.y)) + " " + std::to_string(int(was.z)));
    c.camera.step(c.vehicle, {std::exchange(carLook_.x, 0) + in.yaw, std::exchange(carLook_.y, 0) + in.pitch});
    c.trail.step(c.vehicle);
    motion_ = CharacterMotion();
    motion_.feet = c.vehicle.position(), motion_.velocity = c.vehicle.velocity(), motion_.grounded = true;
    yaw_ = c.camera.view().yaw, pitch_ = 0;
    if (jumped) before_ = motion_.feet;
    if (!held) tellNarrow(d.throttle);
    tendHealth(in);

    // Whoever stands in the way.
    const float speed = length(c.vehicle.velocity());
    if (speed > kRunOverSpeed)
        for (const std::unique_ptr<Bandit>& b : bandits_) {
            const Entity* e = world_->get(b->entity());
            if (!e || !e->present() || b->dead() || b->friendly()) continue;
            const Vec3 to = b->feet() - c.vehicle.position();
            if (lengthSq(Vec3{to.x, to.y, 0}) > 70 * 70 || std::fabs(to.z) > 80 || dot(to, c.vehicle.velocity()) < 0) continue;
            const Means means(*this, "wheels");
            strikeBody(*b, nullptr, speed * 0.4f, b->chest(), normalize(c.vehicle.velocity()), world_->player(), kHarmHealth | kHarmGibs);
        }

    const bool pressed = in.use && !useHeld_;
    useHeld_ = in.use;
    if (held || speed > kGetOffSpeed) return true;
    prompt_ = "Get off";
    return !(pressed && leaveCar());
}

}  // namespace rage::game
