#include "engine/game/app/menu_layout.h"

#include <algorithm>
#include <cmath>

namespace rage::app {
namespace {

constexpr float kTabWidth = 148, kNarrowTab = 60, kTabHeight = 46, kHead = 48, kPad = 16, kGap = 6;
constexpr float kAround = 18, kLittle = 12;  // above and below the words of a row, together; the second where that spares the scrolling

MenuLayout lay(const Menu& menu, const TouchArea& a, const TextHeight& height, float text, float around) {
    MenuLayout l;
    l.text = text;
    // A large screen keeps the card at a size that is easy to read.
    const float w = std::min(a.width - a.left - a.right - 16, 900.0f), h = std::min(a.height - a.top - a.bottom - 16, 640.0f);
    l.card = {a.left + (a.width - a.left - a.right - w) / 2, a.top + (a.height - a.top - a.bottom - h) / 2, w, h};
    const int tabs = int(menu.tabs().size());
    // Without the words where it is narrow.
    const float tabWidth = w < 620 ? kNarrowTab : kTabWidth;
    const float tabHeight = std::min(kTabHeight, (h - 2 * kPad) / float(std::max(tabs, 1)) - kGap);
    for (int i = 0; i < tabs; ++i) l.tabs.push_back({l.card.x + 10, l.card.y + kPad + float(i) * (tabHeight + kGap), tabWidth - 10, tabHeight});
    const float left = l.card.x + tabWidth + 14, right = l.card.right() - 14;
    l.back = {left, l.card.y + 8, menu.canGoBack() ? 44.0f : 0, kHead - 8};
    l.close = {right - 44, l.card.y + 8, menu.facts().playing ? 44.0f : 0, kHead - 8};
    l.title = {l.back.right() + 4, l.card.y + 8, l.close.x - l.back.right() - 8, kHead - 8};
    l.list = {left, l.card.y + kHead + 4, right - left, h - kHead - 14};

    float y = 0;
    for (const MenuRow& r : menu.rows()) {
        MenuLayout::Row row;
        const float inner = l.list.w - 2 * kPad;
        if (r.kind == MenuRow::Kind::Map) {
            row.box = {0, 0, l.list.w, l.list.h};
            l.rows.push_back(row);
            y = l.list.h;
            break;
        }
        if (r.kind == MenuRow::Kind::Heading) {
            y += l.rows.empty() ? 0 : 10;
            const float high = std::ceil(24 * text);
            row.box = {0, y, l.list.w, high};
            row.title = {kPad, y, inner, high};
            l.rows.push_back(row);
            y += high + 4;
            continue;
        }
        const bool slider = r.kind == MenuRow::Kind::Slider;
        // At the right: what it is set to, or the mark of what it does.
        float side = 0;
        if (slider) side = 60;
        else if (r.kind == MenuRow::Kind::Toggle) side = 56;
        else if (r.kind == MenuRow::Kind::Choice) side = 150;
        else if (r.kind == MenuRow::Kind::Open) side = r.value.empty() ? 24 : 130;
        else if (!r.value.empty()) side = 110;
        else if (r.on) side = 28;
        // A longer word gets more room, or it would be written small. What follows is its mark.
        if (!r.value.empty() && r.kind != MenuRow::Kind::Toggle) {
            const float letters = float(std::count_if(r.value.begin(), r.value.end(), [](char c) { return (uint8_t(c) & 0xc0) != 0x80; }));
            const bool mark = r.on || r.kind == MenuRow::Kind::Open || r.kind == MenuRow::Kind::Choice;
            side = std::max(side, std::min(letters * MenuLayout::kValueSize * 0.56f + (mark ? 24.0f : 0.0f), inner * 0.38f));
        }
        if (r.kind != MenuRow::Kind::Toggle) side = std::min(side * text, std::max(side, inner * 0.38f));
        const float bar = slider ? std::max(120.0f, inner * 0.42f) : 0;
        const float words = inner - side - (side > 0 ? 10 : 0) - (bar > 0 ? bar + 14 : 0);
        const float titleHeight = r.title.empty() ? 0 : height(r.title, MenuLayout::kTitleSize * text, r.kind != MenuRow::Kind::Text, words);
        const float detailHeight = r.detail.empty() ? 0 : height(r.detail, MenuLayout::kDetailSize * text, false, words);
        const float between = titleHeight > 0 && detailHeight > 0 ? 3 : 0;
        const float content = titleHeight + between + detailHeight;
        // Easy to hit, if there is something to hit.
        const float box = std::max(r.kind == MenuRow::Kind::Text ? 34.0f : 48.0f, content + around);
        row.box = {0, y, l.list.w, box};
        const float top = y + (box - content) / 2;
        row.title = {kPad, top, words, titleHeight};
        row.detail = {kPad, top + titleHeight + between, words, detailHeight};
        row.value = {l.list.w - kPad - side, y, side, box};
        if (bar > 0) row.bar = {row.value.x - 14 - bar, y, bar, box};
        l.rows.push_back(row);
        y += box + kGap;
    }
    l.listHeight = std::max(0.0f, y - (l.rows.empty() || menu.rows().back().kind == MenuRow::Kind::Map ? 0 : kGap));
    return l;
}

}  // namespace

MenuLayout layMenu(const Menu& menu, const TouchArea& a, const TextHeight& height, float text) {
    MenuLayout l = lay(menu, a, height, text, kAround);
    // Only where a tap begins at once what the page is about, and where no row changes its height: elsewhere all would jump.
    if (menu.page() != MenuPage::NewDifficulty || l.listHeight <= l.list.h) return l;
    MenuLayout closer = lay(menu, a, height, text, kLittle);
    return closer.listHeight <= closer.list.h ? closer : l;
}

float MenuLayout::scrollTo(int row, float now) const {
    const float most = std::max(0.0f, listHeight - list.h);
    if (row < 0 || row >= int(rows.size())) return clampf(now, 0, most);
    const MenuBox& b = rows[size_t(row)].box;
    const float margin = std::min(40.0f, std::max(0.0f, (list.h - b.h) / 2));
    // A row that is higher than the window shows from its top.
    float at = now;
    if (b.bottom() + margin > at + list.h) at = b.bottom() + margin - list.h;
    if (b.y - margin < at) at = b.y - margin;
    return clampf(at, 0, most);
}

float MenuLayout::readOn(int row, float now, bool down) const {
    if (row < 0 || row >= int(rows.size()) || rows[size_t(row)].box.h <= list.h) return now;
    const MenuBox& b = rows[size_t(row)].box;
    const float step = list.h * 0.6f;
    return down ? std::max(now, std::min(now + step, b.bottom() - list.h)) : std::min(now, std::max(now - step, b.y));
}

bool MenuLayout::seen(int row, float now) const {
    if (row < 0 || row >= int(rows.size())) return false;
    const MenuBox& b = rows[size_t(row)].box;
    const float part = std::min(16.0f, b.h / 2);
    return b.bottom() - part >= now && b.y + part <= now + list.h;
}

float MenuLayout::byKey(Menu& menu, bool down, float now) const {
    if (const float to = readOn(menu.focus(), now, down); std::fabs(to - now) > 0.5f) return to;
    Menu next = menu;
    next.key(down ? MenuKey::Down : MenuKey::Up);
    if (next.focus() != menu.focus()) {
        const float to = scrollTo(next.focus(), now);
        // More lies between the two than the window shows: that is read first.
        if (down ? to > now + list.h : to < now - list.h) return now + (down ? list.h : -list.h) * 0.85f;
        menu = std::move(next);
        return to;
    }
    // Nothing more to stand on that way, but perhaps to read.
    return clampf(now + (down ? 80.0f : -80.0f), 0, std::max(0.0f, listHeight - list.h));
}

float MapView::least() const { return std::max(1e-3f, std::min(window_.x / map_.x, window_.y / map_.y)); }

void MapView::show(Vec2 mapSize, Vec2 window, Vec2 middle) {
    map_ = {std::max(1.0f, mapSize.x), std::max(1.0f, mapSize.y)}, window_ = {std::max(1.0f, window.x), std::max(1.0f, window.y)};
    middle_ = middle;
    scale_ = std::max(window_.x / map_.x, window_.y / map_.y);  // no empty space
    clamp();
}

void MapView::resize(Vec2 window) {
    window_ = {std::max(1.0f, window.x), std::max(1.0f, window.y)};
    clamp();
}

void MapView::clamp() {
    scale_ = std::clamp(scale_, least(), std::max(least(), 3.0f));
    for (float Vec2::*axis : {&Vec2::x, &Vec2::y}) {
        const float half = window_.*axis / 2 / scale_;
        middle_.*axis = 2 * half >= map_.*axis ? map_.*axis / 2 : clampf(middle_.*axis, half, map_.*axis - half);
    }
}

void MapView::move(Vec2 by) {
    middle_ = middle_ - by * (1 / scale_);
    clamp();
}

void MapView::zoom(float times, Vec2 around) {
    if (!(times > 0)) return;
    const Vec2 off = around - window_ * 0.5f, fixed = middle_ + off * (1 / scale_);
    scale_ = std::clamp(scale_ * times, least(), std::max(least(), 3.0f));
    middle_ = fixed - off * (1 / scale_);
    clamp();
}

void MapView::nextZoom() {
    const float fill = std::max(window_.x / map_.x, window_.y / map_.y);
    scale_ = scale_ < fill * 0.99f ? fill : scale_ < fill * 1.9f ? fill * 2 : least();
    clamp();
}

Vec2 MapView::toWindow(Vec2 pixel) const { return window_ * 0.5f + (pixel - middle_) * scale_; }

MenuBox MapView::picture() const {
    const Vec2 a = toWindow({0, 0});
    return {a.x, a.y, map_.x * scale_, map_.y * scale_};
}

}  // namespace rage::app
