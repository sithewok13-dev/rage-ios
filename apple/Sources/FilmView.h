// Shows a film over everything else, with black where it does not reach. It waits when the app is put away, a call comes or
// headphones are taken out.
#pragma once
#import <UIKit/UIKit.h>

#include "engine/game/app/pad_keys.h"

@interface FilmView : UIView
// `over` is called once: at the end, when it is skipped, or at once if it cannot be played.
- (void)play:(NSURL*)file volume:(float)volume then:(void (^)(void))over;
- (void)step:(float)dt;               // once per frame
- (void)key:(rage::app::MenuKey)key;  // of a controller
@property(nonatomic) BOOL usingPad;   // marks what the button for "yes" does
@property(nonatomic, readonly) double seconds;  // of the film so far; -1: there is none
@property(nonatomic, readonly) BOOL waiting;
@property(nonatomic) float shown;     // seconds that the button for skipping stays
@property(nonatomic, copy) NSString* status;  // for tests, as that of the menu
@end
