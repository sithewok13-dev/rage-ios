// Everything a playable level needs besides what is drawn of it. Filled from the game's data by loadGameAssets,
// off the main thread, or by hand in tests.
#pragma once
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>

#include "engine/ai/nav/nav_mesh.h"
#include "engine/formats/particle_decl.h"
#include "engine/formats/resources.h"
#include "engine/formats/screen_video.h"
#include "engine/game/cinematic/music_cues.h"
#include "engine/game/play/bandit_moves.h"
#include "engine/game/play/character_model.h"
#include "engine/game/play/cloth.h"
#include "engine/game/play/gore.h"
#include "engine/game/play/level_effects.h"
#include "engine/game/play/script_flights.h"
#include "engine/game/play/senses.h"
#include "engine/game/play/solids.h"
#include "engine/game/play/strings.h"
#include "engine/game/play/water_part.h"
#include "engine/game/play/weapon.h"
#include "engine/game/race/car_fit.h"
#include "engine/game/vehicle/roads.h"
#include "engine/game/vehicle/vehicle_model.h"
#include "engine/game/world/world.h"
#include "engine/scene/level_provider.h"

namespace rage::game {

// Pictures the game draws itself, as meshes of the scene: see addEffects.
struct EffectMeshes {
    uint32_t glow = kNone;    // a unit square facing +x with a soft white disc
    uint32_t mark = kNone;    // the same with a dark spot, for bullet holes
    uint32_t streak = kNone;  // two crossed unit strips along +x from 0 to 1, for tracers
};
// What fights need; game_effects.cpp.
void addParticles(const GameData& game, DeclLibrary& decls, ParticleLibrary& out);
// Appends them with their materials and textures. Call before the scene goes to the renderer.
EffectMeshes addEffects(Scene& scene);

// What the game has to know of a sound that something sets off once.
struct SoundNature {
    bool loops = false;
    std::string channel;
};

struct GameAssets {
    std::function<SoundNature(const std::string&)> nature;  // for tests; empty: as the sounds of the game say
    std::string map;           // "game/wasteland1/ghost_hideout"
    std::string playerStart;   // empty: the level's default
    std::string entities;      // text of the .entities file
    std::shared_ptr<DeclLibrary> decls;
    ClipSource volumes;
    std::shared_ptr<const LightField> light;  // of the scene: for the shadows of the sun
    std::vector<std::string> thrownLights;  // the entity of each of Scene::thrown
    std::vector<std::vector<std::string>> lookLayers;  // of each of Environment::areas
    std::map<std::string, GoreDef> gore;       // by lower case name of the decl
    std::map<std::string, BreakDef> breakables;  // the same
    std::map<std::string, WaterSheet> waters;  // by the render model of the entity
    ShapeSource shapes;
    SolidWorld solids;
    NavMesh nav;               // may be empty: characters then walk straight at things
    NavMesh largeNav;          // for those too big for the other one; empty where there are none
    std::map<std::string, std::shared_ptr<const MoveTable>> moves;  // by lower case name of the animation web
    StringTable strings;
    std::map<std::string, Flight> flights;  // of movers, by script object
    std::string script;  // of the level, if the world is to run it
    std::string jobScript;  // of the level, with the files it includes: run instead while the player shoots from a stand there for a job
    std::vector<std::string> scriptParts;  // only these of it; none: all
    std::array<std::string, 4> levelMusic;  // for calm to fierce, 1 to 3; those the level's script names
    std::map<std::string, std::vector<MusicCue>> music;  // of the script's functions for cinematics
    AnimSource anims;          // may be null; nothing is animated then

    // Length of a cinematic, and the entities it sets off on the way with their times. May be null.
    struct Film {
        float seconds = 0;
        std::vector<std::pair<float, std::string>> triggers;
    };
    std::function<bool(const std::string& model, const std::string& animation, Film& out)> films;

    std::map<std::string, std::shared_ptr<CharacterModel>> models;  // by lower case name of the md6 def
    struct ObjectMesh {
        uint32_t mesh = kNone;
        Vec3 scale{1, 1, 1};
        Vec4 tint{1, 1, 1, 1};
        bool blinks = false;  // only marks where something can be put
        bool scenery = false;  // DynamicInstance::scenery
        bool ownLamps = false;  // DynamicInstance::ownLamps
        double flared = -1;   // when, in seconds of the game: gets brighter and goes out
    };
    std::set<std::string> switched;             // surfaces that the level hides and shows, in lower case
    std::map<ClothShape, uint32_t> cloths;      // their meshes
    std::map<std::pair<std::string, int>, uint32_t> cables;  // of ziplines, by material and sides
    std::map<std::string, uint32_t> props;      // static models of things that fly, by lower case name; kNone if absent
    std::map<std::string, ObjectMesh> objects;  // level objects that may move, by lower case name of the entity
    struct ConsolePlace {
        uint32_t texture = kNone;  // for a MovingPicture
        Vec3 middle;               // as seen from the entity
    };
    std::map<std::string, ConsolePlace> consoles;  // of those, the ones that show something; see screen_part.cpp
    // Reads their files, also from several threads. Empty: they stay dark.
    std::function<bool(const std::string& path, std::vector<uint8_t>& out, std::string& error)> screenFiles;
    EffectMeshes effects;
    uint32_t roundLight = kNone;  // Scene::roundLight
    ParticleLibrary particles;  // may be empty
    SenseAssets senses;         // may be empty
    EffectLibrary effectDecls;  // may be empty
    float unitsPerMeter = 39.37f;

    // A vehicle of an open level that the player can come to own.
    struct Car {
        std::string entity;  // that stands for it in the level
        std::string key;     // item one needs to drive it; may be empty
        VehicleSpec spec;
        VehicleModel model;
    };
    std::shared_ptr<Car> car;                      // the first one; null where nobody drives
    std::vector<std::shared_ptr<Car>> laterCars;  // the others, one for each key
    Car* carFor(const std::string& key) const;  // null if there is none
    bool isOwnCar(const std::string& entity) const;
    std::map<std::string, std::shared_ptr<Car>> bombCars;  // steered from afar by the player, or by enemies; by entityDef
    // That the player drives for one job only, by the lower case name of the entityDef.
    std::map<std::string, std::shared_ptr<Car>> borrowed;
    // Those of others, by the lower case name of the vehicle's entityDef; see car_combat.h.
    std::map<std::string, std::shared_ptr<Car>> foes;
    // Those of the ride that opens the game, by name of the entity. Only when it was asked for; see opening_part.cpp.
    std::map<std::string, std::shared_ptr<Car>> openingCars;
    // The same for those that drive about while a job has the player there for itself alone; see driven_part.cpp.
    std::map<std::string, std::shared_ptr<Car>> rideCars;
    RoadNetwork roads;
    CarWishes wishes;   // that it was loaded with
    bool opening = false;              // the same, see Campaign::opening
    std::set<std::string> tripLayers;  // and Campaign::tripLayers
    bool race = false;  // the level is there for a race: `car` is what the player races with, `foes` are his rivals

    std::shared_ptr<const GameData> game;     // kept open for sounds and animations read later
    std::shared_ptr<ClipLibrary> clips;

    const CharacterModel* model(const std::string& def) const;
    // Textures of the scene for the films on screens, by number; kNone where the level has no such screen.
    std::array<uint32_t, 6> screens{kNone, kNone, kNone, kNone, kNone, kNone};
    // Where in the level they hang, as spheres.
    struct ScreenPlace {
        size_t screen;
        Vec3 at;
        float radius;
    };
    std::vector<ScreenPlace> screenPlaces;
    std::map<std::string, std::shared_ptr<const ScreenVideo>> screenFilms;  // that need no file; for tests

    // What to pass to the level loader so that the scene has what the game draws. Moves the vertices out.
    void addTo(LoadOptions& options);
    // Finds the meshes again in the loaded scene and adds the effects.
    void bind(Scene& scene);

    // The links between the floors of `nav` are still being looked for, in a thread, when loadGameAssets returns. This waits
    // for them, and bind() calls it. Before that nobody may use `nav` or move the whole of this; to destroy it is fine.
    void settle();
    bool settled() const { return !paths_; }
    std::string loadTimes;  // for the log: what of the loading took how long

    struct PathWork;
    std::shared_ptr<PathWork> paths_;  // the last member, so that it ends before what it works on goes
};

// What an entity of the level needs besides what is drawn where it stands: names of md6 defs and of static models, in
// lower case. Each kind of machine adds its own; see part.h.
struct AssetWishes {
    std::set<std::string> models, props;
};
void wishDropShip(const std::string& className, const Field& fields, DeclLibrary& decls, AssetWishes& out);
void wishDrone(const std::string& className, const Field& fields, DeclLibrary& decls, AssetWishes& out);
void wishEnemyTurret(const std::string& className, const Field& fields, DeclLibrary& decls, AssetWishes& out);
void wishMountedGun(const std::string& className, const Field& fields, DeclLibrary& decls, AssetWishes& out);
void wishRcBase(const std::string& className, const Field& fields, DeclLibrary& decls, AssetWishes& out);

// Whether a level has a mission that can be played by itself. `level` is a LevelInfo::id.
bool isPlayable(const std::string& level);
std::string mapOfLevel(const std::string& level);

// `wishes`: how the player's vehicles are fitted out, and what a race brings; see carWishes.
// `opening`: with the cast and vehicles of the way from the Ark to Hagar, about 25 MB; see Campaign::opening.
bool loadGameAssets(const std::string& gameDir, const std::string& map, GameAssets& out, std::string& error, const CarWishes& wishes = {}, bool opening = false, const std::set<std::string>& tripLayers = {},  // of a JobTrip
                    const std::string& language = "english");  // see GameData::preferLanguage

}  // namespace rage::game
