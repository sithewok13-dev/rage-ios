// What the player feels: the picture and the sounds of being hit, of being close to death and of lying on the ground.
// Names of sounds and pictures, how far the world fades and how red the edges get come from the game's declarations;
// from when on the heart is heard, and how the marks of a hit are arranged, is our own.
//
// Only to be seen and heard: nothing in the game depends on it.
#pragma once
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "engine/formats/particle_decl.h"
#include "engine/formats/plain_image.h"
#include "engine/game/world/decl_library.h"
#include "engine/scene/scene.h"

namespace rage::game {

// What a level needs for it. Filled by loadGameAssets, or empty.
struct SenseAssets {
    PlainImages images;
    std::map<std::string, std::shared_ptr<const ParticleDef>> lens;  // effects on the lens; their materials are numbers in
    struct LensMaterial {
        std::string image;
        bool water = false;  // bends what is behind it; else it covers that
        float bend = 0;
    };
    std::vector<LensMaterial> lensMaterials;
    ParticleTable worldFade, redness;  // how far each has got, by how badly he is hurt; all from 0 to 1
};
void loadSenses(const GameData& game, DeclLibrary& decls, SenseAssets& out);
void loadLensEffect(const GameData& game, const std::string& particle, SenseAssets& out);

class Senses {
public:
    void begin(DeclLibrary& decls, const SenseAssets& assets, const std::string& playerProps);
    void clear();  // nothing hurts any more

    // `share` of all his health is gone. `decl`: the damage declaration, may be empty. `yaw`: where from, relative to
    // the view and to the left; far out of range if there is no telling.
    static constexpr float kNowhere = 1e3f;
    void struck(float share, float yaw, const std::string& decl);
    // Somebody close was hit with this: some of it lands in the player's face.
    enum class Splash : uint8_t { Small, Medium, Large, Gib };
    void splash(const std::string& decl, Splash size, float distance);

    // The picture as such. All of it also goes by itself.
    void shake(float period, Vec3 move, Vec3 turn, float seconds);  // inches; what `turn` counts is a guess
    void jolt(float strength, float side = 0);                      // 1: as by a heavy blow; side: -1 to 1, to the left
    void streak(float amount, Vec3 from, float seconds, float fade);  // away from a blast
    void tint(const Look& look, float share, float in, float seconds, float out);  // other colours
    void wet(const std::string& particle);                          // on the lens, for as long as this is said
    std::string lensEffect(const char* key) const;                  // of the player's declaration, "waterDripsMedium"
    struct Shaken {
        Vec3 move;  // ahead, to the right, up
        float yaw = 0, pitch = 0, roll = 0;
    };
    Shaken shaken() const;
    float shaking() const { return shaking_; }
    void setShaking(float share) { shaking_ = clampf(share, 0, 1); }  // 0..1 of the usual

    struct State {
        float health = 1;       // 0 to 1
        bool alive = true, down = false;  // down: he may get up again
        bool shown = true;      // false: somebody else has the picture, such as a cinematic
    };
    struct Out {
        std::function<void(const std::string& sound, float volumeDb)> play;
        std::function<void(int key, const std::string& sound, float volumeDb)> hum;  // for as long as it is asked for
    };
    void step(float dt, const State& state, const Out& out);

    void draw(ScreenEffects& out, Vec3 eye = {}, float yaw = 0, float pitch = 0, float fovY = 1) const;
    // How much quieter all is that does not come from himself, in decibels.
    float worldDb() const { return worldDb_; }
    // Whether draw() shows where the last hit came from.
    bool showsHits() const { return amount_ > 0 && ring_ != kNone && ramp_ != kNone; }

    void setAmount(float amount) { amount_ = clampf(amount, 0, 1); }  // of all of this, from the settings
    float amount() const { return amount_; }

    static constexpr float kPainEvery = 0.5f;  // seconds; the data has it, too

private:
    enum class Force : uint8_t { None, Light, Medium, Heavy };
    struct Feel {
        float blur = 0, blurTime = 0, twice = 0, twiceTime = 0, kick = 0;
        Force force = Force::Light;
        bool known = false;
    };
    struct Mark {
        float yaw = 0, age = 0, strength = 1;
        Force force = Force::Light;
        float edgeAge = 0;  // of the red it brings to the edge there
    };
    struct Range {
        float low = 0, high = 0;
    };
    struct Spatter {  // feedbackScreenEffects of a damage declaration
        std::string material;
        uint32_t texture = kNone;
        float time = 0, fade = 1, width = 0, height = 0, radius = 0;
        Range x, y, spreadX, spreadY, drift, delay;
        int frames = 1, quads = 1;
    };
    struct Drop {
        uint32_t texture = kNone;
        Vec2 at, half;
        Vec4 rect;
        float age = 0, wait = 0, life = 1, fade = 1, drift = 0, turn = 0;
    };
    Feel feelOf(const std::string& decl);
    const Spatter& spatterOf(const std::string& decl, Splash size);
    float random(float low, float high) { return std::uniform_real_distribution<float>(low, high)(chance_); }
    float random(Range r) { return r.high > r.low ? random(r.low, r.high) : r.low; }

    DeclLibrary* decls_ = nullptr;
    const SenseAssets* assets_ = nullptr;
    std::string lub_, dub_, drone_, heavy_, medium_, pain_[3];
    uint32_t border_ = kNone, ring_ = kNone, ramp_ = kNone;
    float worldEnd_ = 0;  // decibels
    std::map<std::string, Feel> feels_;
    std::map<std::pair<std::string, Splash>, Spatter> spatters_;

    struct Shake {
        float period, seconds, age;
        Vec3 move, turn;
        float phase;
    };
    struct Streak {
        float amount, seconds, fade, age;
        Vec3 from;
    };
    struct Tint {
        const Look* look = nullptr;
        float share = 0, in = 0, seconds = 0, out = 0, age = 0;
        float now() const;
    };
    struct Wet {
        std::shared_ptr<const ParticleDef> def;
        float age = 0, asked = 0;  // age at which somebody last wanted it
    };
    std::vector<Shake> shakes_;
    std::vector<Streak> streaks_;
    Tint tint_;
    std::map<std::string, Wet> wet_;
    float joltAge_ = 1e9f, jolt_ = 0, joltSide_ = 0;
    float shaking_ = 1;
    const Field* props_ = nullptr;

    std::mt19937 chance_{11};
    float amount_ = 1;
    std::vector<Mark> marks_;
    std::vector<Drop> drops_;
    float wound_ = 0;     // how badly he is hurt; follows his health
    float blur_ = 0, blurRate_ = 0, twice_ = 0, twiceRate_ = 0;
    float flush_ = 0;     // red at the edges after a hit, going
    float sincePain_ = 1e9f, sinceEdge_ = 1e9f, beat_ = 0, dubIn_ = 0, pulse_ = 0, time_ = 0, drained_ = 0;
    float worldDb_ = 0;
    int wanted_ = -1;     // the pain to be heard
    bool shown_ = true, alive_ = true;
};

}  // namespace rage::game
