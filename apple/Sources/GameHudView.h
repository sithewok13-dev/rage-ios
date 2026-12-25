// What the player has to know, drawn over the picture: crosshair, health, ammunition, mission and messages.
// Takes no touches.
#pragma once
#import <UIKit/UIKit.h>

#include "engine/game/play/game.h"

@interface GameHudView : UIView
// fovY is that of the picture, for the size of the crosshair.
- (void)show:(const rage::game::HudState&)hud fovY:(float)fovY;
@end
