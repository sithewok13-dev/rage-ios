// The mutant cave: gates that shut the player in, mutants that come through walls and floors as long as he fights, four
// charges to lay and the plunger that sets them off, and the music to it all. What the level's script does with each
// function is written anew here; the names of entities are those of the map.
#include <algorithm>
#include <array>
#include <cmath>

#include "engine/game/world/entities.h"
#include "engine/game/world/entities_common2.h"
#include "engine/game/world/entities_spawn.h"

namespace rage::game {
namespace {

using Type = Event::Type;

const char* const kCave = "mutantcave";
constexpr double kSettle = 1.5 / kTicksPerSecond;  // after which a mover has arrived

// ---- Lists of acts.

struct Act {
    enum What : uint8_t { Fire, Show, Hide, Remove, Sound, Times, MoveTo, Rise, Turn, Disable };
    double at = 0;
    What what = Fire;
    std::string on = {}, text = {};  // the sound, or where to
    float a = 0, b = 0, c = 0;       // Times: seconds, speeding up, slowing down; Rise: how far; Turn: pitch, yaw, roll
};
using Acts = std::vector<Act>;

void perform(World& world, const Act& a) {
    Entity* e = world.find(a.on);
    if (!e) return;
    MoverLogic* m = moverOf(e);
    switch (a.what) {
        case Act::Fire: world.activate(e->id, world.player()); break;
        case Act::Show: world.setHidden(e->id, false); break;
        case Act::Hide: world.setHidden(e->id, true); break;
        case Act::Remove: world.remove(e->id); break;
        case Act::Sound: world.emit(Type::DoorSound, e->id, world.player(), a.text); break;
        case Act::Times:
            if (m) m->setTimes(a.a, a.b, a.c);
            break;
        case Act::MoveTo:
            if (const Entity* to = world.find(a.text); to && m) m->moveTo(world, *e, to->origin);
            break;
        case Act::Rise:
            if (m) m->moveTo(world, *e, e->origin + Vec3{0, 0, a.a});
            break;
        case Act::Turn:
            if (m) m->rotateBy(world, *e, a.a, a.b, a.c);
            break;
        case Act::Disable: e->activatable = false; break;
    }
}

// Several entities can call the same function and then share what it remembers: all of that is with the first of them.
template <class T>
std::pair<T*, Entity*> holder(World& world, const std::string& name) {
    for (const Entity& e : world.entities())
        if (e.active && e.script)
            if (T* s = dynamic_cast<T*>(e.script.get()); s && s->name() == name) return {s, world.get(e.id)};
    return {nullptr, nullptr};
}

// The functions of the script. Each plays a list of acts, the first time the first, and so on. After the last nothing
// more happens, unless there is only one: that is played each time.
using Functions = std::vector<std::pair<std::string, std::vector<Acts>>>;
const Functions& functions();
int functionAt(const std::string& name) {
    const Functions& all = functions();
    const auto f = std::find_if(all.begin(), all.end(), [&](const auto& one) { return one.first == name; });
    return f == all.end() ? -1 : int(f - all.begin());
}

// The level itself, which all of it goes on in: those who call are often taken away by what they set going.
class CaveMain : public EntityLogic {
public:
    std::string name() const { return kCave; }
    int calls(const std::string& function) const {
        const int f = functionAt(function);
        return f >= 0 && size_t(f) < calls_.size() ? calls_[size_t(f)] : 0;
    }
    void play(World& world, Entity& self, int f) {
        if (f < 0) return;
        calls_.resize(functions().size());
        const std::vector<Acts>& rounds = functions()[size_t(f)].second;
        const size_t round = rounds.size() == 1 ? 0 : size_t(calls_[size_t(f)]);
        calls_[size_t(f)] = std::min(calls_[size_t(f)] + 1, 1000000);
        if (round >= rounds.size()) return;
        for (size_t i = 0; i < rounds[round].size() && i < kActs; ++i) {
            const Act& a = rounds[round][i];
            if (a.at > 0) world.afterScript(self, a.at, int((size_t(f) * kRounds + round) * kActs + i), world.player());
            else perform(world, a);
        }
    }

    // The job's music at its calmest, from the start.
    void start(World& world, Entity& self) override {
        if (world.layerOn("lay/job/mutant/stopthem")) world.afterScript(self, 0.25, kMusic, kNoEntity);
    }
    void timer(World& world, Entity& self, int token, EntityId) override {
        if (token == kMusic) return world.emit(Type::ScriptCall, self.id, world.player(), "music_level_1");
        if (token < 0) return;
        const size_t i = size_t(token) % kActs, round = size_t(token) / kActs % kRounds, f = size_t(token) / kActs / kRounds;
        if (f < functions().size() && round < functions()[f].second.size() && i < functions()[f].second[round].size()) perform(world, functions()[f].second[round][i]);
    }
    void state(StateIo& io) override {
        uint32_t n = uint32_t(calls_.size());
        io.io(n);
        if (io.reading() && n > 1000) return io.fail();
        calls_.resize(n);
        for (int& c : calls_) {
            io.io(c);
            if (c < 0) return io.fail();
        }
    }

private:
    static constexpr size_t kActs = 256, kRounds = 16;
    static constexpr int kMusic = 1 << 28;
    std::vector<int> calls_;  // of each function
};

class CaveScript : public EntityLogic {
public:
    explicit CaveScript(std::string name) : name_(std::move(name)) {}
    void called(World& world, Entity&, EntityId) override {
        if (const auto [m, e] = holder<CaveMain>(world, kCave); m) m->play(world, *e, functionAt(name_));
    }

private:
    std::string name_;
};

// Something brought in one after the other.
Acts oneByOne(double at, std::initializer_list<std::pair<const char*, double>> all) {
    Acts out;
    for (const auto& [name, wait] : all) out.push_back({at += wait, Act::Fire, name});
    return out;
}
Acts operator+(Acts a, const Acts& b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
}
Acts removal(std::initializer_list<const char*> names) {
    Acts out;
    for (const char* n : names) out.push_back({0, Act::Remove, n});
    return out;
}
// "name1", "name2" ... for `first` to `last`.
Acts numbered(Act::What what, const std::string& name, int first, int last) {
    Acts out;
    for (int i = first; i <= last; ++i) out.push_back({0, what, name + std::to_string(i)});
    return out;
}
// A leaf is thrown open and swings back a little.
Acts thrownOpen(double at, const char* door, const char* blocker, const char* sound) {
    return {{at, Act::Times, door, {}, 0.22f, 0.2f, 0}, {at, Act::Turn, door, {}, 0, -175, 0}, {at + 0.22 + kSettle, Act::Times, door, {}, 1, 0.1f, 0.9f},
            {at + 0.22 + kSettle, Act::Turn, door, {}, 0, 20, 0}, {at + 0.22 + kSettle, Act::Remove, blocker}, {at, Act::Fire, sound}};
}
// A gate falls to `to`, or by `fall`, and jumps up again by `back`.
Acts bounce(double at, const char* gate, float seconds, const char* to, float fall, float back) {
    return {{at, Act::Times, gate, {}, seconds, seconds, 0}, to ? Act{at, Act::MoveTo, gate, to} : Act{at, Act::Rise, gate, {}, fall},
            {at + seconds + kSettle, Act::Times, gate, {}, 1, 0, 1}, {at + seconds + kSettle, Act::Rise, gate, {}, back}};
}

// ---- Arenas: while the player fights in one, somebody new comes when too few are left, from where he looks.

struct Arena {
    int number;
    size_t alive;  // so many at a time
    int total;
    int uses;      // of each door
    std::vector<const char*> giants;  // count as well while they are there
    std::array<std::vector<std::string>, 6> doors;  // by where he looks; "a 1" is encounter_N_a_spawn_1
};
const std::vector<Arena>& arenas() {
    static const std::vector<Arena> all = {
        {2, 2, 12, 1, {},
         {{{"floorroundpanelup0 1", "game_enc2_11", "jumprailout256blandroll 1", "floorroundpanelup0 5", "climbledge128 4", "climbledge128 2", "climbledge128 1", "jumprailout256b 1", "crawlbuilding 1"},
           {"climbledge128 4", "climbledge128 2", "climbledge128 1", "floorroundpanelup0 1", "game_enc2_11", "jumprailout256blandroll 1", "floorroundpanelup0 5"},
           {},
           {},
           {},
           {"crawlbuilding 1", "jumprailout256b 1", "floorroundpanelup0 1", "game_enc2_11", "jumprailout256blandroll 1", "floorroundpanelup0 5"}}}},
        {3, 3, 19, 2, {},
         {{{"crawlbuilding 2", "wallentrance 1", "wallentrance 2", "jumprailout256b 4", "game_mu_sp1_5", "game_mu_sp1_7", "game_mu_sp1_8", "game_mu_sp1_12", "crawlbuilding 1", "jumprailout256blandroll 2"},
           {"jumprailout256b 7", "crawl_under_barricade 1", "crawlbuilding 12", "jumprailout256blandroll 2", "crawlbuilding 1", "crawlbuilding 2", "jumprailout256b 4", "wallentrance 2"},
           {"floorroundpanelup0 9", "floorroundpanelup0 10", "game_mu_sp3_3", "floorroundpanelup0 8", "game_mu_sp3_5"},
           {"game_mu_sp4_1", "game_mu_sp4_2", "crawlbuilding 11", "game_mu_sp4_5", "game_mu_sp4_6", "game_mu_sp4_8", "game_mu_sp4_9", "game_mu_sp4_10", "game_mu_sp4_11", "crawlbuilding 9", "jumprailout256b 2"},
           {"jumprailout256b 2", "crawlbuilding 9", "jumprailout256blandroll 1", "jumprailout256b 1", "crawlbuilding 5", "crawlbuilding 4"},
           {"crawlbuilding 3", "crawlbuilding 5", "jumprailout256b 5", "jumprailout256b 1", "crawlbuilding 4", "jumprailout256b 2", "crawlbuilding 9", "jumprailout256blandroll 1"}}}},
        {4, 3, 15, 2, {"game_ai_mutants_large_tentacle_3", "game_ai_mutants_large_tentacle_4"},
         {{{"crawlbuilding 1", "aware 1", "aware 2", "crawlbuilding 7", "floorroundpanelup0 4", "jumprailout256blandroll 1", "floorroundpanelup0 3", "floorroundpanelup0 1", "crawlbuilding 8", "crawlbuilding 2"},
           {"floorroundpanelup0 1", "crawlbuilding 8", "crawlbuilding 2", "landoutheavy_d 1", "ventcrawlout 3", "crawlbuilding 3", "floorroundpanelup0 2", "crawlbuilding 9", "wallentrance 1"},
           {"crawlbuilding 3", "floorroundpanelup0 2", "crawlbuilding 9", "wallentrance 1", "ventcrawlout 4", "floorroundpanelup0 1", "crawlbuilding 8", "crawlbuilding 2", "landoutheavy_d 1"},
           {"floorroundpanelup0 4", "jumprailout256blandroll 1", "floorroundpanelup0 3", "wallentrance 2", "crawl_under_barricade 1", "ventcrawlout 1", "crawlbuilding 5", "floorroundpanelup0 5", "pipeexit64 1", "pipeexit0 1"},
           {"crawlbuilding 5", "floorroundpanelup0 5", "pipeexit64 1", "pipeexit0 1", "ventcrawlout 2", "floorroundpanelup0 4", "jumprailout256blandroll 1", "floorroundpanelup0 3", "wallentrance 2"},
           {"floorroundpanelup0 6", "crawlbuilding 6", "crawlbuilding 4", "floorroundpanelup0 7", "crawlbuilding 3", "floorroundpanelup0 2", "crawlbuilding 9", "crawlbuilding 5", "floorroundpanelup0 5", "pipeexit64 1"}}}},
    };
    return all;
}

class ArenaScript : public EntityLogic {
public:
    enum Call : uint8_t { kLook, kStart, kDeath, kStop };
    // `way`: 1 to 6.
    ArenaScript(size_t arena, Call call, int way = 0) : arena_(arena), call_(call), way_(way), name_("arena " + std::to_string(arena)) {}
    const std::string& name() const { return name_; }

    void called(World& world, Entity&, EntityId) override {
        if (const auto [s, e] = holder<ArenaScript>(world, name_); s) s->tell(world, *e, call_, way_);
    }
    static void stop(World& world, size_t arena) {
        if (const auto [s, e] = holder<ArenaScript>(world, "arena " + std::to_string(arena)); s) s->over_ = true;
    }
    void timer(World& world, Entity& self, int token, EntityId) override {
        if (token == kLast) return world.activateByName("game_enc2_9", world.player());
        if (over_) return void(running_ = false);
        const Arena& a = arenas()[arena_];
        // Whoever was called last: has he come?
        if (!door_.empty()) {
            const EntityId now = newest(world, door_);
            if (now != before_ && now != kNoEntity) there_.push_back(now), ++total_, door_.clear();
            else if (++waited_ > kPatience) door_.clear();
        }
        there_.erase(std::remove_if(there_.begin(), there_.end(), [&](EntityId id) { return !lives(world.get(id)); }), there_.end());
        // They have come for the player, and do not lose him for long.
        if (world.tick() >= callAgain_) {
            callAgain_ = world.tick() + ticksFor(kRemind);
            for (const EntityId id : there_)
                if (!world.get(id)->actor->inCombat) world.emit(Type::Signal, id, world.player(), "let go");
        }
        size_t alive = there_.size();
        for (const char* g : a.giants) alive += lives(world.find(g));
        if (door_.empty() && total_ < a.total && alive < a.alive) next(world, a);
        // The one who comes when most are through.
        if (a.number == 2 && total_ >= 9 && !last_) last_ = true, world.afterScript(self, 4, kLast, kNoEntity);
        if (total_ >= a.total && door_.empty()) return void(over_ = true);
        world.afterScript(self, kLookAgain, 0, kNoEntity);
    }
    void state(StateIo& io) override {
        io.io(running_), io.io(over_), io.io(last_), io.io(looks_), io.io(total_), io.io(waited_), io.io(door_), io.io(before_);
        uint32_t n = uint32_t(there_.size());
        io.io(n);
        if (io.reading() && (n > 64 || looks_ < 0 || looks_ > 6)) return io.fail();
        there_.resize(n);
        for (EntityId& id : there_) io.io(id);
        io.io(used_);
    }

private:
    static constexpr int kLast = 1;
    static constexpr double kLookAgain = 0.25, kRemind = 2;
    static constexpr int kPatience = 40;  // looks; then that door is given up

    static bool lives(const Entity* e) { return e && e->present() && e->actor && !e->actor->dead; }
    // The last one that a relay's spawners brought in.
    static EntityId newest(World& world, const std::string& door) {
        EntityId out = kNoEntity;
        if (const Entity* relay = world.find(door))
            for (const std::string& t : relay->targets)
                if (const Entity* s = world.find(t))
                    if (const EntityId id = lastSpawned(world, s->id); id != kNoEntity) out = out == kNoEntity ? id : std::max(out, id);
        return out;
    }
    void tell(World& world, Entity& self, Call call, int way) {
        if (call == kStop) over_ = true;
        if (over_ || call == kDeath) return;  // it counts for itself
        looks_ = way;
        if (call == kStart && !running_) running_ = true, world.afterScript(self, 0.1, 0, kNoEntity);
    }
    // The first door on that side which was used least.
    void next(World& world, const Arena& a) {
        if (looks_ < 1 || looks_ > 6) return;
        int least = a.uses;
        std::string best;
        for (const std::string& d : a.doors[size_t(looks_) - 1]) {
            const size_t space = d.find(' ');
            const std::string name = space == d.npos ? d : "encounter_" + std::to_string(a.number) + "_" + d.substr(0, space) + "_spawn_" + d.substr(space + 1);
            if (const int n = int(std::count(used_.begin(), used_.end(), name)); n < least && world.find(name)) least = n, best = name;
        }
        if (best.empty()) return;
        used_.push_back(best);
        door_ = best, before_ = newest(world, best), waited_ = 0;
        world.activateByName(best, world.player());
    }

    size_t arena_;
    Call call_;
    int way_;
    std::string name_;
    // Only of the one that holds them.
    bool running_ = false, over_ = false, last_ = false;
    int looks_ = 0, total_ = 0, waited_ = 0;
    uint64_t callAgain_ = 0;  // not saved: at once, then
    std::string door_;  // was opened, and nobody has come yet
    EntityId before_ = kNoEntity;
    std::vector<EntityId> there_;
    std::vector<std::string> used_;
};

// ---- The charges and the plunger.

// idProp_Explosive: a charge that has yet to be laid where it is shown.
class ChargeLogic : public EntityLogic {
public:
    bool laid() const { return laid_; }

    const char* prompt(World& world, const Entity& self) override { return !laid_ && has(world, self) ? "Plant the explosives" : nullptr; }
    void use(World& world, Entity& self, EntityId user) override;
    bool idle() const override { return laid_; }  // it blinks until then
    void explode(World& world, Entity& self) {
        if (!laid_ || gone_) return;
        gone_ = true;
        world.emit(Type::DoorSound, self.id, kNoEntity, self.fields.text("sndExplode"));
        world.setHidden(self.id, true);
        blast(world, self.origin, self.fields.text("explodeDamage"), world.player(), 0, self.id);
    }
    void state(StateIo& io) override { io.io(laid_), io.io(gone_); }

private:
    static bool has(World& world, const Entity& self) {
        const std::string needs = self.fields.text("requiredInvDecl");
        return needs.empty() || world.playerQuery().itemCount(needs) > 0;
    }
    bool laid_ = false, gone_ = false;
};
ChargeLogic* chargeOf(Entity* e) { return e && e->active ? dynamic_cast<ChargeLogic*>(e->logic.get()) : nullptr; }

// idProp_ExplosivePlunger: tells its activateList when all of its charges are laid. The handle is somebody else.
class PlungerLogic : public EntityLogic {
public:
    void laid(World& world, Entity& self) {
        const std::vector<std::string> all = self.fields.names("explosivePacks");
        if (told_ || all.empty()) return;
        for (const std::string& n : all)
            if (const ChargeLogic* c = chargeOf(world.find(n)); !c || !c->laid()) return;
        told_ = true;
        for (const std::string& n : self.fields.names("activateList")) world.activateByName(n, world.player());
    }
    static void explode(World& world, const Entity& self) {
        for (const std::string& n : self.fields.names("explosivePacks"))
            if (Entity* e = world.find(n))
                if (ChargeLogic* c = chargeOf(e)) c->explode(world, *e);
    }
    void state(StateIo& io) override { io.io(told_); }

private:
    bool told_ = false;
};

void ChargeLogic::use(World& world, Entity& self, EntityId user) {
    if (laid_ || !has(world, self)) return;
    laid_ = true;
    if (const std::string needs = self.fields.text("requiredInvDecl"); !needs.empty()) world.emit(Type::JobReward, self.id, user, "JOBREWARD_ITEM_REMOVE", needs, 1);
    world.emit(Type::DoorSound, self.id, user, self.fields.text("sndPreExplode"));
    std::vector<EntityId> plungers;
    for (const Entity& e : world.entities())
        if (e.active && e.className == "idProp_ExplosivePlunger") plungers.push_back(e.id);
    for (const EntityId id : plungers)
        if (Entity* e = world.get(id))
            if (auto* p = dynamic_cast<PlungerLogic*>(e->logic.get())) p->laid(world, *e);
}

const char* const kHandle = "game_func_mover_plunger_handle";

// plunger_activate: pushed before the charges are laid it only sparks.
class HandleScript : public EntityLogic {
    enum Step { kSpark, kUp, kReady, kBang, kGiants };

    const char* prompt(World&, const Entity&) override { return busy_ ? nullptr : "Push the plunger"; }
    void use(World& world, Entity& self, EntityId) override {
        if (busy_) return;
        busy_ = true;
        const auto [level, e] = holder<CaveMain>(world, kCave);
        move(world, "game_info_null_plungerdown");
        if (level && level->calls("bombs_are_planted") > 0) {
            perform(world, {0, Act::Show, "game_func_dynamic_447"});
            world.afterScript(self, 0.7 + kSettle, kBang, kNoEntity);
        } else {
            timer(world, self, kSpark, kNoEntity);
        }
    }
    void timer(World& world, Entity& self, int step, EntityId) override {
        switch (step) {
            case kSpark:
                perform(world, {0, Act::Fire, "game_func_emitter_plungersparks"});
                perform(world, {0, Act::Sound, kHandle, "object_event/spark/set1a"});
                world.afterScript(self, 0.6, kUp, kNoEntity);
                break;
            case kUp:
                move(world, "game_info_null_plungerup");
                world.afterScript(self, 0.5 + kSettle, kReady, kNoEntity);
                break;
            case kReady: busy_ = false; break;
            case kBang:
                for (const Entity& e : world.entities())
                    if (e.active && e.className == "idProp_ExplosivePlunger") {
                        PlungerLogic::explode(world, e);
                        break;
                    }
                for (const char* n : {"speaker_271", "game_triggers_trigger_44", "fx_tunnel_explode_relay", "game_triggers_hurt_7", "game_tnt_sound", "game_target_playervieweffect_relay",
                                      "game_target_relay_enc4_startmusic", "game_enc4_train_mutants", "game_func_dynamic_435", "game_func_dynamic_133", "game_func_mover_blockenc4"})
                    world.activateByName(n, world.player());
                world.afterScript(self, 1.2, kGiants, kNoEntity);
                break;
            case kGiants:
                for (const char* n : {"game_enc4_tentacle_1", "game_enc4_tentacle_2", "game_target_jobs_setstate_return"}) world.activateByName(n, world.player());
                world.remove(self.id);
                break;
        }
    }
    static void move(World& world, const char* to) {
        perform(world, {0, Act::Times, kHandle, {}, 0.5f, 0.5f, 0});
        perform(world, {0, Act::MoveTo, kHandle, to});
        perform(world, {0, Act::Sound, kHandle, "object_event/hatch/small/movement_0p5s_01"});
    }
    void state(StateIo& io) override { io.io(busy_); }
    bool busy_ = false;
};

// electric_box: struck by something electric it blows its lid off, kills who is close for a moment, and the gate beside
// it goes up. Before that it does no harm.
class FuseBoxScript : public EntityLogic {
    void spawn(World&, Entity& self) override { self.hidden = true; }
    void activate(World& world, Entity& self, EntityId) override {
        if (blown_) return;
        blown_ = true;
        world.setHidden(self.id, false);
        for (const Act& a : Acts{{0, Act::Times, "game_burrito_gate", {}, 3, 0, 0.5f}, {0, Act::MoveTo, "game_burrito_gate", "game_burrito_open_node"},
                                 {0, Act::Fire, "game_burritogate_open_sound"}, {0, Act::Sound, "game_burrito_gate", "doors/sliding/slide_3s_01"}})
            perform(world, a);
        world.afterScript(self, 0.15, 0, kNoEntity);
    }
    void timer(World& world, Entity& self, int step, EntityId) override {
        const auto named = [&](const char* field) { return self.fields.text(std::string("scriptObject.") + field); };
        if (step == 0) {
            perform(world, {0, Act::Hide, named("fd_pre_door")}), perform(world, {0, Act::Show, named("pmg_post_door")});
            if (const Entity* lid = world.find(named("pmg_post_door"))) {
                // Away from the wall.
                const Vec3 v = Vec3{-lid->axis.y.x, -lid->axis.y.y, 0} * world.random(200, 264);
                world.activateTargets(*lid, world.player());
                world.emit(Type::Signal, lid->id, self.id, "throw", std::to_string(v.x) + " " + std::to_string(v.y) + " 0");
            }
            world.afterScript(self, 1.2, 1, kNoEntity);
        } else {
            world.activateByName(named("fx_electric"), world.player());
            world.setHidden(self.id, true);
        }
    }
    void state(StateIo& io) override { io.io(blown_); }
    bool blown_ = false;
};

// ---- Who calls what.

Functions allFunctions() {
    using A = Act;
    const auto fires = [](std::initializer_list<const char*> names) {
        Acts out;
        for (const char* n : names) out.push_back({0, A::Fire, n});
        return out;
    };
    Functions f = {
        {"bombs_are_planted", {fires({"game_plunger_greenlight", "game_plunger_redlight", "game_triggers_trigger_70", "game_plunger_add_green"}) + removal({"game_plunger_add_red"})}},
        {"swingDoor_slam", {{{0, A::Times, "game_swing_door_1", {}, 0.2f, 0.2f, 0}, {0, A::Turn, "game_swing_door_1", {}, 0, 90, 0}, {0.2, A::Fire, "game_door_slam_sound"}}}},
        {"swingDoor_open_2", {thrownOpen(0, "game_swing_door_2", "game_door_trace_volume_useable_1", "game_door_open_sound_2")}},
        {"swingDoor_close", {{{0.14, A::Times, "game_swing_door_3", {}, 0.22f, 0.2f, 0}, {0.14, A::Turn, "game_swing_door_3", {}, 0, 135, 0}, {0.14, A::Show, "game_func_mover_5"}, {0.14, A::Fire, "game_door_slam_sound"}}}},
        // The first fight: shut in with those who come one by one, until the last of them opens the way.
        {"enc1_gateClose", {Acts{{0, A::Fire, "game_target_show_gate_close_mutant"}, {0.35, A::Fire, "game_enc1_gate_close_sound"}, {0.35, A::Show, "game_func_mover_gateshield"}, {1.1, A::Fire, "game_aas_obstacle_balconygate"}} +
                            bounce(0.35, "game_enc1_gate", 0.7f, "game_gate_closed_node", 0, 24) + removal({"game_volume_perception_1", "game_pc_trap_mutant_trigger", "game_pc_trap_mutant_trigger_failsafe"})}},
        {"enc1_gateOpen", {fires({"game_enc1_stairspawn_trigger", "game_enc1_stairspawn_trigger_failsafe", "game_target_relay_gate_open_mutant"}) +
                           Acts{{5.6, A::Fire, "game_enc1_gate_open_sound"}, {6.4 + kSettle, A::Remove, "game_func_mover_gateshield"}} + bounce(5.6, "game_enc1_gate", 0.8f, "game_gate_open_node", 0, -16)}},
        {"enc1_stairSpawns", {removal({"game_enc1_stairspawn_trigger_failsafe"}) + oneByOne(0, {{"game_enc1_post2_3", 0}, {"game_enc1_door_mutant", 1.5}, {"game_enc1_post2_6", 2}, {"game_enc1_post2_7", 0.5}, {"game_enc1_post2_1", 3}})}},
        {"enc1_stairSpawns_dooropen", {fires({"game_door_slam_sound_1", "game_enc1_post2_4"}) + thrownOpen(0.14, "game_swing_door_1", "game_door_trace_volume_useable_2", "game_door_open_sound")}},
        {"enc1_spawn_pacer",
         {oneByOne(0, {{"encounter_1_crawlbuilding_spawn_1", 3}, {"game_enc1_distance_mutant_9", 3}, {"game_enc1_distance_mutant_10", 8}, {"game_enc1_distance_mutant_11", 8}, {"game_enc1_distance_mutant_12", 7.5}}),
          oneByOne(0, {{"encounter_1_floorroundpanelup0_spawn_1", 1.5}, {"game_enc1_overflowmutant_2", 2.5}, {"game_enc1_overflowmutant_1", 8.5}, {"game_enc1_overflowmutant_3", 8.5}, {"game_enc1_overflowmutant_4", 8}}),
          oneByOne(1.5, {{"encounter_1_jumprailout256b_spawn_2", 0}}), oneByOne(1.5, {{"encounter_1_crawlbuilding_spawn_2", 0}}), oneByOne(1.5, {{"encounter_1_crawlbuilding_spawn_3", 0}}),
          oneByOne(1.5, {{"encounter_1_wallentrance_spawn_1", 0}, {"game_aas_obstacle_balconygate", 0}}), oneByOne(1.5, {{"encounter_1_floorroundpanelup0_spawn_3", 0}})}},
        {"subwayDoorOpen", {{{0, A::Times, "game_subway_door", {}, 3, 0, 0.5f}, {0, A::Rise, "game_subway_door", {}, 100}, {0, A::Sound, "game_subway_door", "doors/sliding/slide_3s_01"}}}},
        {"subwayDoorClose", {fires({"game_subwaygate_close_sound"}) + bounce(0, "game_subway_door", 1, nullptr, -155, 16)}},
        {"wiggle_train_1", {{{0.65, A::Times, "game_wiggle_car_1", {}, 0.2f, 0.2f, 0}, {0.65, A::Turn, "game_wiggle_car_1", {}, 0, 0, -1}, {0.85 + kSettle, A::Turn, "game_wiggle_car_1", {}, 0, 0, 1}}}},
        // The third: the giant with the bombs breaks in at its end, with company in five more waves.
        {"pre_combat_trigger", {numbered(A::Fire, "game_trig_f_", 1, 8) + numbered(A::Fire, "game_enc3_floortrig_", 1, 5)}},
        {"enc3_kill_wave_mutants", {numbered(A::Remove, "game_enc3_finale_sp", 1, 24) + removal({"game_func_mover_doorblock"})}},
        {"enc4_doors",
         {fires({"game_enc4_door_mutant_1"}) + Acts{{0, A::Times, "game_enc4_door_left", {}, 0.25f, 0.1f, 0}, {0, A::Times, "game_enc4_door_right", {}, 0.25f, 0.1f, 0}, {0.165, A::MoveTo, "game_enc4_door_left", "game_door_left_node"},
                                                   {0.165, A::MoveTo, "game_enc4_door_right", "game_door_right_node"}, {0.165, A::Fire, "game_end_door_sound"}, {0.165, A::Fire, "game_enc4_door_mutant_2"}, {1.165, A::Fire, "game_enc4_door_mutant_3"}}}},
        {"enc4_exit", {numbered(A::Remove, "game_enc4_trig_face_", 1, 6) + fires({"game_target_relay_enc4_stopmusic", "game_target_relay_enc4endtrigger"})}},
        {"enc4_pre_combat_trigger", {numbered(A::Fire, "game_enc4_trig_face_", 1, 6), {}}},
        {"failsafe_remove_12", {removal({"game_enc2_bathroom_combat_1_trigger_failsafe", "game_target_spawn_2"}) + numbered(A::Remove, "game_trig_enc2_", 1, 6) + numbered(A::Remove, "game_target_spawn_", 40, 44)}},
        {"enc3_kill_main_cue_finale", {}},
        {"ranged_rumble", {}},
    };
    // Somebody huge is about, behind the walls: a thud, dust, and then a roar.
    const auto thud = [](double at, int which, double roar) {
        const std::string n = std::to_string(which);
        return Acts{{at, A::Fire, "game_boom_ranged_" + n}, {at, A::Fire, "game_func_emitter_ranged_roar_" + std::to_string((which - 1) % 3 + 1)}, {at + roar, A::Fire, "game_roar_ranged_" + n}};
    };
    f.back().second = {thud(0, 1, 2) + thud(7, 2, 1) + thud(11, 3, 4) + thud(21, 4, 2) + thud(28, 5, 1) + thud(33, 6, 2) + thud(40, 7, 4)};
    f[f.size() - 2].second = {numbered(A::Remove, "game_trig_f_", 1, 6) + numbered(A::Remove, "game_enc3_floortrig_", 1, 5) + thud(0, 5, 1) + thud(2.5, 6, 2) +
                              Acts{{6.5, A::Fire, "game_enc3_finale_rangedmutant"}, {6.5, A::Fire, "game_door_ranged_1"}, {6.5, A::Fire, "game_target_relay_doorbust"}, {6.5, A::Remove, "game_breakdoor_rangedentrance"}} +
                              oneByOne(8.5, {{"game_enc3_finale_sp1", 0}, {"game_enc3_finale_sp2", 2}, {"game_enc3_finale_sp3", 3}, {"game_enc3_finale_sp4", 3}})};
    for (int wave = 2; wave <= 6; ++wave) {
        Acts four;
        const double at[2][4] = {{0, 2, 5, 8}, {0, 1, 3, 6}};
        for (int i = 0; i < 4; ++i) four.push_back({at[wave == 6][i], A::Fire, "game_enc3_finale_sp" + std::to_string(wave * 4 - 3 + i)});
        f.push_back({"enc3_finale_mutantpacer_" + std::to_string(wave), {four}});
    }
    // Triggers that stand further on in case the player got past the first.
    const std::pair<int, const char*> second[] = {{1, "pc_angry_subway_mutant"}, {2, "pc_running_mutants"}, {3, "pc_doorway_mutant"}, {4, "pc_door_slam"}, {5, "pc_balcony_jump_mutants"}, {7, "pc_bathroom_run_in_mutant"},
                                                  {8, "pc_bathroom_wall_mutant"}, {9, "pc_bathroom_floor_mutant"}, {10, "pc_bathroom_run_in_mutant"}, {13, "enc2_bathroom_combat_3"}, {14, "enc3_combat_beginning"}};
    for (const auto& [n, name] : second) f.push_back({"failsafe_remove_" + std::to_string(n), {{{0, A::Remove, "game_" + std::string(name) + "_trigger_failsafe"}}}});
    return f;
}
const Functions& functions() {
    static const Functions all = allFunctions();
    return all;
}

// Ends an arena besides.
class EndingScript : public CaveScript {
public:
    EndingScript(size_t arena, std::string name) : CaveScript(std::move(name)), arena_(arena) {}
    void called(World& world, Entity& self, EntityId by) override {
        ArenaScript::stop(world, arena_);
        CaveScript::called(world, self, by);
    }

private:
    size_t arena_;
};

// set_music_level_1 to 3. Whoever plays the music goes by the calls of functions of this name, see the power plant.
class MusicScript : public EntityLogic {
public:
    explicit MusicScript(int level) : level_(level) {}
    void called(World& world, Entity& self, EntityId) override { world.emit(Type::ScriptCall, self.id, world.player(), "music_level_" + std::to_string(level_)); }

private:
    int level_;
};

}  // namespace

void registerMutantCaveClasses(World& world) {
    world.registerClass("idProp_Explosive", [] { return std::make_unique<ChargeLogic>(); });
    world.registerClass("idProp_ExplosivePlunger", [] { return std::make_unique<PlungerLogic>(); });
    world.registerScript("plunger_activate", [] { return std::make_unique<HandleScript>(); }, kCave);
    world.registerScript("electric_box", [] { return std::make_unique<FuseBoxScript>(); }, kCave);
    world.registerScript("main", [] { return std::make_unique<CaveMain>(); }, kCave);
    for (const auto& one : functions())
        world.registerScript(one.first, [name = one.first]() -> std::unique_ptr<EntityLogic> {
            if (name == "failsafe_remove_12") return std::make_unique<EndingScript>(0, name);
            if (name == "enc3_kill_main_cue_finale") return std::make_unique<EndingScript>(1, name);
            return std::make_unique<CaveScript>(name);
        }, kCave);
    for (int level = 1; level <= 3; ++level) world.registerScript("set_music_level_" + std::to_string(level), [=] { return std::make_unique<MusicScript>(level); }, kCave);
    for (size_t a = 0; a < arenas().size(); ++a) {
        const std::string base = "enc" + std::to_string(arenas()[a].number) + "_mutant_";
        const auto add = [&](const std::string& what, ArenaScript::Call call, int way) { world.registerScript(base + what, [=] { return std::make_unique<ArenaScript>(a, call, way); }, kCave); };
        add("active", ArenaScript::kDeath, 0);
        for (int way = 1; way <= 6; ++way) add("trigger_" + std::to_string(way), ArenaScript::kLook, way), add("spawn_" + std::to_string(way), ArenaScript::kStart, way);
    }
}

}  // namespace rage::game
