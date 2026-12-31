// How the finished picture of a level is coloured: exposure, fog, colour grading, and what it costs.
//
// The game computes with colours as they go to the screen (sRGB encoded), not with linear light: textures are used as
// they are, lights and fog are factors on them, and blending is done on them too. Both renderers do the same, so that
// its numbers (fog, grading, lights) mean here what they mean there. Material colours, tints and sprite colours of
// scene.h are linear; screenColor() turns them into this space once, on the CPU.
//
// Order for one pixel: texture * colours * light, exposure, fog, grading.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "engine/scene/scene.h"

namespace rage {

// linearToSrgb for any brightness; above 1 it goes on with the same curve.
float screenValue(float linear);
Vec3 screenColor(Vec3 linear);
inline Vec4 screenColor(Vec4 c) {
    const Vec3 v = screenColor(Vec3{c.x, c.y, c.z});
    return {v.x, v.y, v.z, c.w};
}

// A material at this moment: its colour in screen space, and what to add to its texture coordinates.
// `calm`: what flickers keeps close to its mean, see RenderQuality::calm.
Vec4 colorNow(const Material& m, float time, bool calm = false);
Vec4 colorNow(const MaterialMotion& m, float time, bool calm);
Vec2 shiftNow(const Material& m, float time, bool calm = false);  // calm: a sign that hops from picture to picture takes its time

// ---- Quality ------------------------------------------------------------------------------------

// What a player or the app can turn down when a device is slow or hot. The settings menu keeps the level; the numbers
// are the renderer's business.
enum class EffectLevel : uint8_t { Low, Medium, High };
// What is left of a flicker that is made calm (ours, not the game's): of one all around, for everybody, and of any, for who
// chose "Reduce flashing". With the second no flicker from black to white changes the light by a tenth of white, which is
// what counts as a flash.
constexpr float kCalmSwing = 0.15f, kChosenSwing = 0.04f;
// Times to look at for the mean of the last second. Always the same ones: a spark that is shorter than the time between two
// looks would else be in the mean at one moment and not at the next.
constexpr int kCalmLooks = 60;
inline float calmLook(float time, int k) { return (std::floor(time * kCalmLooks) - float(k)) / kCalmLooks; }
constexpr float kCalmHops = 0.25f;  // of the speed of a sign: the fastest goes through its pictures once a second instead of four times

struct RenderQuality {
    bool grading = true;          // colour settings of the level; some twenty instructions for every pixel
    bool fog = true;
    bool glare = true;            // around what shines; three small passes and one over the screen while there is any
    bool thrown = true;           // lights that flicker on the walls: engine/render/thrown.h
    bool softSmoke = true;        // smoke fades where it meets what is solid; every sample of it is shaded then
    bool reflections = true;      // of floors and walls: engine/render/shine.h
    float extras = 1;             // how much of glare, thrown and reflections there is, so that they fade and do not jump; 0 looks as without them
    bool focus = false;           // what is far is blurred as the level says; see FocusTerms. Prepared: no player has it yet
    bool shadows = true;          // the soft ones under what moves
    bool sways = true;            // plants in the wind, as far as `extras` says
    float wind() const { return sways ? extras : 0; }
    uint32_t particles = 500;     // most sprites in a frame
    float particleSize = 1;       // sprites covering more than this share of the screen's height are left out
    uint32_t marks = 96;          // bullet holes, blood on walls
    bool calm = false;           // lamps hardly flicker, for people whom flashing harms; the player's choice, not the device's
    float brightness = 1;        // the player's choice as well: liftOf()
    static RenderQuality of(EffectLevel level);
    // The same without what is the first to go when the device gets warm: ExtraEffects in resolution_scaler.h. `least`:
    // as little as with low effects, but for the colours: everybody would see those change.
    RenderQuality spared(bool spare, bool least = false) const {
        RenderQuality q = *this;
        if (spare || least) q.glare = q.thrown = q.reflections = q.softSmoke = q.focus = false;
        if (!least) return q;
        const RenderQuality low = of(EffectLevel::Low);
        q.shadows = q.sways = false;
        q.particles = std::min(particles, low.particles), q.marks = std::min(marks, low.marks), q.particleSize = std::min(particleSize, low.particleSize);
        return q;
    }
    // The same with fewer particles.
    RenderQuality with(float share) const {
        RenderQuality q = *this;
        q.particles = uint32_t(float(particles) * (share > 0 ? share < 1 ? share : 1 : 0));
        return q;
    }
};

// ---- Steps ----------------------------------------------------------------------------------------

// Exposure, dodge and gain can make more than white of bright colours. Cut off, sand in the sun and bright skies would
// lose their drawing, so from kBendFrom on they are bent, such that the brightest there can be, `most`, ends at 1
// (ours; how the game does it is not in its data). 0: nothing to bend.
constexpr float kBendFrom = 0.85f;
inline float bendOf(float most, float from = kBendFrom) { return most > 1.001f ? 1 / (1 - from) - 1 / (most - from) : 0; }
// Levels that make everything much brighter begin earlier, or all that lies in the sun there is pressed into one white.
// `most`: what exposure, dodge and gain together make of white.
inline float bendFrom(float most) { return kBendFrom - 0.2f * clampf((most - 1.2f) / 0.3f, 0, 1); }
// The same at the dark end, for what burn pushes below black: up to kToeTo it is bent, such that the darkest there can be,
// `least`, ends at 0. Cut off, the shadows of some levels would be one black area.
constexpr float kToeTo = 0.25f;
inline float toeOf(float least) { return least < -0.001f ? 1 / kToeTo - 1 / (kToeTo - least) : 0; }

// A Grading, made ready for each pixel: what the shaders get.
struct GradingTerms {
    Vec3 shadow, midtone, highlight;          // of the colour balance
    Vec3 dodge{1, 1, 1};                      // factor
    Vec3 bend, bendGain;                      // after dodge and after gain, see bendOf()
    float from = kBendFrom;                   // for all of them, see bendFrom()
    Vec3 burn{1, 1, 1}, burnOffset, toe;      // of screen and burn together: factor, what is added, see toeOf()
    Vec3 gain{1, 1, 1};                       // multiply and brightness together
    float desaturate = 0;
};
// `brightest`: what goes in at most.
GradingTerms gradingTerms(const Grading& g, float brightest = 1);

// Steps shared with Shaders.metal.
Vec3 applyGrading(Vec3 c, const GradingTerms& g);  // in 0 to 1 and out of it
float fogLeft(const Look& look, float depth);  // 1: nothing of the fog, 0: only fog. `depth` along the view
// All of it, for a colour that is not multiplied by its alpha yet. `glow` is the share that is only added to what is
// behind: that must not bring fog with it. How it is graded depends on what is behind, which is not known here; a dark
// grey, kUnderGlow, stands for that.
constexpr float kUnderGlow = 0.3f;
struct FinishTerms {
    Look look;
    GradingTerms grading;
    Vec3 under;  // what the grading makes of kUnderGlow
    float lift = 1;  // liftOf()
    bool fog = true, graded = true;
    float bend = 0;  // after exposure
    Vec4 less{0, 0, 0, 0};  // Look::gradedLess: the distance where the grading is whole, how fast it gets less before and behind that, and by how much at most
};
// How much steeper the edge of a leaf gets, by how often its texture is made smaller, as a power of two: below 0 it is
// made larger. Right before the eye one pixel of it is wide, and its soft edge would show as four steps, which is as many
// as a phone's pixels have. Shaders.metal does the same.
inline float edgeSteepness(float level) { return clampf(0.5f * std::exp2(-level), 1, 64); }
// The player's brightness, the very last step. It does what a gamma of so much does to a quarter of full brightness, but
// without a power for every pixel; black, white and their order stay, and the dark end moves most. Of liftOf(1) nothing
// changes at all.
// Light that is only added is taken to have kUnderLift behind it: most of it is seen where it is dark.
constexpr float kUnderLift = 0.1f;
constexpr float kDimmest = 0.7f, kBrightest = 1.5f;
inline float liftOf(float brightness) {
    if (!(brightness > 0) || brightness == 1) return 1;
    const float quarter = std::pow(0.25f, 1 / clampf(brightness, kDimmest, kBrightest));
    return (1 - quarter) / (3 * quarter);
}
inline Vec3 lifted(Vec3 c, float lift) { return {c.x / (lift + c.x * (1 - lift)), c.y / (lift + c.y * (1 - lift)), c.z / (lift + c.z * (1 - lift))}; }  // 0 to 1

FinishTerms finishTerms(const Look& look, const RenderQuality& quality);
Vec3 finishColor(Vec3 c, float depth, float glow, bool sky, const FinishTerms& f);

Look mix(const Look& a, const Look& b, float t);

// The look at the eye. Moves over to another one within its blendTime.
class LookBlend {
public:
    // `time` in seconds, from any start; a step back or of more than a second (another level, a pause) jumps,
    // but pictureTime() may begin again.
    const Look& update(const Environment& env, Vec3 eye, float time, const DynamicFrame* now = nullptr);
    const Look& now() const { return now_; }
    void reset() { known_ = false; }
    uint32_t version() const { return version_; }  // changes whenever now() does

private:
    Look now_, from_;
    const LookArea* area_ = nullptr;
    const Environment* env_ = nullptr;
    float start_ = 0, last_ = 0;
    bool known_ = false, blending_ = false;
    uint32_t version_ = 0;
};
const LookArea* areaAt(const Environment& env, Vec3 p, const DynamicFrame* now = nullptr);

}  // namespace rage
