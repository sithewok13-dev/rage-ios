// A made-up controller, from its sticks and buttons to what the game does with them.
#include <cmath>

#include "engine/game/app/pad_play.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::app;
using game::GameInput;

namespace {

constexpr float kStep = 1.0f / 60;

struct Hands {
    PadPlay play;
    PadScene scene;
    Settings set;
    bool aims = false;
    PadPlay::Read last;
    // The toggles as the app keeps them.
    GameInput read(const Pad& p) {
        GameInput in;
        in.aim = scene.aiming, in.crouch = scene.crouching;
        last = play.read(p, scene, set, kStep, aims, in);
        if (last.toggleAim) scene.aiming = !scene.aiming;
        if (last.toggleCrouch) scene.crouching = !scene.crouching;
        scene.inUse |= last.used;
        return in;
    }
    GameInput press(bool Pad::*button) {
        read({});
        Pad p;
        p.*button = true;
        return read(p);
    }
};

}  // namespace

TEST(each_button_of_a_controller_does_what_the_help_says_on_foot) {
    Hands h;
    const std::pair<bool Pad::*, bool GameInput::*> all[] = {
        {&Pad::a, &GameInput::jump}, {&Pad::b, &GameInput::crouch}, {&Pad::x, &GameInput::reload}, {&Pad::y, &GameInput::use}, {&Pad::leftShoulder, &GameInput::throwItem},
        {&Pad::up, &GameInput::heal}, {&Pad::down, &GameInput::previousWeapon}, {&Pad::leftward, &GameInput::nextAmmo}, {&Pad::rightward, &GameInput::nextThrowable}, {&Pad::rightStick, &GameInput::melee}};
    for (const auto& [button, does] : all) {
        h.scene.crouching = false;
        CHECK(h.press(button).*does && h.last.used);
    }
    h.scene.crouching = false;
    // A short press is the next weapon, when it ends; a long one shows all of them, and is not the next one too.
    CHECK(!h.press(&Pad::rightShoulder).nextWeapon && h.read({}).nextWeapon);
    Pad long_;
    long_.rightShoulder = true;
    int opened = 0;
    for (int i = 0; i < 60; ++i) h.read(long_), opened += h.last.arms;
    CHECK(opened == 1 && !h.read({}).nextWeapon);
    Pad pull;
    pull.rightTrigger = 1;
    CHECK(h.read(pull).fire);
    pull = {}, pull.leftTrigger = 1;
    CHECK(h.read(pull).aim && !h.read({}).aim);
    pull.rightward = true;
    CHECK(h.read(pull).gadget && !h.read(pull).nextThrowable);
    h.scene.scoped = true;
    CHECK(h.press(&Pad::leftward).nextScope && !h.press(&Pad::leftward).nextAmmo);
    h.press(&Pad::menu);
    CHECK(h.last.menu && !h.last.things);
    h.press(&Pad::options);
    CHECK(h.last.things && !h.last.menu);
}

TEST(each_button_of_a_controller_does_what_the_help_says_in_a_vehicle) {
    Hands h;
    h.scene.driving = true;
    const std::pair<bool Pad::*, bool GameInput::*> all[] = {
        {&Pad::a, &GameInput::boost}, {&Pad::b, &GameInput::handbrake}, {&Pad::x, &GameInput::handbrake}, {&Pad::y, &GameInput::use}, {&Pad::rightShoulder, &GameInput::fire}, {&Pad::leftShoulder, &GameInput::nextWeapon},
        {&Pad::up, &GameInput::recover}, {&Pad::down, &GameInput::heal}, {&Pad::leftward, &GameInput::throwItem}, {&Pad::rightStick, &GameInput::throwItem}, {&Pad::rightward, &GameInput::nextThrowable}};
    for (const auto& [button, does] : all) CHECK(h.press(button).*does);
    Pad p;
    p.rightTrigger = 1;
    CHECK(h.read(p).throttle == 1);
    p.rightTrigger = 0, p.leftTrigger = 1;
    CHECK(h.read(p).throttle == -1);
    // From afar, and at a gun that stands there.
    h.scene.driving = false, h.scene.remote = true;
    CHECK(h.press(&Pad::a).boost && h.press(&Pad::b).handbrake && h.press(&Pad::y).use && !h.press(&Pad::a).jump);
    p = {}, p.rightTrigger = 1;
    CHECK(h.read(p).fire);
    h.scene.remote = false, h.scene.seated = true;
    CHECK(h.press(&Pad::y).use && !h.press(&Pad::a).jump && h.read(p).fire);
}

TEST(what_was_pressed_in_a_menu_does_nothing_in_the_game) {
    for (const bool driving : {false, true}) {
        Hands h;
        h.scene.driving = driving;
        h.read({});
        h.play.hold();
        Pad all;
        all.a = all.b = all.x = all.y = all.up = all.down = all.leftward = all.rightward = all.leftShoulder = all.rightShoulder = all.menu = all.options = true;
        for (int i = 0; i < 60; ++i) {
            const GameInput in = h.read(all);
            CHECK(!in.jump && !in.crouch && !in.reload && !in.use && !in.heal && !in.previousWeapon && !in.nextWeapon && !in.nextAmmo && !in.nextThrowable && !in.throwItem && !in.boost && !in.handbrake && !in.recover && !in.fire);
            CHECK(!h.last.menu && !h.last.things && !h.last.arms);
        }
        CHECK(!h.read({}).nextWeapon);
        CHECK(h.press(&Pad::y).use);
    }
}

TEST(a_job_is_answered_and_the_button_does_no_more) {
    Hands h;
    h.scene.offer = true;
    CHECK(h.press(&Pad::a).accept);
    h.scene.offer = false;
    Pad p;
    p.a = true;
    CHECK(!h.read(p).jump && !h.read(p).jump);
    CHECK(h.press(&Pad::a).jump);
    h.scene.offer = true;
    CHECK(h.press(&Pad::b).decline);
}

TEST(aiming_and_crouching_stay_on_or_not_as_it_is_set) {
    Hands h;
    CHECK(h.press(&Pad::b).crouch && h.read({}).crouch);
    CHECK(!h.press(&Pad::a).crouch && !h.read({}).crouch && h.press(&Pad::a).jump);  // up first
    h.set.crouch = Press::Hold;
    CHECK(h.press(&Pad::b).crouch && !h.read({}).crouch);
    h.set.aim = Press::Tap;
    Pad p;
    p.leftTrigger = 1;
    CHECK(h.read(p).aim && h.read(p).aim && h.read({}).aim && !h.read(p).aim && !h.read({}).aim);
}

TEST(sticks_that_do_not_come_back_to_the_middle_do_nothing) {
    Hands h;
    Pad p;
    p.left = {0.08f, -0.08f}, p.right = {-0.06f, 0.07f}, p.leftTrigger = 0.05f, p.rightTrigger = 0.03f;
    for (const bool driving : {false, true}) {
        h.scene.driving = driving;
        const GameInput in = h.read(p);
        CHECK(length(h.last.move) == 0 && length(h.last.look) == 0 && in.throttle == 0 && !h.last.used && !in.triggers);
    }
    h.scene = {};
    // Whoever turns the speed up looks faster, and slower while he aims.
    p = {}, p.right = {1, 0};
    h.read(p);
    const float usual = h.last.look.x;
    CHECK(usual < 0);
    h.set.stickSpeed = 2;
    h.read(p);
    CHECK(std::fabs(h.last.look.x - 2 * usual) < 1e-5f);
    h.aims = true, h.set.aimSpeed = 0.5f;
    h.read(p);
    CHECK(std::fabs(h.last.look.x - usual) < 1e-5f);
}

TEST(the_defibrillator_goes_by_sticks_and_triggers) {
    PadPlay play;
    GameInput in;
    play.rise({}, in);
    Pad p;
    p.left = {0, 1}, p.right = {-1, 0};
    CHECK(play.rise(p, in).used && in.riseLeft == 1 && in.riseRight == 4 && !in.riseHalf);
    in = {}, p = {}, p.leftTrigger = 1;
    play.rise(p, in);
    CHECK(in.riseHalf && !in.riseHold);
    p.rightTrigger = 1;
    play.rise(p, in);
    CHECK(in.riseHold);
    p.menu = true;
    CHECK(play.rise(p, in).menu && !play.rise(p, in).menu);
}
