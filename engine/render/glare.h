// The glare around what shines: lamps, neon, windows, fire. The game draws such surfaces a second time into a picture of
// their own, makes that small, blurs it and adds it to the finished picture (gameresources: renderProgs glareScale,
// gauss15, postProcess). What counts as shining is said by its materials (Material::glare); how strong the glare is, by
// the look of the place.
//
// Here the picture's own alpha keeps what shines, so that nothing is drawn into another large target: 1 where nothing
// does, down to 0. Surfaces drawn later over it bring it back up by what they cover. From there, in both renderers:
//   1. a picture a quarter as wide and high; each of its pixels is the mean of 4 x 4, colour at full brightness times
//      what shines there
//   2. blurred along x, then along y
//   3. times glareStrength(), added to the finished picture
// Nothing of this is done while nothing that shines is in view.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "engine/scene/scene.h"

namespace rage {

constexpr uint32_t kGlareShrink = 4;
inline uint32_t glareSide(uint32_t pixels) { return pixels < kGlareShrink ? 1 : (pixels + kGlareShrink - 1) / kGlareShrink; }

// The game's bell, 15 wide. Its two passes double what they get, "for range"; from what they take it down before is
// not in its data. kGlareGain is ours, chosen by looking.
constexpr std::array<float, 8> kGlareBell = {0.134598f, 0.127325f, 0.107778f, 0.081638f, 0.055335f, 0.033562f, 0.018216f, 0.008847f};
constexpr float kGlareGain = 1;
// From one of its samples to the next, in pixels of the small picture: the game's has 180 rows on every screen.
inline float glareStep(uint32_t smallHeight) { return float(smallHeight) / 180; }
inline float glareStrength(const Look& look) { return look.glare * kGlareGain; }

// Of skies, nothing where it would be too little to see (their pictures for it are dark, and it costs another layer of the
// whole sky), all of it from twice that on. Streets have about 0.3 of this, rooms with holes in the wall 2.6.
constexpr float kLeastSkyGlare = 0.5f;
inline float skyGlareShare(const Look& look) {
    return look.glareOfSky * clampf(look.glareOfSky * glareStrength(look) / kLeastSkyGlare - 1, 0, 1);
}
// How much of what a surface shows goes into the glare.
inline float glareShare(Glare how, const Look& look) {
    return how == Glare::Light ? 1 : how == Glare::Particle ? look.glareOfParticles : how == Glare::Sky ? skyGlareShare(look) : 0;
}
// How much a surface shines that shows `encoded` with this opacity.
inline float shines(Vec3 encoded, float alpha, Glare how, const Look& look) {
    const float most = encoded.x > encoded.y ? (encoded.x > encoded.z ? encoded.x : encoded.z) : encoded.y > encoded.z ? encoded.y : encoded.z;
    return clampf(clampf(most, 0, 1) * clampf(alpha, 0, 1) * glareShare(how, look), 0, 1);
}

// Steps 1 to 3 for an RGBA picture. `shine` has one value per pixel, 0 to 1.
void addGlare(std::vector<uint8_t>& rgba, const std::vector<float>& shine, uint32_t width, uint32_t height, float strength);

}  // namespace rage
