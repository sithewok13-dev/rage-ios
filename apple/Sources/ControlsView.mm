#import "ControlsView.h"

@implementation ControlsView {
    rage::TouchInput _input;
    CAShapeLayer* _base;
    CAShapeLayer* _knob;
}

- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        self.multipleTouchEnabled = YES;
        self.isAccessibilityElement = NO;
        _base = [self circle:_input.stickRadius fill:0.10 stroke:0.35];
        _knob = [self circle:26 fill:0.45 stroke:0.7];
        [self refresh];
    }
    return self;
}

- (CAShapeLayer*)circle:(CGFloat)r fill:(CGFloat)fill stroke:(CGFloat)stroke {
    CAShapeLayer* l = [CAShapeLayer layer];
    l.path = [UIBezierPath bezierPathWithOvalInRect:CGRectMake(-r, -r, 2 * r, 2 * r)].CGPath;
    l.fillColor = [UIColor colorWithWhite:1 alpha:fill].CGColor;
    l.strokeColor = [UIColor colorWithWhite:1 alpha:stroke].CGColor;
    l.lineWidth = 1.5;
    [self.layer addSublayer:l];
    return l;
}

- (rage::TouchInput&)input {
    return _input;
}

- (void)setStickHidden:(BOOL)hidden {
    _stickHidden = hidden;
    [self refresh];
}

- (void)layoutSubviews {
    [super layoutSubviews];
    _input.setViewSize(self.bounds.size.width, self.bounds.size.height);
    [self refresh];
}

// While no finger is down, a faint stick shows where to put the thumb.
- (void)refresh {
    BOOL active = _input.stickActive();
    UIEdgeInsets safe = self.safeAreaInsets;
    CGFloat r = _input.stickRadius;
    CGPoint rest = CGPointMake(safe.left + r + 28, self.bounds.size.height - safe.bottom - r - 28);
    rage::Vec2 o = _input.stickOrigin(), k = _input.stickKnob();
    [CATransaction begin];
    CATransaction.disableActions = YES;
    _base.position = active ? CGPointMake(o.x, o.y) : rest;
    _knob.position = active ? CGPointMake(k.x, k.y) : rest;
    _base.opacity = _knob.opacity = active ? 1 : (_stickHidden ? 0 : 0.45);
    [CATransaction commit];
}

static uintptr_t touchId(UITouch* t) { return reinterpret_cast<uintptr_t>((__bridge void*)t); }

- (rage::Vec2)point:(UITouch*)t {
    CGPoint p = [t locationInView:self];
    return {float(p.x), float(p.y)};
}

- (void)touchesBegan:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    if (_onTouch) _onTouch();
    for (UITouch* t in touches) _input.began(touchId(t), [self point:t]);
    [self refresh];
}
- (void)touchesMoved:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    for (UITouch* t in touches) _input.moved(touchId(t), [self point:t]);
    [self refresh];
}
- (void)touchesEnded:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    for (UITouch* t in touches) _input.ended(touchId(t));
    [self refresh];
}
- (void)touchesCancelled:(NSSet<UITouch*>*)touches withEvent:(UIEvent*)event {
    [self touchesEnded:touches withEvent:event];
}

@end
