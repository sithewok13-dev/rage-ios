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

// The scene itself, blurred and doubled, at a place of the screen.
Vec3 shadeScreen(const ScreenEffects& e, const ScreenSource& from, Vec2 at);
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

// One of each with textures of its own, for tests and for comparing renderers.
void showScreen(Scene& scene, ScreenEffects& out);

}  // namespace rage
