#import "GameHudView.h"

#include <algorithm>
#include <cmath>

using rage::game::HudState;

static NSString* text(const std::string& s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"";
}

@implementation GameHudView {
    UIView* _fade;
    CAShapeLayer* _cross;
    CAShapeLayer* _hit;
    CAShapeLayer* _hurt;
    CALayer* _healthBack;
    CALayer* _healthBar;
    UILabel* _health;
    UILabel* _ammo;
    UILabel* _objective;
    UILabel* _prompt;
    UILabel* _title;
    UILabel* _message;
    CGFloat _shownGap;
}

- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        self.userInteractionEnabled = NO;
        _fade = [[UIView alloc] initWithFrame:self.bounds];
        _fade.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        _fade.backgroundColor = UIColor.blackColor;
        _fade.alpha = 0;
        [self addSubview:_fade];
        _hurt = [self line:6 color:[UIColor colorWithRed:0.85 green:0.1 blue:0.05 alpha:1]];
        _cross = [self line:2 color:[UIColor colorWithWhite:1 alpha:0.85]];
        _hit = [self line:2.5 color:UIColor.whiteColor];
        _healthBack = [CALayer layer];
        _healthBack.backgroundColor = [UIColor colorWithWhite:0 alpha:0.45].CGColor;
        _healthBar = [CALayer layer];
        for (CALayer* l in @[ _healthBack, _healthBar ]) {
            l.cornerRadius = 3;
            [self.layer addSublayer:l];
        }
        _health = [self label:15 weight:UIFontWeightBold name:@"health"];
        _ammo = [self label:26 weight:UIFontWeightBold name:@"ammo"];
        _objective = [self label:14 weight:UIFontWeightSemibold name:@"objective"];
        _objective.numberOfLines = 2;
        _prompt = [self label:15 weight:UIFontWeightSemibold name:@"prompt"];
        _title = [self label:26 weight:UIFontWeightHeavy name:@"title"];
        _message = [self label:15 weight:UIFontWeightMedium name:@"message"];
        _message.numberOfLines = 4;
        _ammo.textAlignment = NSTextAlignmentRight;
        for (UILabel* l in @[ _objective, _prompt, _title, _message ]) l.textAlignment = NSTextAlignmentCenter;
    }
    return self;
}

- (UILabel*)label:(CGFloat)size weight:(UIFontWeight)weight name:(NSString*)name {
    UILabel* l = [UILabel new];
    l.font = [UIFont monospacedDigitSystemFontOfSize:size weight:weight];
    l.textColor = UIColor.whiteColor;
    l.shadowColor = [UIColor colorWithWhite:0 alpha:0.85];
    l.shadowOffset = CGSizeMake(0, 1);
    l.accessibilityIdentifier = name;
    [self addSubview:l];
    return l;
}

- (CAShapeLayer*)line:(CGFloat)width color:(UIColor*)color {
    CAShapeLayer* l = [CAShapeLayer layer];
    l.strokeColor = color.CGColor;
    l.fillColor = nil;
    l.lineWidth = width;
    l.lineCap = kCALineCapRound;
    [self.layer addSublayer:l];
    return l;
}

- (void)layoutSubviews {
    [super layoutSubviews];
    const CGRect b = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
    const CGFloat middle = CGRectGetMidX(self.bounds), bottom = CGRectGetMaxY(b) - 14;
    _health.frame = CGRectMake(middle - 100, bottom - 34, 80, 20);
    _healthBack.frame = CGRectMake(middle - 100, bottom - 10, 120, 6);
    _ammo.frame = CGRectMake(middle, bottom - 38, 110, 32);
    _objective.frame = CGRectMake(middle - 190, CGRectGetMinY(b) + 10, 380, 40);
    _title.frame = CGRectMake(middle - 280, CGRectGetHeight(self.bounds) * 0.2, 560, 34);
    _message.frame = CGRectMake(middle - 200, CGRectGetMaxY(_title.frame) + 4, 400, 76);
    _prompt.frame = CGRectMake(middle - 160, CGRectGetHeight(self.bounds) * 0.62, 320, 22);
    for (CAShapeLayer* l in @[ _cross, _hit, _hurt ]) l.position = CGPointMake(middle, CGRectGetMidY(self.bounds));
    _shownGap = -1;
    CGMutablePathRef x = CGPathCreateMutable();
    for (int i = 0; i < 4; ++i) {
        const CGFloat sx = i & 1 ? 1 : -1, sy = i & 2 ? 1 : -1;
        CGPathMoveToPoint(x, nullptr, 7 * sx, 7 * sy);
        CGPathAddLineToPoint(x, nullptr, 14 * sx, 14 * sy);
    }
    _hit.path = x;
    CGPathRelease(x);
    _hurt.path = [UIBezierPath bezierPathWithArcCenter:CGPointZero radius:92 startAngle:-M_PI_2 - 0.4 endAngle:-M_PI_2 + 0.4 clockwise:YES].CGPath;
}

static void put(UILabel* label, NSString* s) {
    if (![label.text isEqualToString:s]) label.text = s;
}

- (void)show:(const HudState&)hud fovY:(float)fovY {
    [CATransaction begin];
    CATransaction.disableActions = YES;
    _fade.alpha = hud.fade;
    // The crosshair is as wide as the shots go. Down the sights there is none.
    const CGFloat perRadian = self.bounds.size.height / (2 * std::tan(fovY / 2));
    const CGFloat gap = std::round(std::min<CGFloat>(60, 3 + hud.spread * perRadian) * 2) / 2;
    if (gap != _shownGap) {
        _shownGap = gap;
        CGMutablePathRef p = CGPathCreateMutable();
        for (int i = 0; i < 4; ++i) {
            const CGFloat x = i == 0 ? 1 : i == 1 ? -1 : 0, y = i == 2 ? 1 : i == 3 ? -1 : 0;
            CGPathMoveToPoint(p, nullptr, x * gap, y * gap);
            CGPathAddLineToPoint(p, nullptr, x * (gap + 8), y * (gap + 8));
        }
        _cross.path = p;
        CGPathRelease(p);
    }
    const bool out = hud.dead || hud.fade > 0.5f;
    _cross.opacity = out ? 0 : 1 - hud.aim;
    _hit.opacity = out ? 0 : hud.hitMark;
    _hit.strokeColor = (hud.killMark ? UIColor.systemRedColor : UIColor.whiteColor).CGColor;
    _hurt.opacity = hud.hurt;
    _hurt.affineTransform = CGAffineTransformMakeRotation(-hud.hurtYaw);
    const CGFloat part = hud.maxHealth > 0 ? rage::clampf(hud.health / hud.maxHealth, 0, 1) : 0;
    const CGRect back = _healthBack.frame;
    _healthBar.frame = CGRectMake(back.origin.x, back.origin.y, back.size.width * part, back.size.height);
    _healthBar.backgroundColor = (part > 0.35 ? [UIColor colorWithRed:0.95 green:0.6 blue:0.25 alpha:1] : UIColor.systemRedColor).CGColor;
    [CATransaction commit];

    put(_health, [NSString stringWithFormat:@"%d", int(std::ceil(hud.health))]);
    put(_ammo, hud.reloading ? [NSString stringWithFormat:@"- / %d", hud.reserve] : [NSString stringWithFormat:@"%d / %d", hud.clip, hud.reserve]);
    _ammo.textColor = hud.clip == 0 && !hud.reloading ? UIColor.systemRedColor : UIColor.whiteColor;
    put(_objective, text(hud.objective));
    put(_prompt, text(hud.prompt));
    put(_title, hud.dead ? @"You died" : text(hud.title));
    put(_message, hud.dead ? @"" : text(hud.text));
}

@end
