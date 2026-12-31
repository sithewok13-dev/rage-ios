// Virtual textures, simplified geometry and moving instances, on made-up scenes.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <functional>
#include <map>
#include <random>
#include <stdexcept>
#include <thread>

#include "engine/render/etc2.h"
#include "engine/render/page_room.h"
#include "engine/render/preview/software_renderer.h"
#include "engine/render/simplify.h"
#include "engine/render/wounds.h"
#include "engine/scene/test_level.h"
#include "engine/scene/surface_brightness.h"
#include "tests/check.h"

using namespace rage;

namespace {

// Each page is one colour: red tells the level, green and blue the place.
struct FakePages : VirtualTextureSource {
    enum Fault { Fine, Missing, Throws, NoMemory, WrongSize, Truncated };
    VirtualTextureInfo v;
    std::atomic<size_t> reads{0};
    std::function<Fault(uint32_t, uint32_t, uint32_t)> fault;
    explicit FakePages(uint32_t wide) {
        v.widthPages = wide, v.pageSize = 32, v.border = 4, v.srgb = false;
        for (v.levels = 1; wide >> v.levels; ++v.levels) {}
    }
    VirtualTextureInfo info() const override { return v; }
    static int red(uint32_t level) { return 250 - int(level) * 25; }
    bool readPage(uint32_t level, uint32_t x, uint32_t y, Texture& out) override {
        ++reads;
        const Fault f = fault ? fault(level, x, y) : Fine;
        if (f == Missing) return false;
        if (f == Throws) throw std::runtime_error("damaged");
        if (f == NoMemory) throw std::bad_alloc();
        out = Texture();
        out.width = out.height = f == WrongSize ? 16 : v.pageSize;
        out.srgb = false;
        out.data.resize(layoutMips(out, 1));
        for (size_t i = 0; i < out.data.size(); i += 4)
            out.data[i] = uint8_t(red(level)), out.data[i + 1] = uint8_t(x * 7), out.data[i + 2] = uint8_t(y * 7), out.data[i + 3] = 255;
        if (f == Truncated) out.data.resize(100);
        return true;
    }
};

// A floor of size x size metres on which the whole texture is stretched, in tiles of one page.
Scene floorScene(uint32_t wide, float size, std::shared_ptr<FakePages>* source = nullptr, bool placed = true) {
    Scene s;
    auto pages = std::make_shared<FakePages>(wide);
    if (source) *source = pages;
    s.virtualTextures.push_back(pages);
    Material m;
    m.name = "floor", m.unlit = true, m.virtualTexture = 0;
    s.materials.push_back(m);
    Mesh mesh;
    mesh.name = "floor";
    for (uint32_t y = 0; y < wide; ++y)
        for (uint32_t x = 0; x < wide; ++x) {
            const uint32_t at = uint32_t(mesh.vertices.size());
            for (uint32_t i = 0; i < 4; ++i) {
                Vertex v;
                v.uv = {float(x + (i & 1)) / float(wide), float(y + (i >> 1)) / float(wide)};
                v.position = {v.uv.x * size, v.uv.y * size, 0};
                v.normal = {0, 0, 1}, v.tangent = {1, 0, 0, 1};
                mesh.vertices.push_back(v);
            }
            for (uint32_t i : {0, 1, 2, 2, 1, 3}) mesh.indices.push_back(at + i);
        }
    Submesh u;
    u.indexCount = uint32_t(mesh.indices.size());
    mesh.submeshes.push_back(u);
    s.meshes.push_back(mesh);
    if (placed) s.instances.push_back({0, Mat4()});
    finalize(s);
    return s;
}

PageStreamer::View above(float x, float y, float height) {
    PageStreamer::View v;
    v.eye = {x, y, height};
    v.viewProjection = perspectiveReversedInfinite(radians(65), 1.5f, 0.05f) * viewFromAngles(v.eye, 0, radians(-89));
    v.pixelsPerRadian = 600;
    return v;
}

// What a renderer does, with a record of which page is in which tile.
struct Client {
    PageStreamer s;
    std::vector<PageStreamer::Upload> uploads;
    std::vector<PageStreamer::TableChange> changes;
    std::vector<std::array<uint8_t, 3>> tiles;       // colour, by slot of pool 0
    std::vector<std::vector<uint32_t>> copies;       // of texture 0's tables, updated from changes only
    Client(const Scene& scene, size_t bytes, unsigned threads = 2) : s(scene, bytes, threads) {
        for (uint32_t l = 0; l < s.info(0).levels; ++l) {
            const size_t w = s.info(0).widthPages >> l;
            copies.emplace_back(w * w, kNoPage);
        }
        const PagePool& p = s.pools()[0];
        tiles.resize(size_t(p.layers) * p.tilesPerSide * p.tilesPerSide);
    }
    size_t take(size_t most) {
        s.take(most, uploads, changes);
        const PagePool& p = s.pools()[0];
        for (const auto& u : uploads) {
            CHECK(u.x < p.tilesPerSide && u.y < p.tilesPerSide && u.layer < p.layers);
            const size_t slot = (size_t(u.layer) * p.tilesPerSide + u.y) * p.tilesPerSide + u.x;
            CHECK(slot < p.capacity);
            tiles.at(slot) = {u.tile.data[0], u.tile.data[1], u.tile.data[2]};
        }
        for (const auto& c : changes) {
            const uint32_t wide = s.info(0).widthPages >> c.level;
            CHECK(c.x + c.width <= wide && c.y + c.height <= wide);
            for (uint32_t y = c.y; y < c.y + c.height; ++y)
                for (uint32_t x = c.x; x < c.x + c.width; ++x) copies[c.level][size_t(y) * wide + x] = s.table(0, c.level)[size_t(y) * wide + x];
        }
        return uploads.size();
    }
    void settle() {
        while (s.wait()) take(16);
    }
    // Every entry leads to a tile that really holds that page or its nearest loaded ancestor.
    void checkTables() {
        const PagePool& p = s.pools()[0];
        size_t wrong = 0;
        for (uint32_t l = 0; l < s.info(0).levels; ++l) {
            const uint32_t wide = s.info(0).widthPages >> l;
            for (uint32_t i = 0; i < wide * wide; ++i) {
                const uint32_t entry = copies[l][i];
                wrong += entry != s.table(0, l)[i];
                if (entry == kNoPage) {
                    wrong += l + 1 < s.info(0).levels && copies[l + 1][size_t(i / wide / 2) * (wide / 2) + i % wide / 2] != kNoPage;
                    continue;
                }
                const PageEntry e = PageEntry::unpack(entry);
                const auto& t = tiles.at((size_t(e.layer) * p.tilesPerSide + e.y) * p.tilesPerSide + e.x);
                wrong += e.level < l || t[0] != FakePages::red(e.level) || t[1] != uint8_t((i % wide >> (e.level - l)) * 7) ||
                         t[2] != uint8_t((i / wide >> (e.level - l)) * 7);
                if (e.level > l) wrong += entry != copies[l + 1][size_t(i / wide / 2) * (wide / 2) + i % wide / 2];
            }
        }
        CHECK(wrong == 0);
    }
    uint32_t levelAt(uint32_t x, uint32_t y) const { return PageEntry::unpack(s.table(0, 0)[size_t(y) * s.info(0).widthPages + x]).level; }
};

Material flat(Vec4 color, AlphaMode mode = AlphaMode::Opaque) {
    Material m;
    m.name = "flat", m.unlit = true, m.baseColor = color, m.alphaMode = mode;
    return m;
}
// A square facing -X, centred on the origin.
Mesh card(float half, uint32_t material) {
    Mesh m;
    m.name = "card" + std::to_string(material);
    for (int i = 0; i < 4; ++i) {
        Vertex v;
        v.position = {0, i & 1 ? -half : half, i & 2 ? half : -half};
        v.normal = {-1, 0, 0}, v.tangent = {0, -1, 0, 1};
        m.vertices.push_back(v);
    }
    m.indices = {0, 1, 2, 2, 1, 3};
    Submesh u;
    u.indexCount = 6, u.material = material;
    m.submeshes.push_back(u);
    return m;
}
RenderParams lookingAlongX() {
    RenderParams p;
    p.width = 60, p.height = 60, p.threads = 1;
    p.view = viewFromAngles({0, 0, 0}, 0, 0);
    return p;
}
bool isColor(const Image& i, uint32_t x, uint32_t y, int r, int g, int b) {
    const uint8_t* p = i.pixel(x, y);
    return std::abs(p[0] - r) < 4 && std::abs(p[1] - g) < 4 && std::abs(p[2] - b) < 4;
}

}  // namespace

TEST(a_surface_has_a_brightness_of_its_own) {
    std::shared_ptr<FakePages> pages;
    Scene s = floorScene(8, 80, &pages);
    const auto shade = [](int level, float x, float y) { return (float(FakePages::red(level)) * 0.3f + x * 7 * 0.59f + y * 7 * 0.11f) / 255; };
    {
        // All of it on one page of the coarsest level.
        SurfaceBrightness b(s);
        CHECK_NEAR(b.of(s.meshes[0]), shade(3, 0, 0), 1e-3);
        CHECK(pages->reads == 1);
        b.of(s.meshes[0]);
        CHECK(pages->reads == 1);
    }
    {
        // One that has a quarter of the texture for itself: the lower right one.
        Scene part = s;
        part.materials[0].virtualRect = {0.5f, 0.5f, 0.5f, 0.5f};
        SurfaceBrightness b(part);
        CHECK_NEAR(b.of(part.meshes[0]), shade(2, 1, 1), 1e-3);
        // Without that page there is the next one.
        pages->fault = [](uint32_t level, uint32_t, uint32_t) { return level == 2 ? FakePages::Missing : FakePages::Fine; };
        CHECK_NEAR(SurfaceBrightness(part).of(part.meshes[0]), shade(3, 0, 0), 1e-3);
        pages->fault = [](uint32_t, uint32_t, uint32_t) { return FakePages::Missing; };
        CHECK(SurfaceBrightness(part).of(part.meshes[0]) < 0);
    }
    // Damaged ones, and one that has no such texture.
    for (const auto bad : {FakePages::Throws, FakePages::Truncated}) {
        pages->fault = [bad](uint32_t, uint32_t, uint32_t) { return bad; };
        CHECK(SurfaceBrightness(s).of(s.meshes[0]) < 0);
    }
    pages->fault = nullptr;
    s.meshes[0].indices[0] = 1u << 30, s.meshes[0].vertices[1].uv.x = NAN;
    CHECK(SurfaceBrightness(s).of(s.meshes[0]) > 0);
    s.materials[0].virtualTexture = kNone;
    CHECK(SurfaceBrightness(s).of(s.meshes[0]) < 0);
    CHECK(SurfaceBrightness(s).of(Mesh()) < 0);
}

TEST(etc2_blocks) {
    std::mt19937 random(5);
    double error = 0;
    for (int n = 0; n < 400; ++n) {
        uint8_t in[64], out[64], block[16];
        const int base[4] = {int(random() % 200), int(random() % 200), int(random() % 200), int(random() % 200)};
        const int step = int(random() % 14);
        for (int i = 0; i < 16; ++i)
            for (int c = 0; c < 4; ++c) in[i * 4 + c] = uint8_t(base[c] + (i % 4 + i / 4) * step / 2);
        encodeEacAlpha(in, block);
        encodeEtc2Rgb(in, block + 8);
        decodeEtc2Rgba(block, out);
        for (int i = 0; i < 64; ++i) error += (in[i] - out[i]) * (in[i] - out[i]);
        // The colour half alone decodes to the same colours.
        uint8_t rgb[64];
        decodeEtc2Rgb(block + 8, rgb);
        for (int i = 0; i < 64; ++i) CHECK(rgb[i] == (i % 4 == 3 ? 255 : out[i]));
    }
    CHECK(error / (400 * 64) < 20);
    // Any bits decode to something.
    for (int n = 0; n < 2000; ++n) {
        uint8_t block[16], out[64];
        for (uint8_t& b : block) b = uint8_t(random());
        decodeEtc2Rgba(block, out);
    }
}

// Whoever makes this faster: the blocks were always the same so far, and pictures can be compared because of that.
TEST(etc2_blocks_are_the_same_as_ever) {
    uint32_t r = 1;
    uint64_t rgb = 0xcbf29ce484222325ull, alpha = rgb;
    for (uint32_t b = 0; b < 20000; ++b) {
        uint8_t in[64], block[8];
        const auto next = [&] { return r = r * 1664525 + 1013904223, r >> 16; };
        const uint32_t wide = 1 + next() % (b % 2 ? 24 : 256), slope = next() % 20, from = next() % 256;
        for (uint32_t i = 0; i < 64; ++i) in[i] = uint8_t(from + (b % 3 ? next() % wide : 0) + slope * (i / 4 % 4) + i % 4 * (b % 5));
        encodeEtc2Rgb(in, block);
        for (uint8_t v : block) rgb = (rgb ^ v) * 0x100000001b3ull;
        encodeEacAlpha(in, block);
        for (uint8_t v : block) alpha = (alpha ^ v) * 0x100000001b3ull;
    }
    CHECK(rgb == 0x2195b436f0c595e2ull && alpha == 0x3e5d4b34e3216fa3ull);
}

// The sum is what a decoder by somebody else (texture2ddecoder 1.0.6) makes of the same blocks: all five kinds, and alpha.
TEST(etc2_is_read_as_others_read_it) {
    uint32_t r = 1;
    uint64_t sum = 0xcbf29ce484222325ull;
    for (uint32_t n = 0; n < 50000; ++n) {
        uint8_t block[16], out[64];
        for (uint8_t& b : block) r = r * 1664525 + 1013904223, b = uint8_t(r >> 16);
        decodeEtc2Rgba(block, out);
        for (uint8_t v : out) sum = (sum ^ v) * 0x100000001b3ull;
    }
    CHECK(sum == 0x3ba62898fac25b00ull);
}

TEST(streamer_loads_what_the_view_needs) {
    std::shared_ptr<FakePages> source;
    Client c(floorScene(32, 64, &source), size_t(64) << 20);
    CHECK(c.s.stats().pagesInUse == 1024 + 256 + 64 + 16 + 4 + 1);
    c.s.setView(above(10, 10, 2));
    c.settle();
    c.checkTables();
    CHECK(c.levelAt(5, 5) == 0);    // right below: 24 texels on 2 m
    CHECK(c.s.stats().waiting == 0 && c.s.stats().failed == 0);
    const size_t before = source->reads;
    c.s.setView(above(10.001f, 10, 2));  // as good as the same place
    c.settle();
    CHECK(source->reads == before);
    // From high up one texel covers less than a pixel, so coarse pages do.
    Client far(floorScene(32, 64, &source), size_t(64) << 20);
    far.s.setView(above(32, 32, 1000));
    far.settle();
    far.checkTables();
    CHECK(far.levelAt(16, 16) >= 1);
    CHECK(far.s.stats().loaded < c.s.stats().loaded);
}

TEST(streamer_fetches_everything_before_the_first_picture) {
    for (size_t least : {1, 32, 1000}) {
        std::shared_ptr<FakePages> one, two;
        Client a(floorScene(32, 64, &one), size_t(64) << 20), b(floorScene(32, 64, &two), size_t(64) << 20);
        a.s.setView(above(10, 10, 2)), b.s.setView(above(10, 10, 2));
        a.settle();
        size_t pages = 0;
        while (b.s.fetch(least)) pages += b.take(64);  // comes to an end though fewer than `least` are left
        b.checkTables();
        CHECK(pages == b.s.stats().loaded && pages == a.s.stats().loaded && two->reads == one->reads);
        CHECK(b.s.stats().waiting == 0 && !b.s.fetch(least));
    }
    // Damaged pages are counted and do not hold it up, not even when all of them are.
    for (bool all : {false, true}) {
        std::shared_ptr<FakePages> source;
        const Scene scene = floorScene(32, 64, &source);
        source->fault = [all](uint32_t level, uint32_t x, uint32_t) { return !all && (level || x % 2) ? FakePages::Fine : x % 4 ? FakePages::Throws : FakePages::Missing; };
        Client c(scene, size_t(64) << 20);
        c.s.setView(above(10, 10, 2));
        size_t pages = 0;
        while (c.s.fetch(32)) pages += c.take(64);
        c.checkTables();
        CHECK(c.s.stats().failed > 0 && pages == c.s.stats().loaded && (pages == 0) == all);
    }
}

TEST(pages_that_found_no_memory_are_asked_for_again) {
    std::shared_ptr<FakePages> source;
    Client c(floorScene(32, 64, &source), size_t(64) << 20);
    std::atomic<bool> none{true};
    source->fault = [&none](uint32_t, uint32_t x, uint32_t) { return none && x % 2 ? FakePages::NoMemory : FakePages::Fine; };
    c.s.setView(above(10, 10, 2));
    while (c.s.fetch(32)) c.take(64);  // comes to an end all the same
    c.settle();
    c.checkTables();
    const size_t before = c.s.stats().loaded, there = c.s.stats().pagesInUse;
    CHECK(before > 0 && before < there && c.s.stats().failed == 0);
    none = false;
    c.s.setView(above(14, 10, 2));
    c.settle();
    c.checkTables();
    CHECK(c.s.stats().loaded == there && c.s.stats().failed == 0);
}

TEST(streamer_reads_every_page_once_while_plans_change) {
    std::shared_ptr<FakePages> source;
    Client c(floorScene(32, 64, &source), size_t(64) << 20);
    c.s.setView(above(10, 10, 2));
    // Pages that were read but not copied yet must not be read again by the next plan.
    for (int i = 0; i < 30; ++i) {
        c.s.addFeedback({{0, 0, uint32_t(i), 20}});
        c.take(2);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    c.settle();
    c.checkTables();
    const PageStreamer::Stats s = c.s.stats();
    CHECK(s.plans >= 2 && s.planMs >= 0 && s.waiting == 0);
    CHECK(s.loaded <= source->reads && source->reads <= s.loaded + 20);  // a report is forgotten after some others
}

TEST(sets_of_pages) {
    PageSet s;
    CHECK(!s.has(0) && s.size() == 0);
    for (uint64_t i = 0; i < 5000; ++i) CHECK(s.insert(i * i * 977) == true);
    CHECK(s.size() == 5000 && !s.insert(977) && s.has(0) && s.has(4999ull * 4999 * 977) && !s.has(978));
}

TEST(streamer_stays_within_its_pool_while_moving) {
    const size_t page = 32 * 32 * 4, budget = 100 * page;
    std::shared_ptr<FakePages> source;
    Client c(floorScene(32, 64, &source), budget);
    size_t bytes = 0;
    for (const PagePool& p : c.s.pools()) bytes += p.bytes();
    CHECK(bytes <= budget && c.s.stats().capacity <= 100 && c.s.stats().capacity >= 50);
    for (int i = 0; i < 40; ++i) {
        c.s.setView(above(2 + 1.5f * float(i), 32, 1.5f));
        if (i % 8 == 7) c.settle();
        for (int k = 0; k < 3; ++k) CHECK(c.take(4) <= 4);
        c.checkTables();
        CHECK(c.s.stats().loaded <= c.s.stats().capacity);
        CHECK(c.s.table(0, 5)[0] == c.copies[5][0]);
    }
    c.settle();
    c.checkTables();
    CHECK(c.levelAt(30, 16) == 0);  // where it is now
    CHECK(c.levelAt(1, 16) > 0);    // where it started
    CHECK(source->reads > c.s.stats().capacity);
}

TEST(streamer_reads_again_what_the_textures_lost) {
    std::shared_ptr<FakePages> source;
    Client c(floorScene(32, 64, &source), size_t(64) << 20);
    c.s.setView(above(10, 10, 2));
    c.settle();
    const size_t loaded = c.s.stats().loaded, reads = source->reads;
    CHECK(loaded > 0 && c.levelAt(5, 5) == 0);
    c.s.forget();
    CHECK(c.s.stats().loaded == 0);
    c.s.allTables(c.changes);
    for (const auto& t : c.changes)
        for (size_t i = 0; i < size_t(t.width) * t.height; ++i) c.copies[t.level][i] = c.s.table(0, t.level)[i];
    CHECK(c.s.table(0, 0)[0] == kNoPage);
    c.settle();
    c.checkTables();
    CHECK(c.s.stats().loaded == loaded && source->reads >= reads + loaded && c.levelAt(5, 5) == 0);
}

TEST(streamer_gives_up_memory) {
    for (bool keep : {true, false}) {
        std::shared_ptr<FakePages> source;
        const Scene scene = floorScene(128, 128, &source);
        Client c(scene, size_t(64) << 20);
        const uint32_t layers = c.s.pools()[0].layers;
        CHECK(layers >= 4);
        for (float x : {20.0f, 100.0f}) c.s.setView(above(x, 60, 3)), c.settle();
        CHECK(c.levelAt(100, 60) == 0);
        CHECK(!c.s.shrink(size_t(1) << 30, keep));
        c.s.setView(above(90, 60, 3));  // while a plan is being made
        CHECK(c.s.shrink(size_t(32) << 20, keep));
        CHECK(c.s.pools()[0].layers < layers && c.s.pools()[0].bytes() <= size_t(32) << 20);
        CHECK(c.s.stats().capacity == c.s.pools()[0].capacity && c.s.stats().loaded <= c.s.stats().capacity);
        if (!keep) CHECK(c.s.stats().loaded == 0);
        c.s.allTables(c.changes);
        for (const auto& t : c.changes)
            for (size_t i = 0; i < size_t(t.width) * t.height; ++i) c.copies[t.level][i] = c.s.table(0, t.level)[i];
        c.checkTables();
        c.settle();
        c.checkTables();
        CHECK(c.levelAt(90, 60) == 0);
        CHECK(c.s.shrink(1, keep) && c.s.pools()[0].layers == 1 && !c.s.shrink(1, keep));
        c.s.allTables(c.changes);
        for (const auto& t : c.changes)
            for (size_t i = 0; i < size_t(t.width) * t.height; ++i) c.copies[t.level][i] = c.s.table(0, t.level)[i];
        c.settle();
        c.checkTables();
        CHECK(c.s.stats().loaded <= c.s.stats().capacity);
    }
}

// The memory for the pages comes last as a level loads: the scene is gone by then, and there may be less than was thought.
TEST(streamer_starts_without_its_scene_and_with_less_memory) {
    for (const int halves : {0, 1, 3, 7}) {
        auto scene = std::make_unique<Scene>(floorScene(128, 128));
        Client c(*scene, size_t(64) << 20);
        for (Mesh& m : scene->meshes) std::vector<Vertex>().swap(m.vertices), std::vector<uint32_t>().swap(m.indices);
        scene.reset();
        c.s.setView(above(60, 60, 3));
        for (int i = 0; i < halves; ++i) {
            const size_t bytes = c.s.pools()[0].bytes();
            const bool least = c.s.pools()[0].layers == 1 && c.s.pools()[0].tilesPerSide <= 4;
            CHECK(c.s.shrink(bytes / 2, false, true) == !least && c.s.stats().loaded == 0);
            CHECK(least || c.s.pools()[0].bytes() <= bytes / 2);
        }
        c.settle();
        c.checkTables();
        CHECK((halves > 3 || c.levelAt(60, 60) == 0) && c.s.stats().loaded > 0 && c.s.stats().loaded <= c.s.stats().capacity);
    }
}

TEST(streamer_takes_back_what_it_gave_up) {
    for (bool keep : {true, false}) {
        const Scene scene = floorScene(128, 128);
        Client c(scene, size_t(64) << 20);
        const PagePool first = c.s.pools()[0];
        c.s.setView(above(60, 60, 3));
        c.settle();
        CHECK(c.s.grown(size_t(1) << 30).empty() && !c.s.grow({}));
        const size_t sharp = c.s.stats().loaded;
        CHECK(c.s.shrink(size_t(12) << 20, keep));
        c.s.allTables(c.changes);
        for (const auto& t : c.changes)
            for (size_t i = 0; i < size_t(t.width) * t.height; ++i) c.copies[t.level][i] = c.s.table(0, t.level)[i];
        c.settle();
        const size_t blurred = c.s.stats().loaded;
        CHECK(blurred < sharp);
        // Step by step, while he moves, and nothing that is there loses its place.
        size_t last = c.s.pools()[0].bytes();
        const size_t layer = last / c.s.pools()[0].layers;
        for (int step = 1; step < 20; ++step) {
            const size_t most = last + layer * 3 / 2;
            const std::vector<uint32_t> before(c.s.table(0, 0), c.s.table(0, 0) + 128 * 128);
            std::vector<PagePool> to;
            for (int i = 0; i < 1000 && to.empty() && c.s.pools()[0].layers < first.layers; ++i)
                if (to = c.s.grown(most); to.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            if (to.empty()) break;
            CHECK(to[0].bytes() <= most && to[0].bytes() > last && to[0].layers <= first.layers);
            last = to[0].bytes();
            CHECK(c.s.grow(to) && c.s.pools()[0].layers == to[0].layers && c.s.stats().capacity == to[0].capacity);
            CHECK(std::equal(before.begin(), before.end(), c.s.table(0, 0)));
            c.checkTables();
            c.s.setView(above(60 + float(step), 60, 3));
            c.take(5);
            c.checkTables();
        }
        CHECK(c.s.pools()[0].layers == first.layers && c.s.pools()[0].capacity == first.capacity);
        std::vector<PagePool> wrong = c.s.pools();
        ++wrong[0].layers;
        CHECK(!c.s.grow(wrong) && c.s.grown(size_t(1) << 40).empty());
        c.s.setView(above(60, 60, 3));
        c.settle();
        c.checkTables();
        CHECK(c.s.stats().loaded >= sharp && c.s.stats().waiting == 0);
    }
}

TEST(room_for_pages_comes_back_slowly) {
    constexpr size_t MB = PageRoom::kMegabyte, lots = 2000 * MB;
    PageRoom r;
    r.begin(400 * MB);
    CHECK(r.more(1000, 400 * MB, lots) == 0 && r.more(1000, 200 * MB, lots) == 0);  // nobody asked for any
    size_t now = r.cut(100, 400 * MB);
    CHECK(now == 240 * MB);
    now = r.cut(103, now);  // still the same one
    CHECK(now == 144 * MB);
    CHECK(r.more(160, now, lots) == 0 && r.more(170, now, 0) == 0 && r.more(170, now, 500 * MB) == 0);
    double at = 170;
    std::vector<size_t> steps;
    for (; at < 400; at += 1)
        if (const size_t to = r.more(at, now, lots)) CHECK(to > now && to - now <= 50 * MB), now = to, steps.push_back(to);
    CHECK(now == 400 * MB && steps.size() == 6);
    // Once more: that was too much.
    now = r.cut(at, now);
    CHECK(now == 240 * MB && r.more(at + 5000, now, lots) == 0);
    r.begin(400 * MB);
    now = r.cut(at, 400 * MB);
    CHECK(r.more(at + 61, now, lots) == 290 * MB);
    CHECK(r.cut(at, PageRoom::kSmallest) == 0);
}

TEST(streamer_puts_pages_on_screen_first) {
    Client c(floorScene(32, 64), 60 * 32 * 32 * 4);
    c.s.setView(above(32, 32, 1.5f));
    c.settle();
    CHECK(c.levelAt(1, 1) > 0);
    c.s.addFeedback({{0, 0, 1, 1}, {0, 0, 2, 1}, {7, 0, 0, 0}, {0, 9, 0, 0}, {0, 0, 99, 0}});  // some nonsense too
    c.settle();
    c.checkTables();
    CHECK(c.levelAt(1, 1) == 0 && c.levelAt(2, 1) == 0);
    const PageStreamer::Seen s = PageStreamer::Seen::unpack(3u << 28 | 5u << 14 | 9u, 2);
    CHECK(s.texture == 1 && s.level == 3 && s.y == 5 && s.x == 9);
}

TEST(streamer_reads_first_what_helps_the_most_pixels) {
    // Far away everything is as blurred as here, and is seen by few.
    std::shared_ptr<FakePages> source;
    Client c(floorScene(64, 128, &source), size_t(64) << 20, 1);  // one reader: of two, one may be long over a page
    PageStreamer::View away = above(64, 64, 500);
    c.s.setView(away);
    c.settle();
    CHECK(c.levelAt(1, 1) > 1 && c.levelAt(60, 60) > 1);
    std::mutex gate;
    source->fault = [&](uint32_t, uint32_t, uint32_t) {
        std::lock_guard<std::mutex> open(gate);
        return FakePages::Fine;
    };
    std::vector<PageStreamer::Seen> seen;
    for (uint32_t i = 0; i < 100; ++i) seen.push_back({0, 1, 20 + i % 10, 20 + i / 10, 1});
    for (uint32_t i = 0; i < 9; ++i) seen.push_back({0, 0, i % 3, i / 3, 200});
    const size_t before = c.s.stats().loaded;
    {
        std::lock_guard<std::mutex> closed(gate);  // the readers stand still until the order is made
        c.s.addFeedback(seen);
        while (c.s.stats().missing < 100) std::this_thread::sleep_for(std::chrono::milliseconds(1));  // however long that takes
    }
    while (c.s.stats().loaded < before + 30 && c.s.wait()) c.take(1);
    size_t near = 0, far = 0;
    for (uint32_t i = 0; i < 9; ++i) near += c.levelAt(i % 3, i / 3) == 0;
    for (uint32_t i = 0; i < 100; ++i) far += c.levelAt(2 * (20 + i % 10), 2 * (20 + i / 10)) <= 1;
    CHECK(near == 9 && far < 30);
    c.settle();
    c.checkTables();
    for (const PageStreamer::Seen& s : seen) CHECK(c.levelAt(s.x << s.level, s.y << s.level) <= s.level);
}

TEST(streamer_forgets_no_page_that_made_room) {
    // Going to and fro in a small pool: what the plan before had no use for makes room while the next one, which wants it again,
    // is made. At rest all has to be there.
    Client c(floorScene(64, 128), 150 * 32 * 32 * 4);
    const PageStreamer::View here = above(20, 20, 1.5f), there = above(100, 100, 1.5f);
    const auto levels = [&] {
        std::vector<uint32_t> l;
        for (uint32_t y = 7; y < 13; ++y)
            for (uint32_t x = 7; x < 13; ++x) l.push_back(c.levelAt(x, y));
        return l;
    };
    c.s.setView(here);
    c.settle();
    const std::vector<uint32_t> before = levels();
    CHECK(before[14] == 0);
    size_t wrong = 0;
    for (int i = 0; i < 60; ++i) {
        c.s.setView(there);
        for (int k = 0; k < i % 6; ++k) std::this_thread::sleep_for(std::chrono::microseconds(300)), c.take(4);
        c.s.setView(here);
        for (int k = 0; k < 40; ++k) c.take(4), std::this_thread::sleep_for(std::chrono::microseconds(50));
        c.settle();
        CHECK(c.s.stats().waiting == 0);
        wrong += levels() != before;
    }
    c.checkTables();
    CHECK(wrong == 0);
}

TEST(streamer_gives_the_room_of_past_views_to_this_one) {
    Client c(floorScene(32, 64), 60 * 32 * 32 * 4);
    c.s.setView(above(32, 32, 1.5f));
    const auto seen = [](uint32_t x, uint32_t y) {
        std::vector<PageStreamer::Seen> s;
        for (uint32_t i = 0; i < 25; ++i) s.push_back({0, 0, x + i % 5, y + i / 5});
        return s;
    };
    const auto there = [&](uint32_t x, uint32_t y) {
        size_t n = 0;
        for (const PageStreamer::Seen& s : seen(x, y)) n += c.levelAt(s.x, s.y) == 0;
        return n;
    };
    for (uint32_t i = 0; i < 3; ++i) c.s.addFeedback(seen(i * 8, 0)), c.settle();  // more than there is room for
    for (uint32_t i = 0; i < 12; ++i) c.s.addFeedback(seen(20, 24)), c.settle();   // and then standing still
    c.checkTables();
    CHECK(there(20, 24) == 25);
}

TEST(feedback_looks_at_every_row_and_column) {
    std::vector<int> all(kFeedbackScale * kFeedbackScale);
    for (uint32_t from = 0; from < kFeedbackTurns; from += kFeedbackRows) {
        std::vector<int> rows(kFeedbackScale), columns(kFeedbackScale);
        for (uint32_t i = from; i < from + kFeedbackRows; ++i) {
            const Vec2 o = feedbackOffset(i);
            ++all.at(size_t((o.y + 0.5f) * float(kFeedbackScale)) * kFeedbackScale + size_t((o.x + 0.5f) * float(kFeedbackScale)));
            CHECK(std::fabs(o.x) < 0.5f && std::fabs(o.y) < 0.5f && feedbackOffset(i + kFeedbackTurns).x == o.x);
            ++columns.at(size_t((o.x + 0.5f) * float(kFeedbackScale))), ++rows.at(size_t((o.y + 0.5f) * float(kFeedbackScale)));
        }
        for (uint32_t i = 0; i < kFeedbackScale; ++i) CHECK(rows[i] == 1 && columns[i] == 1);
    }
    for (const int n : all) CHECK(n == 1);
}

// What the small picture of feedbackOffset() would find on the floor, for a picture of this size.
struct Standing {
    Vec3 eye;
    float yaw = 0;
};
constexpr float kDown = 4, kFov = 65;  // degrees
std::vector<PageStreamer::Seen> lookedAt(const Standing& v, uint32_t width, uint32_t height, uint32_t turn, float size, const VirtualTextureInfo& info) {
    const Vec2 o = feedbackOffset(turn);
    const Vec3 ahead{std::cos(v.yaw) * std::cos(radians(kDown)), std::sin(v.yaw) * std::cos(radians(kDown)), -std::sin(radians(kDown))}, right{std::sin(v.yaw), -std::cos(v.yaw), 0}, up = cross(right, ahead);
    const float wide = std::tan(radians(kFov) / 2);
    const float payload = float(info.pageSize - 2 * info.border) * float(info.widthPages) / size;
    std::map<std::array<uint32_t, 3>, uint32_t> found;
    for (uint32_t y = 0; y < height / kFeedbackScale; ++y)
        for (uint32_t x = 0; x < width / kFeedbackScale; ++x) {
            const auto ground = [&](float px, float py, Vec2& at) {
                const Vec3 way = ahead + right * ((px * 2 - float(width)) / float(height) * wide) + up * ((1 - py / float(height) * 2) * wide);
                if (way.z > -1e-7f) return false;
                at = {v.eye.x - way.x / way.z * v.eye.z, v.eye.y - way.y / way.z * v.eye.z};
                return true;
            };
            const float px = (float(x) + 0.5f + o.x) * float(kFeedbackScale), py = (float(y) + 0.5f + o.y) * float(kFeedbackScale);
            Vec2 a, b, c;
            if (!ground(px, py, a) || !ground(px + 1, py, b) || !ground(px, py + 1, c) || std::min(a.x, a.y) < 0 || std::max(a.x, a.y) >= size) continue;
            const auto square = [](Vec2 v) { return v.x * v.x + v.y * v.y; };
            const float u = square(b - a), w = square(c - a);
            const uint32_t level = uint32_t(clampf(0.5f * std::log2(std::max(std::min(u, w), std::max(u, w) / 16) * payload * payload), 0, float(info.levels - 1)));
            const float pages = float(info.widthPages >> level) / size;
            ++found[{level, uint32_t(a.x * pages), uint32_t(a.y * pages)}];
        }
    std::vector<PageStreamer::Seen> seen;
    for (const auto& [k, n] : found) seen.push_back({0, k[0], k[1], k[2], n});
    return seen;
}

TEST(short_of_room_the_most_pixels_get_sharp) {
    Client c(floorScene(128, 128), 256 * 32 * 32 * 4);
    c.s.setView(above(64, 64, 500));
    c.settle();
    std::vector<PageStreamer::Seen> seen;
    for (uint32_t i = 0; i < 400; ++i) seen.push_back({0, 0, 60 + i % 20, 60 + i / 20, i % 7 ? 1u : 100u});
    for (int i = 0; i < 3; ++i) c.s.addFeedback(seen), c.settle();
    size_t large = 0, there = 0;
    for (const PageStreamer::Seen& s : seen)
        if (s.pixels > 1) ++large, there += c.levelAt(s.x, s.y) == 0;
    CHECK(large > 50 && there == large);
}

TEST(standing_still_ends_in_the_same_picture) {
    // More than there is room for, down to the horizon; by several ways to the same place.
    const float size = 512;
    for (const auto& picture : {std::pair<uint32_t, uint32_t>{1334, 750}, {2868, 1320}}) {
        const uint32_t width = picture.first, height = picture.second;
        Client c(floorScene(256, size), 1500 * 32 * 32 * 4);
        uint32_t turn = 0;
        const auto stand = [&](const Standing& at, int reports, bool all) {
            PageStreamer::View v;
            v.eye = at.eye;
            v.viewProjection = perspectiveReversedInfinite(radians(kFov), float(width) / float(height), 0.05f) * viewFromAngles(at.eye, at.yaw, radians(-kDown));
            v.pixelsPerRadian = float(height) / (2 * std::tan(radians(kFov) / 2));
            c.s.setView(v);
            for (int i = 0; i < reports; ++i) {
                c.s.addFeedback(lookedAt(at, width, height, turn++, size, c.s.info(0)));
                if (all) c.settle();
                else c.take(2);
            }
            c.settle();
        };
        const auto levels = [&] {
            std::vector<uint32_t> l;
            for (uint32_t y = 0; y < 256; ++y)
                for (uint32_t x = 0; x < 256; ++x) l.push_back(c.levelAt(x, y));
            return l;
        };
        const Standing here{{250, 250, 1.7f}, 0.3f};
        stand(here, 5, true);
        CHECK(!c.s.stats().atRest);
        stand(here, 70, true);
        CHECK(c.s.stats().atRest);
        const std::vector<uint32_t> first = levels();
        // What is seen is as sharp as it is wanted.
        size_t coarse = 0, looked = 0;
        for (uint32_t t = 0; t < kFeedbackTurns; ++t)
            for (const PageStreamer::Seen& s : lookedAt(here, width, height, t, size, c.s.info(0))) ++looked, coarse += c.levelAt(s.x << s.level, s.y << s.level) > s.level;
        CHECK(looked > 1000 && coarse == 0);
        // From elsewhere, in a hurry.
        stand({{180, 300, 1.7f}, 2.5f}, 12, false);
        stand({{250.2f, 250, 1.7f}, 0.35f}, 12, false);
        stand(here, 75, false);
        CHECK(c.s.stats().atRest && levels() == first);
        // After less room, and from nothing.
        const size_t bytes = c.s.pools()[0].bytes();
        if (c.s.shrink(bytes / 2)) c.settle(), CHECK(c.s.grow(c.s.grown(bytes)));
        stand(here, 3, true);
        CHECK(levels() == first);
        c.s.forget();
        stand(here, 3, true);
        CHECK(levels() == first);
        c.checkTables();
    }
}

TEST(streamer_survives_bad_pages) {
    std::shared_ptr<FakePages> source;
    const Scene scene = floorScene(16, 32, &source);
    source->fault = [](uint32_t level, uint32_t x, uint32_t y) {
        return level > 1 ? FakePages::Fine : FakePages::Fault((x + y) % 5);
    };
    Client c(scene, size_t(16) << 20);
    c.s.setView(above(16, 16, 1.5f));
    c.settle();
    c.checkTables();
    CHECK(c.s.stats().failed > 0);
    const size_t reads = source->reads;  // failed pages are not tried again
    c.s.setView(above(17, 16, 1.5f));
    c.settle();
    c.s.setView(above(16, 16, 1.5f));
    c.settle();
    CHECK(source->reads <= reads + c.s.stats().capacity);
    // Nothing at all is there.
    source->fault = [](uint32_t, uint32_t, uint32_t) { return FakePages::Missing; };
    Client none(scene, size_t(16) << 20);
    none.s.setView(above(16, 16, 1.5f));
    none.settle();
    none.checkTables();
    CHECK(none.s.stats().loaded == 0);
}

TEST(streamer_follows_dynamic_meshes) {
    const Scene s = floorScene(16, 2, nullptr, false);
    Client c(s, size_t(16) << 20);
    c.s.setView(above(0, 0, 1));
    c.settle();
    const size_t before = c.s.stats().loaded;
    CHECK(c.levelAt(3, 3) > 0);
    DynamicFrame f;
    f.add(0, Mat4::translation({0, 0, 0}));
    DynamicDraws d;
    d.build(s);
    const PageStreamer::View v = above(1, 1, 1);
    d.cull(f, v.viewProjection, v.eye);
    c.s.setView(v, streamedMeshes(f, d, v.eye));
    c.settle();
    c.checkTables();
    CHECK(c.s.stats().loaded > before && c.levelAt(3, 3) == 0);
}

TEST(streamer_goes_on_after_a_leap) {
    const Scene scene = floorScene(128, 256);
    Client c(scene, size_t(2) << 20);
    c.s.setView(above(20, 20, 3));
    c.settle();
    // While no frame is drawn the readers fill up with pages for a place that is left again at once.
    using std::chrono::milliseconds;
    c.s.setView(above(100, 20, 3));
    std::this_thread::sleep_for(milliseconds(200));
    c.s.setView(above(230, 230, 3));
    std::this_thread::sleep_for(milliseconds(200));
    for (int i = 0; i < 2000 && (i < 20 || c.s.stats().waiting > 0); ++i) {
        c.take(24);
        std::this_thread::sleep_for(milliseconds(2));
    }
    CHECK(c.s.stats().waiting == 0);
}

TEST(pages_come_with_how_they_reflect) {
    const Scene level = makeTestLevel();
    PageStreamer s(level, size_t(4) << 20);
    CHECK(s.pools().size() == 1 && s.pools()[0].shines);
    PagePool plain = s.pools()[0];
    plain.shines = false;
    CHECK(s.pools()[0].bytes() * 16 == plain.bytes() * 17);
    s.setView(above(9, 7, 2));
    std::vector<PageStreamer::Upload> uploads;
    std::vector<PageStreamer::TableChange> changes;
    size_t pages = 0;
    while (s.wait()) {
        s.take(8, uploads, changes);
        for (const PageStreamer::Upload& u : uploads) {
            ++pages;
            CHECK(u.tile.width == 64 && u.shine.width == 64 / kShinePart && u.shine.mips.size() == u.tile.mips.size());
        }
    }
    CHECK(pages > 0 && s.stats().failed == 0);
}

TEST(streamer_can_be_destroyed_while_busy) {
    for (int i = 0; i < 20; ++i) {
        Client c(floorScene(32, 64), size_t(4) << 20, 3);
        c.s.setView(above(float(i), 32, 1.5f));
        if (i % 2) c.take(4);
    }
    Scene empty = makeTestLevel();
    empty.virtualTextures.clear();
    for (Material& m : empty.materials) m.virtualTexture = kNone;
    PageStreamer s(empty, size_t(4) << 20);
    s.setView(above(0, 0, 1));
    CHECK(!s.wait());
}

TEST(software_shows_the_right_page) {
    const Scene s = floorScene(8, 8);
    RenderParams p;
    p.width = 90, p.height = 60, p.threads = 1;
    p.eye = {4.5f, 4.5f, 1};
    p.view = viewFromAngles(p.eye, 0, radians(-90));
    const Image i = renderSoftware(s, p);
    const uint8_t* c = i.pixel(45, 30);
    const int level0 = 250;
    CHECK_NEAR(c[0], level0, 3);
    CHECK_NEAR(c[1], 4 * 7, 3);
    CHECK_NEAR(c[2], 4 * 7, 3);
}

TEST(culling_by_distance_and_size) {
    Scene s;
    s.materials = {flat({1, 1, 1, 1})};
    s.meshes = {card(0.5f, 0)};
    s.meshes[0].submeshes[0].drawDistance = 10;
    Submesh coarse = s.meshes[0].submeshes[0];
    coarse.nearDistance = 10, coarse.drawDistance = 0;
    s.meshes[0].submeshes.push_back(coarse);
    s.instances = {{0, Mat4::translation({5, 0, 0})}, {0, Mat4::translation({50, 0, 0})}};
    finalize(s);
    DrawList list;
    list.build(s);
    VisibleSet v;
    const Mat4 vp = perspectiveReversedInfinite(1, 1, 0.1f) * viewFromAngles({0, 0, 0}, 0, 0);
    list.cull(vp, {0, 0, 0}, v);
    CHECK(v.solid.size() == 2);  // one version of each
    for (uint32_t i : v.solid) CHECK(list.items()[i].submesh == list.items()[i].instance);
    list.cull(vp, {0, 0, 0}, v, 0.05f);
    CHECK(v.solid.size() == 1);
    CHECK(sceneStats(s).triangles == 4);  // stand-ins do not count
    CHECK(collisionFromGeometry(s).indices.size() == 12);
}

TEST(distant_levels_keep_the_shape) {
    // A bumpy sheet of 64 x 64 quads, 32 m wide.
    Mesh m;
    constexpr uint32_t n = 64;
    for (uint32_t y = 0; y <= n; ++y)
        for (uint32_t x = 0; x <= n; ++x) {
            Vertex v;
            v.position = {float(x) * 0.5f, float(y) * 0.5f, 0.02f * std::sin(float(x * 3 + y))};
            v.normal = {0, 0, 1}, v.tangent = {1, 0, 0, 1}, v.uv = {float(x) / n, float(y) / n};
            m.vertices.push_back(v);
        }
    for (uint32_t y = 0; y < n; ++y)
        for (uint32_t x = 0; x < n; ++x) {
            const uint32_t a = y * (n + 1) + x;
            for (uint32_t i : {a, a + 1, a + n + 1, a + n + 1, a + 1, a + n + 2}) m.indices.push_back(i);
        }
    Submesh u;
    u.indexCount = uint32_t(m.indices.size());
    m.submeshes.push_back(u);
    Scene s;
    s.materials = {flat({1, 1, 1, 1})};
    s.meshes = {m};
    s.instances = {{0, Mat4()}};
    finalize(s);
    SimplifyOptions o;
    addDistantLevels(s.meshes[0], s.materials, o);
    CHECK(validate(s));
    const Mesh& r = s.meshes[0];
    CHECK(r.submeshes.size() >= 3);
    CHECK(r.submeshes[0].nearDistance == 0 && r.submeshes[0].indexCount == u.indexCount);
    std::vector<Submesh> levels = r.submeshes;
    std::sort(levels.begin(), levels.end(), [](const Submesh& a, const Submesh& b) { return a.nearDistance < b.nearDistance; });
    for (size_t i = 0; i < levels.size(); ++i) {
        // Without gaps in distance, each smaller than the one before, and with nearly the same area and extent.
        if (i) CHECK(levels[i].nearDistance == levels[i - 1].drawDistance && levels[i].indexCount < levels[i - 1].indexCount);
        double area = 0;
        Aabb box;
        for (uint32_t k = 0; k < levels[i].indexCount; k += 3) {
            const uint32_t* t = &r.indices[levels[i].firstIndex + k];
            const Vec3 a = r.vertices[t[0]].position;
            area += cross(r.vertices[t[1]].position - a, r.vertices[t[2]].position - a).z / 2;
            for (int j = 0; j < 3; ++j) box.add(r.vertices[t[j]].position);
        }
        const float slack = std::max(0.01f, levels[i].nearDistance * o.error * 2);
        CHECK_NEAR(area, 1024, 4 * 32 * slack);
        CHECK(box.max.x > 32 - slack && box.min.x < slack);
    }
    CHECK(levels.back().drawDistance == 0);
}

TEST(a_sign_keeps_its_own_picture_from_afar) {
    // A board and its picture 3 cm before it, side by side in a virtual texture. A cube takes in both.
    Mesh m;
    constexpr uint32_t n = 48;
    for (int layer = 0; layer < 2; ++layer) {
        const uint32_t first = uint32_t(m.vertices.size());
        for (uint32_t y = 0; y <= n; ++y)
            for (uint32_t x = 0; x <= n; ++x) {
                Vertex v;
                v.position = {float(x) * 0.02f, float(y) * 0.02f, 0.03f * float(layer)};
                v.normal = {0, 0, 1}, v.tangent = {1, 0, 0, 1}, v.uv = {(float(x) / n + float(layer) * 1.1f) * 0.002f, float(y) / n * 0.002f};
                m.vertices.push_back(v);
            }
        for (uint32_t y = 0; y < n; ++y)
            for (uint32_t x = 0; x < n; ++x) {
                const uint32_t a = first + y * (n + 1) + x;
                for (uint32_t i : {a, a + 1, a + n + 1, a + n + 1, a + 1, a + n + 2}) m.indices.push_back(i);
            }
    }
    Submesh u;
    u.indexCount = uint32_t(m.indices.size());
    m.submeshes.push_back(u);
    std::vector<Material> materials = {flat({1, 1, 1, 1})};
    materials[0].virtualTexture = 0;
    addDistantLevels(m, materials, {});
    CHECK(m.submeshes.size() >= 3);
    for (size_t i = 1; i < m.submeshes.size(); ++i) {
        double area[2] = {};
        for (uint32_t k = 0; k < m.submeshes[i].indexCount; k += 3) {
            const uint32_t* t = &m.indices[m.submeshes[i].firstIndex + k];
            const uint32_t layer = t[0] / ((n + 1) * (n + 1));
            CHECK(t[1] / ((n + 1) * (n + 1)) == layer && t[2] / ((n + 1) * (n + 1)) == layer);
            const Vec3 a = m.vertices[t[0]].position;
            area[layer] += cross(m.vertices[t[1]].position - a, m.vertices[t[2]].position - a).z / 2;
        }
        const double slack = m.submeshes[i].nearDistance * SimplifyOptions().error * 4;
        CHECK_NEAR(area[0], 0.96 * 0.96, slack);
        CHECK_NEAR(area[1], 0.96 * 0.96, slack);
    }
}

TEST(a_thin_beam_keeps_its_front_from_afar) {
    // 2 m by 0.5 m and 4 cm thick, in one piece of the texture, with a dark board right behind its front.
    Mesh m;
    const auto face = [&](Vec3 at, Vec3 x, Vec3 y, float u) {
        const uint32_t first = uint32_t(m.vertices.size());
        for (int k = 0; k < 4; ++k) {
            Vertex v;
            v.position = at + x * float(k & 1) + y * float(k >> 1), v.normal = normalize(cross(x, y)), v.tangent = {1, 0, 0, 1};
            v.uv = {(u + float(k & 1)) * 0.001f, float(k >> 1) * 0.001f};
            m.vertices.push_back(v);
        }
        for (uint32_t i : {0u, 1u, 2u, 2u, 1u, 3u}) m.indices.push_back(first + i);
    };
    face({0, 0, 0.04f}, {2, 0, 0}, {0, 0.5f, 0}, 0), face({2, 0, 0.04f}, {0, 0, -0.04f}, {0, 0.5f, 0}, 1), face({2, 0, 0}, {-2, 0, 0}, {0, 0.5f, 0}, 2);
    for (int i = 0; i < 40; ++i) face({3 + float(i) * 0.01f, 0, 0}, {0.01f, 0, 0}, {0, 0.01f, 0}, 10);  // so that a level is worth it
    Submesh u;
    u.indexCount = uint32_t(m.indices.size());
    m.submeshes.push_back(u);
    std::vector<Material> materials = {flat({1, 1, 1, 1})};
    materials[0].virtualTexture = 0;
    SimplifyOptions o;
    o.distances = std::vector<float>(1, 30.0f);
    addDistantLevels(m, materials, o);
    CHECK(m.submeshes.size() == 2 && m.submeshes[1].indexCount < m.submeshes[0].indexCount);
    bool front = false;
    for (uint32_t k = 0; k < m.submeshes.back().indexCount; k += 3) {
        const uint32_t* t = &m.indices[m.submeshes.back().firstIndex + k];
        const Vec3 a = m.vertices[t[0]].position, b = m.vertices[t[1]].position, c = m.vertices[t[2]].position;
        if (cross(b - a, c - a).z < 0.5f) continue;
        front = true;
        for (Vec3 p : {a, b, c}) CHECK_NEAR(p.z, 0.04f, 1e-6f);
    }
    CHECK(front);
}

TEST(dynamic_instances_are_skinned) {
    Scene s;
    s.materials = {flat({1, 0, 0, 1})};
    s.meshes = {card(0.5f, 0)};
    s.meshes[0].skin.resize(4);
    for (VertexSkin& k : s.meshes[0].skin) k.joints[0] = 1;
    CHECK(findMesh(s, "card0") == 0 && findMesh(s, "other") == kNone);
    finalize(s);
    std::string e;
    CHECK(validate(s, &e));
    RenderParams p = lookingAlongX();
    DynamicFrame f;
    p.dynamic = &f;
    PaletteMatrix palette[2];
    palette[1].m[7] = 1.5f;  // joint 1 moves 1.5 to the left (+Y)
    DynamicInstance& i = f.add(0, Mat4::translation({4, 0, 0}));
    f.pose(i, palette, 2);
    f.add(77, Mat4());  // no such mesh: ignored
    Image img = renderSoftware(s, p);
    CHECK(!isColor(img, 30, 30, 255, 0, 0));
    CHECK(isColor(img, 30 - 17, 30, 255, 0, 0));
    DynamicDraws d;
    d.build(s);
    CHECK_NEAR(d.bounds(f, f.world[0]).center().y, 1.5, 1e-5);
    // Too few joints: bind pose. The palette of the wrong size must not be read.
    f.world[0].jointCount = 1;
    img = renderSoftware(s, p);
    CHECK(isColor(img, 30, 30, 255, 0, 0));
    f.world[0].jointCount = 2, f.world[0].firstJoint = 0xffffffffu;
    img = renderSoftware(s, p);
    CHECK(isColor(img, 30, 30, 255, 0, 0));
    f.world[0].tint = {0, 1, 1, 1};
    img = renderSoftware(s, p);
    CHECK(isColor(img, 30, 30, 0, 0, 0));
    // The skin is checked like everything else.
    s.meshes[0].skin.pop_back();
    CHECK(!validate(s, &e));
}

// Two meshes of one shape share each pixel between them: where the wound is the stained one shows, elsewhere the other.
TEST(wounds_show_the_second_skin) {
    Scene s;
    s.virtualTextures.push_back(std::make_shared<FakePages>(1));
    s.materials = {flat({0, 1, 0, 1}), flat({1, 0, 0, 1})};
    for (Material& m : s.materials) m.virtualTexture = 0, m.unlit = true;
    s.meshes = {card(40, 0), card(40, 1)};
    for (Mesh& m : s.meshes) {
        m.skin.resize(4);
        for (Vertex& v : m.vertices) v.uv = {0.5f, 0.5f};
    }
    s.materials[0].baseColor = {0, 0, 0, 1};  // the pages have no green to speak of
    finalize(s);
    RenderParams p = lookingAlongX();
    DynamicFrame f;
    p.dynamic = &f;
    PaletteMatrix palette[1];
    f.pose(f.add(0, Mat4::translation({40, 0, 0})), palette, 1);
    f.wounds.push_back({0, 10, 0, 6});
    f.world[0].woundCount = 1;
    DynamicInstance twin = f.world[0];
    twin.mesh = 1, twin.wounded = true;
    f.world.push_back(twin);
    const auto count = [&](bool red) {
        const Image img = renderSoftware(s, p);
        int n = 0;
        for (size_t i = 0; i + 3 < img.rgba.size(); i += 4) n += (img.rgba[i] > 150) == red && (red || img.rgba[i] < 20);
        return n;
    };
    const int stained = count(true), all = stained + count(false);
    CHECK(stained > 20 && stained < all / 4);
    CHECK(all == int(renderSoftware(s, p).rgba.size() / 4));  // no holes that show something else
    f.world[1].woundCount = f.world[0].woundCount = 2;  // more than there are: whole, and the second not at all
    CHECK(count(true) == 0);
    f.world[1].woundCount = f.world[0].woundCount = 1, f.world[1].jointCount = f.world[0].jointCount = 0;
    CHECK(count(true) == 0);
    f.world[1].jointCount = f.world[0].jointCount = 1;
    s.materials[0].alphaMode = s.materials[1].alphaMode = AlphaMode::Blend;
    CHECK(count(true) == 0);
}

TEST(wounds_grow_and_stay_few) {
    std::vector<Vec4> w;
    addWound(w, {0, 0, 0}, 8);
    addWound(w, {2, 0, 0}, 8);
    CHECK(w.size() == 1 && w[0].w > 8 && w[0].w < 16);
    addWound(w, {std::nanf(""), 0, 0}, 8), addWound(w, {90, 0, 0}, 0);
    CHECK(w.size() == 1);
    for (int i = 1; i < 40; ++i) addWound(w, {float(i) * 30, 0, 0}, 8);
    CHECK(w.size() == kMostWounds);
    for (const Vec4& q : w) CHECK(q.w <= 20);
    CHECK(woundAt({0, 0, 0}, w.data(), w.size()) == 1 && woundAt({0, 80, 0}, w.data(), w.size()) == 0 && woundAt({}, nullptr, 0) == 0);
    int shows = 0;
    for (int i = 0; i < 16; ++i) shows += showsWound(0.5f, i & 3, i >> 2), CHECK(showsWound(1, i & 3, i >> 2) && !showsWound(0, i & 3, i >> 2));
    CHECK(shows == 8);
}

// Armour that comes off: a part of the mesh that one instance no longer shows. While it is on it costs no draw.
TEST(parts_of_an_instance_can_be_hidden) {
    Scene s;
    s.materials = {flat({1, 0, 0, 1})};
    Mesh body = card(1, 0);
    const uint32_t half = body.submeshes[0].indexCount / 2;
    CHECK(half == 3);
    Submesh plate = body.submeshes[0];
    body.submeshes[0].indexCount = half;
    plate.firstIndex = half, plate.indexCount = half, plate.part = 63;
    body.submeshes.push_back(plate);
    s.meshes = {body};
    finalize(s);
    DynamicFrame f;
    f.add(0, Mat4::translation({4, 0, 0}));
    f.add(0, Mat4::translation({5, 0, 0})).hidden = uint64_t(1) << 63;
    f.add(0, Mat4::translation({6, 0, 0})).hidden = 2;  // a part it does not have
    DynamicDraws d;
    d.build(s);
    const Mat4 vp = perspectiveReversedInfinite(radians(65), 1, 0.05f) * viewFromAngles({0, 0, 0}, 0, 0);
    d.cull(f, vp, {0, 0, 0});
    CHECK(d.instances == 3 && d.solid.size() == 3);
    if (d.solid.size() != 3) return;
    CHECK(d.solid[0].indexCount == 6 && d.solid[1].indexCount == 3 && d.solid[1].firstIndex == 0 && d.solid[2].indexCount == 6);
}

TEST(view_models_are_never_inside_walls) {
    Scene s;
    s.materials = {flat({1, 0, 0, 1}), flat({0, 1, 0, 1}), flat({0, 0, 1, 1})};
    s.meshes = {card(5, 0), card(0.3f, 1), card(0.1f, 2)};
    s.instances = {{0, Mat4::translation({0.4f, 0, 0})}};  // a wall close by
    finalize(s);
    RenderParams p = lookingAlongX();
    DynamicFrame f;
    p.dynamic = &f;
    f.add(1, Mat4::translation({1, 0, 0}));
    CHECK(isColor(renderSoftware(s, p), 30, 30, 255, 0, 0));  // behind the wall
    f.clear();
    f.add(1, Mat4::translation({1, 0, 0}), DynamicFrame::ViewModel);
    CHECK(isColor(renderSoftware(s, p), 30, 30, 0, 255, 0));
    CHECK(isColor(renderSoftware(s, p), 2, 2, 255, 0, 0));
    // View models hide each other by depth, in either order.
    f.add(2, Mat4::translation({0.7f, 0, 0}), DynamicFrame::ViewModel);
    CHECK(isColor(renderSoftware(s, p), 30, 30, 0, 0, 255));
    std::swap(f.viewModel[0], f.viewModel[1]);
    CHECK(isColor(renderSoftware(s, p), 30, 30, 0, 0, 255));
    // A wider field of view makes them smaller.
    auto greens = [&] {
        const Image i = renderSoftware(s, p);
        int n = 0;
        for (uint32_t x = 0; x < 60; ++x) n += isColor(i, x, 30, 0, 255, 0) || isColor(i, x, 30, 0, 0, 255);
        return n;
    };
    const int narrow = greens();
    f.viewModelFovY = radians(100);
    CHECK(greens() < narrow * 3 / 4);
}

TEST(blended_draws_are_ordered_together) {
    Scene s;
    s.materials = {flat({1, 0, 0, 0.5f}, AlphaMode::Blend), flat({0, 0, 1, 0.5f}, AlphaMode::Blend)};
    s.meshes = {card(3, 0), card(3, 1)};
    s.instances = {{0, Mat4::translation({4, 0, 0})}, {0, Mat4::translation({8, 0, 0})}};
    s.environment.skyColor = {0, 0, 0};
    finalize(s);
    RenderParams p = lookingAlongX();
    DynamicFrame f;
    p.dynamic = &f;
    f.add(1, Mat4::translation({6, 0, 0}));
    DrawList list;
    list.build(s);
    DynamicDraws d;
    d.build(s);
    const Mat4 vp = perspectiveReversedInfinite(p.fovY, 1, p.nearPlane) * p.view;
    VisibleSet v;
    list.cull(vp, p.eye, v);
    d.cull(f, vp, p.eye);
    std::vector<BlendedDraw> out;
    mergeBlended(list, v, &d, p.eye, out);
    CHECK(out.size() == 3);
    if (out.size() == 3) CHECK(!out[0].dynamic && out[1].dynamic && !out[2].dynamic && out[0].distance > out[2].distance);
    // Red over blue over red over black: 0.5 + 0.125 and 0.25.
    CHECK(isColor(renderSoftware(s, p), 30, 30, 159, 0, 64));
}

TEST(validate_checks_the_new_parts) {
    auto broken = [](auto&& damage) {
        Scene s = floorScene(4, 4);
        CHECK(validate(s));
        damage(s);
        std::string e;
        return !validate(s, &e) && !e.empty();
    };
    CHECK(broken([](Scene& s) { s.virtualTextures[0].reset(); }));
    CHECK(broken([](Scene& s) { s.materials[0].virtualTexture = 1; }));
    CHECK(broken([](Scene& s) { static_cast<FakePages&>(*s.virtualTextures[0]).v.widthPages = 3; }));
    CHECK(broken([](Scene& s) { static_cast<FakePages&>(*s.virtualTextures[0]).v.levels = 9; }));
    CHECK(broken([](Scene& s) { static_cast<FakePages&>(*s.virtualTextures[0]).v.border = 16; }));
    CHECK(broken([](Scene& s) { s.objects.push_back({"door", 9, Mat4()}); }));
}
