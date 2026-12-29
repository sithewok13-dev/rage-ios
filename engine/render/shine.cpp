#include "engine/render/shine.h"

#include "engine/render/look.h"

#include <algorithm>
#include <cmath>

namespace rage {

size_t Surroundings::offset(uint32_t level, uint32_t face) const {
    size_t at = 0;
    for (uint32_t l = 0; l < level; ++l) at += size_t(size >> l) * (size >> l) * 24;
    return at + size_t(size >> level) * (size >> level) * 4 * face;
}

bool alongTexture(Vec3 normal, Vec3 right, Vec3 below, Vec2 uvRight, Vec2 uvBelow, Vec3& along, Vec3& up) {
    const float turn = uvRight.x * uvBelow.y - uvBelow.x * uvRight.y;
    if (!(std::fabs(turn) > 0)) return false;
    const float way = turn < 0 ? -1.0f : 1.0f;
    along = (right * uvBelow.y - below * uvRight.y) * way, up = (below * uvRight.x - right * uvBelow.x) * way;
    along = along - normal * dot(along, normal), up = up - normal * dot(up, normal);
    const float a = lengthSq(along), b = lengthSq(up);
    if (!(a > 0) || !(b > 0) || !std::isfinite(a) || !std::isfinite(b)) return false;
    along = along * (1 / std::sqrt(a)), up = up * (1 / std::sqrt(b));
    return true;
}

Vec3 leaning(const Vec4& shine, Vec3 normal, Vec3 along, Vec3 up) {
    const float x = shine.x * 2 - 256.0f / 255, y = shine.y * 2 - 256.0f / 255;
    return along * x + up * y + normal * std::sqrt(std::max(0.0f, 1 - x * x - y * y));
}

int roughLevel(const Vec4& shine) { return int(clampf((1 - shine.z) * kRoughLevels, 0, kRoughLevels - 1)); }

Vec3 lookAround(const Surroundings& s, Vec3 d, int rough) {
    if (!s.mips) return {};
    const float x = std::fabs(d.x), y = std::fabs(d.y), z = std::fabs(d.z), most = std::max({x, y, z});
    if (!(most > 0)) return {};
    uint32_t face;
    float u, v;
    if (x >= y && x >= z) face = d.x > 0 ? 0 : 1, u = d.x > 0 ? -d.z : d.z, v = -d.y;
    else if (y >= z) face = d.y > 0 ? 2 : 3, u = d.x, v = d.y > 0 ? d.z : -d.z;
    else face = d.z > 0 ? 4 : 5, u = d.z > 0 ? d.x : -d.x, v = -d.y;
    const uint32_t level = std::min(uint32_t(std::max(rough - int(s.first), 0)), s.mips - 1), size = s.size >> level;
    const uint8_t* px = &s.rgba[s.offset(level, face)];
    const float last = float(size - 1);
    const float at[2] = {clampf((u / most * 0.5f + 0.5f) * float(size) - 0.5f, 0, last), clampf((v / most * 0.5f + 0.5f) * float(size) - 0.5f, 0, last)};
    const uint32_t x0 = uint32_t(at[0]), y0 = uint32_t(at[1]), x1 = std::min(x0 + 1, size - 1), y1 = std::min(y0 + 1, size - 1);
    const auto texel = [&](uint32_t i, uint32_t j) {
        const uint8_t* p = px + (size_t(j) * size + i) * 4;
        return Vec3{float(p[0]), float(p[1]), float(p[2])} * (1 / 255.0f);
    };
    return lerp(lerp(texel(x0, y0), texel(x1, y0), at[0] - float(x0)), lerp(texel(x0, y1), texel(x1, y1), at[0] - float(x0)), at[1] - float(y0));
}

Vec3 reflectionOfLit(const Environment& env, const Look& look, const Vec4& shine, Vec3 ray, Vec3 n) {
    const Vec3 d = ray - n * (2 * dot(ray, n));
    const int rough = roughLevel(shine);
    const auto of = [&](uint32_t i) { return i < env.around.size() ? lookAround(env.around[i], d, rough) : Vec3{}; };
    Vec3 light = of(look.around);
    if (look.aroundShare < 1 && look.aroundBefore != look.around) light = lerp(of(look.aroundBefore), light, look.aroundShare);
    // The game has twice that, and light of half the strength: LightField::scale.
    return light * shine.w;
}

Vec3 reflection(const Environment& env, const Look& look, const Vec4& shine, Vec3 ray, Vec3 normal, Vec3 along, Vec3 up) {
    // The level's exposure is not meant for it, but comes over everything later.
    return reflectionOfLit(env, look, shine, ray, leaning(shine, normal, along, up)) * (2 / std::max(look.exposure, 0.05f));
}

float grazingShare(const Material& m, Vec3 ray, Vec3 facing) {
    return m.grazing.w > 0 ? clampf((m.grazing.w - std::fabs(dot(facing, normalize(ray)))) / m.grazing.w, 0, 1) : 0;
}

Vec3 reflectionOfGlass(const Environment& env, const Look& look, const Material& glass, Vec3 picture, Vec3 ray, Vec3 n) {
    const Vec3 light = reflectionOfLit(env, look, {0.5f, 0.5f, 1, 1}, ray, n), all = lerp(Vec3{1, 1, 1}, picture, glass.mirror.w);
    const Vec4 c = screenColor(glass.mirror);
    return {light.x * all.x * c.x, light.y * all.y * c.y, light.z * all.z * c.z};
}

std::vector<uint8_t> paintDrops(const Surroundings& s, const std::vector<uint8_t>& slopes, const std::vector<uint8_t>& mask) {
    std::vector<uint8_t> out(std::min(slopes.size(), mask.size()) / 4 * 4);
    const Vec3 ways[4] = {{1, 0, 0}, {0, 1, 0}, {-1, 0, 0}, {0, -1, 0}};
    for (size_t i = 0; i < out.size(); i += 4) {
        out[i + 3] = mask[i + 1];
        if (!out[i + 3]) continue;
        Vec3 sum;
        const Vec4 lean{float(slopes[i + 3]) / 255, float(slopes[i + 1]) / 255, 1, 1};
        for (Vec3 ray : ways) {
            const Vec3 n = leaning(lean, -ray, cross(ray, Vec3{0, 0, 1}), {0, 0, -1});
            sum += lookAround(s, ray - n * (2 * dot(ray, n)), 0) * 0.25f;
        }
        for (int c = 0; c < 3; ++c) out[i + size_t(c)] = uint8_t(clampf(sum[c], 0, 1) * 255 + 0.5f);
    }
    return out;
}

}  // namespace rage
