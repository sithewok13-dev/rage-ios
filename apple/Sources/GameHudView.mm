#import "GameHudView.h"

#include "engine/game/app/sentences.h"
#include "engine/game/app/units.h"

#include <algorithm>
#include <cmath>

using rage::game::HudState;

static NSString* text(const std::string& s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"";
}

// Over sand and clouds white letters need something dark round them. It is shaped like the letters, so it hides little of
// the game, and it is made only when they change, and once for each text.
@interface HudText : UILabel
- (void)takeHalo;
- (void)updateHalo;
@end

constexpr CGFloat kHaloScale = 1.5;  // pixels a point: it is soft

@implementation HudText {
    CALayer* _halo;
    NSString* _haloText;
    UIFont* _haloFont;
    CGSize _haloSize;
}

- (void)takeHalo {
    self.shadowColor = nil;
    _halo = [CALayer layer];
    [self.superview.layer insertSublayer:_halo below:self.layer];
}

// Empties itself as well when memory is short.
+ (NSCache<NSString*, UIImage*>*)halos {
    static NSCache<NSString*, UIImage*>* all;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        all = [NSCache new];
        all.countLimit = 200, all.totalCostLimit = 4 << 20;
        [NSNotificationCenter.defaultCenter addObserverForName:UIApplicationDidReceiveMemoryWarningNotification object:nil queue:nil usingBlock:^(NSNotification*) { [all removeAllObjects]; }];
    });
    return all;
}

- (void)updateHalo {
    if (!_halo) return;
    constexpr CGFloat kReach = 5;
    const CGRect f = self.frame, all = CGRectInset(f, -kReach, -kReach);
    [CATransaction begin];
    CATransaction.disableActions = YES;
    if (!CGRectEqualToRect(_halo.frame, all)) _halo.frame = all;
    if (![(self.text ?: @"") isEqualToString:_haloText] || ![self.font isEqual:_haloFont] || !CGSizeEqualToSize(f.size, _haloSize)) {
        _haloText = [self.text copy] ?: @"", _haloFont = self.font, _haloSize = f.size;
        _halo.contents = _haloText.length && f.size.width > 0 && f.size.height > 0 ? (__bridge id)[self haloOf:all.size reach:kReach].CGImage : nil;
    }
    [CATransaction commit];
}

- (UIImage*)haloOf:(CGSize)size reach:(CGFloat)reach {
    NSString* shape = _haloText;
    // A clock runs in tenths. All digits are as wide as an 8, and the edge of that does for them. In large ones it would show.
    if (self.font.pointSize < 22) shape = [shape stringByReplacingOccurrencesOfString:@"[0-9]" withString:@"8" options:NSRegularExpressionSearch range:NSMakeRange(0, shape.length)];
    // Each label has its own weight and place for the lines.
    NSString* const key = [NSString stringWithFormat:@"%@ %g %g %g %@", self.accessibilityIdentifier, double(self.font.pointSize), double(size.width), double(size.height), shape];
    NSCache<NSString*, UIImage*>* const made = [HudText halos];
    if (UIImage* const image = [made objectForKey:key]) return image;
    UIImage* const image = [self haloOf:size reach:reach shape:shape];
    [made setObject:image forKey:key cost:NSUInteger(size.width * size.height * kHaloScale * kHaloScale * 4)];
    return image;
}

- (UIImage*)haloOf:(CGSize)size reach:(CGFloat)reach shape:(NSString*)shape {
    UIGraphicsImageRendererFormat* const format = [UIGraphicsImageRendererFormat preferredFormat];
    format.scale = kHaloScale, format.opaque = NO, format.preferredRange = UIGraphicsImageRendererFormatRangeStandard;
    UIGraphicsImageRenderer* const renderer = [[UIGraphicsImageRenderer alloc] initWithSize:size format:format];
    // As this one would draw it.
    UILabel* const pen = [[UILabel alloc] initWithFrame:self.bounds];
    pen.font = self.font, pen.textColor = UIColor.whiteColor, pen.textAlignment = self.textAlignment, pen.numberOfLines = self.numberOfLines;
    pen.adjustsFontSizeToFitWidth = self.adjustsFontSizeToFitWidth, pen.minimumScaleFactor = self.minimumScaleFactor;
    pen.text = shape;
    UIImage* const letters = [renderer imageWithActions:^(UIGraphicsImageRendererContext* c) {
        CGContextTranslateCTM(c.CGContext, reach, reach);
        [pen drawTextInRect:pen.bounds];
    }];
    return [renderer imageWithActions:^(UIGraphicsImageRendererContext*) {
        [letters drawAtPoint:CGPointZero];
        // The letters all round themselves, fainter farther out.
        static const struct { CGFloat radius; int count; CGFloat strength; } kRings[] = {{1.2, 8, 0.35}, {2.4, 8, 0.25}, {3.8, 12, 0.12}};
        for (const auto& ring : kRings)
            for (int i = 0; i < ring.count; ++i) {
                const CGFloat turn = 2 * M_PI * i / ring.count;
                [letters drawAtPoint:CGPointMake(ring.radius * std::cos(turn), ring.radius * std::sin(turn)) blendMode:kCGBlendModeNormal alpha:ring.strength];
            }
        [UIColor.blackColor setFill];
        UIRectFillUsingBlendMode(CGRectMake(0, 0, size.width, size.height), kCGBlendModeSourceIn);
    }];
}

@end

@implementation GameHudView {
    CAShapeLayer* _tube;   // what a scope leaves dark, and its lines
    CAShapeLayer* _lines;
    CAShapeLayer* _gauge;  // round the crosshair: a charge, or the heat of a mounted gun
    CAShapeLayer* _lock;
    UILabel* _rivals[4];  // the numbers over the vehicles that are after him
    UIView* _fade;
    CAShapeLayer* _cross;
    CAShapeLayer* _hit;
    CAShapeLayer* _hurt;
    UIView* _hint;
    UILabel *_hintTitle, *_hintText;
    std::string _saidHint;
    CGSize _hintFor;
    BOOL _crowded;  // a hint while somebody speaks, on a phone: there is no room for both in large letters
    CALayer* _healthBack;
    CALayer* _healthBar;
    UILabel* _health;
    UILabel* _ammo;
    UILabel* _objective;
    UILabel* _prompt;
    UILabel* _title;
    UILabel* _message;
    UILabel* _gear;
    std::string _told;  // the message in full, and what it was fitted to
    CGFloat _toldWidth, _toldLine;
    CGFloat _from, _to;
    BOOL _touched;  // there are buttons on the glass
    rage::app::TouchLayout _buttons;
    rage::app::TouchShown _shownButtons;
    UILabel* _speech;
    NSArray<HudText*>* _overGame;  // the texts with nothing behind them but the game
    UILabel* _distance;
    CAShapeLayer* _arrow;
    CAShapeLayer* _rise[2];  // the ways for the thumbs
    CAShapeLayer* _riseTime;
    CAShapeLayer* _riseRoom;    // the charge, and below it all that it can become
    CAShapeLayer* _riseCharge;
    CAShapeLayer* _riseMark;
    CAShapeLayer* _riseLight;
    UIView* _offer;
    UILabel* _offerTitle;
    UILabel* _offerText;
    CGFloat _offerMost;  // how high it may be
    CGFloat _shownGap;
}

- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        self.userInteractionEnabled = NO;
        _fade = [[UIView alloc] initWithFrame:self.bounds];
        _fade.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        _fade.backgroundColor = UIColor.blackColor;
        _fade.alpha = 0;
        _tube = [self line:0 color:UIColor.clearColor];
        _tube.fillColor = UIColor.blackColor.CGColor;
        _tube.fillRule = kCAFillRuleEvenOdd;
        _lines = [self line:1 color:[UIColor colorWithWhite:0 alpha:0.9]];
        _tube.opacity = _lines.opacity = 0;
        [self addSubview:_fade];
        _textScale = 1;
        _hurt = [self line:6 color:[UIColor colorWithRed:0.85 green:0.1 blue:0.05 alpha:1]];
        _cross = [self line:2 color:[UIColor colorWithWhite:1 alpha:0.85]];
        _hit = [self line:2.5 color:UIColor.whiteColor];
        _gauge = [self line:3 color:UIColor.whiteColor];
        _lock = [self line:2 color:UIColor.whiteColor];
        _gauge.opacity = _lock.opacity = 0;
        for (UILabel* __strong& l : _rivals) {
            l = [[UILabel alloc] initWithFrame:CGRectMake(0, 0, 22, 22)];
            l.font = [UIFont boldSystemFontOfSize:14];
            l.textAlignment = NSTextAlignmentCenter;
            l.textColor = UIColor.whiteColor;
            l.backgroundColor = [UIColor colorWithRed:0.75 green:0.1 blue:0.08 alpha:0.85];
            l.layer.cornerRadius = 5, l.layer.masksToBounds = YES;
            l.isAccessibilityElement = NO;
            l.hidden = YES;
            [self addSubview:l];
        }
        _healthBack = [CALayer layer];
        _healthBack.backgroundColor = [UIColor colorWithWhite:0 alpha:0.45].CGColor;
        _healthBar = [CALayer layer];
        for (CALayer* l in @[ _healthBack, _healthBar ]) {
            l.cornerRadius = 3;
            [self.layer addSublayer:l];
        }
        _health = [self label:15 weight:UIFontWeightBold name:@"health"];
        _ammo = [self label:26 weight:UIFontWeightBold name:@"ammo"];
        _ammo.adjustsFontSizeToFitWidth = YES;
        _ammo.minimumScaleFactor = 0.5;
        _objective = [self label:14 weight:UIFontWeightSemibold name:@"objective"];
        _objective.numberOfLines = 2;
        _prompt = [self label:15 weight:UIFontWeightSemibold name:@"prompt"];
        _prompt.numberOfLines = 2;
        _prompt.adjustsFontSizeToFitWidth = YES;
        _prompt.minimumScaleFactor = 0.7;
        _title = [self label:26 weight:UIFontWeightHeavy name:@"title"];
        _message = [self label:15 weight:UIFontWeightMedium name:@"message"];
        _message.numberOfLines = 4;
        _ammo.textAlignment = NSTextAlignmentRight;
        _gear = [self label:12 weight:UIFontWeightSemibold name:@"gear"];
        _gear.numberOfLines = 3;
        _speech = [self label:15 weight:UIFontWeightMedium name:@"speech"];
        _hint = [UIView new];
        _hint.backgroundColor = [UIColor colorWithWhite:0 alpha:0.6];
        _hint.layer.cornerRadius = 8;
        _hint.hidden = YES;
        [self addSubview:_hint];
        _hintTitle = [self label:15 weight:UIFontWeightBold name:@"hint title"];
        _hintText = [self label:14 weight:UIFontWeightMedium name:@"hint"];
        _hintText.numberOfLines = 0;
        [_hint addSubview:_hintTitle], [_hint addSubview:_hintText];
        _speech.numberOfLines = 3;
        _distance = [self label:12 weight:UIFontWeightSemibold name:@"distance"];
        _arrow = [self line:1 color:[UIColor colorWithWhite:0 alpha:0.6]];
        _arrow.fillColor = [UIColor colorWithRed:0.95 green:0.6 blue:0.25 alpha:1].CGColor;
        UIBezierPath* arrow = [UIBezierPath bezierPath];
        [arrow moveToPoint:CGPointMake(0, -9)];
        [arrow addLineToPoint:CGPointMake(7, 7)];
        [arrow addLineToPoint:CGPointMake(0, 3)];
        [arrow addLineToPoint:CGPointMake(-7, 7)];
        [arrow closePath];
        _arrow.path = arrow.CGPath;
        for (int i = 0; i < 2; ++i) {
            _rise[i] = [self line:5 color:UIColor.whiteColor];
            _rise[i].opacity = 0;
            _rise[i].path = riseArrow();
        }
        _riseTime = [self line:6 color:UIColor.whiteColor];
        _riseTime.opacity = 0;
        UIColor* const charge = [UIColor colorWithRed:0.4 green:0.8 blue:1 alpha:1];
        _riseRoom = [self line:14 color:[UIColor colorWithWhite:1 alpha:0.25]];
        _riseCharge = [self line:14 color:charge];
        _riseMark = [self line:5 color:UIColor.whiteColor];
        _riseMark.path = [UIBezierPath bezierPathWithArcCenter:CGPointZero radius:21 startAngle:0 endAngle:2 * M_PI clockwise:YES].CGPath;
        _riseLight = [self line:0 color:charge];
        _riseLight.path = [UIBezierPath bezierPathWithArcCenter:CGPointZero radius:12 startAngle:0 endAngle:2 * M_PI clockwise:YES].CGPath;
        _riseLight.fillColor = charge.CGColor;
        for (CAShapeLayer* l in @[ _riseRoom, _riseCharge, _riseMark, _riseLight ]) l.opacity = 0;
        _offer = [UIView new];
        _offer.backgroundColor = [UIColor colorWithWhite:0.05 alpha:0.8];
        _offer.layer.cornerRadius = 14;
        _offer.hidden = YES;
        [self addSubview:_offer];
        _offerTitle = [self label:19 weight:UIFontWeightBold name:@"offer"];
        _offerText = [self label:15 weight:UIFontWeightRegular name:@"offer-text"];
        for (UILabel* l in @[ _offerTitle, _offerText ]) {
            l.numberOfLines = 0;
            l.adjustsFontSizeToFitWidth = YES;
            l.minimumScaleFactor = 0.6;
            [_offer addSubview:l];
        }
        for (UILabel* l in @[ _objective, _prompt, _title, _message, _gear, _speech, _distance ]) l.textAlignment = NSTextAlignmentCenter;
        _overGame = @[ (HudText*)_health, (HudText*)_ammo, (HudText*)_objective, (HudText*)_prompt, (HudText*)_title, (HudText*)_message, (HudText*)_gear, (HudText*)_speech, (HudText*)_distance ];
        for (HudText* l in _overGame) [l takeHalo];
    }
    return self;
}

- (UILabel*)label:(CGFloat)size weight:(UIFontWeight)weight name:(NSString*)name {
    UILabel* l = [HudText new];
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

// What a new player should know, under the top on the side of the stick, where no thumb is. A message needs the room for itself.
- (void)showHint:(const HudState&)hud {
    const std::string said = _usingPad ? rage::app::padWords(hud.hintPad, _padKind) : hud.hintTouch;
    _hint.hidden = said.empty() || hud.offer || hud.film || hud.dead || !hud.title.empty() || !hud.text.empty();
    if (_hint.hidden || (said == _saidHint && CGSizeEqualToSize(_hintFor, self.bounds.size))) return;
    _saidHint = said, _hintFor = self.bounds.size;
    _hintTitle.text = text(hud.hintTitle);
    _hintText.text = text(said);
    const CGRect b = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
    const CGFloat scale = [self hintScale], width = std::min<CGFloat>(300 * scale, CGRectGetWidth(b) * (scale > 1 ? 0.42 : 0.36)), head = std::ceil(20 * scale), top = hud.hintTitle.empty() ? 8 : 10 + head;
    const CGFloat high = std::ceil([_hintText sizeThatFits:CGSizeMake(width - 24, CGFLOAT_MAX)].height);
    _hintTitle.frame = CGRectMake(12, 8, width - 24, head);
    _hintText.frame = CGRectMake(12, top, width - 24, high);
    _hint.frame = CGRectMake(_leftHanded ? CGRectGetMaxX(b) - 14 - width : CGRectGetMinX(b) + 14, CGRectGetMinY(b) + 58, width, top + high + 9);
    // Heard as well by who has the screen read out.
    UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, _hintText.text);
}

- (CGFloat)hintScale {
    return _crowded ? std::min<CGFloat>(_textScale, 1.13) : _textScale;
}

- (void)setTextScale:(CGFloat)scale {
    if (scale == _textScale) return;
    _textScale = scale;
    [self sizeText];
}

- (void)sizeText {
    for (UILabel* l in @[ _message, _speech, _prompt, _hintTitle, _hintText ])
        l.font = [l.font fontWithSize:std::round((l == _hintText ? 14 : 15) * (l == _message && [self isLow] ? std::min<CGFloat>(_textScale, 1.13) : l == _message || l == _prompt ? _textScale : [self hintScale]))];  // under a long message the buttons begin
    _hintFor = CGSizeZero;
    [self setNeedsLayout];
}

- (void)setLeftHanded:(BOOL)on {
    if (on == _leftHanded) return;
    _leftHanded = on;
    _hintFor = CGSizeZero;
}

- (void)keepClearOf:(const rage::app::TouchLayout*)buttons {
    _touched = buttons && buttons->area.width > 0;
    if (_touched) _buttons = *buttons;
    const CGFloat from = _touched ? _buttons.textFrom : 0, to = _touched ? _buttons.textTo : 0;
    if (from == _from && to == _to) return;
    _from = from, _to = to;
    [self setNeedsLayout];
}

// As many lines as it takes, from the ammunition upwards.
- (void)fitGear {
    CGRect f = _gear.frame;
    const CGFloat bottom = CGRectGetMaxY(f), high = std::ceil([_gear sizeThatFits:CGSizeMake(f.size.width, CGFLOAT_MAX)].height);
    if (high == f.size.height) return;
    f.origin.y = bottom - high, f.size.height = high;
    _gear.frame = f;
}

// As high as its text needs, as far as there is room.
- (void)fitOffer {
    const CGFloat width = _offer.bounds.size.width - 36;
    if (width <= 0) return;
    const CGFloat text = std::min(_offerMost - 56, std::ceil([_offerText sizeThatFits:CGSizeMake(width, CGFLOAT_MAX)].height));
    const CGRect inside = CGRectMake(18, 42, width, text);
    CGRect around = _offer.frame;
    around.size.height = 42 + text + 14;
    if (!CGRectEqualToRect(inside, _offerText.frame)) _offerText.frame = inside;
    if (!CGRectEqualToRect(around, _offer.frame)) _offer.frame = around;
}

- (void)layoutSubviews {
    [super layoutSubviews];
    const CGRect b = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
    const CGFloat middle = CGRectGetMidX(self.bounds), bottom = CGRectGetMaxY(b) - 14;
    // In the middle, or as near to it as the buttons allow.
    const CGFloat gear = _to > _from ? std::min<CGFloat>(320, _to - _from) : 320;
    const CGFloat low = _to > _from ? std::min(std::max(middle, _from + gear / 2), _to - gear / 2) : middle;
    const rage::app::LowerPlaces p = rage::app::lowerPlaces(float(_from), float(_to), float(low));
    _health.frame = CGRectMake(p.bar.x, bottom - 34, std::min(80.0f, p.bar.width), 20);
    _healthBack.frame = CGRectMake(p.bar.x, bottom - 10, p.bar.width, 6);
    _ammo.frame = CGRectMake(p.ammo.x, bottom - 38, p.ammo.width, 32);
    _objective.frame = CGRectMake(middle - 190, CGRectGetMinY(b) + 10, 380, 40);
    // A phone has no room for it under the way: it is in its place.
    _title.frame = CGRectMake(middle - 280, [self isLow] ? CGRectGetMinY(b) + 50 : CGRectGetHeight(self.bounds) * 0.2, 560, 34);
    [self fitMessage];
    _gear.frame = CGRectMake(low - gear / 2, bottom - 74, gear, 32);
    [self fitGear];
    [self placePrompt];
    _arrow.position = CGPointMake(middle, CGRectGetMinY(b) + 62);
    _distance.frame = CGRectMake(middle - 120, CGRectGetMinY(b) + 71, 240, 15);
    // The buttons for the answer are below it, to the right.
    const CGFloat width = std::min<CGFloat>(480, b.size.width - 40), top = CGRectGetMinY(b) + 58;
    _offerMost = std::max<CGFloat>(120, bottom - 112 - top);
    _offer.frame = CGRectMake(middle - width / 2, top, width, _offer.bounds.size.height);
    _offerTitle.frame = CGRectMake(18, 10, width - 36, 28);
    [self fitOffer];
    for (CAShapeLayer* l in @[ _cross, _hit, _hurt, _tube, _lines, _gauge ]) l.position = CGPointMake(middle, CGRectGetMidY(self.bounds));
    _shownGap = -1;
    CGMutablePathRef x = CGPathCreateMutable();
    for (int i = 0; i < 4; ++i) {
        const CGFloat sx = i & 1 ? 1 : -1, sy = i & 2 ? 1 : -1;
        CGPathMoveToPoint(x, nullptr, 7 * sx, 7 * sy);
        CGPathAddLineToPoint(x, nullptr, 14 * sx, 14 * sy);
    }
    _hit.path = x;
    CGPathRelease(x);
    [self layoutScope];
    _hurt.path = [UIBezierPath bezierPathWithArcCenter:CGPointZero radius:92 startAngle:-M_PI_2 - 0.4 endAngle:-M_PI_2 + 0.4 clockwise:YES].CGPath;
}

- (BOOL)isLow {
    return self.bounds.size.height < 500;
}

static void put(UILabel* label, NSString* s) {
    if (![label.text isEqualToString:s]) label.text = s;
}

// At `f`, or as near to it as the buttons that are there allow, and as high as its lines, up to `most`. `up`: from the
// lower edge of `f` upwards.
- (void)place:(UILabel*)label at:(CGRect)f most:(CGFloat)most up:(BOOL)up {
    f = [self placeOf:label at:f most:most up:up];
    if (!CGRectEqualToRect(f, label.frame)) label.frame = f;
}

- (CGRect)placeOf:(UILabel*)label at:(CGRect)f most:(CGFloat)most up:(BOOL)up {
    const CGFloat x = f.origin.x, width = f.size.width, bottom = CGRectGetMaxY(f);
    f.size.height = 0;
    // Narrower it is higher, and then there may be more in its way.
    for (int i = 0; i < 3 && label.text.length; ++i) {
        const CGFloat high = std::min(most, std::ceil([label sizeThatFits:CGSizeMake(f.size.width, CGFLOAT_MAX)].height));
        if (high <= f.size.height) break;
        f.size.height = high;
        if (up) f.origin.y = bottom - high;
        if (!_touched) break;
        const rage::app::TextPlace p = rage::app::besideButtons(_buttons, _shownButtons, {float(x), float(width)}, float(f.origin.y), float(CGRectGetMaxY(f)));
        f.origin.x = p.x, f.size.width = p.width;
    }
    return f;
}

- (void)fitMessage {
    const CGFloat wide = std::min<CGFloat>(400, self.bounds.size.width * 0.5);
    [self place:_message at:CGRectMake(CGRectGetMidX(self.bounds) - wide / 2, CGRectGetMaxY(_title.frame) + 2, wide, 0) most:76 * _textScale up:NO];
}

// What a new job is about may be longer than there is room for. All of it stands in the menu.
- (void)tell:(const std::string&)said ofJob:(BOOL)job {
    const CGFloat wide = std::min<CGFloat>(400, self.bounds.size.width * 0.5), line = _message.font.lineHeight, most = std::min<CGFloat>(76 * _textScale, std::ceil(4 * line));
    CGFloat width = wide;
    if (_touched && !said.empty()) {
        const CGFloat top = CGRectGetMaxY(_title.frame) + 2;
        width = rage::app::besideButtons(_buttons, _shownButtons, {float(CGRectGetMidX(self.bounds) - wide / 2), float(wide)}, float(top), float(top + most)).width;
    }
    if (said == _told && width == _toldWidth && line == _toldLine) return;
    _told = said, _toldWidth = width, _toldLine = line;
    if (said.empty()) return put(_message, @"");
    UILabel* const all = [UILabel new];
    all.font = _message.font, all.numberOfLines = 0;
    const auto fits = [&](const std::string& s) {
        all.text = text(s);
        return std::ceil([all sizeThatFits:CGSizeMake(width, CGFLOAT_MAX)].height) <= most;
    };
    put(_message, text(rage::app::wholeSentences(said, job ? "More in the menu, under “Jobs”." : "", fits)));
}

// Only as wide as it is, for there are buttons on both sides of it. Lower than usual if what is said above it reaches down
// to there, but not into the gear.
- (void)placePrompt {
    const CGFloat line = std::ceil(22 * _textScale), wide = std::min<CGFloat>(320, std::ceil([_prompt sizeThatFits:CGSizeMake(320, CGFLOAT_MAX)].width) + 2);
    const CGRect usual = CGRectMake(CGRectGetMidX(self.bounds) - wide / 2, CGRectGetHeight(self.bounds) * 0.62, wide, line);
    CGRect f = [self placeOf:_prompt at:usual most:2 * line up:YES];
    const CGFloat above = _speech.text.length ? CGRectGetMaxY(_speech.frame) : _message.text.length ? CGRectGetMaxY(_message.frame) : 0;
    const CGFloat down = std::min(above + 8 - CGRectGetMinY(f), CGRectGetMinY(_gear.frame) - 4 - CGRectGetMaxY(f));
    if (_prompt.text.length && above > 0 && down > 0) f = [self placeOf:_prompt at:CGRectOffset(usual, 0, down) most:2 * line up:YES];
    if (!CGRectEqualToRect(f, _prompt.frame)) _prompt.frame = f;
}

- (void)layoutScope {
    const CGFloat w = self.bounds.size.width, h = self.bounds.size.height, r = std::round(h * 0.46);
    UIBezierPath* tube = [UIBezierPath bezierPathWithRect:CGRectMake(-w / 2 - 2, -h / 2 - 2, w + 4, h + 4)];
    [tube appendPath:[UIBezierPath bezierPathWithArcCenter:CGPointZero radius:r startAngle:0 endAngle:2 * M_PI clockwise:YES]];
    _tube.path = tube.CGPath;
    UIBezierPath* lines = [UIBezierPath bezierPath];
    for (int i = 0; i < 4; ++i) {
        const CGFloat x = i == 0 ? 1 : i == 1 ? -1 : 0, y = i == 2 ? 1 : i == 3 ? -1 : 0;
        [lines moveToPoint:CGPointMake(x * 5, y * 5)];
        [lines addLineToPoint:CGPointMake(x * r, y * r)];
        for (int k = 1; k < 5; ++k) {
            const CGFloat at = r * 0.18 * k, s = 4;
            [lines moveToPoint:CGPointMake(x * at - y * s, y * at - x * s)];
            [lines addLineToPoint:CGPointMake(x * at + y * s, y * at + x * s)];
        }
    }
    _lines.path = lines.CGPath;
    _gauge.path = [UIBezierPath bezierPathWithArcCenter:CGPointZero radius:30 startAngle:-M_PI_2 endAngle:1.5 * M_PI clockwise:YES].CGPath;
    UIBezierPath* corners = [UIBezierPath bezierPath];
    for (int i = 0; i < 4; ++i) {
        const CGFloat x = i & 1 ? 1 : -1, y = i & 2 ? 1 : -1;
        [corners moveToPoint:CGPointMake(x * 22, y * 12)];
        [corners addLineToPoint:CGPointMake(x * 22, y * 22)];
        [corners addLineToPoint:CGPointMake(x * 12, y * 22)];
    }
    _lock.path = corners.CGPath;
}

// An arrow for a thumb, pointing up.
static CGPathRef riseArrow() {
    static const CGPathRef arrow = [] {
        UIBezierPath* p = [UIBezierPath bezierPath];
        [p moveToPoint:CGPointMake(0, 52)];
        [p addLineToPoint:CGPointMake(0, -48)];
        [p moveToPoint:CGPointMake(-36, -14)];
        [p addLineToPoint:CGPointMake(0, -52)];
        [p addLineToPoint:CGPointMake(36, -14)];
        return CGPathRetain(p.CGPath);
    }();
    return arrow;
}

- (void)showRise:(const HudState&)hud {
    const HudState::Rise& r = hud.rise;
    const CGFloat w = self.bounds.size.width, y = self.bounds.size.height * 0.6;
    UIColor* const good = [UIColor colorWithRed:0.4 green:0.8 blue:1 alpha:1];
    for (int i = 0; i < 2; ++i) {
        const bool done = i ? r.rightDone : r.leftDone, wrong = i ? r.rightWrong : r.leftWrong;
        const int way = i ? r.right : r.left;
        _rise[i].opacity = r.on && r.arrows ? 1 : 0;
        if (!r.on) continue;
        _rise[i].lineWidth = wrong ? 18 : 11;
        _rise[i].position = CGPointMake(w * (i ? 0.8 : 0.2), y);
        _rise[i].affineTransform = CGAffineTransformMakeRotation(M_PI_2 * (way - 1));
        _rise[i].strokeColor = (wrong ? UIColor.systemRedColor : done ? good : UIColor.whiteColor).CGColor;
    }
    const bool both = r.on && (r.arrows || r.aiming);
    _riseTime.opacity = both ? 0.9 : 0;
    _riseRoom.opacity = _riseCharge.opacity = both ? 1 : 0;
    _riseMark.opacity = _riseLight.opacity = r.on && r.aiming ? 1 : 0;
    if (!r.on) return;
    // What is left of the time, or the way of the light; the charge below it.
    const CGFloat half = r.aiming ? std::min(260.0, w * 0.35) : 90, x = w / 2 - half;
    const auto line = [](CGFloat from, CGFloat to, CGFloat at) {
        UIBezierPath* p = [UIBezierPath bezierPath];
        [p moveToPoint:CGPointMake(from, at)];
        [p addLineToPoint:CGPointMake(to, at)];
        return p.CGPath;
    };
    _riseTime.path = line(x, x + std::max(1.0, 2 * half * (r.aiming ? 1 : r.time)), y);
    _riseTime.strokeColor = (r.arrows && r.time < 0.3f ? UIColor.systemRedColor : UIColor.whiteColor).CGColor;
    _riseRoom.path = line(w / 2 - 90, w / 2 + 90, y + 42);
    _riseCharge.path = line(w / 2 - 90, w / 2 - 90 + 180 * r.charge, y + 42);
    if (r.charge <= 0) _riseCharge.opacity = 0;
    _riseMark.position = CGPointMake(x + 2 * half * r.mark, y);
    _riseLight.position = CGPointMake(x + 2 * half * r.light, y);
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
    const bool scope = hud.scope && !hud.dead && !hud.film && !hud.offer;
    _tube.opacity = _lines.opacity = scope ? 1 : 0;
    const float gauge = out || hud.film || hud.offer ? 0 : std::max(hud.charge, hud.heat);
    _gauge.opacity = gauge > 0.01f ? 0.9 : 0;
    _gauge.strokeEnd = rage::clampf(gauge, 0, 1);
    _gauge.strokeColor = (hud.heat >= hud.charge ? [UIColor colorWithRed:1 green:0.8 - 0.6 * rage::clampf(hud.heat, 0, 1) blue:0.2 alpha:1]
                                                 : [UIColor colorWithRed:0.5 green:1 blue:0.8 alpha:1]).CGColor;
    // Closing in on the machine that the missile will follow.
    const bool lock = hud.lock > 0 && !out && !hud.film && !hud.offer && std::fabs(hud.lockYaw) < 1.2f && std::fabs(hud.lockPitch) < 1.2f;
    _lock.opacity = lock ? 1 : 0;
    if (lock) {
        const CGFloat size = 1 + 0.8 * (1 - rage::clampf(hud.lock, 0, 1));
        _lock.position = CGPointMake(CGRectGetMidX(self.bounds) - std::tan(hud.lockYaw) * perRadian, CGRectGetMidY(self.bounds) - std::tan(hud.lockPitch) * perRadian);
        _lock.affineTransform = CGAffineTransformMakeScale(size, size);
        _lock.lineWidth = hud.lock >= 1 ? 5 : 2;
        _lock.strokeColor = (hud.lock >= 1 ? UIColor.systemRedColor : UIColor.whiteColor).CGColor;
    }
    for (size_t i = 0; i < 4; ++i) {
        const bool there = i < hud.rivals.size() && !out && !hud.film && !hud.offer;
        if (_rivals[i].hidden == there) _rivals[i].hidden = !there;
        if (!there) continue;
        const HudState::Rival& r = hud.rivals[i];
        _rivals[i].center = CGPointMake(CGRectGetMidX(self.bounds) - std::tan(r.yaw) * perRadian, CGRectGetMidY(self.bounds) - std::tan(r.pitch) * perRadian);
        if (_rivals[i].tag != r.rating) _rivals[i].tag = r.rating, _rivals[i].text = [NSString stringWithFormat:@"%d", r.rating];
    }
    _cross.opacity = out || hud.driving || hud.offer || hud.film ? 0 : 1 - hud.aim;
    _hit.opacity = out ? 0 : hud.hitMark;
    _hit.affineTransform = hud.killMark ? CGAffineTransformMakeScale(1.5, 1.5) : CGAffineTransformIdentity;  // not by the color alone
    _hit.lineWidth = hud.killMark ? 4 : 2.5;
    _hit.strokeColor = (hud.killMark ? UIColor.systemRedColor : UIColor.whiteColor).CGColor;
    _hurt.opacity = hud.hurtShown ? 0 : hud.hurt;
    _hurt.affineTransform = CGAffineTransformMakeRotation(-hud.hurtYaw);
    const CGFloat part = hud.maxHealth > 0 ? rage::clampf(hud.health / hud.maxHealth, 0, 1) : 0;
    const CGRect back = _healthBack.frame;
    _healthBar.frame = CGRectMake(back.origin.x, back.origin.y, back.size.width * part, back.size.height);
    _healthBar.backgroundColor = (part > 0.35 ? [UIColor colorWithRed:0.95 green:0.6 blue:0.25 alpha:1] : UIColor.systemRedColor).CGColor;
    _healthBack.opacity = _healthBar.opacity = hud.film ? 0 : 1;
    [self showRise:hud];
    // Straight up is straight ahead.
    const bool told = [self isLow] && (!hud.title.empty() || !hud.text.empty());
    const bool way = hud.way && !hud.offer && !out && !told;
    _arrow.opacity = !way ? 0 : hud.wayWaits ? 0.25 : 1;
    _arrow.affineTransform = CGAffineTransformMakeRotation(-hud.wayYaw);
    [CATransaction commit];

    NSString* far = !way ? @"" : text(rage::app::distanceText(hud.wayMeters, _miles));
    put(_distance, way && !hud.wayName.empty() ? [NSString stringWithFormat:@"%@, %@", text(hud.wayName), far] : far);
    put(_health, hud.film ? @"" : [NSString stringWithFormat:@"%d", int(std::ceil(hud.health))]);
    NSString* count = hud.reloading ? [NSString stringWithFormat:@"- / %d", hud.reserve] : [NSString stringWithFormat:@"%d / %d", hud.clip, hud.reserve];
    if (hud.fists || hud.film) count = @"";
    if (hud.driving && !hud.film) count = text(rage::app::speedText(hud.speed, _miles));
    put(_ammo, count);
    _ammo.textColor = hud.clip == 0 && !hud.reloading && !hud.driving ? [UIColor colorWithRed:1 green:0.43 blue:0.37 alpha:1] : UIColor.whiteColor;  // the usual red is too dark for sand
    NSMutableArray<NSString*>* gear = [NSMutableArray array];
    if (hud.film) {
        // nothing: a cinematic has the picture to itself
    } else if (hud.remote) {
        [gear addObject:[NSString stringWithFormat:@"%@   Signal %d%%", text(rage::app::speedText(hud.speed, _miles)), int(std::round(hud.signal * 100))]];
        if (hud.remoteBoost) [gear addObject:[NSString stringWithFormat:@"Boost %d%%", int(std::round(hud.boost * 100))]];
    } else if (hud.driving) {
        [gear addObject:[NSString stringWithFormat:@"Boost %d%%", int(std::round(hud.boost * 100))]];
        if (hud.vehicleMaxHealth > 0) [gear addObject:[NSString stringWithFormat:@"Vehicle %d%%", int(std::ceil(hud.vehicleHealth / hud.vehicleMaxHealth * 100))]];
        if (hud.vehicleWeapons > 0) [gear addObject:[NSString stringWithFormat:@"%@ %@%@", text(hud.vehicleWeapon), hud.vehicleReloading ? @"-" : [NSString stringWithFormat:@"%d", hud.vehicleAmmo], hud.vehicleLock >= 1 ? @" LOCKED" : @""]];
        if (hud.throwables > 0) [gear addObject:[NSString stringWithFormat:@"%@ %d", text(hud.throwable), hud.throwables]];
    } else {
        if (!hud.foe.empty()) [gear addObject:[NSString stringWithFormat:@"%@ %d%%", text(hud.foe), int(std::ceil(hud.foeHealth * 100))]];
        if (!hud.weapon.empty()) [gear addObject:hud.ammoKinds > 1 ? [NSString stringWithFormat:@"%@, %@", text(hud.weapon), text(hud.ammo)] : text(hud.weapon)];
        if (hud.throwables > 0) [gear addObject:[NSString stringWithFormat:@"%@ %d", text(hud.throwable), hud.throwables]];
        if (hud.gadgets > 0) [gear addObject:hud.gadgets > 1 ? [NSString stringWithFormat:@"%@ %d", text(hud.gadget), hud.gadgets] : text(hud.gadget)];
        if (hud.stronger > 0) [gear addObject:[NSString stringWithFormat:@"Damage boost %d s", int(std::ceil(hud.stronger))]];
        if (hud.defib >= 0) [gear addObject:hud.defibs > 1 ? [NSString stringWithFormat:@"Defibrillator x%d", hud.defibs] : hud.defibs > 0 ? @"Defibrillator ready" : [NSString stringWithFormat:@"Defibrillator %d%%", int(hud.defib * 100)]];
        if (hud.money > 0) [gear addObject:[NSString stringWithFormat:@"$%d", hud.money]];
    }
    // Lines break between things, not between a name and its number.
    for (NSUInteger i = 0; i < gear.count; ++i) gear[i] = [gear[i] stringByReplacingOccurrencesOfString:@" " withString:@"\u00a0"];
    put(_gear, [gear componentsJoinedByString:@"   "]);
    [self fitGear];
    put(_offerTitle, text(hud.offerTitle));
    NSString* offer = hud.offerGiver.empty() ? text(hud.offerText) : [NSString stringWithFormat:@"%@: %@", text(hud.offerGiver), text(hud.offerText)];
    put(_offerText, _usingPad ? [offer stringByAppendingString:text(rage::app::padWords("\n\n[A]: accept     [B]: decline", _padKind))] : offer);
    _offer.hidden = !hud.offer;
    if (hud.offer) [self fitOffer];
    put(_objective, hud.film ? @"" : text(hud.objective));
    // On the glass there is a button for it; a controller's has to be named.
    put(_prompt, hud.offer ? @"" : _usingPad && !hud.prompt.empty() ? text(rage::app::padWords("[Y]: ", _padKind) + hud.prompt) : text(hud.prompt));
    _shownButtons = rage::app::touchShown(hud);
    const BOOL crowded = [self isLow] && !hud.hintTouch.empty() && (_crowded || !hud.subtitle.empty());  // until the hint goes: sentences come one after the other
    if (crowded != _crowded) {
        _crowded = crowded;
        if (_textScale > 1.13) [self sizeText];
    }
    [self showHint:hud];
    const bool dead = hud.dead && !hud.rise.on;
    put(_title, dead ? @"You died" : hud.offer ? @"" : text(hud.title));
    [self tell:dead || hud.offer ? std::string() : _usingPad && !hud.textPad.empty() ? hud.textPad : hud.text ofJob:!hud.title.empty()];
    [self fitMessage];
    put(_speech, hud.subtitle.empty() || hud.offer ? @"" : hud.speaker.empty() ? text(hud.subtitle) : [NSString stringWithFormat:@"%@: %@", text(hud.speaker), text(hud.subtitle)]);
    // Below a message, or in its place.
    CGFloat y = _title.text.length || _message.text.length ? CGRectGetMaxY(_message.frame) + 6 : std::max(CGRectGetHeight(self.bounds) * 0.2 + 14, CGRectGetMaxY(_distance.frame) + 2);
    const CGFloat scale = [self hintScale];
    CGFloat said = std::min<CGFloat>(440 * scale, self.bounds.size.width * 0.51), x = CGRectGetMidX(self.bounds) - said / 2;
    const CGFloat most = std::ceil((said < 400 * scale ? 76 : 56) * scale);
    if ((scale > 1 || _crowded) && [self isLow] && !_usingPad) {
        // The larger lines, and those below a hint, reach down to the upper buttons: more to the side of the stick.
        const CGRect safe = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
        said = safe.size.width * (_crowded ? 0.53 : 0.58);
        x = _leftHanded ? CGRectGetMaxX(safe) - 14 - said : CGRectGetMinX(safe) + 14;
    }
    if (!_hint.hidden && x < CGRectGetMaxX(_hint.frame) && x + said > CGRectGetMinX(_hint.frame)) y = std::max(y, CGRectGetMaxY(_hint.frame) + 6);
    // No higher than its lines, as there may be buttons right below.
    [self place:_speech at:CGRectMake(x, y, said, 0) most:most up:NO];
    [self placePrompt];
    for (HudText* l in _overGame) [l updateHalo];
}

@end
