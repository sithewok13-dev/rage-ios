#include "engine/render/cutout.h"

#include <algorithm>

namespace rage {
namespace {

constexpr uint8_t kCanBeSeen = 6;   // of 255, of a plant
constexpr int kFaint = 1;           // of 255, of smoke and light: many lie on each other
constexpr uint32_t kMargin = 2;     // pixels: neighbours are mixed in, more of them in the smaller copies
constexpr size_t kMostKnown = 4096;

struct Piece {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    int area() const { return (x1 - x0) * (y1 - y0); }
};

// `seen(x, y)` for each of w * h pixels; `grid` squares each way.
template <class Seen>
std::vector<Vec4> cut(Seen seen, uint32_t w, uint32_t h, int grid, size_t most, float least) {
    std::vector<uint8_t> used(size_t(grid) * size_t(grid));
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            if (!seen(x, y)) continue;
            const auto cell = [grid](uint32_t at, uint32_t size) { return int(uint64_t(std::min(at, size - 1)) * uint32_t(grid) / size); };
            for (int j = cell(y > kMargin ? y - kMargin : 0, h); j <= cell(y + kMargin, h); ++j)
                for (int i = cell(x > kMargin ? x - kMargin : 0, w); i <= cell(x + kMargin, w); ++i) used[size_t(j * grid + i)] = 1;
        }
    const auto tight = [&](Piece p) {
        Piece r{grid, grid, 0, 0};
        for (int y = p.y0; y < p.y1; ++y)
            for (int x = p.x0; x < p.x1; ++x)
                if (used[size_t(y * grid + x)]) r = {std::min(r.x0, x), std::min(r.y0, y), std::max(r.x1, x + 1), std::max(r.y1, y + 1)};
        return r.x1 > r.x0 ? r : Piece{};
    };
    std::vector<Piece> pieces{tight({0, 0, grid, grid})};
    if (!pieces[0].area()) return {};
    while (pieces.size() < most) {
        int saved = 0;
        size_t which = 0;
        Piece first, second;
        for (size_t i = 0; i < pieces.size(); ++i) {
            const Piece p = pieces[i];
            const auto look = [&](Piece a, Piece b) {
                a = tight(a), b = tight(b);
                if (const int s = p.area() - a.area() - b.area(); s > saved) saved = s, which = i, first = a, second = b;
            };
            for (int y = p.y0 + 1; y < p.y1; ++y) look({p.x0, p.y0, p.x1, y}, {p.x0, y, p.x1, p.y1});
            for (int x = p.x0 + 1; x < p.x1; ++x) look({p.x0, p.y0, x, p.y1}, {x, p.y0, p.x1, p.y1});
        }
        if (saved == 0 || float(saved) < least * float(grid * grid)) break;
        pieces[which] = first, pieces.push_back(second);
    }
    std::vector<Vec4> out;
    const float k = 1 / float(grid);
    for (const Piece& p : pieces) out.push_back({float(p.x0) * k, float(p.y0) * k, float(p.x1 - p.x0) * k, float(p.y1 - p.y0) * k});
    return out;
}

}  // namespace

std::vector<Vec4> cutout(const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h, size_t most, float least) {
    if (!w || !h || most == 0 || rgba.size() / 4 / w < h) return {{0, 0, 1, 1}};
    return cut([&](uint32_t x, uint32_t y) { return rgba[(size_t(y) * w + x) * 4 + 3] >= kCanBeSeen; }, w, h, 32, most, least);
}

PictureUse::PictureUse(const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h, bool adds) {
    if (!w || !h || rgba.size() / 4 / w < h) return;
    w_ = w, h_ = h;
    seen_.resize(size_t(w) * h);
    for (size_t i = 0; i < seen_.size(); ++i) {
        const uint8_t* p = &rgba[i * 4];
        seen_[i] = adds ? std::max({p[0], p[1], p[2]}) * p[3] >= kFaint * 255 : p[3] >= kFaint;
    }
}

const std::vector<Vec4>* PictureUse::pieces(Vec2 a, Vec2 b) const {
    const float x0 = std::min(a.x, b.x), x1 = std::max(a.x, b.x), y0 = std::min(a.y, b.y), y1 = std::max(a.y, b.y);
    constexpr float kOver = 1e-4f;
    if (!w_ || !(x0 >= -kOver && x1 <= 1 + kOver && y0 >= -kOver && y1 <= 1 + kOver)) return nullptr;
    const auto pixel = [](float at, uint32_t size) { return uint32_t(clampf(at, 0, 1) * float(size) + 0.5f); };
    const std::array<uint32_t, 4> key{pixel(x0, w_), pixel(y0, h_), pixel(x1, w_), pixel(y1, h_)};
    if (key[2] < key[0] + 4 || key[3] < key[1] + 4) return nullptr;
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = known_.find(key);
    if (it == known_.end()) {
        if (known_.size() >= kMostKnown) return nullptr;
        std::vector<Vec4> made = cut([&](uint32_t x, uint32_t y) { return bool(seen_[size_t(key[1] + y) * w_ + key[0] + x]); }, key[2] - key[0], key[3] - key[1], 16, 4, 0.04f);
        for (Vec4& r : made) r = {x0 + r.x * (x1 - x0), y0 + r.y * (y1 - y0), r.z * (x1 - x0), r.w * (y1 - y0)};
        it = known_.emplace(key, std::move(made)).first;
    }
    return &it->second;
}

}  // namespace rage
