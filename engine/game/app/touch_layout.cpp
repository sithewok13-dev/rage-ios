#include "engine/game/app/touch_layout.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace rage::app {
namespace {

struct Place {
    float size, x, y;  // the middle, from the corner under the right thumb
};
// In the order of TouchButton.
constexpr Place kPlaces[kTouchButtons] = {
    {80, 58, 108}, {58, 52, 194},  {50, 146, 104}, {56, 36, 30},   {50, 114, 30}, {62, 196, 58}, {50, 136, 172}, {50, 208, 128}, {50, 196, 188},
    {44, 262, 150}, {44, 128, 230}, {46, 262, 94},  {44, 262, 206}, {44, 262, 38}, {62, 146, 104}, {62, 126, 36}, {58, 52, 194}, {66, 58, 66},   {66, 150, 66},
};
constexpr float kMargin = 14;
constexpr float kTextHeight = 80, kTextGap = 6;
constexpr float kTopButtons = 60;  // that much is theirs
constexpr float kFingertip = 44;
constexpr double kHop = 0.35;      // seconds from one button to the next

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
    l.area = area, l.leftHanded = leftHanded, l.stickRadius = stickRadius;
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
    float free = leftHanded ? area.left : area.width - area.right;
    for (int i = 0; i < kTouchButtons; ++i) {
        const TouchLayout::Spot& b = l.button[i];
        if (b.middle.y + b.size / 2 < area.height - area.bottom - kTextHeight) continue;
        const float side = b.middle.x + (leftHanded ? b.size : -b.size) / 2;
        free = leftHanded ? std::max(free, side) : std::min(free, side);
    }
    const float stick = l.stick.x + (leftHanded ? -stickRadius : stickRadius);
    l.textFrom = (leftHanded ? free : stick) + kTextGap, l.textTo = (leftHanded ? stick : free) - kTextGap;
    return l;
}

TouchShown touchShown(const game::HudState& hud) {
    TouchShown shown{};
    const auto set = [&](std::initializer_list<TouchButton> all, bool on) {
        for (const TouchButton b : all) shown[size_t(b)] = on;
    };
    using B = TouchButton;
    // While he steers a bomb car the trigger sets it off.
    const bool foot = !hud.rise.on && !hud.driving && !hud.offer && !hud.film && !hud.remote, gun = foot && !hud.fists;
    const bool stands = foot && !hud.seated;
    const bool drives = hud.driving && !hud.offer && !hud.film, armed = drives && hud.vehicleWeapons > 0;
    set({B::Fire}, foot || armed || (hud.remote && !hud.film));
    set({B::Jump, B::Crouch}, stands);
    set({B::Aim, B::Reload, B::Melee}, gun);
    set({B::Use}, !hud.offer && !hud.rise.on && !hud.prompt.empty());
    set({B::Heal}, drives ? hud.repairs > 0 && hud.vehicleHealth < hud.vehicleMaxHealth : foot && hud.bandages > 0 && hud.health < hud.maxHealth);
    set({B::Weapon}, drives ? hud.vehicleWeapons > 1 : foot && hud.weapons > 1);
    set({B::Throw}, (foot || drives) && hud.throwables > 0);
    set({B::NextThrow}, (foot || drives) && hud.throwableKinds > 1);
    set({B::Ammo}, gun && hud.ammoKinds > 1);
    set({B::Scope}, gun && hud.scope && hud.scopeLevels > 1);
    set({B::Gadget}, stands && hud.gadgets > 0);
    set({B::Boost}, drives || (hud.remote && hud.remoteBoost && !hud.film));
    set({B::Handbrake}, drives || (hud.remote && hud.remoteHandbrake && !hud.film));
    set({B::Recover}, hud.driving && hud.stuck && !hud.film);
    set({B::Accept, B::Decline}, hud.offer);
    return shown;
}

int touchAt(const TouchLayout& layout, const TouchShown& shown, Vec2 p) {
    int best = -1;
    float least = 1e9f;
    for (int i = 0; i < kTouchButtons; ++i) {
        const TouchLayout::Spot& s = layout.button[i];
        const float half = std::max(s.size, kFingertip) / 2;
        const Vec2 d = p - s.middle;
        if (!shown[size_t(i)] || std::fabs(d.x) > half || std::fabs(d.y) > half) continue;
        if (const float off = length(d) - s.size / 2; off < least) least = off, best = i;
    }
    return best;
}

TextPlace besideButtons(const TouchLayout& l, const TouchShown& shown, TextPlace wanted, float top, float bottom) {
    // As if the buttons were at the right.
    const float width = l.area.width;
    const auto turned = [&](float x) { return l.leftHanded ? width - x : x; };
    float most = width;
    for (int i = 0; i < kTouchButtons; ++i) {
        const TouchLayout::Spot& s = l.button[i];
        if (shown[size_t(i)] && s.middle.y + s.size / 2 > top && s.middle.y - s.size / 2 < bottom) most = std::min(most, turned(s.middle.x) - s.size / 2 - kTextGap);
    }
    float x = l.leftHanded ? width - wanted.x - wanted.width : wanted.x;
    if (x + wanted.width <= most) return wanted;
    float least = (l.leftHanded ? l.area.right : l.area.left) + kMargin;
    if (l.stick.y - l.stickRadius < bottom && l.stick.y + l.stickRadius > top) least = std::max(least, turned(l.stick.x) + l.stickRadius + kTextGap);
    x = std::max(most - wanted.width, least);
    const float w = std::max(0.0f, std::min(wanted.width, most - x));
    return {l.leftHanded ? width - x - w : x, w};
}

LowerPlaces lowerPlaces(float from, float to, float middle) {
    constexpr float kBar = 120, kAmmo = 110, kLeft = 100, kGap = 6, kUnder = 20;  // the bar reaches a little under the number
    const float all = kLeft + kAmmo;
    float x = middle - kLeft;
    if (to <= from) return {{x, kBar}, {middle, kAmmo}};
    const float room = to - from;
    if (room >= all) {
        x = clampf(x, from, to - all);
        return {{x, kBar}, {x + kLeft, kAmmo}};
    }
    const float ammo = std::min(kAmmo, room * 0.54f);
    // Less and less under it, as the number fills more of its place.
    const float under = (kUnder + kGap) * clampf((room - 150) / (all - 150), 0, 1) - kGap;
    return {{from, room - ammo + under}, {to - ammo, ammo}};
}

int TouchHolds::slot(TouchButton b) { return b == TouchButton::Aim ? 0 : b == TouchButton::Crouch ? 1 : b == TouchButton::Boost ? 2 : -1; }

void TouchHolds::down(TouchButton b, double now) {
    if (const int i = slot(b); i >= 0) holds_[i] = {};
    if (b != TouchButton::Fire) return;
    for (Hold& h : holds_) h.kept = now - h.left < kHop;
}

void TouchHolds::up(TouchButton b, double now) {
    if (const int i = slot(b); i >= 0) holds_[i] = {now, false};
    if (b != TouchButton::Fire) return;
    // The next shot may be a press of its own.
    for (Hold& h : holds_)
        if (h.kept) h = {now, false};
}

void TouchHolds::stick(bool atEnd) {
    // Only the push counts: who walks ahead all the time may still be on the way to the trigger.
    if (atEnd && !atEnd_)
        for (Hold& h : holds_)
            if (!h.kept) h = {};
    atEnd_ = atEnd;
}

bool TouchHolds::goesOn(TouchButton b, double now) const {
    const int i = slot(b);
    if (i < 0) return false;
    // The boost costs something, so it does not go on over the gap.
    return holds_[i].kept || (b != TouchButton::Boost && now - holds_[i].left < kHop);
}

}  // namespace rage::app
