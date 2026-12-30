// The touch buttons of a level that is played: fighting on foot, driving, and answering the offer of a job.
// Touches between them go through to the view below.
#pragma once
#import <UIKit/UIKit.h>

#include "engine/game/app/touch_layout.h"
#include "engine/game/play/game.h"

@interface GameButtonsView : UIView
@property(nonatomic, copy) void (^onTouch)(void);           // a finger came down on a button
@property(nonatomic, copy) void (^onDrag)(CGPoint delta);  // the finger on a button moved: look around
@property(nonatomic, copy) void (^onChoose)(void);         // the button for the next weapon was held: show all of them

// Buttons as they are held now, and those pressed since the last call. Aiming and crouching stay on until the next
// press.
- (void)addTo:(rage::game::GameInput&)input stickAtEnd:(BOOL)end;
- (void)setSize:(float)size leftHanded:(BOOL)left;  // see engine/game/app/touch_layout.h
- (void)releaseAll;
- (const rage::app::TouchLayout&)layout;
- (void)toggleCrouch;
@property(nonatomic) BOOL aiming;
@property(nonatomic) BOOL aimHolds, crouchHolds;  // only while a finger is on the button; otherwise a tap turns it on and off
@property(nonatomic, readonly) BOOL crouching;

// Shows only the buttons that do something now.
- (void)show:(const rage::game::HudState&)hud;
@end
