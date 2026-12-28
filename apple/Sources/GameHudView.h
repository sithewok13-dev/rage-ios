// What the player has to know, drawn over the picture: crosshair, health, ammunition, mission and messages,
// what people say, the offer of a job, the way to the objective, and the speed in a vehicle. Takes no touches.
#pragma once
#import <UIKit/UIKit.h>

#include "engine/game/app/pad_names.h"
#include "engine/game/play/game.h"

@interface GameHudView : UIView
@property(nonatomic) BOOL usingPad;  // names the controller's buttons where there are none on the glass
@property(nonatomic) rage::app::PadKind padKind;
@property(nonatomic) CGFloat textScale;  // of what is said, hinted and told: 1 and up
@property(nonatomic) BOOL miles;  // for speeds and distances
@property(nonatomic) BOOL leftHanded;  // the buttons are on the left
// Where there is room for writing at the lower edge; 0 and 0: everywhere.
- (void)keepBetween:(CGFloat)from and:(CGFloat)to;
// fovY is that of the picture, for the size of the crosshair.
- (void)show:(const rage::game::HudState&)hud fovY:(float)fovY;
@end
