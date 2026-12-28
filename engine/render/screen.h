// The last step of a picture: blur, seeing double, and what lies on the glass before the eye. See ScreenEffects in
// scene.h. Both renderers draw the scene into a texture first and then the screen from it with these formulas;
// screenFragment() and screenPictureFragment() in Shaders.metal are the same as shadeScreen() and shadeScreenPicture().
#pragma once
#include <functional>

#include "engine/scene/scene.h"

namespace rage {

// What the formulas read. All coordinates go from 0, 0 in the upper left corner to 1, 1.
struct ScreenSource {
    virtual ~ScreenSource() = default;
    virtual Vec3 scene(Vec2 at, float level) const = 0;  // of the finished scene, stopping at its edges
    virtual Vec4 texture(Vec2 uv) const = 0;             // of the picture's texture
    virtual Vec4 other(Vec2 uv) const = 0;
};

constexpr int kRadialSteps = 16;

// How blurred a place is for its distance: Look::depthOfField. That it grows evenly from where it is sharp to the two
// ends is a guess. Off, and only the software renderer has ever drawn it: the Metal half compiles, but the simulator
// drew nothing of it, and no phone has tried.
struct FocusTerms {
    float focus = 0, byNear = 0, byFar = 0;  // share of all blur for each unit before and behind that distance
    float most = 0;                          // 0: nothing is blurred
    float tall = 1;                          // the picture, in heights of 720 lines
    float level(float distance) const;       // of the picture's smaller sizes, for ScreenSource::scene
};
FocusTerms focusTerms(const Look& look, bool wanted, uint32_t height);

// The scene itself, blurred and doubled, at a place of the screen. `further`: FocusTerms::level there.
Vec3 shadeScreen(const ScreenEffects& e, const ScreenSource& from, Vec2 at, float further = 0);
// One picture on it: `uv` within the picture. The colour is not multiplied with alpha yet.
Vec4 shadeScreenPicture(const ScreenPicture& p, const ScreenSource& from, Vec2 uv, Vec2 at, float blur);
// Where the corners of a picture are on the screen: upper left, upper right, lower left, lower right.
void screenCorners(const ScreenPicture& p, float aspect, Vec2 (&out)[4]);
// Whether it can be drawn with these textures.
bool drawable(const ScreenPicture& p, size_t textures);

// Makes pictures of what bends the air: the largest ones, before all others there are. `seen`: whether nothing solid is
// before a place; may be empty.
constexpr size_t kMostBends = 12;
void showBends(const std::vector<AirBend>& bends, const Mat4& view, Vec3 eye, float fovY, const std::function<bool(Vec3)>& seen, ScreenEffects& out);

// Air that bends what is behind it, made up for comparing renderers. The first gives a texture for the second. What is
// out of focus is not compared: the simulator cannot resolve depths.
uint32_t showAir(Scene& scene);
void showAir(uint32_t texture, const Mat4& view, Vec3 eye, float fovY, ScreenEffects& out);

// One of each with textures of its own, for tests and for comparing renderers.
void showScreen(Scene& scene, ScreenEffects& out);

}  // namespace rage
