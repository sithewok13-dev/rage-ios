#include "engine/game/town/credits.h"

#include <algorithm>
#include <cstdlib>

#include "engine/game/play/strings.h"
#include "engine/game/world/decl_library.h"

namespace rage::game {
namespace {

constexpr float kSpeed = 46;    // points per second: about two lines
constexpr float kStride = 260;  // of a press
constexpr size_t kMost = 4000;

float heightOf(CreditLine::Kind k) { return k == CreditLine::Kind::Heading ? 40.0f : k == CreditLine::Kind::Role ? 26.0f : 22.0f; }

}  // namespace

std::vector<CreditLine> readCredits(DeclLibrary& decls, const StringTable& strings) {
    std::vector<CreditLine> out;
    const Field* d = decls.find("credits", "credits");
    if (!d) return out;
    // A number that is left out is an empty line.
    long next = 0;
    int empty = 0;
    for (const Field* e : d->list("edit.creditList")) {
        const long number = std::strtol(e->key.c_str() + std::min<size_t>(e->key.size(), 5), nullptr, 10);  // item[7]
        empty += int(clampf(float(number - next), 0, 9));
        next = number + 1;
        const std::string kind = e->text("entryType"), key = e->text("localizedStr");
        CreditLine line;
        line.kind = kind == "CREDIT_HEADING" ? CreditLine::Kind::Heading : kind == "CREDIT_SUBHEADING" ? CreditLine::Kind::Role : kind == "CREDIT_DOUBLE" ? CreditLine::Kind::Pair : CreditLine::Kind::Name;
        line.text = key.empty() ? e->text("entry0") : strings.get(key, e->text("entry0"));
        line.second = e->text("entry1");
        if (line.text.empty() && line.second.empty()) {
            ++empty;
            continue;
        }
        line.before = out.empty() ? 0 : std::min(empty, 4);
        empty = 0;
        out.push_back(std::move(line));
        if (out.size() >= kMost) break;
    }
    return out;
}

CreditsScreen::CreditsScreen(std::vector<CreditLine> lines) : lines_(std::move(lines)) {
    for (const CreditLine& l : lines_) {
        length_ += float(l.before) * 20 + (l.kind == CreditLine::Kind::Heading ? 24.0f : 0.0f);
        at_.push_back(length_);
        length_ += heightOf(l.kind);
    }
}

float CreditsScreen::seconds() const { return (length_ + height_) / kSpeed; }

void CreditsScreen::step(float dt) {
    rolled_ += clampf(dt, 0, 0.25f) * kSpeed;
    if (rolled_ > length_ + height_) close();
}

void CreditsScreen::pressed(const std::string& id) {
    if (id == "close") close();
    else if (id == "back") rolled_ = std::max(0.0f, rolled_ - kStride);
    else if (id == "on") rolled_ += kStride;
}

bool CreditsScreen::shortcut(PadKey key) {
    if (key != PadKey::Up && key != PadKey::Down && key != PadKey::B) return false;
    pressed(key == PadKey::Up ? "back" : key == PadKey::Down ? "on" : "close");
    return true;
}

Page CreditsScreen::page(const ScreenSize& s) {
    Page p;
    height_ = std::max(100.0f, s.height);
    const float side = 44, right = s.width - std::max(s.right, 16.0f), top = std::max(s.top, 10.0f), bottom = s.height - std::max(s.bottom, 12.0f);
    // The same on both sides, so that it is in the middle.
    const float edge = std::max(s.left, s.width - right) + side + 12, wide = std::max(100.0f, s.width - 2 * edge), middle = edge + wide / 2;
    for (size_t i = 0; i < lines_.size(); ++i) {
        const CreditLine& l = lines_[i];
        const float y = height_ + at_[i] - rolled_, h = heightOf(l.kind);
        if (y < 0) continue;
        if (y + h > s.height) break;
        const std::string id = "line" + std::to_string(i);
        if (l.kind == CreditLine::Kind::Pair) {
            p.widgets.push_back(textAt(id, {edge, y, wide / 2 - 12, h}, l.text, 15, 0, Widget::Tone::Plain, 1));
            p.widgets.push_back(textAt(id + "b", {middle + 12, y, wide / 2 - 12, h}, l.second, 15, 0, Widget::Tone::Plain, -1));
        } else {
            const bool heading = l.kind == CreditLine::Kind::Heading, role = l.kind == CreditLine::Kind::Role;
            p.widgets.push_back(textAt(id, {edge, y, wide, h}, l.text, heading ? 26.0f : role ? 14.0f : 16.0f, heading ? 2 : role ? 1 : 0, role ? Widget::Tone::Accent : Widget::Tone::Plain, 0));
        }
    }
    const auto button = [&](const char* id, float y, const char* symbol, const char* text) {
        Widget b;
        b.kind = Widget::Kind::Button, b.id = id, b.at = {right - side, y, side, side}, b.picture = symbol, b.tone = Widget::Tone::Dim, b.text = text;
        p.widgets.push_back(b);
    };
    button("close", top, "xmark", "Close");
    button("back", bottom - 2 * side - 10, "chevron.up", "Back");
    button("on", bottom - side, "chevron.down", "Faster");
    return finish(std::move(p), "close");
}

}  // namespace rage::game
