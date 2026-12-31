// Particle effects as the game's "particle" declarations describe them: a few stages, each a number of flat pictures
// that fly, grow, turn and fade. engine/formats/particle_decl.h reads them. What a particle does is worked out from its
// age alone, so that nothing has to be kept for it.
#pragma once
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "engine/scene/light_field.h"
#include "engine/scene/scene.h"

namespace rage {

// A number that depends on a particle's age (0 to 1) and on chance.
struct ParticleParm {
    enum class Kind : uint8_t { Fixed, Range, Ramp, Table } kind = Kind::Fixed;
    float a = 0, b = 0;    // Fixed: a, plus up to b. Range: between them. Ramp: from a to b. Table: value * a + b
    float variance = 0;    // share of it that chance adds or takes
    std::shared_ptr<const std::vector<Vec2>> table;  // ascending x from 0 to 1
    float at(float age, float chance) const;
    float sum(float age, float chance) const;  // the integral from 0 to `age`
};

struct ParticleStage {
    enum class Shape : uint8_t { Box, Cylinder, Sphere } shape = Shape::Box;
    enum class Aim : uint8_t { Cone, Outward, Speed } aim = Aim::Cone;
    enum class Facing : uint8_t { Viewer, Trail, Along, Flat, AcrossX, AcrossY, Tumbling } facing = Facing::Viewer;
    enum class Frames : uint8_t { Spread, Once, Loop } play = Frames::Spread;
    std::string name, material;
    uint32_t sceneMaterial = kNone;  // stages without one are not drawn
    bool additive = false;           // of that material
    float bends = 0;                 // of that material: DynamicFrame::bends
    uint32_t bendTexture = kNone;
    std::shared_ptr<const MaterialMotion> blinks;  // of that material, if its colour changes with the time; may be null
    uint32_t count = 0;
    float bunching = 1;              // 0: all at once, 1: spread over their life
    float delay = 0;                 // seconds
    uint32_t cycles = 0;             // how often it is played by something that goes on; 0: for ever
    float dead = 0;                  // seconds between two cycles
    ParticleParm life{ParticleParm::Kind::Fixed, 1.5f, 0, 0, nullptr};
    ParticleParm offset[3], spread[3], speed[3], push[3], friction[3];
    bool pushInWorld = false;
    ParticleParm gravity;
    bool gravityInWorld = false;
    float cone = 90;                 // degrees around the effect's z axis
    float outward = 0;               // added to z of the direction away from the middle
    ParticleParm size{ParticleParm::Kind::Fixed, 4, 0, 0, nullptr}, aspect{ParticleParm::Kind::Fixed, 1, 0, 0, nullptr};  // half the width; height by width
    ParticleParm angle, turning;     // degrees, degrees per second; an angle of 0 means any
    ParticleParm rolling[2];         // the same about the other two axes, for what tumbles
    bool angled = false;             // such a one does not tumble: how the game counts its angles is not in its data
    // The model it is a picture on, and half the sides of that where it is flat: then the size is a factor on those, with one
    // of its own for the height. Nothing is known of the others, whose files the game does not have.
    std::string model;
    float plate[2] = {0, 0};
    ParticleParm high{ParticleParm::Kind::Fixed, 1, 0, 0, nullptr}, tilt[2];  // tilt: about the model's y and z axes, as `angle` is about x
    float trail = 0;                 // seconds of its way that a trail covers
    float pivot = 0;                 // how far it is moved along its way, in halves of its height
    uint32_t frames = 1, rows = 1;
    bool anyRow = false, flipS = false, flipT = false;
    float rate = 0;                  // frames per second
    int firstFrame = 0;              // -1: any
    float fadeIn = 0.1f, fadeOut = 0.25f;  // shares of its life
    float soft = 0;  // softParticleAlphaScale, for Sprite::soft (its meaning is a guess: it grows with the size of the smoke)
    // How bright it is where the sun does not get to, 1 in the sun: useGlobalShadows with a minShadowVal. Many have only
    // the first; how dark the game makes those is not in its data, so they stay as they are.
    bool shaded = false;
    float inShade = 1;
    bool hasFadeColor = false;
    Vec4 fadeColor{0, 0, 0, 0};
    ParticleParm color[4] = {{ParticleParm::Kind::Fixed, 1, 0, 0, nullptr}, {ParticleParm::Kind::Fixed, 1, 0, 0, nullptr}, {ParticleParm::Kind::Fixed, 1, 0, 0, nullptr}, {ParticleParm::Kind::Fixed, 1, 0, 0, nullptr}};
    ParticleParm brightness{ParticleParm::Kind::Fixed, 1, 0, 0, nullptr};
};

struct ParticleDef {
    std::string name;
    std::vector<ParticleStage> stages;
    float seconds() const;  // until the last is gone, played once
    float reach() const;    // about how far from its middle anything of it gets; for finding out whether it is in sight
};

// One effect as it is at some moment.
struct ParticlePlay {
    Vec3 at, axis[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    float scale = 1;
    double age = 0;                      // some of it burns for hours: a float would have steps in it by then
    uint32_t seed = 1;
    bool goesOn = false;                 // its stages begin again and again
    double ended = 1e9;                  // age at which it stopped to make new ones; those that are there live on
    Vec3 spread{1, 1, 1};                // factor on where they begin
    Vec4 color{1, 1, 1, 1};
    float largest = 1e9f;                // stages whose pictures get larger than this are left out
    float longest = 0;                   // nothing narrow is drawn longer than that; 0: as long as it is
    const SunMap* sun = nullptr;         // for ParticleStage::inShade; null: everything is in the sun
    bool calm = false;                   // lamps hardly blink, see RenderQuality::calm
};
size_t drawParticles(const ParticleDef& def, const ParticlePlay& play, DynamicFrame& frame);  // how many

// What is going on right now. Everything is played once.
// How much of the picture these sprites cover, each pixel counted as often as it is drawn. Blending is what a phone
// has least time for: if it is more than `most`, the large ones get smaller, so far that it is about that much. That
// goes smoothly, where leaving some out would flicker. Marks on surfaces do not count.
float limitCover(std::vector<Sprite>& sprites, size_t from, Vec3 eye, Vec3 forward, float fovY, float most);

// For people whom flashing harms: all that only adds light, taken together, comes up slowly. A shot or a blast is over
// before there is much of it, a fire is there in full after a few moments.
class CalmGlow {
public:
    // `glowMesh`: what else adds light, drawn as a mesh; or kNone. `now` in seconds.
    void apply(DynamicFrame& frame, uint32_t glowMesh, Vec3 eye, Vec3 forward, float fovY, double now);

private:
    float allowed_ = 0;
    double last_ = -1e9;
};

class ParticleShow {
public:
    explicit ParticleShow(uint32_t seed = 1) : seed_(seed) {}
    // The z axis of `axis` is where things fly by default: away from a wall, for example.
    // `within`: it is over after so many seconds, whatever its stages would still do; 0: it plays to its end.
    void start(std::shared_ptr<const ParticleDef> def, Vec3 at, const Vec3 (&axis)[3], float scale = 1, float longest = 0, float within = 0);
    // `longest`: nothing narrow is drawn longer than that, 0: as long as it is.
    void start(std::shared_ptr<const ParticleDef> def, Vec3 at, Vec3 up, float scale = 1, float longest = 0);
    // A picture left on a surface. It fades away in the last fifth of its time.
    // What it gives back is only for filling in Sprite::over; null if there is no such material.
    Sprite* mark(uint32_t material, Vec3 at, Vec3 normal, float size, float seconds, float turn);
    void update(float dt);
    void draw(DynamicFrame& frame, const SunMap* sun = nullptr, bool calm = false) const;
    void clear() { running_.clear(), marks_.clear(); }
    size_t running() const { return running_.size(); }
    size_t marks() const { return marks_.size(); }
    static constexpr size_t kMostRunning = 64, kMostMarks = 96;

private:
    struct Running {
        std::shared_ptr<const ParticleDef> def;
        Vec3 at, axis[3];
        float scale, age, seconds;
        uint32_t seed;
        float longest;
    };
    struct Mark {
        Sprite sprite;
        float age, seconds;
    };
    std::deque<Running> running_;
    std::deque<Mark> marks_;
    uint32_t seed_;
};

}  // namespace rage
