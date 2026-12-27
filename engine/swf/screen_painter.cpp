#include "engine/swf/screen_painter.h"

#include <algorithm>
#include <cmath>

namespace rage {
namespace {

constexpr int kLines = 4;       // sample rows in a pixel; across it is exact
constexpr float kFull = 4096;   // a pixel that is wholly inside

// Colours are worked on as two pairs of 16 bits in one number: red and blue, green and alpha.
struct Pixel { uint32_t rb, ga; };
constexpr uint32_t kPair = 0x00ff00ff;
Pixel mix(Pixel a, Pixel b, uint32_t t) {  // t: 0..256
    return {((a.rb * (256 - t) + b.rb * t) >> 8) & kPair, ((a.ga * (256 - t) + b.ga * t) >> 8) & kPair};
}

// The part of a picture that belongs to a run.
struct Source {
    const uint8_t* data;  // of its first pixel: four bytes each, or one of a letter
    size_t stride;        // in bytes
    int w, h;
    bool letters, repeats;

    Pixel at(int x, int y) const {
        const uint8_t* p = data + size_t(y) * stride + size_t(x) * (letters ? 1 : 4);
        if (letters) return {kPair, uint32_t(255) | uint32_t(*p) << 16};
        return {uint32_t(p[0]) | uint32_t(p[2]) << 16, uint32_t(p[1]) | uint32_t(p[3]) << 16};
    }
    int within(int v, int n) const { return repeats ? ((v % n) + n) % n : std::clamp(v, 0, n - 1); }
    // In 65536ths of a pixel, from its middle.
    Pixel smooth(int64_t u, int64_t v) const {
        const int64_t x = u >> 16, y = v >> 16;
        const uint32_t fx = uint32_t(u >> 8 & 0xff), fy = uint32_t(v >> 8 & 0xff);
        if (x >= 0 && y >= 0 && x + 1 < w && y + 1 < h) {
            const int a = int(x), b = int(y);
            return mix(mix(at(a, b), at(a + 1, b), fx), mix(at(a, b + 1), at(a + 1, b + 1), fx), fy);
        }
        const int far = 1 << 24;  // farther out nothing changes, but for what repeats
        const int a = int(std::clamp<int64_t>(x, -far, far)), b = int(std::clamp<int64_t>(y, -far, far));
        const int x0 = within(a, w), x1 = within(a + 1, w), y0 = within(b, h), y1 = within(b + 1, h);
        return mix(mix(at(x0, y0), at(x1, y0), fx), mix(at(x0, y1), at(x1, y1), fx), fy);
    }
};

// 0..255 times 0..255, as 0..255.
uint32_t times255(uint32_t a, uint32_t b) {
    const uint32_t v = a * b + 128;
    return (v + (v >> 8)) >> 8;
}

}  // namespace

ScreenPainter::Box ScreenPainter::cover(const Vec2* v, uint32_t count, Vec2 scale) {
    const float w = float(width_), h = float(height_);
    Vec2 low{1e9f, 1e9f}, high{-1e9f, -1e9f};
    for (uint32_t i = 0; i < count; ++i) {
        const Vec2 p{v[i].x * scale.x, v[i].y * scale.y};
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return {0, 0, 0, 0};
        low = {std::min(low.x, p.x), std::min(low.y, p.y)}, high = {std::max(high.x, p.x), std::max(high.y, p.y)};
    }
    if (!count || low.x >= w || low.y >= h || high.x <= 0 || high.y <= 0) return {0, 0, 0, 0};
    const Box box{int(std::max(low.x, 0.f)), int(std::max(low.y, 0.f)), int(std::ceil(std::min(high.x, w))), int(std::ceil(std::min(high.y, h)))};
    for (int y = box.y0; y < box.y1; ++y) std::fill(cover_.begin() + y * int(width_) + box.x0, cover_.begin() + y * int(width_) + box.x1, uint16_t(0));
    for (uint32_t i = 0; i + 2 < count; i += 3) {
        Vec2 p[3];
        for (int k = 0; k < 3; ++k) p[k] = {v[i + uint32_t(k)].x * scale.x, v[i + uint32_t(k)].y * scale.y};
        std::sort(p, p + 3, [](Vec2 a, Vec2 b) { return a.y < b.y; });
        const auto lineOf = [&](float at) { return int(clampf(std::ceil(at * kLines - 0.5f), float(box.y0 * kLines), float(box.y1 * kLines))); };
        const int first = lineOf(p[0].y), last = lineOf(p[2].y);
        for (int line = first; line < last; ++line) {
            const float y = (float(line) + 0.5f) / kLines;
            const auto cross = [&](Vec2 a, Vec2 b) { return b.y > a.y ? a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y) : a.x; };
            float x0 = cross(p[0], p[2]), x1 = y < p[1].y ? cross(p[0], p[1]) : cross(p[1], p[2]);
            if (x0 > x1) std::swap(x0, x1);
            x0 = std::max(x0, float(box.x0)), x1 = std::min(x1, float(box.x1));
            if (!(x1 > x0)) continue;
            uint16_t* row = &cover_[size_t(line / kLines) * width_];
            const int a = int(x0), b = std::min(int(x1), box.x1 - 1);
            constexpr float kOne = kFull / kLines;
            if (a == b) {
                row[a] = uint16_t(row[a] + (x1 - x0) * kOne + 0.5f);
                continue;
            }
            row[a] = uint16_t(row[a] + (float(a + 1) - x0) * kOne + 0.5f);
            for (int x = a + 1; x < b; ++x) row[x] = uint16_t(row[x] + int(kOne));
            row[b] = uint16_t(row[b] + (x1 - float(b)) * kOne + 0.5f);
        }
    }
    return box;
}

void ScreenPainter::maskFor(const ScreenDrawing& d, int mask, Vec2 scale) {
    if (mask == masked_) return;
    masked_ = mask;
    mask_.assign(size_t(width_) * height_, uint16_t(kFull));
    int deep = 0;
    for (int m = mask; m >= 0 && size_t(m) < d.masks.size() && deep < 16; m = d.masks[size_t(m)].outer, ++deep) {
        const ScreenDrawing::Mask& k = d.masks[size_t(m)];
        const Box b = cover(d.vertices.data() + k.first, k.count, scale);
        for (int y = 0; y < int(height_); ++y)
            for (int x = 0; x < int(width_); ++x) {
                const size_t i = size_t(y) * width_ + size_t(x);
                const bool inside = x >= b.x0 && x < b.x1 && y >= b.y0 && y < b.y1;
                mask_[i] = inside ? std::min(mask_[i], std::min(cover_[i], uint16_t(kFull))) : uint16_t(0);
            }
    }
}

void ScreenPainter::paint(const ScreenDrawing& d, const ScreenAtlas& atlas, uint32_t width, uint32_t height, ScreenPicture& out) {
    out.width = width_ = width, out.height = height_ = height;
    out.rgba.assign(size_t(width) * height * 4, 0);
    if (!width || !height || !(d.width > 0) || !(d.height > 0)) return;
    cover_.resize(size_t(width) * height);
    masked_ = -1;
    const Vec2 scale{float(width) / d.width, float(height) / d.height};
    const bool haveAtlas = atlas.rgba.size() >= size_t(atlas.width) * atlas.height * 4;
    for (const ScreenRun& r : d.runs) {
        if (size_t(r.first) + r.count > d.vertices.size()) continue;
        const bool bitmap = r.source == ScreenRun::Source::Bitmap, letters = r.source == ScreenRun::Source::Letters;
        const uint32_t aw = letters ? r.font->width : atlas.width, ah = letters ? r.font->height : atlas.height;
        if ((bitmap && !haveAtlas) || (letters && r.font->alpha.size() < size_t(aw) * ah)) continue;
        if ((bitmap || letters) && (!r.width || !r.height || uint64_t(r.x) + r.width > aw || uint64_t(r.y) + r.height > ah)) continue;
        if (r.mask >= 0) maskFor(d, r.mask, scale);
        const Box b = cover(d.vertices.data() + r.first, r.count, scale);
        const size_t each4 = letters ? 1 : 4;
        const uint8_t* const picture = letters ? r.font->alpha.data() : atlas.rgba.data();
        const Source from{bitmap || letters ? picture + (size_t(r.y) * aw + r.x) * each4 : nullptr, aw * each4, int(r.width), int(r.height), letters, r.repeats};
        const Vec4 plain = r.colors.apply(r.color);
        // The colour of a pixel: what the picture has times this / 256, plus that.
        const Vec4 &t = r.colors.times, &p = r.colors.plus;
        const auto whole = [](float v, float by) { return int32_t(clampf(v * by, -1e6f, 1e6f) + (v < 0 ? -0.5f : 0.5f)); };
        const int32_t times[4] = {whole(r.color.x * t.x, 256), whole(r.color.y * t.y, 256), whole(r.color.z * t.z, 256), whole(r.color.w * t.w, 256)};
        const int32_t plus[4] = {whole(p.x, 255), whole(p.y, 255), whole(p.z, 255), whole(p.w, 255)};
        if (!bitmap && !letters && plain.w <= 0) continue;
        const float du = r.toTexel.a / scale.x, dv = r.toTexel.b / scale.x, eu = r.toTexel.c / scale.y, ev = r.toTexel.d / scale.y;
        // Where it is shown much smaller, several places of it make a pixel.
        const float shrink = std::max(std::hypot(du, dv), std::hypot(eu, ev));
        const int each = bitmap || letters ? std::clamp(int(shrink + 0.3f), 1, 4) : 1;
        const auto fine = [](float v) { return int64_t(clampf(v, -1e6f, 1e6f) * 65536.0f); };
        const int64_t stepU = fine(du), stepV = fine(dv);
        int64_t ofU[16] = {}, ofV[16] = {};
        for (int j = 0, k = 0; j < each; ++j)
            for (int i = 0; i < each; ++i, ++k) {
                const float x = (float(i) + 0.5f) / float(each), y = (float(j) + 0.5f) / float(each);
                ofU[k] = fine(du * x + eu * y - 0.5f), ofV[k] = fine(dv * x + ev * y - 0.5f);
            }
        const uint32_t samples = uint32_t(each * each);
        const uint32_t solid[4] = {uint32_t(whole(plain.x, 255)), uint32_t(whole(plain.y, 255)), uint32_t(whole(plain.z, 255)), uint32_t(whole(plain.w, 255))};
        for (int y = b.y0; y < b.y1; ++y) {
            const uint16_t* row = &cover_[size_t(y) * width_];
            const uint16_t* mask = r.mask >= 0 ? &mask_[size_t(y) * width_] : nullptr;
            uint8_t* to = &out.rgba[(size_t(y) * width_ + size_t(b.x0)) * 4];
            int64_t u = fine(du * float(b.x0) + eu * float(y) + r.toTexel.tx), v = fine(dv * float(b.x0) + ev * float(y) + r.toTexel.ty);
            for (int x = b.x0; x < b.x1; ++x, to += 4, u += stepU, v += stepV) {
                uint32_t inside = std::min<uint32_t>(row[x], uint32_t(kFull));
                if (mask) inside = inside * mask[x] >> 12;
                if (!inside) continue;
                uint32_t c[4] = {solid[0], solid[1], solid[2], solid[3]};
                if (bitmap || letters) {
                    Pixel q{0, 0};
                    if (samples == 1) {
                        q = from.smooth(u + ofU[0], v + ofV[0]);
                    } else {
                        for (uint32_t k = 0; k < samples; ++k) {
                            const Pixel one = from.smooth(u + ofU[k], v + ofV[k]);
                            q.rb += one.rb, q.ga += one.ga;
                        }
                        q = {(q.rb & 0xffff) / samples | (q.rb >> 16) / samples << 16, (q.ga & 0xffff) / samples | (q.ga >> 16) / samples << 16};
                    }
                    const int32_t has[4] = {int32_t(q.rb & 0xff), int32_t(q.ga & 0xff), int32_t(q.rb >> 16), int32_t(q.ga >> 16)};
                    if (!has[3] && plus[3] <= 0) continue;
                    for (int k = 0; k < 4; ++k) c[k] = uint32_t(std::clamp((has[k] * times[k] >> 8) + plus[k], 0, 255));
                }
                const uint32_t a = inside == uint32_t(kFull) ? c[3] : (c[3] * inside + 2048) >> 12;
                if (!a) continue;
                const uint32_t rest = 255 - a, under = to[3];
                if (r.blend == 8) {
                    for (int k = 0; k < 3; ++k) to[k] = uint8_t(std::min<uint32_t>(255, to[k] + times255(c[k], a)));
                    to[3] = uint8_t(std::min<uint32_t>(255, under + a));
                } else {
                    for (int k = 0; k < 3; ++k) {
                        uint32_t in = times255(c[k], a);
                        if (r.blend == 3) in = times255(in, 255 - under) + times255(in, to[k]);
                        to[k] = uint8_t(std::min<uint32_t>(255, times255(to[k], rest) + in));
                    }
                    to[3] = uint8_t(std::min<uint32_t>(255, times255(under, rest) + a));
                }
            }
        }
    }
}

}  // namespace rage
