#import "PressLog.h"

#include "engine/render/run_log.h"

@implementation PressLog {
    NSMutableArray<NSString*>* _last;
    NSUInteger _came;
    NSTimeInterval _cameAt;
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
    [_last addObject:[NSString stringWithFormat:@"%@ %@", [self nameOf:b], what]];
    if (_last.count > 6) [_last removeObjectAtIndex:0];
}
- (void)down:(UIControl*)b { [self note:@"down" of:b]; }
- (void)up:(UIControl*)b { [self note:@"up" of:b]; }
- (void)slipped:(UIControl*)b { [self note:@"left" of:b]; }
- (void)cancelled:(UIControl*)b {
    [self note:@"cancelled" of:b];
    rage::runlog::line("A press of \"%s\" was cancelled by the system", [self nameOf:b].UTF8String);
}

- (NSString*)text {
    return [NSString stringWithFormat:@"%lu touches came; %@", (unsigned long)_came, [_last componentsJoinedByString:@", "]];
}

@end
