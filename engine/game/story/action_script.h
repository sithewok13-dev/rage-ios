// Scenes that settlers act out step by step: walk there, say this, wait, open the gate. The level holds them as
// idTarget_ActionScript entities, whose targets are the actors, or the spawners that brought them.
//
// The World keeps where each scene is, so that it is saved with the level. Who moves the actors is the stage: People,
// for settlers, which passes enemies on to play/order_part.cpp. Actors that nobody moves only wait and trigger, so
// that the level goes on.
//
// Enemies also come with a list of the same steps of their own (aiEditable.spawnSettings.actionScript), and the scripts
// of the levels give single ones.
#pragma once
#include <string>
#include <vector>

#include "engine/game/world/world.h"

namespace rage::game {

struct SceneStep {
    enum class Kind : uint8_t {
        Skip,          // of no use here, or not known
        Wait,          // seconds; less than 0: until another scene comes for him
        Trigger,       // text: an entity
        Say,           // text: voiceover decl; flag: the next step waits for the end
        SayNear,       // the same, always to the end, and only once `entity` is within distance
        Quiet,
        Focus,         // looks at entity, with the body too if flag; an empty one: at nothing in particular
        Loop,          // text: node of the web; seconds > 0: goes on that long
        Play,          // text: node, once; flag: to its end
        Pose,          // goes to node text, by way of `via` if there is one, and stays; flag: arrived
        TurnTo,        // entity, or `at` if spot; number: degrees further round to the left than that
        MoveTo,        // entity; distance: how close; number: 1 to look where it looks, 2 to be put there if need be
        Near,          // until entity is within distance, or in that volume
        Idle,          // back to what he does by himself, for that long
        Stand, Sit,    // number: which idle pose that is from now on
        Place,         // text: group of the action node that is his from now on
        Heed,          // flag: greets the player again; or not any more
        Look,          // flag: may turn the head
        Talk,          // as if the player had spoken to him
        // For enemies.
        Abort,         // flag: a fight may end the scene
        Gait,          // number: 1 walks, 2 runs, 3 sprints
        Ready,         // number: 0 at ease, otherwise with the weapon up
        Know,          // knows where the player is; entity: somebody else, empty for the player
        Harm,          // flag: can be hurt again; or not any more
        Fire,          // flag: pulls the trigger; or lets go
        Arms,          // flag: has the weapon he carries again; or not any more
        Ignore,        // known, and of no use here
    };
    Kind kind = Kind::Skip;
    std::string name;  // of the game's event, for the log
    std::string text, via, entity;
    std::string speaker;  // Say: "#str_...", who that is; mostly empty
    float seconds = 0, distance = 0;
    int number = 0;
    bool flag = false;
    bool spot = false;  // MoveTo, TurnTo: to `at` instead of an entity
    Vec3 at, face;     // face: which way he looks there; nothing: as he came
};
// The steps of an idTarget_ActionScript, from its fields. Those that are not known come as Skip.
std::vector<SceneStep> readScene(const Field& fields);
std::vector<SceneStep> readScene(const std::vector<const Field*>& events);
// Whether a step says how somebody is to do things from now on, and not what.
bool isManner(const SceneStep& step);

// One step as a script gives it: its name, and the arguments with `|` between them.
SceneStep readOrder(const std::string& name, const std::string& arguments);

class SceneStage {
public:
    virtual ~SceneStage() = default;
    virtual bool moves(EntityId actor) const = 0;  // whether he is one of his
    // Called every step until it is true: then the scene goes on. `seconds`: since it began; 0 the first time.
    virtual bool act(World& world, EntityId actor, const SceneStep& step, float seconds) = 0;
    virtual void waits(World&, EntityId, const SceneStep&) {}  // every step of a Wait
};

// What two or more say to each other in passing (an aiInteraction decl, which an idAIInteraction names): for each of
// them, by his place among its targets, what he does. One who begins later waits first.
struct TalkPart {
    int actor = 0;
    std::vector<SceneStep> steps;
};
std::vector<TalkPart> readTalk(const Field& decl);

// Goes on in a list of steps as far as possible for now. True at its end. Without a stage he only waits and triggers.
bool playScene(World& world, const std::vector<SceneStep>& steps, uint32_t& step, uint32_t& ticks, const Entity& actor, SceneStage* stage);

class SceneLogic : public EntityLogic {
public:
    // `together`: several, each with steps of his own, as an idAIInteraction has them.
    explicit SceneLogic(bool together = false) : together_(together) {}
    void spawn(World& world, Entity& self) override;
    void activate(World& world, Entity& self, EntityId activator) override;
    void tick(World& world, Entity& self) override;
    void state(StateIo& io) override;
    void resumed(World& world, Entity& self) override;

    // With a stage somebody has to call this every step; without one the entity does it.
    void perform(World& world, Entity& self, SceneStage* stage);
    // After loading: tells them again how they are to do things, which the steps before the one they are at said.
    void remind(World& world, SceneStage& stage) const;
    void setStaged() { staged_ = true; }
    bool running() const { return !runs_.empty(); }
    bool has(const std::string& actor) const;
    std::vector<std::string> actors() const;  // who is in it now
    // Whether it does more than hold him where he is.
    bool busy(const std::string& actor) const;
    void drop(const std::string& actor);  // another scene takes him
    std::vector<std::string> waiting() const;  // those who go on once the player comes near

private:
    struct Run {
        std::string actor;
        uint32_t step = 0, ticks = 0;  // since the step began
        uint32_t part = 0;             // whose steps
    };
    const std::vector<SceneStep>& stepsOf(const Run& r) const;
    std::vector<TalkPart> parts_;  // a scene has one, for all of its actors
    std::vector<Run> runs_;
    bool staged_ = false;
    const bool together_;
};
bool isScene(const Entity& e);  // by its class
// Null unless it is a scene that is in the level.
SceneLogic* sceneOf(Entity* e);

// The classes that take part in scenes. Call it for a new World before its load().
void registerSceneClasses(World& world);

}  // namespace rage::game
