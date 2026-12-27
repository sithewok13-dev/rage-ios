// What a vehicle looks like: wheels that roll, steer and move with their suspension, handlebars, the driver on the
// seat, dust and boost flames.
#pragma once
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "engine/anim/character.h"
#include "engine/game/vehicle/vehicle.h"
#include "engine/scene/level_provider.h"

namespace rage::game {

class VehicleModel {
public:
    // Loads the model and the driver, and completes the spec with what only the model knows: where the wheels are,
    // how large they look and the box of the body. A driver that cannot be read is left out.
    bool load(const GameData& game, VehicleSpec& spec, std::string& error);
    // The same from a model that is already there, for tests.
    bool use(AnimatedModel body, VehicleSpec& spec, std::string& error);

    // Meshes for the level loader; moves the vertices out. Then find them again in the loaded scene.
    void addTo(LoadOptions& options);
    void bind(const Scene& scene);

    void draw(const Vehicle& v, float alpha, bool driver, DynamicFrame& frame, Vec4 tint = {1, 1, 1, 1});
    // Joint matrices in model space for the vehicle's present state.
    void animate(const Vehicle& v, float alpha, std::vector<JointMatrix>& joints) const;
    // A tag such as "exhaustflame_left" in the world. False if the model has none.
    bool tag(const Vehicle& v, float alpha, std::string_view name, RigidTransform& out) const;
    // Whether a joint has a part of the body on it.
    bool carries(int joint) const { return joint >= 0 && size_t(joint) < carries_.size() && carries_[size_t(joint)]; }
    const AnimatedModel& body() const { return body_; }
    // Of the scene it is bound to: how bright dust in the air is there, linear and 1 in full daylight.
    Vec3 brightness(Vec3 at) const;

private:
    struct WheelJoints {
        int wheel = -1, steer = -1;  // steer: the joint that turns with the handlebars, perhaps the wheel itself
        int arm = -1, end = -1;      // the arm carries `end`, which stays level
        std::vector<std::pair<int, int>> aligned;  // joint, the one it points at
    };
    AnimatedModel body_, driver_;
    std::shared_ptr<const AnimClip> sitting_, sweep_;
    std::string bodyMesh_, driverMesh_;
    std::shared_ptr<const LightField> light_;
    uint32_t bodyId_ = kNone, driverId_ = kNone;
    std::vector<JointMatrix> bind_, locals_;  // model space; relative to the parent
    std::vector<int> bare_;                   // joints of what is not on this vehicle
    std::vector<bool> carries_;               // whether anything of the body hangs on a joint
    std::vector<WheelJoints> wheels_;
    int steering_ = -1;
    std::string seat_;
    mutable std::vector<JointMatrix> joints_, palette_;
    mutable Pose pose_;
};

// Dust from the wheels and flames of the boost, drawn as sprites that face the viewer.
class VehicleTrail {
public:
    void step(const Vehicle& v);  // once per Vehicle::step
    // `glow` is a unit square facing +x with a soft white disc; see EffectMeshes.
    void draw(const VehicleModel& model, const Vehicle& v, float alpha, Vec3 eye, uint32_t glow, DynamicFrame& frame) const;
    void clear() { puffs_.clear(); }

private:
    struct Puff {
        Vec3 at, drift;
        float age, life, size;
        Vec3 colour;
    };
    std::vector<Puff> puffs_;
    std::minstd_rand random_{1};
    float due_ = 0;
};

}  // namespace rage::game
