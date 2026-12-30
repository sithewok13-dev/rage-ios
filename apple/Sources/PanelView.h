// A centred card with a title, text and buttons, used for instructions, progress and errors.
#pragma once
#import <UIKit/UIKit.h>

#include "engine/game/app/pad_keys.h"

@interface PanelView : UIView
- (void)setTitle:(NSString*)title body:(NSString*)body;
- (void)showTop;  // of the text, and that there is more of it, if there is
- (void)appendBody:(NSString*)text;
- (void)removeButtons;  // those that come next take no touch for a moment: it was meant for what was there before
- (BOOL)pressed;  // a finger is on a button: it may not be taken away now
- (void)addButton:(NSString*)title primary:(BOOL)primary action:(void (^)(void))action;
- (void)lastButtonGoesBack;  // a controller's button for the way back presses the one that was just added

@property(nonatomic) CGFloat textScale;  // how much larger than usual it writes

// With a controller: which button it is on, and what it does.
@property(nonatomic) BOOL showsFocus;
- (void)key:(rage::app::MenuKey)key;
- (void)push:(CGPoint)stick dt:(float)dt;  // through the text
@end
