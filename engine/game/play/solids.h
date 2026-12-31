// Everything solid in a level: the world's collision model, doors, movers and props that come and go,
// and the bodies of characters. Movement, bullets and sight all ask here.
#pragma once
#include <memory>
#include <functional>
#include <set>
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
    const TriangleBvh& vehicleClip() const { return vehicleClip_; }
    bool empty() const { return solid_.empty(); }
    // Whether somebody has got into the block that an invisible wall is, thrown over it for one: whichever way he turns he
    // sees such a wall from behind.
    bool insideClip(Mover m, Vec3 feet) const;
    // Those that lead somewhere.
    const std::vector<Ladder>& ladders() const { return ladders_; }
    bool findEnds(Ladder& l) const;  // of the box; false when it leads nowhere
    std::set<std::string> within;    // entities whose shape is part of this one, see static_solids.h

private:

    BcmModel model_;
    TriangleBvh solid_, playerClip_, characterClip_, vehicleClip_;  // the clips without what is solid anyway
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
    std::vector<Aabb> avoid;     // stops nobody, but characters go round it while its entity is on
    std::vector<Aabb> ladders;
    std::vector<Aabb> parts[2];  // boxes that together cover it, for path finding; a frame is not one big block
    const TriangleBvh& stops(Mover m) const { return only[size_t(m)] ? *only[size_t(m)] : mesh; }
};
// By clip model name; null when there is none or nothing in it is solid or to be avoided.
using ShapeSource = std::function<std::shared_ptr<const SolidShape>(const std::string& name)>;
ShapeSource shapesFromGame(const GameData& game);
std::shared_ptr<const SolidShape> makeShape(BcmModel model);
std::shared_ptr<const SolidShape> boxShape(const Aabb& box, uint32_t surfaceType = 0);
std::shared_ptr<const SolidShape> scaledShape(const SolidShape& shape, Vec3 scale);  // null if that is no scale

class LevelSolids {
public:
    explicit LevelSolids(const SolidWorld& world) : world_(world) {}

    // Collects the doors, movers and solid props of a level. Call once after loading it.
    void collect(const World& level, const ShapeSource& shapes);
    // Walls that nobody sees and that only stop people, put up in the course of an earlier visit: a fight was to stay
    // where it was. The first Dead City never takes down its own, and the way leads through there later on.
    std::vector<EntityId> leftStanding(const World& level) const;
    // Follows them; call after each World::step.
    void follow(const World& level);

    // A solid piece of an entity that the caller moves, and that is there while the entity is.
    size_t addPiece(EntityId entity, std::shared_ptr<const SolidShape> shape, bool blocksPaths);
    void movePiece(size_t piece, Vec3 origin, const Axis& axis);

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
        bool jutsOut(const Capsule& c, Vec3 feet, float reach, float minZ) const override;

    private:
        bool supportBut(const Capsule& c, Vec3 feet, float reach, float minZ, bool sides) const;
        const LevelSolids& s_;
        Mover mover_;
        EntityId self_;
        bool clips_, bodies_;
    };

    // For who asks again and again about the same place: what of the level itself is in a box, which stays as it is, and
    // which of the other things reach into one, which holds until the next follow(). Within these boxes the answers are
    // the very same as for all that is there.
    struct Around {
        Aabb box;
        NearTriangles solid;
        NearPolygons polygons;  // what is solid, or stops characters
    };
    void around(const Aabb& box, Around& out) const;
    void things(const Aabb& box, std::vector<uint32_t>& out) const;
    // As Query::deepest for what is really there, and as trace() for those two contents.
    bool deepest(const Around& level, const std::vector<uint32_t>& things, const Capsule& c, Vec3 feet, float tolerance, Contact& out) const;
    bool trace(const Around& level, const std::vector<uint32_t>& things, Vec3 a, Vec3 b, uint32_t contents, TraceHit& hit) const;

    // Where somebody standing at `feet` is taken by what moved under it in the last follow(). False if nothing did.
    bool carried(Mover mover, const Capsule& c, Vec3 feet, Vec3& to) const;

    // Where somebody standing at `feet` is taken by a lift or the like that came up against him in the last follow(). False
    // if none did, or if there is no room there. From under one that comes down: to beside it, unless it is to do him harm.
    // `pressed`: what comes down on somebody who has no room to give way.
    bool pushed(Mover mover, const Capsule& c, Vec3 feet, EntityId self, Vec3& to, EntityId* pressed = nullptr) const;

    // What moves at times, stands still now, and fills the place where somebody would stand.
    EntityId filledBy(Mover mover, const Capsule& c, Vec3 feet) const;

    // Whether something has come to be there in the last follow() that was not before.
    bool appeared() const { return appeared_; }
    // The nearest place around where somebody fits who is stuck in something, best on the same thing as before. False if
    // he is not stuck, or if there is none.
    bool freePlace(Mover mover, const Capsule& c, Vec3 feet, EntityId self, Vec3& to, bool* stuck = nullptr) const;

    // The first thing on the way from a to b, bodies not included. `entity` tells which door or prop it was.
    // What is part of the level as much as its own ground, though a script may take it away: rubble, stairs, walls.
    struct Standing {
        std::shared_ptr<const SolidShape> shape;
        Vec3 origin;
        Axis axis;
        Aabb box;  // in the world
    };
    static bool holds(const Aabb& thing, const Aabb& part);  // as ownerOf takes it
    void boxesOf(EntityId entity, std::vector<Aabb>& add) const;  // of all its solid pieces that are there
    Aabb boxOf(EntityId entity) const;  // of what is solid about a thing, in the world; not valid if nothing is
    // The other way round, also for a box that was made smaller since.
    EntityId ownerOf(const Aabb& box) const;
    // How a solid thing stands that does so at an angle, so that its box holds much more than itself; without a shape
    // for all others.
    Standing askew(EntityId entity, bool straight = false) const;  // or one that does not
    EntityId under(const Capsule& c, Vec3 feet) const;  // the thing, not the level, that somebody stands on
    bool trace(Vec3 a, Vec3 b, uint32_t contents, TraceHit& hit, EntityId* entity = nullptr) const;
    // Whether trace() would find anything. Costs much less where the way is long.
    bool blocked(Vec3 a, Vec3 b, uint32_t contents) const;
    bool shootsPast(Vec3 a, Vec3 b) const;  // whether a bullet gets there
    // Whether one of these stands between, whatever else does too.
    bool between(Vec3 a, Vec3 b, const std::function<bool(EntityId)>& which) const;
    bool sees(Vec3 a, Vec3 b) const;
    // One more thing, at a fixed place relative to its entity: a part of an animated door.
    void add(const World& level, EntityId entity, std::shared_ptr<const SolidShape> shape, Vec3 at, const Axis& turn);
    // Boxes of the props present that stop one of them, as obstacles for path finding.
    const std::vector<Aabb>& obstacles(Mover mover = Mover::Character) const { return obstacles_[size_t(mover)]; }
    // Only what stands still by nature. What a machine moves, as the blades of a fan, lets one pass sooner than a wall does.
    const std::vector<Aabb>& walls() const { return walls_; }
    // What nothing in the level ever touches is as good as its ground, if one can stand on it. Not a grille, whose holes a
    // ray goes through.
    void stay(EntityId entity);
    bool stays(EntityId entity) const;
    const std::vector<Standing>& standing() const { return standing_; }
    // A large platform and what is fixed to it count as such, too, as long as it does not move.
    void walkedOn(const World& level, EntityId platform);
    uint32_t standingChanges() const { return standingChanges_; }
    // Those of the level itself and of the props present that stand still.
    const std::vector<Ladder>& ladders() const { return ladders_; }
    size_t movingCount() const { return items_.size(); }
    // What carries a vehicle whose middle that is: by how much its lift has moved in the last step. False: nothing does.
    bool lifts(Vec3 middle, Vec3& by) const;
    // The solid things within some distance, for a vehicle to bump into.
    void near(Vec3 at, float distance, std::vector<VehicleGround::Placed>& out) const;

private:
    struct Item {
        EntityId entity;
        std::shared_ptr<const SolidShape> shape;
        Vec3 origin;
        Axis axis;
        Aabb box;  // in the world
        bool present = false, blocksPaths = false, solid = true, moves = false, still = false, seeksEnds = false, piece = false, changed = false, deck = false, rests = false, stays = false;
        bool pushes = false;  // takes along who is in its way; others go through him
        bool crushes = false;  // and hurts who cannot give way
        bool door = false;     // or a part of one
        bool moved = false;  // in the last step, from here:
        Vec3 oldOrigin;
        Axis oldAxis;
        std::vector<Ladder> ladders;
        std::vector<Aabb> parts[2];  // in the world, by Mover
        Vec3 offset = {};  // from the entity
        Axis turn = {};
        Vec3 of = {};      // the entity's place then
        Axis ofAxis = {};
    };
    void place(Item& i, const Entity& e);
    void lay(Item& i);  // what lies where in the world, from its origin and axis

    static bool traceItem(const Item& i, Vec3 a, Vec3 b, const Aabb& box, uint32_t contents, bool found, TraceHit& hit);

    const SolidWorld& world_;
    bool besideOf(const Item& i, Mover mover, const Capsule& c, Vec3 feet, EntityId self, Vec3& to) const;
    bool walled(Mover mover, const Capsule& c, Vec3 a, Vec3 b) const;
    std::vector<Item> items_;
    bool appeared_ = false;
    bool listed_ = false;  // the lists below are up to date but for what changes
    std::vector<Aabb> obstacles_[2], walls_;
    std::vector<Ladder> ladders_;
    std::vector<Standing> standing_;
    std::vector<EntityId> stands_;  // whose they are
    uint32_t standingChanges_ = 0;
};

}  // namespace rage::game
