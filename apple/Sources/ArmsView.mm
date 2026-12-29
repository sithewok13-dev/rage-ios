#import "ArmsView.h"

#include <algorithm>

#include "engine/game/app/arms_focus.h"

using rage::game::Game;

namespace {
constexpr CGFloat kColumn = 138, kGap = 8, kHead = 52, kRow = 44;
NSString* str(const std::string& s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"";
}
}  // namespace

@implementation ArmsView {
    std::vector<Game::Choice> _choices;
    UIScrollView* _scroll;
    CGFloat _tall;  // of the longest column
    NSInteger _held;
    rage::app::ArmsFocus _focus;
}

- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        self.backgroundColor = [UIColor colorWithWhite:0 alpha:0.35];
        self.hidden = YES;
        self.accessibilityViewIsModal = YES;
        _scroll = [UIScrollView new];
        _scroll.showsHorizontalScrollIndicator = NO;
        _scroll.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
        [self addSubview:_scroll];
        for (UIView* v in @[ self, _scroll ]) [v addGestureRecognizer:[[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(close)]];
    }
    return self;
}

- (UIButton*)button:(NSString*)title detail:(NSString*)detail on:(BOOL)on tag:(NSInteger)tag bold:(BOOL)bold {
    UIButton* b = [UIButton buttonWithType:UIButtonTypeSystem];
    NSString* const shown = detail.length ? [NSString stringWithFormat:@"%@  %@", title, detail] : title;
    [b setTitle:on ? [@"✓ " stringByAppendingString:shown] : shown forState:UIControlStateNormal];
    b.titleLabel.font = [UIFont systemFontOfSize:bold ? 15 : 13 weight:bold ? UIFontWeightBold : UIFontWeightMedium];
    b.titleLabel.numberOfLines = 2;
    b.titleLabel.textAlignment = NSTextAlignmentCenter;
    b.titleLabel.adjustsFontSizeToFitWidth = YES;
    b.titleLabel.minimumScaleFactor = 0.7;
    b.tintColor = UIColor.whiteColor;
    b.backgroundColor = on ? [UIColor colorWithRed:0.78 green:0.36 blue:0.16 alpha:0.9] : [UIColor colorWithWhite:bold ? 0.16 : 0.08 alpha:0.85];
    b.layer.cornerRadius = 9;
    b.accessibilityLabel = title;
    b.accessibilityValue = on ? (detail.length ? [detail stringByAppendingString:@", chosen"] : @"chosen") : detail;
    b.tag = tag;
    b.layer.borderColor = UIColor.whiteColor.CGColor;
    [b addTarget:self action:@selector(tapped:) forControlEvents:UIControlEventTouchUpInside];
    [_scroll addSubview:b];
    return b;
}

- (void)open:(std::vector<Game::Choice>)choices {
    _choices = std::move(choices);
    if (_choices.empty()) return;
    for (UIView* v in [_scroll.subviews copy]) [v removeFromSuperview];
    _tall = 0, _held = 0;
    NSMutableArray* const spoken = [NSMutableArray array];  // for VoiceOver each weapon with its ammo, not row by row
    for (size_t i = 0; i < _choices.size(); ++i) {
        const Game::Choice& c = _choices[i];
        const CGFloat x = CGFloat(i) * (kColumn + kGap);
        CGFloat y = 0;
        if (c.held) _held = NSInteger(i);
        // Tags: the weapon times 100, and the kind of rounds from 1 on.
        UIButton* head = [self button:str(c.name) detail:@"" on:c.held tag:NSInteger(i) * 100 bold:YES];
        head.frame = CGRectMake(x, y, kColumn, kHead);
        [spoken addObject:head];
        if (c.weapon.empty()) head.userInteractionEnabled = NO, head.backgroundColor = nil, head.accessibilityTraits = UIAccessibilityTraitHeader;
        y += kHead + 5;
        for (size_t k = 0; k < c.rounds.size() && k < 99; ++k) {
            const Game::Choice::Rounds& r = c.rounds[k];
            UIButton* const kind = [self button:str(r.name) detail:[NSString stringWithFormat:@"%d", r.count] on:(c.held || c.weapon.empty()) && r.loaded tag:NSInteger(i * 100 + k + 1) bold:NO];
            kind.frame = CGRectMake(x, y, kColumn, kRow);
            [spoken addObject:kind];
            y += kRow + 4;
        }
        _tall = std::max(_tall, y);
    }
    _scroll.accessibilityElements = spoken;
    _scroll.contentSize = CGSizeMake(CGFloat(_choices.size()) * (kColumn + kGap) - kGap, _tall);
    _focus = {int(_held), 0};
    _focus.keep([self columns]);
    self.hidden = NO;
    [self setNeedsLayout];
    [self layoutIfNeeded];
    const CGFloat most = std::max<CGFloat>(0, _scroll.contentSize.width - _scroll.bounds.size.width);
    _scroll.contentOffset = CGPointMake(std::clamp<CGFloat>(CGFloat(_held) * (kColumn + kGap) + kColumn / 2 - _scroll.bounds.size.width / 2, 0, most), 0);
    [self paintFocus];
    UIAccessibilityPostNotification(UIAccessibilityScreenChangedNotification, self);
}

- (BOOL)accessibilityPerformEscape { return [self close], YES; }

- (std::vector<rage::app::ArmsColumn>)columns {
    std::vector<rage::app::ArmsColumn> all;
    for (const Game::Choice& c : _choices) all.push_back({!c.weapon.empty(), int(std::min<size_t>(c.rounds.size(), 98))});
    return all;
}

- (void)setShowsFocus:(BOOL)on {
    if (on == _showsFocus) return;
    _showsFocus = on;
    [self paintFocus];
}

- (UIButton*)focused {
    const NSInteger tag = _focus.column * 100 + _focus.row;
    for (UIView* v in _scroll.subviews)
        if ([v isKindOfClass:UIButton.class] && v.tag == tag) return (UIButton*)v;
    return nil;
}

- (void)paintFocus {
    UIButton* const at = _showsFocus ? [self focused] : nil;
    for (UIView* v in _scroll.subviews)
        if ([v isKindOfClass:UIButton.class]) v.layer.borderWidth = v == at ? 3 : 0;
}

- (void)key:(rage::app::MenuKey)key {
    using rage::app::MenuKey;
    if (self.hidden) return;
    if (key == MenuKey::Back || key == MenuKey::Close) return [self close];
    if (key == MenuKey::Accept) {
        if (UIButton* b = [self focused]) [self tapped:b];
        return;
    }
    _focus.key(key, [self columns]);
    [self paintFocus];
    if (UIButton* b = [self focused]) [_scroll scrollRectToVisible:CGRectInset(b.frame, -kColumn / 2, -kGap) animated:NO];
}

- (void)layoutSubviews {
    [super layoutSubviews];
    const CGRect b = CGRectInset(UIEdgeInsetsInsetRect(self.bounds, self.safeAreaInsets), 12, 12);
    const CGFloat w = std::min(b.size.width, _scroll.contentSize.width), h = std::min(b.size.height, _tall);
    _scroll.frame = CGRectMake(CGRectGetMidX(b) - w / 2, CGRectGetMidY(b) - h / 2, w, h);
}

- (void)tapped:(UIButton*)b {
    const size_t i = size_t(b.tag / 100), k = size_t(b.tag % 100);
    const std::vector<Game::Choice> all = std::move(_choices);
    [self close];
    if (i >= all.size() || k > all[i].rounds.size() || (!k && all[i].weapon.empty())) return;
    if (_onChoose) _onChoose(all[i].weapon, k ? all[i].rounds[k - 1].ammo : std::string());
}

- (void)close {
    self.hidden = YES;
    _choices.clear();
}

@end
