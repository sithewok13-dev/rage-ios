#import "AudioOutput.h"

#import <AVFoundation/AVFoundation.h>
#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>

#include <algorithm>
#include <cstring>

#include "engine/render/run_log.h"

namespace {
// Both ways to tell are out of date since iOS 16, which no longer does so; the app also runs on older ones.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
NSString* wasSuspendedKey() { return AVAudioSessionInterruptionWasSuspendedKey; }

BOOL wasOnlySuspended(NSDictionary* info) {
    if ([info[wasSuspendedKey()] boolValue]) return YES;
    if (@available(iOS 14.5, *)) {
        NSNumber* reason = info[AVAudioSessionInterruptionReasonKey];
        return reason && reason.unsignedIntegerValue == AVAudioSessionInterruptionReasonAppWasSuspended;
    }
    return NO;
}
#pragma clang diagnostic pop

// Since iOS 17 some wireless ones that go are told of like a call.
BOOL wasUnplugged(NSDictionary* info) {
    if (@available(iOS 17.0, *)) {
        NSNumber* reason = info[AVAudioSessionInterruptionReasonKey];
        return reason && reason.unsignedIntegerValue == AVAudioSessionInterruptionReasonRouteDisconnected;
    }
    return NO;
}
}  // namespace

@implementation AudioOutput {
    rage::Mixer* _mixer;
    AVAudioEngine* _engine;
    AVAudioSourceNode* _source;
    BOOL _wanted;       // between start and stop
    BOOL _interrupted;  // by a call, an alarm, ...
    BOOL _background;
    BOOL _begun;     // it has been asked to play before
    BOOL _refused;   // the last time, as a call goes first
    NSUInteger _failures;   // to start, one after the other
    NSUInteger _stalls;     // looks without any sound asked for, one after the other
    CFTimeInterval _nextLook;
    uint32_t _rendered;     // at the last look
}

- (instancetype)initWithMixer:(rage::Mixer*)mixer {
    if (!(self = [super init])) return nil;
    _mixer = mixer;
    _background = UIApplication.sharedApplication.applicationState == UIApplicationStateBackground;
    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    AVAudioSession* session = AVAudioSession.sharedInstance;
    [center addObserver:self
               selector:@selector(interrupted:)
                   name:AVAudioSessionInterruptionNotification
                 object:session];
    [center addObserver:self
               selector:@selector(routeChanged:)
                   name:AVAudioSessionRouteChangeNotification
                 object:session];
    [center addObserver:self
               selector:@selector(servicesReset:)
                   name:AVAudioSessionMediaServicesWereResetNotification
                 object:session];
    [center addObserver:self
               selector:@selector(otherAudioChanged:)
                   name:AVAudioSessionSilenceSecondaryAudioHintNotification
                 object:session];
    [center addObserver:self
               selector:@selector(enteredBackground:)
                   name:UIApplicationDidEnterBackgroundNotification
                 object:nil];
    [center addObserver:self
               selector:@selector(becameActive:)
                   name:UIApplicationDidBecomeActiveNotification
                 object:nil];
    return self;
}

- (void)dealloc {
    [NSNotificationCenter.defaultCenter removeObserver:self];
    [_engine stop];  // no more calls of the render block after this
}

- (void)close {
    [NSNotificationCenter.defaultCenter removeObserver:self];
    _onChange = nil, _onLost = nil;
    if (_wanted) [self stop];
    [self dropEngine];
}

- (BOOL)running {
    return _engine != nil && _engine.isRunning;
}

- (BOOL)otherAudioPlaying {
    return AVAudioSession.sharedInstance.secondaryAudioShouldBeSilencedHint;
}

- (void)lookAtRoute {
    BOOL own = NO;
    for (AVAudioSessionPortDescription* port in AVAudioSession.sharedInstance.currentRoute.outputs)
        if ([port.portType isEqualToString:AVAudioSessionPortBuiltInSpeaker]) own = YES;
    if (own != _ownSpeaker) rage::runlog::line("Sound: %s", own ? "from the device's own loudspeaker" : "from something else than the device's own loudspeaker");
    _ownSpeaker = own;
}

- (void)start {
    _wanted = YES;
    // Somebody goes on playing. Not every interruption is said to have ended; if this one has not, the device says so.
    _interrupted = NO;
    _failures = 0;
    const BOOL first = !_begun;
    _begun = YES;
    [self update];
    // A call that began while a level was loading was not told of, as nothing played then. Only once: whoever goes on
    // from the menu wants to play during the call.
    if (first && _refused)
        [self onMain:^(AudioOutput* output) {
            if (output->_wanted && output->_onLost) output->_onLost(NO);
        }];
}

- (void)stop {
    _wanted = NO;
    [self update];
    // Lets other apps know that the device is free.
    [AVAudioSession.sharedInstance setActive:NO
                                 withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation
                                       error:nil];
}

- (void)setIgnoresSilentSwitch:(BOOL)ignores {
    if (_ignoresSilentSwitch == ignores) return;
    _ignoresSilentSwitch = ignores;
    if (self.running) [self configureSession];
}

- (BOOL)configureSession {
    AVAudioSession* session = AVAudioSession.sharedInstance;
    NSError* error = nil;
    // Ambient obeys the silent switch and mixes with other apps without being asked to.
    const BOOL ok = _ignoresSilentSwitch
                        ? [session setCategory:AVAudioSessionCategoryPlayback
                                          mode:AVAudioSessionModeDefault
                                       options:AVAudioSessionCategoryOptionMixWithOthers
                                         error:&error]
                        : [session setCategory:AVAudioSessionCategoryAmbient
                                          mode:AVAudioSessionModeDefault
                                       options:0
                                         error:&error];
    if (!ok) rage::runlog::line("Sound: cannot set the category: %s", error.localizedDescription.UTF8String ?: "");
    // About 10 ms; the system may choose something else.
    [session setPreferredIOBufferDuration:0.01 error:nil];
    // For the test in the simulator: somebody is calling as the first level starts.
    static BOOL rings = [NSUserDefaults.standardUserDefaults boolForKey:@"RageTestRings"];
    _refused = NO;
    if (!rings && [session setActive:YES error:&error]) return YES;
    _refused = rings || error.code == AVAudioSessionErrorCodeInsufficientPriority;
    rings = NO;
    if (!_failures) rage::runlog::line("Sound: cannot activate the session: %s", error.localizedDescription.UTF8String ?: "");
    return NO;
}

- (void)buildEngine {
    AVAudioFormat* format = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:_mixer->sampleRate()
                                                                           channels:2];
    // The block runs on the real-time thread, so it must not touch self or any other object.
    rage::Mixer* const mixer = _mixer;
    _source = [[AVAudioSourceNode alloc]
        initWithFormat:format
           renderBlock:^OSStatus(BOOL* isSilence, const AudioTimeStamp* time, AVAudioFrameCount frames,
                                 AudioBufferList* out) {
               if (out->mNumberBuffers == 2 && out->mBuffers[0].mData && out->mBuffers[1].mData) {
                   const UInt32 fit =
                       std::min(out->mBuffers[0].mDataByteSize, out->mBuffers[1].mDataByteSize) / UInt32(sizeof(float));
                   mixer->render(static_cast<float*>(out->mBuffers[0].mData),
                                 static_cast<float*>(out->mBuffers[1].mData), int(std::min(frames, fit)));
               } else {
                   for (UInt32 i = 0; i < out->mNumberBuffers; ++i)
                       if (out->mBuffers[i].mData) std::memset(out->mBuffers[i].mData, 0, out->mBuffers[i].mDataByteSize);
                   *isSilence = YES;
               }
               return noErr;
           }];
    _engine = [[AVAudioEngine alloc] init];
    [_engine attachNode:_source];
    [_engine connect:_source to:_engine.mainMixerNode format:format];
    // Sent when headphones or another device change the hardware format. The engine has stopped then.
    [NSNotificationCenter.defaultCenter addObserver:self
                                           selector:@selector(configurationChanged:)
                                               name:AVAudioEngineConfigurationChangeNotification
                                             object:_engine];
}

- (void)dropEngine {
    if (!_engine) return;
    [NSNotificationCenter.defaultCenter removeObserver:self
                                                  name:AVAudioEngineConfigurationChangeNotification
                                                object:_engine];
    [_engine stop];
    _engine = nil;
    _source = nil;
}

// Brings the engine into the state it should be in.
- (void)update {
    const BOOL should = _wanted && !_interrupted && !_background;
    if (!should) {
        [_engine pause];
    } else if (!self.running) {
        NSError* error = nil;
        BOOL ok = [self configureSession];
        if (ok) {
            if (!_engine) [self buildEngine];
            ok = [_engine startAndReturnError:&error];
            if (!ok) {
                if (!_failures) rage::runlog::line("Sound: cannot start: %s", error.localizedDescription.UTF8String ?: "");
                [self dropEngine];
            }
        }
        // The device can be busy for a moment, for example right after a call: look tries again.
        _failures = ok ? 0 : _failures + 1;
        _nextLook = CACurrentMediaTime() + (_failures > 5 ? 5 : _failures ? 1 : double(4 << std::min<NSUInteger>(_stalls, 3)));  // wireless ones take their time
        _rendered = _mixer->rendered();
    }
    [self lookAtRoute];
    if (_onChange) _onChange();
}

- (void)look {
    if (!_wanted || _interrupted || _background || CACurrentMediaTime() < _nextLook) return;
    const uint32_t rendered = _mixer->rendered();
    if (self.running && rendered != _rendered) {
        _rendered = rendered, _stalls = 0;
        _nextLook = CACurrentMediaTime() + 2;
        return;
    }
    if (!_failures && !_stalls) rage::runlog::line("Sound: it had stopped (%s), and is started again", self.running ? "nobody asked for any" : "the engine");
    ++_stalls;
    [self dropEngine];
    [self update];
}

- (void)pretend:(NSString*)what {
    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    AVAudioSession* session = AVAudioSession.sharedInstance;
    if ([what isEqualToString:@"stuck"]) return [_engine pause];
    if ([what isEqualToString:@"reset"]) return [center postNotificationName:AVAudioSessionMediaServicesWereResetNotification object:session];
    if ([what isEqualToString:@"unplugged"])
        return [center postNotificationName:AVAudioSessionRouteChangeNotification object:session userInfo:@{AVAudioSessionRouteChangeReasonKey : @(AVAudioSessionRouteChangeReasonOldDeviceUnavailable)}];
    if ([what isEqualToString:@"plugged"]) {
        [_engine stop];  // as the system does
        [center postNotificationName:AVAudioSessionRouteChangeNotification object:session userInfo:@{AVAudioSessionRouteChangeReasonKey : @(AVAudioSessionRouteChangeReasonNewDeviceAvailable)}];
        if (_engine) [center postNotificationName:AVAudioEngineConfigurationChangeNotification object:_engine];
        return;
    }
    if ([what isEqualToString:@"ended"] || [what isEqualToString:@"resume"]) {
        const NSUInteger hint = [what isEqualToString:@"resume"] ? AVAudioSessionInterruptionOptionShouldResume : 0;
        return [center postNotificationName:AVAudioSessionInterruptionNotification
                                     object:session
                                   userInfo:@{AVAudioSessionInterruptionTypeKey : @(AVAudioSessionInterruptionTypeEnded), AVAudioSessionInterruptionOptionKey : @(hint)}];
    }
    NSMutableDictionary* began = [@{AVAudioSessionInterruptionTypeKey : @(AVAudioSessionInterruptionTypeBegan)} mutableCopy];
    if ([what isEqualToString:@"suspended"]) began[wasSuspendedKey()] = @YES;
    else [_engine pause];  // as the system does
    [center postNotificationName:AVAudioSessionInterruptionNotification object:session userInfo:began];
}

// Notifications can arrive on any thread.
- (void)onMain:(void (^)(AudioOutput* output))work {
    __weak AudioOutput* weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{
        AudioOutput* output = weakSelf;
        if (output) work(output);
    });
}

- (void)interrupted:(NSNotification*)note {
    NSNumber* type = note.userInfo[AVAudioSessionInterruptionTypeKey];
    const BOOL began = type.unsignedIntegerValue == AVAudioSessionInterruptionTypeBegan;
    // Told after coming back, of the time away; no end follows, and nobody calls.
    if (began && wasOnlySuspended(note.userInfo)) return;
    const BOOL unplugged = wasUnplugged(note.userInfo);
    [self onMain:^(AudioOutput* output) {
        // The "should resume" hint is for music players. A game that is on the screen always resumes.
        output->_interrupted = began;
        output->_failures = 0;
        [output update];
        if (began && output->_wanted && output->_onLost) output->_onLost(unplugged);
    }];
}

// What a changed device means for the engine comes to configurationChanged.
- (void)routeChanged:(NSNotification*)note {
    // Not every change of it changes the engine too.
    [self onMain:^(AudioOutput* output) {
        [output lookAtRoute];
        if (output->_onChange) output->_onChange();
    }];
    NSNumber* why = note.userInfo[AVAudioSessionRouteChangeReasonKey];
    if (why.unsignedIntegerValue != AVAudioSessionRouteChangeReasonOldDeviceUnavailable) return;
    [self onMain:^(AudioOutput* output) {
        if (output->_wanted && output->_onLost) output->_onLost(YES);
    }];
}

- (void)configurationChanged:(NSNotification*)note {
    [self onMain:^(AudioOutput* output) {
        // A new engine is the surest way to pick up the new hardware format.
        [output dropEngine];
        output->_failures = 0;
        [output update];
    }];
}

- (void)servicesReset:(NSNotification*)note {
    [self onMain:^(AudioOutput* output) {
        // All audio objects are dead; make new ones.
        [output dropEngine];
        output->_interrupted = NO;
        output->_failures = 0;
        [output update];
    }];
}

- (void)otherAudioChanged:(NSNotification*)note {
    [self onMain:^(AudioOutput* output) {
        if (output->_onChange) output->_onChange();
    }];
}

- (void)enteredBackground:(NSNotification*)note {
    _background = YES;
    [self update];
}

- (void)becameActive:(NSNotification*)note {
    _background = NO;
    // An interruption that ended while the app was away is not always reported.
    _interrupted = NO;
    _failures = 0;
    [self update];
}

@end
