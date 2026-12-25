#pragma once
#import <UIKit/UIKit.h>

@interface GameViewController : UIViewController
- (void)setActive:(BOOL)active;  // the scene came to or left the foreground
- (void)setInBackground:(BOOL)background;
@end
