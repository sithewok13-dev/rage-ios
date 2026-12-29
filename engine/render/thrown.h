// Lights that throw a picture on whatever stands in their box while the game runs: a fire on the walls around it, a
// lamp about to fail, the shadow of a fan (gameresources: materials/lights_blended, renderProg blendLight). The light
// of the level itself is baked; these come on top of it, or take from it.
//
// Both renderers draw sides of such a box after everything solid. For each pixel they know how far away the solid thing
// there is, and from that where in the box it stands. From outside it is the near sides: where something stands before
// them, as with most lamps of a house, nothing is to be done. From within, or almost, it is the far ones.
#pragma once
#include <vector>

#include "engine/render/look.h"
#include "engine/scene/scene.h"

namespace rage {

// One of them, ready for a frame.
struct ThrownDraw {
    uint32_t picture = kNone, falloff = kNone;  // textures; kNone: white
    Vec4 across, up, along;  // of a place in the world: dot(xyz, place) + w is 0 to 1 inside the box
    Vec4 turned[2];          // the same for where in the picture it is
    Vec3 color;              // times both pictures, the fog, and their alphas
    bool shades = false;     // takes away instead of adding
    bool fogged = true;
    bool nearSides = false;     // drawn where nothing is before them; else where something is
    std::vector<Vec3> corners;  // three for each triangle of these sides
};

constexpr size_t kMostThrown = 12;  // in one picture; those that fill more of it come first
constexpr float kLeastThrown = 0.03f;  // height in the picture below which one is left out
constexpr size_t kMostThrownCorners = 36;
constexpr float kLeastShine = 0.35f; // what is left of a Shine that fills the picture, or with less flashing (ours, not the game's)
constexpr float kMostTaken = 0.7f;   // of what is there, by one that shades (ours, not the game's)

// Those in view that shine now. `time` as pictureTime() gives it.
void throwLights(const std::vector<ThrownLight>& lights, const DynamicFrame* now, const Look& look, const RenderQuality& quality, float time,
                 const Mat4& viewProjection, Vec3 eye, float fovY, std::vector<ThrownDraw>& out);

// What it makes of the pixel there: times this. `picture` and `falloff` are what the textures show at thrownAt().
bool inThrown(const ThrownDraw& t, Vec3 place, Vec2& inPicture, float& inFalloff);
Vec3 thrownFactor(const ThrownDraw& t, Vec4 picture, Vec4 falloff, float fogLeft);

}  // namespace rage
