#include "engine/formats/page_atlas.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <exception>
#include <memory>
#include <mutex>
#include <thread>

#include "engine/core/bc_decode.h"
#include "engine/formats/vt.h"
#include "engine/render/etc2.h"

namespace rage {
namespace {

constexpr size_t kUsesPerOpen = 4096;  // VtFile remembers every place it has been to; this limits that
constexpr int kMaxCells = 256;

// Alpha half of a BC3 block, interpolating between the block's extremes.
void encodeAlpha(const uint8_t* px, uint8_t* b) {
    int lo = 255, hi = 0;
    for (int i = 0; i < 16; ++i) lo = std::min<int>(lo, px[i * 4 + 3]), hi = std::max<int>(hi, px[i * 4 + 3]);
    b[0] = uint8_t(hi), b[1] = uint8_t(lo);
    uint64_t bits = 0;
    if (hi > lo)
        for (int i = 15; i >= 0; --i) {
            int step = ((hi - px[i * 4 + 3]) * 7 + (hi - lo) / 2) / (hi - lo);  // 0 is hi, 7 is lo
            bits = bits << 3 | uint64_t(step == 0 ? 0 : step == 7 ? 1 : step + 1);
        }
    for (int i = 0; i < 6; ++i) b[2 + i] = uint8_t(bits >> (8 * i));
}

// Compresses pixels. Sides may be any size.
void compressBlocks(const uint8_t* px, uint32_t w, uint32_t h, TextureFormat format, uint8_t* dst) {
    const bool etc = format == TextureFormat::ETC2 || format == TextureFormat::ETC2A;
    const bool alpha = format == TextureFormat::BC3 || format == TextureFormat::ETC2A;
    for (uint32_t y = 0; y < h; y += 4)
        for (uint32_t x = 0; x < w; x += 4) {
            uint8_t block[64];
            for (uint32_t j = 0; j < 4; ++j)
                for (uint32_t i = 0; i < 4; ++i)
                    std::memcpy(block + (j * 4 + i) * 4,
                                px + (size_t(std::min(y + j, h - 1)) * w + std::min(x + i, w - 1)) * 4, 4);
            if (alpha) (etc ? encodeEacAlpha : encodeAlpha)(block, dst), dst += 8;
            (etc ? encodeEtc2Rgb : encodeBC1)(block, dst), dst += 8;
        }
}

Vertex mix(const Vertex& a, const Vertex& b, float t) {
    Vertex v;
    v.position = lerp(a.position, b.position, t);
    v.normal = normalize(lerp(a.normal, b.normal, t), a.normal);
    Vec3 u = normalize(lerp({a.tangent.x, a.tangent.y, a.tangent.z}, {b.tangent.x, b.tangent.y, b.tangent.z}, t),
                       {a.tangent.x, a.tangent.y, a.tangent.z});
    v.tangent = {u.x, u.y, u.z, a.tangent.w};
    v.uv = a.uv + (b.uv - a.uv) * t;
    for (int i = 0; i < 4; ++i) v.color[i] = uint8_t(a.color[i] + (b.color[i] - a.color[i]) * t + 0.5f);
    return v;
}

// Keeps the part of the polygon where sign * (uv[axis] - at) >= 0.
void clip(PagePolygon& p, int axis, float at, float sign) {
    auto side = [&](const Vertex& v) { return sign * ((axis ? v.uv.y : v.uv.x) - at); };
    PagePolygon out;
    out.x = p.x, out.y = p.y;
    auto push = [&](const Vertex& v, int source) {
        if (out.count < 8) out.corners[out.count] = v, out.source[out.count++] = source;
    };
    for (int i = 0; i < p.count; ++i) {
        const Vertex &a = p.corners[i], &b = p.corners[(i + 1) % p.count];
        float da = side(a), db = side(b);
        if (da >= 0) push(a, p.source[i]);
        // Always cut from the inside out, so that both neighbours of an edge get the same point.
        if (da > 0 && db < 0) push(mix(a, b, da / (da - db)), -1);
        if (da < 0 && db > 0) push(mix(b, a, db / (db - da)), -1);
    }
    p = out;
}

void halve(const uint8_t* src, uint32_t w, uint8_t* dst) {
    for (uint32_t y = 0; y < w / 2; ++y)
        for (uint32_t x = 0; x < w / 2; ++x)
            for (uint32_t c = 0; c < 4; ++c) {
                const uint8_t* s = src + (size_t(y) * 2 * w + x * 2) * 4 + c;
                dst[(size_t(y) * w / 2 + x) * 4 + c] = uint8_t((s[0] + s[4] + s[w * 4] + s[w * 4 + 4] + 2) / 4);
            }
}

// The game's shaders double the stored colour of baked surfaces, in display space. Sunlit ground then is far above white,
// and just cutting it off leaves nothing of the ground, so the brightest of a pixel's colours bends towards white from
// kKnee on, and the others keep their share of it.
void brighten(uint8_t* rgba, size_t pixels) {
    constexpr float kKnee = 0.6f;
    struct Table {
        uint16_t factor[256];  // times 128
        Table() {
            for (int i = 0; i < 256; ++i) {
                const float twice = float(i) * 2 / 255;
                const float shown = twice <= kKnee ? twice : kKnee + (1 - kKnee) * (1 - std::exp(-(twice - kKnee) / (1 - kKnee)));
                factor[i] = uint16_t(i ? std::lround(shown * 255 / float(i) * 128) : 256);
            }
        }
    };
    static const Table table;
    for (uint8_t* p = rgba; p < rgba + pixels * 4; p += 4) {
        const uint32_t f = table.factor[std::max({p[0], p[1], p[2]})];
        for (int c = 0; c < 3; ++c) p[c] = uint8_t(std::min(255u, (p[c] * f + 64) >> 7));
    }
}

}  // namespace

bool parallelFor(size_t n, const std::function<bool(size_t, unsigned)>& fn) {
    std::atomic<size_t> next{0};
    std::atomic<bool> stop{false};
    std::exception_ptr failure;
    std::mutex mutex;
    auto work = [&](unsigned worker) {
        try {
            for (size_t i; !stop && (i = next++) < n;)
                if (!fn(i, worker)) stop = true;
        } catch (...) {
            std::lock_guard<std::mutex> lock(mutex);
            if (!failure) failure = std::current_exception();
            stop = true;
        }
    };
    const size_t count = std::min<size_t>({n, kMaxWorkers, std::max(1u, std::thread::hardware_concurrency())});
    std::vector<std::thread> threads;
    for (unsigned i = 1; i < count; ++i) threads.emplace_back(work, i);
    work(0);
    for (std::thread& t : threads) t.join();
    if (failure) std::rethrow_exception(failure);
    return !stop;
}

Texture compressTexture(const Texture& in, bool alpha, BlockFormats formats) {
    if (formats == BlockFormats::None) return in;
    const bool etc = formats == BlockFormats::ETC2;
    Texture t;
    t.name = in.name, t.srgb = in.srgb;
    t.width = in.width, t.height = in.height;
    t.format = etc ? (alpha ? TextureFormat::ETC2A : TextureFormat::ETC2) : alpha ? TextureFormat::BC3 : TextureFormat::BC1;
    t.data.resize(layoutMips(t, uint32_t(in.mips.size())));
    for (size_t l = 0; l < t.mips.size(); ++l)
        compressBlocks(in.data.data() + in.mips[l].offset, t.mips[l].width, t.mips[l].height, t.format,
                       t.data.data() + t.mips[l].offset);
    return t;
}

Texture convertTexture(Texture t, BlockFormats formats) {
    if (isSupported(t.format, formats)) return t;
    Texture rgba;
    rgba.name = t.name, rgba.srgb = t.srgb;
    rgba.width = t.width, rgba.height = t.height;
    rgba.data.resize(layoutMips(rgba, uint32_t(t.mips.size())));
    for (size_t l = 0; l < t.mips.size(); ++l) {
        const std::vector<uint8_t> px = decodeMip(t, l);
        std::memcpy(rgba.data.data() + rgba.mips[l].offset, px.data(), px.size());
    }
    bool alpha = false;
    for (size_t i = 3; i < rgba.data.size() && !alpha; i += 4) alpha = rgba.data[i] != 255;
    return compressTexture(rgba, alpha, formats);
}

bool cutToPages(const Vertex tri[3], uint32_t pagesWide, const std::function<void(const PagePolygon&)>& emit, float slack) {
    const float n = float(pagesWide);
    PagePolygon whole;
    whole.count = 3;
    float lo[2] = {FLT_MAX, FLT_MAX}, hi[2] = {-FLT_MAX, -FLT_MAX};
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(tri[i].uv.x) || !std::isfinite(tri[i].uv.y)) return false;
        whole.corners[i] = tri[i], whole.source[i] = i;
        Vec2& uv = whole.corners[i].uv;
        uv = {clampf(uv.x, 0, 1) * n, clampf(uv.y, 0, 1) * n};
        lo[0] = std::min(lo[0], uv.x), hi[0] = std::max(hi[0], uv.x);
        lo[1] = std::min(lo[1], uv.y), hi[1] = std::max(hi[1], uv.y);
    }
    int first[2], last[2];
    for (int k = 0; k < 2; ++k) {
        first[k] = std::min(int(lo[k] + slack), int(pagesWide) - 1);
        last[k] = std::max(first[k], std::min(int(std::ceil(hi[k] - slack)) - 1, int(pagesWide) - 1));
    }
    if (int64_t(last[0] - first[0] + 1) * (last[1] - first[1] + 1) > kMaxCells) return false;
    for (int y = first[1]; y <= last[1]; ++y)
        for (int x = first[0]; x <= last[0]; ++x) {
            PagePolygon p = whole;
            p.x = uint32_t(x), p.y = uint32_t(y);
            if (x > first[0]) clip(p, 0, float(x), 1);
            if (x < last[0]) clip(p, 0, float(x + 1), -1);
            if (y > first[1]) clip(p, 1, float(y), 1);
            if (y < last[1]) clip(p, 1, float(y + 1), -1);
            if (p.count < 3) continue;
            for (int i = 0; i < p.count; ++i)
                p.corners[i].uv = p.corners[i].uv - Vec2{float(x), float(y)};
            emit(p);
        }
    return true;
}

PageFileSource::PageFileSource(std::string path, Options options) : path_(std::move(path)), options_(options) {
    auto file = std::make_unique<VtFile>();
    if (!file->open(path_) || file->empty() || file->levels() > 12 || file->pagesWide() != 1u << (file->levels() - 1)) return;
    levels_ = file->levels();
    idle_.push_back({std::move(file), 0});
}

PageFileSource::~PageFileSource() = default;

VirtualTextureInfo PageFileSource::info() const {
    VirtualTextureInfo v;
    v.levels = levels_, v.widthPages = levels_ ? 1u << (levels_ - 1) : 0;
    v.pageSize = uint32_t(kVtPageSize), v.border = uint32_t(kVtPageBorder), v.mips = 2;
    switch (options_.formats) {
        case BlockFormats::None: v.format = TextureFormat::RGBA8; break;
        case BlockFormats::BC: v.format = options_.masked ? TextureFormat::BC3 : TextureFormat::BC1; break;
        case BlockFormats::ETC2: v.format = options_.masked ? TextureFormat::ETC2A : TextureFormat::ETC2; break;
    }
    v.shines = shines_;
    v.shineFormat = options_.formats == BlockFormats::None ? TextureFormat::RGBA8 : options_.formats == BlockFormats::BC ? TextureFormat::BC3 : TextureFormat::ETC2A;
    return v;
}

bool PageFileSource::read(uint32_t level, uint32_t x, uint32_t y, Texture& out, Texture* shine) {
    Handle h;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!idle_.empty()) h = std::move(idle_.back()), idle_.pop_back();
    }
    if (!h.file || ++h.uses > kUsesPerOpen) {
        h.file = std::make_unique<VtFile>(), h.uses = 0;
        if (!h.file->open(path_)) return false;
    }
    VtPageRef ref;
    VtPage page;
    std::vector<uint8_t> px(kVtPagePixels * 4), half(kVtPagePixels);
    const bool ok = h.file->find(level, x, y, ref) && h.file->read(ref, page) && decodeVtDiffuse(page, px.data());
    {
        std::lock_guard<std::mutex> lock(mutex_);
        idle_.push_back(std::move(h));
    }
    if (!ok) return false;
    if (options_.doubled) brighten(px.data(), kVtPagePixels);
    const auto pack = [&half](Texture& to, TextureFormat format, uint32_t size, const uint8_t* texels) {
        to = Texture();
        to.format = format, to.width = to.height = size;
        to.data.resize(layoutMips(to, 2));
        halve(texels, size, half.data());
        for (uint32_t l = 0; l < 2; ++l) {
            const uint8_t* from = l ? half.data() : texels;
            uint8_t* at = to.data.data() + to.mips[l].offset;
            if (format == TextureFormat::RGBA8) std::memcpy(at, from, to.mips[l].size);
            else compressBlocks(from, to.mips[l].width, to.mips[l].height, format, at);
        }
    };
    const VirtualTextureInfo v = info();
    pack(out, v.format, uint32_t(kVtPageSize), px.data());
    if (!shine) return true;
    static_assert(uint32_t(kVtShineSize) == uint32_t(kVtPageSize) / kShinePart);
    decodeVtShine(page, px.data());  // without it nothing reflects there
    pack(*shine, v.shineFormat, uint32_t(kVtShineSize), px.data());
    return true;
}

}  // namespace rage
