// Smoke, dust, blood, fire and marks on walls: what makes them, how they move, and the pictures they use.
//
//     Effects effects(scene.unitsPerMeter);       // keep it as long as the level
//     effects.muzzle(tip, direction);             // when something happens
//     effects.update(dt);                         // every frame, with the time that passes in the game
//     effects.draw(frame);                        // after DynamicFrame::clear()
//
// The number of particles and marks is limited; the oldest make room. Nothing here collides with the level.
#pragma once
#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <vector>

#include "engine/render/look.h"
#include "engine/scene/scene.h"

namespace rage {

// The pictures that every renderer has, in one texture. They are made by effectPictures().
enum class EffectPicture : uint8_t {
    Smoke0, Smoke1, Smoke2, Soft, Splash0, Splash1, Drop, Mist, Flame0, Flame1, Flame2, Flash, Hole, Scorch, Spark, Shade
};
Vec4 effectRect(EffectPicture p);  // for Sprite::rect
Texture effectPictures();          // RGBA8; takes a few milliseconds

class Effects {
public:
    explicit Effects(float unitsPerMeter = 1, uint32_t seed = 1) : unit_(unitsPerMeter), random_(seed ? seed : 1) {}

    void muzzle(Vec3 tip, Vec3 direction);          // flash and smoke of a shot
    void impact(Vec3 at, Vec3 normal);              // a bullet in stone, sand or metal: sparks, dust and a hole
    void blood(Vec3 at, Vec3 direction);            // of the bullet
    void bloodMark(Vec3 at, Vec3 normal, float meters = 0.5f);  // on a floor or wall
    void dust(Vec3 at, Vec3 velocity, float meters = 0.5f);     // one puff: a wheel, a landing
    void explosion(Vec3 at, float meters = 3);      // radius
    // Burns until stopped. Returns a number for stopFire().
    int startFire(Vec3 at, float meters = 0.5f);    // radius of the ground that burns
    void moveFire(int fire, Vec3 at);
    void stopFire(int fire);

    void update(float dt);
    void draw(DynamicFrame& frame) const;  // appends to frame.sprites
    void clear();

    size_t particles() const { return particles_.size(); }
    size_t marks() const { return marks_.size(); }

    Vec3 light{0.62f, 0.58f, 0.52f};  // on smoke and dust, since sprites are not lit; daylight outdoors
    static constexpr size_t kMostParticles = 600, kMostMarks = 96;

private:
    struct Particle {
        EffectPicture picture = EffectPicture::Soft;
        Vec3 position, velocity;
        float age = 0, life = 1;
        float size = 1, grow = 0;     // units, units per second
        float turn = 0, spin = 0;
        float gravity = 0, drag = 0;  // units per second^2; share of the speed lost per second
        Vec4 color{1, 1, 1, 1};
        float glow = 0, stretch = 0;  // stretch: seconds of movement
        float fadeIn = 0;             // share of its life
    };
    struct Fire {
        int id;
        Vec3 at;
        float meters, owed = 0;
    };
    float random(float lo, float hi);
    Vec3 randomDirection();
    void add(const Particle& p);
    void mark(EffectPicture picture, Vec3 at, Vec3 normal, float meters, Vec4 color);
    void burn(Fire& fire, float dt);

    float unit_;
    uint32_t random_;
    std::deque<Particle> particles_;
    std::deque<Sprite> marks_;
    std::vector<Fire> fires_;
    int nextFire_ = 1;
};

// ---- For renderers ------------------------------------------------------------------------------

struct SpriteVertex {
    Vec3 position;
    Vec2 uv;
    Vec4 color;
    float glow;
};
static_assert(sizeof(SpriteVertex) == 40, "must match SpriteData in Shaders.metal");

struct SpriteBatch {
    uint32_t material;  // or kNone
    uint32_t first, count;  // quads
    bool filter;            // Material::filter
    float softDepth = 0;    // Material::softDepth, for glows; Sprite::soft
    Glare glare = Glare::None;  // Material::glare
};

struct SpriteQuads {
    std::vector<SpriteVertex> vertices;  // four per quad: top left, top right, bottom left, bottom right
    // Decals go right after what is solid, glows after all other surfaces, sprites last.
    std::vector<SpriteBatch> decals, glows, sprites;
    size_t quads() const { return vertices.size() / 4; }
};
// Half of the sides of one that lies on a surface, to the right and up.
void sidesOnSurface(const Sprite& s, Vec3& x, Vec3& y);
// Turns what is in view into quads. Sprites very near the eye fade out, so that nobody walks into a flat picture.
// Materials that are out of range or have no texture are skipped, and what `quality` does not allow. The soft shadows
// of DynamicFrame come before the marks and do not count as such.
constexpr size_t kShadowRoom = 64;
void buildSprites(const std::vector<Sprite>& sprites, const std::vector<Material>& materials, const Mat4& view,
                  const Mat4& viewProjection, Vec3 eye, float nearPlane, SpriteQuads& out,
                  const RenderQuality& quality = {}, float fovY = radians(65));

// Adds glows, still and moving ones, to what buildSprites() made. What Material::nearFade does is in their colours.
void addGlows(const std::vector<Glow>& still, const std::vector<Glow>& moving, const std::vector<Material>& materials,
              const Mat4& view, const Mat4& viewProjection, Vec3 eye, SpriteQuads& out);

// ---- Water --------------------------------------------------------------------------------------

// What moves by itself begins again after so many seconds, for a float counts too coarsely after some hours. All of it is
// then where it was at the start: whatever a shader does with the time has to go round a whole number of times in it.
constexpr double kPictureSeconds = 1000;
inline float pictureTime(double seconds) { return float(std::fmod(seconds, kPictureSeconds)); }
// Where the wind moves a point of a plant, along x and y: 1 is Material::sways. The game's data says how far each kind of
// plant sways, as a share of its height; that this is from one side to the other, how fast and in what way is a guess.
// Shaders.metal does the same.
Vec2 swayNow(Vec3 at, float time);

// How much is left of a plant that is seen `reach` units far, from `distance`: it goes softly, on the last fifth of the way.
inline float reachLeft(float reach, float distance) { return reach > 0 ? clampf((reach - distance) / (reach * 0.2f), 0, 1) : 0; }

// The colour of a water surface seen from `eye`, alpha in w. The same steps as waterFragment() in Shaders.metal.
struct WaterPlace {
    float churns = 0, foam = 0, covers = 1;  // the masks there
    const Vec4* rings = nullptr;             // DynamicFrame::rings
    size_t ringCount = 0;
    Vec2 uv;                                 // of the mesh
    // The texture there; `repeats`: how many of it there are where the mesh has one.
    std::function<Vec4(Vec2 uv, Vec2 repeats)> texture;
};
// `mirrors`: how much it shows what is around it, if the material says what; the rest is the mean colour of that.
Vec4 shadeWater(const Material& m, const Environment& env, Vec3 at, Vec3 eye, float time, const WaterPlace& place = {}, float mirrors = 1);

// A small arrangement of all of this near a place, for tests and pictures.
void showEffects(DynamicFrame& frame, Vec3 at, float unitsPerMeter);
// A made-up film, by one picture of it, on the first of the scene's ordinary textures called `name`. `copies`: with all the
// smaller ones as well, as the screen of a console has them.
MovingPicture showFilm(Scene& scene, const char* name = "orientation chart", bool copies = false);
// Adds a pond of 3 x 2 metres to a scene.
void showWater(Scene& scene, Vec3 middle);
// Something with wounds, before the scene goes to the renderer, and then in every frame. Nothing if the scene has no such box.
uint32_t showWounded(Scene& scene);
void showWounded(DynamicFrame& frame, uint32_t mesh, Vec3 at);
// Made-up blood on a wall and the floor, each kind of blast, a tank that bursts and a crate that breaks, at places of the
// test level: made_up_blasts.cpp. The first before the scene goes to the renderer, the second in every frame.
struct MadeUpBlasts {
    uint32_t blood = kNone, fire = kNone, light = kNone, smoke = kNone, scorch = kNone, splinter = kNone;  // materials
    uint32_t tank = kNone, shell = kNone, crate = kNone;                                    // meshes
};
MadeUpBlasts showBlasts(Scene& scene);
void showBlasts(DynamicFrame& frame, const MadeUpBlasts& blasts);

}  // namespace rage
