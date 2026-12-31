// Props and people that only play clips: the cast of the cinematics, bodies, wrecks (idAnimated_AnimWeb), and the
// targets that tell them to go on to another clip. Unlike settlers they never do anything by themselves.
//
// The World's side knows names and times only, so it runs without models and is saved with the level. What is shown
// follows from it: an CastMember works out the pose for any moment.
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "engine/game/cinematic/timeline.h"
#include "engine/game/play/character_model.h"
#include "engine/game/play/part.h"
#include "engine/game/story/anim_web.h"

namespace rage::game {

// Behaviour of an idAnimated_AnimWeb. Nodes are written "web/subweb/node".
class PosedLogic : public EntityLogic {
public:
    void spawn(World& world, Entity& self) override;
    void state(StateIo& io) override;

    // On to `to`, by way of `via` if that is not empty.
    void change(World& world, const Entity& self, const std::string& via, const std::string& to);
    void pause(World& world, bool on);
    // Seconds since the last change, without pauses.
    double seconds(const World& world) const;

    std::string from, via, to;   // from: where it was then
    bool cut = true;             // it could not be seen changing
    bool over = false;           // it has arrived at `to`, and stays there. The CastMember finds out
    float fromFrame = 0;
    Vec3 baseAt;                 // moved there by earlier clips, relative to the entity
    Quat baseTurn;
    uint32_t version = 0;        // counts changes; not saved

private:
    int64_t start_ = 0, pausedAt_ = -1;
};
PosedLogic* posedOf(Entity* e);

// idAnimated_AnimWeb, the targets that work on it, idMinigameMutantController and idCinematicCamera.
void registerCinematicClasses(World& world);

// What it stands on: the clips and how they follow each other.
class CastMember {
public:
    struct Sources {
        std::function<const CharacterModel*(const std::string& def)> model;
        std::function<uint32_t(const std::string& name)> prop;  // a static mesh
        AnimSource anims;
    };
    CastMember(EntityId id, const Entity& e, DeclLibrary& decls, const Sources& sources);

    EntityId entity() const { return id_; }
    const CharacterModel* model() const { return model_; }
    // Takes up changes. Call after each step of the World.
    void follow(World& world, DeclLibrary& decls, const Sources& sources);
    // The events of its clips that came since the last call.
    std::vector<const AnimEvent*> events(World& world);

    // Works out the pose so many seconds before now. `extra` may change it.
    void pose(World& world, float ago, const std::function<void(const Skeleton&, Pose&)>& extra = {});
    void draw(DynamicFrame& frame, const Entity& self) const;
    const std::vector<JointMatrix>& joints() const { return joints_; }  // in the space of the model, as last posed
    Vec3 joint(const Entity& self, const std::string& name) const;  // in the world, as last posed
    bool tag(const Entity& self, const std::string& name, Mat4& out) const;  // the same for a tag of any prop
    // Where its shadow belongs, as last posed. False for what neither stands on two feet nor has four tyres.
    bool standing(const Entity& self, GamePart::Standing& out) const;

private:
    struct Leg {
        std::string node;
        std::shared_ptr<const AnimClip> clip;
        bool loops = false;
        double start = 0;     // seconds since the change
        float first = 0;      // frame it starts at
        float blend = 0;      // seconds
        RigidTransform base;  // of the clip's origin, relative to the entity
    };
    struct Held {
        const CharacterModel* model = nullptr;
        uint32_t mesh = kNone;
        const JointTag* tag = nullptr;
        std::vector<JointMatrix> palette;
    };
    void build(const PosedLogic& logic, DeclLibrary& decls, const Sources& sources);
    size_t legAt(double t) const;
    float frameOf(const Leg& leg, double t) const;
    bool settled(double t) const;
    double time(const PosedLogic& logic, const World& world) const;

    EntityId id_;
    const CharacterModel* model_ = nullptr;
    bool ownLamps_ = false;  // DynamicInstance::ownLamps
    bool moves_ = false;  // applyAnimDelta: a clip begins where the last one took it
    Vec3 scale_{1, 1, 1};
    std::vector<Held> held_;
    std::vector<Leg> legs_;
    uint32_t version_ = ~0u;
    double heard_ = 0;  // events up to here have been told
    std::vector<JointMatrix> joints_, palette_;
    double posedAt_ = -1;
    size_t posedLeg_ = ~size_t(0);
};

// The models and props an entity needs for this, for loading them along with the level.
struct ActorNeeds {
    std::vector<std::string> models, props;
    std::vector<std::string> hidden;  // surfaces of the first model
};
ActorNeeds actorNeeds(const Field& fields, DeclLibrary& decls);

}  // namespace rage::game
