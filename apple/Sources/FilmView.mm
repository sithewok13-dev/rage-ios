#import "FilmView.h"

#import <AVFoundation/AVFoundation.h>

#include <cmath>

#include "engine/render/run_log.h"

using namespace rage;

namespace {
constexpr float kPatience = 10;  // for the first picture
}  // namespace

@implementation FilmView {
    AVPlayer* _player;
    void (^_over)(void);
    UIButton *_goOn, *_skip;
    UILabel* _status;
    float _buttonsFor, _since;
    BOOL _begun, _onSkip;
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
        [self addGestureRecognizer:[[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(tapped)]];
        _goOn = [self button:@"Continue" action:@selector(goOn)];
        _skip = [self button:@"Skip" action:@selector(finish)];
        _status = [[UILabel alloc] initWithFrame:CGRectMake(0, 0, 1, 1)];
        _status.accessibilityLabel = @"Film";
        _status.accessibilityIdentifier = @"film";
        [self addSubview:_status];
        NSNotificationCenter* nc = NSNotificationCenter.defaultCenter;
        [nc addObserver:self selector:@selector(putAway) name:UIApplicationWillResignActiveNotification object:nil];
        [nc addObserver:self selector:@selector(interrupted:) name:AVAudioSessionInterruptionNotification object:nil];
        [nc addObserver:self selector:@selector(routeChanged:) name:AVAudioSessionRouteChangeNotification object:nil];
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
    // As the game does it: heard with the switch on silent, and beside the music of other apps.
    NSError* error = nil;
    AVAudioSession* session = AVAudioSession.sharedInstance;
    if (![session setCategory:AVAudioSessionCategoryPlayback mode:AVAudioSessionModeDefault options:AVAudioSessionCategoryOptionMixWithOthers error:&error] || ![session setActive:YES error:&error])
        runlog::line("Film: no sound: %s", error.localizedDescription.UTF8String ?: "");
    _player = [AVPlayer playerWithURL:file];
    _player.volume = volume;
    _player.allowsExternalPlayback = NO;
    _player.actionAtItemEnd = AVPlayerActionAtItemEndPause;
    ((AVPlayerLayer*)self.layer).player = _player;
    runlog::line("Film: %s", file.lastPathComponent.UTF8String);
    _waiting = _begun = NO, _since = 0;
    self.hidden = NO;
    [self showButtons:0];
    if (UIApplication.sharedApplication.applicationState == UIApplicationStateActive) [_player play];
    else [self putAway];
    UIAccessibilityPostNotification(UIAccessibilityScreenChangedNotification, self);
}

- (void)step:(float)dt {
    if (!_player) return;
    if (_player.currentItem.status == AVPlayerItemStatusFailed) {
        runlog::line("Film: it cannot be played: %s", _player.currentItem.error.localizedDescription.UTF8String ?: "");
        return [self finish];
    }
    if (_waiting) return;
    if (!_begun) {
        _begun = CMTimeGetSeconds(_player.currentTime) > 0;
        if (!_begun && (_since += dt) > kPatience) {
            runlog::line("Film: it does not begin");
            return [self finish];
        }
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

- (void)showButtons:(float)seconds {
    _buttonsFor = seconds;
    _skip.hidden = !_waiting && seconds <= 0;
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

// A touch by accident ends nothing: it only brings the button.
- (void)tapped {
    if (!_waiting) [self showButtons:_skip.hidden ? _shown : 0];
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
    if (_skip.hidden) return [self showButtons:_shown];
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
    [AVAudioSession.sharedInstance setActive:YES error:nil];
    [_player play];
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
        if (self->_player && item == self->_player.currentItem) [self finish];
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
