// Full-screen touch surface: floating move stick on the left, look on the right.
#pragma once
#import <UIKit/UIKit.h>

#include "engine/core/touch_input.h"

@interface ControlsView : UIView
- (rage::TouchInput&)input;
@property(nonatomic) BOOL stickHidden;               // touches still work
@property(nonatomic, copy) void (^onTouch)(void);  // a finger came down
@end
