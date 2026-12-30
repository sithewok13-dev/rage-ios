#import "PanelView.h"
#import "PressLog.h"

#include <algorithm>
#include <cmath>

static constexpr CGFloat kTitle = 20, kBody = 15;

@implementation PanelView {
    UILabel* _title;
    UILabel* _body;
    UIStackView* _buttons;
    UIScrollView* _scroll;
    NSMutableArray<void (^)(void)>* _actions;
    NSInteger _focus, _back;  // _back: what the controller's button for the way back presses; below 0: nothing
    CFTimeInterval _from;  // before that, no touch and no key
}

- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        self.accessibilityViewIsModal = YES;
        UIVisualEffectView* card =
            [[UIVisualEffectView alloc] initWithEffect:[UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemThickMaterialDark]];
        card.layer.cornerRadius = 18;
        card.layer.cornerCurve = kCACornerCurveContinuous;
        card.clipsToBounds = YES;
        card.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
        card.translatesAutoresizingMaskIntoConstraints = NO;
        [self addSubview:card];

        _textScale = 1;
        _title = [UILabel new];
        _title.font = [UIFont systemFontOfSize:kTitle weight:UIFontWeightSemibold];
        _title.numberOfLines = 0;
        _title.accessibilityTraits = UIAccessibilityTraitHeader;
        _body = [UILabel new];
        _body.font = [UIFont systemFontOfSize:kBody];
        _body.textColor = UIColor.secondaryLabelColor;
        _body.numberOfLines = 0;
        // What does not fit scrolls; it must not end in dots.
        for (UILabel* l in @[ _title, _body ]) [l setContentCompressionResistancePriority:UILayoutPriorityRequired forAxis:UILayoutConstraintAxisVertical];
        UIStackView* text = [[UIStackView alloc] initWithArrangedSubviews:@[ _title, _body ]];
        text.axis = UILayoutConstraintAxisVertical;
        text.spacing = 8;
        text.translatesAutoresizingMaskIntoConstraints = NO;
        // The text scrolls when it does not fit; the buttons below always stay reachable.
        UIScrollView* scroll = [UIScrollView new];
        scroll.translatesAutoresizingMaskIntoConstraints = NO;
        scroll.alwaysBounceVertical = NO;
        [scroll addSubview:text];
        _scroll = scroll;
        _actions = [NSMutableArray array];
        _back = -1;

        _buttons = [UIStackView new];
        _buttons.axis = UILayoutConstraintAxisHorizontal;
        _buttons.distribution = UIStackViewDistributionFillEqually;
        _buttons.spacing = 10;
        _buttons.translatesAutoresizingMaskIntoConstraints = NO;
        UIView* c = card.contentView;
        [c addSubview:scroll];
        [c addSubview:_buttons];

        UILayoutGuide* safe = self.safeAreaLayoutGuide;
        NSLayoutConstraint* natural = [scroll.heightAnchor constraintEqualToAnchor:text.heightAnchor];
        natural.priority = UILayoutPriorityDefaultHigh;
        NSLayoutConstraint* width = [card.widthAnchor constraintEqualToConstant:540];
        width.priority = UILayoutPriorityDefaultHigh;
        [NSLayoutConstraint activateConstraints:@[
            [card.centerXAnchor constraintEqualToAnchor:safe.centerXAnchor],
            [card.centerYAnchor constraintEqualToAnchor:safe.centerYAnchor],
            width, natural,
            [card.widthAnchor constraintLessThanOrEqualToAnchor:safe.widthAnchor constant:-32],
            [card.heightAnchor constraintLessThanOrEqualToAnchor:safe.heightAnchor constant:-14],
            [scroll.topAnchor constraintEqualToAnchor:c.topAnchor constant:20],
            [scroll.leadingAnchor constraintEqualToAnchor:c.leadingAnchor constant:24],
            [scroll.trailingAnchor constraintEqualToAnchor:c.trailingAnchor constant:-24],
            [text.topAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.topAnchor],
            [text.bottomAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.bottomAnchor],
            [text.leadingAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.leadingAnchor],
            [text.trailingAnchor constraintEqualToAnchor:scroll.contentLayoutGuide.trailingAnchor],
            [text.widthAnchor constraintEqualToAnchor:scroll.frameLayoutGuide.widthAnchor],
            [_buttons.topAnchor constraintEqualToAnchor:scroll.bottomAnchor constant:18],
            [_buttons.leadingAnchor constraintEqualToAnchor:scroll.leadingAnchor],
            [_buttons.trailingAnchor constraintEqualToAnchor:scroll.trailingAnchor],
            [_buttons.bottomAnchor constraintEqualToAnchor:c.bottomAnchor constant:-20],
        ]];
    }
    return self;
}

// A label measures its lines for the width it had before. When the buttons then make the card wider or narrower, the last
// line can be missing, and it ends in dots. So it is told the width, and measured again.
- (void)layoutSubviews {
    [super layoutSubviews];
    for (UIView* v in self.subviews) [v layoutIfNeeded];
    const CGFloat width = _scroll.bounds.size.width;
    if (width <= 0 || width == _body.preferredMaxLayoutWidth) return;
    _title.preferredMaxLayoutWidth = _body.preferredMaxLayoutWidth = width;
    [super layoutSubviews];
}

- (void)setTextScale:(CGFloat)scale {
    if (scale == _textScale) return;
    _textScale = scale;
    _title.font = [UIFont systemFontOfSize:kTitle * scale weight:UIFontWeightSemibold];
    _body.font = [UIFont systemFontOfSize:kBody * scale];
    [self setNeedsLayout];
}

- (void)setTitle:(NSString*)title body:(NSString*)body {
    _title.text = title;
    _body.text = body;
}

- (void)showTop {
    _scroll.contentOffset = CGPointZero;
    [self layoutIfNeeded];
    [_scroll flashScrollIndicators];
    UIAccessibilityPostNotification(UIAccessibilityScreenChangedNotification, _title);
}

- (void)appendBody:(NSString*)text {
    _body.text = [_body.text stringByAppendingString:text];
}

- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
    if (!self.hidden) [PressLog.shared came:event];
    if (event && CACurrentMediaTime() < _from) return self;
    return [super hitTest:point withEvent:event];
}

- (BOOL)pressed {
    if (self.hidden) return NO;
    for (UIView* v in _buttons.arrangedSubviews)
        if ([v isKindOfClass:UIControl.class] && (((UIControl*)v).tracking || ((UIControl*)v).highlighted)) return YES;
    return NO;
}

- (void)removeButtons {
    for (UIView* v in _buttons.arrangedSubviews.copy) [v removeFromSuperview];
    [_actions removeAllObjects];
    _focus = 0, _back = -1;
    _from = CACurrentMediaTime() + kSettle;
}

- (void)addButton:(NSString*)title primary:(BOOL)primary action:(void (^)(void))action {
    UIButtonConfiguration* c = primary ? [UIButtonConfiguration filledButtonConfiguration]
                                       : [UIButtonConfiguration grayButtonConfiguration];
    c.title = title;
    c.titleAlignment = UIButtonConfigurationTitleAlignmentCenter;
    c.buttonSize = UIButtonConfigurationSizeLarge;
    c.contentInsets = NSDirectionalEdgeInsetsMake(14, 5, 14, 5);  // up to five are next to each other
    if (primary) c.baseBackgroundColor = [UIColor colorWithRed:0.78 green:0.36 blue:0.16 alpha:1];
    c.baseForegroundColor = UIColor.whiteColor;
    UIButton* b = [UIButton buttonWithConfiguration:c
                                      primaryAction:[UIAction actionWithHandler:^(UIAction*) { action(); }]];
    [PressLog.shared follow:b];
    b.titleLabel.adjustsFontSizeToFitWidth = YES;
    b.titleLabel.textAlignment = NSTextAlignmentCenter;  // of more than one line
    b.layer.cornerRadius = 12;
    b.layer.borderColor = UIColor.whiteColor.CGColor;
    [_buttons addArrangedSubview:b];
    [_actions addObject:[action copy]];
    // They write as large as the system does. Next to each other they have no room for all of that, and would cover the text.
    _buttons.maximumContentSizeCategory = _actions.count > 3 ? UIContentSizeCategoryLarge : UIContentSizeCategoryExtraExtraLarge;
    if (primary) _focus = NSInteger(_actions.count) - 1;
    [self paintFocus];
}

- (void)lastButtonGoesBack {
    _back = NSInteger(_actions.count) - 1;
}

- (void)setShowsFocus:(BOOL)on {
    _showsFocus = on;
    [self paintFocus];
}

- (void)paintFocus {
    NSArray<UIView*>* all = _buttons.arrangedSubviews;
    for (NSUInteger i = 0; i < all.count; ++i) all[i].layer.borderWidth = _showsFocus && NSInteger(i) == _focus ? 3 : 0;
}

- (void)key:(rage::app::MenuKey)key {
    using rage::app::MenuKey;
    const NSInteger n = NSInteger(_actions.count);
    if (n == 0 || CACurrentMediaTime() < _from) return;
    // Up and down read on where the text is longer than the panel.
    const CGFloat most = std::max<CGFloat>(0, _scroll.contentSize.height - _scroll.bounds.size.height);
    if (most > 1 && (key == MenuKey::Up || key == MenuKey::Down)) {
        const CGFloat now = _scroll.contentOffset.y, to = std::clamp<CGFloat>(now + (key == MenuKey::Up ? -60 : 60), 0, most);
        if (std::fabs(to - now) > 0.5) return [_scroll setContentOffset:CGPointMake(0, to) animated:NO];
    }
    if (key == MenuKey::Back && _back >= 0 && _back < n) {
        void (^action)(void) = _actions[NSUInteger(_back)];
        return action();
    }
    if (key == MenuKey::Left || key == MenuKey::Up) _focus = std::max<NSInteger>(0, _focus - 1);
    if (key == MenuKey::Right || key == MenuKey::Down) _focus = std::min(n - 1, _focus + 1);
    [self paintFocus];
    if (key == MenuKey::Accept) {
        void (^action)(void) = _actions[NSUInteger(_focus)];  // may take the buttons away
        action();
    }
}

- (void)push:(CGPoint)stick dt:(float)dt {
    const CGFloat most = std::max<CGFloat>(0, _scroll.contentSize.height - _scroll.bounds.size.height);
    [_scroll setContentOffset:CGPointMake(0, std::clamp<CGFloat>(_scroll.contentOffset.y - stick.y * 700 * dt, 0, most)) animated:NO];
}

@end
