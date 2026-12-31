// Plays a rage::Mixer through the device's speaker or headphones. Nothing but plumbing: all mixing is
// in engine/audio. Use it from the main thread.
#pragma once
#import <Foundation/Foundation.h>

#include "engine/audio/mixer.h"

NS_ASSUME_NONNULL_BEGIN

@interface AudioOutput : NSObject

// The mixer must outlive this object. It may have any sample rate; the system converts it.
- (instancetype)initWithMixer:(rage::Mixer*)mixer NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

// Sound stays off until start, and goes on by itself after calls, alarms and changed headphones.
// It pauses while the app is in the background.
- (void)start;
- (void)stop;
// For good, whoever still holds this object: the mixer may go right after.
- (void)close;

@property(nonatomic, readonly) BOOL running;

// To be called often while the game plays. Now and then it looks whether the device really asks for sound, and starts
// it again if not: not everything that stops it is told to the app.
- (void)look;
// For the tests in the simulator, as the system tells of them: "call", "ended" (without a word on going on), "resume" (with
// it), "suspended", "unplugged", "plugged" or "reset"; and "stuck".
- (void)pretend:(NSString*)what;

// NO (the default): the ring/silent switch mutes the game, as usual for games.
// YES: the game can be heard with the switch on silent. In both cases music from other apps goes on.
@property(nonatomic) BOOL ignoresSilentSwitch;

// YES while another app plays music; the game should then leave out its own.
@property(nonatomic, readonly) BOOL otherAudioPlaying;

// YES while the device plays through its own loudspeaker, NO with headphones, a car or a television.
@property(nonatomic, readonly) BOOL ownSpeaker;

// Called on the main thread when running, otherAudioPlaying or ownSpeaker may have changed. Pass
// !output.running on to SoundSystem::setSuspended and mute the music group for otherAudioPlaying.
@property(nonatomic, copy, nullable) void (^onChange)(void);

// Called on the main thread when headphones were taken out, or a call or an alarm took the sound away: nobody hears the
// game now, or not the one who plays it. `unplugged`: it was the headphones or the like.
@property(nonatomic, copy, nullable) void (^onLost)(BOOL unplugged);

@end

NS_ASSUME_NONNULL_END
