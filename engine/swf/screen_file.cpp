#include "engine/swf/screen_file.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace rage {
namespace {

constexpr float kTwip = 1.0f / 20;
constexpr uint32_t kMost = 1u << 20;  // of anything

// Reads past the end give zeros and set `bad`.
struct Reader {
    const uint8_t* data = nullptr;
    size_t size = 0, at = 0;
    bool bad = false;

    bool need(size_t n) {
        if (bad || size - at < n) return bad = true, false;
        return true;
    }
    uint8_t u8() { return need(1) ? data[at++] : uint8_t(0); }
    uint32_t big(int n) {
        if (!need(size_t(n))) return 0;
        uint32_t v = 0;
        for (int i = 0; i < n; ++i) v = v << 8 | data[at++];
        return v;
    }
    uint32_t little(int n) {
        if (!need(size_t(n))) return 0;
        uint32_t v = 0;
        for (int i = 0; i < n; ++i) v |= uint32_t(data[at++]) << (8 * i);
        return v;
    }
    float f32() {
        const uint32_t v = big(4);
        float f;
        std::memcpy(&f, &v, 4);
        return std::isfinite(f) && std::fabs(f) < 1e7f ? f : 0;
    }
    Vec2 vec2() {
        const float x = f32();
        return {x, f32()};
    }
    // How many things of at least `each` bytes follow.
    uint32_t count(size_t each) {
        const uint32_t n = big(4);
        if (bad || n > kMost || size_t(n) * each > size - at) return bad = true, 0;
        return n;
    }
    std::string text() {
        const uint32_t n = little(4);
        if (!need(n)) return {};
        at += n;
        return std::string(reinterpret_cast<const char*>(data + at - n), n);
    }
    std::string zeroEnded() {
        std::string s;
        while (need(1) && data[at]) s += char(data[at++]);
        if (!bad) ++at;
        return s;
    }
    Vec4 color() {
        Vec4 c;
        for (float* f : {&c.x, &c.y, &c.z, &c.w}) *f = float(u8()) / 255;
        return c;
    }
};

struct Bits {
    explicit Bits(Reader& from) : r(from) {}
    Reader& r;
    int left = 0;
    uint8_t byte = 0;
    uint32_t get(int n) {
        uint32_t v = 0;
        for (; n > 0; --n) {
            if (!left) byte = r.u8(), left = 8;
            v = v << 1 | (byte >> --left & 1);
        }
        return v;
    }
    int32_t sign(int n) {
        const uint32_t v = get(n);
        return n && v >> (n - 1) ? int32_t(v | (n < 32 ? ~0u << n : 0)) : int32_t(v);
    }
};

ScreenMatrix readMatrix(Reader& r) {
    Bits b(r);
    ScreenMatrix m;
    if (b.get(1)) {
        const int n = int(b.get(5));
        m.a = float(b.sign(n)) / 65536, m.d = float(b.sign(n)) / 65536;
    }
    if (b.get(1)) {
        const int n = int(b.get(5));
        m.b = float(b.sign(n)) / 65536, m.c = float(b.sign(n)) / 65536;
    }
    const int n = int(b.get(5));
    m.tx = float(b.sign(n)) * kTwip, m.ty = float(b.sign(n)) * kTwip;
    return m;
}

ScreenColors readColors(Reader& r) {
    Bits b(r);
    ScreenColors c;
    const bool plus = b.get(1), times = b.get(1);
    const int n = int(b.get(4));
    if (times) for (float* f : {&c.times.x, &c.times.y, &c.times.z, &c.times.w}) *f = float(b.sign(n)) / 256;
    if (plus) for (float* f : {&c.plus.x, &c.plus.y, &c.plus.z, &c.plus.w}) *f = float(b.sign(n)) / 255;
    return c;
}

// The bodies of PlaceObject2 and 3.
bool readPlace(Reader r, bool third, ScreenPlace& p) {
    const uint8_t flags = r.u8(), more = third ? r.u8() : uint8_t(0);
    p.depth = uint16_t(r.little(2));
    if (more & 8) r.zeroEnded();  // a class
    p.move = flags & 1;
    if ((p.hasCharacter = flags & 2)) p.character = uint16_t(r.little(2));
    if ((p.hasMatrix = flags & 4)) p.matrix = readMatrix(r);
    if ((p.hasColors = flags & 8)) p.colors = readColors(r);
    if ((p.hasRatio = flags & 16)) p.ratio = uint16_t(r.little(2));
    if (flags & 32) p.name = r.zeroEnded();
    if (flags & 64) p.clipDepth = uint16_t(r.little(2));
    if (more & 1) return !r.bad;  // blurs and glows, which are left away, and what is behind them
    if ((p.hasBlend = more & 2)) p.blend = r.u8();
    return !r.bad;
}

bool readTimeline(Reader& r, ScreenTimeline& t, std::string& why) {
    const uint32_t frames = r.big(2), n = r.count(4);
    if (r.bad || !frames || n != frames + 1) return why = "a timeline without its frames", false;
    t.first.resize(n);
    for (uint32_t& f : t.first) f = r.big(4);
    for (uint32_t i = r.count(8); i > 0 && !r.bad; --i) {
        const uint32_t frame = r.big(4);
        t.labels.push_back({frame ? frame - 1 : 0, r.text()});
        if (t.labels.back().frame >= frames) return why = "a label behind the last frame", false;
    }
    const uint32_t size = r.count(1);
    Reader body{r.data, r.at + size, r.at, r.bad};
    r.at += size;
    const uint32_t records = r.count(8);
    for (uint32_t i = 0; i < records; ++i) {
        const uint32_t tag = r.big(4), length = r.big(4);
        if (!body.need(length)) return why = "a timeline shorter than its records", false;
        Reader one{body.data, body.at + length, body.at, false};
        ScreenStep s;
        if (tag == 26 || tag == 70) {
            s.index = uint32_t(t.places.size());
            t.places.emplace_back();
            if (!readPlace(one, tag == 70, t.places.back())) return why = "a cut off record in a timeline", false;
        } else if (tag == 28) {
            s.kind = ScreenStep::Kind::Remove, s.index = one.little(2);
            if (one.bad) return why = "a cut off record in a timeline", false;
        } else if (tag == 12) {
            s.kind = ScreenStep::Kind::Script, s.index = uint32_t(t.scripts.size());
            t.scripts.push_back(std::make_shared<ScreenScript>(body.data + body.at, body.data + body.at + length));
        } else {
            return why = "a timeline with an unknown record (" + std::to_string(tag) + ")", false;
        }
        t.steps.push_back(s);
        body.at += length;
    }
    r.big(4);
    if (r.bad) return why = "a timeline that is cut off", false;
    if (t.first.front() != 0 || t.first.back() != records || !std::is_sorted(t.first.begin(), t.first.end())) return why = "a timeline whose frames are in disorder", false;
    return true;
}

ScreenBox readBox(Reader& r) {
    ScreenBox b;
    b.min = r.vec2(), b.max = r.vec2();
    return b;
}

ScreenMatrix readFillMatrix(Reader& r) {
    ScreenMatrix m;
    m.a = r.f32(), m.d = r.f32(), m.b = r.f32(), m.c = r.f32();
    for (float* f : {&m.a, &m.b, &m.c, &m.d}) *f *= kTwip;
    m.tx = r.f32(), m.ty = r.f32();
    return m;
}

// Both ends of a morph have their vertices; the second list is empty for a shape.
bool readTriangles(Reader& r, std::vector<Vec2>& vertices, std::vector<uint16_t>& indices, std::string& why) {
    vertices.resize(r.count(8));
    for (Vec2& v : vertices) v = r.vec2();
    for (uint32_t n = r.count(8); n > 0; --n) r.vec2();
    indices.resize(r.count(2));
    for (uint16_t& i : indices) i = uint16_t(r.big(2));
    if (r.bad) return why = "a shape that is cut off", false;
    if (indices.size() % 3 || std::any_of(indices.begin(), indices.end(), [&](uint16_t i) { return i >= vertices.size(); })) return why = "a shape with a bad triangle", false;
    return true;
}

bool readShape(Reader& r, ScreenShape& s, std::string& why) {
    s.bounds = readBox(r), readBox(r);
    for (uint32_t n = r.count(70); n > 0; --n) {
        s.fills.emplace_back();
        ScreenFill& f = s.fills.back();
        const uint8_t type = r.u8(), kind = r.u8();
        f.color = r.color(), r.color();
        f.toShape = readFillMatrix(r), readFillMatrix(r);
        if (r.u8() || type == 1) return why = "a shape with a gradient, which this reader does not know", false;
        if (type != 0 && type != 4) return why = "a shape with an unknown fill (" + std::to_string(type) + ")", false;
        r.f32();
        const uint32_t bitmap = r.big(2);
        if (type == 4 && bitmap != 0xffff) f.bitmap = int(bitmap), f.repeats = !(kind & 1);
        if (!readTriangles(r, f.vertices, f.indices, why)) return false;
        if (type == 4 && bitmap == 0xffff) s.fills.pop_back();  // nothing to show
    }
    for (uint32_t n = r.count(24); n > 0; --n) {
        s.lines.emplace_back();
        ScreenLine& l = s.lines.back();
        l.width = float(r.big(2)) * kTwip, r.big(2);
        l.color = r.color(), r.color();
        if (!readTriangles(r, l.vertices, l.indices, why)) return false;
    }
    return !r.bad;
}

void readText(Reader& r, ScreenText& t) {
    t.bounds = readBox(r);
    t.flags = r.big(4), t.font = uint16_t(r.big(2)), t.size = float(r.big(2)) * kTwip;
    t.color = r.color();
    r.big(2);  // the longest text that may be typed
    t.align = int(r.big(4));
    for (float* f : {&t.left, &t.right, &t.indent, &t.leading}) *f = float(int16_t(r.big(2))) * kTwip;
    t.variable = r.text(), t.text = r.text();
}

}  // namespace

ScreenMatrix operator*(const ScreenMatrix& o, const ScreenMatrix& i) {
    ScreenMatrix m;
    m.a = o.a * i.a + o.c * i.b, m.b = o.b * i.a + o.d * i.b;
    m.c = o.a * i.c + o.c * i.d, m.d = o.b * i.c + o.d * i.d;
    m.tx = o.a * i.tx + o.c * i.ty + o.tx, m.ty = o.b * i.tx + o.d * i.ty + o.ty;
    return m;
}

Vec4 ScreenColors::apply(Vec4 c) const {
    const auto one = [](float v, float t, float p) { return clampf(v * t + p, 0, 1); };
    return {one(c.x, times.x, plus.x), one(c.y, times.y, plus.y), one(c.z, times.z, plus.z), one(c.w, times.w, plus.w)};
}

ScreenColors operator*(const ScreenColors& o, const ScreenColors& i) {
    ScreenColors c;
    c.times = {o.times.x * i.times.x, o.times.y * i.times.y, o.times.z * i.times.z, o.times.w * i.times.w};
    c.plus = {i.plus.x * o.times.x + o.plus.x, i.plus.y * o.times.y + o.plus.y, i.plus.z * o.times.z + o.plus.z, i.plus.w * o.times.w + o.plus.w};
    return c;
}

bool parseScreenFile(const std::vector<uint8_t>& file, ScreenFile& out, std::string* error) {
    out = {};
    Reader r{file.data(), file.size(), 0, false};
    std::string why;
    const auto fail = [&](const std::string& what) {
        if (error) *error = "not a readable screen: " + what + ", at byte " + std::to_string(r.at);
        return false;
    };
    if (r.big(4) != 0x42535710u) return fail("no header");
    r.big(4);
    out.width = r.f32(), out.height = r.f32();
    out.rate = float(r.big(2)) / 256;
    out.atlasWidth = r.big(4), out.atlasHeight = r.big(4);
    if (r.bad || !(out.width >= 1 && out.width <= 4096 && out.height >= 1 && out.height <= 4096)) return fail("no size");
    if (!(out.rate >= 1 && out.rate <= 240)) return fail("no frame rate");
    if (!readTimeline(r, out.main, why)) return fail(why);
    const uint32_t n = r.count(4);
    for (uint32_t i = 0; i < n && !r.bad; ++i) {
        const uint32_t kind = r.big(4);
        ScreenCharacter c;
        const auto add = [&](ScreenCharacter::Kind k, auto& list) -> auto& {
            c.kind = k, c.index = uint32_t(list.size());
            list.emplace_back();
            return list.back();
        };
        using Kind = ScreenCharacter::Kind;
        if (kind == 1) {
            ScreenBitmap& b = add(Kind::Bitmap, out.bitmaps);
            r.text();
            b.width = r.big(4), b.x = r.big(4), b.height = r.big(4), b.y = r.big(4);
            b.scale.x = r.f32(), b.scale.y = r.f32(), b.scale.z = r.f32(), b.scale.w = r.f32();
            if (uint64_t(b.x) + b.width > out.atlasWidth || uint64_t(b.y) + b.height > out.atlasHeight) return fail("a bitmap outside of the picture");
        } else if (kind == 2) {
            if (!readShape(r, add(Kind::Shape, out.shapes), why)) return fail(why.empty() ? "a shape that is cut off" : why);
        } else if (kind == 4) {
            if (!readTimeline(r, add(Kind::Sprite, out.sprites), why)) return fail(why);
        } else if (kind == 5) {
            add(Kind::Font, out.fonts) = r.text();
            for (int k = 0; k < 3; ++k) r.big(2);
            if (r.big(4)) return fail("a font with letters of its own, which this reader does not know");
        } else if (kind == 7) {
            readText(r, add(Kind::Text, out.texts));
        } else if (kind != 0) {
            return fail("something of an unknown kind (" + std::to_string(kind) + ")");
        }
        out.characters.push_back(c);
    }
    if (r.bad) return fail("it is cut off");
    return true;
}

std::string screenPath(const std::string& name) {
    std::string s = name;
    for (char& c : s) c = c == '\\' ? '/' : char(std::tolower(static_cast<unsigned char>(c)));
    if (s.size() > 4 && s.compare(s.size() - 4, 4, ".swf") == 0) s.resize(s.size() - 4);
    return "generated/" + s;
}

}  // namespace rage
