// A playable level: the player, a pistol, the bandits, the mission and its end. No drawing, sound output or
// input devices in here, so all of it runs headless.
//
//   GameAssets assets;                         // see assets.h; load, pass to the level loader, bind
//   Game game(assets);
//   if (!game.start({}, error)) ...
//   each frame: game.update(dt, input);        // runs whole steps of 1/60 s
//               game.draw(frame);              // moving things for the renderer
//               game.view(), game.hud(), game.takeSounds()
#pragma once
#include <deque>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "engine/game/play/assets.h"
#include "engine/game/play/bandit.h"

namespace rage::game {

// What the player wants, for example from touches, a controller or a script. Buttons are true while held.
struct GameInput {
    float forward = 0, right = 0;  // -1..1
    float yaw = 0, pitch = 0;      // radians to turn by since the last update; left and up are positive
    bool sprint = false, crouch = false, jump = false;
    bool fire = false, aim = false, reload = false, use = false;
    bool heal = false;             // use a bandage
};

struct GameOptions {
    uint32_t seed = 1;
    float damageToPlayer = 1;  // difficulty
    float aimAssist = 0;       // radians; shots this close to a bandit bend towards it. For touch and sticks
    bool trace = false;        // keep a log of events; see Game::log
};

struct SoundCue {
    enum class Kind : uint8_t { Play, Stop, StopLoops, Voice, EmitterStart, EmitterStop };
    Kind kind = Kind::Play;
    std::string sound;        // a sound decl; for Voice a voiceover decl; for emitters the entity's name
    Vec3 position;
    bool positioned = false;  // false: heard at the listener
    uint64_t owner = 0;       // stopping goes by owner and channel
    std::string channel;
    bool loop = false;
};

struct HudState {
    float health = 100, maxHealth = 100;
    int clip = 0, reserve = 0, bandages = 0;
    float spread = 0;            // radians; for the crosshair
    float aim = 0;               // 0 hip .. 1 down the sights
    bool reloading = false, crouching = false;
    float hitMark = 0;           // 1 just hit someone, fading to 0
    bool killMark = false;       // that hit killed
    float hurt = 0;              // 1 just got hurt, fading
    float hurtYaw = 0;           // where from, relative to the view; positive is to the left
    std::string objective;       // the mission's current note
    std::string prompt;          // what the use button does here, empty for nothing
    std::string title, text;     // a message over the picture
    float fade = 0;              // 1: black
    bool dead = false, complete = false;
    int kills = 0;
};

struct GameView {
    Vec3 eye;
    float yaw = 0, pitch = 0, fovY = radians(58);
};

class Game {
public:
    enum class Phase : uint8_t { Playing, Cinematic, Dead, Complete };

    explicit Game(const GameAssets& assets);
    ~Game();
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    // Starts the mission, or starts it over.
    bool start(const GameOptions& options, std::string& error);
    void update(float dt, const GameInput& input);
    void step(const GameInput& input);  // exactly 1/60 s
    // After dying: stand up at the last safe place. Also happens by itself after a moment or on fire.
    void respawn();

    Phase phase() const { return phase_; }
    GameView view() const;
    HudState hud() const;
    void draw(DynamicFrame& frame);
    std::vector<SoundCue> takeSounds() { return std::exchange(sounds_, {}); }
    std::vector<std::string> takeLog() { return std::exchange(log_, {}); }

    // ---- For tests, tools and the bandits.
    const GameAssets& assets() const { return assets_; }
    World& world() { return *world_; }
    LevelSolids& solids() { return *solids_; }
    std::vector<std::unique_ptr<Bandit>>& bandits() { return bandits_; }
    std::mt19937& rng() { return rng_; }
    float random(float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng_); }
    double seconds() const { return double(ticks_) / kTicksPerSecond; }

    Vec3 playerFeet() const { return motion_.feet; }
    Vec3 playerVelocity() const { return motion_.velocity; }
    Vec3 playerEye() const { return motion_.feet + Vec3{0, 0, eyeHeight_ + motion_.stepOffset}; }
    bool playerAlive() const;
    bool playerCrouching() const { return crouching_; }
    bool playerGrounded() const { return motion_.grounded; }
    bool riding() const { return !ride_.empty(); }
    float yaw() const { return yaw_; }
    float pitch() const { return pitch_; }
    const Gun& gun() const { return gun_; }
    void placePlayer(Vec3 feet, float yaw);
    // Entity that the use button would act on, or kNoEntity.
    EntityId useTarget() const { return useTarget_; }

    void hurtPlayer(float amount, Vec3 from, EntityId by);
    void sound(const std::string& name, Vec3 at, uint64_t owner = 0, const std::string& channel = {});
    void silence(uint64_t owner);  // stops what goes on and on of its sounds
    void voice(const std::string& name, Vec3 at, uint64_t owner);
    // A shot through the level from a to b that was already found to miss or hit the player.
    void impact(const TraceHit& hit);
    void tracer(Vec3 from, Vec3 to);
    void flash(Vec3 at, float size);
    void blood(Vec3 at, Vec3 away);
    void noise(Vec3 at, float radius, const Bandit* by);
    void log(const std::string& line);

private:
    struct Effect {
        enum class Kind : uint8_t { Flash, Tracer, Dust, Spark, Blood, Mark } kind;
        Vec3 at, to;  // `to` is the end of a tracer, and a velocity or normal for others
        float age = 0, life = 1, size = 1;
    };
    struct Pickup {
        EntityId entity;
        std::string item;
        int count;
    };

    void movePlayer(const GameInput& in);
    void useThings(const GameInput& in);
    bool canReach(Vec3 eye, Vec3 thing, EntityId id) const;
    void fireGun();
    void handle(const Event& e);
    void take(size_t pickup);
    void startFilm(EntityId camera, const std::string& animation);
    void stepFilm();
    void placeBodies();
    void message(std::string title, std::string text, float seconds);
    void checkpoint();
    void animateHands(float dt);
    void playHands(const char* alias, bool loop, float fade = 0.05f);
    Axis playerAxis() const;

    const GameAssets& assets_;
    GameOptions options_;
    std::unique_ptr<JobLog> jobs_;
    std::unique_ptr<World> world_;
    std::unique_ptr<LevelSolids> solids_;
    std::vector<std::unique_ptr<Bandit>> bandits_;
    std::unordered_map<EntityId, Bandit*> banditOf_;
    std::mt19937 rng_;
    Phase phase_ = Phase::Playing;
    uint64_t ticks_ = 0;
    float rest_ = 0;    // time not simulated yet
    float ahead_ = 1;   // where between the last two steps the picture is

    // Player.
    CharacterMotion motion_;
    MotionTuning tuning_;
    Vec3 before_;
    float eyeBefore_ = 0;
    float yaw_ = 0, pitch_ = 0, kick_ = 0;
    float eyeHeight_ = 0, standEye_ = 0, crouchEye_ = 0;
    bool crouching_ = false, jumpHeld_ = false, useHeld_ = false, healHeld_ = false, fireHeld_ = false;
    float walked_ = 0, sinceHurt_ = 1e9f, healing_ = 0, sincePain_ = 1e9f, fallSpeed_ = 0;
    float hurtYaw_ = 0, hurt_ = 0, hitMark_ = 0, calmFor_ = 0;
    bool killMark_ = false;
    int bandages_ = 0, kills_ = 0;
    Gun gun_;
    std::vector<Vec3> ride_;  // the rest of the zipline
    EntityId rideOn_ = kNoEntity;
    float rideSpeed_ = 0;
    Vec3 safePlace_;
    float safeYaw_ = 0, deadFor_ = 0;

    // Mission.
    std::vector<Pickup> pickups_;
    EntityId useTarget_ = kNoEntity;
    std::unordered_map<EntityId, Vec3> doorMiddles_;  // in their own space
    bool complete_ = false;
    std::string prompt_;
    std::string objective_, title_, text_;
    float messageFor_ = 0, fade_ = 0;
    std::string stepSound_, painSound_, music_;
    GameInput tapped_;  // buttons pressed since the last step
    // Movers under way on their splines.
    struct Travel {
        EntityId entity = kNoEntity;
        Flight flight;
        Curve curve;
        float time = 0;
        Vec3 offset;     // from the start of the curve
        Axis axis;       // at the start
        float yaw = 0;   // of the curve there
    };
    std::vector<Travel> travels_;
    std::string mission_;  // the job this level is about
    struct Cinematic {
        EntityId camera = kNoEntity;
        float seconds = 0, at = 0, linger = 0;
        size_t next = 0;
        bool running = false, over = false;
        std::vector<std::pair<float, std::string>> triggers;
    } film_;
    std::set<EntityId> silenced_;  // emitters that were switched off
    std::vector<std::pair<EntityId, GameAssets::ObjectMesh>> objects_;

    std::vector<SoundCue> sounds_;
    std::vector<std::string> log_;
    std::deque<Effect> effects_, marks_;

    // First-person model.
    const CharacterModel* hands_ = nullptr;
    const CharacterModel* pistol_ = nullptr;
    ClipPlayer handsPlayer_, pistolPlayer_;
    std::string handsAlias_;
    float muzzleFlash_ = 0;
    std::vector<JointMatrix> joints_, palette_;
    Pose pose_;
};

const char* phaseName(Game::Phase p);

}  // namespace rage::game
