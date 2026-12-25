#import "PanelView.h"

@implementation PanelView {
    UILabel* _title;
    UILabel* _body;
    UIStackView* _buttons;
}

- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        UIVisualEffectView* card =
            [[UIVisualEffectView alloc] initWithEffect:[UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemThickMaterialDark]];
        card.layer.cornerRadius = 18;
        card.layer.cornerCurve = kCACornerCurveContinuous;
        card.clipsToBounds = YES;
        card.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
        card.translatesAutoresizingMaskIntoConstraints = NO;
        [self addSubview:card];

        _title = [UILabel new];
        _title.font = [UIFont systemFontOfSize:20 weight:UIFontWeightSemibold];
        _title.numberOfLines = 0;
        _title.accessibilityTraits = UIAccessibilityTraitHeader;
        _body = [UILabel new];
        _body.font = [UIFont systemFontOfSize:15];
        _body.textColor = UIColor.secondaryLabelColor;
        _body.numberOfLines = 0;
        UIStackView* text = [[UIStackView alloc] initWithArrangedSubviews:@[ _title, _body ]];
        text.axis = UILayoutConstraintAxisVertical;
        text.spacing = 8;
        text.translatesAutoresizingMaskIntoConstraints = NO;
        // The text scrolls when it does not fit; the buttons below always stay reachable.
        UIScrollView* scroll = [UIScrollView new];
        scroll.translatesAutoresizingMaskIntoConstraints = NO;
        scroll.alwaysBounceVertical = NO;
        [scroll addSubview:text];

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
            [card.heightAnchor constraintLessThanOrEqualToAnchor:safe.heightAnchor constant:-24],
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

- (void)setTitle:(NSString*)title body:(NSString*)body {
    _title.text = title;
    _body.text = body;
}

- (void)appendBody:(NSString*)text {
    _body.text = [_body.text stringByAppendingString:text];
}

- (void)removeButtons {
    for (UIView* v in _buttons.arrangedSubviews.copy) [v removeFromSuperview];
}

- (void)addButton:(NSString*)title primary:(BOOL)primary action:(void (^)(void))action {
    UIButtonConfiguration* c = primary ? [UIButtonConfiguration filledButtonConfiguration]
                                       : [UIButtonConfiguration grayButtonConfiguration];
    c.title = title;
    c.buttonSize = UIButtonConfigurationSizeLarge;
    if (primary) c.baseBackgroundColor = [UIColor colorWithRed:0.78 green:0.36 blue:0.16 alpha:1];
    c.baseForegroundColor = UIColor.whiteColor;
    UIButton* b = [UIButton buttonWithConfiguration:c
                                      primaryAction:[UIAction actionWithHandler:^(UIAction*) { action(); }]];
    b.titleLabel.adjustsFontSizeToFitWidth = YES;
    [_buttons addArrangedSubview:b];
}

@end
