// What a vehicle drives on and bumps into: rays for the wheels and spheres for the body, against the level's
// collision model as it is and against placed things such as doors. Nothing is built or copied, so this costs
// no memory even for the wasteland.
#pragma once
#include <vector>

#include "engine/ai/nav/world_trace.h"
#include "engine/core/bvh.h"
#include "engine/game/world/world.h"

namespace rage::game {

constexpr uint32_t kVehicleContents = kContentsSolid | kContentsVehicleClip;

struct SphereContact {
    Vec3 point;       // on the surface
    Vec3 normal;      // towards the sphere's side
    float depth = 0;  // how far the sphere is in
    uint32_t surfaceType = 0;
    bool vehiclesOnly = false;  // nothing is there for anybody else
};

class VehicleGround {
public:
    // The model needs its chunks and must stay alive.
    explicit VehicleGround(const BcmModel& world) : world_(&world) {}

    // Doors, crates and so on. Refresh when they move; the meshes must stay alive.
    struct Placed {
        const TriangleBvh* mesh = nullptr;
        Vec3 origin;
        Axis axis;
        Aabb box;  // in the world
    };
    std::vector<Placed> placed;
    // For enemies: the gates that they come out of are shut to the outside only, by one face for vehicles alone, which
    // looks away from the cave. From behind it is not there then.
    bool comesOut = false;

    // The first thing from a to b.
    bool trace(Vec3 a, Vec3 b, TraceHit& hit, uint32_t contents = kVehicleContents) const;
    // Everything a sphere overlaps, one entry for each polygon. Surfaces keep the sphere on their outer side even
    // if its centre is up to `radius` behind them. Appends to `out`; returns how many.
    size_t contacts(Vec3 centre, float radius, std::vector<SphereContact>& out, uint32_t contents = kVehicleContents) const;
    Aabb bounds() const;

private:
    const BcmModel* world_;
};

}  // namespace rage::game
