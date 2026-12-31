#include "engine/game/app/pad_names.h"

#include <iterator>

namespace rage::app {
namespace {

const struct {
    const char* button;
    const char* names[5];  // in the order of PadKind
} kNames[] = {
    {"A", {"A", "Cross", "Cross", "A", "A"}},
    {"B", {"B", "Circle", "Circle", "B", "B"}},
    {"X", {"X", "Square", "Square", "X", "X"}},
    {"Y", {"Y", "Triangle", "Triangle", "Y", "Y"}},
    {"LB", {"LB", "L1", "L1", "L", "the left shoulder button"}},
    {"RB", {"RB", "R1", "R1", "R", "the right shoulder button"}},
    {"LT", {"LT", "L2", "L2", "ZL", "the left trigger"}},
    {"RT", {"RT", "R2", "R2", "ZR", "the right trigger"}},
    {"Menu", {"the menu button", "the OPTIONS button", "the options button", "the plus button", "the menu button"}},
    {"Options", {"the view button", "the SHARE button", "the create button", "the minus button", "the options button"}},
};

}  // namespace

PadKind padKind(const std::string& category, const std::string& mark) {
    const auto has = [&](const char* part) { return category.find(part) != std::string::npos; };
    return has("DualSense") ? PadKind::PlayStation5 : has("DualShock") ? PadKind::PlayStation4 : has("Xbox") ? PadKind::Xbox : has("Switch") || has("Joy-Con") || has("Nintendo") ? PadKind::Nintendo : mark.rfind("xmark", 0) == 0 ? PadKind::PlayStation5 : PadKind::Other;
}

std::string padWords(const std::string& text, PadKind kind) {
    std::string out;
    for (size_t i = 0; i < text.size();) {
        const size_t end = text[i] == '[' ? text.find(']', i) : std::string::npos;
        const char* word = nullptr;
        if (end != std::string::npos)
            for (const auto& n : kNames)
                if (text.compare(i + 1, end - i - 1, n.button) == 0) word = n.names[size_t(kind)];
        if (!word) {
            out += text[i++];
            continue;
        }
        const bool begins = out.empty() || out.back() == '\n' || (out.size() > 1 && out.back() == ' ' && (out[out.size() - 2] == '.' || out[out.size() - 2] == ':'));
        const size_t at = out.size();
        out += word;
        if (begins && out[at] >= 'a' && out[at] <= 'z') out[at] = char(out[at] - 32);
        i = end + 1;
    }
    return out;
}

std::string padMark(const std::string& letter, PadKind kind) {
    if (kind != PadKind::PlayStation4 && kind != PadKind::PlayStation5) return letter;
    return letter == "A" ? "✕" : letter == "B" ? "○" : letter == "X" ? "□" : letter == "Y" ? "△" : letter;
}

}  // namespace rage::app
