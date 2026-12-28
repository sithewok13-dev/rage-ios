#include "engine/formats/cutout.h"

#include <algorithm>
#include <array>

namespace rage {
namespace {

constexpr int kGrid = 32;           // squares each way
constexpr uint8_t kCanBeSeen = 6;   // of 255
constexpr uint32_t kMargin = 2;     // pixels: neighbours are mixed in, more of them in the smaller copies

struct Piece {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    int area() const { return (x1 - x0) * (y1 - y0); }
};

}  // namespace

std::vector<Vec4> cutout(const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h, size_t most, float least) {
    if (!w || !h || most == 0 || rgba.size() / 4 / w < h) return {{0, 0, 1, 1}};
    std::array<std::array<bool, kGrid>, kGrid> used{};
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            if (rgba[(size_t(y) * w + x) * 4 + 3] < kCanBeSeen) continue;
            const auto cell = [](uint32_t at, uint32_t size) { return int(uint64_t(std::min(at, size - 1)) * kGrid / size); };
            for (int j = cell(y > kMargin ? y - kMargin : 0, h); j <= cell(y + kMargin, h); ++j)
                for (int i = cell(x > kMargin ? x - kMargin : 0, w); i <= cell(x + kMargin, w); ++i) used[size_t(j)][size_t(i)] = true;
        }
    const auto tight = [&](Piece p) {
        Piece r{kGrid, kGrid, 0, 0};
        for (int y = p.y0; y < p.y1; ++y)
            for (int x = p.x0; x < p.x1; ++x)
                if (used[size_t(y)][size_t(x)]) r = {std::min(r.x0, x), std::min(r.y0, y), std::max(r.x1, x + 1), std::max(r.y1, y + 1)};
        return r.x1 > r.x0 ? r : Piece{};
    };
    std::vector<Piece> pieces{tight({0, 0, kGrid, kGrid})};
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
        if (float(saved) < least * kGrid * kGrid || saved == 0) break;
        pieces[which] = first, pieces.push_back(second);
    }
    std::vector<Vec4> out;
    constexpr float k = 1.0f / kGrid;
    for (const Piece& p : pieces) out.push_back({float(p.x0) * k, float(p.y0) * k, float(p.x1 - p.x0) * k, float(p.y1 - p.y0) * k});
    return out;
}

}  // namespace rage
