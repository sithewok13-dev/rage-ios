#include "engine/render/horizon.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <thread>

namespace rage {
namespace {

constexpr int kMostCells = 1024;  // along a side
constexpr int kSamples = 4;       // along the side of a cell
constexpr float kPi2 = 6.2831853f;
constexpr float kStep = 1.06f;     // from one distance to the next
constexpr float kMargin = 0.003f;  // of the slope: farther away the ground is drawn that much less exactly
constexpr int kStrip = 32;         // rows of cells that are worked on at once

}  // namespace

void Horizon::build(const Scene& s, const DrawList& list, unsigned threads) {
    *this = Horizon();
    std::vector<const DrawItem*> items;
    Aabb all;
    for (const DrawItem& d : list.items()) {
        const Material& m = s.materials[d.material];
        if (m.alphaMode != AlphaMode::Opaque || m.sky || m.water > 0 || d.nearDistance > 0 || !d.bounds.valid()) continue;
        const Vec3 size = d.bounds.max - d.bounds.min;
        if (!std::isfinite(lengthSq(size))) continue;
        items.push_back(&d), all.add(d.bounds.min), all.add(d.bounds.max);
    }
    if (items.empty()) return;
    const Vec3 size = all.max - all.min;
    Level l;
    l.cell = std::max(4 * s.unitsPerMeter, std::max(size.x, size.y) / float(kMostCells - 2));
    l.wide = int(size.x / l.cell) + 2, l.high = int(size.y / l.cell) + 2;
    x0_ = all.min.x, y0_ = all.min.y;

    // What is lowest at each sample: ground, if it faces up. Else there is a hole in the ground, with something in the air
    // above it or nothing at all. The makers cut away much of the ground under rocks and overhangs, but left no view into
    // nothing: where there is an underside all over a hole, up to the ground around it, nobody can look into that.
    enum : uint8_t { kNothing, kGround, kUnderside };
    enum : uint8_t { kWhole, kClosed, kOpen };  // cells: all ground; with a hole nobody can look into; with one where that is not certain
    const size_t cells = size_t(l.wide) * size_t(l.high), columns = size_t(l.wide) * kSamples;
    l.lowest.resize(cells), l.highest.resize(cells);
    std::vector<uint8_t> kind(cells);
    const float step = l.cell / kSamples;
    std::atomic<int> nextStrip{0};
    const auto work = [&] {
        // With one more row of samples before and after.
        constexpr int kRows = kStrip * kSamples + 2;
        std::vector<float> height(columns * kRows);
        std::vector<uint8_t> is(height.size());
        for (int strip; (strip = nextStrip++) * kStrip < l.high;) {
            std::fill(height.begin(), height.end(), 1e9f), std::fill(is.begin(), is.end(), uint8_t(kNothing));
            const float y0 = y0_ + (float(strip * kStrip * kSamples) - 0.5f) * step;  // of the first row
            for (const DrawItem* d : items) {
                if (d->bounds.max.y < y0 || d->bounds.min.y > y0 + step * kRows) continue;
                const Mesh& mesh = s.meshes[d->mesh];
                const Mat4& m = s.instances[d->instance].transform;
                for (uint32_t k = 0; k + 2 < d->indexCount; k += 3) {
                    const uint32_t* n = &mesh.indices[d->firstIndex + k];
                    const Vec3 a = transformPoint(m, mesh.vertices[n[0]].position), b = transformPoint(m, mesh.vertices[n[1]].position) - a, c = transformPoint(m, mesh.vertices[n[2]].position) - a;
                    const float area = b.x * c.y - b.y * c.x;
                    if (!(std::fabs(area) > 1e-6f) || !std::isfinite(area + a.z + b.z + c.z)) continue;
                    const uint8_t side = (area > 0) != d->mirrored ? kGround : kUnderside;
                    const auto from = [&](float v, float least) { return int(std::ceil(std::max((v - least) / step, 0.0f))); };
                    const auto to = [&](float v, float least, int count) { return int(std::floor(std::min((v - least) / step, float(count - 1)))); };
                    const float x0 = x0_ + 0.5f * step;
                    const int i0 = from(a.x + std::min({0.0f, b.x, c.x}), x0), i1 = to(a.x + std::max({0.0f, b.x, c.x}), x0, int(columns));
                    const int j1 = to(a.y + std::max({0.0f, b.y, c.y}), y0, kRows);
                    for (int j = from(a.y + std::min({0.0f, b.y, c.y}), y0); j <= j1; ++j)
                        for (int i = i0; i <= i1; ++i) {
                            const float x = x0 + float(i) * step - a.x, y = y0 + float(j) * step - a.y;
                            const float v = (b.x * y - b.y * x) / area, u = (x * c.y - y * c.x) / area;
                            if (u < -1e-4f || v < -1e-4f || u + v > 1.0001f) continue;
                            const float z = a.z + b.z * u + c.z * v;
                            const size_t at = size_t(j) * columns + size_t(i);
                            if (z < height[at]) height[at] = z, is[at] = side;
                        }
                }
            }
            for (int r = strip * kStrip; r < std::min(l.high, (strip + 1) * kStrip); ++r)
                for (int x = 0; x < l.wide; ++x) {
                    float low = 1e9f, high = kUnknown;
                    uint8_t k = kWhole;
                    for (int j = 0; j < kSamples; ++j)
                        for (int i = 0; i < kSamples; ++i) {
                            const size_t row = size_t((r - strip * kStrip) * kSamples + j + 1), column = size_t(x * kSamples + i), at = row * columns + column;
                            if (is[at] == kGround) {
                                low = std::min(low, height[at]), high = std::max(high, height[at]);
                                continue;
                            }
                            k = std::max(k, uint8_t(is[at] == kNothing || column == 0 || column + 1 == columns ? kOpen : kClosed));
                            if (k == kOpen) continue;
                            for (const size_t beside : {at - 1, at + 1, at - columns, at + columns})
                                if (is[beside] == kNothing) k = kOpen;
                        }
                    const size_t c = size_t(r) * size_t(l.wide) + size_t(x);
                    l.lowest[c] = low, l.highest[c] = high, kind[c] = k;
                }
        }
    };
    std::vector<std::thread> pool;
    for (unsigned k = 1; k < threads; ++k) pool.emplace_back(work);
    work();
    for (std::thread& t : pool) t.join();

    // Holes that go over several cells. Closed all around, no line of sight gets below the lowest of the ground there.
    std::vector<uint32_t> hole;
    for (size_t c = 0; c < cells; ++c) {
        if (kind[c] == kWhole || l.lowest[c] == kUnknown) continue;  // or seen already
        hole.assign(1, uint32_t(c));
        bool open = false;
        float low = 1e9f;
        constexpr uint8_t kSeen = 0x80;
        kind[c] |= kSeen;
        for (size_t i = 0; i < hole.size(); ++i) {
            const int x = int(hole[i] % uint32_t(l.wide)), y = int(hole[i] / uint32_t(l.wide));
            open = open || (kind[hole[i]] & 0x7f) == kOpen;
            for (int j = std::max(0, y - 1); j <= std::min(l.high - 1, y + 1); ++j)
                for (int k = std::max(0, x - 1); k <= std::min(l.wide - 1, x + 1); ++k) {
                    const size_t n = size_t(j) * size_t(l.wide) + size_t(k);
                    if (l.lowest[n] > kUnknown) low = std::min(low, l.lowest[n]);
                    if (kind[n] != kWhole && !(kind[n] & kSeen)) kind[n] |= kSeen, hole.push_back(uint32_t(n));
                }
        }
        for (uint32_t n : hole) l.lowest[n] = open || low == 1e9f ? kUnknown : low, kind[n] = kWhole;
    }

    levels_.push_back(std::move(l));
    while (levels_.back().wide > 2 || levels_.back().high > 2) {
        const Level& f = levels_.back();
        Level n;
        n.cell = f.cell * 2, n.wide = (f.wide + 1) / 2, n.high = (f.high + 1) / 2;
        n.lowest.resize(size_t(n.wide) * size_t(n.high)), n.highest.resize(n.lowest.size());
        for (int y = 0; y < n.high; ++y)
            for (int x = 0; x < n.wide; ++x) {
                float z = 1e9f, top = kUnknown;
                for (int j = 0; j < 2; ++j)
                    for (int i = 0; i < 2; ++i) {
                        const bool there = x * 2 + i < f.wide && y * 2 + j < f.high;
                        const size_t k = size_t(y * 2 + j) * size_t(f.wide) + size_t(x * 2 + i);
                        z = std::min(z, there ? f.lowest[k] : kUnknown), top = std::max(top, there ? f.highest[k] : kUnknown);
                    }
                n.lowest[size_t(y) * size_t(n.wide) + size_t(x)] = z, n.highest[size_t(y) * size_t(n.wide) + size_t(x)] = top;
            }
        levels_.push_back(std::move(n));
    }
    const float far = length(size);
    size_t fine = 0, broad = 0;
    for (float d = levels_[0].cell; d < far; d *= kStep) {
        const float width = d * kPi2 / kSectors;
        while (fine + 1 < levels_.size() && levels_[fine].cell < width * 1.01f) ++fine;
        // Holes must not be missed between one distance and the next.
        while (broad + 1 < levels_.size() && levels_[broad].cell < std::max(width, d * (kStep - 1)) * 1.01f) ++broad;
        distances_.push_back(d), fits_.push_back({uint8_t(fine), uint8_t(broad)});
    }
}

size_t Horizon::cellAt(float x, float y) const {
    if (levels_.empty()) return SIZE_MAX;
    const Level& l = levels_[0];
    const float i = std::floor((x - x0_) / l.cell), j = std::floor((y - y0_) / l.cell);
    return i >= 0 && j >= 0 && i < float(l.wide) && j < float(l.high) ? size_t(j) * size_t(l.wide) + size_t(i) : SIZE_MAX;
}

float Horizon::height(float x, float y) const {
    const size_t c = cellAt(x, y);
    return c == SIZE_MAX ? kUnknown : levels_[0].lowest[c];
}

size_t Horizon::bytes() const {
    size_t n = lines_.capacity() * sizeof(Lines);
    for (const Level& l : levels_) n += (l.lowest.capacity() + l.highest.capacity()) * sizeof(float);
    return n;
}

// In all of a square as wide as a cell.
Horizon::Range Horizon::around(const Level& l, float x, float y) const {
    // Four cells, and none outside.
    const float i = std::floor((x - x0_) / l.cell - 0.5f), j = std::floor((y - y0_) / l.cell - 0.5f);
    Range r{1e9f, kUnknown};
    for (int k = 0; k < 4; ++k) {
        const float a = i + float(k & 1), b = j + float(k >> 1);
        if (!(a >= 0 && b >= 0 && a < float(l.wide) && b < float(l.high))) {
            r.lowest = kUnknown;
            continue;
        }
        const size_t n = size_t(int(b)) * size_t(l.wide) + size_t(int(a));
        r.lowest = std::min(r.lowest, l.lowest[n]), r.highest = std::max(r.highest, l.highest[n]);
    }
    return r;
}

void Horizon::look(Vec3 eye) {
    eye_ = eye;
    const size_t c = cellAt(eye.x, eye.y);
    // From under the ground one sees the back of it, which is not drawn: it hides nothing.
    above_ = !distances_.empty() && std::isfinite(eye.x + eye.y + eye.z) && (c == SIZE_MAX || eye.z > levels_[0].lowest[c]);
    if (!above_) return;
    lines_.resize(size_t(kSectors) * distances_.size());
    known_.assign(kSectors, Known());
}

Horizon::Lines Horizon::lines(int s, size_t at) const {
    Lines* const out = &lines_[size_t(s) * distances_.size()];
    Known& k = known_[size_t(s)];
    if (at < k.count) return out[at];
    if (!k.count) {
        const float angle = (float(s) + 0.5f) * kPi2 / kSectors;
        k.x = std::cos(angle), k.y = std::sin(angle);
    }
    Lines best = k.count ? out[k.count - 1] : Lines{-1e9f, -1e9f};
    for (; k.count <= at; ++k.count) {
        const float d = distances_[k.count], x = eye_.x + k.x * d, y = eye_.y + k.y * d;
        const auto [fine, broad] = fits_[k.count];
        const Range z = around(levels_[fine], x, y), all = broad == fine ? z : around(levels_[broad], x, y);
        if (all.lowest == kUnknown || k.hole) {
            // All the ground beside the hole, and the first behind it.
            if (all.highest > kUnknown) {
                const float up = all.highest - eye_.z, slope = up / (up > 0 ? d / kStep : d * kStep) + kMargin;
                if (slope > best.steepest) best.open = std::max(best.open, slope);
            }
            k.hole = all.lowest == kUnknown;
        }
        if (z.lowest > kUnknown) best.steepest = std::max(best.steepest, (z.lowest - eye_.z) / d - kMargin);
        out[k.count] = best;
    }
    return best;
}

bool Horizon::hidden(const Aabb& b) const {
    if (!above_ || !b.valid()) return false;
    const float nx = std::max({b.min.x - eye_.x, 0.0f, eye_.x - b.max.x}), ny = std::max({b.min.y - eye_.y, 0.0f, eye_.y - b.max.y});
    const float nearest = std::hypot(nx, ny);
    if (!(nearest > distances_[0])) return false;
    const size_t i = size_t(std::upper_bound(distances_.begin(), distances_.end(), nearest) - distances_.begin()) - 1;
    // The steepest line to any of it, and the one that goes down most.
    const float fx = std::max(std::fabs(b.min.x - eye_.x), std::fabs(b.max.x - eye_.x)), fy = std::max(std::fabs(b.min.y - eye_.y), std::fabs(b.max.y - eye_.y));
    const float farthest = std::hypot(fx, fy), up = b.max.z - eye_.z, down = b.min.z - eye_.z;
    const float slope = up / (up > 0 ? nearest : farthest), lowest = down / (down > 0 ? farthest : nearest);
    // Around the middle, which is less than half a turn away on both sides.
    const float middle = std::atan2((b.min.y + b.max.y) * 0.5f - eye_.y, (b.min.x + b.max.x) * 0.5f - eye_.x);
    float left = 0, right = 0;
    for (int k = 0; k < 4; ++k) {
        float a = std::atan2((k & 2 ? b.max.y : b.min.y) - eye_.y, (k & 1 ? b.max.x : b.min.x) - eye_.x) - middle;
        a -= kPi2 * std::round(a / kPi2);
        left = std::min(left, a), right = std::max(right, a);
    }
    const int from = int(std::floor((middle + left) * kSectors / kPi2)), to = int(std::floor((middle + right) * kSectors / kPi2));
    for (int s = from; s <= to; ++s)
        if (const Lines l = lines(((s % kSectors) + kSectors) % kSectors, i); !(l.steepest > slope && l.open < lowest)) return false;
    return true;
}

}  // namespace rage
