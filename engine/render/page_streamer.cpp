#include "engine/render/page_streamer.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <exception>
#include <unordered_map>
#include <unordered_set>

#include "engine/core/threads.h"
#include "engine/render/run_log.h"

namespace rage {
namespace {

constexpr std::chrono::milliseconds kPlanEvery{100};
constexpr float kLoadedLoad = 2;          // how much more pages count that are there already: one level
constexpr float kOutOfView = 0.25f;       // how much less pages behind the viewer count: two levels
constexpr float kWiderView = 1.5f;        // but what is just outside the picture counts in full
constexpr float kMostNeed = 3;            // at level 0; where even that is coarse, more is not gained
constexpr float kHiddenDensity = 0.5f;    // texels per metre. Levels give surfaces nobody should see 1 or 2 texels
constexpr float kHiddenNeed = 1.01f;
constexpr float kSeenNeed = 64;           // for a page reported by addFeedback
constexpr uint32_t kFresh = kFeedbackRows;   // reports for which a page that was seen comes before others
constexpr uint32_t kRemember = kFresh + 2;   // and for which it is important at all
constexpr uint32_t kSettled = kFeedbackTurns + 4;  // reports of a view that stands still until all of it was looked at; a few are late
constexpr int64_t kMaxCells = 1 << 16;    // pages one triangle may touch

uint32_t spread(uint32_t v) {
    v = (v | v << 8) & 0x00ff00ff, v = (v | v << 4) & 0x0f0f0f0f;
    v = (v | v << 2) & 0x33333333, v = (v | v << 1) & 0x55555555;
    return v;
}
uint32_t gather(uint32_t v) {
    v &= 0x55555555;
    v = (v | v >> 1) & 0x33333333, v = (v | v >> 2) & 0x0f0f0f0f;
    v = (v | v >> 4) & 0x00ff00ff, v = (v | v >> 8) & 0x0000ffff;
    return v;
}
uint32_t morton(uint32_t x, uint32_t y) { return spread(x) | spread(y) << 1; }  // siblings are neighbours

struct Touched {
    Aabb bounds;
    double texels = 0, area = 0;
};

// The pages of level 0 that a triangle's texture coordinates (in pages) cover, and where they are.
void touch(const Vec3 p[3], const Vec2 uv[3], uint32_t wide, float payload, std::unordered_map<uint32_t, Touched>& out) {
    float lo[2] = {FLT_MAX, FLT_MAX}, hi[2] = {-FLT_MAX, -FLT_MAX};
    Aabb whole;
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(uv[i].x) || !std::isfinite(uv[i].y)) return;
        lo[0] = std::min(lo[0], uv[i].x), hi[0] = std::max(hi[0], uv[i].x);
        lo[1] = std::min(lo[1], uv[i].y), hi[1] = std::max(hi[1], uv[i].y);
        whole.add(p[i]);
    }
    const float slack = 0.02f / payload;  // for rounding; filtering stays within a page and its border
    int first[2], last[2];
    for (int k = 0; k < 2; ++k) {
        first[k] = int(clampf(lo[k] - slack, 0, float(wide - 1)));
        last[k] = int(clampf(hi[k] + slack, 0, float(wide - 1)));
    }
    if (int64_t(last[0] - first[0] + 1) * (last[1] - first[1] + 1) > kMaxCells) return;
    const Vec2 a = uv[1] - uv[0], b = uv[2] - uv[0];
    const float det = a.x * b.y - a.y * b.x;
    const Vec3 e = p[1] - p[0], f = p[2] - p[0];
    const double area = length(cross(e, f)), texels = std::fabs(double(det)) * payload * payload;
    const bool single = first[0] == last[0] && first[1] == last[1];
    for (int y = first[1]; y <= last[1]; ++y)
        for (int x = first[0]; x <= last[0]; ++x) {
            Aabb box = whole;
            if (!single && std::fabs(det) > 1e-12f) {
                // Skip pages wholly outside one edge.
                bool outside = false;
                for (int k = 0; k < 3 && !outside; ++k) {
                    const Vec2 from = uv[k], to = uv[(k + 1) % 3];
                    const float nx = -(to.y - from.y) * (det > 0 ? 1.0f : -1.0f), ny = (to.x - from.x) * (det > 0 ? 1.0f : -1.0f);
                    const float cx = nx > 0 ? float(x + 1) + slack : float(x) - slack, cy = ny > 0 ? float(y + 1) + slack : float(y) - slack;
                    outside = nx * (cx - from.x) + ny * (cy - from.y) < 0;
                }
                if (outside) continue;
                // The page's square mapped onto the triangle's plane.
                Aabb part;
                for (int k = 0; k < 4; ++k) {
                    const Vec2 q = Vec2{float(x + (k & 1)), float(y + (k >> 1))} - uv[0];
                    part.add(p[0] + e * ((q.x * b.y - q.y * b.x) / det) + f * ((a.x * q.y - a.y * q.x) / det));
                }
                part.min = vmax(part.min, whole.min), part.max = vmin(part.max, whole.max);
                if (part.valid() && isFinite(part.min) && isFinite(part.max)) box = part;
            }
            Touched& t = out[uint32_t(y) << 16 | uint32_t(x)];
            t.bounds.add(box);
            t.texels += texels, t.area += area;
        }
}

float scaleOf(const Mat4& m) { return std::cbrt(std::max(1e-12f, std::fabs(normalMatrix(m).determinant))); }

}  // namespace

size_t PagePool::bytes() const {
    size_t n = 0;
    for (uint32_t l = 0; l < mips; ++l)
        n += mipByteSize(format, tilesPerSide * pageSize >> l, tilesPerSide * pageSize >> l) * layers;
    for (uint32_t l = 0; l < mips && shines; ++l)
        n += mipByteSize(shineFormat, tilesPerSide * pageSize / kShinePart >> l, tilesPerSide * pageSize / kShinePart >> l) * layers;
    return n;
}

PageSet::PageSet(size_t expected) {
    size_t n = 16;
    while (n < expected * 2) n *= 2;
    keys_.assign(n, kFree);
}

size_t PageSet::place(uint64_t key) const {
    size_t i = size_t((key * 0x9e3779b97f4a7c15u) >> 32) & (keys_.size() - 1);
    while (keys_[i] != kFree && keys_[i] != key) i = (i + 1) & (keys_.size() - 1);
    return i;
}

bool PageSet::has(uint64_t key) const { return keys_[place(key)] == key; }

bool PageSet::insert(uint64_t key) {
    const size_t i = place(key);
    if (keys_[i] == key) return false;
    keys_[i] = key;
    if (++size_ * 2 > keys_.size()) {
        PageSet more(keys_.size());
        for (uint64_t k : keys_)
            if (k != kFree) more.insert(k);
        std::swap(*this, more);
    }
    return true;
}

// ---- PagePlan -----------------------------------------------------------------------------------

void PagePlan::build(const Scene& s) {
    cells_.clear(), ranges_.clear(), uses_.clear();
    meshUses_.assign(s.meshes.size(), {});
    counts_.assign(s.virtualTextures.size(), 0);
    nearest_ = 0.25f * s.unitsPerMeter;
    hidden_ = kHiddenDensity / s.unitsPerMeter;
    std::vector<std::vector<uint32_t>> instances(s.meshes.size());
    for (uint32_t i = 0; i < s.instances.size(); ++i) instances[s.instances[i].mesh].push_back(i);

    struct Raw {
        uint32_t code;  // of the cell
        uint32_t mesh;  // kNone, or for meshUses_
        Use use;
    };
    std::vector<std::vector<Raw>> raw(s.virtualTextures.size());
    // This takes long in large levels: every submesh by itself on a few threads, put together in their order.
    struct Part {
        uint32_t mesh;
        const Submesh* submesh;
        std::vector<Raw> list;
    };
    std::vector<Part> parts;
    for (uint32_t mi = 0; mi < s.meshes.size(); ++mi)
        for (const Submesh& u : s.meshes[mi].submeshes)
            if (s.materials[u.material].virtualTexture != kNone && !(u.nearDistance > 0)) parts.push_back({mi, &u, {}});
    std::vector<VirtualTextureInfo> infos;
    for (const auto& t : s.virtualTextures) infos.push_back(t->info());
    std::atomic<size_t> next{0};
    const auto work = [&] {
        std::unordered_map<uint32_t, Touched> touched;
        std::vector<std::pair<uint32_t, Touched>> pages;
        for (size_t part; (part = next++) < parts.size();) {
            const uint32_t mi = parts[part].mesh;
            const Mesh& m = s.meshes[mi];
            const Submesh& u = *parts[part].submesh;
            const Material& mat = s.materials[u.material];
            const VirtualTextureInfo& info = infos[mat.virtualTexture];
            const float wide = float(info.widthPages), payload = float(info.pageSize - 2 * info.border);
            touched.clear();
            for (uint32_t i = 0; i + 2 < u.indexCount; i += 3) {
                Vec3 p[3];
                Vec2 uv[3];
                for (uint32_t k = 0; k < 3; ++k) {
                    const Vertex& v = m.vertices[m.indices[u.firstIndex + i + k]];
                    p[k] = v.position;
                    uv[k] = {clampf(v.uv.x * mat.virtualRect.z + mat.virtualRect.x, 0, 1) * wide,
                             clampf(v.uv.y * mat.virtualRect.w + mat.virtualRect.y, 0, 1) * wide};
                }
                touch(p, uv, info.widthPages, payload, touched);
            }
            pages.clear();
            for (const auto& t : touched) pages.push_back({morton(t.first & 0xffff, t.first >> 16), t.second});
            std::sort(pages.begin(), pages.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            // Join the pages of a cell unless they are used far apart.
            std::vector<Raw> joined;
            size_t cellStart = 0;
            for (const auto& [code, t] : pages) {
                if (joined.size() > cellStart && joined.back().code != code >> 4) cellStart = joined.size();
                const float density = t.area > 0 ? float(std::sqrt(t.texels / t.area)) : 0;
                const uint32_t bit = 1u << (gather(code & 15) + 4 * gather((code & 15) >> 1));
                bool found = false;
                for (size_t k = cellStart; k < joined.size() && !found; ++k) {
                    Use& other = joined[k].use;
                    Aabb both = other.bounds;
                    both.add(t.bounds);
                    if (length(both.extent()) > 1.5f * (length(other.bounds.extent()) + length(t.bounds.extent()))) continue;
                    if (density > 2 * other.density || other.density > 2 * density) continue;
                    other.bounds = both, other.density = std::max(other.density, density), other.mask |= bit;
                    found = true;
                }
                if (!found) joined.push_back({code >> 4, kNone, {t.bounds, density, 0, bit}});
            }
            std::vector<Raw>& list = parts[part].list;
            for (Raw& r : joined) {
                for (uint32_t i : instances[mi]) {
                    const Mat4& to = s.instances[i].transform;
                    list.push_back({r.code, kNone, {transformAabb(to, r.use.bounds), r.use.density / scaleOf(to), 0, r.use.mask}});
                }
                if (instances[mi].empty()) r.mesh = mi, list.push_back(r);
            }
        }
    };
    together(std::min<size_t>(4, parts.size()), work);
    for (Part& part : parts) {
        std::vector<Raw>& list = raw[s.materials[part.submesh->material].virtualTexture];
        list.insert(list.end(), part.list.begin(), part.list.end());
        std::vector<Raw>().swap(part.list);
    }

    for (uint32_t t = 0; t < raw.size(); ++t) {
        std::vector<Raw>& list = raw[t];
        if (list.empty()) continue;
        std::sort(list.begin(), list.end(), [](const Raw& a, const Raw& b) { return a.code < b.code; });
        std::vector<uint32_t> codes, above;
        const uint32_t levels = infos[t].levels, start = std::min(2u, levels - 1);
        ranges_.push_back({uint32_t(cells_.size()), t, start});
        for (size_t i = 0; i < list.size();) {
            const uint32_t code = list[i].code;
            codes.push_back(code);
            cells_.push_back({kNone, uint16_t(gather(code)), uint16_t(gather(code >> 1))});
            uint32_t mask = 0;
            for (; i < list.size() && list[i].code == code; ++i) {
                list[i].use.cell = uint32_t(cells_.size()) - 1;
                mask |= list[i].use.mask;
                if (list[i].mesh == kNone) uses_.push_back(list[i].use);
                else meshUses_[list[i].mesh].push_back(list[i].use);
            }
            if (levels > 1)
                for (uint32_t k = 0; k < 16; ++k) counts_[t] += mask >> k & 1;
            if (levels > 2)
                for (uint32_t quarter : {0x33u, 0xccu, 0x3300u, 0xcc00u}) counts_[t] += (mask & quarter) != 0;
            ++counts_[t];
        }
        for (uint32_t level = start + 1; level < levels; ++level) {
            const uint32_t below = ranges_.back().first;
            ranges_.push_back({uint32_t(cells_.size()), t, level});
            above.clear();
            for (uint32_t i = 0; i < codes.size(); ++i) {
                const uint32_t code = codes[i] >> 2;
                if (above.empty() || above.back() != code) {
                    above.push_back(code);
                    cells_.push_back({kNone, uint16_t(gather(code)), uint16_t(gather(code >> 1))});
                    ++counts_[t];
                }
                cells_[below + i].parent = uint32_t(cells_.size()) - 1;
            }
            codes.swap(above);
        }
    }
    cells_.shrink_to_fit();
    uses_.shrink_to_fit();
}

void PagePlan::evaluate(Vec3 eye, const Frustum* frustum, float pixels, const std::vector<Dynamic>& dynamic,
                        std::vector<Page>& out) const {
    out.clear();
    auto needOf = [&](float density, float distance) {
        if (density < hidden_) return kHiddenNeed;
        return std::min(kMostNeed, 2 * pixels / (density * std::max(nearest_, distance)));
    };
    struct Value {
        float need = 0, load = 0;
        void raise(float n, float l) { need = std::max(need, n), load = std::max(load, l); }
    };
    // Per use its value at level 0. Dynamic uses come after the static ones, in any order of cells.
    std::vector<std::pair<const Use*, Value>> moving;
    for (const Dynamic& d : dynamic)
        if (d.mesh < meshUses_.size())
            for (const Use& u : meshUses_[d.mesh]) {
                const float n = needOf(u.density, d.distance);
                moving.push_back({&u, {n, n}});
            }
    std::sort(moving.begin(), moving.end(), [](const auto& a, const auto& b) { return a.first->cell < b.first->cell; });

    std::vector<Value> value(cells_.size());
    size_t range = 0, use = 0, move = 0;
    for (uint32_t c = 0; c < cells_.size(); ++c) {  // children come before their parents
        while (range + 1 < ranges_.size() && ranges_[range + 1].first <= c) ++range;
        const Range& r = ranges_[range];
        const Cell& cell = cells_[c];
        Value fine[16];
        bool any = false;
        auto spreadOut = [&](const Use& u, Value v) {
            value[c].raise(v.need * float(1u << r.level), v.load * float(1u << r.level));
            if (v.need <= 0.5f || !r.level) return;
            any = true;
            for (uint32_t k = 0; k < 16; ++k)
                if (u.mask >> k & 1) fine[k].raise(v.need, v.load);
        };
        for (; use < uses_.size() && uses_[use].cell == c; ++use) {
            const Use& u = uses_[use];
            const float n = needOf(u.density, distanceTo(u.bounds, eye));
            spreadOut(u, {n, frustum && !frustum->intersects(u.bounds) ? n * kOutOfView : n});
        }
        for (; move < moving.size() && moving[move].first->cell == c; ++move) spreadOut(*moving[move].first, moving[move].second);
        if (any) {
            Value middle[4];
            for (uint32_t k = 0; k < 16; ++k) {
                if (r.level == 2) middle[(k >> 1 & 1) | (k >> 3) << 1].raise(fine[k].need * 2, fine[k].load * 2);
                if (fine[k].need > 1)
                    out.push_back({PageKey::pack(r.texture, 0, uint32_t(cell.x) * 4 + k % 4, uint32_t(cell.y) * 4 + k / 4), fine[k].need, fine[k].load});
            }
            if (r.level == 2)
                for (uint32_t k = 0; k < 4; ++k)
                    if (middle[k].need > 1)
                        out.push_back({PageKey::pack(r.texture, 1, uint32_t(cell.x) * 2 + k % 2, uint32_t(cell.y) * 2 + k / 2), middle[k].need, middle[k].load});
        }
        if (cell.parent != kNone) value[cell.parent].raise(value[c].need * 2, value[c].load * 2);
        if (value[c].need > 1 || cell.parent == kNone)
            out.push_back({PageKey::pack(r.texture, r.level, cell.x, cell.y), value[c].need, value[c].load});
    }
}

size_t PagePlan::bytes() const {
    size_t n = cells_.capacity() * sizeof(Cell) + uses_.capacity() * sizeof(Use);
    for (const auto& m : meshUses_) n += m.capacity() * sizeof(Use) + sizeof(m);
    return n;
}

// ---- PageStreamer -------------------------------------------------------------------------------

PageStreamer::PageStreamer(const Scene& s, size_t poolBytes, unsigned threads) {
    plan_.build(s);
    moveStep_ = 0.25f * s.unitsPerMeter;
    std::vector<size_t> pagesIn;  // by pool
    for (const auto& source : s.virtualTextures) {
        VirtualTexture t;
        t.source = source;
        t.info = source->info();
        const VirtualTextureInfo& v = t.info;
        for (; t.pool < pools_.size(); ++t.pool) {
            const PagePool& p = pools_[t.pool];
            if (p.format == v.format && p.srgb == v.srgb && p.pageSize == v.pageSize && p.border == v.border && p.mips == v.mips && (!p.shines || !v.shines || p.shineFormat == v.shineFormat)) break;
        }
        if (t.pool == pools_.size()) {
            PagePool p;
            p.format = v.format, p.srgb = v.srgb, p.pageSize = v.pageSize, p.border = v.border, p.mips = v.mips;
            p.tilesPerSide = std::max(1u, 2048 / v.pageSize);
            pools_.push_back(p);
            pagesIn.push_back(0);
        }
        // One pool for pages with and without the second picture: two would leave less room for either.
        if (v.shines) pools_[t.pool].shines = true, pools_[t.pool].shineFormat = v.shineFormat;
        for (uint32_t l = 0; l < v.levels; ++l) {
            const uint32_t w = v.widthPages >> l;
            t.table.emplace_back(size_t(w) * w, kNoPage);
            stats_.bookkeepingBytes += size_t(w) * w * 4;
        }
        textures_.push_back(std::move(t));
    }
    size_t pages = 0;
    for (uint32_t t = 0; t < textures_.size(); ++t) pagesIn[textures_[t].pool] += plan_.pageCount(t), pages += plan_.pageCount(t);

    // Share the memory out by the number of pages, with a tenth in equal parts so that small pools are
    // not starved, then round down to whole layers.
    auto layerBytes = [&](const PagePool& p) {
        PagePool one = p;
        one.layers = 1;
        return one.bytes();
    };
    double total = 0;
    for (size_t i = 0; i < pools_.size(); ++i) total += double(pagesIn[i]) * double(layerBytes(pools_[i]));
    for (size_t i = 0; i < pools_.size(); ++i) {
        PagePool& p = pools_[i];
        size_t perLayer = size_t(p.tilesPerSide) * p.tilesPerSide;
        const size_t enough = (pagesIn[i] + perLayer - 1) / perLayer;
        const double share = 0.9 * double(poolBytes) * double(pagesIn[i]) / std::max(1.0, total) +
                             0.1 * double(poolBytes) / double(pools_.size()) / double(layerBytes(p));
        p.layers = uint32_t(std::clamp<size_t>(size_t(share), 1, std::max<size_t>(1, std::min<size_t>(enough, 2048))));
        if (p.layers == 1) {  // less than a whole one may do, or be all there is room for
            const double side = std::min(std::ceil(std::sqrt(double(pagesIn[i]))), std::floor(std::sqrt(share * double(perLayer))));
            p.tilesPerSide = uint32_t(std::clamp(side, std::min(4.0, double(p.tilesPerSide)), double(p.tilesPerSide)));
            perLayer = size_t(p.tilesPerSide) * p.tilesPerSide;
        }
        p.capacity = uint32_t(std::min(pagesIn[i], perLayer * p.layers));
        slots_.push_back({});
        slots_.back().page.assign(p.capacity, kNoKey);
        stats_.capacity += p.capacity;
    }
    first_ = pools_;
    stats_.pagesInUse = pages;
    stats_.bookkeepingBytes += plan_.bytes();
    if (pages)
        {
        threads_.emplace_back([this] { choose(); });
        for (unsigned i = 0; i < std::max(1u, threads); ++i) threads_.emplace_back([this] { read(); });
    }
}

PageStreamer::~PageStreamer() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    planner_.notify_all();
    ready_.notify_all();
    for (std::thread& t : threads_) t.join();
}

// Whether nothing on the screen moves by more than a small part of a pixel.
static bool sameView(const PageStreamer::View& a, const PageStreamer::View& b) {
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            if (const float x = a.viewProjection.at(r, c), y = b.viewProjection.at(r, c); std::fabs(x - y) > 2e-5f * std::max(1.0f, std::max(std::fabs(x), std::fabs(y)))) return false;
    return a.pixelsPerRadian == b.pixelsPerRadian;
}

void PageStreamer::setView(const View& v, const std::vector<PagePlan::Dynamic>& dynamic) {
    if (threads_.empty()) return;
    if (!haveView_ || !sameView(v, exact_)) {
        std::lock_guard<std::mutex> lock(mutex_);
        still_ = 0, settled_ = false, exact_ = v;
    }
    bool changed = !haveView_ || lengthSq(v.eye - planned_.eye) > moveStep_ * moveStep_ ||
                   std::fabs(v.pixelsPerRadian - planned_.pixelsPerRadian) > 0.1f * planned_.pixelsPerRadian ||
                   dynamic.size() != plannedDynamic_.size();
    if (!changed) {
        // The planes' directions show how far the camera has turned; about ten degrees count.
        const Frustum a = Frustum::fromViewProjection(v.viewProjection), b = Frustum::fromViewProjection(planned_.viewProjection);
        const Vec3 x = normalize(Vec3{a.planes[0].x, a.planes[0].y, a.planes[0].z}), y = normalize(Vec3{b.planes[0].x, b.planes[0].y, b.planes[0].z});
        const Vec3 z = normalize(Vec3{a.planes[2].x, a.planes[2].y, a.planes[2].z}), w = normalize(Vec3{b.planes[2].x, b.planes[2].y, b.planes[2].z});
        changed = dot(x, y) < 0.985f || dot(z, w) < 0.985f;
        for (size_t i = 0; i < dynamic.size() && !changed; ++i)
            changed = dynamic[i].mesh != plannedDynamic_[i].mesh ||
                      std::fabs(dynamic[i].distance - plannedDynamic_[i].distance) > std::max(moveStep_, 0.25f * plannedDynamic_[i].distance);
    }
    if (!changed) return;
    const bool far = !haveView_ || lengthSq(v.eye - planned_.eye) > 400 * moveStep_ * moveStep_;
    planned_ = v, plannedDynamic_ = dynamic, haveView_ = true;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // After a jump there is nothing to follow: at once.
        hurry_ |= far;
        view_ = v, dynamic_ = dynamic;
        planWanted_ = true;
    }
    planner_.notify_one();
}

void PageStreamer::addFeedback(const std::vector<Seen>& pages) {
    if (threads_.empty()) return;
    std::vector<std::pair<uint64_t, uint32_t>> keys;
    keys.reserve(pages.size());
    for (const Seen& s : pages) {
        if (s.texture >= textures_.size() || s.level >= textures_[s.texture].info.levels) continue;
        const uint32_t wide = textures_[s.texture].info.widthPages >> s.level;
        if (s.x < wide && s.y < wide) keys.push_back({PageKey::pack(s.texture, s.level, s.x, s.y), s.pixels});
    }
    bool missing = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (size_t i = 0; i < keys.size() && !missing; ++i) missing = !slotOf_.count(keys[i].first) && !failed_.has(keys[i].first) && !onScreen_.has(keys[i].first);
        // Everything was looked at: once more, and from now on without regard to how it came to be like this.
        const uint32_t still = still_ < kSettled ? ++still_ : 0;
        missing |= still == kSettled;
        reports_.push_back({std::move(keys), still});
        // Without a plan nobody would clear them away.
        if (reports_.size() > kRemember + still_) reports_.erase(reports_.begin());
        // Views of a moment ago took the room of this one. They are forgotten by now.
        if (crowded_ && !settled_ && ++sinceCrowded_ >= kRemember) missing = true;
        planWanted_ |= missing;
    }
    if (missing) planner_.notify_one();
}

// Chooses the pages to have and the order to read them in. All that takes long is done without the lock, which the
// thread that draws needs as well.
void PageStreamer::plan(std::unique_lock<std::mutex>& lock) {
    const auto start = std::chrono::steady_clock::now();
    planWanted_ = false, planning_ = true;
    const bool settles = still_ >= kSettled;
    const View view = settles ? exact_ : view_;
    settled_ = settles, failedNow_ = false;
    const std::vector<PagePlan::Dynamic> dynamic = dynamic_;
    std::vector<Report> reports;
    std::vector<std::vector<uint64_t>> slots;
    reports.swap(reports_);
    evicted_.clear();
    for (const Slots& s : slots_) slots.push_back(s.page);
    const PageSet failed = failed_;
    lock.unlock();

    for (const auto& r : reports) {
        ++report_;
        round_ += r.still == 1;
        const bool counts = r.still > kSettled - kFeedbackTurns;  // each turn once
        for (const auto& [key, pixels] : r.pages) {
            Sighting& s = seen_[key];
            if (s.round != round_) s.round = round_, s.all = 0;
            s.report = report_, s.pixels = pixels, s.all += counts ? pixels : 0;
        }
    }
    PageSet loaded(stats_.capacity);
    for (const auto& s : slots)
        for (uint64_t key : s)
            if (key != kNoKey) loaded.insert(key);
    Mat4 wide = view.viewProjection;
    for (int c = 0; c < 4; ++c) wide.at(0, c) /= kWiderView, wide.at(1, c) /= kWiderView;
    const Frustum frustum = Frustum::fromViewProjection(wide);
    std::vector<PagePlan::Page> all;
    plan_.evaluate(view.eye, &frustum, view.pixelsPerRadian, dynamic, all);
    // Pages on screen, and through them their parents, come before all others. Where even for those there is no room, the ones
    // that make the most pixels better are taken, and those most that are the most blurred without it. What is read first is
    // another matter: there what has gone out of view counts less with every report. So all of the picture gets sharp at the
    // same pace, and the past does not hold it up.
    struct Worth {
        float take = 0, order = 0;
    };
    PageSet onScreen(seen_.size() * 2);
    std::unordered_map<uint64_t, Worth> worth;
    worth.reserve(seen_.size() * 2);
    for (auto it = seen_.begin(); it != seen_.end();) it = report_ - it->second.report >= kFeedbackTurns ? seen_.erase(it) : std::next(it);
    for (const auto& [page, last] : seen_) {
        const uint32_t ago = report_ - last.report;
        if (!settles && ago >= kRemember) continue;
        float take = settles ? float(last.round == round_ ? last.all : last.pixels) / float(kFeedbackRows) : ago < kFresh ? float(last.pixels) : 0.5f * float(last.pixels);
        float order = settles ? take : float(last.pixels) / float(1 + ago);
        for (uint64_t key = page;; key = PageKey::parent(key), take *= 2, order *= 2) {
            onScreen.insert(key);
            Worth& w = worth[key];
            w.take += take, w.order += order;
            if (PageKey::level(key) + 1 >= textures_[PageKey::texture(key)].info.levels) break;
        }
    }
    std::vector<PagePlan::Page> first;
    for (const auto& [key, w] : worth) {
        if (failed.has(key)) continue;  // when it is on screen, its parent stands in for it
        // What is there is not given up for what is hardly better.
        const float n = kSeenNeed * std::max(float(1u << PageKey::level(key)), w.take * (!settles && loaded.has(key) ? 1.5f : 1.0f));
        first.push_back({key, n, n});
    }
    std::vector<std::vector<PagePlan::Page>> chosen(pools_.size());
    for (const PagePlan::Page& p : first) chosen[textures_[PageKey::texture(p.key)].pool].push_back(p);
    // Without this, pages of about equal value would replace each other at every step. What the viewer is
    // close to and looks at still comes before anything that is merely there.
    constexpr float most = 0.99f * kMostNeed;
    for (PagePlan::Page& p : all) {
        if ((onScreen.size() && onScreen.has(p.key)) || (failed.size() && failed.has(p.key))) continue;
        if (!settles && p.load < most && loaded.has(p.key)) p.load = std::min(most, p.load * kLoadedLoad);
        chosen[textures_[PageKey::texture(p.key)].pool].push_back(p);
    }
    all.clear();
    float sharpness = 1;
    auto more = [](const PagePlan::Page& a, const PagePlan::Page& b) { return a.load != b.load ? a.load > b.load : a.key > b.key; };
    std::vector<size_t> room;  // it may shrink only while no plan is made
    for (const PagePool& p : pools_) room.push_back(p.capacity);
    PageSet wanted(stats_.capacity);
    size_t chosenPages = 0, missing = 0;
    bool crowded = false;
    for (size_t p = 0; p < chosen.size(); ++p) {
        std::vector<PagePlan::Page>& c = chosen[p];
        if (c.size() > room[p]) {
            std::nth_element(c.begin(), c.begin() + std::ptrdiff_t(room[p]), c.end(), more);
            sharpness = std::max(sharpness, c[room[p]].load);
            crowded |= std::any_of(c.begin() + std::ptrdiff_t(room[p]), c.end(), [&](const PagePlan::Page& q) { return onScreen.has(q.key); });
            c.resize(room[p]);
        }
        chosenPages += c.size();
        for (const PagePlan::Page& q : c) {
            wanted.insert(q.key);
            if (loaded.has(q.key)) continue;
            all.push_back(q);
            if (const auto it = worth.find(q.key); it != worth.end()) all.back().load = 1e6f + it->second.order, ++missing;
        }
    }
    std::sort(all.begin(), all.end(), [&](const auto& a, const auto& b) { return more(b, a); });
    std::vector<uint64_t> queue;
    queue.reserve(all.size());
    for (const PagePlan::Page& p : all) queue.push_back(p.key);
    std::vector<std::vector<uint32_t>> available(slots.size());
    for (size_t p = 0; p < slots.size(); ++p) {
        // Free slots go first, then pages nobody wants, finest first so that no page outlives its parent.
        std::vector<uint32_t> free;
        for (uint32_t i = 0; i < slots[p].size(); ++i) {
            if (slots[p][i] == kNoKey) free.push_back(i);
            else if (!wanted.has(slots[p][i])) available[p].push_back(i);
        }
        std::sort(available[p].begin(), available[p].end(), [&](uint32_t a, uint32_t b) { return PageKey::level(slots[p][a]) > PageKey::level(slots[p][b]); });
        available[p].insert(available[p].end(), free.begin(), free.end());
    }

    lock.lock();
    std::swap(wanted_, wanted), std::swap(onScreen_, onScreen);
    queue_.swap(queue);
    // Of the pages that were there when this began, take() may have replaced some that the plan before had no use for.
    for (uint64_t page : evicted_)
        if (wanted_.has(page) && !slotOf_.count(page)) queue_.push_back(page), missing += onScreen_.has(page);
    evicted_.clear();
    crowded_ = crowded, sinceCrowded_ = 0;
    for (size_t p = 0; p < slots_.size(); ++p) slots_[p].available.swap(available[p]);
    stats_.wanted = chosenPages, stats_.missing = missing;
    stats_.sharpness = sharpness;
    ++stats_.plans;
    stats_.planMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
    planning_ = false;
    wake_.notify_all();
    ready_.notify_all();
}

void PageStreamer::choose() {
    runlog::guardThread();
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        planner_.wait(lock, [&] { return stop_ || planWanted_; });
        if (stop_) return;
        try {
            plan(lock);
        } catch (const std::bad_alloc&) {  // the pages stay as they are, until the view changes
            if (!lock.owns_lock()) lock.lock();
            planning_ = false;
            ready_.notify_all();
        }
        // Whoever moves wants the next one at once, but it would hardly differ.
        const auto rest = std::max(kPlanEvery, std::chrono::milliseconds(int(stats_.planMs * 2)));
        planner_.wait_for(lock, rest, [&] { return stop_ || hurry_; });
        hurry_ = false;
    }
}

void PageStreamer::read() {
    runlog::guardThread();
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        wake_.wait(lock, [&] { return stop_ || canRead(); });
        if (stop_) return;
        readNext(lock);
    }
}

// Reads the first page of the queue; without the lock while it takes long.
void PageStreamer::readNext(std::unique_lock<std::mutex>& lock) {
    const uint64_t page = queue_.back();
    queue_.pop_back();
    if (slotOf_.count(page) || failed_.has(page) || !busy_.insert(page).second) {  // came in while the plan was made
        if (allRead()) ready_.notify_all();
        return;
    }
    lock.unlock();

    const VirtualTexture& t = textures_[PageKey::texture(page)];
    const VirtualTextureInfo& v = t.info;
    Texture tile, shine;
    bool ok = false, noMemory = false;
    try {
        ok = v.shines ? t.source->readPage(PageKey::level(page), PageKey::x(page), PageKey::y(page), tile, shine)
                      : t.source->readPage(PageKey::level(page), PageKey::x(page), PageKey::y(page), tile);
    } catch (const std::bad_alloc&) {
        noMemory = true;
    } catch (...) {
    }
    const auto fits = [&](const Texture& x, TextureFormat format, uint32_t size) {
        bool good = x.format == format && x.width == size && x.height == size && x.mips.size() >= v.mips;
        for (uint32_t l = 0; good && l < v.mips; ++l) {
            const MipLevel& m = x.mips[l];
            good = m.width == size >> l && m.height == m.width && m.size == mipByteSize(format, m.width, m.height) &&
                   m.offset <= x.data.size() && m.size <= x.data.size() - m.offset;
        }
        return good;
    };
    ok = ok && fits(tile, v.format, v.pageSize) && (!v.shines || fits(shine, v.shineFormat, v.pageSize / kShinePart));

    lock.lock();
    ++stats_.read;
    try {
        if (ok) finished_.push_back({page, std::move(tile), std::move(shine)});
    } catch (const std::bad_alloc&) {
        ok = false, noMemory = true;
    }
    if (!ok) busy_.erase(page);
    if (!ok && !noMemory) failed_.insert(page), ++stats_.failed, failedNow_ = true;  // for want of memory only the next plan asks again
    // At rest nothing keeps the room of what turned out not to be there.
    if (settled_ && failedNow_ && allRead()) planWanted_ = true, planner_.notify_one();
    ready_.notify_all();
}

bool PageStreamer::fetch(size_t least) {
    least = std::min(least, kMaxFinished);
    bool gaveUp = false;  // under the lock
    const auto over = [&] { return stop_ || gaveUp || finished_.size() >= least || allRead(); };
    const auto work = [&] {
        std::unique_lock<std::mutex> lock(mutex_);
        while (!over()) {
            if (canRead()) readNext(lock);
            else ready_.wait(lock, [&] { return over() || canRead(); });
        }
    };
    std::thread helper([&] {
        runlog::guardThread();
        work();
    });
    try {
        work();
    } catch (...) {  // no memory: whoever loads deals with that, but not before the helper is gone
        {
            std::lock_guard<std::mutex> lock(mutex_);
            gaveUp = true;
        }
        ready_.notify_all();
        helper.join();
        throw;
    }
    helper.join();
    std::lock_guard<std::mutex> lock(mutex_);
    return !finished_.empty();
}

bool PageStreamer::wait() {
    std::unique_lock<std::mutex> lock(mutex_);
    ready_.wait(lock, [&] { return stop_ || !finished_.empty() || idle(); });
    return !finished_.empty();
}

void PageStreamer::take(size_t most, std::vector<Upload>& uploads, std::vector<TableChange>& changes) {
    uploads.clear(), changes.clear();
    bool room = false, late = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        while (uploads.size() < most && !finished_.empty()) {
            Finished f = std::move(finished_.front());
            finished_.pop_front();
            room = true;
            busy_.erase(f.page);
            if (!wanted_.has(f.page) || slotOf_.count(f.page)) continue;
            const uint32_t p = textures_[PageKey::texture(f.page)].pool;
            Slots& s = slots_[p];
            // Something wanted may have come into a slot since the plan was made.
            while (!s.available.empty() && s.page[s.available.back()] != kNoKey && wanted_.has(s.page[s.available.back()])) s.available.pop_back();
            if (s.available.empty()) {
                late = planWanted_ = true;  // it has to be read again
                continue;
            }
            const uint32_t slot = s.available.back();
            s.available.pop_back();
            if (s.page[slot] != kNoKey) {
                if (planning_) evicted_.push_back(s.page[slot]);
                slotOf_.erase(s.page[slot]);
                setEntry(s.page[slot], kNone, changes);
                --stats_.loaded;
            }
            s.page[slot] = f.page, slotOf_[f.page] = slot;
            ++stats_.loaded;
            setEntry(f.page, slot, changes);
            const uint32_t side = pools_[p].tilesPerSide, in = slot % (side * side);
            uploads.push_back({p, slot / (side * side), in % side, in / side, std::move(f.tile), std::move(f.shine)});
        }
    }
    // Also when all of them were of no use any more: the readers wait for room.
    if (room) wake_.notify_all(), ready_.notify_all();
    if (late) planner_.notify_one();
    if (uploads.empty()) return;
    // Many or large pieces: everything once is simpler.
    size_t entries = 0, all = 0;
    for (const TableChange& c : changes) entries += size_t(c.width) * c.height;
    for (const VirtualTexture& t : textures_) all += t.table[0].size() * 4 / 3;
    if (entries > all / 2) allTables(changes);
}

bool PageStreamer::shrink(size_t poolBytes, bool keep, bool starts) {
    size_t now = 0;
    for (const PagePool& p : pools_) now += p.bytes();
    if (threads_.empty() || poolBytes >= now) return false;
    std::vector<uint32_t> layers, sides;
    bool any = false;
    for (const PagePool& p : pools_) {
        const double left = double(p.layers) * double(poolBytes) / double(now);
        layers.push_back(std::max(1u, uint32_t(left)));
        const uint32_t side = keep || !starts || left >= 1 ? p.tilesPerSide : uint32_t(std::sqrt(left) * double(p.tilesPerSide));
        sides.push_back(std::max(side, std::min(4u, p.tilesPerSide)));
        any |= layers.back() < p.layers || sides.back() < p.tilesPerSide;
    }
    if (!any) return false;
    std::vector<TableChange> unused;
    {
        std::unique_lock<std::mutex> lock(mutex_);
        ready_.wait(lock, [&] { return stop_ || !planning_; });  // it reads the capacity without the lock
        for (size_t i = 0; i < pools_.size(); ++i) {
            PagePool& p = pools_[i];
            Slots& s = slots_[i];
            const uint32_t capacity = std::min(p.capacity, sides[i] * sides[i] * layers[i]);
            for (uint32_t slot = keep ? capacity : 0; slot < p.capacity; ++slot) {
                if (s.page[slot] == kNoKey) continue;
                slotOf_.erase(s.page[slot]);
                setEntry(s.page[slot], kNone, unused);
                unused.clear();
                s.page[slot] = kNoKey;
                --stats_.loaded;
            }
            stats_.capacity -= p.capacity - capacity;
            p.layers = layers[i], p.tilesPerSide = sides[i], p.capacity = capacity;
            s.page.resize(capacity);
            s.page.shrink_to_fit();
            s.available.clear();  // the plan fills it again; until then nothing is handed out
        }
        if (starts) first_ = pools_;
        planWanted_ = hurry_ = true;
    }
    planner_.notify_all();
    return true;
}

std::vector<PagePool> PageStreamer::grown(size_t poolBytes) const {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (planning_) return {};
    }
    if (threads_.empty()) return {};
    std::vector<PagePool> to = pools_;
    size_t bytes = 0;
    for (const PagePool& p : to) bytes += p.bytes();
    // Layer by layer to the one that has the least of what it had.
    for (bool any = false;; any = true) {
        size_t least = to.size();
        const auto part = [&](size_t i) { return double(to[i].layers) / double(first_[i].layers); };
        for (size_t i = 0; i < to.size(); ++i)
            if (to[i].layers < first_[i].layers && bytes + to[i].bytes() / to[i].layers <= poolBytes && (least == to.size() || part(i) < part(least))) least = i;
        if (least == to.size()) return any ? to : std::vector<PagePool>();
        PagePool& p = to[least];
        bytes += p.bytes() / p.layers;
        ++p.layers;
        p.capacity = std::min(first_[least].capacity, p.tilesPerSide * p.tilesPerSide * p.layers);
    }
}

bool PageStreamer::grow(const std::vector<PagePool>& to) {
    if (threads_.empty() || to.size() != pools_.size()) return false;
    for (size_t i = 0; i < to.size(); ++i)
        if (to[i].layers < pools_[i].layers || to[i].layers > first_[i].layers || to[i].capacity < pools_[i].capacity || to[i].capacity > first_[i].capacity) return false;
    {
        std::unique_lock<std::mutex> lock(mutex_);
        ready_.wait(lock, [&] { return stop_ || !planning_; });
        for (size_t i = 0; i < pools_.size(); ++i) {
            stats_.capacity += to[i].capacity - pools_[i].capacity;
            pools_[i].layers = to[i].layers, pools_[i].capacity = to[i].capacity;
            slots_[i].page.resize(to[i].capacity, kNoKey);  // the next plan hands them out
        }
        planWanted_ = true;
    }
    planner_.notify_all();
    return true;
}

void PageStreamer::forget() {
    std::vector<TableChange> unused;
    {
        std::unique_lock<std::mutex> lock(mutex_);
        ready_.wait(lock, [&] { return stop_ || !planning_; });
        for (Slots& s : slots_) {
            for (uint64_t& page : s.page) {
                if (page == kNoKey) continue;
                slotOf_.erase(page);
                setEntry(page, kNone, unused);
                unused.clear();
                page = kNoKey;
                --stats_.loaded;
            }
            s.available.clear();  // as in shrink()
        }
        planWanted_ = hurry_ = true;
    }
    planner_.notify_all();
}

void PageStreamer::allTables(std::vector<TableChange>& changes) const {
    changes.clear();
    for (uint32_t t = 0; t < textures_.size(); ++t)
        for (uint32_t l = 0; l < textures_[t].info.levels; ++l)
            changes.push_back({t, l, 0, 0, textures_[t].info.widthPages >> l, textures_[t].info.widthPages >> l});
}

void PageStreamer::setEntry(uint64_t page, uint32_t slot, std::vector<TableChange>& changes) {
    const uint32_t texture = PageKey::texture(page), level = PageKey::level(page), x = PageKey::x(page), y = PageKey::y(page);
    VirtualTexture& t = textures_[texture];
    uint32_t entry = kNoPage;
    if (slot != kNone) {
        const uint32_t side = pools_[t.pool].tilesPerSide, in = slot % (side * side);
        entry = PageEntry::pack(in % side, in / side, slot / (side * side), level);
    } else if (level + 1 < t.info.levels) {
        entry = t.table[level + 1][size_t(y / 2) * (t.info.widthPages >> (level + 1)) + x / 2];
    }
    uint32_t finest = level;
    fill(t, level, x, y, entry, finest);
    for (uint32_t l = finest; l <= level; ++l) {
        const uint32_t k = level - l;
        changes.push_back({texture, l, x << k, y << k, 1u << k, 1u << k});
    }
}

// Sets an entry, and those of the finer pages under it that are not there themselves.
void PageStreamer::fill(VirtualTexture& t, uint32_t level, uint32_t x, uint32_t y, uint32_t entry, uint32_t& finest) {
    t.table[level][size_t(y) * (t.info.widthPages >> level) + x] = entry;
    finest = std::min(finest, level);
    if (!level) return;
    const uint32_t wide = t.info.widthPages >> (level - 1);
    for (uint32_t k = 0; k < 4; ++k) {
        const uint32_t cx = x * 2 + (k & 1), cy = y * 2 + (k >> 1), old = t.table[level - 1][size_t(cy) * wide + cx];
        if (old != kNoPage && PageEntry::unpack(old).level == level - 1) continue;  // is loaded itself
        fill(t, level - 1, cx, cy, entry, finest);
    }
}

std::vector<PagePlan::Dynamic> streamedMeshes(const DynamicFrame& f, const DynamicDraws& draws, Vec3 eye) {
    std::vector<PagePlan::Dynamic> out;
    for (uint32_t i = 0; i < f.world.size() + f.viewModel.size(); ++i) {
        const DynamicInstance& n = DynamicDraws::instance(f, i);
        const Aabb box = draws.bounds(f, n);
        if (!box.valid()) continue;
        const float d = i < f.world.size() ? distanceTo(box, eye) : 0;
        auto it = std::find_if(out.begin(), out.end(), [&](const PagePlan::Dynamic& o) { return o.mesh == n.mesh; });
        if (it == out.end()) out.push_back({n.mesh, d});
        else it->distance = std::min(it->distance, d);
    }
    return out;
}

PageStreamer::Stats PageStreamer::stats() const {
    std::lock_guard<std::mutex> lock(mutex_);
    Stats s = stats_;
    s.waiting = queue_.size() + busy_.size();
    s.atRest = settled_ && idle();
    return s;
}

}  // namespace rage
