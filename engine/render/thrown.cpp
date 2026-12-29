#include "engine/render/thrown.h"

#include <algorithm>
#include <cmath>


namespace rage {

void throwLights(const std::vector<ThrownLight>& lights, const DynamicFrame* now, const Look& look, const RenderQuality& quality, float time,
                 const Mat4& viewProjection, Vec3 eye, float fovY, std::vector<ThrownDraw>& out) {
    out.clear();
    const size_t shines = now ? now->shines.size() : 0;
    if (!quality.thrown || (lights.empty() && !shines)) return;
    const Frustum frustum = Frustum::fromViewProjection(viewProjection);
    const bool told = now && now->lightsThere.size() == lights.size();
    const float wide = std::max(0.01f, std::tan(fovY * 0.5f));
    std::vector<ThrownLight> brief(shines);
    for (size_t i = 0; i < shines; ++i) {
        const Shine& s = now->shines[i];
        if (!(s.radius > 1e-3f) || s.picture == kNone || !isFinite(s.at)) {
            brief[i].there = false;
            continue;
        }
        // Not as bright where it is much of the picture: shots come many times a second.
        const float calm = quality.calm ? 1 : clampf((s.radius / std::max(1e-3f, length(s.at - eye) * wide) - 0.6f) / 0.9f, 0, 1);
        const Vec3 c = s.color * (1 + (kLeastShine - 1) * calm);
        brief[i].center = s.at, brief[i].extent = {s.radius, s.radius, s.radius}, brief[i].picture = brief[i].falloff = s.picture;
        brief[i].color = Motion(Vec4{c.x, c.y, c.z, 1});
    }
    const auto light = [&](size_t i) -> const ThrownLight& { return i < lights.size() ? lights[i] : brief[i - lights.size()]; };
    std::vector<std::pair<float, uint32_t>> order;  // height in the picture, number
    for (uint32_t i = 0; i < lights.size() + shines; ++i) {
        const ThrownLight& l = light(i);
        if (!(told && i < lights.size() ? now->lightsThere[i] != 0 : l.there)) continue;
        Aabb box;
        for (int k = 0; k < 8; ++k)
            box.add(l.center + l.axis[0] * (k & 1 ? l.extent.x : -l.extent.x) + l.axis[1] * (k & 2 ? l.extent.y : -l.extent.y) + l.axis[2] * (k & 4 ? l.extent.z : -l.extent.z));
        if (!frustum.intersects(box)) continue;
        const float radius = length(l.extent), away = length(l.center - eye);
        const float size = away <= radius ? 10 : radius / (away * wide);
        if (size < kLeastThrown) continue;
        if (l.fogged && quality.fog && fogLeft(look, std::max(0.0f, away - radius)) < 0.02f) continue;
        order.push_back({size, i});
    }
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& [size, i] : order) {
        if (out.size() == kMostThrown) break;
        const ThrownLight& l = light(i);
        ThrownDraw t;
        // The game multiplies with alpha as well. The exposure counts once, and still many of those that shade would leave
        // nothing at all: half of a room would be a black area. The stronger ones take more, but never everything.
        const auto taken = [](float c) { return kMostTaken * (1 - std::exp(-c / kMostTaken)); };
        const Vec3 f = look.fogColor, through = !l.fogged ? Vec3{1, 1, 1} : l.shades ? Vec3{1 - f.x, 1 - f.y, 1 - f.z} : f;
        const auto colorAt = [&](float when) {
            const Vec4 c = l.color.at(when);
            const float all = look.exposure * c.w;
            const Vec3 v = vmax(Vec3{c.x * through.x, c.y * through.y, c.z * through.z} * all, {0, 0, 0});
            return l.shades ? Vec3{taken(v.x), taken(v.y), taken(v.z)} : v;
        };
        t.color = colorAt(time);
        // One that flickers over much of the picture would make all of it flash many times a second, which can harm people
        // and hides the way. It keeps the rhythm, but moves only a little around the mean of the last second.
        if (const float calm = quality.calm ? 1 : clampf((size - 0.25f) / 0.35f, 0, 1); calm > 0 && l.color.moves()) {
            constexpr int kLooks = 60;
            Vec3 mean;
            for (int k = 0; k < kLooks; ++k) mean = mean + vmin(colorAt(time - float(k) / kLooks), {1, 1, 1}) * (1.0f / kLooks);
            t.color = lerp(t.color, mean + (vmin(t.color, {1, 1, 1}) - mean) * kCalmSwing, calm);
        }
        t.color = t.color * clampf(quality.extras, 0, 1);
        if (!isFinite(t.color) || !(std::max({t.color.x, t.color.y, t.color.z}) > 0.004f)) continue;
        t.picture = l.picture, t.falloff = l.falloff, t.shades = l.shades, t.fogged = l.fogged && quality.fog;
        const auto row = [&](int a, float half) {
            const Vec3 v = l.axis[a] * (0.5f / half);
            return Vec4{v.x, v.y, v.z, 0.5f - dot(v, l.center)};
        };
        t.across = row(0, l.extent.x), t.up = row(1, l.extent.y), t.along = row(2, l.extent.z);
        const float turn = radians(std::fmod(l.turn.at(time).x, 360.0f)), cs = std::cos(turn), sn = std::sin(turn);
        const auto mix2 = [&](float a, float b) {  // around the middle of the picture
            Vec4 r = t.across * a + t.up * b;
            r.w += 0.5f - 0.5f * (a + b);
            return r;
        };
        t.turned[0] = mix2(cs, -sn), t.turned[1] = mix2(sn, cs);
        const float half[3] = {l.extent.x, l.extent.y, l.extent.z};
        // No corner of the near plane may reach into the box, or there would be a hole in its near sides. What this
        // projection makes of any place has that plane's distance as z.
        const float room = 3 * (viewProjection * Vec4{0, 0, 0, 1}).z;
        // And from close by one mostly looks right through the box, at something behind it that the far sides leave out.
        constexpr float kCloseBy = 0.5f;  // of half the box
        for (int a = 0; a < 3; ++a) t.nearSides |= std::fabs(dot(l.axis[a], eye - l.center)) > half[a] * (1 + kCloseBy) + room;
        // The sides that face away from the eye are there for every pixel of the box, also from within it.
        for (int a = 0; a < 3; ++a)
            for (const float s : {-1.0f, 1.0f}) {
                const Vec3 n = l.axis[a] * s, middle = l.center + n * half[a];
                if ((dot(n, eye - middle) >= 0) != t.nearSides) continue;
                const int b = (a + 1) % 3, d = (a + 2) % 3;
                const Vec3 u = l.axis[b] * half[b], v = l.axis[d] * half[d];
                for (const Vec3& p : {middle - u - v, middle + u - v, middle + u + v, middle - u - v, middle + u + v, middle - u + v}) t.corners.push_back(p);
            }
        if (!t.corners.empty()) out.push_back(std::move(t));
    }
}

bool inThrown(const ThrownDraw& t, Vec3 p, Vec2& inPicture, float& inFalloff) {
    const auto at = [&](Vec4 r) { return r.x * p.x + r.y * p.y + r.z * p.z + r.w; };
    const float x = at(t.across), y = at(t.up), z = at(t.along);
    if (!(x >= 0 && x <= 1 && y >= 0 && y <= 1 && z >= 0 && z <= 1)) return false;
    inPicture = {at(t.turned[0]), at(t.turned[1])}, inFalloff = z;
    return true;
}

Vec3 thrownFactor(const ThrownDraw& t, Vec4 a, Vec4 b, float fogLeft) {
    const float w = a.w * b.w * (t.fogged ? fogLeft : 1);
    const Vec3 c = vmin(Vec3{a.x * b.x * t.color.x, a.y * b.y * t.color.y, a.z * b.z * t.color.z} * w, {1, 1, 1});  // as in 8 bits per channel
    return t.shades ? Vec3{1 - c.x, 1 - c.y, 1 - c.z} : Vec3{1 + c.x, 1 + c.y, 1 + c.z};
}

}  // namespace rage
