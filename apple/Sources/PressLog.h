// Counts the touches that come to the menu and to the panels, and what became of the last presses. When somebody says that
// a button did nothing, this tells whether the touch came to the app at all.
#pragma once
#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>

// Seconds in which what has just come up takes no touch and no key. Nobody has read it by then: the finger was on its way to
// what was there before.
constexpr double kSettle = 0.35;

@interface PressLog : NSObject
@property(class, nonatomic, readonly) PressLog* shared;
- (void)came:(UIEvent*)event;      // from hitTest; it is asked more than once for the same touch
- (void)follow:(UIControl*)button;  // called by its name for VoiceOver, or what is written on it
- (void)note:(NSString*)what;       // something else that may take a touch away
@property(nonatomic, readonly) NSString* text;
@property(nonatomic, readonly) NSString* why;  // the last press was cancelled; nil if none was
@end
