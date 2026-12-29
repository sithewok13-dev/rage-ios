#import "PhoneHaptics.h"

#import <CoreHaptics/CoreHaptics.h>

using rage::app::Haptic;

namespace {
// How each of them feels: a tap, sharp or dull, and for the heavy ones a rumble after it.
struct Feel {
    float strength, sharpness, seconds;
};
Feel feel(Haptic::Kind kind) {
    switch (kind) {
    case Haptic::Kind::Shot: return {1, 0.75f, 0};
    case Haptic::Kind::Hit: return {0.35f, 0.9f, 0};
    case Haptic::Kind::Kill: return {0.8f, 0.6f, 0.08f};
    case Haptic::Kind::Hurt: return {0.9f, 0.25f, 0.12f};
    case Haptic::Kind::Died: return {1, 0.1f, 0.5f};
    case Haptic::Kind::Loaded: return {0.4f, 0.8f, 0};
    case Haptic::Kind::Crash: return {1, 0.2f, 0.18f};
    case Haptic::Kind::Boost: return {0.6f, 0.15f, 0.25f};
    case Haptic::Kind::Notice: return {0.45f, 0.5f, 0};
    }
    return {0.5f, 0.5f, 0};
}
}  // namespace

@implementation PhoneHaptics {
    UIImpactFeedbackGenerator* _sharp;
    UIImpactFeedbackGenerator* _dull;
    UISelectionFeedbackGenerator* _light;
    __weak GCController* _controller;
    CHHapticEngine* _engine;  // of that controller; nil if it cannot shake
}

- (instancetype)init {
    if ((self = [super init])) {
        _sharp = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleRigid];
        _dull = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleHeavy];
        _light = [UISelectionFeedbackGenerator new];
    }
    return self;
}

- (void)tick {
    [_light selectionChanged];
}

- (void)play:(const Haptic&)haptic controller:(GCController*)controller {
    const Feel f = feel(haptic.kind);
    const float strength = rage::clampf(f.strength * haptic.strength, 0, 1);
    if (strength <= 0) return;
    if (controller && [self shake:controller strength:strength feel:f rumble:haptic.rumble]) return;
    if (controller) return;  // the phone lies somewhere else
    UIImpactFeedbackGenerator* g = f.sharpness > 0.5f && !haptic.dull ? _sharp : _dull;
    [g impactOccurredWithIntensity:strength];
    [g prepare];
}

- (BOOL)shake:(GCController*)controller strength:(float)strength feel:(Feel)f rumble:(const rage::game::WeaponDef::Rumble&)r {
    if (controller != _controller) {
        [_engine stopWithCompletionHandler:nil];
        _controller = controller;
        _engine = [controller.haptics createEngineWithLocality:GCHapticsLocalityDefault];
        // It stops when the app is left. Then the next tap starts it again.
        _engine.playsHapticsOnly = YES;
        _engine.autoShutdownEnabled = YES;
    }
    if (!_engine) return NO;
    NSError* error = nil;
    if (![_engine startAndReturnError:&error]) return NO;
    const auto parameters = [](float intensity, float sharpness) {
        return @[
            [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticIntensity value:intensity],
            [[CHHapticEventParameter alloc] initWithParameterID:CHHapticEventParameterIDHapticSharpness value:sharpness],
        ];
    };
    NSArray<CHHapticEventParameter*>* how = parameters(strength, f.sharpness);
    CHHapticEvent* event = f.seconds > 0 ? [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous parameters:how relativeTime:0 duration:f.seconds]
                                         : [[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticTransient parameters:how relativeTime:0];
    NSMutableArray<CHHapticEvent*>* events = [NSMutableArray new];
    // A sharp one is for the light motor, a dull one for the heavy one.
    const auto add = [&](float intensity, float sharpness, float seconds) {
        if (intensity > 0 && seconds > 0)
            [events addObject:[[CHHapticEvent alloc] initWithEventType:CHHapticEventTypeHapticContinuous parameters:parameters(intensity, sharpness) relativeTime:0 duration:seconds]];
    };
    add(r.fast, 1, r.fastSeconds), add(r.slow, 0, r.slowSeconds);
    if (!events.count) [events addObject:event];
    CHHapticPattern* pattern = [[CHHapticPattern alloc] initWithEvents:events parameters:@[] error:&error];
    id<CHHapticPatternPlayer> player = pattern ? [_engine createPlayerWithPattern:pattern error:&error] : nil;
    return player && [player startAtTime:0 error:&error];
}

@end
