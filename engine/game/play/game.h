// A playable level: the player, a pistol, the bandits, the mission and its end. No drawing, sound output or
// input devices in here, so all of it runs headless.
//
//   GameAssets assets;                         // see assets.h; load, pass to the level loader, bind
//   Game game(assets);
//   if (!game.start({}, error)) ...
//   each frame: game.update(dt, input);        // runs whole steps of 1/60 s
//               game.draw(frame);              // moving things for the renderer
//               game.view(), game.hud(), game.takeSounds()
//
// By itself a level is one mission from start to end. With GameOptions::story it is a part of the campaign: jobs,
// belongings and settlers, a vehicle, and ways out that lead to other levels. See campaign.h for how to go on there.
#pragma once
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "engine/formats/fx_decl.h"
#include "engine/game/play/arrow_sway.h"
#include "engine/game/play/aside.h"
#include "engine/game/play/assets.h"
#include "engine/game/play/allegiance.h"
#include "engine/game/play/bandit.h"
#include "engine/game/play/impacts.h"
#include "engine/game/play/inventory.h"
#include "engine/game/play/loot.h"
#include "engine/game/play/openers.h"
#include "engine/game/play/projectile.h"
#include "engine/game/play/talk.h"
#include "engine/game/play/target.h"
#include "engine/game/play/floor_way.h"
#include "engine/game/play/last_stretch.h"
#include "engine/game/play/way_guide.h"
#include "engine/game/play/way_out.h"
#include "engine/game/play/weapon_upgrades.h"
#include "engine/game/story/people.h"
#include "engine/game/vehicle/chase_camera.h"
#include "engine/game/vehicle/vehicle_model.h"

namespace rage::game {

// What the player wants, for example from touches, a controller or a script. Buttons are true while held.
struct GameInput {
    float forward = 0, right = 0;  // -1..1
    float yaw = 0, pitch = 0;      // radians to turn by since the last update; left and up are positive
    bool sprint = false, crouch = false, jump = false;
    bool fire = false, aim = false, reload = false, use = false;
    bool heal = false;             // use a bandage
    bool nextWeapon = false, previousWeapon = false;
    int weapon = -1;               // take this one of Inventory::weapons()
    bool nextAmmo = false;         // load another kind
    bool throwItem = false, nextThrowable = false;
    bool nextScope = false;        // look closer through a scope, or not so close again
    bool gadget = false;  // puts to use what HudState::gadget says
    bool melee = false;            // hit with what is in the hands; fists do that with `fire` too
    // While HudState::offer is set.
    bool accept = false, decline = false;
    // While HudState::rise is on: which way each thumb or stick went, 1 up, 2 right, 3 down, 4 left, and
    // that both are down, or one of them.
    uint8_t riseLeft = 0, riseRight = 0;
    bool riseHold = false;
    bool riseHalf = false;
    // Driving goes by `forward` and `right` as one stick, and by `throttle` for whoever has triggers.
    float throttle = 0;            // 1 ahead, -1 brakes and backwards
    bool triggers = false;         // he has them: without the gas the stick only steers
    bool boost = false, handbrake = false, recover = false;
};

class GamePart;
class Screen;

struct GameOptions {
    uint32_t seed = 1;
    float damageToPlayer = 1;  // difficulty
    int skill = 1;             // which of the values that the data gives by difficulty: 0 easy .. 3 nightmare
    bool help = true;          // for who falls again and again in the same place
    float aimAssist = 0;       // radians; shots this close to a bandit bend towards it. For touch and sticks
    bool trace = false;        // keep a log of events; see Game::log
    std::optional<Inventory::State> inventory;  // what the player brings along; otherwise what the level gives
    class Deeds* deeds = nullptr;  // where to count for the achievements, in the campaign; see deeds.h
    Story* story = nullptr;    // the campaign this level is a part of; its map() must be that of the assets
    // Why the player cannot go to a level, for people; empty if he can. Null: anywhere.
    std::function<std::string(const std::string& map)> noWayTo;
    // The same for what lacks only a file: that is said on the way there already, and not only at the door.
    std::function<std::string(const std::string& map)> notHere;
    std::function<std::unique_ptr<GamePart>()> part;  // one more than those of part.h; for tests
    uint32_t clock = 0;        // seconds that the level seems to have gone on for already; for tests of what hours of play do
};

struct SoundCue {
    enum class Kind : uint8_t { Play, Stop, StopLoops, Voice, Speech, EmitterStart, EmitterStop, Announce,
                                Speaker, Fade, Move };  // on: the loudspeaker `channel`; the others: of `owner`, and the loudspeaker `sound`
    Kind kind = Kind::Play;
    std::string sound;        // a sound decl; for Voice a voiceover decl; for Speech a recording, or empty to be
                              // quiet; for emitters the entity's name; for Announce a sound, recording or voiceover
    Vec3 position;
    bool positioned = false;  // false: heard at the listener
    uint64_t owner = 0;       // stopping goes by owner and channel
    std::string channel;      // for Announce the entity of the loudspeaker, for Speech too if it comes out of one
    bool loop = false;
    float volumeDb = 0;            // for Fade what is added from now on, within `seconds`
    float seconds = 0;
    EntityId follows = kNoEntity;  // that it goes along with: one of otherCars(), or an entity
    bool loudspeaker = false;      // an entity that is only there to be heard plays it
    bool lasts = false;            // set off once: whoever loads the game has to hear it again, if it goes on and on
    bool task = false;             // for Speech and Voice: it says what is to be done, and all else gives way further
};

struct HudState {
    float health = 100, maxHealth = 100;
    int clip = 0, reserve = 0, bandages = 0;
    float spread = 0;            // radians; for the crosshair
    float aim = 0;               // 0 hip .. 1 down the sights
    bool reloading = false, crouching = false;
    bool theEnd = false;         // the game is over, and the names of its makers begin
    float hitMark = 0;           // 1 just hit someone, fading to 0
    bool killMark = false;       // that hit killed
    float hurt = 0;              // 1 just got hurt, fading
    float hurtYaw = 0;           // where from, relative to the view; positive is to the left
    bool hurtShown = false;      // the picture shows that already
    std::string objective;       // the mission's current note
    std::string prompt;          // what the use button does here, empty for nothing
    std::string title, text;     // a message over the picture
    std::string textPad;         // the same for a controller, if it is not the same
    // The defibrillator: how full it is, 0..1, and how often it helps; below 0: he has none.
    float defib = -1;
    int defibs = 0;
    struct Rise {                // he has fallen and can get up again, see GameInput::riseLeft; `text` says how
        bool on = false, arrows = false, aiming = false;
        uint8_t left = 0, right = 0;  // as in GameInput
        bool leftDone = false, rightDone = false, leftWrong = false, rightWrong = false;  // just now
        float time = 0, charge = 0;   // 0..1: what is left of it, and how much health there is to be had
        float light = 0, mark = 0;    // while aiming, 0..1: where the light is, and where it should be when he taps
    } rise;
    std::string hintTitle, hintTouch, hintPad;  // for new players, as said to who has the glass or a controller; hints.h
    float fade = 0;              // 1: black
    bool dead = false, complete = false;
    bool film = false;           // a cinematic has the picture
    int kills = 0;
    std::string foe;             // a great enemy whose health is shown; empty: none
    float foeHealth = 0;         // 0..1
    bool foeOpen = false;        // it has a weak spot now,
    Vec3 foeAt;                  // here
    std::string weapon, ammo;    // names to show
    bool fists = false;          // nothing to load
    bool aims = true;            // one can look down the sights now: not of the pulse cannon, which has none, nor on a ladder
    WeaponDef::Rumble rumble;    // of its shots
    int weapons = 0;             // how many there are to choose from
    std::string throwable;       // empty: nothing to throw
    int throwables = 0, money = 0;
    // Weapons with more to them.
    bool scope = false;          // the picture is seen through a scope; draw one over it
    int scopeLevel = 0, scopeLevels = 0;
    float charge = 0;            // 0..1 while the trigger is held
    float lock = 0;              // 0..1; at 1 the missile follows the machine at these angles from the middle of the view
    float lockYaw = 0, lockPitch = 0;  // radians; left and up are positive
    float heat = 0;              // 0..1 of a mounted gun
    std::string gadget;          // the turret, bomb car or such that was used last; empty: there is none
    int gadgets = 0;
    float stronger = 0;          // seconds that the player still hits harder
    bool seated = false;         // he sits at a mounted gun or the like, where he cannot jump, crouch or put anything up
    bool hangs = false;          // from a zipline, by both hands: nothing else can be done until its end
    bool remote = false;         // he steers something from afar: `fire` sets it off, `speed` and `boost` are its own
    bool remoteBoost = false, remoteHandbrake = false;  // it has them
    float signal = 1;            // of the picture from there; 0: lost
    int ammoKinds = 0, throwableKinds = 0;  // there are of each to choose from, what is loaded included
    // Somebody talks.
    std::string speaker, subtitle;
    // A job that waits for GameInput::accept or decline.
    bool offer = false;
    std::string offerTitle, offerText, offerGiver;
    // Where the objective is.
    bool way = false;
    bool wayWaits = false;       // somebody near fights the player: that comes first, so it is to be shown faintly
    float wayYaw = 0;            // relative to the view; positive is to the left
    float wayMeters = 0;         // in a straight line
    std::string wayName;         // of what is there, if it is not the objective itself: the vehicle, or somebody who has to die
    // In a vehicle.
    bool driving = false, stuck = false;  // stuck: `recover` helps
    float speed = 0, boost = 0;  // km/h; 0..1
    float vehicleHealth = 0, vehicleMaxHealth = 0;  // 0: nothing can happen to it
    std::string vehicleWeapon;   // what it fires; empty: it has no weapons
    int vehicleWeapons = 0;      // kinds to choose from with GameInput::nextWeapon; `fire` fires
    int vehicleAmmo = 0;
    bool vehicleReloading = false;
    float vehicleLock = 0;       // 1: the next rocket follows its target
    int repairs = 0;             // GameInput::heal uses one
    struct Rival {               // a vehicle that is after him: its number is shown above it
        float yaw = 0, pitch = 0;  // as lockYaw and lockPitch
        int rating = 0;          // how dangerous it is, 1 to 4
    };
    std::vector<Rival> rivals;   // the nearest first
    // In a race.
    struct Race {
        bool on = false, over = false, wrongWay = false;
        int lap = 1, laps = 0, place = 1, racers = 1;
        int countdown = 0;       // 3, 2, 1; 0: under way
        int points = 0, most = 0, needed = 0;  // of a rally: his, those of the best of the others, and those that win; 0: it is none
        float seconds = 0, par = 0;  // since the start; the time to beat, 0 for none
    } race;
};

struct GameView {
    Vec3 eye;
    float yaw = 0, pitch = 0, fovY = radians(58);
    float roll = 0;  // radians; positive tilts the head to the right
    float fade = 0;  // 1: black; only counts in a view of a GamePart
};
Mat4 viewMatrix(const GameView& view);

class Game {
public:
    static constexpr float kStandHeight = 88, kCrouchHeight = 50;
    static constexpr float kHipFov = 80;  // degrees across a 16:9 picture; films that end in the player's own view end at this
    static constexpr float kBlowFov = 0.75f;  // of that, for the hands in a blow: wider, and the arms are seen to end
    static constexpr float kFlashLens = 55;  // degrees: flashes at the muzzle are as large in the picture as under this angle
    enum class Phase : uint8_t { Playing, Cinematic, Dead, Complete };

    explicit Game(const GameAssets& assets);
    ~Game();
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;

    // Starts the mission, or starts it over.
    bool start(const GameOptions& options, std::string& error);
    void update(float dt, const GameInput& input);
    void step(const GameInput& input);  // exactly 1/60 s
    // The mission failed, and the player had time to see it: go back to the last save, or start over.
    bool failed() const;
    // The whole game is over, and the player wants to go back to the menu.
    bool finished() const;
    // After dying: stand up at the last safe place. Also happens by itself after a moment or on fire.
    void respawn();
    // The settings while the game goes on. `skill` counts for enemies that appear from now on.
    void tune(float damageToPlayer, float aimAssist, int skill, bool help) { options_.damageToPlayer = damageToPlayer, options_.aimAssist = aimAssist, options_.skill = skill, options_.help = help; }
    int skill() const { return options_.skill; }
    bool helps() const { return options_.help; }  // for who falls again and again
    float mercy();  // what is left of the harm that enemies do to him
    int fallsHere() const { return inRow_; }  // one after another in the same place
    static constexpr const char* kLostShows = "own/lost_shows";  // a state of the campaign: how many in a row
    static constexpr int kManyLostShows = 3;

    Phase phase() const { return phase_; }
    GameView view() const;
    GameView picture() const;  // the same with all that shakes it; for the camera only, since nothing may depend on it
    HudState hud() const;
    bool messaging() const { return !title_.empty() || !text_.empty(); }
    bool telling() const;  // whether a message is over the picture, or somebody's words
    void draw(DynamicFrame& frame);
    std::vector<SoundCue> takeSounds() { return noteSounds(), noted_ = 0, std::exchange(sounds_, {}); }
    std::vector<std::string> takeLog() { return std::exchange(log_, {}); }

    // ---- For tests, tools and the bandits.
    const GameAssets& assets() const { return assets_; }
    World& world() { return *world_; }
    LevelSolids& solids() { return *solids_; }
    // What a foot is seen to stand on, near where he is; the makers marked such places where what he walks on is another one.
    bool groundUnder(Vec3 at, float& height) const;
    const LevelSolids& solids() const { return *solids_; }
    std::vector<std::unique_ptr<Bandit>>& bandits() { return bandits_; }
    // Sides. `mixed`: there are some here who fight each other.
    bool hostile(EntityId a, EntityId b) { return sides_->hostile(*world_, a, b); }
    bool mixed() const { return mixed_; }
    Allegiance& sides() { return *sides_; }
    const CombatOrders* orders(std::string_view group) { return board_.orders(*world_, group); }
    std::mt19937& rng() { return rng_; }
    float random(float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng_); }
    // For what is only seen. How much of that there is depends on what could be loaded for pictures, and it must not
    // change how the game goes on.
    float looks(float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(looksRng_); }
    // For what comes with something seen and still counts, such as the kick of a gun. Not from rng(): what the enemies do
    // would be shifted by every shot.
    float luck(float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(luckRng_); }
    double seconds() const { return double(ticks_) / kTicksPerSecond; }
    // For what sways, turns or glows without end: a float has only 1/60 s left after a day or two. Starts again
    // every 7100 s, which is 113 times 20 pi: every wave of so many tenths of a radian per second is where it began, and
    // nothing jumps.
    float waveSeconds() const { return float(ticks_ % (7100 * kTicksPerSecond)) / kTicksPerSecond; }

    Vec3 playerFeet() const { return motion_.feet; }
    Vec3 playerVelocity() const { return motion_.velocity; }
    void knock(Vec3 velocity);  // off his feet
    Vec3 playerEye() const { return motion_.feet + Vec3{0, 0, eyeHeight_ + motion_.stepOffset}; }
    bool playerAlive() const;
    EntityId felledBy() const { return felledBy_; }  // who or what he fell to last
    bool engineer();  // wears what makes better things of the same parts
    // The player has fallen and may get up again; all goes on that slowly. Then with so much of his health, and spared for a moment.
    void rising(bool on, float speed) { rising_ = on, slowed_ = on ? speed : 1, riseTap_ = -1; }
    // Seconds as the player has them, for what goes by them while all else is slow; and when a thumb or a trigger last went
    // down, once, or -1.
    double riseTime() const { return riseTime_; }
    double takeRiseTap() { return std::exchange(riseTap_, -1.0); }
    bool rising() const { return rising_; }
    void rise(float share, float peace);
    bool helpedUp() const { return helpedUp_; }  // the last time that he fell, instead of being put back
    bool playerCrouching() const { return crouching_; }
    bool playerGrounded() const { return motion_.grounded; }
    bool riding() const { return !ride_.empty(); }
    EntityId ridesOn() const { return rideOn_; }  // the zipline, while riding()
    float rideSpeed() const { return rideSpeed_; }  // the same, units a second
    bool seated() const { return seat_ != nullptr; }
    bool driving() const { return car_ && car_->driven; }
    // One of GameAssets::borrowed instead of his own, with him in it; the campaign has his own back afterwards.
    bool lend(const std::string& vehicle, Vec3 at, float yaw);
    // The vehicle that the player has in this level, if any.
    struct Car {
        Car(GameAssets::Car& what, const BcmModel& level) : kind(&what), ground(level), vehicle(what.spec, ground) {}
        GameAssets::Car* kind;
        VehicleGround ground;
        Vehicle vehicle;
        ChaseCamera camera;
        VehicleTrail trail;
        bool driven = false, started = false;  // started: driven at least once
        EntityId entity = kNoEntity;  // that stood for it in the level
        std::vector<VehicleEvent> events;  // for the sound
    };
    Car* car() { return car_.get(); }
    const Car* car() const { return car_.get(); }
    // Puts the player into a vehicle at a place, whatever he had before.
    void seat(GameAssets::Car& kind, Vec3 at, float yaw);
    std::vector<Car*> otherCars();  // of the parts
    const Vehicle* steered(std::vector<VehicleEvent>& happened);  // see GamePart
    struct Mark {
        EntityId entity = kNoEntity;
        Vec3 at, velocity;
        bool vehicle = false;
        float size = 80;  // from its middle, about
    };
    std::vector<Mark> marks();  // of the parts
    // What a missile of somebody on foot can follow: the machines, and the vehicles of others. `all`: friends too.
    std::vector<Mark> prey(bool all = false);
    // The part with this name; null if there is none.
    GamePart* part(const std::string& name);
    // The part that has something between a and b; see GamePart::onWay.
    GamePart* partOn(Vec3 a, Vec3 b, float& along);
    bool handsDown() const;     // some part says so
    // From 0, raised, to 1, out of sight: nobody holds his fists or a gun in the face of somebody friendly.
    float handsLowered() const { return lowered_; }
    const std::string& handsDo() const { return handsAlias_; }  // the animation they are in
    bool handsRest() const { return handsAlias_ == "rest"; }  // bare fists, with nobody to use them on
    void markHit(bool killed);  // the player's shot hit something that is not a bandit
    // Others that only stand there, as on the lift of a garage.
    struct Parked {
        EntityId entity;
        std::unique_ptr<Car> car;
        bool there = false;  // settled on its wheels
    };
    const std::vector<Parked>& parked() const { return parked_; }
    People* people() { return people_.get(); }
    EntityId wayLever() const { return wayLever_; }    // of the lift that the player stands on
    struct Shot {
        std::string weapon, ammo;
        EntityId lying = kNoEntity;
    };
    Shot shotFor(const Entity& target) const;
    std::optional<Vec3> coreInView(const Entity& core, Vec3 eye) const;  // where on an energy core one can hit it from there, if one can
    const std::optional<Vec3>& wayOnto() const { return wayOnto_; }  // the middle of one that he stands beside
    EntityId wayKey() const { return wayKey_; }  // lies about, and comes before the door that it is for
    const Openers& openers() const { return openers_; }
    EntityId wayOpener() const { return wayOpener_; }  // that the arrow leads to first, see openers.h
    const char* whereIs(const Bandit& man) const;  // in words, for the arrow
    const Bandit* wayMan() const;  // who has to die before it goes on, if the arrow leads to somebody
    const WayGuide& guide() const { return guide_; }
    uint64_t wayWork() const { return guide_.work() + asideGuide_.work(); }  // see NavScratch
    void restThreads();  // before the process is copied: waits for all that is worked on beside the game
    bool wayLow() const;  // it goes on where one has to crouch
    std::vector<Vec3> carWay() const { return floorWay_->beyond(motion_.feet); }  // on from here, where only the bomb car gets through
    bool plunges(const std::vector<Vec3>& line) const;  // whether it falls deeper than anybody survives, with no ladder or lift there
    Vec3 wayAhead(float distance) const;  // that far along it, but not over the edge where a zipline begins
    Story* story() { return options_.story; }
    Deeds* deeds() { return options_.deeds; }
    void deed(std::string_view name, int n = 1);  // counts it
    void news(std::string title, std::string text, float seconds) { news_.push_back({std::move(title), std::move(text), seconds}); }  // a message when there is room

    // ---- The campaign. The player took a way out and the picture is black: store(), Story::leave(), and on to
    // the next level.
    bool leaving() const { return options_.story && options_.story->leaving() && fade_ >= 1; }
    // Why he cannot go to that level, for people; empty if he can.
    const std::string& lacking(const std::string& job) const;  // why one cannot get to where a job is done; empty if one can
    std::string noWayTo(const std::string& map) const { return options_.noWayTo ? options_.noWayTo(lowerName(map)) : std::string(); }
    // The level that the story wanted to take the player to by itself, while its files are missing. Nothing in this one leads
    // there, so nobody would know why it does not go on. Empty if it waits for none.
    const std::string& storyWaitsFor() const { return storyWaits_; }
    // Between levels: what the player has according to a story whose game is not running, for Story::count.
    static std::map<std::string, int> belongingsIn(Story& story);
    // Puts what this class knows into Story::extras, before saving or leaving.
    void store();
    Vec3 onFootFrom() const { return narrowAt_; }  // where he was told last that no vehicle gets on from there
    // Whether this is a good moment for saving: alive, on the ground, no fight, no cinematic.
    bool calm() const;
    bool fights() const;  // somebody is after him, on foot or in a vehicle
    // Whether what is saved now is a good place to go on from for one who has to leave in the middle of a fight. The
    // enemies will have lost sight of the player by then. What is in the air is gone then, and whoever is in the air
    // himself stands where he jumped off. `whyNot`: what is in the way.
    bool canLeave() const { return !unsettled(true); }
    const char* whyNot() const { return unsettled(true); }
    // Of whoever is in the air: where he stood last, if that is close and still there.
    std::optional<Vec3> stoodLast() const;
    // True once after something worth saving, as soon as it is calm, and otherwise now and then.
    bool takeSaveWish();
    void wishSave() { saveWish_ = true; }
    // More often than that, and wherever somebody who has to leave could be saved: for Campaign::writeSudden.
    bool takeSpareWish();
    float yaw() const { return yaw_; }
    float pitch() const { return pitch_; }
    const Gun& gun() const { return gun_; }
    // Lays what is large and flat on the ground as it is there, with its ups and downs. `level`: where a step, a wall
    // or a stone rises from a level floor, it goes on inside of that, instead of up it or ending before it.
    void layOnGround(Sprite& s, bool level = false) const;
    void placePlayer(Vec3 feet, float yaw);
    // For looking through a level by program: what keeps somebody who stands there and looks at this thing from using or
    // taking it, whether it offers itself now or not. Empty: nothing does.
    std::string keepsFrom(Vec3 feet, const Entity& e) const;
    Vec3 gripOf(const Entity& e) const;  // where one takes hold of it, or looks to use it
    // What takes the player from the floor below `from` to that below `to` once he uses the lever, for finding the way.
    void addRide(EntityId lever, Vec3 from, Vec3 to);
    void face(float yaw, float pitch) { yaw_ = yaw, pitch_ = pitch; }
    void holdPlayer(bool held) { bound_ = held; }  // he can look around, but no more
    // Entity that the use button would act on, or kNoEntity.
    EntityId useTarget() const { return useTarget_; }
    bool climbing() const { return climbing_; }

    // ---- Things carried.
    const Inventory& inventory() const { return inventory_; }
    // All of it that has a name, for people: weapons in the order of GameInput::weapon, then the rest.
    struct Thing {
        std::string item, name;
        int count = 1;
        bool held = false;
    };
    std::vector<Thing> things() const;
    // Jobs taken and not handed in yet.
    struct OpenJob {
        std::string title, text;
        bool done = false;  // it only has to be handed in
        std::string job = {};
        bool leads = false;   // the arrow can lead there, if the player wants it to
    };
    std::vector<OpenJob> openJobs() const;
    // Returns how many were taken. `quiet`: without a message and a sound.
    int give(const std::string& item, int count = 1, bool quiet = false);
    bool throwsHarm() const;  // he has something to throw that does anything to those who are there
    bool lastMagazine();  // for whoever has nothing left to shoot or to throw, and a gun: false for anybody else
    bool readArm(const std::string& weapon, WeaponDef& out, const std::string& ammo, Upgraded* upgraded = nullptr) const;  // with the player's upgrades of it
    bool spend(const std::string& item, int count);  // false if there are not enough
    void emptyBag();                                 // to try whether one gets on with nothing: weapons, plans and what a job needs stay
    bool selectWeapon(const std::string& name);      // puts the other one away first
    bool hasGunFor(const std::string& ammo) const;  // whether one of the player's takes it
    bool selectAmmo(const std::string& ammo);        // for the weapon in hand; false if there is none or it does not fit
    bool choose(const std::string& weapon, const std::string& ammo);  // both at once; no ammunition: what is in it
    // Weapons with all they can be loaded with, for a chooser.
    struct Choice {
        struct Rounds {
            std::string ammo, name;
            int count = 0;       // what is in the clip included
            bool loaded = false;
        };
        std::string weapon, name;
        bool held = false;
        std::vector<Rounds> rounds;
    };
    std::vector<Choice> choices() const;
    bool selectThrowable(const std::string& name) { return inventory_.chooseThrowable(name); }
    // What using a thing from the bag is called, "Set it up"; empty when it is not for that.
    std::string usable(const std::string& item);
    bool useItem(const std::string& item);
    void refit();                    // takes the weapon in hand anew, after an upgrade
    void tell(std::string text) { message({}, std::move(text), 4); }
    // A shop, a game or the workbench that is open; null: none. While there is one the player gets no input.
    Screen* screen();
    void openWorkbench();
    const std::vector<Projectile>& flying() const { return flying_; }
    FlightTrail& trails() { return trails_; }  // of rockets fired on foot

    // ---- Combat, for bandits and projectiles.
    // Things that wingsticks turn to and break on, apart from bandits. Who puts them here hears of a hit by the
    // signal "dummy hit" of the entity.
    struct Dummy {
        EntityId entity;
        Vec3 at;
        float radius;
    };
    std::vector<Dummy> dummies;
    const Dummy* dummyOf(EntityId id) const;
    // `counts`: as a shot of the player's own, see aim().
    void launch(const ProjectileDef& def, EntityId thrower, Vec3 from, Vec3 velocity, EntityId target = kNoEntity, bool atHead = false, bool counts = false);
    // How often the player shot a gun or threw a wingstick here, and how many of those met somebody or something that minds.
    struct Aim {
        int shots = 0, hits = 0;
    };
    Aim aim() const { return aim_; }
    uint32_t struck() const { return struck_; }  // goes up with all that the player strikes
    void countHit() { ++aim_.hits; }
    uint64_t nextSoundOwner() { return ++soundOwner_; }  // no entity has it, nor does anything add to it what others have
    Bandit* banditAt(EntityId id);
    // Things of the level that mind being shot, on the way of something from a to b, where it was stopped.
    bool strikeThings(Vec3 a, Vec3 b, float damage, const std::string& decl, EntityId by);
    // The first living body on a segment, apart from one.
    Bandit* bodyOn(Vec3 a, Vec3 b, BodyHit& hit, EntityId except);
    bool playerOn(Vec3 a, Vec3 b, float width, float* along = nullptr) const;
    // `damage` before what the place it hit makes of it.
    void strikeBody(Bandit& who, const HitBox* where, float damage, Vec3 at, Vec3 direction, EntityId by, uint32_t kinds = kHarmHealth, const std::string& decl = {});  // decl: of the damage, for how it throws the dead
    // The HarmKinds of what is striking somebody just now, for whoever is told of it.
    // The machines that can be hit; see part.h.
    const std::vector<Target*>& targets() const { return targets_; }
    struct TargetHit {
        float fraction = 1;
        Vec3 normal;
    };
    Target* targetOn(Vec3 a, Vec3 b, TargetHit& hit, EntityId except = kNoEntity) const;
    void strikeTarget(Target& what, const Harm& harm, Vec3 at, Vec3 direction, EntityId by);
    // The player's shot of a weapon that hits at once, from any place: people, machines and walls, with all that shows.
    // `spread` is the half angle of its cone. Gives where the first pellet ended.
    Vec3 fireRays(const WeaponDef& weapon, Vec3 from, Vec3 direction, float spread);
    // The same of an enemy that is no Bandit: hits the player or what is behind him. True if it hit.
    bool shootAtPlayer(const WeaponDef& weapon, Vec3 from, Vec3 direction, EntityId by);
    // Bent towards somebody close to it, as far as GameOptions says: `share` of that, up to this distance.
    Vec3 assisted(Vec3 from, Vec3 direction, float share = 1, float range = 1088) const;
    bool control(Bandit& who);  // see GamePart::control
    void electrify(const ProjectileDef& def, Vec3 at, EntityId by);  // everybody in the water there, if that is water
    void explode(const ProjectileDef& def, Vec3 at, EntityId by);
    void caught(const ProjectileDef& def);  // the player has it back
    bool coverTaken(Vec3 spot, EntityId by) const;
    bool mayThrowGrenade();                 // bandits take turns

    // The first machine on the player's side that a shot of somebody else meets.
    Target* friendOn(Vec3 a, Vec3 b, TargetHit& hit) const;
    void setPlayerDamage(float factor) { playerDamage_ = factor; }  // on what the player's own weapons do
    // The player looks through something: the angle across the picture, a factor on turning, and how far it is up, 0 to 1.
    void lookThrough(float fovX, float turn, float share) { lens_ = {fovX, turn, share}; }
    void message(std::string title, std::string text, float seconds);
    // `how`: the damage declaration, for what he feels of it.
    void hurtPlayer(float amount, Vec3 from, EntityId by, const std::string& how = {});
    Senses& senses() { return senses_; }
    Talk& talk() { return talk_; }
    bool stand() const { return stand_; }    // the player shoots from one, and does nothing else
    bool spared() const { return sparedFor_ > 0; }  // back a moment ago: nobody sees or harms him yet
    void sound(const std::string& name, Vec3 at, uint64_t owner = 0, const std::string& channel = {});
    // A sound that goes on for as long as this is called in every step, such as that of an engine. `key` is one for each,
    // `sound` has to last until the next step.
    struct Hum {
        uint64_t key;
        const std::string* sound;
        Vec3 at;
        float volume, pitch;  // decibels and semitones on top of its own
    };
    void hum(uint64_t key, const std::string& sound, Vec3 at, float volume, float pitch) { hums_.push_back({key, &sound, at, volume, pitch}); }
    const std::vector<Hum>& hums() const { return hums_; }
    void sound(SoundCue cue) { sounds_.push_back(std::move(cue)); }
    SoundNature natureOf(const std::string& sound) const { return nature_ ? nature_(sound) : SoundNature(); }
    void keepSilent(EntityId emitter) { silenced_.insert(emitter); }  // it was switched off before the game was saved
    bool watching() const { return film_.running; }  // a cinematic of the level
    void endSounds();              // of what is over, however it ended: a ride, a charge
    void silence(uint64_t owner);  // stops what goes on and on of its sounds
    void voice(const std::string& name, Vec3 at, uint64_t owner);
    // The same of what one should get to know, with its text while it lasts: seconds, 0 if nobody knows. The text is only
    // for those near enough, unless it is heard everywhere.
    float tell(const std::string& name, Vec3 at, uint64_t owner, bool everywhere = false, const std::string& nameKey = {});
    void speak(const std::string& sample, Vec3 at, uint64_t owner);  // one recording; empty: be quiet
    void hush(uint64_t owner);                                       // stops all of its sounds
    void music(const std::string& name, bool loop);                  // instead of what is playing; empty: none
    void levelMusic(const std::string& name, bool loop);             // the same, by the script of the level, which sees to it from now on
    const std::string& music() const { return music_; }              // what goes on and on
    // A piece that is played once, or music of a part's own, is on or may be: the vehicle's has to wait.
    bool otherMusic() const { return world_->tick() < musicUntil_ || film_.running; }
    void hasMusic(float seconds) { musicUntil_ = std::max(musicUntil_, world_->tick() + uint64_t(seconds * kTicksPerSecond)); }
    // A shot through the level from a to b that was already found to miss or hit the player.
    void impact(const TraceHit& hit, bool quiet = false, bool mark = true, const std::string& table = {});  // mark: a hole stays there; see impacts.h
    void tracer(Vec3 from, Vec3 to, Vec4 tint = {1, 0.85f, 0.5f, 0.8f}, float width = 1.6f);
    // An empty case leaves a gun that is held like that. Whoever draws them takes them; see casing_part.cpp.
    struct SpentCase {
        std::string model;
        Vec3 at, speed;
    };
    void throwCase(const WeaponDef& w, Vec3 at, Vec3 way, Vec3 along = {});
    std::vector<SpentCase> takeSpentCases() { return std::exchange(spent_, {}); }
    // The light of a shot of somebody's weapon on what stands around, as its effect has it.
    void lightUp(EntityId by, const WeaponDef& weapon, Vec3 at);
    void flash(Vec3 at, float size, Vec3 direction = {});  // with a direction: a shot from a gun
    void pace(float share) { pace_ = clampf(share, 0.05f, 1); }  // how fast time goes, of what is usual
    bool burst(const std::string& effect, Vec3 at);  // one of those of addParticles; false if there are no pictures for it
    void particle(const char* name, Vec3 at, Vec3 up, float scale = 1);  // one of addParticles() in game_effects.cpp
    // How large a mark may be there, `size` at most: it must not stand out into the air beside a pipe. 0: no room for one.
    float roomFor(Vec3 at, Vec3 normal, float size) const;
    void stain(const std::string& material, const TraceHit& on, float size);
    void setPlaces(bool on) { places_ = on; }  // whether the smoke and fire of the level are drawn, see level_effects.cpp
    bool places() const { return places_; }
    static constexpr float kComesUp = 0.7f;
    void comesUp(float seconds) { fade_ = 1, comesUp_ = std::max(seconds, kComesUp); }  // out of the black, this once
    void setCalm(bool on) { calm_ = on; }    // shots and blasts hardly flash, see CalmGlow
    const SunMap* sun() const { return assets_.light && !assets_.light->sun.empty() ? &assets_.light->sun : nullptr; }
    bool lessFlashing() const { return calm_; }
    // Flares that are part of effects, said anew in every step by level_effects.cpp for flare_part.cpp.
    struct EffectFlare {
        EntityId id;
        const FxPart* part;
        Vec3 at;
        float share;  // 0..1, as it comes and goes
    };
    std::vector<EffectFlare> effectFlares;
    // Something that flashes goes off: how large it may be, since what follows at once may not flash as much.
    float goesOff();
    void setTears(bool on) { tears_ = on; }  // whether bodies come apart, see gore_part.cpp
    void splash(const char* particle, Vec3 at);  // one of addParticles() in game_effects.cpp, upwards
    void shotWent(Vec3 from, Vec3 to);           // tells the parts
    bool burst(const ProjectileDef& def, Vec3 at);  // what its own fx shows; false if that is nothing
    bool burst(Vec3 at, bool big);  // something goes up; false if there are no pictures for it
    void flare(EntityId object);  // that one gets brighter and goes out
    void glow(Vec3 at, float size, Vec4 tint, float seconds);  // light that fades, in any colour
    void puff(Vec3 at, Vec3 drift, float size, Vec4 tint, float seconds);
    void leaveMark(const std::string& material, Vec3 at, float size);  // on the ground there, if there is some
    uint64_t ticks() const { return ticks_; }
    void blood(Vec3 at, Vec3 away);
    void splatter(const Bandit& who, Vec3 at, Vec3 away);
    void noise(Vec3 at, float radius, const Bandit* by);
    void log(const std::string& line);

private:
    struct Effect {
        enum class Kind : uint8_t { Flash, Tracer, Dust, Spark, Blood, Mark, Glow, Puff } kind;
        Vec3 at, to;  // `to` is the end of a tracer, and a velocity or normal for others
        float age = 0, life = 1, size = 1;
        Vec4 tint{};  // of Glow and Puff
    };
    struct Pickup {
        EntityId entity;
        std::string item;
        int count;
    };

    // game_effects.cpp
    void throwOwnCase();
    bool drawOwnFlash(Vec3 tip, Vec3 forward, DynamicFrame& frame) const;
    void drawShadows(DynamicFrame& frame, size_t firstPerson, size_t lastPerson) const;  // people: frame.world[first..last)

    void slain(Bandit& who, const HitBox* where, EntityId by, bool unaware, uint32_t kinds);  // deeds.cpp
    void movePlayer(const GameInput& in);
    void tendHealth(const GameInput& in);
    void useThings(const GameInput& in);
    // `slack`: what is that close to it is not in the way; `barrier`: the same for what only stops the player.
    bool canReach(Vec3 eye, Vec3 thing, EntityId id, float slack = 30, float barrier = 0) const;
    bool behindHatch(const Entity& thing) const;
    // With a story: people, ways out, the vehicle and things in reach. True if one of them has the use button.
    bool useStory(const GameInput& in, bool pressed);
    void beginStory();
    void stepStory(const GameInput& in);
    void digest();  // passes on what the level reported
    void tellNews();
    void findWay();
    void toWhatEndsIt(Objective& o);
    std::string endsJob_;
    mutable std::map<std::string, std::string> lacking_;  // by job
    void warnOfMissing();
    std::vector<std::pair<EntityId, std::string>> notHere_;  // ways out of this level, and what there is to say about them
    std::set<std::string> warned_;                           // what was said already
    bool exitsKnown_ = false;
    std::string storyWaits_;  // see storyWaitsFor
    Vec3 endsAt_;
    EntityId openedFor_ = kNoEntity;  // the door in the way, and where the player was when it first was: of two that open it
    Vec3 openedFrom_;                 // the nearer one then stays the one, or the search for the way starts anew at every step
    mutable std::map<EntityId, Vec3> barFrom_;  // the same for what stands in the way right here, until he is well away from there
    // The locked doors of the level: those whose key lies about, and all others.
    struct Locks {
        std::vector<std::pair<Aabb, EntityId>> fields;  // of those that are shut, what hurts and is nothing solid
        std::vector<FloorWay::Shut> shut;
        std::vector<std::pair<Aabb, EntityId>> keys;
        std::vector<EntityId> doors;  // of `shut`
        EntityId doorOn(const std::vector<Vec3>& line, bool forGood = false) const;  // the first of those that may open, or of those that never do
        std::vector<Aabb> open;  // where the leaves of open ones stand
        EntityId keyFor(const std::vector<Vec3>& line) const;  // the first one that whoever goes along there needs
        bool on(const std::vector<Vec3>& line, bool forGood) const;  // whether it leads through another one; or one that never opens
    };
    static bool burns(const Entity& e);  // a fire or a field that hurts now
    bool inFire(Vec3 feet) const;         // whether one stands in such a one there
    bool mayBurn(const Entity& e) const;  // or soon again
    void watchFires();
    Locks locksOnTheWay();
    // Those and the doors of the first Ark, which are of a kind of their own. Once the opening is over nothing opens a locked one.
    Locks locksAndArk();
    EntityId wayBomb_ = kNoEntity, wayBombGate_ = kNoEntity;  // what has to be blown up, and for the sake of what
    std::map<EntityId, std::set<EntityId>> behindIt_;  // what opens a door but is on its other side
    std::set<EntityId> byGoal_;                         // locked doors that nothing but the goal itself opens: no way to it leads through them
    EntityId byGoalFor_ = kNoEntity;                    // that goal
    std::set<EntityId> allBehind_;                      // doors that nothing on this side opens
    std::map<EntityId, bool> fields_;  // the force fields there are now, and whether something opens them
    size_t fieldsAsked_ = 0;
    EntityId openerOf(const Entity& door) const;  // whom or what to go to for a door that only the mission opens
    EntityId lockOn(const Entity& door, bool orMakes = false) const;  // what hangs on it and can be ground open with what is in the bag, or could be made of it
    // The arrow rather leads through a gate that may open by itself than through one that only a switch opens which the
    // player cannot get to. Which ones those are is found out bit by bit.
    std::vector<Aabb> gatesToAvoid();
    void lookForGates(const std::vector<Aabb>& closed);
    bool floorAt(Vec3 at, float& height, uint32_t contents = kContentsSolid, float above = 60) const;
    bool hasRoom(Vec3 feet) const;
    void letGo(struct Zipline line);
    Fits wayFits() const;
    bool openGround() const;
    bool ontoRoad(Vec3& on, bool& toCar);
    bool leaveShed();
    bool drive(const GameInput& in);  // false when the player got out
    void bringCar(const Event& e);    // another vehicle for the player, or the same at another place
    void signal(const Event& e);
    void findCar();
    void arriveByCar();
    void carFollows();
    void takeCar(GameAssets::Car& kind);
    GameAssets::Car* garageCar() const;
    bool onFootHere() const;  // on a trip without vehicles
    void fetchCar(bool anyway = false);  // to the road near who wakes up on foot far away from it, or cannot get to it
    void missCar();
    void missWay();                      // watches for the latter
    bool carInPit() const;
    bool foughtHere() const;
    // Things that the level set down leave the road from there on open for who walks, but too narrow for a vehicle.
    bool barsCars(const std::vector<RoadPoint>& way, size_t from, float further = 2500, bool level = false) const;  // `level`: also what the level itself leaves too narrow, such as a footbridge
    void tellNarrow(float pedal);
    bool walksOn(float most) const;
    bool isBarrier(EntityId id) const;
    void readyCar(bool turn);  // sees to it that one can drive off from where it is; `turn`: the way to go is ahead
    void enterCar();
    bool leaveCar();
    bool thrownOff(Vec3 went);  // went: the vehicle's velocity before this step
    void landThrown();
    void offCar(Vec3 feet);
    std::string itemName(const std::string& item) const;
    void collectThings();
    void arm();
    void lowerHands(const GameInput& in);
    void useWeapons(const GameInput& in);
    void equip(const std::string& weapon);
    void restock();    // enough to go on with, for the weapon in his hands and the pistol
    void clearFlying();
    void keepCount();  // what is in the gun, in the inventory
    void hit();
    void fireGun();
    void seekLock();
    void turnBarrel();
    float reach(const WeaponDef& gun) const;  // how far its shots go
    bool stand_ = false;                      // the player shoots from one, see JobTrip
    void stepStand();
    Vec2 sway() const;  // yaw and pitch that an unsteady hand adds
    // When something happens in a clip of the hands, in seconds, and how often; 0 if it does not.
    float handsEvent(const std::string& alias, const char* type, size_t* count = nullptr) const;
    float clipSeconds(const std::string& alias, float fallback) const;
    const std::string& handsAlias(const std::string& alias) const;  // as this weapon calls it
    const Entity* container(Vec3 eye, Vec3 ahead) const;
    void take(const std::vector<LootItem>& items, const std::string& own = {});  // own: how it sounds to pick that up
    void got(const std::string& item, int count, const std::string& hint = {});  // tells it, as soon as nothing else is told
    void tellGot();
    void shareRounds(std::vector<LootItem>& items);
    std::string whereToBuyFor(const std::string& ammo) const;  // a hint, if these are the first rounds for a gun that is not there yet
    void handle(const Event& e);
    void showSpawned(const Entity& e);
    void listPickup(const Entity& e);  // if it is something to take
    void take(size_t pickup);  // with what would go away because of it
    bool canCarryMore(const std::string& item) const;
    void startFilm(EntityId camera, const std::string& animation);
    void stepFilm();
    void backFromFilm();
    void passSpeech();
    void makeParts();
    void beginParts();
    void storeParts();
    bool stepParts(const GameInput& in);
    void stepDirected(bool skipping = false);  // one of the many steps at once that a skipped film takes
    std::string partKey(const GamePart& part) const;
    void noteSounds();
    void placeBodies();
    float turnScale() const;
    bool throughScope() const { return gun_.scoped() && gun_.zoom() > 0.6f; }  // the eye is at it
    void stepParked();
    const char* unsettled(bool leaves) const;
    void buryDead();
    void checkpoint();
    EntityId carrierOf(EntityId part) const;
    bool wakeOn(EntityId lift);
    void leaveDeadlyPlace(bool astray = true);  // no: he could stand there, and went to his death himself
    void addPassages();
    bool onlyHeard(EntityId id) const;  // an entity that is only there to be heard: a loudspeaker
    const Entity* gateAhead();
    const Entity* liftTo(Vec3 goal, float& least, const Vec3* car = nullptr) const;  // `car`: from where it can be driven to
    float roadEffort(Vec3 from, Vec3 goal, bool driving, bool fetches = false) const { return WayGuide::effort(assets_.roads, from, goal, driving, shutPieces(), false, fetches); }
    // What the player has to walk into to be put where a way leads on to the goal, if none does from here.
    const Entity* carriedTo(Vec3 goal);
    bool throughWall(const std::vector<Vec3>& line);
    bool walksUpTo(Vec3 there, float& far);
    bool hasBombCar() const;
    EntityId lastBombCar(const Entity& store);  // the same for the car that blows that up
    float noBombCar_ = 0;
    void lastGrinder();                 // and for the lock before him
    std::function<void()> askAside_;    // between two looks for the way
    WayGuide asideGuide_;
    std::optional<Vec3> aside_;         // a few steps from here, from where the paths know a way round what is shut
    Vec3 asideTo_;
    Vec3 asideFrom_;                    // where he stood when these were asked about, a bit for each
    uint32_t asideTried_ = 0;
    uint64_t asideSince_ = 0;
    int asideNext_ = 0;
    std::optional<Vec3> stepsAside();   // the next place to ask about
    EntityId grindsAt_ = kNoEntity;     // the one that the arrow led to
    float noGrinder_ = 0;               // seconds beside it without the tool
    EntityId lastRounds(const Entity& target);  // to shoot that with, if there is nothing else; see last_rounds.cpp
    void seekRounds();                          // one look per step
    void lineUpRounds();
    std::optional<Vec3> viewOf(const Entity& core);  // the nearest place to go to where coreInView holds
    const Entity* openerOnTheWay(const Entity** which = nullptr, bool any = false) const;  // of a closed gate close by, on the way that is planned now; also a trigger, or somebody who has to die
    void wholeGates(std::vector<Aabb>& closed, const std::vector<Aabb>& all) const;
    // The console that brings the vehicle down again from where a platform took it. `rides`: it is under way.
    const Entity* liftDown(Vec3 goal, bool& rides) const;
    const Entity* toUseAt(const Objective& o);
    void shutForCar(const std::vector<Vec3>& line);  // what the player cannot go through there
    EntityId blockedBy(const std::vector<Vec3>& line);
    EntityId switchedOff(const std::vector<Aabb>& closed) const;
    std::vector<FloorWay::Shut> liftsAbove(std::set<EntityId>& of) const;
    bool wayAboard(const std::vector<FloorWay::Shut>& lifts, const std::set<EntityId>& of);
    struct Boarding {
        Vec3 at;
        float left;   // to walk
        size_t next;  // the place after it; the first one is the platform
    };
    std::map<EntityId, std::vector<Boarding>> boarding_;  // of each lift, when it is above
    bool aroundMovingLift(const Aabb& box) const;
    EntityId openerOfBar(EntityId bar) const;
    std::vector<Aabb> openFromBehind(const std::vector<Aabb>& closed, EntityId goal);
    bool belowTheLevel() const;
    void makeRoom();  // around the player, if he is stuck in something
    bool cutsOff(const Entity& mover) const;
    bool atAnEdge() const;
    bool underGuns() const;
    bool guarded(Vec3 feet);
    void leaveGuardedPlace();
    void animateHands(float dt);
    void playHands(const std::string& alias, bool loop, float fade = 0.05f);
    bool handsHave(const std::string& alias) const;
    Axis playerAxis() const;

    const GameAssets& assets_;
    GameOptions options_;
    std::unique_ptr<JobLog> jobs_;
    std::unique_ptr<World> world_;
    std::unique_ptr<LevelSolids> solids_;
    std::vector<std::unique_ptr<GamePart>> parts_;
    GamePart* director_ = nullptr;  // whose view it is; null: the player's
    GamePart* seat_ = nullptr;      // where the player sits; null: nowhere
    std::vector<Target*> targets_;
    std::vector<Hum> hums_;
    bool places_ = true, calm_ = false;
    CalmGlow calmGlow_;
    void drawAll(DynamicFrame& frame);
    double nextSplatter_ = 0;
    double rowFrom_ = -10, rowUntil_ = -10;  // see goesOff()
    bool tears_ = true, tore_ = false;  // tore_: the last hit took a body apart
    std::unique_ptr<Allegiance> sides_;
    EncounterBoard board_;
    bool mixed_ = false;
    bool joins(const Entity& e);  // somebody who can fight, against the player or for them
    void mix();
    float playerDamage_ = 1;
    struct Lens {
        float fovX = 0, turn = 1, share = 0;
    } lens_;
    std::vector<std::unique_ptr<Bandit>> bandits_;
    std::unordered_map<EntityId, Bandit*> banditOf_;
    std::mt19937 rng_, looksRng_, luckRng_;
    Phase phase_ = Phase::Playing;
    uint64_t ticks_ = 0, roomAgain_ = 0;
    float rest_ = 0;    // time not simulated yet
    float ahead_ = 1;   // where between the last two steps the picture is

    // Player.
    CharacterMotion motion_;
    float thrownFor_ = 0;  // seconds in the air since the vehicle threw him off, 0: it did not
    Vec3 thrownFrom_;
    MotionTuning tuning_;
    Vec3 before_;
    float eyeBefore_ = 0;
    float yaw_ = 0, pitch_ = 0, kick_ = 0, kickYaw_ = 0, kickTo_ = 0, kickYawTo_ = 0, kickHold_ = 0;
    bool kicking_ = false;
    float eyeHeight_ = 0, standEye_ = 0, crouchEye_ = 0;
    bool crouching_ = false, jumpHeld_ = false, useHeld_ = false, healHeld_ = false, fireHeld_ = false;
    Vec3 wish_;                        // where the stick points, in the level
    float pushing_ = 0;                // against a settler, seconds
    EntityId letBy_ = kNoEntity;       // the one who lets the player through
    float stride_ = 0, handsMove_ = 0;  // where in two steps the hands swing, and how much
    float quietFor_ = 0;  // for so long nobody has threatened and the hands have done nothing
    float lowered_ = 0, friendFor_ = 0, readyFor_ = 0;  // the hands; how long yet after he looked away; how long yet after they were used
    float walked_ = 0, sinceHurt_ = 1e9f, healing_ = 0, healWait_ = 0, fallSpeed_ = 0;
    float sprintWait_ = 0;     // who has just fired does not sprint
    bool sprints_ = false;
    enum class Gait : uint8_t { Run, Sprint, Slow, Crouch, Landing, Count };
    std::string stepTables_[size_t(Gait::Count)];
    void footstep(Gait gait);
    float hurtYaw_ = 0, hurt_ = 0, hitMark_ = 0, calmFor_ = 0;
    bool killMark_ = false;
    Senses senses_;
    Talk talk_;  // of those who fight
    struct Hurt {
        float amount, yaw;
        std::string how;
    };
    std::vector<Hurt> hurts_;  // by hurtPlayer(), until the level reports them
    void feelHit(const Event& e);
    void spatter(const std::string& how, float damage, float distance);
    void stepSenses();
    int kills_ = 0;
    Gun gun_;
    Inventory inventory_;
    struct Belongings {
        const Game* game = nullptr;  // null: it is gone
        std::map<std::string, int> last;
    };
    std::shared_ptr<Belongings> belongings_;  // with the story, which outlives this
    LootTables loot_;
    std::set<EntityId> containers_;                       // that have not been opened
    std::vector<Projectile> flying_, launched_;
    FlightTrail trails_;
    Aim aim_;
    uint32_t struck_ = 0;
    bool fliesNow_ = false;  // each has its turn: what it launches joins them only afterwards
    std::vector<std::pair<EntityId, ClipVolume>> waters_;  // that a current can go through; read when it first does
    bool watersKnown_ = false;
    uint64_t soundOwner_ = 1ull << 54;
    uint64_t rideHeard_ = 0;     // owner of the sounds of the zipline that somebody hangs on
    bool chargeHeard_ = false;   // the gun loads itself up, to be heard
    Upgraded upgraded_;  // the gun in the hand
    std::string switchTo_, throwing_;
    EntityId lockOn_ = kNoEntity;
    Vec3 lockAt_;
    std::vector<SpentCase> spent_;
    struct Ejector {
        Vec3 at{16, -5, -5}, way{0, -0.9f, 0.4f};  // as the eye sees it: ahead, left, up
    } ejector_;
    float lock_ = 0, barrelAt_ = 0, barrelSpeed_ = 0;
    float switchFor_ = 0, blowFor_ = 0, blowAt_ = 0, throwFor_ = 0, throwAt_ = 0, throwOut_ = 0.17f, grenadeWait_ = 8;
    float blowSeen_ = 0;  // 0 to 1: the hands are shown as in a blow
    bool combatHeld_ = false, thrown_ = false;
    std::vector<Vec3> ride_;  // the rest of the zipline
    EntityId rideOn_ = kNoEntity;
    float rideSpeed_ = 0;
    Vec3 stood_, stoodLocal_;  // with both feet on something, and where on it
    EntityId stoodOn_ = kNoEntity;
    struct CarStood {
        Vec3 at;
        float yaw = 0;
        bool known = false;
    } carStood_;  // the vehicle that he drives, when it was last on its wheels
    bool carStands() const;
    bool stoodKnown_ = false;
    Vec3 safePlace_;
    bool shutBehind_ = false;  // a door, for good; time to remember the place
    EntityId safeOn_ = kNoEntity;  // a lift for one; then safeLocal_ is the place on it
    Vec3 safeLocal_;
    struct SafePlace {
        Vec3 at, local;
        EntityId on;
        float yaw;
    };
    // Whoever fell somewhere that nothing leads out of is put back up.
    struct Fall {
        SafePlace from;
        Vec3 at;             // where it ended
        float top = 0;       // of the way down
        float tried = 0;     // seconds of wanting to get away
        float stays = 0;     // the same, without a fall
        bool known = false;  // `from`: after loading nobody knows
        bool asks = false;
        PitSearch pit;       // whether something leads out of there, for a few steps
    } fall_;
    bool begins_ = false;
    void stepFall(float wish);
    // The same for a large hall far below, such as the bottom of a level, that one may walk about in for long.
    struct Hall {
        SafePlace from;
        Vec3 at;
        float tried = 0;
        bool known = false, asks = false;
        bool again = false;  // the search is the second one, with leaps like his
        PitSearch pit;
    } hall_;
    void stepHall(float wish);
    void outOfHall(const Aabb& all, const char* what);
    bool underTheLevel() const;
    bool caught() const;
    struct Lid {
        Vec3 at, lowAt, stood;
        float tried = 0, all = 0, still = 0;  // the first anew with every low gap; the last without getting on in one
        std::vector<std::pair<EntityId, Vec3>> lifts;  // about there, and where they were
        PitSearch room;
    } lid_;
    void stepLid(float wish);
    bool ontoIt(EntityId lift, float lowest, float highest, const PitSearch* notIn, Vec3& best, float& least);
    void putOnto(const Entity& lift, Vec3 at, const char* why);
    struct LiftAway {
        EntityId lift = kNoEntity;
        Vec3 from;
        float tried = 0;
    } liftAway_;
    void stepLiftAway(float wish);
    bool onwards(Aabb pit);
    bool treadAt(Vec3 at, float& height) const;
    bool nothingHelps(Aabb pit, float around) const;  // that can be used, climbed or moved
    // Whoever has got into a gap that he does not get out of again is put beside it.
    struct Wedged {
        Vec3 at;
        float tried = 0;  // seconds of wanting to get away from there
        WedgeSearch search;
        bool low = false;  // he cannot stand up there
    } wedged_, niche_;
    void stepWedged(float wish);
    bool standsAt(const SolidQuery& solid, Vec3 at) const;
    void stepNiche(float wish);
    bool leadsOnFrom(Vec3 at);
    float filledFor_ = 0;  // seconds of wanting to get away from where something has come to rest on him
    Vec3 filledAt_;
    void stepFilled(float wish);
    float shutFor_ = 0;  // seconds of wanting to get on by what has shut for good, with him on the wrong side
    Vec3 shutAt_;
    void stepShutOut(float wish);
    struct ShutIn {
        PitSearch room;
        Vec3 at;
        float tried = 0, all = 0;       // seconds: since it was last looked at, and in there
        std::vector<Aabb> shut;
        std::vector<std::pair<EntityId, bool>> through;  // doors that he was put behind, and on which side: once on each
    } shutIn_;
    bool olderDoors_ = false;  // this level was saved when one still walked through locked doors
    void stepShutIn(float wish);
    // What a search for whether he is caught may trace in this step: nothing in those in which the arrow looks for its way, which
    // take long enough. Not less in the others, for in a wide hall he would wait much longer to be let out.
    bool arrowLooks() const { return ticks_ % 30 == 1; }
    int tracesNow() const { return arrowLooks() ? 0 : kTracesPerStep; }
    // Outdoors on a ledge or in a hollow that nothing leads up from, and below it only what kills: back to the road.
    struct Ledge {
        Vec3 at;
        float tried = 0;  // seconds of wanting to get on, about there
        WayOutSearch search;
    } ledge_;
    void stepLedge(float wish);
    std::vector<Vec3> roadNear(Vec3 feet, float far, float apart) const;  // the nearest first
    bool shutFromBeyond(EntityId bar, Vec3 at, Vec3 onward) const;
    bool shownBeyond(EntityId bar, Vec3 at, Vec3 onward) const;
    bool shutsAfterHim(EntityId bar, Vec3 at, Vec3 onward);
    bool backBehindShut();  // for where the arrow does not lead through what has shut
    std::vector<SafePlace> earlier_;  // the last ones, some way apart
    struct Step {
        Vec3 feet;
        float yaw;
    };
    std::vector<Step> lately_;  // where the player was since that, second by second; the oldest first
    void unlockSafePlace();
    std::vector<Vec3> wayOut_;   // corners still ahead, out of a trailer or the like
    WayOutSearch outSearch_;     // for the next ones
    uint64_t searchOut_ = 0;     // not again before this tick
    VainTries tries_;            // to get on, on foot in open country
    WallBefore wallBefore_, gapBefore_, farBefore_;
    std::vector<Vec3> beyondGap_;  // the road near, if there is one before it and nothing leads straight past it
    std::optional<Vec3> obstacle_;  // that it leads round
    ArrowSway sway_;
    ArrowHold hold_;
    bool wayFoe_ = false;  // the arrow shows who has to fall first, see GamePart::foe
    void holdArrow();
    bool atHand() const;  // what the arrow leads to can be used from here
    OutOfReach noCar_;
    int missed_ = 0;  // how often he has tried for long
    void watchArrow();
    bool outOfShed_ = false;     // what wayOut_ is for; else it leads round something
    bool outNarrow_ = false;     // outSearch_ looks once more in small squares, as the large ones led nowhere
    bool downMountain_ = false;  // or a long way down to another road: the nearest one draws him back to the cliff
    float sparedFor_ = 0, sinceBack_ = 1e9f;  // after coming back
    bool helpedUp_ = false;
    int deadlyPlace_ = 0;   // times in a row that he died there as soon as he was back; at once kDeadly if he had not stirred
    bool stirred_ = false;  // has walked or jumped since he is back
    int64_t landed_ = -10;  // the tick when a fall last hurt him
    int fallen_ = 0;                          // times in the same fight
    // How often in a row he fell about here. From the third time on he finds rounds and bandages on himself, from the fifth
    // on enemies hurt him less, or whoever comes to a hard fight with nothing left would stay there for good. Not where
    // it is a contest.
    int inRow_ = 0;
    int abyss_ = 0;  // of those by a fall or the like, on foot
    EntityId abyssBy_ = kNoEntity;  // what did that
    int sameAbyss_ = 0;             // and how often in a row the same one
    bool wakeByCar();
    bool wakeBeyond();
    // Off a lift, that is where he comes back to if it has gone down without him since: it may never come again.
    struct OffLift {
        EntityId lift = kNoEntity;
        Vec3 at, stop;        // where he got off, and where it stood then
        float yaw = 0, rests = 0;
        bool off = false;     // else `at` is still on it
    } offLift_;
    void watchLift(bool taken);
    void leaveLostLift();
    Vec3 fellAt_;
    EntityId felledBy_ = kNoEntity;
    static constexpr int kHardPlace = 3, kHarderPlace = 5;
    bool helped() const;
    float safeYaw_ = 0, deadFor_ = 0;

    // Mission.
    std::vector<Pickup> pickups_;
    EntityId useTarget_ = kNoEntity;
    std::unordered_map<EntityId, Vec3> doorMiddles_;  // in their own space
    bool complete_ = false;
    std::string prompt_;
    std::string objective_, title_, text_, area_;
    float messageFor_ = 0, fade_ = 0, comesUp_ = kComesUp;
    bool climb(const GameInput& in, Vec3 wish);
    bool climbing_ = false;
    float letGo_ = 0;   // for so long no ladder is taken hold of
    float onEdge_ = 0;  // pushing toward one from above
    Vec3 stepOver_;     // where to, over the upper end of one; zero for not
    std::string stepSound_, music_;
    bool rising_ = false;
    void riseClock(double seconds, const GameInput& in);
    double riseTime_ = 0, riseTap_ = -1;
    int riseDown_ = 0;  // thumbs
    bool updating_ = false;
    bool carWedged_ = false;  // it stands in something
    int putBack_ = 0;  // times in a row about putBackAt_
    Vec3 putBackAt_;
    float slowFor_ = 0;            // seconds that he drives and hardly gets on
    int slowTimes_ = 0;            // how often about slowAt_
    Vec3 slowAt_;
    Vec3 narrowAt_{1e9f, 0, 0};  // where he was told last to go on on foot
    float pace_ = 1;
    float slowed_ = 1;  // by that, besides pace_
    uint64_t musicUntil_ = 0;
    bool scriptMusic_ = false;  // see levelMusic()
    GameInput tapped_;  // buttons pressed since the last step
    // Movers under way on their splines.
    struct Travel {
        EntityId entity = kNoEntity;
        std::string script;  // the name of the flight
        Flight flight;
        Curve curve;
        float time = 0;
        Vec3 offset;     // from the start of the curve
        Axis axis;       // at the start
        float yaw = 0;   // of the curve there
    };
    std::vector<Travel> travels_;
    std::string mission_;  // the job this level is about

    // Campaign.
    std::unique_ptr<People> people_;
    std::unique_ptr<Car> car_;
    std::optional<std::string> carFollows_;  // key of the one he drove last, in another open country
    std::vector<Parked> parked_;
    Vec2 carLook_;
    struct News {
        std::string title, text;
        float seconds;
    };
    std::deque<News> news_;
    float saidNothing_ = 0, newJobFor_ = 0;  // for how long nobody has; and that a new job waits to be told of
    std::vector<std::pair<std::string, int>> got_;  // what is told as things received, or is yet to be, by name
    std::string gotHint_;
    float gotFor_ = 0;  // how long that has been on the screen; 0: not yet
    std::set<std::string> opened_, searched_;  // containers and bodies, by name
    bool saveWish_ = false;
    float sinceSpare_ = 0;  // since the last save of either kind
    float sinceSave_ = 0, health_ = 0;  // health_: brought along; 0 for all of it
    bool acceptHeld_ = false, recoverHeld_ = false;
    bool wayKnown_ = false, wayToCar_ = false;
    uint64_t hollow_ = 0;  // since when he is in the hollow of something that never moves, and nothing leads out
    EntityId carLeftFor_ = kNoEntity;  // on foot to this goal after all, half way to the vehicle
    Vec3 carLeftGoal_, carLeftAt_;
    Vec3 way_, wayTo_;  // where to head for now, and in the end
    WayGuide guide_;
    void markMan(DynamicFrame& frame) const;
    Aside<FloorWay> floorWay_;
    int lost_ = 0;           // for so many steps it has looked while there was no arrow
    bool wayAsked_ = false;  // there is something to go to
    float unreached_ = 0;    // seconds of that with somebody who has to fall and stands where no way leads
    float noWayFor_ = 0;     // seconds of quiet without a way there
    float beforePart_ = 0;   // and before something on the way out that nobody opens
    Aside<LastStretch> lastStretch_;
    std::vector<Vec3> overLand();
    bool straightOn();
    Vec3 straightTo_, notFrom_;  // the goal that it went straight to, and where that turned out not to be free
    bool straight_ = false, notStraight_ = false;
    StaysShut staysShut_;
    Vec3 wayFloorAt_;  // where what the player stands on was when that was last looked for
    // What closed the way where the player stood, and opens by a switch or the like; and what closed the way to that. The
    // last of them comes first.
    struct Bar {
        EntityId id;
        Aabb box;
    };
    std::vector<Bar> bars_;
    EntityId barsFor_ = kNoEntity;
    EntityId barAhead_ = kNoEntity;
    std::vector<Aabb> carShut_;  // on the way to wayNoCar_ or the store now looked for
    EntityId carShutFor_ = kNoEntity;
    struct Behind {
        Aabb box;
        bool from = false;  // only from the other side
        int again = 0;
    };
    std::map<EntityId, Behind> behind_;
    EntityId behindFor_ = kNoEntity;
    int behindTurn_ = 0;
    bool wayStill_ = true;  // the player stands on nothing that moves
    int barSeen_ = 0, barsWait_ = 0;  // so many looks in turn
    size_t barsLooked_ = 0;  // for so many closed things that has been asked
    Aabb wayDoorBox_;  // of wayDoor_, where that is a gate and no door
    EntityId wayBlocked_ = kNoEntity;  // by this
    EntityId wayFor_ = kNoEntity;  // what the way was planned for, and where that was
    Vec3 wayForPlace_;
    EntityId wayFlame_ = kNoEntity, wayValve_ = kNoEntity;  // the valve of a flame or a gate on the way, and what turns it
    EntityId wayGate_ = kNoEntity, wayGateKey_ = kNoEntity;  // the last closed gate in the open, and what opens it
    std::vector<EntityId> gates_;  // those that a script opens for vehicles
    bool gatesKnown_ = false;
    std::vector<EntityId> blockers_;   // and by these before
    EntityId wayKey_ = kNoEntity, wayKeyFor_ = kNoEntity;  // to be fetched first, and what for
    EntityId leverOnTheWay(std::optional<Vec3>& onto) const;
    std::optional<Vec3> wayOnto_;
    bool insideClip_ = false;  // see SolidWorld::insideClip
    std::pair<EntityId, uint64_t> liftCalled_{kNoEntity, 0};  // the switch that the arrow led to, and when
    // Something that is shut on a road, found where there was no way on. Slanted things are given in small pieces.
    struct ShutRoad {
        EntityId by = kNoEntity;
        Aabb box;
        std::vector<Aabb> pieces;
    } shutRoad_;
    std::vector<ShutRoad> shutWalls_;  // what stands on roads for good, round which another one leads
    std::vector<Aabb> shutPieces() const;  // of all of them
    Vec3 fieldAsked_{1e9f, 0, 0};  // where the way was last found to end before a field
    Vec3 wallAsked_{1e9f, 0, 0};  // and where one was last looked for from
    ShutRoad shutOnRoad(Vec3 from, Vec3 goal, float ahead) const;  // the first one on the road, near its beginning
    EntityId lastRounds_ = kNoEntity;
    void getsToRounds(const Entity& rounds);  // or gives up on them
    bool outOfReach(EntityId rounds) const;
    std::map<EntityId, double> outOfReach_;  // rounds that he does not get to, and until when they are not asked about again
    EntityId roundsAt_ = kNoEntity;
    float roundsLeft_ = 0;
    double roundsNearer_ = 0;
    // The search for them: each thing that lies about costs a way through the level, too much for all of them in one step.
    struct RoundsSought {
        EntityId target = kNoEntity;
        std::vector<std::string> fit;
        int round = -1;  // -1: whether a blow does it
        std::vector<std::pair<float, EntityId>> left;  // the nearest last
        EntityId best = kNoEntity;
        float least = 1e30f;
        bool over = true, car = false;  // car: a bomb car, not rounds
        double since = 0, asked = 0;  // that it is over; that they were last wanted
    } sought_;
    EntityId viewFor_ = kNoEntity;  // see viewOf
    uint64_t viewSince_ = 0;
    std::optional<Vec3> viewFrom_;
    NavScratch viewScratch_;
    EntityId wayLever_ = kNoEntity, wayOpener_ = kNoEntity, wayNoCar_ = kNoEntity;
    Vec3 wayNoCarFrom_;
    Vec3 wayShortTo_, wayCheckedTo_;  // where a way over the ground is much shorter, and where it was asked last whether one is
    bool wayShort_ = false;
    std::vector<EntityId> shortShut_;  // what such a way to this place led through
    Vec3 shortShutTo_;
    uint64_t wayChecks_ = 0;  // until then
    EntityId wayDoor_ = kNoEntity, wayDoorFor_ = kNoEntity;  // one on the way that somebody has to open
    Openers openers_;
    NavScratch wayScratch_;
    struct Fire {
        bool on = false;
        int lit = 0;
        double last = 0;
    };
    std::map<EntityId, Fire> fires_;
    std::vector<Vec3> walls_;  // where the characters' paths go through what stops the player
    bool wayNone_ = false;  // nothing leads to the goal over any floor from here
    EntityId wayNoneFor_ = kNoEntity;
    bool switchesKnown_ = false;
    std::vector<EntityId> switches_;
    struct Beyond {
        std::vector<EntityId> closed, avoided;  // by their switches
        Vec3 goal, from;
        bool noOther = false;
        int wait = 0;  // so many times more until it looks again
    };
    Beyond beyond_;
    bool bound_ = false;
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
    size_t noted_ = 0;  // how many of them the parts have heard
    std::function<SoundNature(const std::string&)> nature_;
    std::vector<std::string> log_;
    std::set<std::string> endless_;  // loops of the script already told of
    friend class Means;
    std::string means_;                       // see deeds.h
    std::map<std::string, int> killsWith_;    // of one turret, bomb car or such
    std::map<std::string, std::vector<ImpactLook>> impacts_;  // by table
    struct ShotLight {
        EntityId by;
        Shine shine;  // when it began
        float age = 0;
    };
    std::vector<ShotLight> shotLights_;
    std::deque<Effect> effects_, marks_;  // where `show_` has nothing
    ParticleShow show_;
    uint64_t shots_ = 0;

    // First-person model.
    const CharacterModel* hands_ = nullptr;
    const CharacterModel* held_ = nullptr;   // the weapon in them
    const CharacterModel* spare_ = nullptr;  // about to be thrown, in the left hand
    ClipPlayer handsPlayer_, heldPlayer_;
    std::string handsAlias_;
    std::shared_ptr<const AnimClip> restClip_;  // how bare hands hang down; null for weapons
    float muzzleFlash_ = 0;
    float sinceFlash_ = 100, flashSize_ = 1;  // since the last shot; of this one: see ownFlashSize
    bool blastFollows_ = false;       // on a shot of it
    std::optional<FxPart> ownFlash_;  // what the gun in hand shows when it fires
    void findOwnFlash();
    std::vector<JointMatrix> joints_, palette_;
    Pose pose_;
};

const char* phaseName(Game::Phase p);

// How large the flash at the muzzle of the player's gun is, so many seconds after the one before. One that comes back three times
// a second or faster has to be smaller, or a dark place flashes with it (rage_play --flashes).
float ownFlashSize(bool automatic, float sinceLast);

}  // namespace rage::game
