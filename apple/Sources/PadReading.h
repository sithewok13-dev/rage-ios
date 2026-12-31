// What a controller says at this moment, as the engine's side of the app reads it.
#pragma once
#import <GameController/GameController.h>

#include "engine/game/app/pad_play.h"

inline rage::app::Pad padState(GCExtendedGamepad* pad) {
    rage::app::Pad p;
    p.left = {pad.leftThumbstick.xAxis.value, pad.leftThumbstick.yAxis.value}, p.right = {pad.rightThumbstick.xAxis.value, pad.rightThumbstick.yAxis.value};
    p.leftTrigger = pad.leftTrigger.value, p.rightTrigger = pad.rightTrigger.value;
    p.a = pad.buttonA.isPressed, p.b = pad.buttonB.isPressed, p.x = pad.buttonX.isPressed, p.y = pad.buttonY.isPressed;
    p.leftShoulder = pad.leftShoulder.isPressed, p.rightShoulder = pad.rightShoulder.isPressed;
    p.up = pad.dpad.up.isPressed, p.down = pad.dpad.down.isPressed, p.leftward = pad.dpad.left.isPressed, p.rightward = pad.dpad.right.isPressed;
    p.leftStick = pad.leftThumbstickButton.isPressed, p.rightStick = pad.rightThumbstickButton.isPressed;
    p.menu = pad.buttonMenu.isPressed, p.options = pad.buttonOptions.isPressed;
    return p;
}
