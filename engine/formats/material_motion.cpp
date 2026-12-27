#include "engine/formats/material_motion.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <vector>

namespace rage {
namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = c >= 'A' && c <= 'Z' ? char(c + 32) : c;
    return out;
}
std::string trimmed(std::string_view s) {
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
    while (!s.empty() && space(s.front())) s.remove_prefix(1);
    while (!s.empty() && space(s.back())) s.remove_suffix(1);
    return std::string(s);
}
// "lightcolor.x": the name, and which part of it; -1: all.
std::string split(const std::string& word, int8_t& part) {
    part = -1;
    const size_t dot = word.rfind('.');
    if (dot == std::string::npos || dot + 2 != word.size()) return word;
    const size_t p = std::string_view("xyzwrgba").find(word[dot + 1]);
    if (p == std::string_view::npos) return word;
    part = int8_t(p % 4);
    return word.substr(0, dot);
}

}  // namespace

std::shared_ptr<const MotionTable> parseMotionTable(std::string_view text) {
    const size_t open = text.rfind('{');
    if (open == std::string_view::npos) return nullptr;
    const size_t close = std::min(text.find('}', open), text.size());
    const std::string settings = lower(text.substr(0, open));
    const std::string_view inner = text.substr(open + 1, close - open - 1);
    auto t = std::make_shared<MotionTable>();
    t->snap = settings.find("snap") != std::string::npos, t->clamp = settings.find("clamp") != std::string::npos;
    bool pairs = false;
    for (size_t i = 0; i < inner.size() && t->points.size() < 4096;) {
        const size_t to = std::min(inner.find(',', i), inner.size());
        const std::string word = trimmed(inner.substr(i, to - i));
        const size_t colon = word.find(':');
        char* end = nullptr;
        Vec2 p;
        if (colon != std::string::npos) pairs = true, p.x = std::strtof(word.c_str(), nullptr), p.y = std::strtof(word.c_str() + colon + 1, &end);
        else p.x = float(t->points.size()), p.y = std::strtof(word.c_str(), &end);
        if (std::isfinite(p.x) && std::isfinite(p.y) && end != word.c_str()) t->points.push_back(p);
        i = to + 1;
    }
    if (t->points.empty()) return nullptr;
    // Those that begin again go from the last one back to the first.
    if (!pairs)
        for (Vec2& p : t->points) p.x /= float(std::max<size_t>(1, t->points.size() - (t->clamp ? 1 : 0)));
    std::stable_sort(t->points.begin(), t->points.end(), [](Vec2 a, Vec2 b) { return a.x < b.x; });
    return t;
}

Motion readMotion(const MaterialDecl& material, const std::string& key, Vec4 start, const MotionTables& tables) {
    using Term = Motion::Term;
    using Step = Motion::Step;
    Motion out(start);
    std::map<std::string, uint16_t> made;  // the step that made each of the other names last
    const auto term = [&](const std::string& word, Term& t) {
        char* end = nullptr;
        t.number = std::strtof(word.c_str(), &end);
        if (!word.empty() && end == word.c_str() + word.size() && std::isfinite(t.number)) return true;
        const std::string name = split(lower(word), t.part);
        if (name == "time") return t.kind = Term::Kind::Time, true;
        if (name == key) return t.kind = Term::Kind::Own, true;
        const auto it = made.find(name);
        if (it == made.end()) return false;
        return t.kind = Term::Kind::Step, t.step = it->second, true;
    };
    for (const auto& [left, right] : material.params) {
        Step s;
        int8_t part;
        const std::string name = split(left, part);
        if (name != key && name.compare(0, 4, "temp") != 0) continue;
        const std::string value = trimmed(right);
        bool good = false;
        if (const size_t open = value.find('['); open != std::string::npos) {
            const size_t close = value.find(']', open);
            s.kind = Step::Kind::Table;
            s.table = tables ? tables(lower(trimmed(std::string_view(value).substr(0, open)))) : nullptr;
            good = close != std::string::npos && s.table && term(trimmed(std::string_view(value).substr(open + 1, close - open - 1)), s.a);
        } else if (value.size() > 1 && value[0] == '{') {
            float v[4];
            if (name == key && part < 0 && material.constant(left, v)) out = Motion({v[0], v[1], v[2], v[3]});
            continue;
        } else {
            const size_t at = value.find(' ');
            if (at == std::string::npos) {
                good = term(value, s.a);
            } else if (value.size() > at + 2 && value[at + 2] == ' ') {
                const char sign = value[at + 1];
                s.kind = sign == '+' ? Step::Kind::Add : sign == '-' ? Step::Kind::Subtract : sign == '*' ? Step::Kind::Multiply : sign == '/' ? Step::Kind::Divide : Step::Kind::Take;
                good = s.kind != Step::Kind::Take && term(value.substr(0, at), s.a) && term(trimmed(std::string_view(value).substr(at + 3)), s.b);
            }
        }
        s.into = name == key ? part : int8_t(-2);
        if (good && out.add(std::move(s)) && name != key) made[left] = uint16_t(out.steps() - 1);
        else if (!good && name != key) made.erase(left);
    }
    return out;
}

}  // namespace rage
