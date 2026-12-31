// The logic of a level without any drawing, sound or input: entities, layers, activation, timers and
// the classes that make up missions. It runs in fixed steps and reports what happened as events.
//
//   World world(decls, jobs);
//   if (!world.load(entitiesText, "game/wasteland1/wellspring", clips, options, error)) ...
//   world.spawnPlayer();
//   each 1/60 s:  world.setTransform(world.player(), feet, axis);  world.step();
//                 for (const Event& e : world.takeEvents()) ...
//
// A level can be left and entered again, or saved and resumed: saveState() gives what changed since the
// level was loaded, and WorldOptions::state puts it back.
//
// Rules the events obey: an entity in no active layer does not exist for the world; a hidden one exists
// and can be activated, but is not drawn, does not collide and cannot be touched or hurt.
#pragma once
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <queue>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "engine/core/math.h"
#include "engine/game/world/decl_library.h"
#include "engine/game/world/fields.h"
#include "engine/game/world/jobs.h"
#include "engine/game/world/state_io.h"

namespace rage::game {

constexpr int kTicksPerSecond = 60;

using EntityId = int32_t;  // index into the entity table; never reused within a level
constexpr EntityId kNoEntity = -1;

// Local axes in world space: world = origin + axis.x * local.x + axis.y * local.y + axis.z * local.z.
struct Axis {
    Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};
    Vec3 toWorld(Vec3 v) const { return x * v.x + y * v.y + z * v.z; }
    Vec3 toLocal(Vec3 v) const { return {dot(x, v), dot(y, v), dot(z, v)}; }
    // Degrees; turns by roll about x, then pitch about y, then yaw about z, right-handed.
    static Axis fromAngles(float pitch, float yaw, float roll);
};
// `child` given relative to `parent`.
Axis operator*(const Axis& parent, const Axis& child);

// The shape of a trigger: a union of convex pieces in the entity's space.
struct ClipVolume {
    struct Plane {
        Vec3 n;  // outward
        float d;  // inside when dot(n, p) + d <= 0
    };
    struct Convex {
        Aabb bounds;
        std::vector<Plane> planes;  // may be empty: a plain box
    };
    std::vector<Convex> pieces;

    // Whether a world-space box meets this volume placed at origin/axis. Exact for a volume made of boxes
    // that is not turned; otherwise it may say yes slightly outside sharp corners.
    bool touches(Vec3 origin, const Axis& axis, const Aabb& box) const;
    bool crosses(Vec3 origin, const Axis& axis, Vec3 a, Vec3 b) const;  // whether the line from a to b meets it
    Aabb bounds(Vec3 origin, const Axis& axis) const;  // in world space
};
// Finds a volume by clipModelInfo.clipModelName. False if there is none.
using ClipSource = std::function<bool(const std::string& name, ClipVolume& out)>;

enum class ActorKind : uint8_t { Player, Ai, PlayerVehicle, OtherVehicle };

// What a player, bandit or vehicle has on top of a plain entity.
struct Actor {
    ActorKind kind = ActorKind::Ai;
    Aabb box;  // relative to the origin (the feet)
    float health = 100, maxHealth = 100;
    bool dead = false;
    bool inCombat = false;  // set by the AI code; the encounter group manager counts it
    EntityId enemy = kNoEntity;  // whom it fights, set by the AI code; not saved
    bool unhurt = false;    // nothing takes health from him now, because a script says so
    // A script of his own (sys.threadCall) goes on when what it told him is done. Not saved; the script says it again.
    enum class Order : uint8_t { None, Given, Taken, BrokenOff };  // Taken, None and BrokenOff: by whoever moves him
    Order order = Order::None;
    bool scripted = false;  // has such a script, and is held by it between one order and the next
    std::string group;      // encounter group
    std::optional<float> yaw;  // where he looks, in radians, when that is not where the entity does; set by who moves him, not saved
};

class World;
struct Entity;

// Harm to something: a shot, a blow or a blast.
struct Strike {
    float amount = 0;
    std::string damage = {};  // the damage decl, as the weapon names it; may be empty
    EntityId by = kNoEntity;
};

// Behaviour of one entity, by its class or by its script object; an entity can have both. Subclasses are in the
// entities....cpp files; World::registerClass and registerScript add more.
class EntityLogic {
public:
    virtual ~EntityLogic() = default;
    virtual void spawn(World&, Entity&) {}  // all fields are set; other entities may not have spawned yet
    virtual void start(World&, Entity&) {}  // everything has spawned
    virtual void activate(World&, Entity&, EntityId /*activator*/) {}
    virtual void timer(World&, Entity&, int /*token*/, EntityId /*activator*/) {}
    virtual void called(World&, Entity&, EntityId /*activator*/) {}  // scripts only, see registerScript
    virtual void use(World&, Entity&, EntityId /*user*/) {}
    // What the use button would do to it now, "Open"; null when it is not for using.
    virtual const char* prompt(World&, const Entity&) { return nullptr; }
    virtual void lock(World&, Entity&, bool /*on*/) {}
    virtual bool passable() const { return false; }  // a door that nothing bumps into now
    virtual void killed(World&, Entity&, EntityId /*attacker*/) {}
    // For things that are no characters, see World::useStrikes. True if it did something to it.
    virtual bool struck(World&, Entity&, const Strike&) { return false; }
    virtual void cinematicDone(World&, Entity&) {}
    virtual void tick(World&, Entity&) {}  // every step while thinking; script objects always
    virtual void touch(World&, Entity&, EntityId /*actor*/) {}  // every step an actor is in the clip volume
    virtual void jobChanged(World&, Entity&, const std::string& /*job*/, JobState) {}  // lower case name
    // Touching it does nothing now: it waits for something else first, or is used up.
    virtual bool idle() const { return false; }
    // By name: somebody who goes on only once the player comes back to him. Null: nobody.
    virtual const char* waits() const { return nullptr; }
    // Reads or writes whatever spawn() and start() do not work out again.
    virtual void state(StateIo&) {}
    // Its state was put back: time to repeat events that the host must know about, such as a sound that
    // is running. The events and timers of start() have been taken back by then.
    virtual void resumed(World&, Entity&) {}
    // The player is back in a level left before. `newTargets`: something that this one sets off has come there since,
    // with a layer.
    virtual void cameBack(World&, Entity&, bool /*newTargets*/) {}
};

struct Entity {
    EntityId id = kNoEntity;
    std::string name, className;
    std::string def;                  // the entityDef it was made from
    std::vector<std::string> layers;  // empty: always there
    Field fields;                     // the edit block

    bool active = false;   // its layer is on and it has not been removed
    bool removed = false;  // for good, whatever the layers do
    bool hidden = false;
    bool thinking = false;  // gets tick(); see World::think
    bool passable = false; // a script made it so that one can walk and reach through it
    bool activatable = true;  // otherwise nothing sets it off, nor does it notice who touches it
    bool touchable = true;    // otherwise only the latter; scripts switch it with enable and disable
    Vec3 origin;
    Axis axis;
    EntityId bindParent = kNoEntity;  // moves along with this entity
    std::vector<EntityId> children;
    Vec3 bindOrigin;  // relative to the parent
    Axis bindAxis;
    bool bindTurns = true;  // also turns with the parent
    bool loose = false;     // has been let go: the parent that the map gives it no longer counts

    std::vector<std::string> targets;
    std::optional<Actor> actor;
    std::shared_ptr<const ClipVolume> clip;  // only for classes that can be touched
    Aabb clipBounds;                         // of clip, in world space
    std::shared_ptr<const ClipVolume> target;  // where shots hit it; see World::useStrikes
    std::unique_ptr<EntityLogic> logic;      // null: a class without behaviour
    std::unique_ptr<EntityLogic> script;     // of its scriptObject; mostly null
    uint32_t life = 0;                       // changes when the entity goes away; stops its timers
    uint64_t fresh = 0;                      // hash of its state when it came in

    bool present() const { return active && !hidden; }
};

struct Event {
    enum class Type : uint8_t {
        Activated,        // entity was activated by other (only with WorldOptions::trace)
        Unhandled,        // entity was activated but its class (text) has no behaviour here
        Shown, Hidden, Removed, Spawned,  // Spawned: came in with a layer
        Teleported,       // entity was moved to its present transform
        Damaged, Died,    // entity by other; value is the damage
        JobChanged,       // text = job, value = JobState
        JobReward,        // text = kind, text2 = decl, value = count
        NoteGiven, NoteRemoved,  // text = note
        LayerOn, LayerOff,       // text = layer; the active layers changed
        LayersPending,    // a job wants layers changed at the next level load; see World::nextLayers
        SoundStart,       // text = sound decl, value = 1 when looping; entity.fields "parms" has the rest
        SoundStop,
        DoorSound,        // text = sound decl
        MoveStarted, MoveDone,  // movers and doors
        ScriptCall,       // text = function; arguments are (entity, other)
        ScriptTrigger,    // onTrigger(other) of the script object text on entity
        LevelTransition,  // text = map, text2 = spawn spot
        CinematicStarted, // text = animation; answer with World::finishCinematic when it is over
        ItemGiven,        // the level gives the player an item: text = item, value = count
        GameStateSet,     // text = gamestateint decl, value = its new value
        ZiplineUsed,      // by other
        Signal,           // whatever a class has to tell those who know it: text = what, text2 and value
    };
    Type type;
    uint64_t tick = 0;
    EntityId entity = kNoEntity, other = kNoEntity;
    std::string text, text2;
    float value = 0;
};
const char* eventName(Event::Type t);

struct WorldOptions {
    std::optional<std::vector<std::string>> layers;  // instead of the map's own initial layers
    bool jobLayersNow = false;  // jobs change layers at once instead of at the next load
    bool trace = false;
    uint32_t seed = 1;
    // From saveState() for the same level; only read during load(). With `resume` the world goes on
    // exactly where it was, layers and player included. Without it this is a return to the level after
    // being elsewhere: `layers` decide who is there, whoever was there before is as it was left, and the
    // player still has to be spawned.
    const std::vector<uint8_t>* state = nullptr;
    bool resume = false;
    uint64_t clock = 0;  // the step to begin with, as if it had gone on for that long; for tests
};

class World {
public:
    using Factory = std::function<std::unique_ptr<EntityLogic>()>;

    World(DeclLibrary& decls, JobLog& jobs);
    World(const World&) = delete;
    World& operator=(const World&) = delete;

    // Adds or replaces the behaviour of a class for levels loaded later.
    void registerClass(const std::string& className, Factory factory) { factories_[className] = std::move(factory); }
    // The same for a script object, by scriptObject.type. Its activate() is what the script calls onTrigger; its
    // timers are set with afterScript. Also for a function that entities name in `call`: each of them has one of these,
    // whose called() is the function.
    // "main" is for the level as a whole.
    // With `map`, "prison", only for that level, where it comes before one for all: scripts share names.
    void registerScript(const std::string& type, Factory factory, const std::string& map = {}) { scripts_[lowerName(map.empty() ? type : map + "/" + type)] = std::move(factory); }

    // Starts a level from the text of its .entities file. `map` is as in "game/wasteland1/wellspring".
    bool load(std::string_view entities, const std::string& map, const ClipSource& clips, WorldOptions options,
              std::string& error);

    // The changes since the level was loaded, a few kilobytes. Call it between steps.
    std::vector<uint8_t> saveState() const;
    // Why load() could not use WorldOptions::state and started the level afresh; empty if it could.
    const std::string& stateProblem() const { return stateProblem_; }
    // Whether the level began anew although there was a state of it: who goes there for a job from a board finds it so.
    bool renewed() const { return renewed_; }
    bool resumed() const { return options_.resume; }  // it goes on where a save was made

    // Creates the player, or moves it, to the named idPlayerStart and activates that start's targets.
    // An empty name picks the level's default start. kNoEntity if there is no such start.
    EntityId spawnPlayer(std::string_view start = {});
    EntityId player() const { return player_ != kNoEntity && entities_[size_t(player_)].removed ? kNoEntity : player_; }

    // Advances the world by 1/60 s.
    void step();
    uint64_t tick() const { return tick_; }
    double seconds() const { return double(tick_) / kTicksPerSecond; }
    std::vector<Event> takeEvents() { return repeated_ = {}, std::exchange(events_, {}); }

    // ---- Entities.
    // By name, only if it is active. For the rest use entities().
    Entity* find(std::string_view name);
    Entity* get(EntityId id) { return id >= 0 && size_t(id) < entities_.size() ? &entities_[size_t(id)] : nullptr; }
    const std::deque<Entity>& entities() const { return entities_; }
    // Those of one class, and those that may be doors, by their ids; also those that are not there now.
    const std::vector<EntityId>& ofClass(const std::string& className) const;
    const std::vector<EntityId>& doors() const;
    // Targets that name nothing in the level, "entity -> target". Shipped levels have many.
    const std::vector<std::string>& danglingTargets() const { return dangling_; }

    // ---- Things the host does.
    // Player pressed use on it: doors open, ziplines start.
    void use(EntityId entity, EntityId user);
    const char* promptOf(const Entity& entity);  // see EntityLogic::prompt
    // Ignored for hidden, dead and non-actor entities. Does not scale by difficulty or hit location.
    void damage(EntityId entity, float amount, EntityId attacker);
    // The same for things: they decide themselves what it does to them. True if it did something.
    bool strike(EntityId entity, const Strike& strike);
    // Everything that a shot from a to b meets; what is solid must have ended the shot before. True if one minded.
    bool strikeAlong(Vec3 a, Vec3 b, const Strike& strike);
    // The things that can be struck and are there, within some distance.
    std::vector<EntityId> strikeablesNear(Vec3 at, float distance) const;
    void setInCombat(EntityId entity, bool inCombat);
    void setEnemy(EntityId entity, EntityId enemy);  // kNoEntity: nobody
    void finishCinematic(EntityId camera);
    void setTransform(EntityId entity, Vec3 origin, const Axis& axis);  // carries bound entities along
    // Somebody without a body of his own, such as who steers a vehicle, passes through that box: sets off only what names him.
    void passes(EntityId who, const Aabb& box);

    // Whether the player sits in his vehicle; some triggers only want that. To be told anew after load().
    void setPlayerDriving(bool driving) { driving_ = driving; }
    bool playerDriving() const { return driving_; }
    // Lifts and the like that take whoever stands within `radius` of one end to the other, for finding the way.
    struct Passage {
        Vec3 a, b;
        float radius;
        EntityId lever = kNoEntity;  // on the lift, that sets it going
        bool down = false;           // only from a to b: a drop that nobody gets up again
        EntityId floor = kNoEntity;  // of the lift: only who stands on that comes along; none: whoever is near
    };
    std::vector<Passage>& passages() { return passages_; }
    // By the name of a clip model, in lower case; null when there is none.
    std::shared_ptr<const ClipVolume> volume(const std::string& name);
    // Where the player looks, for those who want to be looked at. Without it: ahead, at the height of his eyes.
    void setPlayerView(Vec3 eye, Vec3 direction) { view_ = {eye, direction}; }
    std::pair<Vec3, Vec3> playerView() const;
    // What the player has, for the classes that ask. Without it the player has nothing.
    void setPlayerQuery(PlayerQuery query) { query_ = std::move(query); }
    const PlayerQuery& playerQuery() const { return query_; }

    // Where vehicles stand, for scripts that need the room. They are none of the entities.
    // Whether what `by` shot to pieces hurts nobody like `who`: the host knows who is a friend. What a script blows up asks nobody.
    void setSpared(std::function<bool(EntityId who, EntityId by)> is) { spared_ = std::move(is); }
    bool spared(EntityId who, EntityId by) const { return spared_ && spared_(who, by); }
    void setVehicles(std::function<std::vector<Vec3>()> where) { vehicles_ = std::move(where); }
    // Whether nothing is between the player and somebody who would stand there, and whether that is where he looks.
    enum class Sight { None, Aside, Ahead };
    void setSight(std::function<Sight(Vec3 feet)> sight) { sight_ = std::move(sight); }
    Sight playerSight(Vec3 feet) const { return sight_ ? sight_(feet) : Sight::None; }
    std::vector<Vec3> vehicles() const { return vehicles_ ? vehicles_() : std::vector<Vec3>(); }

    // How long a sound is, or what somebody says; scripts wait for that. 0 if it is not known.
    using SoundSeconds = std::function<double(const std::string& name, bool voiceOver)>;
    void setSoundSeconds(SoundSeconds seconds) { soundSeconds_ = std::move(seconds); }
    double soundSeconds(const std::string& name, bool voiceOver) const { return soundSeconds_ ? soundSeconds_(name, voiceOver) : 0; }
    // The player took this item: removes it, fires its targets if it wants that, and tells the item group
    // volume it lay in.
    void itemTaken(EntityId item);
    // What lies with it in an item group that switches off the layer of what is left as soon as one thing is taken.
    std::vector<EntityId> itemsWith(EntityId item);
    // Whether itemTaken sets anything off, so that somebody may wait for it.
    bool takingCounts(EntityId item);

    // ---- For entity classes and scripts.
    // Activates an entity later in this step, in the order asked.
    void activate(EntityId target, EntityId activator);
    void activateByName(std::string_view name, EntityId activator);
    void activateTargets(const Entity& source, EntityId activator);
    void setHidden(EntityId entity, bool hidden);
    void think(Entity& entity, bool on);
    void useClip(Entity& entity);  // loads the volume named in its fields and starts touch() calls
    // From now on struck() is called. The shape comes from clipModelInfo: its size, or the model named there or drawn;
    // `fallback` when nothing is known of either.
    void useStrikes(Entity& entity, const Aabb& fallback = {{-16, -16, 0}, {16, 16, 32}});
    void remove(EntityId entity);
    // Something of the level that was taken lies there again, as in the beginning.
    bool canBringBack(EntityId id) const;
    void bringBack(EntityId id);
    // Brings somebody or something new into the level; it is there, and shown, at once. `def` is an entityDef or a file
    // that the map has for this, "generated/maps/....decl"; `over` is laid over its fields. The name gets a number when
    // it is taken; empty: that of the def. It is saved with the level, and stays when the player comes back.
    // kNoEntity without such a def, before the player is there, and when far too many were made. Not to be called
    // from EntityLogic::spawn.
    EntityId spawn(std::string_view def, Vec3 origin, const Axis& axis, std::string_view name = {}, const Field& over = {});
    // Changes layers in one go: an entity that is in one of each just stays.
    void changeLayers(const std::vector<std::string>& off, const std::vector<std::string>& on);
    bool layerOn(std::string_view layer) const;
    // Calls logic->timer after this many seconds, at least one step, unless the entity goes first.
    void after(const Entity& entity, double seconds, int token, EntityId activator);
    void afterScript(const Entity& entity, double seconds, int token, EntityId activator) { after(entity, seconds, token | kScriptToken, activator); }
    bool bind(EntityId child, EntityId parent);  // false if it would close a loop
    void unbind(EntityId child);                 // it stays where it is
    void emit(Event::Type type, EntityId entity, EntityId other = kNoEntity, std::string text = {},
              std::string text2 = {}, float value = 0);
    void applyJob(std::string_view job, JobState state);
    float random(float lo, float hi);
    DeclLibrary& decls() { return decls_; }
    JobLog& jobs() { return jobs_; }
    const std::string& map() const { return map_; }
    // During load(): whether a saved game goes on, rather than somebody entering the level.
    bool resuming() const { return options_.resume; }

    // Layers the next load of a level should start from: this level's plus what jobs changed since.
    const std::set<std::string>& nextLayers() const { return nextLayers_; }
    const std::set<std::string>& layers() const { return layers_; }  // now

    // Members of an encounter group, for the group manager.
    struct GroupCount {
        int alive = 0, dead = 0, inCombat = 0;
        int withEnemy = 0, withPlayer = 0;  // those who fight without saying whom fight the player
    };
    GroupCount countGroup(std::string_view group) const;
    // Changes whenever countGroup could give a new answer.
    uint32_t groupVersion() const { return groupVersion_; }

private:
    static constexpr int kScriptToken = 1 << 28;
    struct Timer {
        uint64_t tick, order;
        EntityId entity;
        uint32_t life;
        int token;
        EntityId activator;
        bool operator>(const Timer& o) const { return tick != o.tick ? tick > o.tick : order > o.order; }
    };
    // What an entity was made from during play. The first one's id follows the player's.
    struct Made {
        std::string def, name;
        Field over;
        Vec3 origin;
        Axis axis;
    };
    struct SavedState;
    bool make(const Made& from);  // the next entity
    bool begin(std::string_view text, const SavedState* saved, std::string& error);
    bool postedAnew(const std::set<std::string>& before) const;
    bool restore(const SavedState& saved, std::string& problem);
    static void entityState(StateIo& io, Entity& e);
    void detach(Entity& e);
    void addPlayer();
    uint64_t levelHash() const;
    bool layerWants(const Entity& e) const;
    void bringIn(const std::vector<EntityId>& ids);
    void takeOut(Entity& e);
    void deliver();
    void moveChildren(Entity& e, int depth);
    void touchTriggers();

    DeclLibrary& decls_;
    JobLog& jobs_;
    std::unordered_map<std::string, Factory> factories_, scripts_;
    std::unordered_map<std::string, std::shared_ptr<const ClipVolume>> clipCache_;
    std::vector<Passage> passages_;
    ClipSource clips_;
    WorldOptions options_;
    std::string map_;
    std::deque<Entity> entities_;  // a deque: references survive additions
    std::unordered_map<std::string, EntityId> byName_;  // lower case
    void sort() const;  // new ones into these
    mutable std::unordered_map<std::string, std::vector<EntityId>> classes_;
    mutable std::vector<EntityId> doors_;
    mutable size_t sorted_ = 0, doorsAmong_ = 0;
    std::vector<Made> made_;
    std::vector<EntityId> thinkers_;
    std::set<EntityId> touchable_, actors_, scripted_, strikeable_;  // may hold entities that are gone
    std::vector<std::string> dangling_;
    std::set<std::string> layers_, nextLayers_;  // lower case
    std::priority_queue<Timer, std::vector<Timer>, std::greater<Timer>> timers_;
    struct Activation {
        EntityId target, activator;
    };
    std::deque<Activation> queue_;
    std::vector<Event> events_;
    std::pair<size_t, size_t> repeated_{0, 0};  // from and to, of those: loading says them again anyway
    std::mt19937 rng_;
    uint64_t draws_ = 0;  // numbers taken from rng_
    size_t mapEntities_ = 0;  // the ones from the file; the player comes after them, then made_
    std::string stateProblem_;
    bool renewed_ = false;
    PlayerQuery query_;
    std::function<std::vector<Vec3>()> vehicles_;
    std::function<Sight(Vec3)> sight_;
    std::function<bool(EntityId, EntityId)> spared_;
    SoundSeconds soundSeconds_;
    bool driving_ = false;
    std::optional<std::pair<Vec3, Vec3>> view_;
    uint64_t tick_ = 0, order_ = 0;
    uint32_t groupVersion_ = 0;
    std::map<std::string, int32_t> buried_;  // dead that were removed, by group: they still count as dead
    EntityId player_ = kNoEntity;
};

// For World's constructor: the classes and script objects of the files of these names.
void registerMissionClasses(World& world);  // entities.cpp
void registerScriptObjects(World& world);   // entities_script.cpp
void registerEffectClasses(World& world);   // entities_effects.cpp
void registerSpawnClasses(World& world);    // entities_spawn.cpp
void registerInteractClasses(World& world); // entities_interact.cpp
void registerRcBaseClasses(World& world);   // entities_rcbase.cpp
void registerEncounterClasses(World& world);  // encounters.cpp
void registerResistanceClasses(World& world);  // entities_resistance.cpp
void registerRegimeClasses(World& world);   // entities_regime.cpp
void registerCommonClasses(World& world);   // entities_common2.cpp
void registerSubwayTownClasses(World& world);  // entities_subwaytown.cpp
void registerMutantCaveClasses(World& world);  // entities_mutantcave.cpp

// Seconds to whole steps, rounded up; at least 1.
uint64_t ticksFor(double seconds);

}  // namespace rage::game
