// Covers the screen while a level loads or files are unpacked: what, how far, and a line to read.
#pragma once
#import <UIKit/UIKit.h>

#include "engine/core/math.h"
#include "engine/game/app/loading.h"
#include "engine/game/app/pad_names.h"

@interface LoadingView : UIView
- (void)beginTitle:(NSString*)title pad:(BOOL)pad kind:(rage::app::PadKind)kind;  // of a level; the bar starts empty, and the tip is for who has a controller or not
- (void)setPart:(rage::app::LoadProgress::Part)part done:(float)done;
- (void)finish;
- (void)showTitle:(NSString*)title note:(NSString*)note fraction:(float)fraction;  // of something else
- (void)advance:(float)dt;                      // once per frame
@end
