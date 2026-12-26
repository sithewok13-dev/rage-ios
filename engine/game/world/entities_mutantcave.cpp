// The mutant cave. The level's own script runs its gates and fights; here is what that leaves to the engine: four charges
// to lay and the plunger that sets them off. The fuse box and the music are here for as long as the script's own way with
// them does not do.
#include <cstdio>

#include "engine/game/world/entities.h"
#include "engine/game/world/entities_common2.h"

namespace rage::game {
namespace {

using Type = Event::Type;

const char* const kCave = "mutantcave";
// Appears when the handle of the plunger goes down for good, so that nobody can push it again.
const char* const kPushed = "game_func_dynamic_447";
constexpr double kHandleSeconds = 0.7;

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
        world.after(self, kLook, kWatch, kNoEntity);
        for (const std::string& n : self.fields.names("activateList")) world.activateByName(n, world.player());
    }
    void timer(World& world, Entity& self, int what, EntityId) override {
        if (what == kWatch) {
            const Entity* pushed = world.find(kPushed);
            if (pushed && pushed->present()) world.after(self, kHandleSeconds, kBang, kNoEntity);
            else if (pushed) world.after(self, kLook, kWatch, kNoEntity);
            return;
        }
        for (const std::string& n : self.fields.names("explosivePacks"))
            if (Entity* e = world.find(n))
                if (ChargeLogic* c = chargeOf(e)) c->explode(world, *e);
    }
    void state(StateIo& io) override { io.io(told_); }

private:
    enum { kWatch, kBang };
    static constexpr double kLook = 0.05;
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

// ---- The fuse box and the music.

// electric_box: struck by something electric it blows its lid off, kills who is close for a moment, and the gate beside
// it goes up. Before that it does no harm.
class FuseBoxScript : public EntityLogic {
    void spawn(World&, Entity& self) override { self.hidden = true; }
    void activate(World& world, Entity& self, EntityId) override {
        if (blown_) return;
        blown_ = true;
        world.setHidden(self.id, false);
        Entity* gate = world.find("game_burrito_gate");
        if (MoverLogic* m = moverOf(gate)) {
            m->setTimes(3, 0, 0.5f);
            if (const Entity* to = world.find("game_burrito_open_node")) m->moveTo(world, *gate, to->origin);
            world.emit(Type::DoorSound, gate->id, world.player(), "doors/sliding/slide_3s_01");
        }
        world.activateByName("game_burritogate_open_sound", world.player());
        world.afterScript(self, 0.15, 0, kNoEntity);
    }
    void timer(World& world, Entity& self, int step, EntityId) override {
        const auto named = [&](const char* field) { return self.fields.text(std::string("scriptObject.") + field); };
        if (step == 0) {
            if (const Entity* lid = world.find(named("fd_pre_door"))) world.setHidden(lid->id, true);
            if (const Entity* lid = world.find(named("pmg_post_door"))) {
                // Away from the wall.
                const Vec3 v = Vec3{-lid->axis.y.x, -lid->axis.y.y, 0} * world.random(200, 264);
                char speed[64];
                std::snprintf(speed, sizeof speed, "%.1f %.1f 0", double(v.x), double(v.y));
                world.setHidden(lid->id, false);
                world.activateTargets(*lid, world.player());
                world.emit(Type::Signal, lid->id, self.id, "throw", speed);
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

// set_music_level_1 to 3, and the calmest from the start of the job. Whoever plays the music goes by the calls of
// functions of this name, see the power plant.
class MusicScript : public EntityLogic {
public:
    explicit MusicScript(int level) : level_(level) {}
    void called(World& world, Entity& self, EntityId) override { play(world, self, level_); }

protected:
    static void play(World& world, const Entity& self, int level) { world.emit(Type::ScriptCall, self.id, world.player(), "music_level_" + std::to_string(level)); }
    int level_;
};
class FirstMusic : public MusicScript {
public:
    FirstMusic() : MusicScript(1) {}
    void start(World& world, Entity& self) override {
        if (world.layerOn("lay/job/mutant/stopthem")) world.afterScript(self, 0.25, 0, kNoEntity);
    }
    void timer(World& world, Entity& self, int, EntityId) override { play(world, self, level_); }
};

}  // namespace

const Entity* nextForCharges(World& world, Vec3 from) {
    const Entity *plunger = nullptr, *place = nullptr, *more = nullptr;
    std::string needs;
    int open = 0;
    const auto nearer = [&](const Entity& e, const Entity*& best) {
        if (!best || lengthSq(e.origin - from) < lengthSq(best->origin - from)) best = &e;
    };
    for (const Entity& e : world.entities()) {
        if (!e.active || !e.present()) continue;
        if (e.className == "idProp_ExplosivePlunger") plunger = &e;
        if (e.className != "idProp_Explosive" || !e.logic || e.logic->idle()) continue;
        // From afar always the same one, so that the way there need not be looked for again and again.
        ++open;
        if (!place || lengthSq(e.origin - from) < 1000 * 1000) nearer(e, place);
        needs = e.fields.text("requiredInvDecl");
    }
    if (!plunger || !place) return plunger;
    if (needs.empty() || world.playerQuery().itemCount(needs) >= open) {
        // The fuse box opens a gate on the way there. There is another way, for whoever is past it.
        const Entity *gate = world.find("game_burrito_gate"), *up = world.find("game_burrito_open_node");
        if (gate && up && gate->active && gate->origin.z < up->origin.z - 60 && (length(gate->origin - from) < 2000 || length(place->origin - from) > 1000))
            for (const Entity& e : world.entities())
                if (e.active && e.fields.text("scriptObject.type") == "electric_box")
                    if (const Entity* lid = world.find(e.fields.text("scriptObject.trigger_take_damage"))) return lid;
        // Later the way on is blocked until the hall before it is fought out: that goes on in its middle, and ends with
        // the giant.
        const auto there = [&](const char* name) {
            const Entity* e = world.find(name);
            return e && e->active && e->present() ? e : nullptr;
        };
        if (const Entity* door = there("game_func_mover_doorblock"); door && from.z > door->origin.z - 220) {
            if (const Entity* giant = there("game_ai_mutants_large_ranged_1"); giant && !giant->hidden && giant->actor && giant->actor->health > 0) return giant;
            // Once that is due, it begins when one looks towards the way on from there.
            if (const Entity* middle = there("enc3_finale_trigger_facing"); middle && middle->logic) {
                const Aabb& b = middle->clipBounds;
                const bool in = b.valid() && from.x > b.min.x && from.x < b.max.x && from.y > b.min.y && from.y < b.max.y;
                if (middle->logic->idle() || !in) return middle;
            }
        }
        return place;
    }
    for (const Entity& e : world.entities())
        if (e.present() && sameName(e.fields.text("inventoryDecl"), needs)) nearer(e, more);
    return more ? more : place;
}

void registerMutantCaveClasses(World& world) {
    world.registerClass("idProp_Explosive", [] { return std::make_unique<ChargeLogic>(); });
    world.registerClass("idProp_ExplosivePlunger", [] { return std::make_unique<PlungerLogic>(); });
    world.registerScript("electric_box", [] { return std::make_unique<FuseBoxScript>(); }, kCave);
    world.registerScript("main", [] { return std::make_unique<FirstMusic>(); }, kCave);
    for (int level = 1; level <= 3; ++level) world.registerScript("set_music_level_" + std::to_string(level), [=] { return std::make_unique<MusicScript>(level); }, kCave);
}

}  // namespace rage::game
