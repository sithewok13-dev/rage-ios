// Builds tiny files in the game's formats. Everything here is made up; no game data is involved.
#pragma once
#include <functional>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace fake {

struct Bytes {
    std::vector<uint8_t> b;
    Bytes& raw(const void* p, size_t n) {
        const uint8_t* q = static_cast<const uint8_t*>(p);
        b.insert(b.end(), q, q + n);
        return *this;
    }
    Bytes& raw(const std::string& s) { return raw(s.data(), s.size()); }
    Bytes& raw(const Bytes& o) { return raw(o.b.data(), o.b.size()); }
    Bytes& u8(uint32_t v) { return b.push_back(uint8_t(v)), *this; }
    Bytes& be16(uint32_t v) { return u8(v >> 8).u8(v); }
    Bytes& be32(uint32_t v) { return be16(v >> 16).be16(v); }
    Bytes& le16(uint32_t v) { return u8(v).u8(v >> 8); }
    Bytes& le32(uint32_t v) { return le16(v).le16(v >> 16); }
    Bytes& f32(float v) {
        uint32_t u;
        std::memcpy(&u, &v, 4);
        return be32(u);
    }
    Bytes& string(const std::string& s) { return le32(uint32_t(s.size())).raw(s); }
    Bytes& zeros(size_t n) { return b.resize(b.size() + n), *this; }
};

// One .bmodel surface: a square from (0,0) to (size,size) at height z, facing up, st 0..1 with t = 0 at
// y = size. 32-byte float vertices.
inline Bytes squareModel(const std::string& material, float size, float z, float from = 0) {
    Bytes m;
    m.be32(0x184c4d42).be32(0).be32(1).string(material).be32(0).be32(4).be32(6).be32(0x1f);
    for (float f : {1.f, 1.f, 1.f, 0.f, 0.f, 0.f, 1.f, 1.f, 0.f, 0.f}) m.f32(f);
    for (int i = 0; i < 4; ++i) {
        const float x = float(i & 1), y = float(i >> 1);
        m.f32(x * size + from).f32(y * size + from).f32(z).f32(x).f32(1 - y);
        m.u8(128).u8(128).u8(255).u8(0);              // normal
        m.raw("\xff\xff\xff\xff", 4);                 // colour
        m.u8(255).u8(128).u8(128).u8(255);            // tangent
    }
    for (int i : {0, 2, 1, 1, 2, 3}) m.be16(uint32_t(i));  // clockwise, as in the files
    m.f32(0).f32(0).f32(z).f32(size).f32(size).f32(z).be32(0).be32(0x184c4d42).be32(0);
    return m;
}

// A picture that turns with the viewer: with `length` around that line upwards, otherwise towards the viewer.
inline Bytes glowModel(const std::string& material, float x, float length, uint8_t half) {
    Bytes m;
    m.be32(0x184c4d42).be32(0).be32(1).string(material).be32(0).be32(4).be32(6).be32(0x1f);
    for (float f : {1.f, 1.f, 1.f, 0.f, 0.f, 0.f, 1.f, 1.f, 0.f, 0.f}) m.f32(f);
    for (int i = 0; i < 4; ++i) {
        const bool right = i & 1, second = i >> 1;
        m.f32(x).f32(0).f32(second ? length : 0).f32(right ? 0.75f : 0.25f).f32(second ? 0.5f : 1);
        m.u8(128).u8(128).u8(255).u8(right ? 255 : 0);
        if (length > 0) m.zeros(4).u8(half).zeros(3);
        else m.u8(half).u8(right ? 0 : 255).u8(second ? 0 : 255).u8(0).raw("\xff\xff\xff\xff", 4);
    }
    for (int i : {0, 2, 1, 1, 2, 3}) m.be16(uint32_t(i));
    m.f32(x).f32(0).f32(0).f32(x).f32(0).f32(length).be32(0).be32(0x184c4d42).be32(0);
    return m;
}

// A collision model with one square floor.
inline Bytes floorCollision(float size, uint32_t contents) {
    Bytes body[9];
    body[0].be32(0xffffffff).f32(0).be32(0).be16(0).u8(1).u8(0);
    body[1].be16(0);
    body[2].be32(contents).be32(0).be32(0).be32(0);
    body[3].be16(0).be16(0).be16(0).be16(uint32_t(size)).be16(uint32_t(size)).be16(0).u8(0).u8(4).be16(0);
    for (uint32_t i = 0; i < 4; ++i) body[4].be16(i), body[5].be16(i).be16((i + 1) % 4);
    for (int i = 0; i < 4; ++i) body[6].f32(i == 1 || i == 2 ? size : 0).f32(i >= 2 ? size : 0).f32(0).f32(1);
    size_t at = 0x70;
    Bytes table, data;
    const size_t counts[9] = {1, 1, 1, 1, 4, 4, 4, 0, 0};
    for (int i = 0; i < 9; ++i) {
        table.be32(uint32_t(counts[i])).be32(uint32_t(at));
        data.raw(body[i]).zeros((4 - body[i].b.size() % 4) % 4);
        at = 0x70 + data.b.size();
    }
    Bytes bounds;
    bounds.f32(0).f32(0).f32(0).f32(size).f32(size).f32(0);
    Bytes chunk;
    chunk.be32(uint32_t(at)).be32(uint32_t(at)).raw(bounds).be32(0).raw(table);
    chunk.zeros(0x70 - chunk.b.size()).raw(data);
    Bytes m;
    m.raw("BCM6", 4).be32(0).raw(bounds).be32(contents).be32(0).be32(0);
    m.be32(1).be32(uint32_t(at)).be32(32).raw(bounds).raw(chunk).raw("BCM6", 4);
    return m;
}

// Two kinds of plant in one cell: one that stands alone at (x, y, z), and one of two pictures 20 units further.
inline Bytes foliageFile(const std::string& decl, uint32_t x, uint32_t y, uint32_t z) {
    Bytes b;
    b.be32(3).be32(16).be32(2).be32(16 + 3 * 16);
    for (uint32_t i = 0; i < 3; ++i) {
        b.be16(x + (i ? 20 : 0)).be16(y).be16(z).u8(i ? 1 : 0).u8(128).u8(127).u8(127).u8(127).u8(i == 2 ? 1 : 0);
        b.u8(128).u8(128).u8(255).u8(0);
    }
    for (uint32_t i = 0; i < 2; ++i) {
        b.f32(1).f32(1).f32(0).f32(0).be16(0).be16(30).be16(60);
        b.u8(25).u8(0).u8(1).u8(i).u8(5).zeros(5);
    }
    Bytes f;
    f.raw("FOL\7", 4).be32(1).string(decl).be32(1).zeros(4).be16(0x8000).be16(0x8000).be32(1);
    f.zeros(20).be16(uint32_t(b.b.size())).be16(8).raw(b).zeros(8);
    return f.raw("FOL\7", 4);
}

struct Bits {
    std::vector<uint8_t> b;
    int used = 0;
    void put(const char* s) {
        for (; *s; ++s, ++used) {
            if (used % 8 == 0) b.push_back(0);
            if (*s == '1') b.back() = uint8_t(b.back() | 0x80 >> (used % 8));
        }
    }
};

// A 128x128 grey page of codec 4 with stored brightness 64 (dark) or 32 (darker). With `solid` there are slopes as well: 128, and 64
// for the second, where pictures of menus keep how solid they are.
inline Bytes greyPage(bool darker, uint32_t x, uint32_t y, uint32_t level, const uint32_t childOffset[4],
                      const uint32_t childSize[4], bool solid = false) {
    Bits s, slopes;
    for (int block = 0; solid && block < 2 * 256; ++block) slopes.put(block == 1 ? "111111100111111111" : "00"), slopes.put("1010");
    if (solid) slopes.b.resize((slopes.b.size() + 5) / 2 * 2);
    for (int unit = 0; unit < 64; ++unit) {
        for (int block = 0; block < 4; ++block) {
            // A DC step of -512 or -768 (category 10) once, then no change; no AC.
            s.put(unit || block ? "00" : darker ? "111111100011111111" : "111111100111111111");
            s.put("1010");
        }
        // Colour planes have no level shift: 1024 (category 11) is zero.
        for (int c = 0; c < 2; ++c) s.put(unit ? "00" : "11111111110" "10000000000"), s.put("00");
    }
    s.b.resize(s.b.size() + 4);
    s.b.resize((s.b.size() + 1) / 2 * 2);
    Bytes p;
    p.le32(0xcabfed04).le32(4);
    for (int i = 0; i < 4; ++i) p.le32(childOffset ? childOffset[i] / 2 : 0);
    for (int i = 0; i < 4; ++i) p.le16(childSize ? childSize[i] / 2 : 0);
    p.le16(x).le16(y).le32(level);
    for (int i = 0; i < 5; ++i) p.u8(100);
    p.u8(0).u8(0).zeros(5).be32(uint32_t(s.b.size())).be32(uint32_t(slopes.b.size())).zeros(12);
    return p.raw(s.b.data(), s.b.size()).raw(slopes.b.data(), slopes.b.size());
}

// Two levels: a root page of brightness 64 and four pages, of which (0, 0) is darker and (1, 1) missing.
inline Bytes pagesFile(bool solid = false) {
    Bytes body;
    uint32_t offset[4] = {}, size[4] = {};
    for (uint32_t i = 0; i < 3; ++i) {
        const Bytes page = greyPage(i == 0, i & 1, i >> 1, 0, nullptr, nullptr, solid);
        offset[i] = uint32_t(0x48 + body.b.size()), size[i] = uint32_t(page.b.size());
        body.raw(page);
    }
    const uint32_t root = uint32_t(0x48 + body.b.size());
    const Bytes page = greyPage(false, 0, 0, 1, offset, size);
    body.raw(page);
    Bytes f;
    f.le32(0x77339904).le32(2).le32(0).le32(2).le32(5).le32(2).le32(uint32_t(0x48 + body.b.size())).le32(0);
    f.le32(0xcabfed04).le32(0).le32(root / 2).zeros(12).le16(uint32_t(page.b.size()) / 2);
    return f.zeros(0x48 - f.b.size()).raw(body);
}

// As many levels as wanted, with every page there and no order in which are darker, so that one in the wrong place is seen.
// A field is four pages wide and has the same brightness in the three finest levels: what is only less sharp looks the same.
inline Bytes manyPagesFile(uint32_t levels) {
    Bytes body;
    struct Place { uint32_t offset, size; };
    const std::function<Place(uint32_t, uint32_t, uint32_t)> add = [&](uint32_t level, uint32_t x, uint32_t y) {
        uint32_t offset[4] = {}, size[4] = {};
        for (uint32_t i = 0; level && i < 4; ++i) {
            const Place p = add(level - 1, x * 2 + (i & 1), y * 2 + (i >> 1));
            offset[i] = p.offset, size[i] = p.size;
        }
        const uint32_t finer = level < 2 ? 2 - level : 0, fx = x >> finer, fy = y >> finer;
        const Bytes page = greyPage((fx * 37 + fy * 101 + fx * fy * 7) >> 3 & 1, x, y, level, level ? offset : nullptr, level ? size : nullptr);
        const Place at{uint32_t(0x48 + body.b.size()), uint32_t(page.b.size())};
        body.raw(page);
        return at;
    };
    const Place root = add(levels - 1, 0, 0);
    Bytes f;
    f.le32(0x77339904).le32(1u << (levels - 1)).le32(0).le32(levels).le32(((1u << 2 * levels) - 1) / 3).le32(2).le32(uint32_t(0x48 + body.b.size())).le32(0);
    f.le32(0xcabfed04).le32(0).le32(root.offset / 2).zeros(12).le16(root.size / 2);
    return f.zeros(0x48 - f.b.size()).raw(body);
}

struct Entry {
    std::string type, name, file;
    std::string data;
    struct Piece {
        std::string language;  // empty: of the file for all of them
        uint32_t offset, size;
    };
    std::vector<Piece> pieces = {};  // in the files of sounds
};
inline Bytes archive(const std::vector<Entry>& entries) {
    Bytes body, dir;
    dir.be32(uint32_t(entries.size()));
    uint32_t id = 0;
    for (const Entry& e : entries) {
        const uint32_t size = uint32_t(e.data.size());
        dir.be32(id++).string(e.type).string(e.name).string(e.file);
        dir.be32(uint32_t(12 + body.b.size())).be32(size).be32(size).be32(uint32_t(e.pieces.size()));
        for (const Entry::Piece& p : e.pieces) dir.raw(p.language).zeros(16 - p.language.size()).be32(p.offset).be32(p.size);
        dir.zeros(20);
        body.raw(e.data);
    }
    Bytes f;
    f.be32(0x2294abcd).be32(uint32_t(12 + body.b.size())).be32(uint32_t(dir.b.size()));
    return f.raw(body).raw(dir);
}

}  // namespace fake
