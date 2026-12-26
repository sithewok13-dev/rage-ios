// Everything solid in a level: the world's collision model, doors, movers and props that come and go,
// and the bodies of characters. Movement, bullets and sight all ask here.
#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "engine/ai/nav/world_trace.h"
#include "engine/core/character_motion.h"
#include "engine/formats/bcm.h"
#include "engine/game/vehicle/vehicle_ground.h"
#include "engine/game/world/world.h"

namespace rage {
class GameData;
}

namespace rage::game {

enum class Mover : uint8_t { Player, Character };  // whose clip surfaces count besides solid ones

// An upright box the player can climb: from where, and where one gets off at its upper end.
struct Ladder {
    Aabb box;
    Vec3 foot, landing;
    bool floorAbove = true;  // without one it leads to a way out of the level, and `landing` is only the last rung
};

// The static part, shared by several playthroughs.
class SolidWorld {
public:
    void build(BcmModel model);  // with its chunks
    const BcmModel& model() const { return model_; }
    const TriangleBvh& solid() const { return solid_; }
    const TriangleBvh& clip(Mover m) const { return m == Mover::Player ? playerClip_ : characterClip_; }
    bool empty() const { return solid_.empty(); }
    // Those that lead somewhere.
    const std::vector<Ladder>& ladders() const { return ladders_; }

private:
    void findLadders();
    bool findEnds(Ladder& l) const;

    BcmModel model_;
    TriangleBvh solid_, playerClip_, characterClip_;  // the clips without what is solid anyway
    std::vector<Ladder> ladders_;
};
// `entities`: the text of the level's entities, for those that never move.
bool loadSolidWorld(const GameData& game, const std::string& map, SolidWorld& out, std::string& error, const std::string& entities = {});

// The shape of something that can move, in its own space.
struct SolidShape {
    BcmModel model;
    TriangleBvh mesh;  // what stops anyone
    // By Mover, if that is less: some only keep the enemies out of a place, or only the player.
    std::unique_ptr<TriangleBvh> only[2];
    std::vector<Aabb> parts[2];  // boxes that together cover it, for path finding; a frame is not one big block
    const TriangleBvh& stops(Mover m) const { return only[size_t(m)] ? *only[size_t(m)] : mesh; }
};
// By clip model name; null when there is none or nothing in it is solid.
using ShapeSource = std::function<std::shared_ptr<const SolidShape>(const std::string& name)>;
ShapeSource shapesFromGame(const GameData& game);
std::shared_ptr<const SolidShape> makeShape(BcmModel model);

class LevelSolids {
public:
    explicit LevelSolids(const SolidWorld& world) : world_(world) {}

    // Collects the doors, movers and solid props of a level. Call once after loading it.
    void collect(const World& level, const ShapeSource& shapes);
    // Follows them; call after each World::step.
    void follow(const World& level);
    // How far the last follow() took someone who stood on one of them, and how much it turned (yaw). False: not at all.
    bool carried(const Capsule& c, Vec3 feet, Mover mover, Vec3& by, float& turn) const;

    // Bodies that others cannot walk through: upright cylinders standing on `feet`.
    struct Body {
        EntityId entity;
        Vec3 feet;
        float radius, height;
    };
    std::vector<Body> bodies;

    // For CharacterMotion. `self` does not collide with its own body.
    class Query : public SolidQuery {
    public:
        // Without `clips` only what is really there counts, and without `bodies` nobody is in the way.
        Query(const LevelSolids& s, Mover mover, EntityId self, bool clips = true, bool bodies = true) : s_(s), mover_(mover), self_(self), clips_(clips), bodies_(bodies) {}
        bool deepest(const Capsule& c, Vec3 feet, float tolerance, Contact& out) const override;
        bool support(const Capsule& c, Vec3 feet, float reach, float minZ) const override;

    private:
        const LevelSolids& s_;
        Mover mover_;
        EntityId self_;
        bool clips_, bodies_;
    };

    // The first thing on the way from a to b, bodies not included. `entity` tells which door or prop it was.
    bool trace(Vec3 a, Vec3 b, uint32_t contents, TraceHit& hit, EntityId* entity = nullptr) const;
    bool sees(Vec3 a, Vec3 b) const;
    // One more thing, at a fixed place relative to its entity: a part of an animated door.
    void add(const World& level, EntityId entity, std::shared_ptr<const SolidShape> shape, Vec3 at, const Axis& turn);
    // Boxes of the props present that stop one of them, as obstacles for path finding.
    const std::vector<Aabb>& obstacles(Mover mover = Mover::Character) const { return obstacles_[size_t(mover)]; }
    size_t movingCount() const { return items_.size(); }
    // The solid things within some distance, for a vehicle to bump into.
    void near(Vec3 at, float distance, std::vector<VehicleGround::Placed>& out) const;

private:
    struct Item {
        EntityId entity;
        std::shared_ptr<const SolidShape> shape;
        Vec3 origin;
        Axis axis;
        Aabb close;  // as box, closer around a thing that leans; for path finding
        Aabb box;  // in the world
        bool present = false, blocksPaths = false, solid = true, moved = false;
        Vec3 offset = {};  // from the entity
        Axis turn = {};
        Vec3 of = {};      // the entity's place then
        Axis ofAxis = {};
        Vec3 wasOrigin = {};  // before the last follow(), if it moved
        Axis wasAxis = {};
        std::vector<Aabb> inWay[2] = {};  // what obstacles() has of it, by Mover, as long as it is there
    };
    void place(Item& i, const Entity& e);

    const SolidWorld& world_;
    std::vector<Item> items_;
    std::vector<Aabb> obstacles_[2];
};

}  // namespace rage::game
