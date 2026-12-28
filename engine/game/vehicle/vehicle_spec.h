// What a vehicle is like: everything read from the game's `vehicle` decl, the entityDef that uses it and the
// curves it names, plus the few numbers that only the original program knew. Those are marked "ours".
//
// Lengths are world units (inches), z up, x ahead, in the space of the model: z = 0 is where the wheels touch
// flat ground.
#pragma once
#include <array>
#include <string>
#include <vector>

#include "engine/game/vehicle/curve_table.h"
#include "engine/game/world/decl_library.h"

namespace rage::game {

constexpr float kMilesPerHour = 17.6f;  // in inches per second

struct WheelSpec {
    std::string joint;
    Vec3 hub;             // centre of the wheel at rest, from the model
    float radius = 17;
    float up = 15, down = 5;  // travel from there
    CurveTable lateral{1.2f}, longitudinal{2.0f};  // friction by slip angle in degrees
    float steering = 0;   // share of the steering angle
    bool drive = true, handbrake = true;
    // Joints of the suspension that turn when the wheel moves.
    struct Lever {
        std::string joint, alignTo;  // alignTo: keeps pointing there; otherwise it carries the wheel
    };
    std::vector<Lever> levers;
};

struct SurfaceSounds {
    std::string roll, skid, scrape;
};
constexpr size_t kSurfaceTypes = 34;
// By number, as in TraceHit::surfaceType: "dirt" for 10. The game's own surftype_* parms state them.
const char* surfaceName(uint32_t type);

struct VehicleSpec {
    std::string entityDef, decl;  // "vehicle/class1/jetter", "car/class1/jetter"
    bool throwsDriver = false;  // over the handlebars, when it runs into something
    std::string model;            // md6 def
    std::string skin;             // its paint; may be empty
    std::string occupantModel;    // md6 def of the driver as others see him; may be empty
    std::string seatTag = "player_seat_driver";
    std::string clipModel;        // collision model of the body
    Aabb box{{-52, -43, 21}, {60, 43, 67}};  // of the body without wheels

    // What is bolted to the body: armour, tyres, the engine. The body has all of it that there can be, each on a joint of
    // its own, and `bare` are the joints of what is not on this one.
    std::vector<std::string> worn, bare;  // decls "vehiclearmor", with the kits taken apart; joints
    std::string hullDef;                  // the entityDef whose `health` it has; empty: its own
    std::string grill;                    // the piece that was bought for ramming; may be empty

    std::vector<WheelSpec> wheels;
    float maxSpeed = 55 * kMilesPerHour;  // the unit in the data is taken to be miles per hour
    float brake = 900, handbrake = 800;   // deceleration
    float handbrakeGrip = 0.35f;          // rear friction with the handbrake on
    CurveTable torque{100.0f};            // by fraction of the top speed; only its shape is used
    CurveTable steerAngle{30.0f};         // degrees, by fraction of the top speed
    float steerRate = 120;                // degrees per second
    float rollStabilization = 0.6f;
    std::string steeringJoint;
    int steeringAxis = 2;
    float steeringSign = 1;
    int boostLevel = 0;                   // 0: none
    void setBoost(int level);  // a better one lasts longer, it is not faster
    float density = 0;                    // of the clip model, in pounds; 0: unknown
    void weigh(float volume);  // of the clip model: the acceleration then goes by what the engine has to move

    // Ours.
    Vec3 centreOfMass{2, 0, 24};
    float acceleration = 640;             // from standing, on the flat; gravity is 1066. See weigh
    float reverseSpeed = 0.35f;           // of the top speed
    float boostAcceleration = 1.7f, boostSpeed = 1.35f;  // factors
    float boostSeconds = 3, boostRefill = 12;            // a full tank; time to fill it again
    float gravity = 1066;

    struct Camera {
        float pitch = 10, height = 90, minRange = 200, maxRange = 250;
    } camera;

    struct Gear {
        float maxSpeed = 0;  // as VehicleSpec::maxSpeed
        std::string loaded, unloaded;
        float minPitch = 0, maxPitch = 0, minVolume = 0, maxVolume = 0;  // semitones, decibels
    };
    struct Sounds {
        std::vector<Gear> gears;
        std::string idle, start, stop, boost, boostOverlay, boostFull, boostEmpty, wind, crash;
        std::string landing[3];                      // soft, medium, hard
        std::string explode, lockedOn;               // it blows up; a rocket follows it (goes on)
        std::string crashCar, impact[3];  // against another one, and with what force: soft, medium, hard
        std::string music, fightMusic, fightMusic2;  // while driving; the last is for the second wasteland
        float boostPitch = 1, boostOverlayDelay = 0.5f, boostFade = 1;
        CurveTable windVolume, windPitch, rollVolume, rollPitch, skidVolume;
        std::array<SurfaceSounds, kSurfaceTypes> surfaces;
    } sounds;
};

// `text` gives the text of a decl by type and name, as DeclLibrary::Reader does; curves are read with it.
// Wheel hubs come from the model and are filled in by VehicleModel::load.
bool readVehicleSpec(DeclLibrary& decls, const DeclLibrary::Reader& text, const std::string& entityDef, VehicleSpec& out,
                     std::string& error);
// What a vehicle of this entityDef comes with, for `worn`. An item, a kit or a piece with others on it becomes its pieces.
std::vector<std::string> wornBy(DeclLibrary& decls, const std::string& entityDef);
std::vector<std::string> piecesOf(DeclLibrary& decls, const std::string& item);
// Fills in `bare` after a change to `worn`.
void dress(DeclLibrary& decls, VehicleSpec& spec);
// Reads decls from the game's archives, which must outlive it.
DeclLibrary::Reader declReader(const GameData& game);

}  // namespace rage::game
