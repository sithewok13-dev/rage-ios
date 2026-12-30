// What a town has to do with races: whoever takes entries for them, and the garage where one looks after the vehicle.
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <utility>

#include "engine/game/play/part.h"
#include "engine/game/race/race_screens.h"

namespace rage::game {
namespace {

const char* const kGarage = "garage";
const char* const kStart = "start race";

// The camera of a town's garage, set off by whoever walks to it. Who comes into the town by car starts there too; that
// must not open it.
class GarageLogic : public EntityLogic {
public:
    void start(World& world, Entity&) override { since_ = world.tick(); }
    void resumed(World& world, Entity&) override { since_ = world.tick(); }
    void activate(World& world, Entity& self, EntityId by) override {
        if (by == world.player() && world.tick() > since_ + 5) world.emit(Event::Type::Signal, self.id, by, kGarage);
    }

private:
    uint64_t since_ = 0;
};

// A job sends the player straight to the start.
class StartRace : public EntityLogic {
public:
    void activate(World& world, Entity& self, EntityId by) override { world.emit(Event::Type::Signal, self.id, by, kStart); }
};

class PaddockPart : public GamePart {
public:
    const char* name() const override { return "paddock"; }
    void classes(World& w) override {
        w.registerClass("idTownGarageCamera", [] { return std::make_unique<GarageLogic>(); });
        w.registerClass("idTarget_StartRace", [] { return std::make_unique<StartRace>(); });
    }

    void step(Game& g, const GameInput&) override {
        if (screen_) {
            for (const std::string& s : screen_->takeSounds()) g.sound(s, g.playerEye());
            if (screen_->closed()) {
                screen_.reset();
                g.log("screen closed");
            }
        }
        if (g.story()) begun(g), late(g);
        if (!g.people() || !g.story()) return;
        const EntityId who = g.people()->takeRaceCall();
        if (who == kNoEntity || screen_ || g.screen()) return;
        Story& story = *g.story();
        DeclLibrary& decls = *g.assets().decls;
        std::vector<RaceEntry> races = raceList(decls, story, g.people()->circuitsOf(g.world(), who));
        if (races.empty()) return;
        const Person* p = g.people()->find(who);
        const int have = story.count(races[0].race.certificate);
        open(g, makeRaceBoard(std::move(races), have, texts(g), p ? p->name() : "", [&g, who](const RaceEntry& e) {
            if (const std::string why = g.noWayTo(e.race.map); !why.empty()) return why;
            return enterRace(*g.assets().decls, *g.story(), e.race, uint32_t(g.rng()()), g.world().map(), spotNear(g, who)) ? std::string() : std::string("You cannot start this race now");
        }));
    }

    void event(Game& g, const Event& e) override {
        if (e.type == Event::Type::Died && e.entity == g.world().player()) return screen_.reset();
        if (e.type == Event::Type::Signal && e.text == kStart) return taken_.clear(), toRace(g, e.entity);
        if (e.type == Event::Type::JobChanged && e.text2 == jobStateName(JobState::Accepted)) taken_.push_back(e.text), since_ = g.world().tick();
        if (e.type != Event::Type::Signal || e.text != kGarage || !g.story() || g.story()->leaving() || screen_ || g.screen()) return;
        const Entity* self = g.world().get(e.entity);
        if (!self) return;
        const std::string map = self->fields.text("wastelandExitMap"), spot = self->fields.text("wastelandExitLocation");
        const EntityId id = e.entity;
        std::function<void()> leave;
        if (!map.empty()) leave = [&g, id, map, spot] { g.world().emit(Event::Type::LevelTransition, id, g.world().player(), map, spot); };
        open(g, makeGarageScreen(*g.assets().decls, *g.story(), texts(g), std::move(leave)));
    }

    Screen* screen() override { return screen_ && !screen_->closed() ? screen_.get() : nullptr; }

private:
    static TextSource texts(Game& g) {
        return [&a = g.assets()](const std::string& key) { return key.empty() ? std::string() : a.strings.get(key); };
    }
    // Where the player comes back to: the place to start from that is nearest to whoever sent him.
    static std::string spotNear(Game& g, EntityId who) {
        const Entity* from = g.world().get(who);
        const Entity* best = nullptr;
        for (const Entity& e : g.world().entities())
            if (e.className == "idPlayerStart" && from && (!best || lengthSq(e.origin - from->origin) < lengthSq(best->origin - from->origin))) best = &e;
        return best ? best->name : "";
    }
    // Whatever is missing is told, and the job is given back: it can be taken again.
    void toRace(Game& g, EntityId target) {
        const Entity* self = g.world().get(target);
        if (!self || !g.story() || g.story()->leaving() || g.story()->visiting()) return;
        DeclLibrary& decls = *g.assets().decls;
        RaceDef race;
        std::string why;
        if (!readRace(decls, self->fields.text("raceDecl"), race)) why = "You cannot start this race now";
        else if (why = g.noWayTo(race.map); why.empty()) {
            const std::string home = race.homeMap.empty() ? g.world().map() : race.homeMap;
            const std::string spot = race.homeSpot.empty() ? spotNear(g, target) : race.homeSpot;
            if (race.ownVehicle && !raceKey(decls, *g.story(), race.vehicleClass, race.key)) why = race.vehicleClass == 2 ? "You need a buggy for this" : "You need a better vehicle for this";
            else if (!enterRace(decls, *g.story(), race, uint32_t(g.rng()()), home, spot)) why = "You cannot start this race now";
        }
        if (why.empty()) return g.log("a job begins the race " + race.name);
        g.log("no race: " + why);
        g.tell(why);
        for (const std::string& job : race.during) g.world().applyJob(job, JobState::Failed);
        giveBack(g, race);
    }
    static void giveBack(Game& g, const RaceDef& race) {
        for (const std::string& job : race.atStake)
            if (g.world().jobs().state(job) == JobState::Accepted) g.world().applyJob(job, JobState::Failed);
    }
    // A race that a job is about begins as soon as that is taken. Who is here with it under way is not in the race any more,
    // however that ended, and whoever gave the job has nothing to say as long as it lasts.
    void begun(Game& g) {
        // One race runs in the level that also begins it: whoever is in it is only visiting.
        if (std::exchange(looked_, true) || g.story()->visiting() || g.story()->leaving()) return;
        for (const Entity& e : g.world().entities())
            if (RaceDef race; e.className == "idTarget_StartRace" && readRace(*g.assets().decls, e.fields.text("raceDecl"), race)) giveBack(g, race);
    }
    // What leads from the job to its race may be good for one time only, and he who lost can take the job again.
    void late(Game& g) {
        if (taken_.empty() || g.world().tick() < since_ + 90) return;
        for (const std::string& job : std::exchange(taken_, {})) {
            if (g.world().jobs().state(job) != JobState::Accepted) continue;
            const auto isIt = [&](const std::string& other) { return sameName(job, other); };
            for (const Entity& e : g.world().entities())
                if (RaceDef race; e.className == "idTarget_StartRace" && readRace(*g.assets().decls, e.fields.text("raceDecl"), race) && std::any_of(race.atStake.begin(), race.atStake.end(), isIt))
                    return toRace(g, e.id);
        }
    }
    void open(Game& g, std::unique_ptr<Screen> s) {
        screen_ = std::move(s);
        g.log("screen opened");
    }

    std::unique_ptr<Screen> screen_;
    bool looked_ = false;
    std::vector<std::string> taken_;  // jobs of the last moment, until a race begins
    uint64_t since_ = 0;
};

}  // namespace

std::unique_ptr<GamePart> makePaddockPart() { return std::make_unique<PaddockPart>(); }

}  // namespace rage::game
