// The campaign across levels: jobs, belongings, which layers are on, how each level was left, and saving all
// of it. It knows nothing of drawing or input. One Story lives as long as the game that is played; a World
// lives as long as the level is loaded.
//
//   Story story(decls);
//   story.newGame();                                   // or story.load(bytes, error)
//   for (;;) {
//       World world(decls, story.jobs());
//       world.load(text of story.map(), story.map(), clips, story.worldOptions(), error);
//       story.entered(world);                          // the player is there now
//       each 1/60 s: world.step(); events = world.takeEvents(); story.handle(events); story.step(world);
//       when story.leaving(): story.leave(world);      // map() and the rest are those of the next level
//   }
#pragma once
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "engine/game/story/interactions.h"
#include "engine/game/story/job_trip.h"
#include "engine/game/world/world.h"

namespace rage::game {

// Where the player's things are kept. A Story has a simple store of its own; the code that owns weapons and
// ammunition can put itself in between. Names are those of the decls in lower case.
struct ItemStore {
    std::function<int(const std::string& item)> count;
    std::function<void(const std::string& item, int count)> give;  // negative: takes that many
};

// Something to tell the player.
struct Notice {
    enum class Kind : uint8_t { JobAccepted, JobReady, JobCompleted, JobFailed, Item, Note };
    Kind kind;
    std::string key;  // of the text: the job's name, the item's name or the note
    std::string decl;
    int count = 1;
};

// What to do next, for the display and the map.
struct Objective {
    std::string job, noteKey;
    std::string personKey;  // without a note: the name of whom to talk to
    bool hasPlace = false;  // in this level; the way out if it goes on elsewhere
    Vec3 place;
    EntityId entity = kNoEntity;  // that is at the place
};

// "game/wasteland1/wasteland1", from which the other levels of its folder are entered.
bool isOpenCountry(const std::string& map);

// What a menu shows of a save without loading it.
struct SaveInfo {
    std::string map;
    std::string jobKey;  // name of a job under way
    double playSeconds = 0;
    int64_t savedAt = 0;  // seconds since 1970, from the caller
};

// The start of a level: what the save says about itself that was made when the player came in.
struct Entrance {
    std::string map;
    double playSeconds = 0;
    int64_t savedAt = 0;
    bool operator==(const Entrance& o) const { return map == o.map && playSeconds == o.playSeconds && savedAt == o.savedAt; }
};
constexpr size_t kEntrances = 2;  // that are kept: of this level, and of the one before it

class Story {
public:
    explicit Story(DeclLibrary& decls);
    Story(const Story&) = delete;
    Story& operator=(const Story&) = delete;

    // Where the campaign starts when the drive that opens the game is left out: next to Dan Hagar. See newGameInArk.
    static constexpr const char* kFirstMap = "game/wasteland1/wasteland1";
    static constexpr const char* kFirstSpot = "player_start_dan_1";
    static constexpr const char* kLastJob = "jobs/wasteland2/subwaytown/assault_capital_prime";  // the story ends with it

    // Starts over in a level of choice. The layers come from the job that the game begins with.
    void newGame(const std::string& map = kFirstMap, const std::string& spot = kFirstSpot);
    // From the very beginning: in the Ark, before the drive to Hagar.
    static constexpr const char* kArkSpot = "player_start_ark";
    void newGameInArk();
    // The same further on, for tests; see story_steps.h: these jobs come this far, one after the other, and then these
    // layers are on. No layers: those that the jobs lead to.
    void startAt(const std::string& map, const std::string& spot, const std::vector<std::pair<std::string, JobState>>& jobs, const std::set<std::string>& layers);

    JobLog& jobs() { return jobs_; }
    PlayerQuery query() const;
    void setItemStore(ItemStore store) { store_ = std::move(store); }
    // What was given while there was no item store, for whoever is the store from now on.
    std::map<std::string, int> releaseItems() { return std::exchange(items_, {}); }

    // ---- Levels.
    const std::string& map() const { return map_; }    // of the level to load, or that is loaded
    const std::string& spot() const { return spot_; }  // idPlayerStart to arrive at
    // How to load map(). The options point into this object, so use them at once.
    WorldOptions worldOptions() const;
    // Call after World::load, before the first step. Puts the player there; false if there is no place for
    // that. `problem` tells when the remembered state of the level could not be used.
    // Of a level that begins anew: what others keep about it, under a name that ends with the map.
    void forget(const std::string& map);
    bool entered(World& world, std::string* problem = nullptr);
    // A level transition was set off; the next leave() goes there.
    bool leaving() const { return next_.has_value(); }
    void goTo(const std::string& map, const std::string& spot);
    // The job that the player is here for and nothing else, see job_trip.h; null: the level is as the campaign has it.
    const JobTrip* trip() const { return trip_ ? &*trip_ : nullptr; }
    // A stay in a level for something that happens nowhere else, such as a race: `layers` are on besides those of the
    // game, it is always as if nobody had been there, and nothing is kept of it. The next leave() goes there, the one after
    // that back to `home`; whatever goTo says in between.
    void visit(const std::string& map, const std::string& spot, const std::set<std::string>& layers, const std::string& home, const std::string& homeSpot);
    bool visiting() const { return visit_.has_value(); }
    void endVisit(const std::string& spot = {});  // the next leave() goes home, to that place there if one is given
    // What it was for is over and paid: a save from now on goes on at home. Until then it starts over.
    void settleVisit(bool done) { settled_ = done && visit_.has_value(); }
    bool settled() const { return visit_ && settled_; }
    // Keeps how the level is and moves on to the next one.
    void leave(World& world);
    // The same before any level was there to leave: for a story that begins with a visit. False if there is nowhere to go.
    bool goThere();

    // ---- While playing.
    void handle(const std::vector<Event>& events);  // rewards, gifts, transitions
    void settle(World& world);  // deals at once with what has happened since the last of these, for whoever leaves
    void step(World& world);  // jobs that are done once the player has the things they ask for
    // The player takes an item from the level: it goes to the store, and out of the world. False, and
    // nothing happens, if it is not for taking (yet): some wait for a job.
    bool take(World& world, EntityId item);
    bool canTake(const World& world, EntityId item) const;
    int count(const std::string& item) const;
    void give(const std::string& item, int count);
    // The same for something that comes from outside, with what belongs to it: guns for the vehicle bring their rounds.
    // `tell` makes notices of it.
    void receive(const std::string& item, int count, bool tell = true);
    int gameState(const std::string& name) const;
    void setGameState(const std::string& name, int value);
    // Messages that have been heard and are not said again.
    std::set<std::string>& heard() { return heard_; }
    const std::set<std::string>& factions() const { return factions_; }  // that accepted the player
    // A race ("races/dusty8/forward/timetrial") was run: what the player gets for that place; 0: he did not finish. Without
    // a level there is no world.
    void raceOver(const std::string& race, int place, World* world = nullptr);
    std::vector<Notice> takeNotices() { return std::exchange(notices_, {}); }
    void tellLater(Notice n) { notices_.push_back(std::move(n)); }  // of those just taken: also after a load, or in the next level
    Objective objective(World& world);
    // Nothing leads to that way out but through this door, which nobody can open: another one is shown as long as that is so.
    // Without a door: no way leads back up to it from where the player has got to, which is `at`. Not for good: he may get up from there.
    void exitIsBarred(EntityId exit, EntityId door, Vec3 at = {}) { barred_[exit] = {door, at}; }  // `at`: where it is, if it is no door but some part of a machine
    void movedAway() { upAgain(1e30f); }  // the player was put somewhere else, from where there may be a way again
    // Of several jobs under way the player may pick the one that the objective is about; "" leaves it to the story. It
    // holds until that job is over. Only what has a note says where to go, or names somebody to talk to.
    void follow(const std::string& job);
    std::string followed() const;
    bool canFollow(const std::string& job) const { return !noteOf(job).empty() || silentOf(job) || !personOf(job).empty(); }
    std::set<std::string> levelsOf(const std::string& job) const;  // that it is about, as map() names them
    // Of the first thing that a job asks for several of, once it is taken: how many the player has. `of` 0: it asks for none.
    struct Tally {
        int have = 0, of = 0;
    };
    Tally tallyOf(const std::string& job) const;
    bool onlyHere(const World& world, const std::string& job);  // whether that job is about this level and no other
    double playSeconds() const { return playSeconds_; }

    // Anything that other parts of the game want in the save, by a name of their own: the player's health and
    // weapons, the car. Written by them before save(), read after load().
    std::map<std::string, std::vector<uint8_t>>& extras() { return extras_; }

    // ---- Saving. Call between steps. The bytes are for writeSaveFile.
    std::vector<uint8_t> save(const World& world, int64_t now = 0);
    // Between two levels, after leave(): the game goes on where the next one is entered.
    std::vector<uint8_t> save(int64_t now = 0);
    // The same, and remembers it as the way the player came in. Not for a visit, which ends by itself, nor for coming home
    // from one: then `*fresh` is false, and what was remembered stays.
    std::vector<uint8_t> enter(int64_t now, bool* fresh = nullptr);
    // Where this game came in, the newest first. A save tells it too, so that one can say which files belong to it.
    std::vector<Entrance> entrances() const;
    void forgetEntrances();
    static std::vector<Entrance> readEntrances(const std::vector<uint8_t>& bytes, bool* over = nullptr, int* build = nullptr);
    // The number of this version of the app, which goes into every save, 0 if it is not known. `build` above is that of the
    // version that wrote the save, 0 for those from before build 1700. Whoever has put an older version back on is told.
    static void setBuild(int build);
    static int build();
    // Replaces everything, or nothing if the bytes are no good. Then load map() and call entered(): the level
    // goes on where it was, the player in the same place.
    bool load(const std::vector<uint8_t>& bytes, std::string& error);
    static bool readInfo(const std::vector<uint8_t>& bytes, SaveInfo& out, std::string& error);

private:
    struct Destination {
        std::string map, spot;
        std::optional<JobTrip> trip = {};
    };
    void planTrip(const std::string& job, bool lost);
    void stepTrip(World& world);
    void beginTrip(JobTrip trip);
    void endTrip(const World& world);
    void dropLost();
    void keepTrip();
    void keepNotices();
    void readNotices();
    void readTrip();
    // Kept among the extras, as "visit".
    struct Visit {
        Destination home;
        std::set<std::string> layers;  // that were put on for it
    };
    void arrive();  // at next_
    void keepVisit();
    void state(StateIo& io);
    SaveInfo info(int64_t now);
    const Interactions& interactions(const std::string& decl, const std::string& npcName);
    int waitingFor(World& world, const std::string& job);  // how many jobs of this level need that one before
    void keepNext(World& world);
    Objective nextGoal(World& world);
    Objective unpicked(World& world);  // the next goal as if none were picked in the journal
    void byAnother(World& world, Objective& o);  // if it leads out of here, but waits for one that goes on in here: there
    void byFerry(World& world, Objective& o);  // if it lies in the other open country: to whoever takes the player there
    bool overHere() const;  // a level that is only there for side jobs, and those are done
    std::string noteOf(const std::string& job) const;  // the newest of a job under way
    std::string personOf(const std::string& job) const;  // whom a job under way without a note sends the player to
    const Field* silentOf(const std::string& job) const;  // one off the main story that is under way and has no notes, but a place on the map
    Objective objectiveOf(World& world, const std::string& note, bool outside = false);
    const Entity* foeAt(World& world, const Entity& guide);
    const std::string& placeOf(World& world, const std::string& job);
    const std::string& placeAfter(World& world, const std::string& note);
    // `again`: without what has had its turn or is not there.
    static std::string behind(World& world, std::set<std::string> front, bool again = false);
    bool placeIsOver(World& world, const std::string& key, const std::string& name);
    // The way out of the level to a map for which `is` holds.
    const Entity* wayOut(World& world, const std::function<bool(const std::string& map)>& is) const;
    mutable EntityId wayOut_ = kNoEntity;  // the one last pointed at
    struct Bar {
        EntityId door = kNoEntity;
        Vec3 at;
    };
    mutable std::map<EntityId, Bar> barred_;  // ways out of this level, and the door that keeps from each
    bool isBarred(World& world, EntityId exit) const;
    void upAgain(float to) const;  // no longer barred is what no way led to from down below that
    std::optional<Vec3> metGuide_;  // where the player last caught up with who goes ahead
    EntityId foeAt_ = kNoEntity;     // whom the way leads to, as he keeps the guide where he is
    uint64_t foeSince_ = 0;
    int leftGuide_ = 0;              // how often he has been driven off from there since
    void applyLayers(const std::vector<JobChange>& changes);
    void handOver(const std::string& job);
    void giveLocalJob(World& world);
    void setOutAgain(World& world);
    void reward(const std::string& kind, const std::string& decl, int count, bool tell);
    void notice(Notice n);

    DeclLibrary& decls_;
    JobLog jobs_;
    ItemStore store_;
    std::string map_, spot_;
    std::optional<Destination> next_;
    std::optional<JobTrip> trip_;
    std::optional<TripAhead> ahead_;
    std::optional<Visit> visit_, visitNext_;
    bool settled_ = false;
    std::map<std::string, int> items_, gameState_;
    std::set<std::string> layers_;  // of the whole game, for the next level that is loaded
    std::set<std::string> heard_, factions_;
    std::map<std::string, std::vector<uint8_t>> levels_;  // as they were left, by map
    std::map<std::string, std::vector<uint8_t>> extras_;
    std::vector<uint8_t> resume_;  // the level of a save that was just loaded
    double playSeconds_ = 0;
    int times_ = 1;  // how often the job that changed last pays
    int here_ = 0;  // ticks since the player came here or the level was loaded; not saved
    std::vector<Notice> notices_;
    std::map<std::string, Interactions> interactions_;  // that were asked for, by decl
    std::map<std::string, std::set<std::string>> needs_;  // jobs of the level needsOf_, and what has to be done first
    std::string needsOf_;
    std::map<std::string, std::string> places_;  // see placeOf, by map and job
    std::map<std::string, double> placeAsked_;    // when to look for the next one again
};

// Whether an entity is a settler who stands around and may talk, rather than somebody to fight.
bool isFriendly(const Entity& e);

// The way to another level that the player stands at and looks to; kNoEntity if there is none. World::use on
// it goes there. `promptKey` gets the key of the text to show.
// Where a way out leads: the levels behind what it triggers, straight or with a few tests in between.
std::set<std::string> mapsBehind(World& world, const Entity& exit);
EntityId transitionAt(World& world, Vec3 feet, float yaw, std::string* promptKey = nullptr);

}  // namespace rage::game
