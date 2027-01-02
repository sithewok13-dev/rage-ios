#include "engine/game/world/script_machine.h"

#include <algorithm>
#include <cmath>
#include <list>

#include "engine/game/world/entities.h"
#include "engine/game/world/entities_common2.h"
#include "engine/game/world/entities_regime.h"
#include "engine/game/world/entities_spawn.h"
#include "engine/game/world/legend.h"
#include "engine/game/world/script_motion.h"

namespace rage::game {
namespace {

using Program = ScriptProgram;
using Op = Program::Op;
using Value = ScriptValue;

// The maps whose scripts run. The ones that are not here have their missions written by hand in entities_script.cpp and
// other files; both at once would do everything twice.
const char* const kMaps[] = {
    "game/wasteland1/bash_tv", "game/wasteland1/well", "game/wasteland1/rcbombbase",
    "game/wasteland1/sewer_level_01", "game/wasteland1/sewer_level_02", "game/wasteland1/sewer_level_03",
    "game/wasteland1/sewer_level_04", "game/wasteland1/sewer_level_05", "game/wasteland1/sewer_level_06",
    "game/wasteland1/sewer_level_07", "game/wasteland1/sewer_level_08", "game/wasteland1/sewer_level_09",
    "game/wasteland1/prison", "game/wasteland2/subway_town", "game/wasteland2/plaza", "game/wasteland2/power_surge",
    "game/wasteland2/mutantcave", "game/wasteland2/jackalcanyon", "game/wasteland2/authority_base", "game/wasteland2/distillery",
    "game/wasteland2/wasteland2",
};

const std::vector<std::pair<const char*, const char*>> kParts = {
    {"game/wasteland1/wasteland1", "large_regime_door"},  // the gate before the prison, and its console
    {"game/wasteland1/wasteland1", "usePrisonGateGui"},
    {"game/wasteland1/wasteland1", "drop_ship_spawner"},  // the Authority comes to the Ark once the drive is found
    {"game/wasteland1/wasteland1", "randomSpawn"},  // some run across the tracks during races
    // main() has the calm music of these begin at once.
    {"game/wasteland1/deadcity1", "main"}, {"game/wasteland1/deadcity2", "main"}, {"game/wasteland1/dam_facility", "main"},
    {"game/wasteland1/dam_facility", "music_level_1"}, {"game/wasteland1/dam_facility", "music_level_2"}, {"game/wasteland1/dam_facility", "music_level_3"},
    // The second visit to the Dead City, with the Authority in it. The rest there has a logic of its own.
    {"game/wasteland1/deadcity1", "disableBackgroundGunFire"}, {"game/wasteland1/deadcity1", "music_level_1"},
    {"game/wasteland1/deadcity1", "music_level_2"}, {"game/wasteland1/deadcity1", "music_level_3"},
    {"game/wasteland1/deadcity1", "regime_sniper_spline_5"}, {"game/wasteland1/deadcity1", "regime_sniper_spline_6"},
    {"game/wasteland1/deadcity1", "locked_door"},
    {"game/wasteland1/deadcity2", "disableBackgroundGunFire"}, {"game/wasteland1/deadcity2", "backgroundGunFire"},
    {"game/wasteland1/deadcity2", "music_level_1"}, {"game/wasteland1/deadcity2", "music_level_2"}, {"game/wasteland1/deadcity2", "music_level_3"},
    {"game/wasteland1/deadcity2", "regime_door_kick"}, {"game/wasteland1/deadcity2", "regime_sniper_spline_1"},
    {"game/wasteland1/deadcity2", "regime_sniper_spline_2"}, {"game/wasteland1/deadcity2", "regime_sniper_spline_3"},
    {"game/wasteland1/deadcity2", "regime_sniper_spline_4"}, {"game/wasteland1/deadcity2", "mallRegimeSequence"},
    {"game/wasteland1/deadcity2", "clearHighway"}, {"game/wasteland1/deadcity2", "debugTrigger"}, {"game/wasteland1/deadcity2", "verbose"},
    {"game/wasteland1/deadcity2", "removeHospitalExtras"}, {"game/wasteland1/deadcity2", "slums_sniper_mutant_1"},
    {"game/wasteland1/deadcity2", "slums_sniper_mutant_2"}, {"game/wasteland1/deadcity2", "locked_door"},
    {"game/wasteland1/dam_facility", "setGuysOnFire"},
    {"game/wasteland1/wellspring", "resistanceOpen"},  // the door of the bar, for who leaves it with him
    // What moves by itself: a sign in the wind, the ape on a roof, two pumps with their steam, dust in the street.
    {"game/wasteland1/wellspring", "swingsign"}, {"game/wasteland1/wellspring", "mover_gorilla"}, {"game/wasteland1/wellspring", "nearwell_machinemovement"},
    {"game/wasteland1/wellspring", "outsidebar_machinemovement"}, {"game/wasteland1/wellspring", "dustCyclone"},
    {"game/wasteland1/ghost_hideout", "balloon"},
    {"game/wasteland1/scientist", "startScanCamera"}, {"game/wasteland1/scientist", "stopScanCamera"},  // while he looks him over
    {"game/tracks/dusty8", "mover_ballonBob"}, {"game/tracks/dusty8", "mover_BobOnly"},
};

constexpr int kMostSteps = 50000;     // of one thread before it has to wait for the next step of the world
constexpr uint64_t kEndless = 30;     // and for so long, if it does not end by itself
constexpr size_t kMostThreads = 1000;
constexpr size_t kMostFrames = 64, kMostValues = 4096;
constexpr int kMostNested = 12;       // threads that start others at once
constexpr float kDegrees = 180 / kPi;
constexpr float kLine = 4;            // guess, in seconds: how long somebody speaks where the recording does not tell
constexpr float kSound = 2;           // guess: the same for a sound
constexpr double kLongest = 60;       // guess: nobody waits longer than that for a sound to end
constexpr float kUnheard = 0.25f;     // seconds until an order counts as one that nobody carries out
constexpr float kHeeds = 700;         // guess: how near the player is when somebody whose script waits for that takes notice
constexpr float kVehicle = 80;        // half of how long and wide one is; half of that high
constexpr float kGesture = 3;         // guess: how long an animation is that a script waits for

struct Frame {
    int function = 0;
    int at = 0;            // the next instruction
    uint32_t base = 0;     // where its variables begin
    uint32_t bottom = 0;   // what goes when it is done
    EntityId self = kNoEntity;
};

struct Thread {
    enum class Wait : uint8_t { None, Until, Motion, Thread, Order, Player };
    int id = 0;
    std::string name;
    std::vector<Value> stack;
    std::vector<Frame> frames;
    Wait wait = Wait::None;
    uint64_t until = 0;
    EntityId on = kNoEntity;  // or the number of a thread
    bool dead = false;
    bool acting = false;      // what `self` does, one thing after the other
    EntityId self = kNoEntity;
    Value result;
};

struct Object {
    int type = -1;
    std::vector<Value> members;
};

// What somebody was told, to say it again after loading.
struct Told {
    std::vector<std::string> names, arguments;
    size_t settings = 0;  // so many of them say how he is to do things, and not what
};
bool isSetting(const std::string& order) {
    static const char* const kSettings[] = {"action_SetScriptAbort", "action_SetWalkState", "action_SetSubWeb", "action_SetStandState", "action_SetFocus", "action_EnableDamage"};
    return std::any_of(std::begin(kSettings), std::end(kSettings), [&](const char* s) { return order == s; });
}

struct Speaker {
    std::string sound;
    bool loops = false, on = false;
    bool off = false;  // by a script; `on` is also false for one that plays from the start
    float fade = 0;    // decibels
};

void valueState(StateIo& io, Value& v) {
    io.enumeration(v.kind, Value::Kind::Entity);
    switch (v.kind) {
    case Value::Kind::None: break;
    case Value::Kind::Number: io.io(v.number); break;
    case Value::Kind::Vector: io.io(v.vector); break;
    case Value::Kind::Text: io.io(v.text); break;
    case Value::Kind::Entity: io.io(v.entity); break;
    }
}
void valuesState(StateIo& io, std::vector<Value>& list) {
    const size_t n = io.count(list.size(), 1);
    if (io.reading()) list.assign(n, {});
    for (Value& v : list) valueState(io, v);
}

// Marks what the machine put on an entity. Objects and functions that were written by hand are left to themselves.
class Attached : public EntityLogic {};
bool byHand(const Entity& e) { return e.script && !dynamic_cast<const Attached*>(e.script.get()); }

// The script of a level belongs to its worldspawn entity.
class Machine : public EntityLogic {
public:
    struct Link {
        std::shared_ptr<const Program> program;
        Machine* machine = nullptr;
        bool whole = true;  // otherwise only what is called
        bool begins = true;  // main() is run
    };

    explicit Machine(std::shared_ptr<Link> link) : link_(std::move(link)), p_(*link_->program) { link_->machine = this; }
    ~Machine() override {
        if (link_->machine == this) link_->machine = nullptr;
    }

    void start(World& world, Entity& self) override {
        begin(world);
        world.think(self, true);
    }

    // Everybody is there: the objects get what the map says about them, and their init() runs.
    void begin(World& world) {
        if (begun_) return;
        begun_ = true;
        for (const Entity& e : world.entities()) byName_.try_emplace(lowerName(e.name), e.id);
        for (const Program::Variable& g : p_.globals()) globals_.push_back(scriptConvert({}, g.type));
        if (p_.beginning() >= 0) spawnThread(world, p_.beginning(), kNoEntity, {});
        createAll(world);
    }

    // The machine of the distillery, for whom the full jug counts as inside once its hatch is open. Who takes it out
    // sooner and gives it away would never fill another one: without a full jug anywhere it is empty.
    void mend(World& world, EntityId id) {
        const auto o = objects_.find(id);
        if (o == objects_.end() || !sameName(p_.objects()[size_t(o->second.type)].name, "distillery_machine")) return;
        const std::string jug = "inventory/jobitems/fullbottle";
        if (world.playerQuery().itemCount(jug) > 0) return;
        for (const Entity& e : world.entities())
            if (e.present() && sameName(e.fields.text("inventoryDecl"), jug)) return;
        for (size_t i = 0; i < globals_.size() && i < p_.globals().size(); ++i)
            if (p_.globals()[i].name == "distMachineState" && globals_[i].asNumber() == 2) globals_[i] = Value::of(0.0);
    }

    // Those that are not there yet.
    void createAll(World& world) {
        std::vector<EntityId> all;
        for (const Entity& e : world.entities())
            if (e.active && !objects_.count(e.id) && !e.fields.text("scriptObject.type").empty() && (link_->whole || (e.script && !byHand(e)))) all.push_back(e.id);
        for (EntityId id : all) create(world, id, false);
        for (EntityId id : all) init(world, id);
    }

    void create(World& world, EntityId id, bool run = true) {
        const Entity& e = *world.get(id);
        if (objects_.count(id) || byHand(e)) return;
        Object o;
        o.type = p_.object(e.fields.text("scriptObject.type"));
        if (o.type < 0) return;
        for (const Program::Variable& m : p_.objects()[size_t(o.type)].members) {
            const Field* f = e.fields.find("scriptObject." + m.name);
            Value v;
            if (f && !f->block) {
                if (m.type == Program::Type::Entity) v = Value::ofEntity(named(world, f->value));
                else if (m.type == Program::Type::Vector) v = Value::of(Vec3{});
                else if (m.type == Program::Type::Bool) v = Value::of(f->value == "true" || e.fields.number("scriptObject." + m.name) != 0);
                else v = Value::of(f->value);
            } else if (f) {
                v = Value::of(f->vector({}));
            }
            o.members.push_back(scriptConvert(std::move(v), m.type));
        }
        objects_[id] = std::move(o);
        if (run) init(world, id);
    }

    void call(World& world, EntityId on, const char* method, std::vector<Value> arguments) {
        const auto o = objects_.find(on);
        const int f = o == objects_.end() ? -1 : p_.method(o->second.type, method);
        if (f >= 0) spawnThread(world, f, on, std::move(arguments));
    }
    void callFunction(World& world, const std::string& name, EntityId on, EntityId activator) {
        if (const int f = p_.function(name); f >= 0) spawnThread(world, f, kNoEntity, {Value::ofEntity(on), Value::ofEntity(activator)});
    }
    // What a method says that answers at once.
    Value ask(World& world, EntityId on, const char* method, std::vector<Value> arguments) {
        const auto o = objects_.find(on);
        const int f = o == objects_.end() ? -1 : p_.method(o->second.type, method);
        if (f < 0) return {};
        Thread t;
        prepare(t, f, on, std::move(arguments));
        run(world, t);
        return t.dead ? t.result : Value();
    }
    bool solid(EntityId id) const {
        const auto h = harm_.find(id);
        return h == harm_.end() || h->second.solid;
    }
    bool has(EntityId on, const char* method) const {
        const auto o = objects_.find(on);
        return o != objects_.end() && p_.method(o->second.type, method) >= 0;
    }

    void tick(World& world, Entity&) override {
        if (!ran_) {
            ran_ = true;
            if (const int f = p_.function("main"); f >= 0 && link_->begins) spawnThread(world, f, kNoEntity, {});
        }
        for (auto& [id, m] : motions_)
            if (Entity* e = world.get(id); e && e->active && (m.moving() || m.turning())) m.tick(world, *e);
        for (Thread& t : threads_) {  // new ones go to the end and have run already
            if (t.dead) continue;
            switch (t.wait) {
            case Thread::Wait::None: break;
            case Thread::Wait::Until:
                if (world.tick() < t.until) continue;
                break;
            case Thread::Wait::Motion:
                if (const auto m = motions_.find(t.on); m != motions_.end() && m->second.busy() && world.get(t.on) && world.get(t.on)->active) continue;
                break;
            case Thread::Wait::Thread:
                if (std::any_of(threads_.begin(), threads_.end(), [&](const Thread& o) { return o.id == t.on && !o.dead; })) continue;
                break;
            case Thread::Wait::Player: {
                const Entity *const e = world.get(t.on), *const who = world.get(world.player());
                if (!e || !e->active || (e->actor && e->actor->dead)) t.dead = true;
                if (t.dead || !who || !e->present() || lengthSq(who->origin - e->origin) > kHeeds * kHeeds) continue;
                break;
            }
            case Thread::Wait::Order: {
                Entity* const e = world.get(t.on);
                if (!e || !e->active || !e->actor || e->actor->dead || e->actor->order == Actor::Order::BrokenOff) {
                    t.dead = true;
                    continue;
                }
                // To be idle has no end of its own.
                if (const auto told = told_.find(t.on); told != told_.end() && world.tick() < t.until && !told->second.names.empty() && told->second.names.back() == "action_Idle") continue;
                if (e->actor->order == Actor::Order::Taken || (e->actor->order == Actor::Order::Given && world.tick() < t.until)) continue;
                e->actor->order = Actor::Order::None;
                break;
            }
            }
            t.wait = Thread::Wait::None;
            run(world, t);
        }
        for (const Thread& t : threads_)
            if (t.dead && t.acting) dismiss(world, t.self);
        threads_.remove_if([](const Thread& t) { return t.dead; });
    }

    void resumed(World& world, Entity& self) override {
        if (!restored_) {  // the save is older than that: from the beginning, with things as they are now
            begun_ = ran_ = false;
            threads_.clear(), objects_.clear(), globals_.clear(), motions_.clear(), speakers_.clear(), targets_.clear(), harm_.clear(), told_.clear();
            return start(world, self);
        }
        for (const auto& [id, targets] : targets_)
            if (Entity* e = world.get(id)) e->targets = targets;
        for (const auto& [id, s] : speakers_) {
            if (s.on && s.loops) tell(world, id, "speaker on", s.sound, 1);
            if (s.off) tell(world, id, "speaker off", "", s.loops);
            if (s.fade != 0) tell(world, id, "script fade any", "0", s.fade);
        }
        for (const auto& [id, h] : std::map<EntityId, Harm>(harm_))
            if (Entity* e = world.get(id)) harm(*e, h);
        for (const auto& [id, c] : colors_) tellColor(world, id, c);
        for (Thread& t : threads_) {
            Entity* const e = t.acting ? world.get(t.self) : nullptr;
            const auto told = told_.find(t.self);
            if (!e || !e->actor || told == told_.end()) continue;
            e->actor->scripted = true;
            for (size_t i = 0; i < told->second.names.size(); ++i) tell(world, t.self, "script " + told->second.names[i], told->second.arguments[i]);
            if (t.wait == Thread::Wait::Order) e->actor->order = Actor::Order::Given;
        }
        if (!world.resuming()) held_ = false, shade_ = 0;  // what held him there, or was dark, was before he went away
        if (held_) tell(world, world.player(), "hold player", "", 1);
        if (shade_ > 0) tell(world, world.player(), "fade", "0", shade_);
        createAll(world);  // jobs may have brought some while nobody was here
    }

    void state(StateIo& io) override {
        if (io.reading() && io.left() <= 2) return;  // saved when nobody ran the script yet
        uint8_t version = 5;  // 2 had no colours, 3 did not know what is no longer solid, 4 what is faded
        uint64_t hash = p_.hash();
        io.io(version), io.io(hash);
        // Of another text, as when only a part of the script used to be run. As long as nothing of it was going on, it
        // begins as in a level that nobody ran it in yet.
        const bool other = hash != p_.hash();
        if (version < 2 || version > 5) return io.fail();
        io.io(ran_), io.io(lastThread_), io.io(held_), io.io(shade_);
        std::vector<Value> globals = globals_;
        valuesState(io, globals);
        if (io.reading() && !other && globals.size() != globals_.size()) return io.fail();
        mapState(io, objects_, 9, [&](Object& o) {
            io.io(o.type), valuesState(io, o.members);
            if (o.type < 0 || size_t(o.type) >= p_.objects().size() || o.members.size() != p_.objects()[size_t(o.type)].members.size()) io.fail();
        });
        mapState(io, motions_, 100, [&](ScriptMotion& m) { m.state(io); });
        mapState(io, speakers_, 6, [&](Speaker& s) { 
            io.io(s.sound), io.io(s.loops), io.io(s.on);
            if (version > 4) io.io(s.off), io.io(s.fade);
        });
        mapState(io, targets_, 4, [&](std::vector<std::string>& t) { io.io(t); });
        mapState(io, harm_, 2, [&](Harm& h) {
            io.io(h.takes), io.io(h.loses);
            if (version > 3) io.io(h.solid);
        });
        if (version > 2) mapState(io, colors_, 12, [&](Vec3& c) { io.io(c); });
        size_t n = 0;
        for (const Thread& t : threads_) n += !t.dead;
        n = io.count(n, 20);
        if (n > kMostThreads) return io.fail();
        if (io.reading() && other) {
            if (n || !objects_.empty() || io.failed()) return io.fail();
            held_ = restored_ = false, lastThread_ = 0, shade_ = 0;
            for (uint8_t skipped = 0; io.left() > 2 && !io.failed();) io.io(skipped);
            return;
        }
        std::list<Thread> threads;
        if (io.reading()) threads.resize(n);
        else for (const Thread& t : threads_) if (!t.dead) threads.push_back(t);
        for (Thread& t : threads) {
            if (io.failed()) return;
            io.io(t.id), io.io(t.name), io.enumeration(t.wait, Thread::Wait::Player), io.io(t.until), io.io(t.on);
            valuesState(io, t.stack);
            t.frames.resize(io.count(t.frames.size(), 20));
            for (Frame& f : t.frames) {
                io.io(f.function), io.io(f.at), io.io(f.base), io.io(f.bottom), io.io(f.self);
                if (f.function < 0 || size_t(f.function) >= p_.functions().size() || f.at < 0 || size_t(f.at) >= p_.functions()[size_t(f.function)].code.size() || f.bottom > f.base ||
                    size_t(f.base) + p_.functions()[size_t(f.function)].locals.size() > t.stack.size())
                    return io.fail();
            }
            if (t.frames.empty() || t.frames.size() > kMostFrames || t.stack.size() > kMostValues) return io.fail();
        }
        if (!io.reading() || io.left() > 2) {  // not in older saves; two bytes of the entity itself always follow
            for (Thread& t : threads) io.io(t.acting), io.io(t.self);
            mapState(io, told_, 12, [&](Told& o) {
                io.io(o.names), io.io(o.arguments);
                uint32_t n = uint32_t(o.settings);
                io.io(n), o.settings = n;
                if (o.names.size() != o.arguments.size() || n > o.names.size()) io.fail();
            });
        }
        if (io.reading() && !io.failed()) globals_ = std::move(globals), threads_ = std::move(threads), begun_ = restored_ = true;
    }

    const Program& program() const { return p_; }
    std::vector<std::string> complaints;
    std::vector<Value>& globals() { return globals_; }
    const Object* object(EntityId id) const {
        const auto it = objects_.find(id);
        return it == objects_.end() ? nullptr : &it->second;
    }
    const ScriptMotion* motion(EntityId id) const {
        const auto it = motions_.find(id);
        return it == motions_.end() ? nullptr : &it->second;
    }

private:
    struct Harm {
        bool takes = true, loses = true;
        bool solid = true;  // what is not is out of the way of a hand that reaches for something behind it
    };

    template <class V, class F>
    static void mapState(StateIo& io, std::map<EntityId, V>& m, size_t bytes, F&& value) {
        const size_t n = io.count(m.size(), 4 + bytes);
        if (!io.reading()) {
            for (auto& [id, v] : m) {
                EntityId key = id;
                io.io(key), value(v);
            }
            return;
        }
        std::map<EntityId, V> got;
        for (size_t i = 0; i < n && !io.failed(); ++i) {
            EntityId key = 0;
            V v{};
            io.io(key), value(v);
            got[key] = std::move(v);
        }
        if (!io.failed()) m = std::move(got);
    }

    EntityId named(World& world, const std::string& name) const {
        if (const Entity* e = world.find(name)) return e->id;
        const auto it = byName_.find(lowerName(name));
        return it == byName_.end() ? kNoEntity : it->second;
    }
    void init(World& world, EntityId id) {
        const Entity* e = world.get(id);
        if (e && e->actor) perform(world, id, "init");
        else call(world, id, "init", {});
    }
    // From now on he does this, and nothing of what his script had for him before.
    void perform(World& world, EntityId who, const std::string& method) {
        const auto o = objects_.find(who);
        const int f = o == objects_.end() ? -1 : p_.method(o->second.type, method);
        Entity* const e = world.get(who);
        if (f < 0 || !e || !e->active || !e->actor || e->actor->dead) {
            if (f < 0 && method != "init") complain("nobody to do " + method);
            return;
        }
        for (Thread& t : threads_)
            if (t.acting && t.self == who) t.dead = true, t.acting = false;
        told_.erase(who);
        if (e->actor->scripted) tell(world, who, "script drops orders", "");
        e->actor->scripted = false, e->actor->order = Actor::Order::None;
        spawnThread(world, f, who, {}, true);
    }
    void dismiss(World& world, EntityId who) {
        told_.erase(who);
        if (Entity* e = world.get(who); e && e->actor) e->actor->scripted = false, e->actor->order = Actor::Order::None;
    }

    void complain(const std::string& what) {
        if (complaints.size() < 200 && std::find(complaints.begin(), complaints.end(), what) == complaints.end()) complaints.push_back(what);
    }
    static void tell(World& world, EntityId id, const std::string& what, const std::string& text, float value = 0) {
        world.emit(Event::Type::Signal, id, kNoEntity, what, text, value);
    }

    // ---- Threads.

    void prepare(Thread& t, int function, EntityId self, std::vector<Value> arguments) {
        t.stack = std::move(arguments);
        const size_t n = t.stack.size();
        enter(t, function, self, n, 0);
    }
    // The last `count` values are its arguments.
    void enter(Thread& t, int function, EntityId self, size_t count, size_t below) {
        const Program::Function& f = p_.functions()[size_t(function)];
        if (f.code.empty()) complain("nothing in " + f.name);
        const size_t base = t.stack.size() - count;
        t.stack.resize(base + std::max(count, f.locals.size()));
        for (size_t i = 0; i < f.locals.size(); ++i) t.stack[base + i] = scriptConvert(i < count && i < f.parameters ? std::move(t.stack[base + i]) : Value(), f.locals[i].type);
        t.stack.resize(base + f.locals.size());
        if (f.code.empty() || t.frames.size() >= kMostFrames || t.stack.size() > kMostValues) {
            if (!f.code.empty()) complain("too deep in " + f.name), t.dead = true;
            t.stack.resize(base - below);
            t.stack.push_back({});
            if (t.frames.empty()) t.dead = true;
            return;
        }
        t.frames.push_back({function, 0, uint32_t(base), uint32_t(base - below), self});
    }

    int spawnThread(World& world, int function, EntityId self, std::vector<Value> arguments, bool acting = false) {
        if (threads_.size() >= kMostThreads) return complain("too many threads"), 0;
        Thread& t = threads_.emplace_back();
        t.id = ++lastThread_, t.acting = acting, t.self = self;
        prepare(t, function, self, std::move(arguments));
        const int id = t.id;
        if (nested_ < kMostNested) run(world, t);
        return id;
    }

    static Value pop(Thread& t) {
        if (t.stack.empty()) return t.dead = true, Value();
        Value v = std::move(t.stack.back());
        t.stack.pop_back();
        return v;
    }

    void run(World& world, Thread& t) {
        ++nested_;
        int left = kMostSteps;
        while (!t.dead && t.wait == Thread::Wait::None) {
            if (--left <= 0) {
                complain("no end in " + (t.frames.empty() ? "" : p_.functions()[size_t(t.frames.back().function)].name));
                // It waits for somebody who is no more, say, and would do so for nothing in every step until something else ends it.
                t.wait = Thread::Wait::Until, t.until = world.tick() + kEndless;
                break;
            }
            step(world, t);
        }
        --nested_;
    }

    void step(World& world, Thread& t) {
        if (t.frames.empty() || t.stack.size() > kMostValues) return void(t.dead = true);
        Frame& f = t.frames.back();
        const Program::Function& code = p_.functions()[size_t(f.function)];
        if (size_t(f.at) >= code.code.size() || t.stack.size() < f.base + code.locals.size()) return void(t.dead = true);
        const Program::Instruction i = code.code[size_t(f.at++)];
        const auto put = [&](Value v) { t.stack.push_back(std::move(v)); };
        const auto local = [&]() -> Value& { return t.stack[f.base + size_t(i.a)]; };
        const auto member = [&]() -> Value* {
            const auto o = objects_.find(f.self);
            return o == objects_.end() || size_t(i.a) >= o->second.members.size() || !p_.is(o->second.type, code.object) ? nullptr : &o->second.members[size_t(i.a)];
        };
        switch (i.op) {
        case Op::Push: return put(p_.constants()[size_t(i.a)]);
        case Op::Named: return put(Value::ofEntity(named(world, p_.names()[size_t(i.a)])));
        case Op::Self: return put(Value::ofEntity(f.self));
        case Op::Local: return put(local());
        case Op::SetLocal: {
            Value v = scriptConvert(pop(t), code.locals[size_t(i.a)].type);
            if (!t.dead) local() = std::move(v);
            return;
        }
        case Op::Member: {
            const Value* m = member();
            return put(m ? *m : Value());
        }
        case Op::SetMember: {
            Value v = pop(t);
            if (Value* m = member()) *m = scriptConvert(std::move(v), p_.objects()[size_t(code.object)].members[size_t(i.a)].type);
            return;
        }
        case Op::Global: return put(globals_[size_t(i.a)]);
        case Op::SetGlobal: globals_[size_t(i.a)] = scriptConvert(pop(t), p_.globals()[size_t(i.a)].type); return;
        case Op::Part: return put(Value::of(double(pop(t).vector[i.a])));
        case Op::SetPart: {
            const double v = pop(t).asNumber();
            Value whole = scriptConvert(pop(t), Program::Type::Vector);
            whole.vector[i.a] = std::fabs(v) < 1e30 ? float(v) : 0;
            return put(std::move(whole));
        }
        case Op::Field: {
            const Value e = pop(t);
            const Value* v = field(e.entity, p_.names()[size_t(i.a)], nullptr);
            return put(v ? *v : Value());
        }
        case Op::SetField: {
            Value v = pop(t);
            const Value e = pop(t);
            Program::Type type = Program::Type::Float;
            if (Value* m = field(e.entity, p_.names()[size_t(i.a)], &type)) *m = scriptConvert(std::move(v), type);
            return;
        }
        case Op::Copy: {
            if (t.stack.empty()) return void(t.dead = true);
            Value v = t.stack.back();
            return put(std::move(v));
        }
        case Op::Drop: pop(t); return;
        case Op::Not: return put(Value::of(!pop(t).truth()));
        case Op::Truth: return put(Value::of(pop(t).truth()));
        case Op::Negative: {
            const Value v = pop(t);
            return put(v.kind == Value::Kind::Vector ? Value::of(v.vector * -1.0f) : Value::of(0.0 - v.asNumber()));
        }
        case Op::Invert: return put(Value::of(-1.0 - std::trunc(pop(t).asNumber())));
        case Op::Two: {
            const Value b = pop(t), a = pop(t);
            return put(scriptOperation(char(i.a), a, b));
        }
        case Op::Jump: f.at = i.a; return;
        case Op::JumpIfNot:
            if (!pop(t).truth()) f.at = i.a;
            return;
        case Op::System: {
            std::vector<Value> a = arguments(t, size_t(i.b));
            Value v = system(world, t, p_.names()[size_t(i.a)], a);
            return put(std::move(v));
        }
        case Op::Function:
        case Op::Own: {
            const size_t count = size_t(i.b & (Program::kThread - 1));
            const EntityId self = i.op == Op::Own ? f.self : kNoEntity;
            const auto o = i.op == Op::Own ? objects_.find(self) : objects_.end();
            const int which = o == objects_.end() ? i.a : p_.overridden(i.a, o->second.type);
            if (count > t.stack.size()) return void(t.dead = true);
            if (!(i.b & Program::kThread)) return enter(t, which, self, count, 0);
            return put(Value::of(double(spawnThread(world, which, self, arguments(t, count)))));
        }
        case Op::Method: {
            const size_t count = size_t(i.b & (Program::kThread - 1));
            if (count + 1 > t.stack.size()) return void(t.dead = true);
            const EntityId on = t.stack[t.stack.size() - count - 1].entity;
            const std::string& name = p_.names()[size_t(i.a)];
            const auto o = objects_.find(on);
            if (const int m = o == objects_.end() ? -1 : p_.method(o->second.type, name); m >= 0) {
                if (!(i.b & Program::kThread)) return enter(t, m, on, count, 1);
                std::vector<Value> a = arguments(t, count);
                pop(t);
                return put(Value::of(double(spawnThread(world, m, on, std::move(a)))));
            }
            const std::vector<Value> a = arguments(t, count);
            pop(t);
            return put(method(world, t, on, name, a));
        }
        case Op::Return: {
            Value v = pop(t);
            t.stack.resize(std::min<size_t>(t.stack.size(), f.bottom));
            t.frames.pop_back();
            if (t.frames.empty()) return t.dead = true, void(t.result = std::move(v));
            return put(std::move(v));
        }
        }
    }

    static std::vector<Value> arguments(Thread& t, size_t count) {
        std::vector<Value> a(count);
        for (size_t i = count; i-- > 0;) a[i] = pop(t);
        return a;
    }

    Value* field(EntityId on, const std::string& name, Program::Type* type) {
        const auto o = objects_.find(on);
        if (o == objects_.end()) return nullptr;
        const auto& members = p_.objects()[size_t(o->second.type)].members;
        for (size_t i = 0; i < members.size(); ++i)
            if (members[i].name == name) {
                if (type) *type = members[i].type;
                return &o->second.members[i];
            }
        return nullptr;
    }

    // ---- What every script can use.

    static double number(const std::vector<Value>& a, size_t i, double other = 0) { return i < a.size() ? a[i].asNumber() : other; }
    static double secondsOf(const World& world, const std::string& sound, bool voiceOver) {
        const double s = world.soundSeconds(sound, voiceOver);
        return s > 0 ? std::min(s, kLongest) : double(voiceOver ? kLine : kSound);
    }
    static std::string text(const std::vector<Value>& a, size_t i) { return i < a.size() ? a[i].asText() : std::string(); }
    static EntityId entity(const std::vector<Value>& a, size_t i) { return i < a.size() ? a[i].entity : kNoEntity; }
    static Vec3 vector(const std::vector<Value>& a, size_t i) { return i < a.size() ? a[i].vector : Vec3{}; }

    void sleep(World& world, Thread& t, uint64_t ticks) { t.wait = Thread::Wait::Until, t.until = world.tick() + std::max<uint64_t>(1, ticks); }

    // A spawner has made somebody by the time the next line asks who it was; everything else waits its turn.
    void trigger(World& world, EntityId on, EntityId activator) {
        Entity* e = world.get(on);
        if (!e || !e->active) return;
        if (e->className == "idTarget_Spawn" && e->logic && e->activatable) e->logic->activate(world, *e, activator);
        else world.activate(on, activator);
    }

    Value system(World& world, Thread& t, const std::string& name, const std::vector<Value>& a) {
        if (name == "wait") return sleep(world, t, ticksFor(clampf(float(number(a, 0)), 0, 1e5f))), Value();
        if (name == "waitFrame") return sleep(world, t, 1), Value();
        if (name == "waitFor") {
            const EntityId on = entity(a, 0);
            if (const auto m = motions_.find(on); m != motions_.end() && m->second.busy()) t.wait = Thread::Wait::Motion, t.on = on;
            return {};
        }
        if (name == "waitForFlags") {
            if (number(a, 0) != script_constant::kPlayerComes) complain("sys.waitForFlags for something else than the player"), sleep(world, t, kTicksPerSecond);
            else t.wait = Thread::Wait::Player, t.on = t.self;
            return {};
        }
        if (name == "threadCall") return perform(world, entity(a, 0), text(a, 1)), Value();
        if (name == "waitForThread") return t.wait = Thread::Wait::Thread, t.on = int(clampf(float(number(a, 0)), 0, 2e9f)), Value();
        if (name == "trigger") return trigger(world, entity(a, 0), entity(a, 1)), Value();
        if (name == "getEntity") {
            const EntityId id = named(world, text(a, 0));
            if (id == kNoEntity) complain("no entity " + text(a, 0));
            return Value::ofEntity(id);
        }
        if (name == "random") return Value::of(double(world.random(0, float(number(a, 0)))));
        if (name == "randomInt") {
            const double n = std::floor(number(a, 0));
            return Value::of(n >= 1 ? std::min(n - 1, std::floor(double(world.random(0, float(n))))) : 0.0);
        }
        if (name == "isLayerActive") return Value::of(world.layerOn(text(a, 0)));
        if (name == "getTime") return Value::of(world.seconds());
        if (name == "setThreadName") return t.name = text(a, 0), Value();
        if (name == "getThreadName") return Value::of(t.name);
        if (name == "getThreadHandle") return Value::of(double(t.id));
        if (name == "killThread") {
            const std::string who = text(a, 0);
            for (Thread& o : threads_)
                if (!who.empty() && o.name == who) o.dead = true;
            return {};
        }
        if (name == "radiusDamage") {
            // The first of the two entities is what it is for; the last number may be the radius.
            if (world.get(entity(a, 1))) tell(world, entity(a, 1), "script blast", text(a, 4));
            return blast(world, vector(a, 0), text(a, 4), entity(a, 2), 0, entity(a, 3)), Value();
        }
        if (name == "killByType") return killByType(world, entity(a, 0), int(number(a, 1))), Value();
        if (name == "sin") return Value::of(std::sin(number(a, 0) / double(kDegrees)));
        if (name == "cos") return Value::of(std::cos(number(a, 0) / double(kDegrees)));
        if (name == "arcTan2") return Value::of(std::atan2(number(a, 0), number(a, 1)) * double(kDegrees));
        if (name == "sqrt") return Value::of(std::sqrt(std::max(0.0, number(a, 0))));
        if (name == "vecLength") return Value::of(double(length(vector(a, 0))));
        if (name == "vecNormalize") return Value::of(lengthSq(vector(a, 0)) > 0 ? normalize(vector(a, 0)) : Vec3{});
        if (name == "print" || name == "println" || name == "warning" || name == "cacheSoundShader" || name == "disableSaves" || name == "enableSaves") return {};
        if (name == "isEntityValid") return Value::of(world.get(entity(a, 0)) && world.get(entity(a, 0))->active);
        if (name == "isValidDecl") return Value::of(!text(a, 0).empty());
        if (name == "strLeft") return Value::of(text(a, 0).substr(0, size_t(clampf(float(number(a, 1)), 0, 1e6f))));
        if (name == "error") return complain("it says: " + text(a, 0)), Value();
        complain("sys." + name);
        return {};
    }

    void killByType(World& world, EntityId where, int what) {
        Entity* v = world.get(where);
        if (!v || !v->active) return;
        if (!v->clip) world.useClip(*v);
        if (!v->clip) return complain("no shape for " + v->name);
        std::vector<EntityId> alive, dead;
        for (const Entity& e : world.entities()) {
            if (!e.present() || !e.actor || e.actor->kind != ActorKind::Ai) continue;
            if (v->clip->touches(v->origin, v->axis, {e.actor->box.min + e.origin, e.actor->box.max + e.origin})) (e.actor->dead ? dead : alive).push_back(e.id);
        }
        if (what & script_constant::kDeadAi)
            for (EntityId id : dead) world.setHidden(id, true);
        if (what & script_constant::kLivingAi)
            for (EntityId id : alive) world.damage(id, 1e6f, kNoEntity);
    }

    ScriptMotion& motionOf(const Entity& e) {
        const auto [it, fresh] = motions_.try_emplace(e.id);
        if (fresh) it->second.begin(e);
        return it->second;
    }

    static Vec3 direction(const Entity& e, float angle) {
        namespace c = script_constant;
        if (angle == float(c::kUp)) return {0, 0, 1};
        if (angle == float(c::kDown)) return {0, 0, -1};
        if (angle <= float(c::kOwnUp) && angle >= float(c::kOwnBack) && angle == std::trunc(angle)) {
            const Vec3 own[] = {e.axis.z, e.axis.z * -1.f, e.axis.y, e.axis.y * -1.f, e.axis.x, e.axis.x * -1.f};
            return own[int(float(c::kOwnUp) - angle)];
        }
        const float ahead = std::atan2(e.axis.x.y, e.axis.x.x);
        const float yaw = angle == float(c::kLeft) ? ahead + kPi / 2 : angle == float(c::kRight) ? ahead - kPi / 2 : angle == float(c::kForward) ? ahead : angle == float(c::kBack) ? ahead + kPi : angle / kDegrees;
        // Quarter turns stay exactly on the axes.
        const float x = std::cos(yaw), y = std::sin(yaw);
        return {std::fabs(x) < 1e-5f ? 0 : x, std::fabs(y) < 1e-5f ? 0 : y, 0};
    }

    void bind(World& world, Entity& e, EntityId parent, bool turns) {
        if (parent != kNoEntity && !world.get(parent)) return;
        if (const auto m = motions_.find(e.id); m != motions_.end()) m->second.rebase(world, e, parent);
        world.unbind(e.id);
        if (parent == kNoEntity) return;
        e.bindTurns = turns;
        if (!world.bind(e.id, parent)) complain(e.name + " cannot be bound");
    }

    void harm(Entity& e, Harm h) {
        harm_[e.id] = h;
        e.passable = !h.solid;
        if (e.actor) e.actor->unhurt = !h.takes || !h.loses;
    }
    Harm harmOf(const Entity& e) const {
        const auto it = harm_.find(e.id);
        return it == harm_.end() ? Harm() : it->second;
    }

    static bool touch(World& world, Entity& a, Entity* b) {
        if (!b || !a.present() || !b->present()) return false;
        Entity* volume = a.actor ? b : &a;
        const Entity* body = a.actor ? &a : b;
        if (!body->actor) return false;
        if (!volume->clip && !volume->actor) world.useClip(*volume);
        const Aabb box{body->actor->box.min + body->origin, body->actor->box.max + body->origin};
        if (volume->actor) return box.overlaps({volume->actor->box.min + volume->origin, volume->actor->box.max + volume->origin});
        return volume->clip && volume->clip->touches(volume->origin, volume->axis, box);
    }
    // Degrees from where he looks to the other, to the left more than 0.
    static float yawTo(const Entity& e, const Entity& to) {
        const Vec3 d = to.origin - e.origin;
        if (lengthSq(Vec3{d.x, d.y, 0}) < 1) return 0;
        return std::remainder((std::atan2(d.y, d.x) - (e.actor && e.actor->yaw ? *e.actor->yaw : std::atan2(e.axis.x.y, e.axis.x.x))) * kDegrees, 360.f);
    }
    static int peopleIn(World& world, Entity& volume) {
        int n = 0;
        for (const Entity& e : world.entities())
            if (e.present() && e.actor && e.actor->kind == ActorKind::Ai && !e.actor->dead) n += touch(world, volume, world.get(e.id));
        return n;
    }

    // What somebody is told to do, for whoever moves him. The script waits where it means to, for about as long as it takes.
    void act(World& world, Thread& t, Entity& e, const std::string& name, const std::vector<Value>& a) {
        std::string all;
        for (size_t i = 0; i < a.size(); ++i) {
            const Entity* who = a[i].kind == Value::Kind::Entity ? world.get(a[i].entity) : nullptr;
            all += (i ? "|" : "") + (who ? who->name : a[i].asText());
        }
        tell(world, e.id, "script " + name, all);
        if (t.acting && t.self == e.id && e.actor) return obeys(world, t, e, name, all, a);
        float seconds = 0;
        if (name == "action_WaitForAnim" || (name == "action_StartAnim" && number(a, 2) != 0)) seconds = kGesture;
        if (name == "action_LoopAnim" || name == "action_LoopAnimExitAtEnd") seconds = clampf(float(number(a, 1)) / 1000, 0, 600);
        if (seconds > 0) sleep(world, t, ticksFor(seconds));
    }

    // He does the next thing when this is done. Whoever moves him says when that is; without such a one it takes a while.
    void obeys(World& world, Thread& t, Entity& e, const std::string& name, const std::string& all, const std::vector<Value>& a) {
        Told& told = told_[e.id];
        told.names.resize(told.settings), told.arguments.resize(told.settings);
        if (isSetting(name)) {
            size_t i = 0;
            while (i < told.settings && told.names[i] != name) ++i;
            if (i == told.settings) ++told.settings, told.names.emplace_back(), told.arguments.emplace_back();
            told.names[i] = name, told.arguments[i] = all;
        } else {
            told.names.push_back(name), told.arguments.push_back(all);
        }
        const bool timed = name == "action_Wait" || name == "action_Idle" || name == "action_LoopAnim";
        const double ms = name == "action_LoopAnim" ? number(a, 1) : number(a, 0);
        const float seconds = !timed ? 0 : ms < 0 ? 1e6f : clampf(float(ms) / 1000, 0, 3600);
        e.actor->scripted = true, e.actor->order = Actor::Order::Given;
        t.wait = Thread::Wait::Order, t.on = e.id, t.until = world.tick() + ticksFor(std::max(seconds, kUnheard));
    }

    void retarget(Entity& e) { targets_[e.id] = e.targets; }

    Value method(World& world, Thread& t, EntityId on, const std::string& name, const std::vector<Value>& a) {
        Entity* const e = world.get(on);
        if (!e) return complain("." + name + " of nobody"), Value();
        if (name == "getName") return Value::of(e->name);
        if (!e->active) return {};
        // Movers.
        if (name == "time") return motionOf(*e).time = clampf(float(number(a, 0)), 0, 3600), motionOf(*e).speed = 0, Value();
        if (name == "accelTime") return motionOf(*e).accelerate = clampf(float(number(a, 0)), 0, 3600), Value();
        if (name == "decelTime") return motionOf(*e).decelerate = clampf(float(number(a, 0)), 0, 3600), Value();
        if (name == "setParmsForTime" || name == "setParmsForSpeed") {
            ScriptMotion& m = motionOf(*e);
            const bool bySpeed = name == "setParmsForSpeed";
            m.accelerate = clampf(float(number(a, 1)), 0, 3600), m.decelerate = clampf(float(number(a, 2)), 0, 3600);
            if (bySpeed) m.speed = clampf(float(number(a, 0)), 0, 1e6f);
            else m.time = clampf(float(number(a, 0)), 0, 3600), m.speed = 0;
            return {};
        }
        if (name == "speed") return motionOf(*e).speed = clampf(float(number(a, 0)), 0, 1e6f), Value();
        if (name == "move") return motionOf(*e).moveTo(world, *e, e->origin + direction(*e, float(number(a, 0))) * float(number(a, 1))), Value();
        if (name == "moveTo" || name == "moveToPos") {
            const Entity* to = world.get(entity(a, 0));
            if (to || (!a.empty() && a[0].kind == Value::Kind::Vector)) motionOf(*e).moveTo(world, *e, to ? to->origin : vector(a, 0));
            else complain(e->name + " is sent nowhere");
            return {};
        }
        if (name == "startSpline") {
            const Entity* s = world.get(entity(a, 0));
            if (!s || !motionOf(*e).follow(world, *e, *s)) complain("no path for " + e->name);
            return {};
        }
        if (name == "rotate") return motionOf(*e).spin(world, *e, vector(a, 0)), Value();
        if (name == "rotateOnce") return motionOf(*e).turnBy(world, *e, vector(a, 0)), Value();
        if (name == "rotateTo") return motionOf(*e).turnTo(world, *e, vector(a, 0)), Value();
        if (name == "sway") return motionOf(*e).sway(world, *e, float(number(a, 0)), float(number(a, 1)), vector(a, 2)), Value();
        if (name == "bob") return motionOf(*e).bob(world, *e, float(number(a, 0)), float(number(a, 1)), vector(a, 2)), Value();
        // Movers keep the way they face on a path as it is. What a mover does to the dust and plants around it is not shown.
        if (name == "disableSplineAngles" || name == "removeInitialSplineAngles" || name == "enableInfluence" || name == "disableInfluence") return {};
        if (name == "rotateUpTo" || name == "rotateDownTo") return motionOf(*e).turnTo(world, *e, int(number(a, 0)), float(number(a, 1)), name == "rotateUpTo"), Value();
        if (name == "stopMoving" || name == "stopSpline") return motionOf(*e).stopMoving(), Value();
        if (name == "stopRotating") return motionOf(*e).stopTurning(), Value();
        if (name == "isRotating") return Value::of(motionOf(*e).turning());
        if (name == "isMoving") return Value::of(motionOf(*e).moving());
        if (name == "setAngles") return motionOf(*e).setAngles(world, *e, vector(a, 0)), Value();
        if (name == "getAngles") {
            Vec3 v = anglesOf(world.get(e->bindParent) && e->bindTurns ? e->bindAxis : e->axis);
            for (int i = 0; i < 3; ++i) {
                if (v[i] < 0) v[i] += 360;
                if (v[i] < 0.01f || v[i] > 359.99f) v[i] = 0;
            }
            return Value::of(v);
        }
        if (name == "getOrigin" || name == "getWorldOrigin") return Value::of(e->origin);
        if (name == "bind") return bind(world, *e, entity(a, 0), true), Value();
        if (name == "bindPosition") return bind(world, *e, entity(a, 0), false), Value();
        if (name == "unbind") return bind(world, *e, kNoEntity, true), Value();
        // Being there.
        if (name == "show" || name == "hide") return world.setHidden(on, name == "hide"), Value();
        if (name == "isHidden") return Value::of(e->hidden);
        if (name == "remove") return world.remove(on), Value();
        if (name == "enable" || name == "disable") return e->touchable = name == "enable", Value();
        if (name == "makeActivatable") return e->activatable = number(a, 0) != 0, Value();
        if (name == "setOrigin") return world.setTransform(on, vector(a, 0), e->axis), Value();
        if (name == "distanceTo") {
            const Entity* to = world.get(entity(a, 0));
            return Value::of(to ? double(length(to->origin - e->origin)) : 0.0);
        }
        if (name == "angleTo") {  // how far to the left of where he looks, 0 to 360
            const Entity* to = world.get(entity(a, 0));
            const double d = to ? double(yawTo(*e, *to)) : 0;
            return Value::of(d < 0 ? d + 360 : d);
        }
        if (name == "shouldTurnTo") {  // 1 to the left, 2 to the right, to stand the given angle round from where the other is
            const Entity* to = world.get(entity(a, 0));
            const float d = to ? std::remainder(yawTo(*e, *to) + float(number(a, 3)), 360.f) : 0;
            return Value::of(double(double(std::cos(d / kDegrees)) >= number(a, d > 0 ? 1 : 2) ? 0 : d > 0 ? 1 : 2));
        }
        // Walls are not known here; what is before him counts as seen.
        if (name == "isEntityVisible") {
            const Entity* to = world.get(entity(a, 0));
            return Value::of(to && to->present() && std::fabs(yawTo(*e, *to)) < 90);
        }
        if (name == "getLastAIEventOriginator" || name == "getLastAIEventInstigator") return Value::ofEntity(world.player());
        if (name == "touches") return Value::of(touch(world, *e, world.get(entity(a, 0))));
        if (name == "getModelForward") return Value::of(e->axis.x);
        // Doors.
        if (name == "open" || name == "close" || name == "kickOpen" || name == "setLocked" || name == "setPlayerUsable") {
            DoorLogic* d = doorOf(e);
            if (!d) return complain("." + name + " of " + e->className), Value();
            if (name == "setLocked") d->setLocked(world, *e, number(a, 0) != 0);
            else if (name == "setPlayerUsable") d->setUsable(number(a, 0) != 0);
            else if (name == "close") d->close(world, *e);
            else if (name == "kickOpen") d->kickOpen(world, *e, entity(a, 0));
            else d->open(world, *e, entity(a, 0));
            return {};
        }
        if (name == "activate") return trigger(world, on, entity(a, 0)), Value();
        if (name == "activateTargets") return world.activateTargets(*e, entity(a, 0)), Value();
        if (name == "numTargets") return Value::of(double(e->targets.size()));
        if (name == "getTarget") {
            const double i = number(a, 0);
            return i >= 0 && i < double(e->targets.size()) ? Value::ofEntity(named(world, e->targets[size_t(i)])) : Value();
        }
        if (name == "addTarget") {
            if (const Entity* to = world.get(entity(a, 0))) e->targets.push_back(to->name), retarget(*e);
            return {};
        }
        if (name == "removeTarget") {
            if (const Entity* to = world.get(entity(a, 0)))
                e->targets.erase(std::remove_if(e->targets.begin(), e->targets.end(), [&](const std::string& s) { return sameName(s, to->name); }), e->targets.end()), retarget(*e);
            return {};
        }
        if (name == "getLastSpawned") return Value::ofEntity(lastSpawned(world, on));
        if (name == "teleport") {
            const Vec3 v = vector(a, 1);
            world.setTransform(on, vector(a, 0), Axis::fromAngles(v.x, v.y, v.z));
            world.emit(Event::Type::Teleported, on, on);
            return {};
        }
        // People.
        if (name == "isDead") return Value::of(e->actor && e->actor->dead);
        if (name == "setTakesDamage" || name == "setRemoveHealthWhenDamaged") {
            Harm h = harmOf(*e);
            (name == "setTakesDamage" ? h.takes : h.loses) = number(a, 0) != 0;
            return harm(*e, h), Value();
        }
        if (name == "numOfItemTypeInInventory") return Value::of(double(on == world.player() ? world.playerQuery().itemCount(text(a, 0)) : 0));
        if (name == "action_EnableDamage") {
            Harm h = harmOf(*e);
            return h.takes = number(a, 0) != 0, harm(*e, h), Value();
        }
        if (name == "giveInventoryItem") {
            if (on == world.player()) world.emit(Event::Type::ItemGiven, on, on, text(a, 0), {}, float(std::max(1.0, number(a, 1, 1))));
            return {};
        }
        if (name == "isJobComplete") return Value::of(world.jobs().state(text(a, 0)) == JobState::Completed);
        if (name == "inhibitControl") return held_ = number(a, 0) != 0, tell(world, on, "hold player", "", held_), Value();
        if (name == "fadeView") {  // to a colour, of which only black is made; the time is in milliseconds
            shade_ = clampf(float(number(a, 1)), 0, 1);
            char s[32];
            std::snprintf(s, sizeof s, "%.3f", clampf(float(number(a, 2)), 0, 60000) / 1000);
            return tell(world, on, "fade", s, shade_), Value();
        }
        if (name == "numAIsInVolume") return Value::of(double(peopleIn(world, *e)));
        if (name == "interactActivate" || name == "deactivate") {  // of a camera that has the player look at somebody
            if (name == "interactActivate") world.emit(Event::Type::Signal, on, entity(a, 1), "interaction camera");
            return {};
        }
        if (name == "isEntityInVolume") return Value::of(touch(world, *e, world.get(entity(a, 0))));
        // Things to take can be taken from the first, for they lie where one gets to only by the way that allows it.
        if (name == "setUsable" && e->className.rfind("idProp_", 0) == 0) return {};
        if (name == "numVehiclesInVolume") {
            if (!e->clip) world.useClip(*e);
            int n = 0;
            for (const Vec3 at : world.vehicles()) n += e->clip && e->clip->touches(e->origin, e->axis, {at - Vec3{kVehicle, kVehicle, kVehicle / 2}, at + Vec3{kVehicle, kVehicle, kVehicle / 2}});
            return Value::of(double(n));
        }
        // Joints go by their names; where they are is a guess from the height.
        if (name == "getJointHandle") return Value::of(text(a, 0));
        if (name == "getJointPos") {
            const std::string joint = lowerName(text(a, 0));
            const float part = joint.find("head") != std::string::npos ? 0.95f : joint.find("neck") != std::string::npos ? 0.9f : joint.find("spine") != std::string::npos ? 0.65f : 0.5f;
            return Value::of(e->origin + Vec3{0, 0, e->actor ? e->actor->box.max.z * part : 0});
        }
        if (name.rfind("action_", 0) == 0) return act(world, t, *e, name, a), Value();
        if (name == "removeInventoryItem") {
            const double n = std::min(number(a, 1, 1), double(on == world.player() ? world.playerQuery().itemCount(text(a, 0)) : 0));
            if (n >= 1) world.emit(Event::Type::JobReward, on, kNoEntity, "JOBREWARD_ITEM_REMOVE", text(a, 0), float(n));
            return {};
        }
        if (name == "getHealth") return Value::of(e->actor ? double(e->actor->health) : 0.0);
        // What is seen and heard.
        if (name == "startSoundShader") return tell(world, on, "script sound " + text(a, 1), text(a, 0)), Value::of(secondsOf(world, text(a, 0), false));
        if (name == "stopSound") return tell(world, on, "script sound " + text(a, 0), ""), Value();
        if (name == "fadeSound") {
            const float db = clampf(float(number(a, 1)), -100, 100);
            if (e->className == "idSound") speakerOf(*e).fade = db;
            return tell(world, on, "script fade " + text(a, 0), text(a, 2), db), Value();
        }
        if (name == "playVoiceOver") return tell(world, on, "script say " + text(a, 2), text(a, 0)), Value::of(secondsOf(world, text(a, 0), true));
        if (name == "startVoiceOver") return tell(world, on, "script say ", text(a, 1)), Value();
        if (name == "accelSound") return tell(world, on, "script sound body", text(a, 0)), Value();
        if (name == "isPlayingSound") {
            const auto s = speakers_.find(on);
            return Value::of((s != speakers_.end() && s->second.on) || soundPlays(*e));
        }
        if (name == "changeAnimState") return tell(world, on, "script pose", text(a, 0) + "/" + text(a, 1)), Value();
        if (name == "startFX" || name == "stopFX") return tell(world, on, "script fx", text(a, 0), name == "startFX"), Value();
        if (name == "setLinearVelocity" || name == "setAngularVelocity") {
            const Vec3 v = vector(a, 0);
            char s[96];
            std::snprintf(s, sizeof s, "%.4g %.4g %.4g", double(v.x), double(v.y), double(v.z));
            return tell(world, on, name == "setLinearVelocity" ? "throw" : "script spin", s), Value();
        }
        if (name == "endDefib" || name == "enableAutoFocus" || name == "disableAutoFocus") return {};
        if (name == "setColor") {
            Vec3 c;
            for (int i = 0; i < 3; ++i) c[i] = clampf(float(number(a, size_t(i))), -16, 16);
            return tellColor(world, on, colors_[on] = c), Value();
        }
        if (name == "getColor") return Value::of(colorOf(*e));
        // Screens that can be used.
        if (name == "moveToState" || name == "enableInteract") {
            ScreenLogic* const s = screenOf(e);
            const double to = number(a, 0);
            if (!s) complain(e->name + " is no screen");
            else if (name == "enableInteract") s->enableInteract(world, *e, to != 0);
            else if (to >= 0 && to <= double(ScreenLogic::State::Offline)) s->moveToState(world, *e, ScreenLogic::State(int(to)));
            return {};
        }
        if (name == "hideHudForBaloon") return tell(world, on, "script hide hud", ""), Value();
        if (name == "fadeOutLight" || name == "fadeInLight") return tell(world, on, "script light", "", name == "fadeInLight"), Value();
        if (name == "on" || name == "off") {
            if (e->className != "idSound") return tell(world, on, "script light", "", name == "on"), Value();
            Speaker& s = speakerOf(*e);
            s.on = name == "on", s.off = !s.on, s.fade = 0;
            return tell(world, on, s.on ? "speaker on" : "speaker off", s.on ? s.sound : "", s.loops), Value();
        }
        if (name == "setSoundShader") return speakerOf(*e).sound = text(a, 0), Value();
        if (name == "setLooping" || name == "setNonLooping") return speakerOf(*e).loops = name == "setLooping", Value();
        if (name == "setHighlight") return tell(world, on, "script highlight", "", number(a, 0) != 0), Value();
        // Nothing here asks what a thing is made of.
        if (name == "getContents") return Value::of(0.0);
        if ((name == "addContentsFlag" || name == "removeContentsFlag") && (int64_t(number(a, 0)) & script_constant::kSolid)) {
            Harm h = harmOf(*e);
            return h.solid = name == "addContentsFlag", harm(*e, h), Value();
        }
        if (name == "setCanBecomeDormant" || name == "setContents" || name == "addContentsFlag" || name == "removeContentsFlag" || name == "setShaderParm") return {};
        complain("." + name);
        return {};
    }

    static void tellColor(World& world, EntityId on, const Vec3& c) {
        char s[96];
        std::snprintf(s, sizeof s, "%.3g %.3g %.3g", double(c.x), double(c.y), double(c.z));
        tell(world, on, "script color", s);
    }
    Vec3 colorOf(const Entity& e) const {
        if (const auto it = colors_.find(e.id); it != colors_.end()) return it->second;
        const Field* f = e.fields.find("lightColor");  // of a light, or of what is drawn
        if (!f) f = e.fields.find("renderModelInfo.color");
        return f ? Vec3{float(f->number("r", 1)), float(f->number("g", 1)), float(f->number("b", 1))} : Vec3{1, 1, 1};
    }

    Speaker& speakerOf(const Entity& e) {
        const auto [it, fresh] = speakers_.try_emplace(e.id);
        if (fresh) it->second.sound = e.fields.text("soundShader"), it->second.loops = e.fields.text("parms.soundShaderFlags").find("SSF_LOOPING") != std::string::npos;
        return it->second;
    }

    std::shared_ptr<Link> link_;
    const Program& p_;
    bool begun_ = false, ran_ = false, restored_ = false;
    int lastThread_ = 0, nested_ = 0;
    bool held_ = false;  // the player
    float shade_ = 0;    // how dark his view is
    std::vector<Value> globals_;
    std::unordered_map<std::string, EntityId> byName_;  // also of those that are not in the level now
    std::map<EntityId, Object> objects_;
    std::map<EntityId, ScriptMotion> motions_;
    std::map<EntityId, Speaker> speakers_;
    std::map<EntityId, std::vector<std::string>> targets_;
    std::map<EntityId, Harm> harm_;
    std::map<EntityId, Vec3> colors_;  // that a script gave
    std::map<EntityId, Told> told_;
    std::list<Thread> threads_;  // a list: they start others while they run
};

// An entity that names an object of the script, or one of its functions to call.
class Scripted : public Attached {
public:
    Scripted(std::shared_ptr<Machine::Link> link, std::string function) : link_(std::move(link)), function_(std::move(function)) {}

private:
    void start(World& world, Entity& self) override {
        if (!link_->machine || !function_.empty()) return;
        link_->machine->begin(world);
        link_->machine->create(world, self.id);
    }
    void activate(World& world, Entity& self, EntityId activator) override {
        if (link_->machine && function_.empty()) link_->machine->call(world, self.id, "onTrigger", {Value::ofEntity(activator)});
    }
    void called(World& world, Entity& self, EntityId activator) override {
        // One with an object can still call a function.
        if (link_->machine) link_->machine->callFunction(world, function_.empty() ? self.fields.text("call") : function_, self.id, activator);
    }
    const char* prompt(World& world, const Entity& self) override {
        if (!link_->machine || !link_->machine->has(self.id, "use") || !link_->machine->solid(self.id)) return nullptr;
        return link_->machine->ask(world, self.id, "isCrosshairDisabled", {Value::ofEntity(world.player()), Value::of(1.0)}).truth() ? nullptr : "Use";
    }
    void use(World& world, Entity& self, EntityId user) override {
        if (!prompt(world, self)) return;
        link_->machine->mend(world, self.id);
        link_->machine->call(world, self.id, "use", {Value::ofEntity(user), Value::of(1.0)});
    }

    std::shared_ptr<Machine::Link> link_;
    std::string function_;
};

Machine* machineOf(World& world) {
    for (const Entity& e : world.entities())
        if (e.className == "idWorldspawn") return dynamic_cast<Machine*>(e.logic.get());
    return nullptr;
}

}  // namespace

bool runsLevelScript(std::string_view map) {
    return isLegendMap(map) || std::any_of(std::begin(kMaps), std::end(kMaps), [&](const char* m) { return sameName(m, map); });
}

std::vector<std::string> levelScriptParts(std::string_view map) {
    std::vector<std::string> out;
    for (const auto& [where, function] : kParts)
        if (sameName(where, map)) out.push_back(function);
    return out;
}

std::shared_ptr<const ScriptProgram> useLevelScript(World& world, std::string_view text, const std::vector<std::string>& parts, bool derives) {
    auto program = std::make_shared<Program>();
    program->read(text, derives);
    auto link = std::make_shared<Machine::Link>();
    link->program = program, link->whole = parts.empty();
    world.registerClass("idWorldspawn", [link] { return std::make_unique<Machine>(link); });
    const auto wanted = [&](const std::string& name) { return parts.empty() || std::any_of(parts.begin(), parts.end(), [&](const std::string& p) { return sameName(p, name); }); };
    link->begins = wanted("main");
    for (const Program::Object& o : program->objects())
        if (wanted(o.name)) world.registerScript(o.name, [link] { return std::make_unique<Scripted>(link, ""); });
    for (const Program::Function& f : program->functions())
        if (f.object < 0 && f.name != "main" && wanted(f.name)) world.registerScript(f.name, [link, name = f.name] { return std::make_unique<Scripted>(link, name); });
    return program;
}

std::vector<std::string> scriptComplaints(World& world) {
    const Machine* m = machineOf(world);
    return m ? m->complaints : std::vector<std::string>();
}

bool scriptMoves(World& world, EntityId mover) {
    const Machine* m = machineOf(world);
    const ScriptMotion* motion = m ? m->motion(mover) : nullptr;
    return motion && (motion->moving() || motion->turning());
}

MovePhase scriptMovePhase(World& world, EntityId mover) {
    const Machine* m = machineOf(world);
    const ScriptMotion* motion = m ? m->motion(mover) : nullptr;
    return motion ? motion->phase(world) : MovePhase::Still;
}

ScriptValue scriptGlobal(World& world, const std::string& name) {
    if (Machine* m = machineOf(world))
        for (size_t i = 0; i < m->program().globals().size() && i < m->globals().size(); ++i)
            if (m->program().globals()[i].name == name) return m->globals()[i];
    return {};
}

ScriptValue scriptMember(World& world, EntityId entity, const std::string& name) {
    const Machine* m = machineOf(world);
    const Object* o = m ? m->object(entity) : nullptr;
    if (!o) return {};
    const auto& members = m->program().objects()[size_t(o->type)].members;
    for (size_t i = 0; i < members.size(); ++i)
        if (members[i].name == name) return o->members[i];
    return {};
}

}  // namespace rage::game
