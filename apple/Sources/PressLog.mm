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
    [b addTarget:self action:@selector(cancelled:) forControlEvents:UIControlEventTouchCancel];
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
- (void)cancelled:(UIControl*)b {
    // Taken away by us, by a gesture of the system, or because the app is no longer in front: these tell which.
    UIView* gone = b;
    while (gone && !gone.hidden) gone = gone.superview;
    NSString* const what = [NSString stringWithFormat:@"cancelled after %.2f s, %@%@", NSProcessInfo.processInfo.systemUptime - _downAt,
                                                      UIApplication.sharedApplication.applicationState == UIApplicationStateActive ? @"app in front" : @"app not in front",
                                                      !b.window || gone ? @", button gone" : !b.enabled ? @", button off" : @""];
    [self note:what of:b];
    rage::runlog::line("A press of \"%s\" was %s", [self nameOf:b].UTF8String, what.UTF8String);
}

- (NSString*)text {
    return [NSString stringWithFormat:@"%lu touches came; %@", (unsigned long)_came, [_last componentsJoinedByString:@", "]];
}

@end
