#include "engine/game/play/credits.h"

#include <algorithm>
#include <cstdlib>

namespace rage::game {
namespace {

constexpr float kRow = 22, kSpeed = 66;  // points, and points a second: the whole list takes about as long as its song. Guess
constexpr float kStill = 3;              // seconds before it begins to roll
constexpr int kMostRows = 5000;

}  // namespace

std::vector<CreditLine> readCredits(const Field& decl, const std::function<std::string(const std::string&)>& text) {
    std::vector<CreditLine> out;
    const Field* list = decl.find("edit.creditList");
    if (!list) list = decl.find("creditList");
    if (!list) return out;
    for (const Field& f : list->children) {
        if (!f.block || f.key.compare(0, 5, "item[") != 0) continue;
        CreditLine l;
        l.row = std::atoi(f.key.c_str() + 5);
        if (l.row < 0 || l.row >= kMostRows) continue;
        const std::string kind = f.text("entryType"), id = f.text("localizedStr");
        if (kind == "CREDIT_IMAGE") continue;
        l.kind = kind == "CREDIT_HEADING" ? CreditLine::Kind::Heading : kind == "CREDIT_SUBHEADING" ? CreditLine::Kind::Subheading : CreditLine::Kind::Name;
        if (!id.empty()) l.left = text(id);
        if (l.left.empty()) l.left = f.text("entry0");
        if (kind == "CREDIT_DOUBLE") l.right = f.text("entry1");
        if (!l.left.empty() || !l.right.empty()) out.push_back(std::move(l));
    }
    std::stable_sort(out.begin(), out.end(), [](const CreditLine& a, const CreditLine& b) { return a.row < b.row; });
    return out;
}

float CreditsScreen::seconds() const { return kStill + (lines_.empty() ? 0 : (float(lines_.back().row + 4) * kRow + height_ / 2) / kSpeed); }

void CreditsScreen::step(float dt) {
    since_ += dt;
    if (since_ > seconds()) closed_ = true;
}

void CreditsScreen::pressed(const std::string& id) {
    if (id == "leave") closed_ = true;
}

Page CreditsScreen::page(const ScreenSize& s) {
    using Kind = CreditLine::Kind;
    height_ = s.height;
    Page p;
    const float left = s.left + 16, width = std::max(100.0f, s.width - s.left - s.right - 32), begin = s.height / 2 - 40 - std::max(0.0f, since_ - kStill) * kSpeed;
    const auto show = [&](const std::string& id, float y, float x, float w, const std::string& text, float size, int weight, Widget::Tone tone, int align) {
        if (y > -40 && y < s.height && !text.empty()) p.widgets.push_back(textAt(id, {x, y, w, size + 8}, text, size, weight, tone, align));
    };
    show("end", begin, left, width, "The End", 28, 2, Widget::Tone::Plain, 0);
    show("done", begin + 40, left, width, "You have finished the game.", 15, 0, Widget::Tone::Dim, 0);
    for (const CreditLine& l : lines_) {
        const float y = begin + float(l.row + 4) * kRow;
        if (y >= s.height) break;
        const std::string id = std::to_string(l.row);
        if (!l.right.empty()) {
            show("a" + id, y, left, width / 2 - 12, l.left, 15, 0, Widget::Tone::Plain, 1);
            show("b" + id, y, left + width / 2 + 12, width / 2 - 12, l.right, 15, 0, Widget::Tone::Plain, -1);
        } else {
            show("a" + id, y, left, width, l.left, l.kind == Kind::Heading ? 20 : 15, l.kind == Kind::Heading ? 2 : l.kind == Kind::Subheading ? 1 : 0, l.kind == Kind::Heading ? Widget::Tone::Accent : l.kind == Kind::Subheading ? Widget::Tone::Dim : Widget::Tone::Plain, 0);
        }
    }
    p.widgets.push_back(buttonAt("leave", {s.width - s.right - 176, s.height - s.bottom - 58, 160, 44}, "Back to the menu", "A", true, Widget::Tone::Dim));
    return finish(std::move(p), "leave");
}

}  // namespace rage::game
