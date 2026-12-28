#include "engine/render/preview/flash_meter.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "engine/render/preview/software_renderer.h"

namespace rage {

FlashMeter::Seen FlashMeter::look(const Image& image) {
    static const std::array<float, 256> linear = [] {
        std::array<float, 256> t;
        for (int i = 0; i < 256; ++i) t[size_t(i)] = i <= 10 ? float(i) / 255 / 12.92f : std::pow((float(i) / 255 + 0.055f) / 1.055f, 2.4f);
        return t;
    }();
    Seen out{std::vector<float>(size_t(kWide) * kHigh), std::vector<float>(size_t(kWide) * kHigh)};
    for (int cy = 0; cy < kHigh; ++cy)
        for (int cx = 0; cx < kWide; ++cx) {
            const uint32_t x0 = uint32_t(cx) * image.width / kWide, x1 = uint32_t(cx + 1) * image.width / kWide, y0 = uint32_t(cy) * image.height / kHigh, y1 = uint32_t(cy + 1) * image.height / kHigh;
            float r = 0, g = 0, b = 0;
            for (uint32_t y = y0; y < y1; ++y)
                for (uint32_t x = x0; x < x1; ++x) {
                    const uint8_t* p = &image.rgba[(size_t(y) * image.width + x) * 4];
                    r += linear[p[0]], g += linear[p[1]], b += linear[p[2]];
                }
            const float n = 1 / float((x1 - x0) * (y1 - y0));
            r *= n, g *= n, b *= n;
            const size_t at = size_t(cy) * kWide + size_t(cx);
            out.light[at] = 0.2126f * r + 0.7152f * g + 0.0722f * b;
            out.red[at] = r >= 0.8f * (r + g + b) ? std::max(0.0f, r - g - b) : 0;
        }
    return out;
}

const FlashMeter::Now& FlashMeter::add(const Image& image, double time, const Image* before) {
    const auto usable = [](const Image& i) { return i.width >= kWide && i.height >= kHigh && i.rgba.size() >= size_t(i.width) * i.height * 4; };
    if (!usable(image) || (before && !usable(*before))) return now_;
    const Seen seen = look(image);
    if (before) last_ = look(*before);
    else if (last_.light.empty()) last_ = seen;
    now_.light = std::accumulate(seen.light.begin(), seen.light.end(), 0.0f) / float(seen.light.size()), now_.share = 0;
    now_.flashes = follow(light_, seen.light, last_.light, kSwing, kDark, time), now_.red = follow(red_, seen.red, last_.red, kRedSwing, 1e9f, time);
    now_.faint = follow(faint_, seen.light, last_.light, kSwing / 2, kDark, time);
    last_ = seen;
    return now_;
}

float FlashMeter::follow(Kind& kind, const std::vector<float>& values, const std::vector<float>& before, float swing, float dark, double time) {
    std::array<int, size_t(kWide) * kHigh> up{}, down{};
    int rises = 0, falls = 0;
    for (size_t i = 0; i < values.size(); ++i) {
        Cell& c = kind.cells[i];
        const float v = c.value += values[i] - before[i], now = values[i];
        c.low = std::min(c.low, v), c.high = std::max(c.high, v);
        if (c.way != 1 && v >= c.low + swing && now - (v - c.low) < dark) c.way = 1, c.rose = time, c.high = v;
        else if (c.way != -1 && v <= c.high - swing && now < dark) c.way = -1, c.fell = time, c.low = v;
        rises += up[i] = time - c.rose <= kTogether, falls += down[i] = time - c.fell <= kTogether;
    }
    now_.share = std::max(now_.share, float(std::max(rises, falls)) / float(values.size()));
    size_t most = 0, at = 0;
    for (int y = 0; y + kSeenHigh <= kHigh; ++y)
        for (int x = 0; x + kSeenWide <= kWide; ++x, ++at) {
            int u = 0, d = 0;
            for (int j = 0; j < kSeenHigh; ++j)
                for (int k = 0; k < kSeenWide; ++k) u += up[size_t(y + j) * kWide + size_t(x + k)], d += down[size_t(y + j) * kWide + size_t(x + k)];
            Place& p = kind.places[at];
            const int way = u >= kEnough && u > d ? 1 : d >= kEnough && d > u ? -1 : 0;
            if (way && way != p.way) p.way = way, p.swings.push_back(time);
            while (!p.swings.empty() && time - p.swings.front() > 1) p.swings.pop_front();
            most = std::max(most, p.swings.size());
        }
    return float(most) / 2;
}

}  // namespace rage
