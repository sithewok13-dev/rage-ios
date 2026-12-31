#include "engine/render/preview/flicker_meter.h"

#include <algorithm>

#include "engine/render/preview/software_renderer.h"

namespace rage {

namespace {

int lightOf(const uint8_t* p) { return (p[0] * 54 + p[1] * 183 + p[2] * 19) >> 8; }

}  // namespace

void FlickerMeter::add(const Image& image) {
    const size_t n = size_t(image.width) * image.height;
    if (!n || image.rgba.size() < n * 4) return;
    if (!count_) width_ = image.width, height_ = image.height, pixels_.assign(n, {}), turns_.assign(n, 0);
    if (image.width != width_ || image.height != height_) return;
    for (size_t i = 0; i < n; ++i) {
        Pixel& p = pixels_[i];
        const int v = lightOf(&image.rgba[i * 4]);
        if (!count_) {
            p.low = p.high = uint8_t(v);
            continue;
        }
        p.low = uint8_t(std::min<int>(p.low, v)), p.high = uint8_t(std::max<int>(p.high, v));
        ++p.since;
        const int way = p.way != 1 && v >= p.low + kSwing ? 1 : p.way != -1 && v <= p.high - kSwing ? -1 : 0;
        if (!way) continue;
        if (p.way && p.since <= kSoon && turns_[i] < 65535) ++turns_[i];
        p.way = int8_t(way), p.since = 0, p.low = p.high = uint8_t(v);
    }
    ++count_;
}

std::vector<FlickerMeter::Spot> FlickerMeter::spots(int least) const {
    std::vector<Spot> out;
    for (uint32_t y = 0; y < height_; y += kCell)
        for (uint32_t x = 0; x < width_; x += kCell) {
            const uint32_t x1 = std::min(x + kCell, width_), y1 = std::min(y + kCell, height_);
            size_t some = 0, sum = 0;
            for (uint32_t j = y; j < y1; ++j)
                for (uint32_t i = x; i < x1; ++i)
                    if (const int t = turns_[size_t(j) * width_ + i]; t >= least) ++some, sum += size_t(t);
            const float all = float((x1 - x) * (y1 - y));
            if (some && float(some) >= all * 0.1f) out.push_back({(x + x1) / 2, (y + y1) / 2, float(some) / all, float(sum) / float(some)});
        }
    std::stable_sort(out.begin(), out.end(), [](const Spot& a, const Spot& b) { return a.share * a.often > b.share * b.often; });
    return out;
}

float FlickerMeter::share(int least) const {
    if (turns_.empty()) return 0;
    return float(std::count_if(turns_.begin(), turns_.end(), [&](uint16_t t) { return t >= least; })) / float(turns_.size());
}

Image FlickerMeter::map(const Image& below) const {
    Image out = below;
    if (below.width != width_ || below.height != height_) return out;
    for (size_t i = 0; i < turns_.size(); ++i) {
        const int grey = lightOf(&below.rgba[i * 4]) / 2, red = std::min(255, turns_[i] * 40);
        out.rgba[i * 4] = uint8_t(std::max(grey, red)), out.rgba[i * 4 + 1] = out.rgba[i * 4 + 2] = uint8_t(red ? 0 : grey);
    }
    return out;
}

}  // namespace rage
