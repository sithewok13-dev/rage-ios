// How much memory a level takes on a phone that gives the app only so much: while it loads and while it is played. All is
// done as the app does it (GameViewController::loadLevel, MetalRenderer::upload), but what the GPU would hold is held here
// as ordinary memory, taken and given back in the same order. Every byte that the program asks for is counted.
#include <malloc.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "engine/game/play/campaign.h"
#include "engine/game/play/game.h"
#include "engine/game/play/game_sound.h"
#include "engine/render/draw_list.h"
#include "engine/render/occlusion.h"
#include "engine/render/page_room.h"
#include "engine/render/page_streamer.h"
#include "engine/scene/level_provider.h"

namespace {

std::atomic<size_t> inUse{0}, most{0};

void* taken(void* p) {
    if (!p) throw std::bad_alloc();
    const size_t now = inUse.fetch_add(malloc_usable_size(p)) + malloc_usable_size(p);
    for (size_t was = most.load(); was < now && !most.compare_exchange_weak(was, now);) {}
    return p;
}
void given(void* p) {
    if (p) inUse.fetch_sub(malloc_usable_size(p)), std::free(p);
}

}  // namespace

void* operator new(size_t n) { return taken(std::malloc(n ? n : 1)); }
void* operator new[](size_t n) { return taken(std::malloc(n ? n : 1)); }
void* operator new(size_t n, std::align_val_t a) { return taken(std::aligned_alloc(size_t(a), (n + size_t(a) - 1) / size_t(a) * size_t(a))); }
void* operator new[](size_t n, std::align_val_t a) { return taken(std::aligned_alloc(size_t(a), (n + size_t(a) - 1) / size_t(a) * size_t(a))); }
void operator delete(void* p) noexcept { given(p); }
void operator delete[](void* p) noexcept { given(p); }
void operator delete(void* p, size_t) noexcept { given(p); }
void operator delete[](void* p, size_t) noexcept { given(p); }
void operator delete(void* p, std::align_val_t) noexcept { given(p); }
void operator delete[](void* p, std::align_val_t) noexcept { given(p); }
void operator delete(void* p, size_t, std::align_val_t) noexcept { given(p); }
void operator delete[](void* p, size_t, std::align_val_t) noexcept { given(p); }

using namespace rage;
using namespace rage::game;

namespace {

double mb(size_t n) { return double(n) / double(1 << 20); }

// What a phase needed at most, in all, and what is left in use after it.
struct Phases {
    void end(const char* name) {
        std::printf("  %-10s at most %6.0f MB, then %6.0f\n", name, mb(most), mb(inUse));
        top = std::max(top, most.load());
        most = inUse.load();
    }
    size_t top = 0;
};

constexpr size_t kVertex = 28;            // MetalRenderer's GpuVertex
constexpr size_t kChunk = size_t(32) << 20;
constexpr size_t kFirstPages = 1536;

size_t rounded(size_t n) { return (n + 16383) / 16384 * 16384; }  // how the GPU's memory is handed out
using Held = std::vector<uint8_t>;

struct OnGpu {
    std::vector<Held> buffers, textures;
    std::vector<Held> pools, tables;
    std::unique_ptr<PageStreamer> streamer;
    DrawList draws;
    DynamicDraws dynamic;
    Occluders walls;
    size_t bytes() const {
        size_t n = 0;
        for (const auto* all : {&buffers, &textures, &pools, &tables})
            for (const Held& h : *all) n += h.size();
        return n;
    }
};

bool native(TextureFormat f, BlockFormats formats) { return isSupported(f, formats); }
size_t sizeOnGpu(const Texture& t, BlockFormats formats) {
    size_t n = 0;
    for (const MipLevel& m : t.mips) n += native(t.format, formats) ? m.size : size_t(m.width) * m.height * 4;
    return rounded(n);
}

void upload(Scene& s, OnGpu& g, BlockFormats formats, bool first, Phases& phases) {
    g.draws.build(s), g.dynamic.build(s), g.walls.build(s, g.draws);
    phases.end("draw lists");
    // The planner needs the vertices. Its pages wait until all else has moved: nothing is held twice then.
    if (!s.virtualTextures.empty()) g.streamer = std::make_unique<PageStreamer>(s, s.virtualPoolBytes);
    phases.end("planner");
    const auto fill = [&] {
        if (!s.virtualTextures.empty()) {
            for (const PagePool& p : g.streamer->pools()) g.pools.emplace_back(rounded(p.bytes()));
            for (uint32_t i = 0; i < s.virtualTextures.size(); ++i) {
                const VirtualTextureInfo& v = g.streamer->info(i);
                size_t n = 0;
                for (uint32_t l = 0; l < v.levels; ++l) n += size_t(std::max(1u, v.widthPages >> l)) * std::max(1u, v.widthPages >> l) * 4;
                g.tables.emplace_back(rounded(n));
            }
            PageStreamer::View view;
            view.eye = s.spawn.position + Vec3{0, 0, 1.7f * s.unitsPerMeter};
            view.viewProjection = perspectiveReversedInfinite(radians(65), 2, 0.05f * s.unitsPerMeter) * viewFromAngles(view.eye, s.spawn.yaw, s.spawn.pitch);
            g.streamer->setView(view);
            std::vector<PageStreamer::Upload> uploads;
            std::vector<PageStreamer::TableChange> changes;
            for (size_t done = 0; done < kFirstPages && g.streamer->fetch(32);) g.streamer->take(64, uploads, changes), done += uploads.size();
        }
    };
    if (first) fill(), phases.end("pages");
    for (size_t from = 0, last = 0; from < s.meshes.size(); from = last) {
        size_t size = 0;
        for (last = from; last < s.meshes.size(); ++last) {
            const Mesh& m = s.meshes[last];
            const size_t n = m.vertices.size() * kVertex + m.indices.size() * (m.vertices.size() <= 0x10000 ? 2 : 4) + m.skin.size() * sizeof(VertexSkin);
            if (last > from && size + n > kChunk) break;
            size += n;
        }
        g.buffers.emplace_back(rounded(size));
        for (size_t i = from; i < last; ++i) std::vector<Vertex>().swap(s.meshes[i].vertices), std::vector<uint32_t>().swap(s.meshes[i].indices), std::vector<VertexSkin>().swap(s.meshes[i].skin);
    }
    phases.end("meshes");
    for (size_t from = 0, last = 0; from < s.textures.size(); from = last) {
        size_t size = 0;
        for (last = from; last < s.textures.size(); ++last) {
            const size_t n = sizeOnGpu(s.textures[last], formats);
            if (last > from && size + n > kChunk) break;
            size += n;
        }
        const Held staging(size);
        for (size_t i = from; i < last; ++i) g.textures.emplace_back(sizeOnGpu(s.textures[i], formats));
        for (size_t i = from; i < last; ++i) std::vector<uint8_t>().swap(s.textures[i].data);
    }
    for (Surroundings& a : s.environment.around) g.textures.emplace_back(rounded(a.rgba.size())), std::vector<uint8_t>().swap(a.rgba);
    phases.end("pictures");
    if (!first) fill(), phases.end("pages");
}

int usage() {
    std::fputs("usage: rage_memory [--free MB] [--before MB] [--none] [--first] [--play SECONDS] GAMEDIR LEVEL\n"
               "  --free MB    what the system would still give the app as the loading begins, 1400 if not said\n"
               "  --before MB  what the level before still holds on the GPU\n"
               "  --none       a GPU that is not to be trusted with compressed pictures\n"
               "  --first      the pages before meshes and pictures, as it was up to build 1622\n",
               stderr);
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    size_t left = size_t(1400) << 20, before = 0;
    BlockFormats formats = BlockFormats::ETC2;
    double seconds = 30;
    bool first = false;
    int i = 1;
    for (; i < argc && !std::strncmp(argv[i], "--", 2); ++i) {
        const std::string a = argv[i];
        if (a == "--first") first = true;
        else if (a == "--none") formats = BlockFormats::None;
        else if (i + 1 >= argc) return usage();
        else if (a == "--free") left = size_t(std::clamp(std::atoi(argv[++i]), 0, 100000)) << 20;
        else if (a == "--before") before = size_t(std::clamp(std::atoi(argv[++i]), 0, 100000)) << 20;
        else if (a == "--play") seconds = std::atof(argv[++i]);
        else return usage();
    }
    if (argc - i != 2) return usage();
    const std::string dir = argv[i], id = argv[i + 1];
    std::string error;
    Phases phases;
    std::printf("%s\n", id.c_str());
    Campaign campaign;
    if (!campaign.open(dir, "", error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    const LevelRegistry registry;
    LevelRegistry::Entry entry{};
    for (const LevelRegistry::Entry& e : registry.list(dir))
        if (e.info.id == id) entry = e;
    if (!entry.provider) return std::fprintf(stderr, "no such level: %s\n", id.c_str()), 1;
    phases.end("menu");
    const size_t menu = inUse;
    LoadOptions options;
    options.memoryBudget = (left + before) / 2, options.blockFormats = formats;
    GameAssets assets;
    OnGpu gpu;
    size_t room = 0;
    {
        Scene scene;
        if (!loadGameAssets(dir, mapOfLevel(id), assets, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
        assets.addTo(options);
        options.collision = false;
        phases.end("game");
        if (!LevelRegistry::load(entry, dir, options, scene, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
        phases.end("level");
        assets.bind(scene), finalize(scene);
        if (!validate(scene, &error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
        phases.end("bind");
        room = scene.virtualPoolBytes;
        upload(scene, gpu, formats, first, phases);
    }
    const size_t loading = phases.top;
    phases.top = 0;
    Game game(assets);
    if (!game.start({}, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    GameSound sound(assets);
    sound.begin(game);
    DynamicFrame frame;
    std::vector<float> out[2] = {std::vector<float>(800), std::vector<float>(800)};
    for (int n = 0; n < int(seconds * 60); ++n) {
        game.update(1.0f / 60, {});
        frame.clear(), game.draw(frame);
        sound.update(1.0f / 60, game), sound.mixer().render(out[0].data(), out[1].data(), 800);
    }
    phases.end("play");
    size_t pages = 0;
    for (const Held& h : gpu.pools) pages += h.size();
    // Without what the menu had: that is in use before it is asked how much is left.
    std::printf("RESULT %s free %.0f formats %s loading %.0f playing %.0f gpu %.0f pages %.0f room %.0f least %.0f menu %.0f holds %zu pages of %zu\n", id.c_str(), mb(left), formats == BlockFormats::None ? "none" : "etc2", mb(loading - menu),
                mb(phases.top - menu), mb(gpu.bytes()), mb(pages), mb(room), mb(phases.top - menu - pages + std::min(pages, PageRoom::kSmallest)), mb(menu),
                gpu.streamer ? gpu.streamer->stats().capacity : size_t(0), gpu.streamer ? gpu.streamer->stats().pagesInUse : size_t(0));
    return 0;
}
