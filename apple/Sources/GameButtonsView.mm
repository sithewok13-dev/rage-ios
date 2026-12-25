#import "GameButtonsView.h"

using rage::game::GameInput;
using rage::game::HudState;

// A round button that says when the finger on it moves.
@interface DragButton : UIButton
@property(nonatomic, copy) void (^onDrag)(CGPoint delta);
@end

@implementation DragButton
- (BOOL)beginTrackingWithTouch:(UITouch*)touch withEvent:(UIEvent*)event {
    [super beginTrackingWithTouch:touch withEvent:event];
    return YES;
}
- (BOOL)continueTrackingWithTouch:(UITouch*)touch withEvent:(UIEvent*)event {
    [super continueTrackingWithTouch:touch withEvent:event];
    const CGPoint p = [touch locationInView:self.superview], q = [touch previousLocationInView:self.superview];
    if (_onDrag) _onDrag(CGPointMake(p.x - q.x, p.y - q.y));
    return YES;  // however far it goes
}
@end

namespace {
enum Kind { Fire, Aim, Reload, Jump, Crouch, Use, Heal, kCount };
struct Look {
    const char* symbol;
    const char* label;
    CGFloat size;
};
const Look kLooks[kCount] = {{"scope", "Fire", 80},          {"plus.magnifyingglass", "Aim", 58}, {"arrow.clockwise", "Reload", 50}, {"arrow.up", "Jump", 56},
                             {"arrow.down.to.line", "Crouch", 50}, {"hand.raised.fill", "Use", 62},        {"cross.case.fill", "Heal", 50}};
}  // namespace

@implementation GameButtonsView {
    DragButton* _buttons[kCount];
    BOOL _held[kCount], _pressed[kCount];
}

- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        self.multipleTouchEnabled = YES;
        __weak GameButtonsView* weak = self;
        for (int i = 0; i < kCount; ++i) {
            DragButton* b = [DragButton buttonWithType:UIButtonTypeCustom];
            const Look& look = kLooks[i];
            b.tag = i;
            b.tintColor = UIColor.whiteColor;
            b.backgroundColor = [UIColor colorWithWhite:0.1 alpha:0.4];
            b.layer.cornerRadius = look.size / 2;
            b.layer.borderColor = [UIColor colorWithWhite:1 alpha:0.35].CGColor;
            b.layer.borderWidth = 1;
            b.exclusiveTouch = NO;
            UIImageSymbolConfiguration* size = [UIImageSymbolConfiguration configurationWithPointSize:look.size * 0.36 weight:UIImageSymbolWeightSemibold];
            [b setImage:[UIImage systemImageNamed:@(look.symbol) withConfiguration:size] forState:UIControlStateNormal];
            b.accessibilityLabel = @(look.label);
            b.onDrag = ^(CGPoint d) {
                GameButtonsView* me = weak;
                if (me.onDrag) me.onDrag(d);
            };
            [b addTarget:self action:@selector(down:) forControlEvents:UIControlEventTouchDown];
            [b addTarget:self action:@selector(up:)
                forControlEvents:UIControlEventTouchUpInside | UIControlEventTouchUpOutside | UIControlEventTouchCancel];
            [self addSubview:b];
            _buttons[i] = b;
        }
        _buttons[Use].hidden = _buttons[Heal].hidden = YES;
    }
    return self;
}

- (void)layoutSubviews {
    [super layoutSubviews];
    const CGRect b = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
    const CGFloat right = CGRectGetMaxX(b) - 14, bottom = CGRectGetMaxY(b) - 14;
    // Middles, from the corner under the right thumb.
    static const CGPoint places[kCount] = {{58, 108}, {52, 194}, {146, 104}, {36, 30}, {114, 30}, {196, 58}, {136, 172}};
    for (int i = 0; i < kCount; ++i) {
        const CGFloat s = kLooks[i].size;
        _buttons[i].bounds = CGRectMake(0, 0, s, s);
        _buttons[i].center = CGPointMake(right - places[i].x, bottom - places[i].y);
    }
}

- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
    UIView* hit = [super hitTest:point withEvent:event];
    return hit == self ? nil : hit;
}

- (void)down:(UIButton*)b {
    if (_onTouch) _onTouch();
    const NSInteger i = b.tag;
    _held[i] = _pressed[i] = YES;
    if (i == Aim) self.aiming = !_aiming;
    if (i == Crouch) [self toggleCrouch];
    [self paint:int(i)];
}

- (void)up:(UIButton*)b {
    _held[b.tag] = NO;
    [self paint:int(b.tag)];
}

- (void)paint:(int)i {
    const BOOL on = i == Aim ? _aiming : i == Crouch ? _crouching : _held[i];
    _buttons[i].backgroundColor = on ? [UIColor colorWithRed:0.78 green:0.36 blue:0.16 alpha:0.75] : [UIColor colorWithWhite:0.1 alpha:0.4];
    if (i == Aim || i == Crouch) _buttons[i].accessibilityValue = on ? @"on" : @"off";
}

- (void)setAiming:(BOOL)aiming {
    _aiming = aiming;
    [self paint:Aim];
}

- (void)toggleCrouch {
    _crouching = !_crouching;
    [self paint:Crouch];
}

- (void)addTo:(GameInput&)in {
    if (_pressed[Jump] && _crouching) {
        // Up first; the next press jumps.
        [self toggleCrouch];
        _pressed[Jump] = _held[Jump] = NO;
    }
    in.fire |= _held[Fire] || _pressed[Fire];
    in.reload |= _held[Reload] || _pressed[Reload];
    in.jump |= _held[Jump] || _pressed[Jump];
    in.use |= _held[Use] || _pressed[Use];
    in.heal |= _held[Heal] || _pressed[Heal];
    in.aim |= _aiming;
    in.crouch |= _crouching;
    for (BOOL& p : _pressed) p = NO;
}

- (void)releaseAll {
    for (int i = 0; i < kCount; ++i) {
        _held[i] = _pressed[i] = NO;
        [_buttons[i] cancelTrackingWithEvent:nil];
        [self paint:i];
    }
}

- (void)show:(const HudState&)hud {
    _buttons[Use].hidden = hud.prompt.empty();
    _buttons[Heal].hidden = hud.bandages <= 0 || hud.health >= hud.maxHealth;
}

@end
