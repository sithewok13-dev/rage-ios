#include "engine/render/page_streamer.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

#include "engine/render/run_log.h"

namespace rage {
namespace {

constexpr size_t kMaxFinished = 48;       // decoded pages waiting for take()
constexpr float kLoadedLoad = 2;          // how much more pages count that are there already: one level
constexpr float kOutOfView = 0.25f;       // how much less pages behind the viewer count: two levels
constexpr float kWiderView = 1.5f;        // but what is just outside the picture counts in full
constexpr float kMostNeed = 3;            // at level 0; where even that is coarse, more is not gained
constexpr float kHiddenDensity = 0.5f;    // texels per metre. Levels give surfaces nobody should see 1 or 2 texels
constexpr float kHiddenNeed = 1.01f;
constexpr float kSeenNeed = 64;           // for a page reported by addFeedback
constexpr uint32_t kRemember = 10;        // reports for which a page stays important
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
    std::vector<VirtualTextureInfo> infos;
    for (const auto& t : s.virtualTextures) infos.push_back(t->info());
    std::unordered_map<uint32_t, Touched> touched;
    std::vector<std::pair<uint32_t, Touched>> pages;
    for (uint32_t mi = 0; mi < s.meshes.size(); ++mi) {
        const Mesh& m = s.meshes[mi];
        for (const Submesh& u : m.submeshes) {
            const Material& mat = s.materials[u.material];
            if (mat.virtualTexture == kNone || u.nearDistance > 0) continue;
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
            std::vector<Raw>& list = raw[mat.virtualTexture];
            for (Raw& r : joined) {
                for (uint32_t i : instances[mi]) {
                    const Mat4& to = s.instances[i].transform;
                    list.push_back({r.code, kNone, {transformAabb(to, r.use.bounds), r.use.density / scaleOf(to), 0, r.use.mask}});
                }
                if (instances[mi].empty()) r.mesh = mi, list.push_back(r);
            }
        }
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
    stats_.pagesInUse = pages;
    stats_.bookkeepingBytes += plan_.bytes();
    if (pages)
        for (unsigned i = 0; i < std::max(1u, threads); ++i) threads_.emplace_back([this] { work(); });
}

PageStreamer::~PageStreamer() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    ready_.notify_all();
    for (std::thread& t : threads_) t.join();
}

void PageStreamer::setView(const View& v, const std::vector<PagePlan::Dynamic>& dynamic) {
    if (threads_.empty()) return;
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
    planned_ = v, plannedDynamic_ = dynamic, haveView_ = true;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        view_ = v, dynamic_ = dynamic;
        planWanted_ = true;
    }
    wake_.notify_one();
}

void PageStreamer::addFeedback(const std::vector<Seen>& pages) {
    if (threads_.empty()) return;
    bool missing = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        ++report_;
        for (const Seen& s : pages) {
            if (s.texture >= textures_.size() || s.level >= textures_[s.texture].info.levels) continue;
            const uint32_t wide = textures_[s.texture].info.widthPages >> s.level;
            if (s.x >= wide || s.y >= wide) continue;
            Page& p = pages_[PageKey::pack(s.texture, s.level, s.x, s.y)];
            p.seen = report_;
            missing |= p.slot == kNone && !p.failed && !p.urgent;
        }
        planWanted_ |= missing;
    }
    if (missing) wake_.notify_one();
}

// Chooses the pages to have and the order to read them in.
void PageStreamer::plan(std::unique_lock<std::mutex>& lock) {
    planWanted_ = false, planning_ = true;
    const View view = view_;
    const std::vector<PagePlan::Dynamic> dynamic = dynamic_;
    std::vector<uint64_t> seen, failed;
    std::unordered_set<uint64_t> loaded;
    for (auto it = pages_.begin(); it != pages_.end();) {
        const Page& p = it->second;
        const bool recent = p.seen && report_ - p.seen < kRemember;
        if (p.failed) failed.push_back(it->first);  // when on screen, its parent stands in for it
        if (recent) seen.push_back(it->first);
        if (p.slot != kNone) loaded.insert(it->first);
        // Forget what nothing refers to any more.
        if (p.slot == kNone && !p.busy && !p.failed && !recent) it = pages_.erase(it);
        else ++it;
    }
    lock.unlock();

    Mat4 wide = view.viewProjection;
    for (int c = 0; c < 4; ++c) wide.at(0, c) /= kWiderView, wide.at(1, c) /= kWiderView;
    const Frustum frustum = Frustum::fromViewProjection(wide);
    std::vector<PagePlan::Page> all;
    plan_.evaluate(view.eye, &frustum, view.pixelsPerRadian, dynamic, all);
    // Without this, pages of about equal value would replace each other at every step. What the viewer is
    // close to and looks at still comes before anything that is merely there.
    constexpr float most = 0.99f * kMostNeed;
    for (PagePlan::Page& p : all)
        if (p.load < most && loaded.count(p.key)) p.load = std::min(most, p.load * kLoadedLoad);
    // Pages on screen, and through them their parents, come before all others.
    const size_t planned = all.size();
    std::unordered_set<uint64_t> onScreen;
    for (uint64_t key : seen)
        for (;;) {
            if (!onScreen.insert(key).second) break;
            const float n = kSeenNeed * float(1u << PageKey::level(key));
            all.push_back({key, n, n});
            if (PageKey::level(key) + 1 >= textures_[PageKey::texture(key)].info.levels) break;
            key = PageKey::parent(key);
        }
    if (!onScreen.empty())
        all.erase(std::remove_if(all.begin(), all.begin() + std::ptrdiff_t(planned),
                                 [&](const PagePlan::Page& p) { return onScreen.count(p.key) != 0; }),
                  all.begin() + std::ptrdiff_t(planned));
    if (!failed.empty()) {
        const std::unordered_set<uint64_t> skip(failed.begin(), failed.end());
        all.erase(std::remove_if(all.begin(), all.end(), [&](const PagePlan::Page& p) { return skip.count(p.key) != 0; }), all.end());
    }
    std::vector<std::vector<PagePlan::Page>> chosen(pools_.size());
    for (const PagePlan::Page& p : all) chosen[textures_[PageKey::texture(p.key)].pool].push_back(p);
    all.clear();
    float sharpness = 1;
    auto more = [](const PagePlan::Page& a, const PagePlan::Page& b) { return a.load != b.load ? a.load > b.load : a.key > b.key; };
    for (size_t p = 0; p < chosen.size(); ++p) {
        std::vector<PagePlan::Page>& c = chosen[p];
        const size_t room = pools_[p].capacity;
        if (c.size() > room) {
            std::nth_element(c.begin(), c.begin() + std::ptrdiff_t(room), c.end(), more);
            sharpness = std::max(sharpness, c[room].load);
            c.resize(room);
        }
        all.insert(all.end(), c.begin(), c.end());
    }
    std::sort(all.begin(), all.end(), [&](const auto& a, const auto& b) { return more(b, a); });

    lock.lock();
    for (auto& p : pages_) p.second.wanted = p.second.urgent = false;
    queue_.clear();
    for (const PagePlan::Page& p : all) {
        Page& state = pages_[p.key];
        state.wanted = true, state.urgent = onScreen.count(p.key) != 0;
        if (state.slot == kNone && !state.busy && !state.failed) queue_.push_back(p.key);
    }
    for (Slots& s : slots_) {
        // Free slots go first, then pages nobody wants, finest first so that no page outlives its parent.
        std::vector<uint32_t> old;
        s.available.clear();
        for (uint32_t i = 0; i < s.page.size(); ++i) {
            if (s.page[i] == kNoKey) s.available.push_back(i);
            else if (!pages_[s.page[i]].wanted) old.push_back(i);
        }
        std::sort(old.begin(), old.end(), [&](uint32_t a, uint32_t b) { return PageKey::level(s.page[a]) > PageKey::level(s.page[b]); });
        s.available.insert(s.available.begin(), old.begin(), old.end());
    }
    stats_.wanted = all.size();
    stats_.sharpness = sharpness;
    planning_ = false;
    wake_.notify_all();
    ready_.notify_all();
}

void PageStreamer::work() {
    runlog::guardThread();
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        wake_.wait(lock, [&] {
            return stop_ || (planWanted_ && !planning_) || (!planning_ && !queue_.empty() && finished_.size() + busy_ < kMaxFinished);
        });
        if (stop_) return;
        if (planWanted_ && !planning_) {
            plan(lock);
            continue;
        }
        const uint64_t page = queue_.back();
        queue_.pop_back();
        pages_[page].busy = true;
        ++busy_;
        lock.unlock();

        const VirtualTexture& t = textures_[PageKey::texture(page)];
        const VirtualTextureInfo& v = t.info;
        Texture tile, shine;
        bool ok = false;
        try {
            ok = v.shines ? t.source->readPage(PageKey::level(page), PageKey::x(page), PageKey::y(page), tile, shine)
                          : t.source->readPage(PageKey::level(page), PageKey::x(page), PageKey::y(page), tile);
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
        --busy_;
        ++stats_.read;
        Page& state = pages_[page];
        state.busy = false;
        if (ok) finished_.push_back({page, std::move(tile), std::move(shine)});
        else state.failed = true, ++stats_.failed;
        ready_.notify_all();
    }
}

bool PageStreamer::wait() {
    std::unique_lock<std::mutex> lock(mutex_);
    ready_.wait(lock, [&] { return stop_ || !finished_.empty() || idle(); });
    return !finished_.empty();
}

void PageStreamer::take(size_t most, std::vector<Upload>& uploads, std::vector<TableChange>& changes) {
    uploads.clear(), changes.clear();
    bool room = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        while (uploads.size() < most && !finished_.empty()) {
            Finished f = std::move(finished_.front());
            finished_.pop_front();
            room = true;
            Page& state = pages_[f.page];
            if (!state.wanted || state.slot != kNone) continue;
            const uint32_t p = textures_[PageKey::texture(f.page)].pool;
            Slots& s = slots_[p];
            if (s.available.empty()) continue;
            const uint32_t slot = s.available.back();
            s.available.pop_back();
            if (s.page[slot] != kNoKey) {
                pages_[s.page[slot]].slot = kNone;
                setEntry(s.page[slot], kNone, changes);
                --stats_.loaded;
            }
            s.page[slot] = f.page, state.slot = slot;
            ++stats_.loaded;
            setEntry(f.page, slot, changes);
            const uint32_t side = pools_[p].tilesPerSide, in = slot % (side * side);
            uploads.push_back({p, slot / (side * side), in % side, in / side, std::move(f.tile), std::move(f.shine)});
        }
    }
    // Also when all of them were of no use any more: the readers wait for room.
    if (room) wake_.notify_all();
    if (uploads.empty()) return;
    // Many or large pieces: everything once is simpler.
    size_t entries = 0, all = 0;
    for (const TableChange& c : changes) entries += size_t(c.width) * c.height;
    for (const VirtualTexture& t : textures_) all += t.table[0].size() * 4 / 3;
    if (entries > all / 2) allTables(changes);
}

bool PageStreamer::shrink(size_t poolBytes, bool keep) {
    size_t now = 0;
    for (const PagePool& p : pools_) now += p.bytes();
    if (threads_.empty() || poolBytes >= now) return false;
    std::vector<uint32_t> layers;
    bool any = false;
    for (const PagePool& p : pools_) {
        layers.push_back(std::max(1u, uint32_t(double(p.layers) * double(poolBytes) / double(now))));
        any |= layers.back() < p.layers;
    }
    if (!any) return false;
    std::vector<TableChange> unused;
    {
        std::unique_lock<std::mutex> lock(mutex_);
        ready_.wait(lock, [&] { return stop_ || !planning_; });  // it reads the capacity without the lock
        for (size_t i = 0; i < pools_.size(); ++i) {
            PagePool& p = pools_[i];
            Slots& s = slots_[i];
            const uint32_t capacity = std::min(p.capacity, p.tilesPerSide * p.tilesPerSide * layers[i]);
            for (uint32_t slot = keep ? capacity : 0; slot < p.capacity; ++slot) {
                if (s.page[slot] == kNoKey) continue;
                pages_[s.page[slot]].slot = kNone;
                setEntry(s.page[slot], kNone, unused);
                unused.clear();
                s.page[slot] = kNoKey;
                --stats_.loaded;
            }
            stats_.capacity -= p.capacity - capacity;
            p.layers = layers[i], p.capacity = capacity;
            s.page.resize(capacity);
            s.page.shrink_to_fit();
            s.available.clear();  // the plan fills it again; until then nothing is handed out
        }
        planWanted_ = true;
    }
    wake_.notify_all();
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
                pages_[page].slot = kNone;
                setEntry(page, kNone, unused);
                unused.clear();
                page = kNoKey;
                --stats_.loaded;
            }
            s.available.clear();  // as in shrink()
        }
        planWanted_ = true;
    }
    wake_.notify_all();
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
    s.waiting = queue_.size() + busy_ + finished_.size();
    return s;
}

}  // namespace rage
