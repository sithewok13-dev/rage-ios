// A vehicle that can be driven: a rigid body on wheels that feel for the ground with rays. No drawing, sound or
// input devices in here.
//
//   VehicleGround ground(solidWorld.model());
//   Vehicle quad(spec, ground);
//   quad.place(position, yaw);
//   each 1/60 s:  quad.step(input);       // input.engine only while someone drives
//                 for (const VehicleEvent& e : quad.takeEvents()) ...
//   to draw:      quad.pose(alpha)        // between the last two steps
//
// It is made to be easy, not real: the steering never asks for more grip than there is, so holding the stick to one
// side does not end in a spin; the body wants to stay upright; and one that ends up on its back, wedged or
// below the ground is put back on its wheels.
#pragma once
#include <deque>
#include <utility>
#include <vector>

#include "engine/anim/pose.h"
#include "engine/core/character_motion.h"
#include "engine/game/vehicle/vehicle_ground.h"
#include "engine/game/vehicle/vehicle_spec.h"

namespace rage::game {

struct DriveInput {
    float throttle = 0;  // 1 ahead; -1 brakes, then drives backwards
    float steer = 0;     // 1 right, -1 left
    bool handbrake = false, boost = false;
    bool recover = false;  // put it back on its wheels, for a button that is offered when stuck() says so
    bool engine = false;   // someone sits in it. Without, it brakes and nothing else here counts
};
// One thumb is enough: the stick points where to go. Up is ahead, to the side turns and still drives, down brakes
// and goes backwards. x right and y up, -1..1, as TouchInput::move() gives them.
DriveInput driveFromStick(Vec2 stick);

struct VehicleEvent {
    enum class Type : uint8_t { Landed, Crashed, BoostStarted, BoostEnded, BoostEmpty, BoostFull, Recovered };
    Type type;
    float strength = 0;  // speed of the impact
    Vec3 at;
};

class Vehicle {
public:
    static constexpr float kStep = 1.0f / 60;

    // Both must outlive the vehicle.
    Vehicle(const VehicleSpec& spec, const VehicleGround& ground);

    // Stands it on the ground below or a little above `position`. False if there is none; then it is put there as is.
    bool place(Vec3 position, float yaw);
    // Puts it just so, at rest and in the air or not, as pose() has it.
    void put(const RigidTransform& pose);
    void shift(Vec3 by);  // along with what it stands on
    void step(const DriveInput& input);  // exactly kStep
    std::vector<VehicleEvent> takeEvents() { return std::exchange(events_, {}); }

    const VehicleSpec& spec() const { return spec_; }
    const VehicleGround& ground() const { return ground_; }

    // Model space to world.
    RigidTransform pose(float alpha = 1) const;
    Vec3 position() const { return pose().translation; }  // where the wheels touch flat ground
    Vec3 middle() const;                                  // of the body
    Vec3 forward() const { return rotate(rotation_, {1, 0, 0}); }
    Vec3 up() const { return rotate(rotation_, {0, 0, 1}); }
    float yaw() const;
    Vec3 velocity() const { return velocity_; }
    Vec3 spin() const { return spin_; }  // radians per second about world axes
    float speed() const { return dot(velocity_, forward()); }  // negative backwards
    float speedFraction() const { return std::fabs(speed()) / spec_.maxSpeed; }

    struct Wheel {
        float travel = 0, previousTravel = 0;  // of the hub from rest; up is positive
        float angle = 0, previousAngle = 0;    // rolled so far, radians
        float rate = 0;                        // radians per second
        float slip = 0;                        // how fast it slides over the ground
        float load = 0;                        // 1 is its share of the weight
        bool grounded = false;
        Vec3 contact, normal{0, 0, 1};
        uint32_t surfaceType = 10;
    };
    const std::vector<Wheel>& wheels() const { return wheels_; }
    int groundedWheels() const;
    float steerAngle(float alpha = 1) const { return previousSteer_ + (steer_ - previousSteer_) * alpha; }  // radians, left is positive

    bool boosting() const { return boosting_; }
    float boostLeft() const { return boost_; }  // 0..1
    void setBoost(float left) { boost_ = clampf(left, 0, 1); }
    float throttle() const { return throttle_; }  // what the engine does, 0..1
    bool braking() const { return braking_; }
    float scraping() const { return scraping_; }  // speed at which the body slides along something

    // Wants to drive but gets nowhere, or lies on its back. It helps itself when it lies on its back, or when neither
    // driving ahead nor back got it anywhere; pushing against a wall is no reason.
    bool stuck() const { return stuckFor_ > 1.5f || overFor_ > 0.5f; }
    void recover();
    int recoveries() const { return recoveries_; }

    // Back to a place where it drove a while ago, at least so far from here if there is one.
    void goBack(float distance);

    // ---- For collisions with other vehicles, explosions and the like.
    struct Ball {
        Vec3 at;  // of its middle
        float radius;
    };
    std::vector<Ball> body() const;  // balls that fill it, in the world
    Vec3 velocityAt(Vec3 at) const { return pointVelocity(at - centre_); }
    float massAt(Vec3 at, Vec3 direction) const { return massAlong(at - centre_, direction); }  // 1 is all of it
    void shove(Vec3 at, Vec3 impulse);  // for a mass of 1: it changes the velocity by that
    void nudge(Vec3 by) { centre_ += by; }  // out of something

    // Near enough and slow enough to get in, for someone standing at `feet`.
    bool canEnter(Vec3 feet) const;
    // The same, but it lies on its side or back: recover() first.
    bool canTurnOver(Vec3 feet) const;
    // Where the driver gets out: beside it if there is room, else behind, in front or on top. False if there is
    // nowhere to stand.
    bool findExit(const SolidQuery& solids, const Capsule& body, Vec3& feet) const;

private:
    struct Contact {
        Vec3 arm, normal, side;  // arm: from the centre of mass
        float target = 0, pushed = 0, slid = 0;
    };
    struct Safe {
        Vec3 centre;
        Quat rotation;
    };

    void substep(float dt, const DriveInput& input);
    void feelGround();
    void push(Vec3 arm, Vec3 impulse);
    Vec3 pointVelocity(Vec3 arm) const { return velocity_ + cross(spin_, arm); }
    Vec3 applyInverseInertia(Vec3 v) const;
    float massAlong(Vec3 arm, Vec3 direction) const;  // what an impulse there has to move
    Vec3 toWorld(Vec3 model) const { return centre_ + rotate(rotation_, model - spec_.centreOfMass); }
    float touching(Vec3 centre, Quat rotation) const;  // how deep the body is in something
    void bodyContacts(Vec3 middle, const Ball& b, Vec3 centre, float margin, std::vector<SphereContact>& out) const;
    bool buried(Vec3 middle) const;
    // The nearest place around where it fits and can drive off.
    bool freeNear(Safe& out) const;
    bool standAt(Vec3 near, float yaw, Safe& out) const;
    void settleAt(const Safe& s);
    bool near(Vec3 feet) const;
    void watch(const DriveInput& input);
    void event(VehicleEvent::Type t, float strength, Vec3 at) { events_.push_back({t, strength, at}); }

    const VehicleSpec& spec_;
    const VehicleGround& ground_;
    std::vector<Ball> balls_;  // the body, for collisions; in model space
    Vec3 inverseInertia_;      // about the body's axes; the mass is 1
    float wheelbase_ = 70, frontGrip_ = 1;

    Vec3 centre_, previousCentre_;  // of mass
    Quat rotation_, previousRotation_;
    Vec3 velocity_, spin_;
    std::vector<Wheel> wheels_;
    std::vector<SphereContact> found_;
    std::vector<Contact> contacts_;
    float steer_ = 0, previousSteer_ = 0, throttle_ = 0, boost_ = 1, sinceBoost_ = 1e9f, scraping_ = 0, sinceCrash_ = 1e9f;
    bool boosting_ = false, boostSpent_ = false, braking_ = false, recoverHeld_ = false, triedAhead_ = false, triedBack_ = false;
    float airborne_ = 0, fall_ = 0;
    float stuckFor_ = 0, overFor_ = 0, goneFor_ = 0, sinceSafe_ = 0;
    Vec3 stuckAt_;
    std::deque<Safe> safe_;  // newest at the back
    Safe start_;
    int recoveries_ = 0;
    std::vector<VehicleEvent> events_;
};

}  // namespace rage::game
