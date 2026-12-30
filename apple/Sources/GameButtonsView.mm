#import "GameButtonsView.h"

#include "engine/game/app/touch_layout.h"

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
// In the order of TouchButton.
enum Kind { Fire, Aim, Reload, Jump, Crouch, Use, Heal, Weapon, Throw, NextThrow, Ammo, Melee, Scope, Gadget, Boost, Handbrake, Recover, Accept, Decline, kCount };
static_assert(kCount == rage::app::kTouchButtons && Boost == int(rage::app::TouchButton::Boost) && Decline == int(rage::app::TouchButton::Decline), "the same buttons");
struct Look {
    const char* symbol;
    const char* label;
};
const Look kLooks[kCount] = {
    {"scope", "Fire"},
    {"plus.magnifyingglass", "Aim"},
    {"arrow.clockwise", "Reload"},
    {"arrow.up", "Jump"},
    {"arrow.down.to.line", "Crouch"},
    {"hand.raised.fill", "Use"},
    {"cross.case.fill", "Bandage"},
    {"arrow.left.arrow.right", "Next weapon"},
    {"arrow.up.forward", "Throw"},
    {"arrow.triangle.2.circlepath", "Choose what to throw"},
    {"square.stack.3d.up.fill", "Next ammo"},
    {"hand.point.right.fill", "Melee attack"},
    {"plus.forwardslash.minus", "Scope"},
    {"wrench.and.screwdriver.fill", "Use gadget"},
    {"bolt.fill", "Boost"},
    {"exclamationmark.octagon", "Handbrake"},
    {"arrow.counterclockwise.circle", "Back on the wheels"},
    {"checkmark", "Accept"},
    {"xmark", "Decline"},
};
}  // namespace

@implementation GameButtonsView {
    DragButton* _buttons[kCount];
    BOOL _held[kCount], _pressed[kCount];
    NSUInteger _holds;  // the presses of the weapon button so far
    BOOL _waiting;      // a finger is on it, and it is not yet known what for
    float _size;
    BOOL _left;
    float _shownScale;
    rage::app::TouchLayout _layout;
    rage::app::TouchShown _shownNow;
    rage::app::TouchHolds _goesOn;
    std::string _gadget, _throwable;
    bool _driving;
    BOOL _boostInFront;  // where the trigger is otherwise: a vehicle without weapons
}

- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        self.multipleTouchEnabled = YES;
        _size = 1;
        __weak GameButtonsView* weak = self;
        for (int i = 0; i < kCount; ++i) {
            DragButton* b = [DragButton buttonWithType:UIButtonTypeCustom];
            const Look& look = kLooks[i];
            b.tag = i;
            b.tintColor = UIColor.whiteColor;
            b.backgroundColor = [UIColor colorWithWhite:0.1 alpha:0.4];
            b.layer.borderColor = [UIColor colorWithWhite:1 alpha:0.35].CGColor;
            b.layer.borderWidth = 1;
            b.exclusiveTouch = NO;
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

- (void)setSize:(float)size leftHanded:(BOOL)left {
    if (size == _size && left == _left) return;
    _size = size, _left = left;
    [self setNeedsLayout];
}

- (void)layoutSubviews {
    [super layoutSubviews];
    const CGSize all = self.bounds.size;
    const UIEdgeInsets safe = self.safeAreaInsets;
    rage::app::TouchLayout l = rage::app::layTouch({float(all.width), float(all.height), float(safe.left), float(safe.top), float(safe.right), float(safe.bottom)}, _size, _left, 60);
    if (_boostInFront) l.button[Boost].middle = l.button[Fire].middle;
    _layout = l;
    for (int i = 0; i < kCount; ++i) {
        const rage::app::TouchLayout::Spot& spot = l.button[i];
        const CGFloat s = l.button[i].size;
        _buttons[i].bounds = CGRectMake(0, 0, s, s);
        _buttons[i].center = CGPointMake(spot.middle.x, spot.middle.y);
        if (l.scale == _shownScale) continue;
        _buttons[i].layer.cornerRadius = s / 2;
        UIImageSymbolConfiguration* size = [UIImageSymbolConfiguration configurationWithPointSize:s * 0.36 weight:UIImageSymbolWeightSemibold];
        [_buttons[i] setImage:[UIImage systemImageNamed:@(kLooks[i].symbol) withConfiguration:size] forState:UIControlStateNormal];
    }
    _shownScale = l.scale;
}

- (const rage::app::TouchLayout&)layout {
    return _layout;
}

- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
    if (![super hitTest:point withEvent:event]) return nil;  // it is hidden itself
    const int i = rage::app::touchAt(_layout, _shownNow, {float(point.x), float(point.y)});
    return i < 0 ? nil : _buttons[i];
}

- (void)down:(UIButton*)b {
    if (_onTouch) _onTouch();
    const NSInteger i = b.tag;
    _held[i] = _pressed[i] = YES;
    _goesOn.down(rage::app::TouchButton(i), CACurrentMediaTime());
    if (i == Aim) self.aiming = _aimHolds || !_aiming;
    if (i == Crouch && !(_crouchHolds && _crouching)) [self toggleCrouch];
    if (i == Weapon && _buttons[Boost].hidden) {  // not at the wheel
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
    _goesOn.up(rage::app::TouchButton(b.tag), CACurrentMediaTime());
    [self paint:int(b.tag)];
}

// What counts only while a finger is on it ends here: the thumb may have gone on to the trigger.
- (void)endHolds {
    const double now = CACurrentMediaTime();
    if (_aiming && _aimHolds && !_held[Aim] && !_goesOn.goesOn(rage::app::TouchButton::Aim, now)) self.aiming = NO;
    if (_crouching && _crouchHolds && !_held[Crouch] && !_goesOn.goesOn(rage::app::TouchButton::Crouch, now)) [self toggleCrouch];
}

- (void)paint:(int)i {
    const BOOL on = i == Aim ? _aiming : i == Crouch ? _crouching : _held[i];
    _buttons[i].backgroundColor = on ? [UIColor colorWithRed:0.78 green:0.36 blue:0.16 alpha:0.75] : [UIColor colorWithWhite:0.1 alpha:0.4];
    if (i == Aim || i == Crouch) _buttons[i].accessibilityValue = on ? @"on" : @"off";
}

- (void)setAimHolds:(BOOL)holds {
    if (holds == _aimHolds) return;
    _aimHolds = holds, self.aiming = NO;
}
- (void)setCrouchHolds:(BOOL)holds {
    if (holds == _crouchHolds) return;
    _crouchHolds = holds;
    if (_crouching) [self toggleCrouch];
}

- (void)setAiming:(BOOL)aiming {
    _aiming = aiming;
    [self paint:Aim];
}

- (void)toggleCrouch {
    _crouching = !_crouching;
    [self paint:Crouch];
}

- (void)addTo:(GameInput&)in stickAtEnd:(BOOL)end {
    _goesOn.stick(end);
    [self endHolds];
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
    in.gadget |= _held[Gadget] || _pressed[Gadget];
    in.boost |= _held[Boost] || _pressed[Boost] || _goesOn.goesOn(rage::app::TouchButton::Boost, CACurrentMediaTime());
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
    _goesOn.clear();
    if (_aimHolds) _aiming = NO;
    if (_crouchHolds) _crouching = NO;
    for (int i = 0; i < kCount; ++i) {
        _held[i] = _pressed[i] = NO;
        [_buttons[i] cancelTrackingWithEvent:nil];
        [self paint:i];
    }
}

- (void)show:(const HudState&)hud {
    // It says what it is about to use.
    if (hud.gadgets > 0 && hud.gadget != _gadget) _gadget = hud.gadget, _buttons[Gadget].accessibilityLabel = [@"Use " stringByAppendingString:@(_gadget.c_str()) ?: @""];
    if (hud.throwables > 0 && hud.throwable != _throwable) _throwable = hud.throwable, _buttons[Throw].accessibilityLabel = [(hud.driving ? @"Use " : @"Throw ") stringByAppendingString:@(_throwable.c_str()) ?: @""];
    if (hud.driving != _driving) _driving = hud.driving, _buttons[Heal].accessibilityLabel = _driving ? @"Repair" : @(kLooks[Heal].label);
    const rage::app::TouchShown shown = rage::app::touchShown(hud);
    _shownNow = shown;
    if (shown[Boost] && _boostInFront == shown[Fire]) _boostInFront = !shown[Fire], [self setNeedsLayout];
    for (int i = 0; i < kCount; ++i) {
        if (_buttons[i].hidden == !shown[size_t(i)]) continue;
        _buttons[i].hidden = !shown[size_t(i)];
        if (shown[size_t(i)]) continue;
        // A finger may still be on it.
        if (i == Weapon) _waiting = NO;
        _held[i] = _pressed[i] = NO;
        [_buttons[i] cancelTrackingWithEvent:nil];
        if (i == Aim) self.aiming = NO;
        if (i == Crouch && _crouchHolds) _crouching = NO;
        [self paint:i];
    }
}

@end
