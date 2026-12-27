#include "engine/swf/tests/screen_build.h"

#include <random>

#include "engine/swf/screen_library.h"
#include "tests/check.h"

using namespace rage;
using namespace screens;

namespace {

const Rgba kRed{255, 0, 0, 255}, kGreen{0, 255, 0, 255}, kWhite{255, 255, 255, 255};

std::shared_ptr<const ScreenFile> parsed(const Bytes& b) {
    auto f = std::make_shared<ScreenFile>();
    std::string why;
    const bool ok = parseScreenFile(b, *f, &why);
    if (!ok) std::printf("%s\n", why.c_str());
    CHECK(ok);
    return f;
}
std::string refused(const Bytes& b) {
    ScreenFile f;
    std::string why;
    CHECK(!parseScreenFile(b, f, &why));
    CHECK(!why.empty());
    return why;
}
bool contains(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

struct Seen { int r, g, b, a; };
bool near(Seen s, int r, int g, int b, int a) { return std::abs(s.r - r) < 4 && std::abs(s.g - g) < 4 && std::abs(s.b - b) < 4 && std::abs(s.a - a) < 4; }

struct Picture {
    ScreenPicture p;
    explicit Picture(const ScreenPlayer& player, const ScreenAtlas& atlas = {}, uint32_t w = 64, uint32_t h = 64) {
        ScreenDrawing d;
        player.draw(d);
        ScreenPainter().paint(d, atlas, w, h, p);
        CHECK(p.width == w && p.height == h && p.rgba.size() == size_t(w) * h * 4);
    }
    Seen at(uint32_t x, uint32_t y) const {
        const uint8_t* q = &p.rgba[(size_t(y) * p.width + x) * 4];
        return {q[0], q[1], q[2], q[3]};
    }
};

Record put(int depth, int character, int x, int y, const std::string& name = {}) {
    Placing p;
    p.depth = depth, p.character = character, p.matrix = matrix(x, y), p.name = name;
    return place(p);
}

// A red square that stands in the corner in frame 1, further right in "far", and is gone in the last.
Timeline walk() {
    Timeline t;
    Placing on;
    on.move = true, on.matrix = matrix(32, 0);
    t.frames = {{put(1, 1, 0, 0), Code().stop().record()}, {place(on)}, {Code().stop().record()}, {removal(1)}};
    t.labels = {{2, "far"}, {4, "gone"}};
    return t;
}

}  // namespace

TEST(a_shape_is_where_it_was_put) {
    Timeline t;
    t.frames = {{put(1, 1, 16, 8)}};
    ScreenPlayer p(parsed(screen(t, {rectangle(16, 16, kRed)})));
    const Picture a(p);
    CHECK(near(a.at(17, 9), 255, 0, 0, 255) && near(a.at(31, 23), 255, 0, 0, 255));
    CHECK(near(a.at(15, 9), 0, 0, 0, 0) && near(a.at(32, 9), 0, 0, 0, 0) && near(a.at(20, 24), 0, 0, 0, 0));
    // In another size the edges fall between pixels.
    const Picture b(p, {}, 6, 6);
    CHECK(near(b.at(2, 1), 255, 0, 0, 255));
    CHECK(b.at(1, 1).a > 100 && b.at(1, 1).a < 160);
}

TEST(every_cut_and_every_changed_byte_is_survived) {
    Timeline main, inner = walk();
    Placing add;
    add.depth = 3, add.character = 1, add.blend = 8;
    main.frames = {{put(1, 2, 4, 4, "it"), place(add), put(5, 5, 0, 0), Code().function("go", 1, Code().send("it", "gotoAndPlay", "far").local(1).op(0x3e)).record()}, {}};
    const Bytes good = screen(main, {rectangle(8, 8, kWhite, 3), sprite(inner), bitmap(0, 0, 8, 8), font("some font"), textField(4, 60, 12, 2, "text")});
    parsed(good);
    ScreenFile f;
    std::string why;
    for (size_t n = 0; n < good.size(); ++n) CHECK(!parseScreenFile(Bytes(good.begin(), good.begin() + long(n)), f, &why) && !why.empty());
    std::mt19937 random(5);
    ScreenAtlas atlas{8, 8, Bytes(256, 200)};
    int still = 0;
    for (int i = 0; i < 4000; ++i) {
        Bytes b = good;
        for (uint32_t k = 0; k < 1 + random() % 3; ++k) b[random() % b.size()] = uint8_t(random() % 3 ? random() : random() % 4);
        auto file = std::make_shared<ScreenFile>();
        if (!parseScreenFile(b, *file, &why)) continue;
        ++still;
        ScreenPlayer p(file);
        p.step(0.05f), p.call("go", {1}), p.step(0.05f);
        if (file->atlasWidth == 8 && file->atlasHeight == 8) Picture(p, atlas, 16, 16);
    }
    CHECK(still > 500);
}

TEST(what_is_not_understood_is_said) {
    Timeline t;
    t.frames = {{put(1, 1, 0, 0)}};
    CHECK(contains(refused({}), "no header"));
    CHECK(contains(refused(screen(t, {rectangle(8, 8, kRed)}, 0, 64)), "no size"));
    CHECK(contains(refused(screen(t, {rectangle(8, 8, kRed, -1, 1)})), "gradient"));
    CHECK(contains(refused(screen(t, {rectangle(8, 8, kRed, -1, 9)})), "unknown fill"));
    CHECK(contains(refused(screen(t, {bitmap(4, 0, 5, 1)})), "outside of the picture"));
    CHECK(contains(refused(screen(t, {bitmap(0xfffffff0u, 0, 32, 1)})), "outside of the picture"));
    CHECK(contains(refused(screen(t, {Out().u32(6).b})), "unknown kind"));
    Timeline strange = t;
    strange.frames[0].push_back({99, {1, 2}});
    CHECK(contains(refused(screen(strange, {})), "unknown record"));
    Timeline label = t;
    label.labels = {{5, "x"}};
    CHECK(contains(refused(screen(label, {})), "label"));
    // A triangle with a corner that is not there: the last index of the only shape.
    Bytes b = screen(t, {rectangle(8, 8, kRed)});
    b[b.size() - 5] = 4;
    CHECK(contains(refused(b), "bad triangle"));
}

TEST(numbers_that_lead_nowhere_show_nothing) {
    Timeline t;
    t.frames = {{put(1, 700, 0, 0), put(2, 1, 0, 0), put(3, 2, 0, 0)}};
    ScreenPlayer p(parsed(screen(t, {rectangle(8, 8, kRed, 55), textField(66, 40, 12, 0, "x")})));
    CHECK(near(Picture(p).at(2, 2), 0, 0, 0, 0));
}

TEST(sprites_within_themselves_come_to_an_end) {
    Timeline t, self;
    t.frames = {{put(1, 1, 0, 0)}};
    self.frames = {{put(1, 1, 0, 0), put(2, 1, 1, 0), put(3, 1, 2, 0)}};
    ScreenPlayer p(parsed(screen(t, {sprite(self)})));
    p.step(0.1f);
    Picture{p};
}

TEST(timelines_play_stop_jump_and_go_round) {
    Timeline main;
    main.frames = {{put(1, 2, 0, 0, "it"), Code().function("go", 1, Code().send("it", "gotoAndPlay", "far")).function("end", 0, Code().send("it", "gotoAndStop", "gone")).function("start", 0, Code().send("it", "gotoAndStop", "1")).record()}};
    ScreenPlayer p(parsed(screen(main, {rectangle(8, 8, kRed), sprite(walk())})));
    CHECK(!p.step(0.5f));  // it stands still, so there is nothing new
    CHECK(near(Picture(p).at(2, 2), 255, 0, 0, 255));
    const uint64_t before = p.version();
    CHECK(p.call("go", {0}) && p.version() != before);
    CHECK(near(Picture(p).at(34, 2), 255, 0, 0, 255) && near(Picture(p).at(2, 2), 0, 0, 0, 0));
    p.step(0.25f);
    CHECK(near(Picture(p).at(34, 2), 255, 0, 0, 255));  // stopped before it is gone
    CHECK(p.call("end") && near(Picture(p).at(34, 2), 0, 0, 0, 0));
    CHECK(p.call("start") && near(Picture(p).at(2, 2), 255, 0, 0, 255));
    CHECK(!p.call("nothing like it"));

    Timeline round;  // without any stop
    round.frames = {{put(1, 1, 0, 0)}, {}, {removal(1)}, {}};
    ScreenPlayer q(parsed(screen(round, {rectangle(8, 8, kRed)})));
    std::string shown;
    for (int i = 0; i < 8; ++i) shown += Picture(q).at(2, 2).a ? '1' : '0', q.step(1.0f / 60 + 1e-5f);
    CHECK(shown == "11001100");
}

TEST(scripts_ask_for_sounds_and_end_themselves) {
    Timeline t;
    // f(a): plays a sound if a is 2, else switches the screen off
    Code yes, no, body;
    yes.say("playSound", "some/sound").say("ReactivateUse", "");
    no.say("deactivate", "").op(0x99, Out().lu16(uint32_t(yes.o.b.size())).b);
    body.local(1).push(2).op(0x49).op(0x9d, Out().lu16(uint32_t(no.o.b.size())).b).o.add(no.o.b).add(yes.o.b);
    t.frames = {{put(1, 1, 0, 0), Code().function("f", 1, body).record()}, {}};
    ScreenPlayer p(parsed(screen(t, {rectangle(8, 8, kRed)})));
    CHECK(p.call("f", {2}));
    CHECK(p.takeSounds() == std::vector<std::string>{"some/sound"} && p.takeSounds().empty());
    CHECK(p.takeRequests() == std::vector<std::string>{"ReactivateUse"} && !p.finished());
    CHECK(p.call("f", {1}) && p.finished() && p.takeSounds().empty());
    CHECK(near(Picture(p).at(2, 2), 0, 0, 0, 0) && !p.step(0.1f));
}

TEST(scripts_that_never_end_are_ended) {
    Timeline t;
    Code round;
    round.push(1).op(0x17).op(0x99, Out().lu16(uint32_t(-(8 + 1 + 5))).b);
    t.frames = {{round.record()}, {Code().op(0x81, Out().lu16(0).b).op(6).record()}};
    ScreenPlayer p(parsed(screen(t, {})));
    for (int i = 0; i < 10; ++i) p.step(1.0f / 30);
    // One that calls itself.
    Timeline u;
    u.frames = {{Code().function("f", 0, Code().say("f", "").say("f", "")).record()}};
    ScreenPlayer q(parsed(screen(u, {})));
    CHECK(q.call("f"));
}

TEST(pictures_colours_and_ways_to_mix_them) {
    ScreenAtlas atlas{8, 8, Bytes(256, 0)};
    for (size_t i = 0; i < 64; ++i) {
        const bool right = i % 8 >= 4;
        atlas.rgba[i * 4 + (right ? 1 : 0)] = 200, atlas.rgba[i * 4 + 3] = 255;
    }
    Timeline t;
    t.frames = {{put(1, 1, 8, 8)}};
    const Picture a(ScreenPlayer(parsed(screen(t, {rectangle(8, 8, kWhite, 2), bitmap(0, 0, 8, 8)}))), atlas);
    CHECK(near(a.at(9, 10), 200, 0, 0, 255) && near(a.at(14, 14), 0, 200, 0, 255) && near(a.at(7, 10), 0, 0, 0, 0));
    // Its part of the picture and no more.
    const Picture b(ScreenPlayer(parsed(screen(t, {rectangle(8, 8, kWhite, 2), bitmap(4, 0, 4, 8)}))), atlas);
    CHECK(near(b.at(9, 10), 0, 200, 0, 255) && near(b.at(15, 15), 0, 200, 0, 255));

    const auto over = [&](int blend, float alpha) {
        Placing p;
        p.depth = 2, p.character = 2, p.blend = blend, p.colors = colors(1, 1, 1, alpha);
        Timeline m;
        m.frames = {{put(1, 1, 0, 0), place(p)}};
        return Picture(ScreenPlayer(parsed(screen(m, {rectangle(8, 8, {200, 100, 0, 255}), rectangle(8, 8, {100, 100, 100, 255})})))).at(3, 3);
    };
    CHECK(near(over(0, 0.5f), 150, 100, 50, 255));
    CHECK(near(over(8, 1), 255, 200, 100, 255));
    CHECK(near(over(3, 1), 78, 39, 0, 255));
}

TEST(a_mask_cuts_up_to_its_depth) {
    Placing m;
    m.depth = 1, m.character = 1, m.clipDepth = 2;
    Timeline t;
    t.frames = {{place(m), put(2, 2, 0, 0), put(3, 3, 0, 32)}};
    const Picture a(ScreenPlayer(parsed(screen(t, {rectangle(8, 8, kWhite), rectangle(32, 8, kRed), rectangle(32, 8, kGreen)}))));
    CHECK(near(a.at(4, 4), 255, 0, 0, 255) && near(a.at(12, 4), 0, 0, 0, 0) && near(a.at(12, 34), 0, 255, 0, 255));
}

TEST(letters_stand_left_right_and_in_the_middle) {
    // One letter, "é", 6 wide and 8 high, with an advance of 8.
    Out f;
    f.add({'i', 'd', 'f', '*'}).u16(10).u16(8).u16(uint32_t(-2)).u16(1);
    f.u8(6).u8(8).u8(8).u8(1).u8(8).u8(0).lu16(0).lu16(0).lu32(0xe9);
    auto font1 = std::make_shared<ScreenFont>();
    std::string why;
    CHECK(parseScreenFont(f.b, *font1, &why) && font1->find(0xe9) && !font1->find('e'));
    for (size_t n = 0; n < f.b.size(); ++n) {
        ScreenFont cut;
        CHECK(!parseScreenFont(Bytes(f.b.begin(), f.b.begin() + long(n)), cut, &why) && !why.empty());
    }
    font1->width = 6, font1->height = 8, font1->alpha.assign(48, 255);
    ScreenResources r;
    r.font = [&](const std::string& n) { return n == "the font" ? font1 : nullptr; };
    r.text = [](const std::string& s) { return s == "#key" ? std::string("\xc3\xa9\xc3\xa9") : s; };
    const auto first = [&](uint32_t align) {
        Timeline t;
        t.frames = {{put(1, 1, 0, 0)}};
        const Picture p(ScreenPlayer(parsed(screen(t, {textField(2, 64, 10, align, "#key"), font("the font")})), r));
        for (uint32_t x = 0; x < 64; ++x)
            if (p.at(x, 6).a > 200) return int(x);
        return -1;
    };
    CHECK(first(0) == 3);
    CHECK(first(1) == 64 - 2 - 16 + 1);
    CHECK(first(2) == 32 - 8 + 1);
}

TEST(the_library_says_what_is_missing) {
    Timeline t;
    t.frames = {{put(1, 1, 0, 0), put(2, 2, 32, 32)}};
    const Bytes file = screen(t, {rectangle(8, 8, kWhite, 3), rectangle(8, 8, kRed), bitmap(0, 0, 8, 8)});
    int reads = 0;
    ScreenLibrary library([&](const std::string& path, Bytes& out, std::string& error) {
        ++reads;
        if (path == "generated/swf/there.bswf") return out = file, true;
        return error = path + " is missing", false;
    });
    std::string why;
    CHECK(!library.load("swf/other.swf", why) && contains(why, "generated/swf/other.bswf"));
    const auto data = library.load("SWF\\There.swf", why);
    CHECK(data && contains(data->problem, "there.bimage"));
    const int before = reads;
    CHECK(library.load("swf/there.swf", why) == data && reads == before);
    // Without its bitmaps the rest is still to be seen.
    const Picture p(ScreenPlayer(data->file), data->atlas);
    CHECK(near(p.at(2, 2), 0, 0, 0, 0) && near(p.at(34, 34), 255, 0, 0, 255));
    CHECK(!library.font("no such font"));
}

int main() { return check::runAll(); }
