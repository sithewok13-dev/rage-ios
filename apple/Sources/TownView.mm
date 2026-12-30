#import "TownView.h"

#include <array>
#include <cmath>
#include <memory>

#include "engine/game/town/icons.h"

using namespace rage::game;

namespace {

NSString* str(const std::string& s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"";
}
CGRect rect(const Box& b) { return CGRectMake(b.x, b.y, b.w, b.h); }

UIColor* accent(void) { return [UIColor colorWithRed:0.78 green:0.36 blue:0.16 alpha:1]; }
UIColor* colour(Widget::Tone t) {
    switch (t) {
        case Widget::Tone::Dim: return [UIColor colorWithWhite:1 alpha:0.6];
        case Widget::Tone::Accent: return [UIColor colorWithRed:1 green:0.66 blue:0.38 alpha:1];
        case Widget::Tone::Good: return [UIColor colorWithRed:0.45 green:0.85 blue:0.5 alpha:1];
        case Widget::Tone::Bad: return [UIColor colorWithRed:1 green:0.48 blue:0.42 alpha:1];
        case Widget::Tone::Plain: break;
    }
    return UIColor.whiteColor;
}
UIFont* font(float size, int weight) {
    return [UIFont systemFontOfSize:size weight:weight > 1 ? UIFontWeightBold : weight > 0 ? UIFontWeightSemibold : UIFontWeightRegular];
}
bool same(const Widget& a, const Widget& b) {
    return a.kind == b.kind && a.tone == b.tone && a.at.x == b.at.x && a.at.y == b.at.y && a.at.w == b.at.w && a.at.h == b.at.h && a.scrolls == b.scrolls && a.text == b.text && a.detail == b.detail && a.side == b.side &&
           a.picture == b.picture && a.size == b.size && a.weight == b.weight && a.align == b.align && a.lines == b.lines && a.enabled == b.enabled && a.chosen == b.chosen && a.edged == b.edged && a.value == b.value && a.hint == b.hint;
}
bool forTouch(const Widget& w) { return w.kind == Widget::Kind::Button || w.kind == Widget::Kind::Row || w.kind == Widget::Kind::Tab || w.kind == Widget::Kind::Tile; }

}  // namespace

// ---- One widget.

@interface TownItem : UIControl
@end

@implementation TownItem {
@public
    Widget _shown;
    BOOL _focus;
    UILabel* _edge;
    UILabel* _text;
    UILabel* _detail;
    UILabel* _side;
    UILabel* _hint;
    UIImageView* _picture;
}

- (UILabel*)label:(UILabel* __strong*)which {
    if (!*which) {
        UILabel* l = [UILabel new];
        l.adjustsFontSizeToFitWidth = YES;
        l.minimumScaleFactor = 0.7;
        [self addSubview:l];
        *which = l;
    }
    (*which).hidden = NO;
    return *which;
}

- (void)place:(const Widget&)w image:(UIImage*)image {
    _shown = w;
    using Kind = Widget::Kind;
    const CGFloat width = w.at.w, height = w.at.h;
    self.frame = rect(w.at);
    self.userInteractionEnabled = forTouch(w);
    self.enabled = w.enabled || w.kind == Kind::Row;
    for (UIView* v in self.subviews) v.hidden = YES;
    self.layer.cornerCurve = kCACornerCurveContinuous;
    self.layer.cornerRadius = 0;
    self.backgroundColor = nil;
    self.alpha = 1;

    if (w.kind == Kind::Card) {
        self.layer.cornerRadius = 14;
        self.backgroundColor = [UIColor colorWithWhite:1 alpha:0.07];
    } else if (w.kind == Kind::Bar) {
        self.layer.cornerRadius = std::min(width, height) / 2;
        self.backgroundColor = [UIColor colorWithRed:0.62 green:0.47 blue:0.38 alpha:1];
    } else if (w.kind == Kind::Text) {
        UILabel* l = [self label:&_text];
        l.text = str(w.text), l.font = font(w.size, w.weight), l.textColor = colour(w.tone), l.numberOfLines = w.lines;
        l.textAlignment = w.align < 0 ? NSTextAlignmentLeft : w.align > 0 ? NSTextAlignmentRight : NSTextAlignmentCenter;
        l.frame = self.bounds;
        // A long text begins at the top, a line sits in the middle.
        if (w.lines > 3) {
            const CGSize s = [l sizeThatFits:CGSizeMake(width, height)];
            l.frame = CGRectMake(0, 0, width, std::min(s.height, height));
        }
        if (w.edged) {
            // The same letters below, only as thick outlines (a share of the size, in percent; half of it lies outside).
            UILabel* e = [self label:&_edge];
            e.attributedText = [[NSAttributedString alloc] initWithString:l.text attributes:@{NSFontAttributeName : l.font, NSStrokeWidthAttributeName : @24, NSStrokeColorAttributeName : UIColor.blackColor}];
            e.textAlignment = l.textAlignment, e.numberOfLines = l.numberOfLines, e.frame = l.frame;
            [self sendSubviewToBack:e];
        }
    } else if (w.kind == Kind::Picture || w.kind == Kind::Symbol) {
        [self pictureIn:self.bounds image:image tone:w.tone];
    } else if (w.kind == Kind::Tile) {
        // The corners of the pictures are round.
        [self pictureIn:self.bounds image:image tone:Widget::Tone::Plain];
        self.layer.cornerRadius = std::max(4.0, width * 0.07);
        if (!image) self.backgroundColor = [UIColor colorWithWhite:1 alpha:0.12];
        self.alpha = w.tone == Widget::Tone::Dim ? 0.45 : 1;
    } else if (w.kind == Kind::Row) {
        self.layer.cornerRadius = 10;
        self.backgroundColor = w.chosen ? [accent() colorWithAlphaComponent:0.4] : [UIColor colorWithWhite:1 alpha:0.05];
        self.alpha = w.enabled ? 1 : 0.55;
        [self pictureIn:CGRectMake(8, (height - 40) / 2, 40, 40) image:image tone:Widget::Tone::Plain];
        UILabel* side = [self label:&_side];
        side.text = str(w.side), side.font = font(15, 1), side.textColor = colour(w.tone), side.textAlignment = NSTextAlignmentRight;
        const CGFloat need = w.side.empty() ? 0 : std::min(CGFloat(std::ceil([side sizeThatFits:CGSizeMake(CGFLOAT_MAX, height)].width)), width * CGFloat(0.4));
        side.frame = CGRectMake(width - 12 - need, 0, need, height);
        const CGFloat left = 58, room = width - left - 20 - need;
        UILabel* title = [self label:&_text];
        title.text = str(w.text), title.font = font(w.size, w.weight), title.textColor = UIColor.whiteColor, title.textAlignment = NSTextAlignmentLeft;
        title.frame = w.detail.empty() ? CGRectMake(left, 0, room, height) : CGRectMake(left, 8, room, 21);
        if (!w.detail.empty()) {
            UILabel* detail = [self label:&_detail];
            detail.text = str(w.detail), detail.font = font(13, 0), detail.textColor = colour(Widget::Tone::Dim);
            detail.frame = CGRectMake(left, 29, room, 17);
        }
    } else {
        const bool tab = w.kind == Kind::Tab;
        const CGRect face = tab ? CGRectMake(3, 5, width - 6, height - 10) : self.bounds;
        self.layer.cornerRadius = 12;
        if (tab) self.backgroundColor = w.chosen ? [UIColor colorWithWhite:1 alpha:0.2] : nil;
        else self.backgroundColor = w.tone == Widget::Tone::Accent && w.enabled ? accent() : [UIColor colorWithWhite:1 alpha:0.14];
        self.alpha = w.enabled ? 1 : 0.5;
        if (!w.picture.empty()) {
            const CGFloat s = 20;
            [self pictureIn:CGRectMake((width - s) / 2, (height - s) / 2, s, s) image:image tone:Widget::Tone::Plain];
        } else {
            UILabel* l = [self label:&_text];
            l.text = str(w.text), l.font = font(w.size, w.weight), l.textAlignment = NSTextAlignmentCenter;
            l.textColor = tab && !w.chosen ? colour(Widget::Tone::Dim) : UIColor.whiteColor;
            l.frame = CGRectInset(face, 10, 0);
        }
    }
    [self showFocus:_focus pad:NO];

    self.isAccessibilityElement = w.kind == Kind::Text || (w.kind == Kind::Symbol && !w.text.empty()) || forTouch(w);
    NSMutableArray<NSString*>* spoken = [NSMutableArray array];
    for (const std::string* s : {&w.text, &w.detail, &w.side})
        if (!s->empty()) [spoken addObject:str(*s)];
    self.accessibilityLabel = [spoken componentsJoinedByString:@", "];
    self.accessibilityIdentifier = str(w.id);
    self.accessibilityTraits = (forTouch(w) ? UIAccessibilityTraitButton : UIAccessibilityTraitStaticText) | (w.chosen ? UIAccessibilityTraitSelected : 0) | (w.enabled ? 0 : UIAccessibilityTraitNotEnabled);
}

- (void)pictureIn:(CGRect)r image:(UIImage*)image tone:(Widget::Tone)tone {
    if (!_picture) {
        _picture = [UIImageView new];
        _picture.contentMode = UIViewContentModeScaleAspectFit;
        [self addSubview:_picture];
    }
    _picture.hidden = NO;
    _picture.frame = r;
    _picture.image = image;
    _picture.tintColor = colour(tone);
}

// A ring around what the controller is on, and the buttons' names.
- (void)showFocus:(BOOL)on pad:(BOOL)pad {
    [self showFocus:on pad:pad kind:rage::app::PadKind::Xbox];
}
- (void)showFocus:(BOOL)on pad:(BOOL)pad kind:(rage::app::PadKind)kind {
    _focus = on;
    self.layer.borderWidth = on ? 2.5 : 0;
    self.layer.borderColor = UIColor.whiteColor.CGColor;
    if (_shown.kind == Widget::Kind::Tile && !on && (_shown.chosen || (_shown.tone != Widget::Tone::Plain && _shown.tone != Widget::Tone::Dim))) {
        self.layer.borderWidth = _shown.chosen ? 4 : 2.5;
        self.layer.borderColor = colour(_shown.chosen ? Widget::Tone::Good : _shown.tone).CGColor;
    }
    const bool named = pad && !_shown.hint.empty();
    // On a small button it takes the place of the symbol.
    const bool instead = _shown.kind == Widget::Kind::Button && !_shown.picture.empty() && _shown.id != "close";
    if (instead && _picture) _picture.hidden = named;
    if (!named) {
        _hint.hidden = YES;
        return;
    }
    UILabel* l = [self label:&_hint];
    l.text = str(rage::app::padMark(_shown.hint, kind)), l.font = font(12, 2), l.textAlignment = NSTextAlignmentCenter;
    l.textColor = UIColor.blackColor, l.backgroundColor = [UIColor colorWithWhite:1 alpha:0.85];
    l.layer.cornerRadius = 10, l.clipsToBounds = YES;
    l.frame = CGRectMake(instead ? (_shown.at.w - 20) / 2 : 10, (_shown.at.h - 20) / 2, 20, 20);
}

- (void)setHighlighted:(BOOL)highlighted {
    [super setHighlighted:highlighted];
    self.transform = highlighted ? CGAffineTransformMakeScale(0.97, 0.97) : CGAffineTransformIdentity;
}
@end

// ---- The page.

@implementation TownView {
    UIScrollView* _scroll;
    NSMutableDictionary<NSString*, TownItem*>* _items;
    NSMutableDictionary<NSString*, UIImage*>* _images;
    NSMutableSet<NSString*>* _asked;
    dispatch_queue_t _reader;
    std::shared_ptr<IconReader> _icons;  // only touched on _reader
    NSString* _folder;

    Screen* _screen;  // only for comparing and while show: runs
    Page _page;
    BOOL _dirty, _moved;
    std::vector<std::string> _pressed;
    BOOL _padShown;
    UIImpactFeedbackGenerator* _tap;

    // The controller.
    std::array<bool, 10> _down;
    float _repeat;
    int _way;
}

- (instancetype)initWithFrame:(CGRect)frame {
    if ((self = [super initWithFrame:frame])) {
        UIVisualEffectView* back = [[UIVisualEffectView alloc] initWithEffect:[UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemMaterialDark]];
        back.frame = self.bounds;
        back.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        [self addSubview:back];
        _scroll = [UIScrollView new];
        _scroll.delaysContentTouches = NO;
        _scroll.alwaysBounceVertical = YES;
        _scroll.indicatorStyle = UIScrollViewIndicatorStyleWhite;
        _scroll.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
        [self addSubview:_scroll];
        _items = [NSMutableDictionary dictionary];
        _images = [NSMutableDictionary dictionary];
        _asked = [NSMutableSet set];
        _reader = dispatch_queue_create("pictures of things", dispatch_queue_attr_make_with_qos_class(nil, QOS_CLASS_USER_INITIATED, 0));
        _tap = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];
        self.overrideUserInterfaceStyle = UIUserInterfaceStyleDark;
        self.accessibilityViewIsModal = YES;
        self.hidden = YES;
        _way = -1;
    }
    return self;
}

- (void)setGameFolder:(NSString*)folder {
    if (!folder || [folder isEqualToString:_folder]) return;
    _folder = [folder copy];
    [self forgetPictures];
    const std::string path = folder.fileSystemRepresentation;
    dispatch_async(_reader, ^{
        auto icons = std::make_shared<IconReader>();
        std::string error;
        self->_icons = icons->open(path, error) ? icons : nullptr;
    });
}

- (void)forgetPictures {
    [_images removeAllObjects];
    [_asked removeAllObjects];
}

// VoiceOver's gesture for the way back.
- (BOOL)accessibilityPerformEscape {
    if (!_page.find("close")) return NO;
    _pressed.push_back("close");
    return YES;
}

- (BOOL)showing {
    return !self.hidden;
}

- (void)layoutSubviews {
    [super layoutSubviews];
    _dirty = YES;
}
- (void)safeAreaInsetsDidChange {
    [super safeAreaInsetsDidChange];
    _dirty = YES;
}

// Of the system, or of the game. The latter come when they have been read.
- (UIImage*)imageFor:(const Widget&)w {
    if (w.picture.empty()) return nil;
    NSString* name = str(w.picture);
    if (UIImage* known = _images[name]) return known;
    const bool symbol = w.kind == Widget::Kind::Symbol || w.kind == Widget::Kind::Button;
    if (symbol) {
        UIImage* i = [UIImage systemImageNamed:name];
        if (i) _images[name] = i;
        return i;
    }
    if ([_asked containsObject:name]) return nil;
    [_asked addObject:name];
    const std::string material = w.picture;
    NSString* folder = _folder;
    __weak TownView* weak = self;
    dispatch_async(_reader, ^{
        TownView* me = weak;
        Icon icon;
        std::string error;
        if (!me || !me->_icons || !me->_icons->read(material, icon, error)) return;
        CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        NSData* bytes = [NSData dataWithBytes:icon.rgba.data() length:icon.rgba.size()];
        CGDataProviderRef from = CGDataProviderCreateWithCFData((__bridge CFDataRef)bytes);
        CGImageRef image = CGImageCreate(size_t(icon.width), size_t(icon.height), 8, 32, size_t(icon.width) * 4, space, CGBitmapInfo(kCGImageAlphaLast), from, nullptr, true, kCGRenderingIntentDefault);
        UIImage* made = image ? [UIImage imageWithCGImage:image] : nil;
        CGImageRelease(image);
        CGDataProviderRelease(from);
        CGColorSpaceRelease(space);
        if (!made) return;
        dispatch_async(dispatch_get_main_queue(), ^{
            TownView* view = weak;
            if (!view || ![view->_folder isEqualToString:folder]) return;
            view->_images[name] = made;
            view->_dirty = view->_moved = YES;
        });
    });
    return nil;
}

- (void)setPadKind:(rage::app::PadKind)kind {
    if (kind != _padKind) _padKind = kind, _dirty = YES;
}

- (void)itemPressed:(TownItem*)item {
    self.usingPad = NO;
    if (self.onTouch) self.onTouch();
    // The screen may be gone by now; the next frame knows.
    _pressed.push_back(item->_shown.id);
    [_tap impactOccurred];
}

- (void)readPad:(GCExtendedGamepad*)pad screen:(Screen*)screen dt:(float)dt {
    if (!pad) return;
    const float x = pad.leftThumbstick.xAxis.value, y = pad.leftThumbstick.yAxis.value;
    const bool across = std::fabs(x) > std::fabs(y);
    const std::array<bool, 10> now = {
        pad.dpad.up.isPressed || (!across && y > 0.55f),    pad.dpad.down.isPressed || (!across && y < -0.55f),
        pad.dpad.left.isPressed || (across && x < -0.55f),  pad.dpad.right.isPressed || (across && x > 0.55f),
        bool(pad.buttonA.isPressed), bool(pad.buttonB.isPressed), bool(pad.buttonX.isPressed), bool(pad.buttonY.isPressed), bool(pad.leftShoulder.isPressed), bool(pad.rightShoulder.isPressed)};
    for (int i = 0; i < 10; ++i) {
        bool act = now[size_t(i)] && !_down[size_t(i)];
        // A direction that is held goes on.
        if (i < 4 && act) _way = i, _repeat = 0.4f;
        else if (i == _way && now[size_t(i)] && (_repeat -= dt) <= 0) act = true, _repeat = 0.1f;
        _down[size_t(i)] = now[size_t(i)];
        if (!act) continue;
        self.usingPad = YES;
        screen->key(PadKey(i));
        _dirty = YES;
        [self apply:screen];  // the next key goes by what this one made
    }
    if (_way >= 0 && !now[size_t(_way)]) _way = -1;
}

- (void)show:(Screen*)screen pad:(GCExtendedGamepad*)pad dt:(float)dt {
    if (!screen) {
        if (_screen) {
            _screen = nullptr;
            _pressed.clear();
            [UIView animateWithDuration:0.15 animations:^{ self.alpha = 0; } completion:^(BOOL) { if (!self->_screen) self.hidden = YES; }];
        }
        return;
    }
    if (screen != _screen) {
        _screen = screen;
        _dirty = YES;
        _down.fill(true);  // what is held from before counts once it was let go
        _way = -1;
        _scroll.contentOffset = CGPointZero;
        [_tap prepare];
        self.hidden = NO;
        [UIView animateWithDuration:0.15 animations:^{ self.alpha = 1; }];
        UIAccessibilityPostNotification(UIAccessibilityScreenChangedNotification, self);
    }
    for (const std::string& id : _pressed) screen->press(id), _dirty = YES;
    _pressed.clear();
    [self readPad:pad screen:screen dt:dt];
    // One more page after it has come to rest.
    const bool moving = screen->moving();
    if (_dirty || moving || _moved || _padShown != _usingPad) [self apply:screen];
    _moved = moving;
}

- (void)apply:(Screen*)screen {
    _dirty = NO;
    const CGSize size = self.bounds.size;
    if (size.width < 100 || size.height < 100) return;
    const UIEdgeInsets safe = self.safeAreaInsets;
    const Page page = screen->page({float(size.width), float(size.height), float(safe.left), float(safe.top), float(safe.right), float(safe.bottom)});
    _scroll.hidden = page.list.h <= 0;
    _scroll.frame = rect(page.list);
    _scroll.contentSize = CGSizeMake(page.list.w, page.listHeight);
    NSMutableSet<NSString*>* gone = [NSMutableSet setWithArray:_items.allKeys];
    // For VoiceOver in the order of the page. By where they are, what stands beside the list would come in between its rows.
    NSMutableArray* const spoken = [NSMutableArray array];
    for (const Widget& w : page.widgets) {
        NSString* key = str(w.id);
        [gone removeObject:key];
        TownItem* item = _items[key];
        UIView* parent = w.scrolls ? _scroll : self;
        UIImage* image = [self imageFor:w];
        const bool fresh = !item;
        if (fresh) {
            item = [TownItem new];
            [item addTarget:self action:@selector(itemPressed:) forControlEvents:w.quick ? UIControlEventTouchDown : UIControlEventTouchUpInside];
            _items[key] = item;
        }
        if (item.superview != parent) [parent addSubview:item];
        if (fresh || !same(item->_shown, w) || item->_picture.image != image) {
            item.transform = CGAffineTransformIdentity;
            [item place:w image:image];
        }
        [item showFocus:_usingPad && page.focus == w.id pad:_usingPad kind:_padKind];
        if (w.scrolls ? ![spoken containsObject:_scroll] : item.isAccessibilityElement) [spoken addObject:w.scrolls ? _scroll : item];
    }
    if (![self.accessibilityElements isEqualToArray:spoken]) self.accessibilityElements = spoken;
    for (NSString* key in gone) {
        [_items[key] removeFromSuperview];
        [_items removeObjectForKey:key];
    }
    // Cards lie below what is on them, whichever came first.
    for (const Widget& w : page.widgets)
        if (w.kind == Widget::Kind::Card) [self insertSubview:_items[str(w.id)] atIndex:1];
    if (page.focus != _page.focus || _padShown != _usingPad)
        if (const Widget* f = page.find(page.focus); f && f->scrolls && _usingPad) [_scroll scrollRectToVisible:CGRectInset(rect(f->at), 0, -30) animated:YES];
    _padShown = _usingPad;
    _page = page;
}

@end
