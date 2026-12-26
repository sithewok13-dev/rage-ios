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
enum Kind { Fire, Aim, Reload, Jump, Crouch, Use, Heal, Weapon, Throw, NextThrow, Ammo, Melee, Boost, Handbrake, Recover, Accept, Decline, Scope, kCount };
struct Look {
    const char* symbol;
    const char* label;
    CGFloat size;
    CGPoint place;
};
// Middles, from the corner under the right thumb. Those that are never shown together may share a place.
const Look kLooks[kCount] = {
    {"scope", "Fire", 80, {58, 108}},
    {"plus.magnifyingglass", "Aim", 58, {52, 194}},
    {"arrow.clockwise", "Reload", 50, {146, 104}},
    {"arrow.up", "Jump", 56, {36, 30}},
    {"arrow.down.to.line", "Crouch", 50, {114, 30}},
    {"hand.raised.fill", "Use", 62, {196, 58}},
    {"cross.case.fill", "Heal", 50, {136, 172}},
    {"arrow.left.arrow.right", "Next weapon", 50, {208, 128}},
    {"arrow.up.forward", "Throw", 50, {196, 188}},
    {"arrow.triangle.2.circlepath", "Next throwable", 42, {262, 150}},
    {"square.stack.3d.up.fill", "Next ammunition", 42, {128, 230}},
    {"hand.point.right.fill", "Strike", 46, {262, 94}},
    {"bolt.fill", "Boost", 80, {58, 108}},
    {"exclamationmark.octagon", "Handbrake", 62, {126, 36}},
    {"arrow.counterclockwise.circle", "Back on the wheels", 58, {52, 194}},
    {"checkmark", "Accept", 66, {58, 66}},
    {"xmark", "Decline", 66, {150, 66}},
    {"plus.forwardslash.minus", "Scope", 46, {52, 254}},
};
}  // namespace

@implementation GameButtonsView {
    DragButton* _buttons[kCount];
    BOOL _held[kCount], _pressed[kCount];
    NSUInteger _holds;  // the presses of the weapon button so far
    BOOL _waiting;      // a finger is on it, and it is not yet known what for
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
        [self show:HudState()];
    }
    return self;
}

- (void)layoutSubviews {
    [super layoutSubviews];
    const CGRect b = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
    const CGFloat right = CGRectGetMaxX(b) - 14, bottom = CGRectGetMaxY(b) - 14;
    for (int i = 0; i < kCount; ++i) {
        const CGFloat s = kLooks[i].size;
        _buttons[i].bounds = CGRectMake(0, 0, s, s);
        _buttons[i].center = CGPointMake(right - kLooks[i].place.x, bottom - kLooks[i].place.y);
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
    if (i == Weapon) {
        // It is the next one when the finger leaves it soon.
        _held[i] = _pressed[i] = NO;
        b.backgroundColor = [UIColor colorWithRed:0.78 green:0.36 blue:0.16 alpha:0.75];
        const NSUInteger mine = ++_holds;
        _waiting = YES;
        __weak GameButtonsView* weak = self;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(0.35 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{ [weak heldWeapon:mine]; });
        return;
    }
    [self paint:int(i)];
}

- (void)heldWeapon:(NSUInteger)press {
    if (press != _holds || !_waiting) return;
    _waiting = NO;
    if (_onChoose) _onChoose();
}

- (void)up:(UIButton*)b {
    if (b.tag == Weapon && _waiting) _waiting = NO, _pressed[Weapon] = YES;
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
    in.nextWeapon |= _held[Weapon] || _pressed[Weapon];
    in.throwItem |= _held[Throw] || _pressed[Throw];
    in.nextThrowable |= _held[NextThrow] || _pressed[NextThrow];
    in.nextAmmo |= _held[Ammo] || _pressed[Ammo];
    in.melee |= _held[Melee] || _pressed[Melee];
    in.nextScope |= _held[Scope] || _pressed[Scope];
    in.boost |= _held[Boost] || _pressed[Boost];
    in.handbrake |= _held[Handbrake] || _pressed[Handbrake];
    in.recover |= _held[Recover] || _pressed[Recover];
    in.accept |= _held[Accept] || _pressed[Accept];
    in.decline |= _held[Decline] || _pressed[Decline];
    in.aim |= _aiming;
    in.crouch |= _crouching;
    for (BOOL& p : _pressed) p = NO;
}

- (void)releaseAll {
    _waiting = NO;
    for (int i = 0; i < kCount; ++i) {
        _held[i] = _pressed[i] = NO;
        [_buttons[i] cancelTrackingWithEvent:nil];
        [self paint:i];
    }
}

- (void)show:(const HudState&)hud {
    const bool foot = !hud.driving && !hud.offer && !hud.film, gun = foot && !hud.fists;
    bool shown[kCount];
    shown[Fire] = shown[Jump] = shown[Crouch] = foot;
    shown[Aim] = shown[Reload] = shown[Melee] = gun;
    shown[Use] = !hud.offer && !hud.prompt.empty();
    shown[Heal] = foot && hud.bandages > 0 && hud.health < hud.maxHealth;
    shown[Weapon] = foot && hud.weapons > 1;
    shown[Throw] = foot && hud.throwables > 0;
    shown[NextThrow] = foot && hud.throwableKinds > 1;
    shown[Ammo] = gun && hud.ammoKinds > 1;
    shown[Scope] = gun && hud.scope && hud.scopeLevels > 1;
    shown[Boost] = shown[Handbrake] = hud.driving && !hud.offer && !hud.film;
    shown[Recover] = hud.driving && hud.stuck && !hud.film;
    shown[Accept] = shown[Decline] = hud.offer;
    for (int i = 0; i < kCount; ++i) {
        if (_buttons[i].hidden == !shown[i]) continue;
        _buttons[i].hidden = !shown[i];
        if (shown[i]) continue;
        // A finger may still be on it.
        if (i == Weapon) _waiting = NO;
        _held[i] = _pressed[i] = NO;
        [_buttons[i] cancelTrackingWithEvent:nil];
        if (i == Aim) self.aiming = NO;
        [self paint:i];
    }
}

@end
