#include "engine/game/app/doings.h"

#include <algorithm>
#include <cstdio>

namespace rage::app {

namespace {
constexpr float kPlaceEvery = 5;   // seconds
constexpr float kPlaceAfter = 40;  // units: less is standing still
constexpr float kCountEvery = 5;   // seconds between two goals that differ in their numbers only, as with the clock of a race in them
constexpr float kHurt = 10;        // of the health, so that a burst is not a line for each shot

std::string withoutNumbers(std::string s) {
    s.erase(std::remove_if(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }), s.end());
    return s;
}

std::string quoted(const std::string& s) { return " \"" + s + "\""; }
}  // namespace

std::vector<std::string> Doings::look(const game::HudState& hud, const game::GameInput& in, Vec3 feet, float dt) {
    std::vector<std::string> out;
    const auto say = [&](std::string s) { out.push_back(std::move(s)); };
    const auto place = [&] {
        char s[64];
        std::snprintf(s, sizeof s, "at %.0f %.0f %.0f", double(feet.x), double(feet.y), double(feet.z));
        say(s);
        at_ = feet, sincePlace_ = 0;
    };
    if (!known_) {
        known_ = true, last_ = hud, before_ = in, told_ = hud.health, goal_ = hud.objective, sinceGoal_ = 0;
        place();
        return out;
    }
    const auto pressed = [&](bool game::GameInput::*key) { return in.*key && !(before_.*key); };
    if (hud.offer) {
        if (pressed(&game::GameInput::accept)) say("takes the job" + quoted(hud.offerTitle));
        if (pressed(&game::GameInput::decline)) say("declines the job" + quoted(hud.offerTitle));
    } else if (!hud.dead && !hud.film) {
        if (pressed(&game::GameInput::use)) say(hud.prompt.empty() ? "presses use, with nothing there" : "presses use:" + quoted(hud.prompt));
        if (pressed(&game::GameInput::fire)) say(hud.driving ? "fires from the vehicle" : hud.weapon.empty() ? "fires" : "fires" + quoted(hud.weapon));
        if (pressed(&game::GameInput::heal)) say(hud.driving ? "uses a repair" : "uses a bandage");
        if (hud.driving) {
            if (pressed(&game::GameInput::boost)) say("boosts");
            if (pressed(&game::GameInput::handbrake)) say("pulls the handbrake");
            if (pressed(&game::GameInput::recover)) say("puts the vehicle back on its wheels");
            if (pressed(&game::GameInput::throwItem)) say("uses a thing of the vehicle");
        } else {
            if (pressed(&game::GameInput::jump)) say("jumps");
            if (in.crouch != before_.crouch) say(in.crouch ? "crouches" : "stands up");
            if (pressed(&game::GameInput::aim)) say("aims");
            if (pressed(&game::GameInput::reload)) say("reloads");
            if (pressed(&game::GameInput::melee)) say("strikes");
            if (pressed(&game::GameInput::throwItem)) say(hud.throwable.empty() ? "throws, with nothing to throw" : "throws" + quoted(hud.throwable));
            if (pressed(&game::GameInput::gadget)) say("uses" + quoted(hud.gadget));
        }
    }
    if (hud.driving != last_.driving) say(hud.driving ? "gets into a vehicle" : "gets out of the vehicle");
    if (hud.weapon != last_.weapon && !hud.weapon.empty()) say("takes in hand" + quoted(hud.weapon));
    if (hud.stuck && !last_.stuck) say("the vehicle is stuck");
    if (hud.kills > last_.kills) say(hud.kills == last_.kills + 1 ? "an enemy falls" : std::to_string(hud.kills - last_.kills) + " enemies fall");
    if (hud.health > told_) told_ = hud.health;
    if (hud.dead && !last_.dead) say("dies");
    else if (!hud.dead && told_ - hud.health >= kHurt) say("is hurt, health " + std::to_string(int(told_ = hud.health)));
    if (!hud.dead && last_.dead) say("is up again");
    if (hud.film != last_.film) say(hud.film ? "a scene begins" : "the scene is over");
    sinceGoal_ += dt;
    if (hud.objective != goal_ && (sinceGoal_ >= kCountEvery || withoutNumbers(hud.objective) != withoutNumbers(goal_))) {
        say(hud.objective.empty() ? "no goal anymore" : "new goal:" + quoted(hud.objective));
        goal_ = hud.objective, sinceGoal_ = 0;
    }
    if (hud.title != last_.title && !hud.title.empty()) say("message:" + quoted(hud.title));
    if (hud.offer && !last_.offer) say("is offered the job" + quoted(hud.offerTitle));
    if (hud.race.on != last_.race.on) say(hud.race.on ? "a race begins" : "the race is over");
    if (hud.complete && !last_.complete) say("the mission is complete");
    if ((sincePlace_ += dt) >= kPlaceEvery && length(feet - at_) > kPlaceAfter) place();
    last_ = hud, before_ = in;
    return out;
}

}  // namespace rage::app
