#include "engine/game/town/screen.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace rage::game {
namespace {

// The way out has a button of its own on a controller.
bool takesFocus(const Widget& w) { return (w.kind == Widget::Kind::Button && w.enabled && w.id != "close") || (w.kind == Widget::Kind::Tile && w.enabled) || w.kind == Widget::Kind::Row; }

}  // namespace

const Widget* Page::find(const std::string& id) const {
    for (const Widget& w : widgets)
        if (w.id == id) return &w;
    return nullptr;
}

void Screen::press(const std::string& id) {
    if (closed_) return;
    if (id == "close") return close();
    const Widget* w = last_.find(id);
    // A dim line can still be read about.
    if (!w || (!w->enabled && w->kind != Widget::Kind::Row)) return;
    if (takesFocus(*w)) focus_ = id;
    pressed(id);
}

void Screen::key(PadKey k) {
    if (closed_ || shortcut(k)) return;
    switch (k) {
    case PadKey::A:
        if (!focus_.empty()) press(focus_);
        break;
    case PadKey::B: close(); break;
    case PadKey::Up:
    case PadKey::Down:
    case PadKey::Left:
    case PadKey::Right: move(k); break;
    case PadKey::L:
    case PadKey::R: {
        // Round the tabs.
        std::vector<const Widget*> tabs;
        size_t at = 0;
        for (const Widget& w : last_.widgets)
            if (w.kind == Widget::Kind::Tab) {
                if (w.chosen) at = tabs.size();
                tabs.push_back(&w);
            }
        if (tabs.size() > 1) press(std::string(tabs[(at + (k == PadKey::R ? 1 : tabs.size() - 1)) % tabs.size()]->id));
        break;
    }
    default: break;
    }
}

void Screen::move(PadKey way) {
    const Widget* from = last_.find(focus_);
    if (!from) return;
    const bool across = way == PadKey::Left || way == PadKey::Right;
    const float sign = way == PadKey::Right || way == PadKey::Down ? 1.0f : -1.0f;
    const auto middle = [](const Box& b) { return std::pair<float, float>{b.x + b.w / 2, b.y + b.h / 2}; };
    const auto [x, y] = middle(from->at);
    const Widget* best = nullptr;
    float least = 1e9f;
    for (const Widget& w : last_.widgets) {
        if (!takesFocus(w) || w.id == focus_) continue;
        const auto [wx, wy] = middle(w.at);
        float cost;
        if (w.scrolls != from->scrolls) {
            // Between the list and the rest it only goes sideways, back to the row one came from.
            if (!across || (wx - x) * sign <= 0) continue;
            cost = w.scrolls ? (w.chosen ? 0 : 1e6f) : std::fabs(wx - x) - 0.01f * wy;
        } else {
            const float along = (across ? wx - x : wy - y) * sign, off = std::fabs(across ? wy - y : wx - x);
            if (along < 4 || (across && off > along)) continue;
            cost = along + 2 * off;
        }
        if (cost < least) least = cost, best = &w;
    }
    if (!best) return;
    focus_ = best->id;
    sound("gui/menu/shared/grid_hop");
    focused(std::string(focus_));
}

Page Screen::finish(Page p, const std::string& first) {
    const Widget* f = p.find(focus_);
    if (!f || !takesFocus(*f)) {
        focus_.clear();
        if (const Widget* w = p.find(first); w && takesFocus(*w)) focus_ = first;
        for (const Widget& w : p.widgets)
            if (focus_.empty() && takesFocus(w)) focus_ = w.id;
    }
    p.focus = focus_;
    last_ = p;
    return p;
}

std::vector<std::string> outOfReach(Screen& screen, const ScreenSize& size) {
    std::set<std::string> seen;
    const Page first = screen.page(size);
    // Not along a plan but here and there, long enough to have been everywhere that one can get to.
    uint32_t dice = 1;
    seen.insert(first.focus);
    for (size_t i = 0; i < 400 + 200 * first.widgets.size(); ++i) {
        dice = dice * 1664525 + 1013904223;
        const PadKey way = PadKey(dice >> 30);
        for (uint32_t n = 1 + (dice >> 24 & 7); n > 0; --n) screen.key(way), seen.insert(screen.page(size).focus);
    }
    std::vector<std::string> out;
    for (const Widget& w : first.widgets)
        if (w.enabled && (w.kind == Widget::Kind::Button || takesFocus(w)) && !seen.count(w.id) && w.hint.empty() && w.id != "close") out.push_back(w.id);  // B closes
    return out;
}

Page beginPage(const ScreenSize& s, const std::string& title, const std::string& money, Box& body) {
    using Kind = Widget::Kind;
    Page p;
    const float edge = 16, x = std::max(s.left, edge), right = s.width - std::max(s.right, edge), top = std::max(s.top, 10.0f);
    const float width = right - x;
    p.widgets.push_back(textAt("title", {x, top, width * 0.36f, 44}, title, 22, 2));
    Widget close;
    close.kind = Kind::Button, close.id = "close", close.at = {right - 44, top, 44, 44}, close.picture = "xmark", close.tone = Widget::Tone::Dim, close.text = "Close";
    p.widgets.push_back(close);
    p.widgets.push_back(textAt("money", {right - 44 - 12 - width * 0.28f, top, width * 0.28f, 44}, money, 18, 1, Widget::Tone::Accent, 1));
    const float under = top + 44 + 10;
    body = {x, under, width, s.height - std::max(s.bottom, 12.0f) - under};
    return p;
}

Widget textAt(const std::string& id, Box at, const std::string& text, float size, int weight, Widget::Tone tone, int align, int lines) {
    Widget w;
    w.id = id, w.at = at, w.text = text, w.size = size, w.weight = weight, w.tone = tone, w.align = align, w.lines = lines;
    return w;
}

Widget buttonAt(const std::string& id, Box at, const std::string& text, const char* hint, bool enabled, Widget::Tone tone) {
    Widget w;
    w.kind = Widget::Kind::Button, w.id = id, w.at = at, w.text = text, w.hint = hint, w.enabled = enabled, w.tone = tone, w.size = 17, w.weight = 1, w.align = 0;
    return w;
}

std::string dollars(int64_t n) {
    std::string s = std::to_string(n < 0 ? -n : n);
    for (int i = int(s.size()) - 3; i > 0; i -= 3) s.insert(size_t(i), ",");
    return (n < 0 ? "-$" : "$") + s;
}

}  // namespace rage::game
