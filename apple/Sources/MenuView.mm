#import "MenuView.h"
#import "PressLog.h"

#include <algorithm>
#include <cmath>

#include "engine/game/app/menu_layout.h"

using namespace rage;
using namespace rage::app;

namespace {

NSString* str(const std::string& s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"";
}
CGRect rect(const MenuBox& b) { return CGRectMake(b.x, b.y, b.w, b.h); }
UIColor* accent() { return [UIColor colorWithRed:0.78 green:0.36 blue:0.16 alpha:1]; }
UIColor* soft() { return [UIColor colorWithRed:0.92 green:0.67 blue:0.51 alpha:1]; }
UIFont* font(float size, bool bold) { return [UIFont systemFontOfSize:size weight:bold ? UIFontWeightMedium : UIFontWeightRegular]; }

float textHeight(const std::string& text, float size, bool bold, float width) {
    const CGRect r = [str(text) boundingRectWithSize:CGSizeMake(width, 1e5)
                                             options:NSStringDrawingUsesLineFragmentOrigin
                                          attributes:@{NSFontAttributeName : font(size, bold)}
                                             context:nil];
    return float(std::ceil(r.size.height));
}

UILabel* label(UIView* in, UIFont* f, UIColor* color) {
    UILabel* l = [UILabel new];
    l.font = f;
    l.textColor = color;
    l.numberOfLines = 0;
    l.isAccessibilityElement = NO;
    [in addSubview:l];
    return l;
}

}  // namespace

// One row; it is used again for whatever comes to its place.
@interface MenuRowView : UIControl
@property(nonatomic) UISlider* slider;
@property(nonatomic) BOOL sliding;  // a finger has the slider; isTracking is not always set then
- (void)show:(const MenuRow&)row at:(const MenuLayout::Row&)at text:(float)text focus:(BOOL)focus;
@end

@implementation MenuRowView {
    UILabel* _title;
    UILabel* _detail;
    UILabel* _value;
    UIImageView* _mark;
    UISwitch* _switch;
    UIColor* _base;
}

- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        self.layer.cornerRadius = 10;
        self.layer.borderColor = [UIColor colorWithWhite:1 alpha:0.7].CGColor;
        _title = label(self, font(MenuLayout::kTitleSize, true), UIColor.whiteColor);
        _detail = label(self, font(MenuLayout::kDetailSize, false), [UIColor colorWithWhite:1 alpha:0.7]);
        _value = label(self, [UIFont monospacedDigitSystemFontOfSize:MenuLayout::kValueSize weight:UIFontWeightMedium], soft());
        _value.textAlignment = NSTextAlignmentRight;
        _value.adjustsFontSizeToFitWidth = YES;
        _value.numberOfLines = 1;
        _mark = [UIImageView new];
        _mark.contentMode = UIViewContentModeScaleAspectFit;
        [self addSubview:_mark];
        _switch = [UISwitch new];
        _switch.onTintColor = accent();
        _switch.userInteractionEnabled = NO;  // the whole row is the switch
        _switch.isAccessibilityElement = NO;
        [self addSubview:_switch];
        _slider = [UISlider new];
        _slider.minimumTrackTintColor = accent();
        [self addSubview:_slider];
    }
    return self;
}

- (void)show:(const MenuRow&)r at:(const MenuLayout::Row&)at text:(float)text focus:(BOOL)focus {
    using Kind = MenuRow::Kind;
    self.frame = rect(at.box);
    const auto inside = [&](const MenuBox& b) { return CGRectMake(b.x - at.box.x, b.y - at.box.y, b.w, b.h); };
    const BOOL heading = r.kind == Kind::Heading, words = r.kind == Kind::Text || heading;
    _title.font = heading ? [UIFont systemFontOfSize:MenuLayout::kHeadingSize * text weight:UIFontWeightSemibold] : font(MenuLayout::kTitleSize * text, r.kind != Kind::Text);
    _title.textColor = heading ? soft() : r.danger ? [UIColor colorWithRed:1 green:0.42 blue:0.36 alpha:1] : UIColor.whiteColor;
    _title.text = heading ? str(r.title).uppercaseString : str(r.title);
    _title.frame = inside(at.title);
    _detail.font = font(MenuLayout::kDetailSize * text, false);
    _value.font = [UIFont monospacedDigitSystemFontOfSize:MenuLayout::kValueSize * text weight:UIFontWeightMedium];
    _detail.text = str(r.detail);
    _detail.frame = inside(at.detail);
    _detail.textColor = [UIColor colorWithWhite:1 alpha:r.primary ? 0.85 : 0.7];

    CGRect side = inside(at.value);
    const char* mark = r.folds ? r.on ? "chevron.down" : "chevron.right" : r.kind == Kind::Open ? "chevron.right" : r.kind == Kind::Choice ? "chevron.up.chevron.down" : r.on && r.kind != Kind::Toggle ? "checkmark" : nullptr;
    _mark.hidden = !mark;
    if (mark) {
        _mark.image = [UIImage systemImageNamed:@(mark)];
        _mark.tintColor = r.kind == Kind::Open ? [UIColor colorWithWhite:1 alpha:0.5] : soft();
        _mark.frame = CGRectMake(CGRectGetMaxX(side) - 16, CGRectGetMidY(side) - 9, 16, 18);
        side.size.width = std::max<CGFloat>(0, side.size.width - 24);
    }
    _value.hidden = r.kind == Kind::Toggle || r.value.empty();
    _value.text = str(r.value);
    _value.frame = side;
    _switch.hidden = r.kind != Kind::Toggle;
    if (!_switch.hidden) {
        [_switch setOn:r.on animated:self.window != nil];
        const CGSize s = _switch.bounds.size;
        _switch.center = CGPointMake(CGRectGetMaxX(inside(at.value)) - s.width / 2, CGRectGetMidY(side));
    }
    _slider.hidden = r.kind != Kind::Slider;
    if (!_slider.hidden) {
        _slider.frame = inside(at.bar);
        // Under the finger it moves smoothly: put onto its step each time, a slow finger would never get it to the next.
        if (!_sliding && !_slider.isTracking) _slider.value = r.fraction;
        _slider.accessibilityLabel = str(r.title);
        _slider.accessibilityValue = str(r.value);
        _slider.accessibilityHint = str(r.detail);
    }

    _base = r.primary ? accent() : words ? UIColor.clearColor : [UIColor colorWithWhite:1 alpha:0.06];
    self.backgroundColor = focus && !r.primary ? [UIColor colorWithWhite:1 alpha:0.15] : _base;
    self.layer.borderWidth = focus ? 2 : 0;
    self.alpha = r.enabled ? 1 : 0.4;
    self.enabled = r.enabled && !words && r.kind != Kind::Slider;
    self.userInteractionEnabled = !words;

    self.isAccessibilityElement = r.kind != Kind::Slider;
    self.accessibilityLabel = str(r.title.empty() ? r.detail : r.title);
    std::string value = r.on && r.kind != Kind::Toggle && !r.onWord.empty() ? r.value.empty() ? r.onWord : r.value + ", " + r.onWord : r.value;
    // What is there to be read is no hint: those come late, and many have them turned off.
    if (words && !r.title.empty() && !r.detail.empty()) value += (value.empty() ? "" : ". ") + r.detail;
    self.accessibilityHint = words || r.title.empty() ? nil : str(r.detail);
    self.accessibilityValue = str(value);
    self.accessibilityTraits = heading ? UIAccessibilityTraitHeader : words ? UIAccessibilityTraitStaticText : r.enabled ? UIAccessibilityTraitButton : UIAccessibilityTraitButton | UIAccessibilityTraitNotEnabled;
}

// The row of a slider is no button, and whether a control that is off lets touches through to what is in it is up to UIKit.
- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
    if (_slider.hidden || self.hidden) return [super hitTest:point withEvent:event];
    return [_slider hitTest:[self convertPoint:point toView:_slider] withEvent:event];
}

- (void)setHighlighted:(BOOL)on {
    [super setHighlighted:on];
    if (on) self.backgroundColor = [UIColor colorWithWhite:1 alpha:0.22];
    else if (self.layer.borderWidth == 0) self.backgroundColor = _base;
}

@end

// The map with what is on it.
@interface MapPane : UIView
@end

@implementation MapPane {
@public
    MapView _view;
@private
    UIImageView* _picture;
    UILabel* _wait;
    CAShapeLayer* _way;
    CAShapeLayer* _goal;
    CAShapeLayer* _car;
    CAShapeLayer* _player;
    AreaMap _map;
    MapMarks _marks;
    CGSize _shownFor;
}

- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        self.clipsToBounds = YES;
        self.layer.cornerRadius = 10;
        self.backgroundColor = [UIColor colorWithWhite:0.08 alpha:1];
        self.isAccessibilityElement = YES;
        self.accessibilityLabel = @"Map";
        _wait = label(self, font(15, false), [UIColor colorWithWhite:1 alpha:0.6]);
        _wait.text = @"Loading the map";
        _wait.textAlignment = NSTextAlignmentCenter;
        _picture = [UIImageView new];
        [self addSubview:_picture];
        UIColor* blue = [UIColor colorWithRed:0.45 green:0.8 blue:1 alpha:0.95];
        _way = [self shape:nil stroke:blue width:4];
        _way.lineJoin = kCALineJoinRound;
        _goal = [self shape:[UIColor colorWithRed:0.95 green:0.6 blue:0.25 alpha:1] stroke:UIColor.whiteColor width:2];
        _goal.path = [UIBezierPath bezierPathWithOvalInRect:CGRectMake(-8, -8, 16, 16)].CGPath;
        _car = [self shape:UIColor.whiteColor stroke:UIColor.blackColor width:1.5];
        _car.path = [UIBezierPath bezierPathWithRoundedRect:CGRectMake(-8, -5, 16, 10) cornerRadius:3].CGPath;
        _player = [self shape:UIColor.whiteColor stroke:UIColor.blackColor width:1.5];
        CGMutablePathRef p = CGPathCreateMutable();
        CGPathMoveToPoint(p, nullptr, 14, 0);
        CGPathAddLineToPoint(p, nullptr, -9, 9);
        CGPathAddLineToPoint(p, nullptr, -5, 0);
        CGPathAddLineToPoint(p, nullptr, -9, -9);
        CGPathCloseSubpath(p);
        _player.path = p;
        CGPathRelease(p);
        [self addGestureRecognizer:[[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(pan:)]];
        [self addGestureRecognizer:[[UIPinchGestureRecognizer alloc] initWithTarget:self action:@selector(pinch:)]];
        UITapGestureRecognizer* twice = [[UITapGestureRecognizer alloc] initWithTarget:self action:@selector(zoomIn)];
        twice.numberOfTapsRequired = 2;
        [self addGestureRecognizer:twice];
    }
    return self;
}

- (CAShapeLayer*)shape:(UIColor*)fill stroke:(UIColor*)stroke width:(CGFloat)width {
    CAShapeLayer* l = [CAShapeLayer layer];
    l.fillColor = fill.CGColor;
    l.strokeColor = stroke.CGColor;
    l.lineWidth = width;
    [self.layer addSublayer:l];
    return l;
}

- (void)image:(UIImage*)image map:(const AreaMap&)map marks:(const MapMarks&)marks miles:(bool)miles {
    _picture.image = image;
    _map = map, _marks = marks;
    self.accessibilityValue = str(inWords(marks, miles));
    _shownFor = CGSizeZero;
    [self setNeedsLayout];
}

- (void)layoutSubviews {
    [super layoutSubviews];
    const CGSize s = self.bounds.size;
    _wait.frame = self.bounds;
    if (_picture.image && s.width > 0 && !CGSizeEqualToSize(s, _shownFor)) {
        const Vec2 window{float(s.width), float(s.height)};
        if (_shownFor.width > 0) _view.resize(window);
        else _view.show({float(_map.width), float(_map.height)}, window, _marks.known ? _map.place(_marks.player) : _map.middle);
        _shownFor = s;
    }
    [self place];
}

- (void)place {
    const BOOL there = _picture.image != nil;
    _wait.hidden = there;
    [CATransaction begin];
    CATransaction.disableActions = YES;
    if (there) _picture.frame = rect(_view.picture());
    const auto spot = [&](Vec3 p) {
        const Vec2 v = _view.toWindow(_map.place(p));
        return CGPointMake(v.x, v.y);
    };
    _way.hidden = !there || _marks.way.size() < 2;
    _goal.hidden = !there || !_marks.goal, _car.hidden = !there || !_marks.car, _player.hidden = !there || !_marks.known;
    if (!_way.hidden) {
        CGMutablePathRef p = CGPathCreateMutable();
        for (size_t i = 0; i < _marks.way.size(); ++i) {
            const CGPoint at = spot(_marks.way[i]);
            if (i == 0) CGPathMoveToPoint(p, nullptr, at.x, at.y);
            else CGPathAddLineToPoint(p, nullptr, at.x, at.y);
        }
        _way.path = p;
        CGPathRelease(p);
    }
    if (!_goal.hidden) _goal.position = spot(_marks.goalAt);
    if (!_car.hidden) _car.position = spot(_marks.carAt);
    if (!_player.hidden) _player.position = spot(_marks.player), _player.affineTransform = CGAffineTransformMakeRotation(-_marks.yaw);
    [CATransaction commit];
}

- (void)moveX:(float)x y:(float)y {
    _view.move({x, y});
    [self place];
}

- (void)zoomIn {
    _view.nextZoom();
    [self place];
}

- (void)pan:(UIPanGestureRecognizer*)g {
    const CGPoint d = [g translationInView:self];
    [g setTranslation:CGPointZero inView:self];
    [self moveX:float(d.x) y:float(d.y)];
}

- (void)pinch:(UIPinchGestureRecognizer*)g {
    const CGPoint at = [g locationInView:self];
    _view.zoom(float(g.scale), {float(at.x), float(at.y)});
    g.scale = 1;
    [self place];
}

@end

@implementation MenuView {
    Menu _menu;
    MenuLayout _layout;
    UIVisualEffectView* _card;
    UIButton* _back;
    UIButton* _close;
    UILabel* _title;
    UIScrollView* _list;
    NSMutableArray<UIButton*>* _tabs;
    NSMutableArray<MenuRowView*>* _rows;
    NSMutableArray<NSString*>* _tabsShown;  // what each was made for
    MapPane* _pane;
    std::string _shownTitle;
    MenuPage _shownPage;
    BOOL _shown;
    MenuRowView* _alone;  // the menu has stepped aside for it: what it changes is seen in the game
    int _asides;          // the last one counts
    CFTimeInterval _from;  // see settle
}

- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        self.backgroundColor = [UIColor colorWithWhite:0 alpha:0.45];
        self.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
        self.accessibilityViewIsModal = YES;
        _textScale = 1;
        _card = [[UIVisualEffectView alloc] initWithEffect:[UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemThickMaterialDark]];
        _card.layer.cornerRadius = 18;
        _card.layer.cornerCurve = kCACornerCurveContinuous;
        _card.clipsToBounds = YES;
        [self addSubview:_card];
        _back = [self button:@"chevron.left" label:@"Back" action:@selector(tapBack)];
        _close = [self button:@"xmark" label:@"Resume the game" action:@selector(tapClose)];
        _title = label(self, [UIFont systemFontOfSize:MenuLayout::kHeadSize weight:UIFontWeightBold], UIColor.whiteColor);
        _title.numberOfLines = 1;
        _title.adjustsFontSizeToFitWidth = YES;
        _title.isAccessibilityElement = YES;
        _title.accessibilityTraits = UIAccessibilityTraitHeader;
        _title.accessibilityIdentifier = @"menu";
        _list = [UIScrollView new];
        _list.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
        _list.indicatorStyle = UIScrollViewIndicatorStyleWhite;
        [self addSubview:_list];
        _pane = [MapPane new];
        _pane.hidden = YES;
        [self addSubview:_pane];
        _tabs = [NSMutableArray array];
        _tabsShown = [NSMutableArray array];
        _rows = [NSMutableArray array];
    }
    return self;
}

- (UIButton*)button:(NSString*)symbol label:(NSString*)name action:(SEL)action {
    UIButton* b = [UIButton buttonWithType:UIButtonTypeSystem];
    [b setImage:[UIImage systemImageNamed:symbol] forState:UIControlStateNormal];
    // The button does not grow with the text size of the system, so its symbol must not either.
    [b setPreferredSymbolConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:17] forImageInState:UIControlStateNormal];
    b.tintColor = UIColor.whiteColor;
    b.accessibilityLabel = name;
    [b addTarget:self action:action forControlEvents:UIControlEventTouchUpInside];
    [PressLog.shared follow:b];
    [self addSubview:b];
    return b;
}

- (BOOL)pressed {
    const auto held = [](UIControl* c) { return !c.hidden && (c.tracking || c.highlighted); };
    if (held(_back) || held(_close)) return YES;
    for (UIButton* b in _tabs) if (held(b)) return YES;
    for (MenuRowView* r in _rows) if (held(r) || r.sliding) return YES;
    return NO;
}

- (Menu&)menu {
    return _menu;
}

- (void)setStatus:(NSString*)status {
    _status = [status copy];
    _title.accessibilityValue = _status;
}

- (void)setTextScale:(CGFloat)scale {
    if (scale == _textScale) return;
    _textScale = scale;
    [self setNeedsLayout];
}

- (void)setShowsFocus:(BOOL)on {
    if (on == _showsFocus) return;
    _showsFocus = on;
    [self setNeedsLayout];
}

- (void)settle { _from = CACurrentMediaTime() + kSettle; }

- (void)refresh {
    [self setNeedsLayout];
    [self layoutIfNeeded];
}

// Only this row stays, on a ground of its own, or with nil everything is there again.
- (void)aside:(MenuRowView*)row {
    // What is not seen is not there for VoiceOver either, so for that the menu stays.
    if (UIAccessibilityIsVoiceOverRunning()) row = nil;
    ++_asides;
    if (row == _alone) return;
    _alone = row;
    if (!row) [self setNeedsLayout];  // the ground of the row as usual
    [UIView animateWithDuration:0.15 delay:0 options:UIViewAnimationOptionBeginFromCurrentState | UIViewAnimationOptionAllowUserInteraction animations:^{ [self showAside]; } completion:nil];
}

- (void)showAside {
    const CGFloat rest = _alone ? 0 : 1;
    self.backgroundColor = [UIColor colorWithWhite:0 alpha:_alone ? 0 : 0.45];
    // An effect view must not be made transparent itself.
    _card.effect = _alone ? nil : [UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemThickMaterialDark];
    for (UIView* v in @[ _back, _close, _title ]) v.alpha = rest;
    for (UIButton* b in _tabs) b.alpha = rest;
    for (NSUInteger i = 0; i < _rows.count; ++i) {
        MenuRowView* const r = _rows[i];
        if (r == _alone) r.backgroundColor = [UIColor colorWithWhite:0.08 alpha:0.8];
        else if (_alone) r.alpha = 0;
        else if (i < _menu.rows().size()) r.alpha = _menu.rows()[i].enabled ? 1 : 0.4;
    }
}

// With a controller there is no finger that lets go: a moment after the last step.
- (void)asideFor:(MenuRowView*)row {
    [self aside:row];
    const int mine = _asides;
    __weak MenuView* weak = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(1.2 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
        MenuView* const me = weak;
        if (me && me->_asides == mine && me->_alone) [me aside:nil];
    });
}

- (UIView*)hitTest:(CGPoint)point withEvent:(UIEvent*)event {
    // A finger comes while the menu is away for the controller: it finds everything in its place.
    if (event && _alone && !_alone.sliding) [self aside:nil];
    if (_onTouch && event && !self.hidden && _showsFocus) _onTouch();
    [PressLog.shared came:event];
    if (event && CACurrentMediaTime() < _from) return self;
    UIView* const hit = [super hitTest:point withEvent:event];
    if (hit != self && hit != _card && ![hit isDescendantOfView:_card]) return hit;
    // Beside the small ones in the head there is nothing else to hit.
    for (UIButton* b in @[ _back, _close ])
        if (!b.hidden && CGRectContainsPoint(CGRectInset(b.frame, -10, -10), point)) return b;
    return hit;
}

- (void)layoutSubviews {
    [super layoutSubviews];
    if (!_menu.isOpen()) {
        _shown = NO;
        if (_alone) _alone = nil, ++_asides, [self showAside];
        return;
    }
    const CGSize s = self.bounds.size;
    const UIEdgeInsets safe = self.safeAreaInsets;
    _layout = layMenu(_menu, {float(s.width), float(s.height), float(safe.left), float(safe.top), float(safe.right), float(safe.bottom)}, textHeight, float(_textScale));
    _card.frame = rect(_layout.card);
    _back.frame = rect(_layout.back), _back.hidden = !_menu.canGoBack();
    _close.frame = rect(_layout.close), _close.hidden = !_menu.facts().playing;
    _title.frame = rect(_layout.title), _title.text = str(_menu.title());
    [self layTabs];

    const BOOL map = !_menu.rows().empty() && _menu.rows()[0].kind == MenuRow::Kind::Map;
    _pane.hidden = !map;
    _pane.frame = rect(_layout.list);
    _list.hidden = map;
    _list.frame = rect(_layout.list);
    _list.contentSize = CGSizeMake(_layout.list.w, _layout.listHeight);
    const size_t n = map ? 0 : _menu.rows().size();
    while (_rows.count < n) {
        MenuRowView* row = [[MenuRowView alloc] initWithFrame:CGRectZero];
        row.tag = row.slider.tag = NSInteger(_rows.count);
        [PressLog.shared follow:row];
        [row addTarget:self action:@selector(tapRow:) forControlEvents:UIControlEventTouchUpInside];
        [row.slider addTarget:self action:@selector(slideBegins:) forControlEvents:UIControlEventTouchDown];
        [row.slider addTarget:self action:@selector(slide:) forControlEvents:UIControlEventValueChanged];
        [row.slider addTarget:self action:@selector(slid:) forControlEvents:UIControlEventTouchUpInside | UIControlEventTouchUpOutside | UIControlEventTouchCancel];
        [_list addSubview:row];
        [_rows addObject:row];
    }
    for (size_t i = 0; i < _rows.count; ++i) {
        MenuRowView* row = _rows[i];
        row.hidden = i >= n;
        if (i < n) [row show:_menu.rows()[i] at:_layout.rows[i] text:_layout.text focus:_showsFocus && int(i) == _menu.focus()];
    }
    if (_alone && (map || NSUInteger(_alone.tag) >= n || !_menu.rows()[size_t(_alone.tag)].showsGame)) [self aside:nil];
    if (_alone) [self showAside];  // the rows have just been made as usual
    // Another page starts where its focus is.
    if (!_shown || _shownPage != _menu.page() || _shownTitle != _menu.title()) {
        _shown = YES, _shownPage = _menu.page(), _shownTitle = _menu.title();
        [_list setContentOffset:CGPointMake(0, _layout.scrollTo(_menu.focus(), 0)) animated:NO];
        if (_onPage) _onPage();
        UIAccessibilityPostNotification(UIAccessibilityScreenChangedNotification, _title);
    } else if (_list.contentOffset.y > std::max(0.0f, _layout.listHeight - _layout.list.h) && !_list.isTracking) {
        [_list setContentOffset:CGPointMake(0, std::max(0.0f, _layout.listHeight - _layout.list.h)) animated:NO];
    }
}

- (void)layTabs {
    while (_tabs.count < _menu.tabs().size()) {
        UIButton* b = [UIButton buttonWithType:UIButtonTypeCustom];
        b.tag = NSInteger(_tabs.count);
        b.layer.cornerRadius = 10;
        [b addTarget:self action:@selector(tapTab:) forControlEvents:UIControlEventTouchUpInside];
        [self addSubview:b];
        [_tabs addObject:b];
        [_tabsShown addObject:@""];
    }
    for (NSUInteger i = 0; i < _tabs.count; ++i) {
        UIButton* b = _tabs[i];
        b.hidden = i >= _menu.tabs().size();
        if (b.hidden) continue;
        const MenuPage page = _menu.tabs()[i];
        const BOOL on = int(i) == _menu.tab(), wide = _layout.tabs[i].w > 80;
        b.frame = rect(_layout.tabs[i]);
        // Only made anew when it is another one: a finger may be on it.
        NSString* const made = [NSString stringWithFormat:@"%d %d %d", int(page), on, wide];
        if ([_tabsShown[i] isEqualToString:made]) continue;
        _tabsShown[i] = made;
        b.backgroundColor = on ? accent() : UIColor.clearColor;
        UIButtonConfiguration* c = [UIButtonConfiguration plainButtonConfiguration];
        c.image = [UIImage systemImageNamed:@(Menu::tabSymbol(page))
                          withConfiguration:[UIImageSymbolConfiguration configurationWithPointSize:15 weight:UIImageSymbolWeightSemibold]];
        // Of one size, as the rows are: in the system's largest one the names ran into each other.
        c.attributedTitle = wide ? [[NSAttributedString alloc] initWithString:@(Menu::tabTitle(page)) attributes:@{NSFontAttributeName : [UIFont systemFontOfSize:17]}] : nil;
        c.titleLineBreakMode = NSLineBreakByTruncatingTail;
        c.imagePadding = 8;
        c.contentInsets = NSDirectionalEdgeInsetsMake(0, 8, 0, 4);
        c.baseForegroundColor = [UIColor colorWithWhite:1 alpha:on ? 1 : 0.8];
        b.configuration = c;
        b.titleLabel.adjustsFontSizeToFitWidth = YES;
        b.titleLabel.numberOfLines = 1;
        b.contentHorizontalAlignment = wide ? UIControlContentHorizontalAlignmentLeading : UIControlContentHorizontalAlignmentCenter;
        b.accessibilityLabel = @(Menu::tabTitle(page));
        b.accessibilityTraits = on ? UIAccessibilityTraitButton | UIAccessibilityTraitSelected : UIAccessibilityTraitButton;
    }
}

// The menu has followed already; the view does, and then the app.
- (void)done:(const MenuCommand&)command {
    const MenuCommand c = command;  // the menu may change under it
    [self refresh];
    if (c.kind != MenuCommand::Kind::None && _onCommand) _onCommand(c);
}

- (void)tapRow:(MenuRowView*)row { [self done:_menu.press(int(row.tag))]; }
- (void)tapTab:(UIButton*)b {
    _menu.pickTab(int(b.tag));
    [self refresh];
}
- (void)tapBack { [self done:_menu.back()]; }
- (void)tapClose { [self done:_menu.key(MenuKey::Close)]; }
- (void)slideBegins:(UISlider*)s {
    MenuRowView* const row = _rows[NSUInteger(s.tag)];
    row.sliding = YES;
    if (size_t(s.tag) < _menu.rows().size() && _menu.rows()[size_t(s.tag)].showsGame) [self aside:row];
}
- (void)slide:(UISlider*)s { [self done:_menu.slide(int(s.tag), s.value)]; }
- (void)slid:(UISlider*)s {
    _rows[NSUInteger(s.tag)].sliding = NO;
    if (_alone) [self aside:nil];
    dispatch_async(dispatch_get_main_queue(), ^{ [self setNeedsLayout]; });  // onto the step it stands for
}

// The order for VoiceOver. By where they are, the tabs on the left would come in between the rows.
- (NSArray*)accessibilityElements {
    NSMutableArray* all = [NSMutableArray arrayWithObject:_title];
    if (!_back.hidden) [all addObject:_back];
    for (UIButton* b in _tabs)
        if (!b.hidden) [all addObject:b];
    [all addObject:_pane.hidden ? _list : _pane];
    if (!_close.hidden) [all addObject:_close];
    return all;
}

// VoiceOver's gesture for the way back.
- (BOOL)accessibilityPerformEscape {
    if (!_menu.isOpen() || (!_menu.canGoBack() && !_menu.facts().playing)) return NO;
    [self done:_menu.back()];
    return YES;
}

- (void)key:(MenuKey)key {
    if (CACurrentMediaTime() < _from) return;
    if (!_pane.hidden) {
        constexpr float kStep = 70;
        switch (key) {
        case MenuKey::Up: return [_pane moveX:0 y:kStep];
        case MenuKey::Down: return [_pane moveX:0 y:-kStep];
        case MenuKey::Left: return [_pane moveX:kStep y:0];
        case MenuKey::Right: return [_pane moveX:-kStep y:0];
        case MenuKey::Accept: return [_pane zoomIn];
        default: break;
        }
    }
    const MenuPage page = _menu.page();
    const int before = _menu.focus();
    if (_alone && key != MenuKey::Left && key != MenuKey::Right) [self aside:nil];
    if (_pane.hidden && (key == MenuKey::Up || key == MenuKey::Down)) {
        const CGFloat now = _list.contentOffset.y, to = _layout.readOn(before, float(now), key == MenuKey::Down);
        if (std::fabs(to - now) > 0.5) return [_list setContentOffset:CGPointMake(0, to) animated:NO];
    }
    [self done:_menu.key(key)];
    if ((key == MenuKey::Left || key == MenuKey::Right) && _menu.isOpen() && _menu.page() == page) {
        const int at = _menu.focus();
        if (at >= 0 && NSUInteger(at) < _rows.count && size_t(at) < _menu.rows().size() && _menu.rows()[size_t(at)].showsGame) [self asideFor:_rows[NSUInteger(at)]];
    }
    // Nothing more to stand on that way, but perhaps to read.
    if ((key == MenuKey::Up || key == MenuKey::Down) && _menu.focus() == before) {
        const CGFloat most = std::max(0.0f, _layout.listHeight - _layout.list.h);
        return [_list setContentOffset:CGPointMake(0, std::clamp<CGFloat>(_list.contentOffset.y + (key == MenuKey::Up ? -80 : 80), 0, most)) animated:NO];
    }
    if (_menu.isOpen() && _menu.page() == page) {
        const CGFloat now = _list.contentOffset.y, to = _layout.scrollTo(_menu.focus(), float(now));
        if (std::fabs(to - now) > 0.5) [_list setContentOffset:CGPointMake(0, to) animated:NO];
    }
}

- (void)push:(CGPoint)stick dt:(float)dt {
    if (!_pane.hidden) return [_pane moveX:float(-stick.x) * 700 * dt y:float(stick.y) * 700 * dt];
    const CGFloat most = std::max(0.0f, _layout.listHeight - _layout.list.h);
    const CGFloat to = std::clamp<CGFloat>(_list.contentOffset.y - stick.y * 700 * dt, 0, most);
    [_list setContentOffset:CGPointMake(0, to) animated:NO];
}

- (void)setMapImage:(UIImage*)image map:(const AreaMap&)map marks:(const MapMarks&)marks {
    [_pane image:image map:map marks:marks miles:_menu.settings().miles(_menu.facts().miles)];
}

@end
