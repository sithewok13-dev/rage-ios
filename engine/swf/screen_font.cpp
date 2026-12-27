#include "engine/swf/screen_font.h"

#include <algorithm>
#include <cstring>

namespace rage {

const ScreenFont::Letter* ScreenFont::find(uint32_t code) const {
    const auto it = std::lower_bound(letters.begin(), letters.end(), code, [](const Letter& l, uint32_t c) { return l.code < c; });
    return it != letters.end() && it->code == code ? &*it : nullptr;
}

bool parseScreenFont(const std::vector<uint8_t>& f, ScreenFont& out, std::string* error) {
    out = {};
    const auto fail = [&](const char* what) {
        if (error) *error = std::string("not a readable font: ") + what;
        return false;
    };
    if (f.size() < 12 || std::memcmp(f.data(), "idf*", 4) != 0) return fail("no header");
    const auto big = [&](size_t at) { return int(int16_t(f[at] << 8 | f[at + 1])); };
    const size_t n = size_t(f[10]) << 8 | f[11];
    if (f.size() < 12 + n * 14) return fail("it is cut off");
    out.size = float(big(4)), out.above = float(big(6)), out.below = float(-big(8));
    if (!(out.size > 0)) return fail("no size");
    out.letters.resize(n);
    for (size_t i = 0; i < n; ++i) {
        const uint8_t *p = f.data() + 12 + i * 10, *c = f.data() + 12 + n * 10 + i * 4;
        ScreenFont::Letter& l = out.letters[i];
        l.width = p[0], l.height = p[1], l.top = int8_t(p[2]), l.left = int8_t(p[3]), l.advance = p[4];
        l.x = uint16_t(p[6] | p[7] << 8), l.y = uint16_t(p[8] | p[9] << 8);
        l.code = uint32_t(c[0]) | uint32_t(c[1]) << 8 | uint32_t(c[2]) << 16 | uint32_t(c[3]) << 24;
    }
    std::stable_sort(out.letters.begin(), out.letters.end(), [](const auto& a, const auto& b) { return a.code < b.code; });
    return true;
}

uint32_t nextCharacter(const std::string& s, size_t& at) {
    const uint8_t c = uint8_t(s[at++]);
    const int more = c >= 0xf0 && c < 0xf8 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
    if (!more || c >= 0xf8 || at + size_t(more) > s.size()) return c;
    uint32_t v = c & (0x3fu >> more);
    for (int i = 0; i < more; ++i) {
        const uint8_t d = uint8_t(s[at + size_t(i)]);
        if ((d & 0xc0) != 0x80) return c;
        v = v << 6 | (d & 0x3f);
    }
    at += size_t(more);
    return v;
}

}  // namespace rage
