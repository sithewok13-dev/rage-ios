#include "engine/game/app/touch_layout.h"

#include <algorithm>

namespace rage::app {
namespace {

struct Place {
    float size, x, y;  // the middle, from the corner under the right thumb
};
// In the order of TouchButton.
constexpr Place kPlaces[kTouchButtons] = {
    {80, 58, 108}, {58, 52, 194},  {50, 146, 104}, {56, 36, 30},   {50, 114, 30}, {62, 196, 58}, {50, 136, 172}, {50, 208, 128}, {50, 196, 188},
    {42, 262, 150}, {42, 128, 230}, {46, 262, 94},  {42, 262, 206}, {44, 262, 38}, {62, 146, 104}, {62, 126, 36}, {58, 52, 194}, {66, 58, 66},   {66, 150, 66},
};
constexpr float kMargin = 14;
constexpr float kTextHeight = 80, kTextGap = 6;
constexpr float kTopButtons = 60;  // that much is theirs

}  // namespace

float touchSize(TouchButton b) { return kPlaces[int(b)].size; }

bool shownTogether(TouchButton a, TouchButton b) {
    const auto group = [](TouchButton t) { return t == TouchButton::Use ? 3 : t < TouchButton::Boost ? 1 : t < TouchButton::Accept ? 2 : 4; };
    const int g = group(a), h = group(b);
    // A vehicle has weapons too, can be repaired, and carries things to use on the way.
    const auto either = [](TouchButton t) { return t == TouchButton::Fire || t == TouchButton::Heal || t == TouchButton::Weapon || t == TouchButton::Throw || t == TouchButton::NextThrow; };
    if ((either(a) && h == 2) || (either(b) && g == 2)) return true;
    if (g == 4 || h == 4) return g == h;
    return g == h || g == 3 || h == 3;
}

TouchLayout layTouch(const TouchArea& area, float size, bool leftHanded, float stickRadius) {
    TouchLayout l;
    float wide = 0, high = 0;
    for (const Place& p : kPlaces) wide = std::max(wide, p.x + p.size / 2), high = std::max(high, p.y + p.size / 2);
    const float h = area.height - area.top - area.bottom - kMargin;
    // Half of the width belongs to the stick.
    const float room = std::min((h - kTopButtons) / high, (area.width / 2 - (leftHanded ? area.left : area.right) - kMargin) / wide);
    l.scale = std::max(0.4f, std::min(size, room));
    const float right = area.width - area.right - kMargin, left = area.left + kMargin, bottom = area.height - area.bottom - kMargin;
    for (int i = 0; i < kTouchButtons; ++i) {
        const Place& p = kPlaces[i];
        l.button[i].size = p.size * l.scale;
        l.button[i].middle = {leftHanded ? left + p.x * l.scale : right - p.x * l.scale, bottom - p.y * l.scale};
    }
    const float edge = stickRadius + 28;
    l.stick = {leftHanded ? area.width - area.right - edge : area.left + edge, area.height - area.bottom - edge};
    float free = area.width / 2;
    for (int i = 0; i < kTouchButtons; ++i) {
        const TouchLayout::Spot& b = l.button[i];
        if (b.middle.y + b.size / 2 < area.height - area.bottom - kTextHeight) continue;
        const float side = b.middle.x + (leftHanded ? b.size : -b.size) / 2;
        free = i == 0 ? side : leftHanded ? std::max(free, side) : std::min(free, side);
    }
    const float stick = l.stick.x + (leftHanded ? -stickRadius : stickRadius);
    l.textFrom = (leftHanded ? free : stick) + kTextGap, l.textTo = (leftHanded ? stick : free) - kTextGap;
    return l;
}

}  // namespace rage::app
