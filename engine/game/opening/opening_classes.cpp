#include "engine/game/opening/opening_classes.h"

#include "engine/game/story/story.h"
#include "engine/game/world/entities_rcbase.h"
#include "engine/game/world/script_acts.h"

namespace rage::game {
namespace {

using Type = Event::Type;

// idTarget_ShowGui: passes on which screen; whoever shows it fires the targets when it is over.
class ScreenLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        const std::string which = self.fields.text("specialCase");
        // One that only explains something, before the first game of cards in Subway Town. Nobody shows it, and the game waits for its end.
        if (which.empty()) return world.activateTargets(self, activator);
        world.emit(Type::Signal, self.id, activator, "show gui", which);
    }
};

// idTarget_HideShowHands.
class HandsLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        world.emit(Type::Signal, self.id, activator, "hands", {}, self.fields.boolean("hideHands", true) ? 0.0f : 1.0f);
    }
};

// idTarget_Damage hurts whoever set it off, or its targets.
class DamageLogic : public EntityLogic {
    void activate(World& world, Entity& self, EntityId activator) override {
        const Field* decl = world.decls().find("damage", self.fields.text("damageDecl"));
        if (!decl) return;
        const auto hurt = [&](EntityId who) {
            const float most = float(decl->number("edit.maxDamage", decl->number("edit.minDamage")));
            world.damage(who, most * (who == world.player() ? float(decl->number("edit.playerDamageScale", 1)) : 1), self.id);
        };
        if (self.fields.boolean("damageActivator")) hurt(activator);
        for (const std::string& t : self.targets)
            if (const Entity* e = world.find(t)) hurt(e->id);
    }
};

// The vehicles of the opening set off triggers. The player rides in the one with a clip for getting in.
class VehicleLogic : public EntityLogic {
    void spawn(World& world, Entity& self) override {
        if (onlyPosted(self.layers)) self.actor = vehicleActor();
        if (!onlyInOpening(self.layers) || !self.fields.text("keys").empty() || !openingUnderWay(world.jobs(), world.map())) return;
        Actor a = vehicleActor();
        for (const Field* seat : self.fields.list("seatInfo"))
            if (seat->find("enterAnim")) a.kind = ActorKind::PlayerVehicle;
        self.actor = a;
    }
};

class NothingLogic : public EntityLogic {};

const char* const kArk = "speaker_arkvoice";

}  // namespace

AnimatedDoorLogic* animatedDoorOf(Entity* e) { return e && e->active ? dynamic_cast<AnimatedDoorLogic*>(e->logic.get()) : nullptr; }

void AnimatedDoorLogic::spawn(World&, Entity& self) { locked_ = self.fields.boolean("locked"); }

void AnimatedDoorLogic::activate(World& world, Entity& self, EntityId activator) {
    if (open_) return;
    locked_ = false;
    use(world, self, activator);
}

void AnimatedDoorLogic::use(World& world, Entity& self, EntityId user) {
    if (locked_ || open_) return;
    open_ = true, since_ = world.tick();
    glare(world, self, true);
    world.after(self, kPassable, 0, user);
    if (self.fields.boolean("triggerTargetsOnOpen")) world.activateTargets(self, user);
}

void AnimatedDoorLogic::glare(World& world, const Entity& self, bool on) {
    for (const Entity& e : world.entities())
        if (e.className == "idDynamicEntity" && e.active && lengthSq(e.origin - self.origin) < 60 * 60 && lowerName(e.fields.text("renderModelInfo.model")).find("sprites/portalpoly") != std::string::npos)
            world.setHidden(e.id, !on);
}

const char* AnimatedDoorLogic::prompt(World&, const Entity&) { return open_ || missing_ ? nullptr : locked_ ? "Locked" : "Open"; }

bool openingUnderWay(const JobLog& jobs, const std::string& map) {
    return sameName(map, Story::kFirstMap) && jobs.state("jobs/support/support_game_start") == JobState::Completed &&
           jobs.state("jobs/wasteland1/hagar/hidden/talk_to_dan_1") == JobState::None;
}

bool onlyPosted(const std::vector<std::string>& layers) { return layers.size() == 1 && lowerName(layers[0]).compare(0, 9, "lay/post/") == 0; }

Actor vehicleActor() {
    Actor a;
    a.kind = ActorKind::OtherVehicle;
    a.box = {{-60, -45, 0}, {60, 45, 70}};
    a.health = a.maxHealth = 1e6f;
    return a;
}

bool onlyInOpening(const std::vector<std::string>& layers) { return layers.size() == 1 && sameName(layers[0], "lay/job/wl1/intro"); }

void registerOpeningClasses(World& world) {
    const auto add = [&](const char* name, auto* kind) {
        using Logic = std::remove_pointer_t<decltype(kind)>;
        world.registerClass(name, [] { return std::make_unique<Logic>(); });
    };
    // Other maps have doors that shut again, turn on joints and are run by scripts.
    world.registerClass("idDoor_Animated", [&world]() -> std::unique_ptr<EntityLogic> {
        if (sameName(world.map(), Story::kFirstMap)) return std::make_unique<AnimatedDoorLogic>();
        return std::make_unique<JointDoorLogic>();
    });
    add("idTarget_ShowGui", static_cast<ScreenLogic*>(nullptr));
    add("idTarget_HideShowHands", static_cast<HandsLogic*>(nullptr));
    add("idTarget_Damage", static_cast<DamageLogic*>(nullptr));
    add("idVehicle_Car", static_cast<VehicleLogic*>(nullptr));
    // The orders of the driver say when somebody may get in; the boxes only matter to look at.
    for (const char* name : {"idTarget_ChangeSeatInfo", "idSoundDoor", "idLoot_Blocker"}) add(name, static_cast<NothingLogic*>(nullptr));

    const auto sequence = [&](const char* name, Acts acts) {
        world.registerScript(name, [acts = std::move(acts)] { return std::make_unique<SequenceLogic>(acts); });
    };
    const std::string line = "wasteland1/ark/line_";
    // The player wakes up; the picture stands still until the tube opens.
    sequence("cyro_tank_exit", {{0, Act::Fire, "target_relay_start_cyro_gui"},
                                {0, Act::Lock, "door_arkdoor_intro"},
                                {4, Act::Line, kArk, line + "02"},
                                {7, Act::Line, kArk, line + "05"},
                                {10, Act::Line, kArk, line + "11_a"},
                                {13, Act::Line, kArk, line + "13"},
                                {16, Act::Line, kArk, line + "14"},
                                {19.5f, Act::Line, kArk, line + "20"},
                                {22.1f, Act::Fire, "target_relay_start_ark_gui"},
                                {22.8f, Act::Line, kArk, line + "39"},
                                {25.3f, Act::Fire, "func_sound_door_cryochamber_01"},
                                {25.3f, Act::Fire, "target_relay_cryo_tube_exit"},
                                {27.3f, Act::Line, kArk, line + "40"},
                                {31.3f, Act::Line, kArk, line + "56"},
                                {32.3f, Act::Fire, "target_showgui_invertquestion"}});
    sequence("after_invert_question", {{0, Act::Line, kArk, line + "38"},
                                       {4, Act::Sound, kArk, "cinematics/wasteland1/intro/gui/cin_cpu_online"},
                                       {4, Act::Line, kArk, line + "17"},
                                       {7, Act::Line, kArk, line + "45"},
                                       {10, Act::Line, kArk, line + "47"},
                                       {13, Act::Line, kArk, line + "55"},
                                       {16, Act::Line, kArk, line + "49"},
                                       {19, Act::Line, kArk, line + "50"},
                                       {22, Act::Line, kArk, line + "51"},
                                       {22, Act::Fire, "fx_intro_doorsteam_relay"},
                                       {22.5f, Act::Unlock, "door_arkdoor_intro"},
                                       {22.5f, Act::Fire, "speaker_ark_door_unlock"},
                                       {27.5f, Act::Line, kArk, line + "64"},
                                       {32.5f, Act::Line, kArk, "cinematics/opening/president/awakening_01"},
                                       {59.5f, Act::Line, kArk, line + "66"}});
    // Its music is played by the part for films.
    sequence("sound_cine_dansride_arkdoor", {{0, Act::Sound, "speaker_ark_door", "doors/ark/door_open"},
                                             {0, Act::Remove, kArk},
                                             {0, Act::Remove, "speaker_5"},
                                             {0, Act::Remove, "speaker_6"},
                                             {0, Act::Remove, "speaker_44"},
                                             {0, Act::Remove, "speaker_261"},
                                             {0, Act::Remove, "speaker_ark_rumbles"},
                                             {5, Act::Sound, "speaker_ark_door", "doors/ark/door_close"}});
}

}  // namespace rage::game
