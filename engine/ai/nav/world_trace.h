// Straight-line queries against a .bcm collision model: can A see B, does a bullet get through, where
// is the ground.
#pragma once
#include <cstdint>
#include <utility>
#include <vector>

#include "engine/core/math.h"
#include "engine/formats/bcm.h"

namespace rage {

// What a surface is for. Values are stated by the game's own contents_* renderParm decls.
enum BcmContents : uint32_t {
    kContentsSolid = 0x1,
    kContentsOpaque = 0x2,
    kContentsWater = 0x4,
    kContentsPlayerClip = 0x8,
    kContentsMonsterClip = 0x10,
    kContentsPathObstacle = 0x8000000,  // stops nobody, but characters go round it
    kContentsVehicleClip = 0x20,
    kContentsMoveableClip = 0x40,
    kContentsShotClip = 0x80,    // blocks bullets
    kContentsIkClip = 0x100,     // where feet are placed
};
// Most walls are only marked solid, and some that are not solid are marked opaque, so sight needs both.
constexpr uint32_t kSurfaceLadder = 0x80;  // in BcmMaterial::surfaceFlags, by the surf_* decls
constexpr uint32_t kSightContents = kContentsSolid | kContentsOpaque;
constexpr uint32_t kShotContents = kContentsSolid | kContentsShotClip;

struct TraceHit {
    float fraction = 1;  // along the segment; 1 when nothing was hit
    Vec3 position;
    Vec3 normal;         // unit, out of the surface that was hit
    uint32_t contents = 0;
    uint32_t surfaceType = 0;
};

// The nearest polygon on the way from a to b whose contents share a bit with `contents`. Both sides
// count. The model must hold its chunks (see BcmModel::external); chunks that are missing let
// everything through. Safe to call from several threads.
bool traceSegment(const BcmModel& world, Vec3 a, Vec3 b, uint32_t contents, TraceHit& hit);
// Only what is nearer than that share of the way, as when something else was hit there already.
bool traceSegment(const BcmModel& world, Vec3 a, Vec3 b, uint32_t contents, TraceHit& hit, float nearer);

// The polygons of some contents that reach into a box, for many segments within it. Those get the very same answers as from
// the whole model, which must stay where it is.
struct NearPolygons {
    std::vector<std::pair<const BcmChunk*, const BcmPolygon*>> list;
    uint32_t contents = 0;  // of all of them together
};
void gather(const BcmModel& world, const Aabb& box, uint32_t contents, NearPolygons& out);
bool traceSegment(const NearPolygons& world, Vec3 a, Vec3 b, uint32_t contents, TraceHit& hit);

// True when nothing opaque is between two points, usually eyes and a target's head or chest.
bool lineOfSight(const BcmModel& world, Vec3 eye, Vec3 target, uint32_t contents = kSightContents);

}  // namespace rage
