// Builds the bytes of made-up screens, fonts and scripts. See screen_file.h for the layout.
#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace screens {

using Bytes = std::vector<uint8_t>;

struct Out {
    Bytes b;
    Out& u8(uint32_t v) { return b.push_back(uint8_t(v)), *this; }
    Out& u16(uint32_t v) { return u8(v >> 8), u8(v); }
    Out& u32(uint32_t v) { return u16(v >> 16), u16(v); }
    Out& f32(float f) {
        uint32_t v;
        std::memcpy(&v, &f, 4);
        return u32(v);
    }
    Out& lu16(uint32_t v) { return u8(v), u8(v >> 8); }
    Out& lu32(uint32_t v) { return lu16(v), lu16(v >> 16); }
    Out& text(const std::string& s) { return lu32(uint32_t(s.size())), add(Bytes(s.begin(), s.end())); }
    Out& word(const std::string& s) { return add(Bytes(s.begin(), s.end())), u8(0); }
    Out& add(const Bytes& more) { return b.insert(b.end(), more.begin(), more.end()), *this; }
};

// From the highest bit on.
struct BitsOut {
    Bytes b;
    int used = 8;
    BitsOut& put(int n, int32_t v) {
        while (n-- > 0) {
            if (used == 8) b.push_back(0), used = 0;
            b.back() = uint8_t(b.back() | ((uint32_t(v) >> n & 1) << (7 - used++)));
        }
        return *this;
    }
};

// Moved by whole pixels, and made larger.
inline Bytes matrix(int x, int y, float scale = 1) {
    BitsOut o;
    o.put(1, 1).put(5, 20).put(20, int32_t(scale * 65536)).put(20, int32_t(scale * 65536)).put(1, 0).put(5, 18).put(18, x * 20).put(18, y * 20);
    return o.b;
}
inline Bytes colors(float r, float g, float b, float a) {
    BitsOut o;
    o.put(1, 0).put(1, 1).put(4, 11);
    for (float f : {r, g, b, a}) o.put(11, int32_t(f * 256));
    return o.b;
}

struct Record { uint32_t tag; Bytes body; };

struct Placing {
    int depth = 1, character = -1;
    Bytes matrix, colors;
    std::string name;
    int clipDepth = 0, blend = 0;
    bool move = false;
};
inline Record place(const Placing& p) {
    Out o;
    o.u8(uint32_t(p.move | (p.character >= 0) << 1 | !p.matrix.empty() << 2 | !p.colors.empty() << 3 | !p.name.empty() << 5 | (p.clipDepth > 0) << 6));
    if (p.blend) o.u8(2);
    o.lu16(uint32_t(p.depth));
    if (p.character >= 0) o.lu16(uint32_t(p.character));
    o.add(p.matrix).add(p.colors);
    if (!p.name.empty()) o.word(p.name);
    if (p.clipDepth) o.lu16(uint32_t(p.clipDepth));
    if (p.blend) o.u8(uint32_t(p.blend));
    return {p.blend ? 70u : 26u, o.b};
}
inline Record removal(int depth) { return {28, Out().lu16(uint32_t(depth)).b}; }

// A script.
struct Code {
    Out o;
    Code& op(uint32_t code) { return o.u8(code), *this; }
    Code& op(uint32_t code, const Bytes& more) { return o.u8(code).lu16(uint32_t(more.size())).add(more), *this; }
    Code& push(const std::string& s) { return op(0x96, Out().u8(0).word(s).b); }
    Code& push(int v) { return op(0x96, Out().u8(7).lu32(uint32_t(v)).b); }
    Code& local(int reg) { return op(0x96, Out().u8(4).u8(uint32_t(reg)).b); }
    Code& stop() { return op(7); }
    // name.what(argument), of a child
    Code& send(const std::string& child, const std::string& what, const std::string& to) { return push(to).push(1).push(child).op(0x1c).push(what).op(0x52).op(0x17); }
    Code& say(const std::string& function, const std::string& argument) { return push(argument).push(1).push(function).op(0x3d).op(0x17); }
    // function name(a, b): in the registers 1 and 2
    Code& function(const std::string& name, int parameters, const Code& body) {
        Out h;
        h.word(name).lu16(uint32_t(parameters)).u8(4).lu16(0);
        for (int i = 0; i < parameters; ++i) h.u8(uint32_t(i + 1)).word("p" + std::to_string(i));
        h.lu16(uint32_t(body.o.b.size()));
        op(0x8e, h.b);
        return o.add(body.o.b), *this;
    }
    Record record() const { return {12, Out().add(o.b).u8(0).b}; }
};

struct Timeline {
    std::vector<std::vector<Record>> frames;
    std::vector<std::pair<uint32_t, std::string>> labels;  // frame from 1

    Bytes bytes() const {
        Out o, records, list;
        o.u16(uint32_t(frames.size())).u32(uint32_t(frames.size() + 1));
        uint32_t n = 0;
        for (const auto& f : frames) {
            o.u32(n);
            for (const Record& r : f) records.add(r.body), list.u32(r.tag).u32(uint32_t(r.body.size())), ++n;
        }
        o.u32(n).u32(uint32_t(labels.size()));
        for (const auto& [frame, name] : labels) o.u32(frame).text(name);
        return o.u32(uint32_t(records.b.size())).add(records.b).u32(n).add(list.b).u32(0).b;
    }
};

struct Rgba { uint8_t r, g, b, a; };

inline Out& box(Out& o, float x0, float y0, float x1, float y1) { return o.f32(x0).f32(y0).f32(x1).f32(y1); }
// One rectangle; with a bitmap (its character's number) whose pixels are as large as those of the screen.
inline Bytes rectangle(float w, float h, Rgba c, int bitmap = -1, uint32_t type = 0) {
    Out o;
    o.u32(2);
    box(o, 0, 0, w, h), box(o, 0, 0, w, h);
    o.u32(1).u8(bitmap >= 0 ? 4 : type).u8(bitmap >= 0 ? 3 : 0);
    for (int i = 0; i < 2; ++i) o.u8(c.r).u8(c.g).u8(c.b).u8(c.a);
    for (int i = 0; i < 2; ++i) o.f32(20).f32(20).f32(0).f32(0).f32(0).f32(0);
    o.u8(0).f32(0).u16(bitmap >= 0 ? uint32_t(bitmap) : 0xffff);
    o.u32(4).f32(0).f32(0).f32(w).f32(0).f32(w).f32(h).f32(0).f32(h).u32(0);
    o.u32(6);
    for (uint32_t i : {0, 1, 2, 0, 2, 3}) o.u16(i);
    return o.u32(0).b;
}
inline Bytes bitmap(uint32_t x, uint32_t y, uint32_t w, uint32_t h) { return Out().u32(1).text(".").u32(w).u32(x).u32(h).u32(y).f32(1).f32(1).f32(1).f32(1).b; }
inline Bytes sprite(const Timeline& t) { return Out().u32(4).add(t.bytes()).b; }
inline Bytes font(const std::string& name) { return Out().u32(5).text(name).u16(0).u16(0).u16(0).u32(0).b; }
inline Bytes textField(uint32_t font, float width, float size, uint32_t align, const std::string& s) {
    Out o;
    o.u32(7);
    box(o, 0, 0, width, 40).u32(8).u16(font).u16(uint32_t(size * 20)).u8(255).u8(255).u8(255).u8(255).u16(0).u32(align);
    return o.u16(0).u16(0).u16(0).u16(0).text("").text(s).b;
}
inline Bytes nothing() { return Out().u32(0).b; }

// The characters count from 1.
inline Bytes screen(const Timeline& main, const std::vector<Bytes>& characters, float w = 64, float h = 64, uint32_t atlas = 8) {
    Out o;
    o.u32(0x42535710).u32(0).f32(w).f32(h).u16(60 * 256).u32(atlas).u32(atlas).add(main.bytes());
    o.u32(uint32_t(characters.size() + 1)).add(nothing());
    for (const Bytes& c : characters) o.add(c);
    return o.b;
}

}  // namespace screens
