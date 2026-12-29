#import "FilmView.h"
#import "PressLog.h"

#import <AVFoundation/AVFoundation.h>

#include <cmath>

#include "engine/render/run_log.h"

using namespace rage;

namespace {
constexpr float kPatience = 10;  // for the first picture

// The system's own part for sound and films has started again, and what was made before is dead.
bool isReset(NSError* e) { return [e.domain isEqualToString:AVFoundationErrorDomain] && e.code == AVErrorMediaServicesWereReset; }
}  // namespace

@implementation FilmView {
    AVPlayer* _player;
    void (^_over)(void);
    UIButton *_goOn, *_skip;
    UILabel* _status;
    float _buttonsFor, _since;
    BOOL _begun, _onSkip;
    NSURL* _file;
    double _at;   // seconds, at the last look
    int _lost;    // how often the player died since a film last moved
}

+ (Class)layerClass {
    return AVPlayerLayer.class;
}

- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        self.backgroundColor = UIColor.blackColor;
        self.hidden = YES;
        _shown = 4;
        ((AVPlayerLayer*)self.layer).videoGravity = AVLayerVideoGravityResizeAspect;
        _goOn = [self button:@"Continue" action:@selector(goOn)];
        _skip = [self button:@"Skip" action:@selector(finish)];
        _status = [[UILabel alloc] initWithFrame:CGRectMake(0, 0, 1, 1)];
        _status.accessibilityLabel = @"Film";
        _status.accessibilityIdentifier = @"film";
        [self addSubview:_status];
        NSNotificationCenter* nc = NSNotificationCenter.defaultCenter;
        [nc addObserver:self selector:@selector(voiceOverChanged) name:UIAccessibilityVoiceOverStatusDidChangeNotification object:nil];
        [nc addObserver:self selector:@selector(voiceOverChanged) name:UIAccessibilitySwitchControlStatusDidChangeNotification object:nil];
        [nc addObserver:self selector:@selector(putAway) name:UIApplicationWillResignActiveNotification object:nil];
        [nc addObserver:self selector:@selector(interrupted:) name:AVAudioSessionInterruptionNotification object:nil];
        [nc addObserver:self selector:@selector(routeChanged:) name:AVAudioSessionRouteChangeNotification object:nil];
        [nc addObserver:self selector:@selector(servicesReset:) name:AVAudioSessionMediaServicesWereResetNotification object:nil];
        [nc addObserver:self selector:@selector(ended:) name:AVPlayerItemDidPlayToEndTimeNotification object:nil];
        [nc addObserver:self selector:@selector(ended:) name:AVPlayerItemFailedToPlayToEndTimeNotification object:nil];
    }
    return self;
}

- (void)dealloc {
    [NSNotificationCenter.defaultCenter removeObserver:self];
}

- (UIButton*)button:(NSString*)title action:(SEL)action {
    UIButton* b = [UIButton buttonWithType:UIButtonTypeSystem];
    [b setTitle:title forState:UIControlStateNormal];
    b.titleLabel.font = [UIFont systemFontOfSize:17 weight:UIFontWeightSemibold];
    b.tintColor = UIColor.whiteColor;
    b.backgroundColor = [UIColor colorWithWhite:0.12 alpha:0.85];
    b.layer.cornerRadius = 10;
    b.layer.borderColor = UIColor.whiteColor.CGColor;
    b.hidden = YES;
    [b addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];
    [PressLog.shared follow:b];
    [self addSubview:b];
    return b;
}

- (void)layoutSubviews {
    [super layoutSubviews];
    const CGRect b = CGRectInset(UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets), 16, 16);
    _skip.frame = CGRectMake(CGRectGetMaxX(b) - 110, CGRectGetMinY(b), 110, 48);
    _goOn.frame = CGRectMake(CGRectGetMidX(b) - 80, CGRectGetMidY(b) - 28, 160, 56);
}

- (void)play:(NSURL*)file volume:(float)volume then:(void (^)(void))over {
    [self finish];
    _over = over;
    _file = file, _at = 0, _lost = 0;
    [self makeSound];
    [self makePlayer:volume];
    runlog::line("Film: %s", file.lastPathComponent.UTF8String);
    _waiting = _begun = NO, _since = 0;
    self.hidden = NO;
    [self showButtons:0];
    if (UIApplication.sharedApplication.applicationState == UIApplicationStateActive) [_player play];
    else [self putAway];
    UIAccessibilityPostNotification(UIAccessibilityScreenChangedNotification, _skip.hidden ? self : _skip);
}

- (void)makeSound {
    // As the game does it: heard with the switch on silent, and beside the music of other apps.
    NSError* error = nil;
    AVAudioSession* session = AVAudioSession.sharedInstance;
    if (![session setCategory:AVAudioSessionCategoryPlayback mode:AVAudioSessionModeDefault options:AVAudioSessionCategoryOptionMixWithOthers error:&error] || ![session setActive:YES error:&error])
        runlog::line("Film: no sound: %s", error.localizedDescription.UTF8String ?: "");
}

- (void)makePlayer:(float)volume {
    _player = [AVPlayer playerWithURL:_file];
    _player.volume = volume;
    _player.allowsExternalPlayback = NO;
    _player.actionAtItemEnd = AVPlayerActionAtItemEndPause;
    ((AVPlayerLayer*)self.layer).player = _player;
}

// A new player, where the film was. It waits, as after a call.
- (void)startOver {
    if (!_player) return;
    runlog::line("Film: the player has to be made again, at %.0f s", _at);
    ++_lost;
    const float volume = _player.volume;
    [self putAway];
    [self makePlayer:volume];
    [_player seekToTime:CMTimeMakeWithSeconds(_at, 600) toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero];
    _begun = NO;
}

- (void)servicesReset:(NSNotification*)n {
    dispatch_async(dispatch_get_main_queue(), ^{ [self startOver]; });
}

- (void)step:(float)dt {
    if (!_player) return;
    if (_player.currentItem.status == AVPlayerItemStatusFailed) {
        if (isReset(_player.currentItem.error) && _lost < 3) return [self startOver];
        runlog::line("Film: it cannot be played: %s", _player.currentItem.error.localizedDescription.UTF8String ?: "");
        return [self finish];
    }
    if (_waiting) return;
    if (_begun && self.seconds > 0) _at = self.seconds;
    if (!_begun) {
        _begun = CMTimeGetSeconds(_player.currentTime) > _at;
        if (!_begun && (_since += dt) > kPatience) {
            runlog::line("Film: it does not begin");
            return [self finish];
        }
        if (_begun) _lost = 0;
    }
    if (_buttonsFor > 0 && (_buttonsFor -= dt) <= 0) [self showButtons:0];
}

- (void)setStatus:(NSString*)status {
    _status.isAccessibilityElement = status != nil;
    _status.accessibilityValue = status;
}
- (NSString*)status {
    return _status.accessibilityValue;
}

- (double)seconds {
    const double t = _player ? CMTimeGetSeconds(_player.currentTime) : -1;
    return std::isfinite(t) ? t : 0;
}

// Whoever cannot see the film, or not touch the glass where they like, has no way to bring the button: it stays for them.
- (BOOL)keepsSkip {
    // For the check in the simulator, where neither can be turned on.
    static const BOOL asIf = [NSUserDefaults.standardUserDefaults boolForKey:@"RageTestVoiceOver"];
    return asIf || UIAccessibilityIsVoiceOverRunning() || UIAccessibilityIsSwitchControlRunning();
}

- (void)voiceOverChanged {
    if (_player && !_waiting) [self showButtons:_buttonsFor];
}

// VoiceOver's own gesture for "away with this": two fingers to and fro.
- (BOOL)accessibilityPerformEscape {
    if (!_player) return NO;
    [self finish];
    return YES;
}

- (void)showButtons:(float)seconds {
    _buttonsFor = seconds;
    _skip.hidden = !_waiting && seconds <= 0 && !self.keepsSkip;
    _goOn.hidden = !_waiting;
    [self paint];
}

- (void)paint {
    const BOOL skip = !_waiting || _onSkip;
    _skip.layer.borderWidth = _usingPad && skip ? 3 : 0;
    _goOn.layer.borderWidth = _usingPad && !skip ? 3 : 0;
}

- (void)setUsingPad:(BOOL)on {
    if (on == _usingPad) return;
    _usingPad = on;
    [self paint];
}

- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
    if (!self.hidden) [PressLog.shared came:event];
    return [super hitTest:point withEvent:event];
}

// A touch by accident ends nothing: it only brings the button, which goes again by itself. It counts as soon as the finger is
// down, however long that stays and however busy the phone is: a recognizer for taps gives up on slow ones. And a second one
// does not take the button away: whoever sees nothing at once taps twice.
- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    [PressLog.shared note:_waiting ? @"film touched, it waits" : @"film touched"];
    if (!_waiting) [self showButtons:_shown];
}

- (void)key:(app::MenuKey)key {
    using app::MenuKey;
    if (!_player) return;
    if (_waiting) {
        if (key == MenuKey::Accept) return _onSkip ? [self finish] : [self goOn];
        if (key == MenuKey::Up || key == MenuKey::Right) _onSkip = YES;
        if (key == MenuKey::Down || key == MenuKey::Left) _onSkip = NO;
        return [self paint];
    }
    if (_buttonsFor <= 0) return [self showButtons:_shown];  // the first press only brings it, also where it stays anyway
    if (key == MenuKey::Accept) return [self finish];
    if (key == MenuKey::Back) [self showButtons:0];
}

- (void)putAway {
    if (!_player || _waiting) return;
    [_player pause];
    _waiting = YES, _onSkip = NO;
    [self showButtons:0];
}

- (void)goOn {
    if (!_player || !_waiting) return;
    _waiting = NO, _since = 0;
    [self showButtons:0];
    [self makeSound];  // what it was set to may be gone, see servicesReset
    [_player play];
    // For the test in the simulator.
    static double resets = [NSUserDefaults.standardUserDefaults doubleForKey:@"RageTestFilmReset"];
    if (resets <= 0) return;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(resets * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        [NSNotificationCenter.defaultCenter postNotificationName:AVAudioSessionMediaServicesWereResetNotification object:AVAudioSession.sharedInstance];
    });
    resets = 0;
}

- (void)interrupted:(NSNotification*)n {
    if ([n.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue] != AVAudioSessionInterruptionTypeBegan) return;
    dispatch_async(dispatch_get_main_queue(), ^{ [self putAway]; });
}

- (void)routeChanged:(NSNotification*)n {
    if ([n.userInfo[AVAudioSessionRouteChangeReasonKey] unsignedIntegerValue] != AVAudioSessionRouteChangeReasonOldDeviceUnavailable) return;
    dispatch_async(dispatch_get_main_queue(), ^{ [self putAway]; });
}

- (void)ended:(NSNotification*)n {
    AVPlayerItem* const item = n.object;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!self->_player || item != self->_player.currentItem) return;
        if (isReset(n.userInfo[AVPlayerItemFailedToPlayToEndTimeErrorKey]) && self->_lost < 3) return [self startOver];
        [self finish];
    });
}

- (void)finish {
    if (!_player) return;
    runlog::line("Film: over after %.0f s", self.seconds);
    [_player pause];
    ((AVPlayerLayer*)self.layer).player = nil;
    _player = nil;
    _waiting = NO;
    self.hidden = YES;
    void (^const over)(void) = _over;
    _over = nil;
    if (over) over();
}

@end
