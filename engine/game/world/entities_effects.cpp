// Classes that are there for looks and for the player's comfort: emitters, effects, names of areas, turning props, things
// to use on walls, and what a level tells or takes from the player. What needs the host comes as Event::Type::Signal:
//   "effect on", "effect off"   an emitter begins or ends; text2 = particle system
//   "effect"                    it goes off once; text2 = particle system or fx
//   "whiplash"                  a jolt for the player, if he is near enough; see its fields
//   "area"                      the player comes to a place; text2 = the string that names it
//   "voice"                     somebody says a line that is heard everywhere; text2 = voiceover decl
//   "equip"                     the player takes a weapon in his hands; text2 = weapon
//   "vehicle"                   the player's vehicle is put where the entity is; text2 = its key
#include "engine/game/world/entities.h"
#include "engine/game/world/entities_common2.h"

#include <algorithm>

namespace rage::game {
namespace {

using Type = Event::Type;

void signal(World& world, const Entity& self, const char* what, std::string text, EntityId other = kNoEntity) {
    if (!text.empty()) world.emit(Type::Signal, self.id, other, what, std::move(text));
}

// idParticleEmitter, idEntityFx. With cycleTrigger each activation lets it go off again; else it switches it on or off.
// Its targets follow after the same delay: chains of explosions are made this way.
class EffectLogic : public EntityLogic {
public:
    // milliseconds: of the delay, else seconds.
    EffectLogic(const char* effect, const char* delay, double unit) : effect_(effect), delay_(delay), unit_(unit) {}

private:
    void spawn(World&, Entity& self) override {
        const Field& f = self.fields;
        cycles_ = f.boolean("cycleTrigger");
        // What is hidden counts as off, whatever else it says: of three flames that one trigger lights two are marked so.
        on_ = !cycles_ && !f.boolean("startOff") && !self.hidden;
        wait_ = clampf(float(f.number(delay_) * unit_), 0, 600);
    }
    void activate(World& world, Entity& self, EntityId activator) override {
        if (waiting_) return;
        if (wait_ <= 0) return go(world, self, activator);
        waiting_ = true;
        world.after(self, wait_, 0, activator);
    }
    void timer(World& world, Entity& self, int, EntityId activator) override {
        waiting_ = false;
        go(world, self, activator);
    }
    void go(World& world, Entity& self, EntityId activator) {
        if (!cycles_) on_ = !on_;
        // The levels hide some of those that wait to be set off, and nothing else ever shows them.
        if (self.hidden && (cycles_ || on_)) world.setHidden(self.id, false);
        signal(world, self, cycles_ ? "effect" : on_ ? "effect on" : "effect off", self.fields.text(effect_));
        world.activateTargets(self, activator);
    }
    void state(StateIo& io) override { io.io(on_), io.io(waiting_); }

    const char *effect_, *delay_;
    double unit_;
    float wait_ = 0;
    bool cycles_ = false, on_ = false, waiting_ = false;
};

// idDynamicEntity. Guess, from the parts of a tower that a chain of explosions reaches one after the other:
// activating it takes it away, or brings it back.
class DynamicLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override { world.setHidden(self.id, !self.hidden); }
};

// Of idLensFlare and idLight: activating switches it.
class FlareLogic : public DynamicLogic {
    void spawn(World& world, Entity& self) override {
        if (self.fields.boolean("startOff")) world.setHidden(self.id, true);
    }
};

// idFuncRotate turns for ever; activating stops it and lets it go on. All of them that turn about another axis say that
// they do not pitch, so that is what one does by itself. How fast is a guess.
class RotateLogic : public EntityLogic {
    void spawn(World& world, Entity& self) override {
        const Field& f = self.fields;
        speed_ = {float(f.number("rotateSpeed.pitch", 90)), float(f.number("rotateSpeed.yaw")), float(f.number("rotateSpeed.roll"))};
        if (!isFinite(speed_)) speed_ = {};
        world.think(self, true);
    }
    void activate(World&, Entity&, EntityId) override { on_ = !on_; }
    void tick(World& world, Entity& self) override {
        if (!on_ || !self.present()) return;
        const float t = 1.0f / kTicksPerSecond;
        Axis a = self.axis * Axis::fromAngles(speed_.x * t, speed_.y * t, speed_.z * t);
        a.x = normalize(a.x), a.y = normalize(a.y - a.x * dot(a.x, a.y)), a.z = cross(a.x, a.y);
        world.setTransform(self.id, self.origin, a);
    }
    void state(StateIo& io) override { io.io(on_); }
    Vec3 speed_;
    bool on_ = true;
};

// idFuncSwing hangs and sways, by so many degrees to each side. Guesses: the speed is an angle per second, one turn being
// there and back; the three do not keep time with each other, and several side by side do not either.
class SwingLogic : public EntityLogic {
    void spawn(World& world, Entity& self) override {
        const Field& f = self.fields;
        rest_ = self.axis;
        wide_ = {float(f.number("swingExtents.pitch")), float(f.number("swingExtents.yaw")), float(f.number("swingExtents.roll"))};
        speed_ = float(f.number("swingSpeed", 1));
        if (isFinite(wide_) && std::isfinite(speed_)) world.think(self, true);
    }
    void tick(World& world, Entity& self) override {
        if (!self.present()) return;
        const float t = float(std::fmod(world.seconds() * double(speed_), 2000 * double(kPi))) + float(self.id % 16);
        world.setTransform(self.id, self.origin, rest_ * Axis::fromAngles(wide_.x * std::sin(t), wide_.y * std::sin(t * 0.71f), wide_.z * std::sin(t * 0.87f + 1)));
    }
    Axis rest_;
    Vec3 wide_;
    float speed_ = 1;
};

// idTarget_EnableTarget, idTarget_MakeActivatable. The first has only triggers that start with flags.isActivatable off,
// so both must mean the same.
class ActivatableLogic : public EntityLogic {
public:
    explicit ActivatableLogic(const char* field) : field_(field) {}

private:
    void activate(World& world, Entity& self, EntityId) override {
        for (const std::string& t : self.targets)
            if (Entity* e = world.find(t)) e->activatable = self.fields.boolean(field_, true);
    }
    const char* field_;
};

// idTarget_GiveSpecialEvent_Area
class AreaLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        const Field* d = world.decls().find("specialevent_area", self.fields.text("areaDecl"));
        if (d) signal(world, self, "area", d->text("edit.areaHudText"));
    }
};

// idTarget_RemoveItems. Guess: all of an item, unless it says how many.
class RemoveItemsLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        for (const Field* i : self.fields.list("itemList")) {
            const std::string item = i->text("item");
            const int n = i->child("count") ? int(clampf(float(i->number("count")), 0, 1e6f)) : world.playerQuery().itemCount(item);
            if (n > 0) world.emit(Type::JobReward, self.id, kNoEntity, "JOBREWARD_ITEM_REMOVE", item, float(n));
        }
    }
};

// idTarget_StartSoundShader
class PlaySoundLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        const std::string sound = self.fields.text("soundToPlay"), voice = self.fields.text("voToPlay");
        if (!sound.empty()) world.emit(Type::DoorSound, self.id, activator, sound);
        signal(world, self, "voice", voice);
    }
};

// Tells the host the value of a field.
class TellLogic : public EntityLogic {
public:
    TellLogic(const char* what, const char* field) : what_(what), field_(field) {}

private:
    void activate(World& world, Entity& self, EntityId) override { signal(world, self, what_, lowerName(self.fields.text(field_))); }
    const char *what_, *field_;
};

// idTarget_AssignVehicle: the vehicle of a key becomes the player's and stands where the target is.
class AssignVehicleLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId) override {
        for (const std::string& t : self.targets)
            if (const Entity* e = world.find(t)) return signal(world, *e, "vehicle", lowerName(self.fields.text("keyDecl")), self.id);
    }
};

// idTarget_ApplyExplosionImpulse. Only the harm it does, to people and to what breaks; nothing is thrown about.
class BlastLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        const float radius = float(self.fields.number("radius.value"));
        if (radius > 0) blast(world, self.origin, self.fields.text("damageDecl"), activator, radius);
    }
};

// idDoor_Blocker: a sheet in front of a door that does not open. Some do something when they are used.
class BlockerLogic : public EntityLogic {
    // One that takes away what it is put around has done its work when that is gone.
    static bool usable(World& world, const Entity& self) {
        if (!self.fields.boolean("isActuallyUseable")) return false;
        bool takes = false;
        for (const std::string& target : self.targets) {
            const Entity* const remover = world.find(target);
            if (!remover || remover->className != "idTarget_Remove") continue;
            for (const std::string& name : remover->targets) {
                if (world.find(name)) return true;
                takes = true;
            }
        }
        return !takes;
    }
    const char* prompt(World& world, const Entity& self) override { return usable(world, self) ? "Use" : nullptr; }
    void use(World& world, Entity& self, EntityId user) override {
        if (!usable(world, self)) return;
        if (const std::string s = self.fields.text("useSound"); !s.empty()) world.emit(Type::DoorSound, self.id, user, s);
        world.activateTargets(self, user);
    }
};

class WhiplashLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override { signal(world, self, "whiplash", "hit", activator); }
};

// What is on the player's glasses while he is in there. The host asks where that is.
class ViewVolumeLogic : public EntityLogic {
    void spawn(World& world, Entity& self) override { world.useClip(self); }
};

// Known, but nothing comes of it here. Some pass on what set them off, as if whatever they show were over.
class PassLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override { world.activateTargets(self, activator); }
};
class NothingLogic : public EntityLogic {};

template <class T, class... Args>
World::Factory make(Args... args) {
    return [=] { return std::make_unique<T>(args...); };
}

}  // namespace

void registerEffectClasses(World& w) {
    w.registerClass("idParticleEmitter", make<EffectLogic>("particleSystem", "startDelay", 0.001));
    w.registerClass("idEntityFx", make<EffectLogic>("fxEffect", "actionDelay", 1.0));
    w.registerClass("idTarget_PlayerWhiplash", make<WhiplashLogic>());
    w.registerClass("idVolume_PlayerViewEffect", make<ViewVolumeLogic>());
    w.registerClass("idFuncSwing", make<SwingLogic>());
    w.registerClass("idLensFlare", make<FlareLogic>());
    w.registerClass("idLight", make<FlareLogic>());
    w.registerClass("idDynamicEntity", make<DynamicLogic>());
    w.registerClass("idFuncRotate", make<RotateLogic>());
    w.registerClass("idTarget_EnableTarget", make<ActivatableLogic>("enableFlag"));
    w.registerClass("idTarget_MakeActivatable", make<ActivatableLogic>("makeActivatable"));
    w.registerClass("idTarget_GiveSpecialEvent_Area", make<AreaLogic>());
    w.registerClass("idTarget_RemoveItems", make<RemoveItemsLogic>());
    w.registerClass("idTarget_StartSoundShader", make<PlaySoundLogic>());
    w.registerClass("idTarget_EquipItem", make<TellLogic>("equip", "itemToEquip"));
    w.registerClass("idTarget_AssignVehicle", make<AssignVehicleLogic>());
    w.registerClass("idTarget_ApplyExplosionImpulse", make<BlastLogic>());
    w.registerClass("idDoor_Blocker", make<BlockerLogic>());
    // Pages about the buttons of the original.
    w.registerClass("idTarget_TutorialGui", make<PassLogic>());
    // Upgrades of vehicles, records, debugging; and things that only have to be there for others to find.
    for (const char* name : {"idTarget_UpdateVehicleKey", "idTarget_Achievement", "idTarget_Cvar", "idTarget_CollisionDamage", "idTarget_DemoMapLoad", "idInfo", "idInfoGarageBay", "idProp_VehicleJump"})
        w.registerClass(name, make<NothingLogic>());
}

}  // namespace rage::game
