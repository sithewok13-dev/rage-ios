#include "engine/render/glare.h"

namespace rage {
namespace {

struct Small {
    int w, h;
    std::vector<Vec3> px;
    Vec3 at(float x, float y) const {  // in pixels, between their middles; never beyond the edges
        x = clampf(x - 0.5f, 0, float(w - 1)), y = clampf(y - 0.5f, 0, float(h - 1));
        const int x0 = int(x), y0 = int(y), x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
        const auto p = [&](int i, int j) { return px[size_t(j) * size_t(w) + size_t(i)]; };
        return lerp(lerp(p(x0, y0), p(x1, y0), x - float(x0)), lerp(p(x0, y1), p(x1, y1), x - float(x0)), y - float(y0));
    }
};

Small blurred(const Small& from, Vec2 step) {
    Small to{from.w, from.h, std::vector<Vec3>(from.px.size())};
    for (int y = 0; y < from.h; ++y)
        for (int x = 0; x < from.w; ++x) {
            const float cx = float(x) + 0.5f, cy = float(y) + 0.5f;
            Vec3 sum = from.at(cx, cy) * kGlareBell[0];
            for (size_t i = 1; i < kGlareBell.size(); ++i)
                sum += (from.at(cx + step.x * float(i), cy + step.y * float(i)) + from.at(cx - step.x * float(i), cy - step.y * float(i))) * kGlareBell[i];
            to.px[size_t(y) * size_t(from.w) + size_t(x)] = sum;
        }
    return to;
}

}  // namespace

void addGlare(std::vector<uint8_t>& rgba, const std::vector<float>& shine, uint32_t width, uint32_t height, float strength) {
    const size_t pixels = size_t(width) * height;
    if (!pixels || rgba.size() < pixels * 4 || shine.size() < pixels || !(strength > 0)) return;
    Small s{int(glareSide(width)), int(glareSide(height)), {}};
    s.px.resize(size_t(s.w) * size_t(s.h));
    bool any = false;
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x) {
            Vec3 sum;
            for (uint32_t k = 0; k < kGlareShrink * kGlareShrink; ++k) {
                const size_t at = size_t(std::min(height - 1, uint32_t(y) * kGlareShrink + k / kGlareShrink)) * width + std::min(width - 1, uint32_t(x) * kGlareShrink + k % kGlareShrink);
                if (!(shine[at] > 0)) continue;
                const uint8_t* p = &rgba[at * 4];
                const float most = float(std::max({p[0], p[1], p[2], uint8_t(1)}));
                sum += Vec3{float(p[0]), float(p[1]), float(p[2])} * (shine[at] / most);
                any = true;
            }
            s.px[size_t(y) * size_t(s.w) + size_t(x)] = sum * (1.0f / (kGlareShrink * kGlareShrink));
        }
    if (!any) return;
    const float step = glareStep(uint32_t(s.h));
    s = blurred(blurred(s, {step, 0}), {0, step});
    for (uint32_t y = 0; y < height; ++y)
        for (uint32_t x = 0; x < width; ++x) {
            const Vec3 g = s.at((float(x) + 0.5f) / float(width) * float(s.w), (float(y) + 0.5f) / float(height) * float(s.h)) * strength;
            uint8_t* p = &rgba[(size_t(y) * width + x) * 4];
            for (int c = 0; c < 3; ++c) p[c] = uint8_t(std::min(255.0f, float(p[c]) + g[c] * 255 + 0.5f));
        }
}

}  // namespace rage
