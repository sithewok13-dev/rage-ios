// Scenes that settlers act out step by step: walk there, say this, wait, open the gate. The level holds them as
// idTarget_ActionScript entities, whose targets are the actors.
//
// The World keeps where each scene is, so that it is saved with the level. Who moves the actors is the stage: People,
// for settlers. Actors that nobody moves only wait and trigger, so that the level goes on.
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
        TurnTo, MoveTo,  // entity; distance: how close; number: 1 to look where it looks, 2 to be put there if need be
        Near,          // until entity is within distance, or in that volume
        Idle,          // back to what he does by himself
        Stand, Sit,    // number: which idle pose that is from now on
        Place,         // text: group of the action node that is his from now on
        Heed,          // flag: greets the player again; or not any more
        Look,          // flag: may turn the head
        Talk,          // as if the player had spoken to him
        // Of those who fight.
        GoTo,          // place `at`, facing `face`; number as for MoveTo
        Abort,         // flag: a fight may interrupt the scene from now on; or not any more
        Enemy,         // goes for entity
    };
    Kind kind = Kind::Skip;
    std::string name;  // of the game's event, for the log
    std::string text, via, entity;
    float seconds = 0, distance = 0;
    int number = 0;
    bool flag = false;
    Vec3 at, face;
};
// The steps of an idTarget_ActionScript, from its fields. Those that are not known come as Skip.
std::vector<SceneStep> readScene(const Field& fields);

class SceneStage {
public:
    virtual ~SceneStage() = default;
    virtual bool moves(EntityId actor) const = 0;  // whether he is one of his
    // Called every step until it is true: then the scene goes on. `seconds`: since it began; 0 the first time.
    virtual bool act(World& world, EntityId actor, const SceneStep& step, float seconds) = 0;
};

class SceneLogic : public EntityLogic {
public:
    void spawn(World& world, Entity& self) override;
    void activate(World& world, Entity& self, EntityId activator) override;
    void tick(World& world, Entity& self) override;
    void state(StateIo& io) override;
    void resumed(World& world, Entity& self) override;

    // With a stage somebody has to call this every step; without one the entity does it.
    void perform(World& world, Entity& self, SceneStage* stage);
    void setStaged() { staged_ = true; }
    bool running() const { return !runs_.empty(); }
    bool has(const std::string& actor) const;
    // Whether it does more than hold him where he is.
    bool busy(const std::string& actor) const;
    void drop(const std::string& actor);  // another scene takes him

private:
    struct Run {
        std::string actor;
        uint32_t step = 0, ticks = 0;  // since the step began
    };
    std::vector<SceneStep> steps_;
    std::vector<Run> runs_;
    bool staged_ = false;
};
// Null unless it is a scene that is in the level.
SceneLogic* sceneOf(Entity* e);

// The classes that take part in scenes. Call it for a new World before its load().
void registerSceneClasses(World& world);

}  // namespace rage::game
