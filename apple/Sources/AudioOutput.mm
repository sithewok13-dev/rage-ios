#import "AudioOutput.h"

#import <AVFoundation/AVFoundation.h>
#import <UIKit/UIKit.h>

#include <algorithm>
#include <cstring>

@implementation AudioOutput {
    rage::Mixer* _mixer;
    AVAudioEngine* _engine;
    AVAudioSourceNode* _source;
    BOOL _wanted;       // between start and stop
    BOOL _interrupted;  // by a call, an alarm, ...
    BOOL _background;
    NSUInteger _retries;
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

- (BOOL)running {
    return _engine != nil && _engine.isRunning;
}

- (BOOL)otherAudioPlaying {
    return AVAudioSession.sharedInstance.secondaryAudioShouldBeSilencedHint;
}

- (void)start {
    _wanted = YES;
    _retries = 0;
    [self update];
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
    if (!ok) NSLog(@"Audio: cannot set the category: %@", error);
    // About 10 ms; the system may choose something else.
    [session setPreferredIOBufferDuration:0.01 error:nil];
    if ([session setActive:YES error:&error]) return YES;
    NSLog(@"Audio: cannot activate the session: %@", error);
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
                NSLog(@"Audio: cannot start: %@", error);
                [self dropEngine];
            }
        }
        if (ok) {
            _retries = 0;
        } else if (_retries < 5) {
            // The device can be busy for a moment, for example right after a call.
            ++_retries;
            __weak AudioOutput* weakSelf = self;
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{
                [weakSelf update];
            });
        }
    }
    if (_onChange) _onChange();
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
    [self onMain:^(AudioOutput* output) {
        // The "should resume" hint is for music players. A game that is on the screen always resumes.
        output->_interrupted = began;
        output->_retries = 0;
        [output update];
        if (began && output->_wanted && output->_onLost) output->_onLost();
    }];
}

// What a changed device means for the engine comes to configurationChanged.
- (void)routeChanged:(NSNotification*)note {
    NSNumber* why = note.userInfo[AVAudioSessionRouteChangeReasonKey];
    if (why.unsignedIntegerValue != AVAudioSessionRouteChangeReasonOldDeviceUnavailable) return;
    [self onMain:^(AudioOutput* output) {
        if (output->_wanted && output->_onLost) output->_onLost();
    }];
}

- (void)configurationChanged:(NSNotification*)note {
    [self onMain:^(AudioOutput* output) {
        // A new engine is the surest way to pick up the new hardware format.
        [output dropEngine];
        output->_retries = 0;
        [output update];
    }];
}

- (void)servicesReset:(NSNotification*)note {
    [self onMain:^(AudioOutput* output) {
        // All audio objects are dead; make new ones.
        [output dropEngine];
        output->_interrupted = NO;
        output->_retries = 0;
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
    _retries = 0;
    [self update];
}

@end
