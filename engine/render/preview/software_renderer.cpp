#include "engine/render/preview/software_renderer.h"

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>

#include "engine/render/effects.h"
#include "engine/render/glare.h"
#include "engine/render/screen.h"
#include "engine/render/shine.h"
#include "engine/render/thrown.h"
#include "engine/render/wounds.h"
#include "engine/scene/light_field.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
#include "engine/render/preview/third_party/stb_image_write.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace rage {
namespace {

struct DecodedTexture {
    struct Level {
        int w, h;
        std::vector<uint8_t> px;
    };
    std::vector<Level> levels;
};

Vec4 sampleLevel(const DecodedTexture::Level& l, float u, float v) {
    float x = (u - std::floor(u)) * l.w - 0.5f, y = (v - std::floor(v)) * l.h - 0.5f;
    int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    float fx = x - x0, fy = y - y0;
    Vec4 sum;
    for (int k = 0; k < 4; ++k) {
        int xi = ((x0 + (k & 1)) % l.w + l.w) % l.w, yi = ((y0 + (k >> 1)) % l.h + l.h) % l.h;
        const uint8_t* p = &l.px[(size_t(yi) * l.w + xi) * 4];
        float w = ((k & 1) ? fx : 1 - fx) * ((k >> 1) ? fy : 1 - fy);
        const Vec4 c{p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f, p[3] / 255.0f};
        sum = sum + c * w;
    }
    return sum;
}

Vec4 sample(const DecodedTexture& t, float u, float v, float lod) {
    if (!std::isfinite(u) || !std::isfinite(v)) u = v = 0;
    lod = clampf(lod, 0, float(t.levels.size() - 1));  // also turns NaN into the top level
    if (!(lod >= 0)) lod = 0;
    size_t l0 = size_t(lod), l1 = std::min(l0 + 1, t.levels.size() - 1);
    Vec4 a = sampleLevel(t.levels[l0], u, v);
    float f = lod - l0;
    return f < 0.004f || l0 == l1 ? a : a * (1 - f) + sampleLevel(t.levels[l1], u, v) * f;
}

constexpr int kAttribs = 12;  // uv, colour rgba, world normal (water: position; sprites: glow), place in the stored mesh
struct ClipVertex {
    Vec4 pos;
    float a[kAttribs];
};

// A value that varies linearly over the screen: at(x, y) = c + x * dx + y * dy.
struct Plane {
    double dx, dy, c;
    double at(double x, double y) const { return c + x * dx + y * dy; }
};

// What one mesh part needs to be drawn, static or dynamic.
struct Part {
    uint32_t mesh, material, firstIndex, indexCount;
    bool mirrored;
    Mat4 model;
    const PaletteMatrix* palette;  // or null
    Vec4 tint;
    bool view;
    const PlaceLight* light;  // for what is not baked
    const DynamicInstance* wounds = nullptr;  // if only a part of it shows
};

struct RasterTriangle {
    double ex[3], ey[3], ec[3];  // edge functions, positive inside
    bool topLeft[3];
    Plane invW, attr[kAttribs];  // attributes are divided by w
    int x0, y0, x1, y1;
    uint32_t material, id;
    float flip;  // -1 when a two-sided surface shows its back
    Vec4 tint;
    float nearPlane, depthBase, depthScale;
    const DecodedTexture* sprite;  // null for ordinary surfaces
    float softDepth;
    Glare glare;
    uint32_t thrown = kNone;  // of a ThrownDraw
    const PlaceLight* light = nullptr;  // for what is lit pixel by pixel
    const DynamicInstance* wounds = nullptr;
    float spread = 1;  // of what is in the hands, which has its own angle of view
};

DecodedTexture decode(const Texture& src) {
    DecodedTexture d;
    for (size_t l = 0; l < src.mips.size(); ++l)
        d.levels.push_back({int(src.mips[l].width), int(src.mips[l].height), decodeMip(src, l)});
    return d;
}

float dot2(Vec2 a) { return a.x * a.x + a.y * a.y; }

// Never beyond the edges.
Vec4 sampleClamped(const DecodedTexture& t, Vec2 uv, float lod) {
    const auto& l = t.levels[size_t(clampf(std::ceil(lod), 0, float(t.levels.size() - 1)))];
    const float x = 0.5f / float(l.w), y = 0.5f / float(l.h);
    return sample(t, clampf(uv.x, x, 1 - x), clampf(uv.y, y, 1 - y), lod);
}

struct ScreenReader : ScreenSource {
    const DecodedTexture* picture = nullptr;  // with its smaller levels, of the finished scene
    const DecodedTexture *first = nullptr, *second = nullptr;
    float firstLevel = 0, secondLevel = 0;
    Vec3 scene(Vec2 at, float level) const override {
        const Vec4 c = sampleClamped(*picture, at, level);
        return {c.x, c.y, c.z};
    }
    Vec4 texture(Vec2 uv) const override { return sampleClamped(*first, uv, firstLevel); }
    Vec4 other(Vec2 uv) const override { return sampleClamped(*second, uv, secondLevel); }
};

// The last step: see screen.h.
// `further`: FocusTerms::level of each pixel, or empty.
void finishScreen(Image& image, const Scene& s, const ScreenEffects& e, const std::vector<float>& further, unsigned threads) {
    const uint32_t W = image.width, H = image.height;
    DecodedTexture whole;
    whole.levels.push_back({int(W), int(H), image.rgba});
    while (whole.levels.back().w > 1 || whole.levels.back().h > 1) {
        const DecodedTexture::Level& big = whole.levels.back();
        DecodedTexture::Level l{std::max(1, big.w / 2), std::max(1, big.h / 2), {}};
        l.px.resize(size_t(l.w) * size_t(l.h) * 4);
        for (int y = 0; y < l.h; ++y)
            for (int x = 0; x < l.w; ++x)
                for (int c = 0; c < 4; ++c) {
                    int sum = 2;
                    for (int k = 0; k < 4; ++k) sum += big.px[(size_t(std::min(big.h - 1, y * 2 + (k >> 1))) * size_t(big.w) + size_t(std::min(big.w - 1, x * 2 + (k & 1)))) * 4 + size_t(c)];
                    l.px[(size_t(y) * size_t(l.w) + size_t(x)) * 4 + size_t(c)] = uint8_t(sum / 4);
                }
        whole.levels.push_back(std::move(l));
    }
    struct Placed {
        const ScreenPicture* p;
        ScreenReader from;
        Vec2 origin, across, down;  // on the screen
        float y0, y1;
    };
    std::vector<std::shared_ptr<const DecodedTexture>> textures(s.textures.size());
    const auto decoded = [&](uint32_t i) { return std::make_shared<const DecodedTexture>(decode(s.textures[i])); };
    const auto texture = [&](uint32_t i) {
        if (i >= textures.size()) return static_cast<const DecodedTexture*>(nullptr);
        if (!textures[i]) textures[i] = decoded(i);
        return static_cast<const DecodedTexture*>(textures[i].get());
    };
    std::vector<Placed> placed;
    const float aspect = float(W) / float(H);
    for (const ScreenPicture& p : e.pictures) {
        if (!drawable(p, s.textures.size())) continue;
        Vec2 corner[4];
        screenCorners(p, aspect, corner);
        Placed q{&p, {}, corner[0], corner[1] - corner[0], corner[2] - corner[0], 1e9f, -1e9f};
        for (Vec2 c : corner) q.y0 = std::min(q.y0, c.y), q.y1 = std::max(q.y1, c.y);
        q.from.picture = &whole, q.from.first = texture(p.texture), q.from.second = texture(p.other);
        const auto level = [&](const DecodedTexture* t, Vec2 part) {
            if (!t) return 0.0f;
            const float wide = length(Vec2{q.across.x * float(W), q.across.y * float(H)}), high = length(Vec2{q.down.x * float(W), q.down.y * float(H)});
            return std::log2(std::max({1.0f, float(t->levels[0].w) * part.x / std::max(1.0f, wide), float(t->levels[0].h) * part.y / std::max(1.0f, high)}));
        };
        const float twice = p.kind == ScreenPicture::Kind::Border ? 2.0f : 1.0f;
        q.from.firstLevel = level(q.from.first, {p.rect.z * twice, p.rect.w * twice});
        placed.push_back(q);
    }
    ScreenReader plain;
    plain.picture = &whole;
    const auto row = [&](uint32_t y) {
        for (uint32_t x = 0; x < W; ++x) {
            const Vec2 at{(float(x) + 0.5f) / float(W), (float(y) + 0.5f) / float(H)};
            Vec3 c = shadeScreen(e, plain, at, further.empty() ? 0 : further[size_t(y) * W + x]);
            for (const Placed& q : placed) {
                if (at.y < q.y0 || at.y > q.y1) continue;
                const Vec2 d = at - q.origin;
                const float whole = q.across.x * q.down.y - q.across.y * q.down.x;
                if (std::fabs(whole) < 1e-9f) continue;
                const Vec2 uv{(d.x * q.down.y - d.y * q.down.x) / whole, (q.across.x * d.y - q.across.y * d.x) / whole};
                if (!(uv.x >= 0 && uv.x < 1 && uv.y >= 0 && uv.y < 1)) continue;
                const Vec4 v = shadeScreenPicture(*q.p, q.from, uv, at, e.blur);
                c = lerp(c, {v.x, v.y, v.z}, v.w);
            }
            uint8_t* px = &image.rgba[(size_t(y) * W + x) * 4];
            for (int i = 0; i < 3; ++i) px[i] = uint8_t(clampf(c[i], 0, 1) * 255 + 0.5f);
        }
    };
    std::vector<std::thread> pool;
    for (unsigned k = 0; k < threads; ++k)
        pool.emplace_back([&, k] {
            for (uint32_t y = k; y < H; y += threads) row(y);
        });
    for (auto& t : pool) t.join();
}

}  // namespace

// Pages are decoded when they are first looked at.
struct SoftwarePages::Tile {
    std::once_flag once;
    Texture packed, packedShine;
    DecodedTexture decoded, shine;
};
struct SoftwarePages::Wishes {  // how many pixels wanted it, per page table entry, by texture and level
    std::vector<std::vector<std::vector<std::atomic<uint32_t>>>> flags;
    std::atomic<size_t> pixels{0}, some{0}, much{0};  // Late
};

SoftwarePages::SoftwarePages(const Scene& scene, unsigned threads) : streamer_(scene, scene.virtualPoolBytes, threads) {
    for (const PagePool& p : streamer_.pools()) tiles_.emplace_back(p.capacity);
    wishes_ = std::make_unique<Wishes>();
    for (uint32_t t = 0; t < scene.virtualTextures.size(); ++t) {
        wishes_->flags.emplace_back();
        for (uint32_t l = 0; l < streamer_.info(t).levels; ++l) {
            const size_t wide = streamer_.info(t).widthPages >> l;
            wishes_->flags[t].emplace_back(wide * wide);
        }
    }
}
SoftwarePages::~SoftwarePages() = default;

SoftwarePages::Late SoftwarePages::late() { return {wishes_->pixels.exchange(0), wishes_->some.exchange(0), wishes_->much.exchange(0)}; }

void SoftwarePages::update(const PageStreamer::View& view, const std::vector<PagePlan::Dynamic>& dynamic, size_t most) {
    // As large as the pools are now: shrink() and grow() change that.
    for (size_t p = 0; p < tiles_.size(); ++p) tiles_[p].resize(streamer_.pools()[p].capacity);
    streamer_.setView(view, dynamic);
    std::vector<PageStreamer::Upload> uploads;
    std::vector<PageStreamer::TableChange> changes;
    while (most && (most != SIZE_MAX || streamer_.wait())) {
        streamer_.take(std::min<size_t>(most, 64), uploads, changes);
        for (PageStreamer::Upload& u : uploads) {
            const uint32_t side = streamer_.pools()[u.pool].tilesPerSide;
            auto tile = std::make_unique<Tile>();
            tile->packed = std::move(u.tile);
            tile->packed.srgb = streamer_.pools()[u.pool].srgb;
            tile->packedShine = std::move(u.shine), tile->packedShine.srgb = false;
            tiles_[u.pool][size_t(u.layer) * side * side + u.y * side + u.x] = std::move(tile);
        }
        if (most == SIZE_MAX) continue;
        if (uploads.empty()) break;
        most -= uploads.size();
    }
}

void SoftwarePages::addFeedback(std::vector<PageStreamer::Seen>* copy) {
    std::vector<PageStreamer::Seen> seen;
    for (uint32_t t = 0; t < wishes_->flags.size(); ++t)
        for (uint32_t l = 0; l < wishes_->flags[t].size(); ++l) {
            const uint32_t wide = streamer_.info(t).widthPages >> l;
            for (uint32_t i = 0; i < wide * wide; ++i)
                if (const uint32_t n = wishes_->flags[t][l][i].exchange(0)) seen.push_back({t, l, i % wide, i / wide, n});
        }
    streamer_.addFeedback(seen);
    if (copy) *copy = std::move(seen);
}

PageStreamer::View streamingView(const RenderParams& p) {
    PageStreamer::View v;
    v.eye = p.eye;
    v.viewProjection = perspectiveReversedInfinite(p.fovY, float(p.width) / float(p.height), p.nearPlane) * p.view;
    v.pixelsPerRadian = float(p.height * std::max(1u, p.supersample)) / (2 * std::tan(p.fovY * 0.5f));
    return v;
}

// Same steps as sampleVirtual() in Shaders.metal.
Vec4 SoftwarePages::sample(const Material& m, Vec2 uv, Vec2 dx, Vec2 dy, Vec4* shine) const {
    const VirtualTextureInfo& info = streamer_.info(m.virtualTexture);
    const PagePool& pool = streamer_.pools()[streamer_.poolOf(m.virtualTexture)];
    const float payload = float(info.pageSize - 2 * info.border);
    auto scale = [&](Vec2 v) { return Vec2{v.x * m.virtualRect.z, v.y * m.virtualRect.w}; };
    uv = scale(uv) + Vec2{m.virtualRect.x, m.virtualRect.y};
    uv = {clampf(uv.x, 0, 1), clampf(uv.y, 0, 1)};
    const float texels = payload * float(info.widthPages) / scale_;
    dx = scale(dx) * texels, dy = scale(dy) * texels;
    const Vec2 major = dot2(dx) > dot2(dy) ? dx : dy, minor = dot2(dx) > dot2(dy) ? dy : dx;
    const float width2 = std::max(dot2(minor), dot2(major) / 16);
    const float lod = clampf(0.5f * std::log2(std::max(width2, 1e-12f)), 0, float(info.levels - 1));
    auto pageOf = [&](float v, uint32_t wide) { return std::min(uint32_t(v * float(wide)), wide - 1); };
    uint32_t wide = info.widthPages >> uint32_t(lod);
    const size_t wanted = size_t(pageOf(uv.y, wide)) * wide + pageOf(uv.x, wide);
    wishes_->flags[m.virtualTexture][uint32_t(lod)][wanted].fetch_add(1, std::memory_order_relaxed);
    const uint32_t entry = streamer_.table(m.virtualTexture, uint32_t(lod))[wanted];
    if (whole_) {
        const uint32_t best = whole_->streamer_.table(m.virtualTexture, uint32_t(lod))[wanted];
        const uint32_t last = info.levels, has = entry == kNoPage ? last : PageEntry::unpack(entry).level, could = best == kNoPage ? last : PageEntry::unpack(best).level;
        ++wishes_->pixels, wishes_->some += has > could, wishes_->much += has > could + 1;
    }
    if (entry == kNoPage) return {0.2f, 0.2f, 0.2f, 1};
    const PageEntry e = PageEntry::unpack(entry);
    wide = info.widthPages >> e.level;
    Tile& tile = *tiles_[streamer_.poolOf(m.virtualTexture)][size_t(e.layer) * pool.tilesPerSide * pool.tilesPerSide + e.y * pool.tilesPerSide + e.x];
    std::call_once(tile.once, [&] { tile.decoded = decode(tile.packed), tile.packed = Texture();
                                   if (!tile.packedShine.data.empty()) tile.shine = decode(tile.packedShine), tile.packedShine = Texture(); });
    const float px = float(info.pageSize), down = 1 / float(1u << e.level);
    const Vec2 at = {(float(info.border) + (uv.x * float(wide) - float(pageOf(uv.x, wide))) * payload) / px,
                     (float(info.border) + (uv.y * float(wide) - float(pageOf(uv.y, wide))) * payload) / px};
    const float inTile = clampf(0.5f * std::log2(std::max(width2, 1e-12f)) - float(e.level), 0, float(info.mips - 1));
    // Up to four samples along the longer side of the footprint, as the GPU's anisotropic filter does.
    const int n = int(clampf(std::ceil(std::sqrt(dot2(major) / std::max(width2, 1e-12f)) - 0.01f), 1, 4));
    if (shine && !tile.shine.levels.empty()) *shine = rage::sample(tile.shine, clampf(at.x, 0, 0.9999f), clampf(at.y, 0, 0.9999f), clampf(0.5f * std::log2(std::max(width2, 1e-12f)) - float(e.level) - std::log2(float(kShinePart)), 0, float(info.mips - 1)));
    Vec4 sum;
    for (int i = 0; i < n; ++i) {
        const Vec2 q = at + major * (((float(i) + 0.5f) / float(n) - 0.5f) * down / px);
        sum = sum + rage::sample(tile.decoded, clampf(q.x, 0, 0.9999f), clampf(q.y, 0, 0.9999f), inTile);
    }
    return sum * (1 / float(n));
}

Image renderSoftware(const Scene& s, const RenderParams& p, RenderStats* stats, const SoftwarePages* pages) {
    const int ss = int(std::max(1u, p.supersample)), W = int(p.width) * ss, H = int(p.height) * ss;
    Mat4 vp = perspectiveReversedInfinite(p.fovY, float(p.width) / float(p.height), p.nearPlane) * p.view;
    DrawList list;
    list.build(s);
    VisibleSet visible;
    list.cull(vp, p.chosenFrom ? *p.chosenFrom : p.eye, visible, p.minSize);
    DynamicDraws moving;
    if (p.dynamic) {
        moving.build(s);
        moving.cull(*p.dynamic, vp, p.eye);
    }
    double wallsMs = 0;
    if (p.walls) {
        const auto from = std::chrono::steady_clock::now();
        p.walls->leaveOut(vp, p.eye, p.nearPlane, list, visible, moving);
        wallsMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
    }

    // Everything in drawing order.
    std::vector<Part> parts;
    std::vector<std::unique_ptr<PlaceLight>> still(s.instances.size()), moved(p.dynamic ? p.dynamic->world.size() + p.dynamic->viewModel.size() : 0);
    auto light = [&](std::unique_ptr<PlaceLight>& known, Vec3 at, bool moves, bool held, const DynamicInstance* i = nullptr) {
        if (!known) known = std::make_unique<PlaceLight>(moves ? lightOnMoving(s.light.get(), s.environment, at, held, length(at - p.eye), i && i->portrait, i ? leastLight(*i) : kLeastLight, i && i->ownLamps) : lightAt(s.light.get(), s.environment, at));
        return known.get();
    };
    size_t calls = 0, submitted = 0;
    auto addStatic = [&](uint32_t i) {
        const DrawItem& d = list.items()[i];
        parts.push_back({d.mesh, d.material, d.firstIndex, d.indexCount, d.mirrored, s.instances[d.instance].transform,
                         nullptr, {1, 1, 1, 1}, false,
                         s.materials[d.material].unlit ? nullptr : light(still[d.instance], d.bounds.center(), false, false)});
        submitted += d.indexCount / 3;
    };
    auto addDynamic = [&](const DynamicDraw& d, bool view) {
        const DynamicInstance& i = DynamicDraws::instance(*p.dynamic, d.instance);
        parts.push_back({d.mesh, d.material, d.firstIndex, d.indexCount, d.mirrored, i.transform,
                         d.skinned ? &p.dynamic->joints[i.firstJoint] : nullptr, screenColor(i.tint), view,
                         s.materials[d.material].unlit ? nullptr : light(moved[d.instance], view ? p.eye : moving.middles[d.instance], true, view, &i), d.wounds ? &i : nullptr});
        submitted += d.indexCount / 3, ++calls;
    };
    for (size_t k = 0; k < visible.solid.size(); ++k) {
        addStatic(visible.solid[k]);
        if (!k || !list.sameDraw(visible.solid[k - 1], visible.solid[k])) ++calls;
    }
    for (const DynamicDraw& d : moving.solid) addDynamic(d, false);
    const size_t solidParts = parts.size();
    std::vector<BlendedDraw> blended;
    mergeBlended(list, visible, &moving, p.eye, blended);
    for (const BlendedDraw& b : blended) {
        if (b.dynamic) addDynamic(moving.blended[b.index], false);
        else addStatic(b.index), ++calls;
    }
    const size_t worldParts = parts.size();
    for (const DynamicDraw& d : moving.viewSolid) addDynamic(d, true);
    for (const DynamicDraw& d : moving.viewBlended) addDynamic(d, true);
    const bool split = !moving.viewSolid.empty() || !moving.viewBlended.empty();
    const float viewNear = split && p.dynamic->viewModelNear > 0 ? p.dynamic->viewModelNear : p.nearPlane * 0.25f;
    const Mat4 viewVp = split ? perspectiveReversedInfinite(p.dynamic->viewModelFovY, float(p.width) / float(p.height), viewNear) * p.view : vp;

    SpriteQuads quads;
    if (p.dynamic) buildSprites(p.dynamic->sprites, s.materials, p.view, vp, p.eye, p.nearPlane, quads, p.quality, p.fovY);
    addGlows(list.glows(), moving.glows, s.materials, p.view, vp, p.eye, quads);
    calls += quads.decals.size() + quads.glows.size() + quads.sprites.size(), submitted += quads.quads() * 2;

    // Decode only what is on screen.
    std::vector<std::shared_ptr<const DecodedTexture>> textures(s.textures.size());
    const auto decoded = [&](uint32_t i) {
        if (!p.decoded) return std::make_shared<const DecodedTexture>(decode(s.textures[i]));
        std::shared_ptr<const void>& kept = (*p.decoded)[i];
        if (!kept) kept = std::make_shared<const DecodedTexture>(decode(s.textures[i]));
        return std::static_pointer_cast<const DecodedTexture>(kept);
    };
    if (p.dynamic)
        for (const MovingPicture& m : p.dynamic->pictures) {
            if (!usable(m, s.textures)) continue;
            const auto film = std::make_shared<DecodedTexture>();
            textures[m.texture] = film;
            for (const MipLevel& l : s.textures[m.texture].mips)
                film->levels.push_back({int(l.width), int(l.height), {m.pixels->begin() + std::ptrdiff_t(l.offset), m.pixels->begin() + std::ptrdiff_t(l.offset + l.size)}});
        }
    std::unique_ptr<SoftwarePages> own;
    for (const Part& part : parts) {
        const Material& m = s.materials[part.material];
        if (m.virtualTexture != kNone) {
            if (pages || own) continue;
            own = std::make_unique<SoftwarePages>(s);
            std::vector<PagePlan::Dynamic> dynamic;
            if (p.dynamic) dynamic = streamedMeshes(*p.dynamic, moving, p.eye);
            own->update(streamingView(p), dynamic);
            continue;
        }
        const uint32_t t = m.albedoTexture;
        if (t != kNone && !textures[t]) textures[t] = decoded(t);
    }
    if (!pages) pages = own.get();
    auto spriteTexture = [&](uint32_t material) -> const DecodedTexture* {
        if (material == kNone) {
            static const DecodedTexture effects = decode(effectPictures());
            return &effects;
        }
        std::shared_ptr<const DecodedTexture>& t = textures[s.materials[material].albedoTexture];
        if (!t) t = decoded(s.materials[material].albedoTexture);
        return t.get();
    };

    LookBlend place;
    Look look = p.look ? *p.look : place.update(s.environment, p.eye, 0, p.dynamic);
    if (p.dynamic && p.dynamic->screen.lookShare > 0) look = mix(look, p.dynamic->screen.look, std::min(p.dynamic->screen.lookShare, 1.0f));
    std::vector<ThrownDraw> thrown;
    if (p.mode == ViewMode::Shaded) throwLights(s.thrown, p.dynamic, look, p.quality, p.time, vp, p.eye, p.fovY, thrown);
    for (const ThrownDraw& t : thrown)
        for (const uint32_t i : {t.picture, t.falloff})
            if (i != kNone && !textures[i]) textures[i] = decoded(i);
    calls += thrown.size();

    std::vector<RasterTriangle> tris;
    std::vector<ClipVertex> cv;
    const bool somethingAround = p.quality.reflections && look.around < s.environment.around.size();
    auto addTriangle = [&](const ClipVertex in[3], float nearPlane, bool view, bool mirrored, bool twoSided, uint32_t material, Vec4 tint,
                           const DecodedTexture* sprite, float softDepth, Glare glare, const PlaceLight* light = nullptr) {
        ClipVertex poly[4];
        // Clip against the near plane only (w >= near); the rest is handled by the bounds.
        int n = 0;
        for (int k = 0; k < 3; ++k) {
            const ClipVertex &a = in[k], &b = in[(k + 1) % 3];
            float da = a.pos.w - nearPlane, db = b.pos.w - nearPlane;
            if (da >= 0) poly[n++] = a;
            if ((da >= 0) != (db >= 0)) {
                float t = da / (da - db);
                ClipVertex c;
                c.pos = a.pos * (1 - t) + b.pos * t;
                for (int j = 0; j < kAttribs; ++j) c.a[j] = a.a[j] * (1 - t) + b.a[j] * t;
                poly[n++] = c;
            }
        }
        for (int f = 1; f + 1 < n; ++f) {
            const ClipVertex* v[3] = {&poly[0], &poly[f], &poly[f + 1]};
            double x[3], y[3], iw[3];
            for (int k = 0; k < 3; ++k) {
                iw[k] = 1.0 / v[k]->pos.w;
                x[k] = (v[k]->pos.x * iw[k] * 0.5 + 0.5) * W;
                y[k] = (0.5 - v[k]->pos.y * iw[k] * 0.5) * H;
            }
            // y points down, so a counter-clockwise triangle has negative area here.
            double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
            if (area == 0 || !std::isfinite(area)) continue;
            bool front = (area < 0) != mirrored;
            if (!front && p.cullBackFaces && !twoSided) continue;
            // Most triangles are far away, and between the middles of the pixels.
            const auto hits = [](const double c[3]) { return std::ceil(std::min({c[0], c[1], c[2]}) - 0.5) <= std::floor(std::max({c[0], c[1], c[2]}) - 0.5); };
            if (!hits(x) || !hits(y)) continue;

            RasterTriangle t;
            double sign = area > 0 ? 1 : -1;
            for (int k = 0; k < 3; ++k) {
                int a = (k + 1) % 3, b = (k + 2) % 3;
                t.ex[k] = (y[a] - y[b]) * sign;
                t.ey[k] = (x[b] - x[a]) * sign;
                t.ec[k] = (x[a] * y[b] - x[b] * y[a]) * sign;
                t.topLeft[k] = t.ex[k] > 0 || (t.ex[k] == 0 && t.ey[k] > 0);
            }
            auto plane = [&](double q0, double q1, double q2) {
                double k = 1 / std::fabs(area);
                return Plane{(t.ex[0] * q0 + t.ex[1] * q1 + t.ex[2] * q2) * k,
                             (t.ey[0] * q0 + t.ey[1] * q1 + t.ey[2] * q2) * k,
                             (t.ec[0] * q0 + t.ec[1] * q1 + t.ec[2] * q2) * k};
            };
            t.invW = plane(iw[0], iw[1], iw[2]);
            for (int j = 0; j < kAttribs; ++j)
                t.attr[j] = plane(v[0]->a[j] * iw[0], v[1]->a[j] * iw[1], v[2]->a[j] * iw[2]);
            auto pixel = [](double d, int hi) { return int(std::min(std::max(d, 0.0), double(hi))); };
            t.x0 = pixel(std::floor(std::min({x[0], x[1], x[2]})), W);
            t.x1 = pixel(std::ceil(std::max({x[0], x[1], x[2]})), W);
            t.y0 = pixel(std::floor(std::min({y[0], y[1], y[2]})), H);
            t.y1 = pixel(std::ceil(std::max({y[0], y[1], y[2]})), H);
            if (t.x0 >= t.x1 || t.y0 >= t.y1) continue;
            t.material = material;
            t.id = uint32_t(tris.size());
            t.flip = front ? 1.0f : -1.0f;
            t.tint = tint;
            t.nearPlane = nearPlane;
            t.depthBase = view ? kViewModelDepth : 0;
            t.depthScale = view ? 1 - kViewModelDepth : split ? kViewModelDepth : 1;
            t.sprite = sprite, t.softDepth = softDepth, t.glare = glare, t.light = light;
            if (view) t.spread = std::tan(p.dynamic->viewModelFovY * 0.5f) / std::tan(p.fovY * 0.5f);
            tris.push_back(t);
        }
    };
    auto addSprites = [&](const std::vector<SpriteBatch>& batches) {
        for (const SpriteBatch& b : batches) {
            const DecodedTexture* texture = spriteTexture(b.material);
            for (uint32_t q = b.first; q < b.first + b.count; ++q)
                for (const auto& corners : {std::array<int, 3>{0, 1, 2}, std::array<int, 3>{2, 1, 3}}) {
                    ClipVertex in[3];
                    for (size_t k = 0; k < 3; ++k) {
                        const SpriteVertex& v = quads.vertices[size_t(q) * 4 + size_t(corners[k])];
                        in[k].pos = vp * Vec4{v.position.x, v.position.y, v.position.z, 1};
                        const float a[kAttribs] = {v.uv.x, v.uv.y, v.color.x, v.color.y, v.color.z, v.color.w, b.filter ? -1 : v.glow, 0, 0, 0, 0, 0};
                        std::copy(a, a + kAttribs, in[k].a);
                    }
                    addTriangle(in, p.nearPlane, false, false, true, 0, {1, 1, 1, 1}, texture, b.softDepth, b.glare);
                }
        }
    };
    auto addThrown = [&] {
        for (uint32_t i = 0; i < thrown.size(); ++i)
            for (size_t c = 0; c + 2 < thrown[i].corners.size(); c += 3) {
                ClipVertex in[3];
                for (size_t k = 0; k < 3; ++k) {
                    const Vec3 v = thrown[i].corners[c + k];
                    in[k].pos = vp * Vec4{v.x, v.y, v.z, 1};
                    std::fill(in[k].a, in[k].a + kAttribs, 0.0f);
                }
                const size_t from = tris.size();
                addTriangle(in, p.nearPlane, false, false, true, 0, {1, 1, 1, 1}, nullptr, 0, Glare::None);
                for (size_t k = from; k < tris.size(); ++k) tris[k].thrown = i;
            }
    };
    for (size_t number = 0; number < parts.size(); ++number) {
        const Part& item = parts[number];
        if (number == solidParts) addSprites(quads.decals), addThrown();
        if (number == worldParts) addSprites(quads.glows), addSprites(quads.sprites);
        const Mesh& mesh = s.meshes[item.mesh];
        const Material& mat = s.materials[item.material];
        const Mat4& model = item.model;
        const Mat4 mvp = (item.view ? viewVp : vp) * model;
        const float nearPlane = item.view ? viewNear : p.nearPlane;
        const NormalMatrix nm = normalMatrix(model);
        const Vec2 shift = shiftNow(mat, p.time, p.quality.calm);
        auto shadeVertex = [&](uint32_t index) {
            const Vertex& v = mesh.vertices[index];
            Vec3 at = v.position, normal = v.normal;
            if (const float most = mat.sways * p.quality.wind() * v.tangent.x; most > 0) {
                const Vec2 by = swayNow(at, p.time);
                at.x += by.x * most, at.y += by.y * most;
            }
            if (item.palette) {
                PaletteMatrix q;
                for (float& f : q.m) f = 0;
                const VertexSkin& skin = mesh.skin[index];
                for (int j = 0; j < 4; ++j)
                    if (skin.weights[j])
                        for (int e = 0; e < 12; ++e) q.m[e] += item.palette[skin.joints[j]].m[e] * float(skin.weights[j]) / 255;
                const float* f = q.m;
                at = {f[0] * v.position.x + f[1] * v.position.y + f[2] * v.position.z + f[3],
                      f[4] * v.position.x + f[5] * v.position.y + f[6] * v.position.z + f[7],
                      f[8] * v.position.x + f[9] * v.position.y + f[10] * v.position.z + f[11]};
                normal = {f[0] * v.normal.x + f[1] * v.normal.y + f[2] * v.normal.z,
                          f[4] * v.normal.x + f[5] * v.normal.y + f[6] * v.normal.z,
                          f[8] * v.normal.x + f[9] * v.normal.y + f[10] * v.normal.z};
            }
            ClipVertex c;
            c.pos = mvp * Vec4{at.x, at.y, at.z, 1};
            Vec3 n = mat.water > 0 ? transformPoint(model, at) : normalize(nm * normal);
            Vec3 lit{v.color[0] / 255.0f, v.color[1] / 255.0f, v.color[2] / 255.0f};
            const float alpha = mat.reaches > 0 ? reachLeft(mat.reaches * float(v.color[3]) / 255, length(transformPoint(model, at) - p.eye)) : float(v.color[3]) / 255;
            if (mat.litByVertex) lit = lit * kBakedScale;
            if (item.light && p.mode == ViewMode::Shaded && !(mat.reflects && somethingAround)) {
                // Both sides of what is two-sided are lit as the one that is seen.
                const bool away = mat.twoSided && dot(n, p.eye - transformPoint(model, at)) < 0;
                lit = lit * item.light->on(away ? -n : n);
            }
            const float a[kAttribs] = {v.uv.x + shift.x, v.uv.y + shift.y, lit.x, lit.y, lit.z, alpha, n.x, n.y, n.z, v.position.x, v.position.y, v.position.z};
            std::copy(a, a + kAttribs, c.a);
            return c;
        };
        for (uint32_t i = 0; i < item.indexCount; i += 3) {
            ClipVertex in[3];
            for (int k = 0; k < 3; ++k) in[k] = shadeVertex(mesh.indices[item.firstIndex + i + uint32_t(k)]);
            const size_t from = tris.size();
            addTriangle(in, nearPlane, item.view, item.mirrored, mat.twoSided, item.material, item.tint, nullptr, mat.softDepth, mat.glare, mat.reflects ? item.light : nullptr);
            for (size_t k = from; k < tris.size(); ++k) tris[k].wounds = item.wounds;
        }
    }
    if (parts.size() == solidParts) addSprites(quads.decals), addThrown();
    if (parts.size() == worldParts) addSprites(quads.glows), addSprites(quads.sprites);
    if (stats) *stats = {parts.size(), list.items().size(), tris.size(), calls, submitted, quads.quads(), wallsMs, 0, 0};
    std::atomic<size_t> pixelsCovered{0}, pixelsBlended{0};

    // Bin by horizontal band; each band keeps submission order, so blending stays correct.
    const int bandH = 16, bands = (H + bandH - 1) / bandH;
    std::vector<std::vector<uint32_t>> bins(bands);
    for (uint32_t i = 0; i < tris.size(); ++i)
        for (int b = tris[i].y0 / bandH; b <= (tris[i].y1 - 1) / bandH; ++b) bins[b].push_back(i);

    const Environment& env = s.environment;
    const bool shaded = p.mode == ViewMode::Shaded, encoded = shaded || p.mode == ViewMode::Albedo;  // the others are plain numbers
    const FinishTerms terms = finishTerms(look, p.quality);
    auto finish = [&](Vec3 c, float depth, float glow, bool sky) { return finishColor(c, depth, glow, sky, terms); };
    std::vector<Vec3> color(size_t(W) * H, shaded ? finish(screenColor(env.skyColor), 0, 0, true) : env.skyColor);
    std::vector<float> depth(size_t(W) * H, 0.0f);
    // What shines there, for the glare: what is drawn over it hides it, what shines adds to it.
    const float glare = shaded && p.quality.glare ? glareStrength(look) * p.quality.extras : 0;
    const bool glares = glare > 0 && std::any_of(tris.begin(), tris.end(), [&](const RasterTriangle& t) { return glareShare(t.glare, look) > 0; });
    std::vector<float> shine(glares ? size_t(W) * size_t(H) : 0, 0.0f);
    auto shineAt = [&](size_t at, float covers, Vec3 light, float alpha, Glare how, float w, bool sky) {
        if (!glares) return;
        shine[at] *= 1 - covers;
        if (how == Glare::None) return;
        const float left = shines(light * look.exposure, alpha, how, look) * (terms.fog && !sky ? fogLeft(look, w) : 1);
        shine[at] = 1 - (1 - shine[at]) * (1 - left);
    };

    // What Material::softDepth leaves of a surface. Where nothing was drawn, nothing is near.
    auto left = [](const RasterTriangle& t, float behind, float w) {
        if (!(t.softDepth > 0) || !(behind > t.depthBase)) return 1.0f;
        return clampf((t.depthScale * t.nearPlane / (behind - t.depthBase) - w) / t.softDepth, 0, 1);
    };
    // From the eye through a pixel, for a depth of 1.
    const float high = std::tan(p.fovY * 0.5f), wide = high * float(p.width) / float(p.height);
    const Vec3 right = Vec3{p.view.at(0, 0), p.view.at(0, 1), p.view.at(0, 2)} * wide, up = Vec3{p.view.at(1, 0), p.view.at(1, 1), p.view.at(1, 2)} * high;
    const Vec3 back{p.view.at(2, 0), p.view.at(2, 1), p.view.at(2, 2)};

    auto rasterBand = [&](int band) {
        int by0 = band * bandH, by1 = std::min(H, by0 + bandH);
        size_t shadedHere = 0, blendedHere = 0;
        for (uint32_t ti : bins[band]) {
            const RasterTriangle& t = tris[ti];
            static const Material plain;
            const Material& mat = t.sprite ? plain : s.materials[t.material];
            const DecodedTexture* tex = t.sprite ? t.sprite : mat.albedoTexture == kNone ? nullptr : textures[mat.albedoTexture].get();
            for (int yi = std::max(t.y0, by0); yi < std::min(t.y1, by1); ++yi) {
                double py = yi + 0.5;
                for (int xi = t.x0; xi < t.x1; ++xi) {
                    double px = xi + 0.5;
                    bool inside = true;
                    for (int k = 0; k < 3 && inside; ++k) {
                        double e = t.ex[k] * px + t.ey[k] * py + t.ec[k];
                        inside = e > 0 || (e == 0 && t.topLeft[k]);
                    }
                    if (!inside) continue;
                    double iw = t.invW.at(px, py);
                    float z = t.depthBase + t.depthScale * float(iw * t.nearPlane);
                    size_t at = size_t(yi) * W + xi;
                    if (t.thrown != kNone) {
                        // The far side of its box, seen through what stands before it, or the near one.
                        const ThrownDraw& l = thrown[t.thrown];
                        if (l.nearSides ? z <= depth[at] : z >= depth[at]) continue;
                        ++blendedHere;  // the work is the same whether something stands in the box or not
                        if (!(depth[at] > t.depthBase)) continue;
                        const float w = t.depthScale * t.nearPlane / (depth[at] - t.depthBase);
                        const Vec3 ray = right * (float(px / W) * 2 - 1) + up * (1 - float(py / H) * 2) - back;
                        Vec2 uv;
                        float along;
                        if (!inThrown(l, p.eye + ray * w, uv, along)) continue;
                        const auto show = [&](uint32_t i, Vec2 q) { return i == kNone ? Vec4{1, 1, 1, 1} : sampleClamped(*textures[i], q, 0); };
                        const Vec3 f = thrownFactor(l, show(l.picture, uv), show(l.falloff, {along, 0.5f}), fogLeft(look, w));
                        color[at] = vmin(color[at] * f, {1, 1, 1});
                        continue;
                    }
                    if (z <= depth[at]) continue;
                    ++(t.sprite || mat.alphaMode == AlphaMode::Blend ? blendedHere : shadedHere);
                    double w = 1 / iw;
                    float a[kAttribs];
                    for (int j = 0; j < kAttribs; ++j) a[j] = float(t.attr[j].at(px, py) * w);
                    if (const DynamicInstance* i = t.wounds; i && showsWound(woundAt({a[9], a[10], a[11]}, p.dynamic->wounds.data() + i->firstWound, i->woundCount), xi, yi) != i->wounded) continue;

                    Vec4 c = encoded ? colorNow(mat, p.time, p.quality.calm) : mat.baseColor;
                    Vec3 mirrored;  // what the vertex colour does not dim
                    float steep = 1;
                    if (mat.virtualTexture != kNone) {
                        auto slope = [&](const Plane& u, float value, bool down) {
                            return float(((down ? u.dy : u.dx) - value * (down ? t.invW.dy : t.invW.dx)) * w);
                        };
                        const Vec2 dx{slope(t.attr[0], a[0], false), slope(t.attr[1], a[1], false)}, dy{slope(t.attr[0], a[0], true), slope(t.attr[1], a[1], true)};
                        const bool reflects = mat.reflects && shaded && somethingAround;
                        Vec4 how{0.5f, 0.5f, 0, 0};
                        Vec4 q = pages->sample(mat, {a[0], a[1]}, dx, dy, reflects ? &how : nullptr);
                        c = {c.x * q.x, c.y * q.y, c.z * q.z, c.w * q.w};
                        if (reflects) {
                            const Vec3 ray = (right * (float(px / W) * 2 - 1) + up * (1 - float(py / H) * 2)) * t.spread - back;
                            const Vec3 toRight = ray * float(-t.invW.dx * w * w) + right * float(2 * w / W) * t.spread, below = ray * float(-t.invW.dy * w * w) - up * float(2 * w / H) * t.spread;
                            const Vec3 facing = normalize(Vec3{a[6], a[7], a[8]}) * t.flip;
                            Vec3 u, v, leans = facing;
                            const bool lit = t.light || mat.litByVertex, known = alongTexture(facing, toRight, below, dx, dy, u, v);
                            Vec3 more;
                            if (known) leans = leaning(how, facing, u, v);
                            if (known && how.w > 0) (lit ? more : mirrored) = lit ? reflectionOfLit(env, look, how, ray, leans) : reflection(env, look, how, ray, facing, u, v), (lit ? more : mirrored) = (lit ? more : mirrored) * p.quality.extras;
                            if (const float side = known && lit ? grazingShare(mat, ray, leans) * p.quality.extras : 0; side > 0) {
                                const Vec3 all = reflectionOfLit(env, look, {how.x, how.y, how.z, 1}, ray, leans) * p.quality.extras, to = mat.grazingShine;
                                more = lerp(more, {all.x * to.x, all.y * to.y, all.z * to.z}, side);
                                const Vec3 own = lerp({c.x, c.y, c.z}, {mat.grazing.x, mat.grazing.y, mat.grazing.z}, side);
                                c.x = own.x, c.y = own.y, c.z = own.z;
                            }
                            const Vec3 light = t.light ? t.light->on(leans) : Vec3{1, 1, 1};
                            c.x = (c.x + more.x) * light.x, c.y = (c.y + more.y) * light.y, c.z = (c.z + more.z) * light.z;
                        }
                    } else if (tex) {
                        const auto& top = tex->levels[0];
                        double dudx = (t.attr[0].dx - a[0] * t.invW.dx) * w * top.w;
                        double dvdx = (t.attr[1].dx - a[1] * t.invW.dx) * w * top.h;
                        double dudy = (t.attr[0].dy - a[0] * t.invW.dy) * w * top.w;
                        double dvdy = (t.attr[1].dy - a[1] * t.invW.dy) * w * top.h;
                        double r2 = std::max(dudx * dudx + dvdx * dvdx, dudy * dudy + dvdy * dvdy);
                        const float level = r2 > 0 ? float(0.5 * std::log2(r2)) : 0;
                        Vec4 q = sample(*tex, a[0], a[1], level);
                        if (mat.softEdge) steep = edgeSteepness(level);
                        c = {c.x * q.x, c.y * q.y, c.z * q.z, c.w * q.w};
                    }
                    if (t.sprite) {
                        const float whole = clampf(c.w * a[5], 0, 1), alpha = whole * left(t, depth[at], float(w));
                        // Below 0: a filter, see filterFragment() in Shaders.metal.
                        const Vec3 one{1, 1, 1}, light = finish(Vec3{c.x * a[2], c.y * a[3], c.z * a[4]}, float(w), std::max(a[6], 0.0f), false);
                        const Vec3 stays = Vec3{c.x * a[2], c.y * a[3], c.z * a[4]} * alpha + one * (1 - alpha);
                        color[at] = a[6] < -0.5f ? vmin(color[at] * stays + finish({}, float(w), 0, false) * vmax(one - stays, {}), one)
                                               : vmin(color[at] * (1 - alpha * (1 - a[6])) + light * alpha, one);  // as in 8 bits per channel
                        shineAt(at, a[6] < -0.5f ? 0 : alpha * (1 - a[6]), {c.x * a[2], c.y * a[3], c.z * a[4]}, whole, t.glare, float(w), false);
                        continue;
                    }
                    if (mat.water > 0 && shaded) {
                        WaterPlace place{a[2], a[3], a[5], p.dynamic ? p.dynamic->rings.data() : nullptr, p.dynamic ? std::min(p.dynamic->rings.size(), kMostRings) : 0, {a[0], a[1]}, {}};
                        // What a pixel covers of the mesh. Seen flat that is long and narrow, which the hardware's filter follows in part.
                        const auto covers = [&](const Plane& u, double value) { return Vec2{float((u.dx - value * t.invW.dx) * w), float((u.dy - value * t.invW.dy) * w)}; };
                        const Vec2 du = covers(t.attr[0], a[0]), dv = covers(t.attr[1], a[1]);
                        if (tex) place.texture = [&](Vec2 uv, Vec2 repeats) {
                            const float wide = std::hypot(du.x * repeats.x, dv.x * repeats.y), tall = std::hypot(du.y * repeats.x, dv.y * repeats.y);
                            const float texels = std::max(std::sqrt(wide * tall), std::max(wide, tall) / 4) * float(tex->levels[0].w);
                            return sample(*tex, uv.x, uv.y, std::log2(std::max(1e-6f, texels)));
                        };
                        const Vec4 q = shadeWater(mat, env, {a[6], a[7], a[8]}, p.eye, p.time, place, p.quality.reflections ? p.quality.extras : 0);
                        color[at] = lerp(color[at], finish({q.x, q.y, q.z}, float(w), 0, false), q.w);
                        shineAt(at, q.w, {}, 0, Glare::None, float(w), false);
                        continue;
                    }
                    if (shaded)
                        c = {c.x * a[2] * t.tint.x + mirrored.x, c.y * a[3] * t.tint.y + mirrored.y, c.z * a[4] * t.tint.z + mirrored.z, c.w * a[5] * t.tint.w};
                    // With softEdge every fourth of a pixel, or every fourth pixel, has its own cutoff.
                    static constexpr float kCutoffs[2][2] = {{0.125f, 0.625f}, {0.875f, 0.375f}};
                    if (steep > 1) c.w = clampf((c.w - 0.5f) * steep + 0.5f, 0, 1);
                    if (mat.alphaMode == AlphaMode::Mask && c.w < (mat.softEdge ? kCutoffs[yi & 1][xi & 1] : mat.alphaCutoff)) continue;
                    Vec3 rgb{c.x, c.y, c.z};
                    Vec3 n = normalize(Vec3{a[6], a[7], a[8]}) * t.flip;
                    switch (p.mode) {
                        case ViewMode::Shaded: rgb = finish(rgb, float(w), mat.glow, mat.sky); break;
                        case ViewMode::Albedo: break;
                        case ViewMode::Normals: rgb = (n + Vec3{1, 1, 1}) * 0.5f; break;
                        case ViewMode::Uv: rgb = {a[0] - std::floor(a[0]), a[1] - std::floor(a[1]), 0}; break;
                        case ViewMode::Triangles: {
                            uint32_t h = (t.id + 1) * 2654435761u;
                            float k = 0.35f + 0.65f * std::fabs(dot(n, normalize(Vec3{0.4f, 0.3f, 0.85f})));
                            rgb = Vec3{0.25f + (h >> 24) / 340.0f, 0.25f + ((h >> 16) & 255) / 340.0f,
                                       0.25f + ((h >> 8) & 255) / 340.0f} * k;
                            break;
                        }
                    }
                    if (mat.alphaMode == AlphaMode::Blend && shaded) {
                        float alpha = clampf(c.w, 0, 1) * (mat.nearFade > 0 ? std::min(1.0f, float(w) * mat.nearFade) : 1.0f);
                        const float whole = alpha;
                        if (mat.glare == Glare::Sky) alpha = 0;  // only its light is wanted
                        alpha *= left(t, depth[at], float(w));
                        if (mat.edgeFade) {
                            // The back of a surface counts as its back even if it is two-sided.
                            const Vec3 ray = right * (float(px / W) * 2 - 1) + up * (1 - float(py / H) * 2) - back;
                            alpha *= clampf(-dot(normalize(Vec3{a[6], a[7], a[8]}), normalize(ray)), 0, 1);
                        }
                        if (mat.filter) color[at] = vmin(color[at] * (Vec3{c.x, c.y, c.z} * alpha + Vec3{1, 1, 1} * (1 - alpha)), {1, 1, 1});
                        else color[at] = vmin(color[at] * (1 - alpha * (1 - mat.glow)) + rgb * alpha, {1, 1, 1});
                        if (somethingAround && mat.mirrors()) {
                            const Vec3 ray = (right * (float(px / W) * 2 - 1) + up * (1 - float(py / H) * 2)) * t.spread - back;
                            const Vec4 q = tex ? sample(*tex, a[0], a[1], 0) : Vec4{1, 1, 1, 1};
                            color[at] = vmin(color[at] + finish(reflectionOfGlass(env, look, mat, {q.x, q.y, q.z}, ray, n) * p.quality.extras, float(w), 1, false), {1, 1, 1});
                        }
                        shineAt(at, mat.filter ? 0 : alpha * (1 - mat.glow), {c.x, c.y, c.z}, whole, mat.glare, float(w), mat.sky);
                    } else {
                        color[at] = rgb;
                        depth[at] = z;
                        shineAt(at, 1, {}, 0, Glare::None, float(w), false);
                    }
                }
            }
        }
        pixelsCovered += shadedHere, pixelsBlended += blendedHere;
    };
    unsigned threads = p.threads ? p.threads : std::max(1u, std::thread::hardware_concurrency());
    std::vector<std::thread> pool;
    for (unsigned k = 0; k < threads; ++k)
        pool.emplace_back([&, k] {
            for (int b = int(k); b < bands; b += int(threads)) rasterBand(b);
        });
    for (auto& t : pool) t.join();
    if (stats) stats->covered = float(double(pixelsCovered) / double(color.size())), stats->blended = float(double(pixelsBlended) / double(color.size()));

    Image out;
    out.width = p.width, out.height = p.height;
    out.rgba.resize(size_t(p.width) * p.height * 4);
    for (uint32_t y = 0; y < p.height; ++y)
        for (uint32_t x = 0; x < p.width; ++x) {
            Vec3 sum;
            for (int k = 0; k < ss * ss; ++k) {
                Vec3 c = color[size_t(y * ss + k / ss) * W + x * ss + k % ss];
                sum += Vec3{clampf(c.x, 0, 1), clampf(c.y, 0, 1), clampf(c.z, 0, 1)};
            }
            uint8_t* px = &out.rgba[(size_t(y) * p.width + x) * 4];
            for (int c = 0; c < 3; ++c) px[c] = uint8_t((encoded ? sum[c] / float(ss * ss) : linearToSrgb(sum[c] / float(ss * ss))) * 255 + 0.5f);
            px[3] = 255;
        }
    if (glares) {
        std::vector<float> mean(size_t(p.width) * p.height);
        for (size_t y = 0; y < p.height; ++y)
            for (size_t x = 0; x < p.width; ++x) {
                float sum = 0;
                for (size_t k = 0; k < size_t(ss * ss); ++k) sum += shine[(y * size_t(ss) + k / size_t(ss)) * size_t(W) + x * size_t(ss) + k % size_t(ss)];
                mean[y * p.width + x] = sum / float(ss * ss);
            }
        addGlare(out.rgba, mean, p.width, p.height, glare);
    }
    std::vector<float> further;
    if (const FocusTerms focus = focusTerms(look, shaded && p.quality.focus, p.height); focus.most > 0) {
        further.resize(size_t(p.width) * p.height);
        for (size_t y = 0; y < p.height; ++y)
            for (size_t x = 0; x < p.width; ++x) {
                const float d = depth[y * size_t(ss) * size_t(W) + x * size_t(ss)];
                // What is in the hands stays sharp.
                further[y * p.width + x] = split && d > kViewModelDepth ? 0 : focus.level((split ? kViewModelDepth : 1) * p.nearPlane / std::max(d, 1e-9f));
            }
    }
    if (shaded && ((p.dynamic && p.dynamic->screen.active()) || !further.empty())) finishScreen(out, s, p.dynamic ? p.dynamic->screen : ScreenEffects(), further, threads);
    return out;
}

bool writePng(const std::string& path, const Image& i) {
    return stbi_write_png(path.c_str(), int(i.width), int(i.height), 4, i.rgba.data(), int(i.width) * 4) != 0;
}

}  // namespace rage
