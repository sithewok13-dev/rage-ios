// The cables of ziplines (idProp_Zipline). The level has only the points of their curves; the original makes the cable
// while it runs, and so does this: a tube with a joint for each of its rings, to the renderers one more figure.
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "engine/game/play/script_flights.h"
#include "engine/game/world/world.h"
#include "engine/scene/level_provider.h"
#include "engine/scene/scene.h"

namespace rage::game {

struct Zipline {
    static constexpr int kRings = 128, kMostSides = 12;
    std::string material;  // empty: the level shows the cable itself, or there is none
    int sides = 6;
    float radius = 0.5f;
    float eyeBelow = 78;   // of who hangs from it
    float endsBefore = 75; // one lets go so far from the end
    float returnSeconds = 2;
    Curve taut, slack;     // with somebody on it, and without; both empty if the level has no path

    // Where the cable is, `share` of the way along, with so much of the weight on it (0 to 1).
    Vec3 at(float share, float weight) const;
    // Where the feet of somebody go who rides it; his eyes are `eye` above them.
    std::vector<Vec3> ride(float eye) const;
    // The rings for the present picture. `pixel`: how large one is, seen from 1 unit away.
    void pose(float weight, Vec3 eye, float pixel, std::vector<PaletteMatrix>& out) const;
};
Zipline readZipline(const Field& fields, const std::function<const Entity*(const std::string&)>& find);
// What the mesh needs of it: a material, or nothing.
std::string cableMaterial(const Field& fields);

std::string cableMeshName(const std::string& material, int sides);
LoadOptions::ExtraMesh cableMesh(const std::string& material, int sides);
int cableSides(const Field& fields);

}  // namespace rage::game
