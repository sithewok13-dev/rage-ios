#include "engine/formats/page_atlas.h"

#include <atomic>
#include <cstring>
#include <exception>
#include <memory>
#include <mutex>
#include <thread>

#include "engine/core/bc_decode.h"
#include "engine/formats/vt.h"

namespace rage {
namespace {

constexpr float kPayload = float(kVtPagePayload);
constexpr float kSlack = 1.5f / kPayload;  // of a page; the border holds 4 texels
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

// Compresses pixels into `dst`, whose rows of blocks are `dstBlocks` long. Sides may be any size.
void compressBlocks(const uint8_t* px, uint32_t w, uint32_t h, bool alpha, uint8_t* dst, size_t dstBlocks) {
    const size_t bytes = alpha ? 16 : 8;
    for (uint32_t y = 0; y < h; y += 4)
        for (uint32_t x = 0; x < w; x += 4) {
            uint8_t block[64];
            for (uint32_t j = 0; j < 4; ++j)
                for (uint32_t i = 0; i < 4; ++i)
                    std::memcpy(block + (j * 4 + i) * 4,
                                px + (size_t(std::min(y + j, h - 1)) * w + std::min(x + i, w - 1)) * 4, 4);
            uint8_t* out = dst + (size_t(y / 4) * dstBlocks + x / 4) * bytes;
            if (alpha) encodeAlpha(block, out), out += 8;
            encodeBC1(block, out);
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

// The game's shaders double the stored colour of baked surfaces, in display space.
void brighten(uint8_t* rgba, size_t pixels) {
    for (size_t i = 0; i < pixels * 4; ++i)
        if (i % 4 != 3) rgba[i] = uint8_t(std::min(255, rgba[i] * 2));
}

// One page, or the matching part of the nearest coarser page that can be read.
bool readPage(VtFile& f, uint32_t level, uint32_t x, uint32_t y, uint8_t* rgba) {
    for (uint32_t up = 0; level + up < f.levels(); ++up) {
        VtPageRef ref;
        VtPage page;
        if (!f.find(level + up, x >> up, y >> up, ref) || !f.read(ref, page)) continue;
        std::vector<uint8_t> px(kVtPagePixels * 4);
        if (!decodeVtDiffuse(page, up ? px.data() : rgba)) continue;
        if (!up) return true;
        const float scale = 1.0f / float(1u << up);
        const float ox = float(x & ((1u << up) - 1)) * kPayload * scale, oy = float(y & ((1u << up) - 1)) * kPayload * scale;
        auto from = [&](uint32_t i, float o) {
            return size_t(clampf(o + (float(i) + 0.5f - kVtPageBorder) * scale + kVtPageBorder, 0, kVtPageSize - 1));
        };
        for (uint32_t j = 0; j < uint32_t(kVtPageSize); ++j)
            for (uint32_t i = 0; i < uint32_t(kVtPageSize); ++i)
                std::memcpy(rgba + (size_t(j) * kVtPageSize + i) * 4, &px[(from(j, oy) * kVtPageSize + from(i, ox)) * 4], 4);
        return true;
    }
    return false;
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

Texture compressTexture(const Texture& in, bool alpha) {
    Texture t;
    t.name = in.name, t.srgb = in.srgb;
    t.width = in.width, t.height = in.height;
    t.format = alpha ? TextureFormat::BC3 : TextureFormat::BC1;
    t.data.resize(layoutMips(t, uint32_t(in.mips.size())));
    for (size_t l = 0; l < t.mips.size(); ++l)
        compressBlocks(in.data.data() + in.mips[l].offset, t.mips[l].width, t.mips[l].height, alpha,
                       t.data.data() + t.mips[l].offset, (t.mips[l].width + 3) / 4);
    return t;
}

bool cutToPages(const Vertex tri[3], uint32_t pagesWide, const std::function<void(const PagePolygon&)>& emit) {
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
        first[k] = std::min(int(lo[k] + kSlack), int(pagesWide) - 1);
        last[k] = std::max(first[k], std::min(int(std::ceil(hi[k] - kSlack)) - 1, int(pagesWide) - 1));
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

int PageAtlas::addFile(const std::string& path) {
    for (size_t i = 0; i < files_.size(); ++i)
        if (files_[i].path == path) return int(i);
    VtFile f;
    File file;
    file.path = path;
    if (f.open(path) && !f.empty()) file.levels = f.levels();
    files_.push_back(file);
    return int(files_.size()) - 1;
}

PageAtlas::Tile PageAtlas::place(int file, uint32_t level, uint32_t x, uint32_t y, bool masked) {
    const uint64_t key = uint64_t(file) << 40 | uint64_t(level) << 32 | uint64_t(y) << 16 | x;
    auto [it, fresh] = index_[masked].try_emplace(key, uint32_t(pages_[masked].size()));
    if (fresh) pages_[masked].push_back({file, level, x, y});
    const uint32_t i = it->second, in = i % kPagesPerTexture;
    return {i / kPagesPerTexture, in % kPagesPerSide, in / kPagesPerSide};
}

size_t PageAtlas::pageCount(uint32_t level) const {
    size_t n = 0;
    for (const auto& pages : pages_)
        for (const Page& p : pages) n += p.level == level;
    return n;
}

Vec2 PageAtlas::atlasUv(const Tile& t, Vec2 uv) {
    auto map = [](uint32_t tile, float v) {
        return (float(tile * kVtPageSize + kVtPageBorder) + v * kPayload) / float(kTextureSize);
    };
    return {map(t.x, uv.x), map(t.y, uv.y)};
}

bool PageAtlas::build(std::vector<Texture>& out, const std::function<bool(float)>& progress) {
    // Each worker has its own open files. Pages next to each other in the atlas share ancestors.
    std::vector<std::vector<std::unique_ptr<VtFile>>> open(kMaxWorkers);
    for (auto& o : open) o.resize(files_.size());
    std::atomic<size_t> failed{0}, done{0};
    std::mutex progressMutex;
    const size_t first = out.size();
    for (bool masked : {false, true})
        for (uint32_t i = 0; i < textureCount(masked); ++i) {
            Texture t;
            t.name = std::string(masked ? "masked pages " : "pages ") + std::to_string(i);
            t.format = masked ? TextureFormat::BC3 : TextureFormat::BC1;
            t.width = kTextureSize, t.height = kTextureSize;
            t.data.resize(layoutMips(t, kMips));
            out.push_back(std::move(t));
        }
    const size_t opaque = pages_[0].size(), total = pageCount();
    const bool finished = parallelFor(total, [&](size_t i, unsigned worker) {
        const bool masked = i >= opaque;
        const size_t n = masked ? i - opaque : i;
        const Page& page = pages_[masked][n];
        Texture& t = out[first + (masked ? textureCount(false) : 0) + n / kPagesPerTexture];
        std::unique_ptr<VtFile>& file = open[worker][size_t(page.file)];
        if (!file) {
            file = std::make_unique<VtFile>();
            file->open(files_[size_t(page.file)].path);
        }
        std::vector<uint8_t> px(kVtPagePixels * 4), half(kVtPagePixels);
        if (!readPage(*file, page.level, page.x, page.y, px.data())) {
            std::fill(px.begin(), px.end(), uint8_t(128));
            ++failed;
        } else {
            brighten(px.data(), kVtPagePixels);
        }
        const size_t in = n % kPagesPerTexture, tx = in % kPagesPerSide, ty = in / kPagesPerSide;
        uint32_t size = kVtPageSize;
        for (uint32_t l = 0; l < kMips; ++l, size /= 2) {
            const size_t across = size_t(kTextureSize >> l) / 4;
            uint8_t* dst = t.data.data() + t.mips[l].offset + (ty * (size / 4) * across + tx * (size / 4)) * (masked ? 16 : 8);
            compressBlocks(px.data(), size, size, masked, dst, across);
            half.resize(size_t(size) * size);
            halve(px.data(), size, half.data());
            px.swap(half);
        }
        const size_t k = ++done;
        if (progress && k % 64 == 0) {
            std::lock_guard<std::mutex> lock(progressMutex);
            return progress(float(k) / float(total));
        }
        return true;
    });
    failed_ = failed;
    return finished;
}

void virtualRectSize(Vec2 scale, uint32_t pagesWide, uint32_t maxSize, uint32_t& level, uint32_t& w, uint32_t& h) {
    const float full = float(pagesWide) * kPayload;
    level = 0;
    float fw = std::fabs(scale.x) * full, fh = std::fabs(scale.y) * full;
    while (std::max(fw, fh) > float(maxSize) && pagesWide >> (level + 1)) fw /= 2, fh /= 2, ++level;
    auto size = [&](float v) { return uint32_t(clampf(std::round(v / 4), 1, float(std::max(4u, maxSize) / 4))) * 4; };
    w = size(fw), h = size(fh);
}

bool readVirtualRect(const std::string& path, Vec2 scale, Vec2 bias, uint32_t maxSize, Texture& out) {
    VtFile f;
    if (!f.open(path) || f.empty()) return false;
    uint32_t level, w, h;
    virtualRectSize(scale, f.pagesWide(), maxSize, level, w, h);
    const uint32_t wide = f.pagesWide() >> level;
    std::unordered_map<uint32_t, std::vector<uint8_t>> pages;
    std::vector<uint8_t> px(size_t(w) * h * 4);
    size_t good = 0;
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            float s = clampf(bias.x + scale.x * (float(x) + 0.5f) / float(w), 0, 1) * float(wide);
            float t = clampf(bias.y + scale.y * (float(y) + 0.5f) / float(h), 0, 1) * float(wide);
            uint32_t pageX = std::min(uint32_t(s), wide - 1), pageY = std::min(uint32_t(t), wide - 1);
            auto [it, fresh] = pages.try_emplace(pageY << 16 | pageX);
            if (fresh) {
                it->second.assign(kVtPagePixels * 4, 128);
                good += readPage(f, level, pageX, pageY, it->second.data());
            }
            auto texel = [](float v, uint32_t page) {
                return size_t(std::min(int((v - float(page)) * kPayload), kVtPagePayload - 1) + kVtPageBorder);
            };
            std::memcpy(&px[(size_t(y) * w + x) * 4], &it->second[(texel(t, pageY) * kVtPageSize + texel(s, pageX)) * 4], 4);
        }
    out = makeTextureRGBA8("", w, h, std::move(px));
    return good > 0;
}

}  // namespace rage
