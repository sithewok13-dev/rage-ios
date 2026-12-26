// Makes the phone or the controller tap for what engine/game/app/haptics.h tells. Main thread.
#pragma once
#import <GameController/GameController.h>
#import <UIKit/UIKit.h>

#include "engine/game/app/haptics.h"

@interface PhoneHaptics : NSObject
// With a controller that can shake, that one does, otherwise the phone.
- (void)play:(const rage::app::Haptic&)haptic controller:(GCController*)controller;
- (void)tick;  // the light one of a menu
@end
