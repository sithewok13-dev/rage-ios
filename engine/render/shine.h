// Floors and walls that reflect what is around them.
//
// How a surface leans, how sharp it reflects and how much is kept in the pages of its virtual texture
// (VirtualTextureInfo::shines); what it reflects is the picture of the surroundings that the look at the eye names
// (Look::around). That is not what really stands there, but it moves as the eye does. The light is added to the
// surface's own. Shaders.metal does the same as this file.
#pragma once
#include <cstdint>
#include <vector>

#include "engine/scene/scene.h"

namespace rage {

constexpr int kRoughLevels = 4;  // of the surroundings, from sharp to blurred

// `along` and `up`: how position and texture coordinate change to the next pixel on the right and below. Unit vectors
// towards more u and more v, at right angles to `normal`. False if the coordinates do not change.
bool alongTexture(Vec3 normal, Vec3 right, Vec3 below, Vec2 uvRight, Vec2 uvBelow, Vec3& along, Vec3& up);

// `shine`: a texel of the second picture, 0 to 1.
Vec3 leaning(const Vec4& shine, Vec3 normal, Vec3 along, Vec3 up);
int roughLevel(const Vec4& shine);

// The surroundings in a direction of any length.
Vec3 lookAround(const Surroundings& s, Vec3 direction, int rough);

// What is added to the colour of a surface that is baked, before exposure. `ray`: from the eye to the surface.
Vec3 reflection(const Environment& env, const Look& look, const Vec4& shine, Vec3 ray, Vec3 normal, Vec3 along, Vec3 up);
// The same for what is not baked, which reflects as much as it is lit: this is added to its own colour before that is
// multiplied by the light. `facing`: how it leans there.
Vec3 reflectionOfLit(const Environment& env, const Look& look, const Vec4& shine, Vec3 ray, Vec3 facing);

// How much of Material::grazing there is. `facing`: a unit vector.
float grazingShare(const Material& m, Vec3 ray, Vec3 facing);

// What glass adds to what is seen through it, before exposure. `picture`: the colour of its picture there.
Vec3 reflectionOfGlass(const Environment& env, const Look& look, const Material& glass, Vec3 picture, Vec3 ray, Vec3 facing);

// The picture of a drop or splash of water, which shows what is around it: `slopes` and `mask` are RGBA of the same
// size, the first packed as the game's maps of slopes are, the second with the shape in green. Drops are small and turn
// to the eye, so they are painted once, as the mean of four ways to look at them.
std::vector<uint8_t> paintDrops(const Surroundings& s, const std::vector<uint8_t>& slopes, const std::vector<uint8_t>& mask);

}  // namespace rage
