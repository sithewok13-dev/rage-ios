// Coarser versions of static geometry for a distance.
#pragma once
#include "engine/scene/scene.h"

namespace rage {

struct SimplifyOptions {
    float unitsPerMeter = 1;
    // Each level takes over at this many metres from the submesh's bounds...
    std::vector<float> distances{30, 80, 200, 500, 1200};
    // ...and may be wrong by this fraction of the distance: about two pixels on a phone.
    float error = 2.2e-3f;
    float worthwhile = 0.8f;  // a level is left out if it keeps more than this part of the triangles
};
// Adds submeshes that stand in for the opaque and masked ones from some distance on, and limits
// those to what is nearer. They use the vertices that are there. Call once, after finalize(). The mesh must be valid.
void addDistantLevels(Mesh& mesh, const std::vector<Material>& materials, const SimplifyOptions& options);

}  // namespace rage
