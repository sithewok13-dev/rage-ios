#import "PressLog.h"

#include <string>

#include "engine/render/run_log.h"

@implementation PressLog {
    NSMutableArray<NSString*>* _last;
    NSUInteger _came;
    NSTimeInterval _cameAt, _downAt;
}

+ (PressLog*)shared {
    static PressLog* const one = [PressLog new];
    return one;
}

- (instancetype)init {
    if ((self = [super init])) _last = [NSMutableArray array];
    return self;
}

- (void)came:(UIEvent*)event {
    if (event.type != UIEventTypeTouches || event.timestamp == _cameAt) return;
    _cameAt = event.timestamp, ++_came;
}

- (void)follow:(UIControl*)b {
    [b addTarget:self action:@selector(down:) forControlEvents:UIControlEventTouchDown];
    [b addTarget:self action:@selector(up:) forControlEvents:UIControlEventTouchUpInside];
    [b addTarget:self action:@selector(slipped:) forControlEvents:UIControlEventTouchUpOutside];
    [b addTarget:self action:@selector(cancelled:event:) forControlEvents:UIControlEventTouchCancel];
}

- (NSString*)nameOf:(UIControl*)b {
    NSString* const written = [b isKindOfClass:UIButton.class] ? ((UIButton*)b).configuration.title : nil;
    return written ?: b.accessibilityLabel ?: @"?";
}

- (void)note:(NSString*)what of:(UIControl*)b {
    [self note:[NSString stringWithFormat:@"%@ %@", [self nameOf:b], what]];
}

- (void)note:(NSString*)what {
    [_last addObject:what];
    if (_last.count > 6) [_last removeObjectAtIndex:0];
}
- (void)down:(UIControl*)b {
    _downAt = NSProcessInfo.processInfo.systemUptime;
    [self note:@"down" of:b];
}
- (void)up:(UIControl*)b {
    [self note:@"up" of:b];
    rage::runlog::did(std::string("presses \"") + ([self nameOf:b].UTF8String ?: "?") + "\"");
}
- (void)slipped:(UIControl*)b { [self note:@"left" of:b]; }
// Who took it away: the calls that led here, from the last one on, and the gestures that had a say. Of the calls only the
// names, as the rest is numbers.
- (NSString*)whyOf:(UIEvent*)event {
    NSMutableArray<NSString*>* const all = [NSMutableArray array];
    for (UITouch* t in event.allTouches) {
        NSMutableArray<NSString*>* const at = [NSMutableArray array];
        for (UIGestureRecognizer* g in t.gestureRecognizers) [at addObject:[NSString stringWithFormat:@"%@ %ld", NSStringFromClass(g.class), long(g.state)]];
        const CGPoint a = [t locationInView:nil], c = [t previousLocationInView:nil];
        [all addObject:[NSString stringWithFormat:@"touch in phase %ld at %.0f %.0f from %.0f %.0f, gestures: %@", long(t.phase), a.x, a.y, c.x, c.y, at.count ? [at componentsJoinedByString:@", "] : @"none"]];
    }
    NSMutableArray<NSString*>* const calls = [NSMutableArray array];
    for (NSString* line in NSThread.callStackSymbols) {
        // "4   UIKitCore   0x0000000185a6c1f8 -[UIControl touchesCancelled:withEvent:] + 380"
        const NSRange number = [line rangeOfString:@"0x[0-9a-f]+ " options:NSRegularExpressionSearch];
        if (number.location == NSNotFound) continue;
        NSString* name = [line substringFromIndex:NSMaxRange(number)];
        const NSRange plus = [name rangeOfString:@" + " options:NSBackwardsSearch];
        if (plus.location != NSNotFound) name = [name substringToIndex:plus.location];
        [calls addObject:name.length > 90 ? [name substringToIndex:90] : name];
        if (calls.count == 22) break;
    }
    [all addObject:[@"called by " stringByAppendingString:[calls componentsJoinedByString:@" < "]]];
    return [all componentsJoinedByString:@"; "];
}

- (void)cancelled:(UIControl*)b event:(UIEvent*)event {
    // Taken away by us, by a gesture of the system, or because the app is no longer in front: these tell which.
    UIView* gone = b;
    while (gone && !gone.hidden) gone = gone.superview;
    NSString* const what = [NSString stringWithFormat:@"cancelled after %.2f s, %@%@", NSProcessInfo.processInfo.systemUptime - _downAt,
                                                      UIApplication.sharedApplication.applicationState == UIApplicationStateActive ? @"app in front" : @"app not in front",
                                                      !b.window || gone ? @", button gone" : !b.enabled ? @", button off" : @""];
    [self note:what of:b];
    rage::runlog::line("A press of \"%s\" was %s", [self nameOf:b].UTF8String, what.UTF8String);
    _why = [self whyOf:event];
    rage::runlog::line("%s", _why.UTF8String);
}

- (NSString*)text {
    return [NSString stringWithFormat:@"%lu touches came; %@", (unsigned long)_came, [_last componentsJoinedByString:@", "]];
}

@end
