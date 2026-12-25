// The touch buttons of a level that is played: fire, aim, reload, jump, crouch, use and bandage. Touches between
// them go through to the view below.
#pragma once
#import <UIKit/UIKit.h>

#include "engine/game/play/game.h"

@interface GameButtonsView : UIView
@property(nonatomic, copy) void (^onTouch)(void);           // a finger came down on a button
@property(nonatomic, copy) void (^onDrag)(CGPoint delta);  // the finger on the fire button moved: look around

// Buttons as they are held now, and those pressed since the last call. Aiming and crouching stay on until the next
// press.
- (void)addTo:(rage::game::GameInput&)input;
- (void)releaseAll;
- (void)toggleCrouch;
@property(nonatomic) BOOL aiming;
@property(nonatomic, readonly) BOOL crouching;

// Shows the use and bandage buttons only when they do something.
- (void)show:(const rage::game::HudState&)hud;
@end
