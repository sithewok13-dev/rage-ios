#import "LoadingView.h"

#include <algorithm>
#include <cmath>

using rage::app::LoadProgress;

namespace {
// By touch, and with a controller.
const char* const kTips[][2] = {
    {"Push the stick all the way forward to run.", "Press the left stick to run."},
    {"While you fire, drag the same finger to look around.", "Hold [RB] to choose a weapon, something to throw or a gadget."},
    {"Tap the first-aid kit to use a bandage. It appears when you are hurt.", "Press D-pad up to use a bandage."},
    {"The game saves by itself, and you can save in the menu, too.", nullptr},
    {"The arrow at the top points to what comes next. The menu has a map of the wasteland.", nullptr},
    {"In the settings you can change the size of the buttons, or move them to the other side.", "[Options] opens your inventory. Next to it are your jobs and the map."},
    {"Several weapons take more than one kind of ammo.", "Several weapons take more than one kind of ammo. D-pad left changes it."},
    {"Flipped over? Tap the round arrow in a circle to put your vehicle back on its wheels.", "Flipped over? Press D-pad up to put your vehicle back on its wheels."},
};
}

@implementation LoadingView {
    UILabel* _title;
    UILabel* _percent;
    UILabel* _note;
    UIView* _track;
    UIView* _bar;
    LoadProgress _progress;
    BOOL _level;
    float _fraction;
}

- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        self.backgroundColor = [UIColor colorWithRed:0.07 green:0.065 blue:0.06 alpha:1];
        _title = [self label:28 weight:UIFontWeightBold color:UIColor.whiteColor];
        _title.adjustsFontSizeToFitWidth = YES;
        _percent = [self label:15 weight:UIFontWeightMedium color:[UIColor colorWithWhite:1 alpha:0.75]];
        _percent.textAlignment = NSTextAlignmentRight;
        _note = [self label:15 weight:UIFontWeightRegular color:[UIColor colorWithWhite:1 alpha:0.6]];
        _note.numberOfLines = 2;
        _track = [UIView new];
        _track.backgroundColor = [UIColor colorWithWhite:1 alpha:0.14];
        _bar = [UIView new];
        _bar.backgroundColor = [UIColor colorWithRed:0.78 green:0.36 blue:0.16 alpha:1];
        _track.layer.cornerRadius = _bar.layer.cornerRadius = 3;
        [self addSubview:_track];
        [_track addSubview:_bar];
        _title.accessibilityIdentifier = @"loading";
        self.accessibilityViewIsModal = YES;
    }
    return self;
}

- (UILabel*)label:(CGFloat)size weight:(UIFontWeight)weight color:(UIColor*)color {
    UILabel* l = [UILabel new];
    l.font = [UIFont monospacedDigitSystemFontOfSize:size weight:weight];
    l.textColor = color;
    [self addSubview:l];
    return l;
}

- (void)layoutSubviews {
    [super layoutSubviews];
    const CGRect b = UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets);
    const CGFloat w = std::min<CGFloat>(560, b.size.width - 48), x = CGRectGetMidX(b) - w / 2, y = CGRectGetMidY(b);
    _title.frame = CGRectMake(x, y - 58, w - 70, 38);
    _percent.frame = CGRectMake(x + w - 64, y - 42, 64, 20);
    _track.frame = CGRectMake(x, y - 8, w, 6);
    _note.frame = CGRectMake(x, y + 12, w, 44);
    [self paint];
}

- (void)paint {
    const CGRect t = _track.bounds;
    _bar.frame = CGRectMake(0, 0, t.size.width * CGFloat(rage::clampf(_fraction, 0, 1)), t.size.height);
    NSString* percent = [NSString stringWithFormat:@"%d%%", int(_fraction * 100)];
    if (![_percent.text isEqualToString:percent]) _percent.text = percent;
}

- (void)beginTitle:(NSString*)title pad:(BOOL)pad kind:(rage::app::PadKind)kind {
    _title.text = title;
    const char* const* const tip = kTips[arc4random_uniform(uint32_t(sizeof kTips / sizeof *kTips))];
    _note.text = @(pad && tip[1] ? rage::app::padWords(tip[1], kind).c_str() : tip[0]);
    _progress = LoadProgress();
    _level = YES;
    _fraction = 0;
    [self paint];
}

- (void)setHidden:(BOOL)hidden {
    const BOOL comes = self.hidden && !hidden;
    [super setHidden:hidden];
    if (comes) UIAccessibilityPostNotification(UIAccessibilityScreenChangedNotification, _title);
}

- (void)setPart:(LoadProgress::Part)part done:(float)done {
    _progress.set(part, done);
}

- (void)finish {
    _progress.finish();
}

- (void)showTitle:(NSString*)title note:(NSString*)note fraction:(float)fraction {
    _title.text = title, _note.text = note;
    _level = NO;
    _fraction = fraction;
    [self paint];
}

- (void)advance:(float)dt {
    if (!_level) return;
    _fraction = _progress.shown(dt);
    [self paint];
}

@end
