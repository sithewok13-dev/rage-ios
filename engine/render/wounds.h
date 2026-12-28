// Where somebody was hit, a second model of the same shape shows through that wears the blood-stained skin.
//
// Both are drawn, and for each pixel one of them leaves a gap: DynamicInstance::wounded tells which. A wound keeps its
// place on the body, as it is given for the pose in which the mesh is stored. Its edge is ragged, and in a narrow
// seam there the pixels of the two mix. Shaders.metal does the same as this file.
#pragma once
#include "engine/scene/scene.h"

namespace rage {

// 0: whole, 1: all blood. `at` is the place in the stored pose.
float woundAt(Vec3 at, const Vec4* wounds, size_t count);
// Whether the stained one of the two shows in that pixel.
bool showsWound(float wound, int x, int y);

// Adds a wound, or makes one that is there already larger. Never more than kMostWounds.
void addWound(std::vector<Vec4>& wounds, Vec3 at, float radius);

}  // namespace rage
