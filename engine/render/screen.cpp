#include "engine/render/screen.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace rage {
namespace {

float smooth(float from, float to, float x) {
    const float t = clampf((x - from) / (to - from), 0, 1);
    return t * t * (3 - 2 * t);
}

// 0 at both edges, 1 in the middle.
Vec2 mirrored(Vec2 at) { return {1 - std::fabs(1 - 2 * at.x), 1 - std::fabs(1 - 2 * at.y)}; }

}  // namespace

float FocusTerms::level(float distance) const {
    if (!(most > 0)) return 0;
    const float d = distance - focus, share = std::min(1.0f, d < 0 ? -d * byNear : d * byFar);
    // As wide on the screen in a picture of any size, and nothing where it is sharp.
    return std::log2(1 + (std::exp2(share * most) - 1) * tall);
}

FocusTerms focusTerms(const Look& look, bool wanted, uint32_t height) {
    FocusTerms t;
    const Vec4& d = look.depthOfField;
    if (!wanted || !(d.w > 0)) return t;
    t.focus = d.y, t.byNear = d.y > d.x ? 1 / (d.y - d.x) : 0, t.byFar = d.z > d.y ? 1 / (d.z - d.y) : 0;
    t.most = t.byNear > 0 || t.byFar > 0 ? d.w : 0, t.tall = float(height) / 720;
    return t;
}

Vec3 shadeScreen(const ScreenEffects& e, const ScreenSource& from, Vec2 at, float further) {
    const float blur = e.blur + further;
    // Seeing double fades out before the edges, where nothing is to be shifted in.
    const Vec2 off{at.x * 2 - 1, at.y * 2 - 1};
    const Vec2 apart{e.doubleVision.x * clampf(0.8f - off.x * off.x, 0, 1), e.doubleVision.y * clampf(0.8f - off.y * off.y, 0, 1)};
    const Vec2 one{at.x + apart.x, at.y + apart.y};
    Vec3 c = from.scene(one, blur);
    if (e.radialReach > 0 && e.radialShare > 0) {
        Vec3 sum;
        float all = 0;
        for (int i = 0; i < kRadialSteps; ++i) {
            const float k = 1 - e.radialReach * float(i) / float(kRadialSteps - 1), w = float(kRadialSteps - i);
            sum += from.scene({k * one.x + (1 - k) * e.radialAt.x, k * one.y + (1 - k) * e.radialAt.y}, 0) * (w * w);
            all += w * w;
        }
        sum = vmin(sum * (4.0f / 3 / all), {1, 1, 1});
        c = lerp(c, sum, std::sqrt(clampf(clampf(sum.x * 0.33f + sum.y * 0.59f + sum.z * 0.11f, 0, 1) * e.radialShare, 0, 1)));
    }
    if (e.doubleVision.x != 0 || e.doubleVision.y != 0) c = lerp(c, from.scene({at.x - apart.x, at.y - apart.y}, blur), 0.5f);
    const float gray = c.x * 0.33f + c.y * 0.59f + c.z * 0.11f;
    return lerp(c, {gray, gray, gray}, clampf(e.drained, 0, 1));
}

Vec4 shadeScreenPicture(const ScreenPicture& p, const ScreenSource& from, Vec2 uv, Vec2 at, float blur) {
    const Vec2 in{p.rect.x + uv.x * p.rect.z, p.rect.y + uv.y * p.rect.w};
    const float s = p.strength;
    Vec3 c;
    float a = 0;
    switch (p.kind) {
        case ScreenPicture::Kind::Plain: {
            const Vec4 t = from.texture(in);
            c = Vec3{t.x, t.y, t.z} * p.color, a = t.w * s;
            break;
        }
        case ScreenPicture::Kind::Border: {
            const Vec4 t = from.texture(mirrored(uv));
            c = (from.scene(at, blur) + Vec3{0.2f, 0.2f, 0.2f}) * Vec3{t.x, t.y, t.z} * p.color * 0.5f, a = smooth(1 - s, 1.27f - s, t.w);
            break;
        }
        case ScreenPicture::Kind::Ring: {
            const float ring = from.texture(in).w;
            const Vec4 t = from.other({clampf(ring, 0.01f, 0.99f), 0.5f});
            c = Vec3{t.x, t.y, t.z} * p.color, a = ring * s;
            break;
        }
        case ScreenPicture::Kind::Spike: {
            float spike = from.texture({1 - in.y, in.x}).z;
            spike = clampf(spike * smooth(1 - s, 1.2f - s, spike), 0.001f, 0.99f);
            const Vec4 t = from.other({spike, 0.5f});
            c = Vec3{t.x, t.y, t.z} * p.color, a = spike;
            break;
        }
        case ScreenPicture::Kind::Edge: {
            const Vec4 t = from.other(mirrored(at));
            c = Vec3{t.x, t.y, t.z} * p.color, a = t.w * from.texture(in).y * s;
            break;
        }
        case ScreenPicture::Kind::Splat: {
            const Vec4 t = from.texture(in);
            c = from.scene({at.x + (t.x * 2 - 1) * p.bend, at.y + (t.y * 2 - 1) * p.bend}, blur) * (p.color + Vec3{t.z, t.z, t.z}) + Vec3{t.w, t.w, t.w};
            a = clampf(1 - t.z * 1.65f, 0, 1) * s;
            break;
        }
        case ScreenPicture::Kind::Water: {
            const Vec4 t = from.texture(in);
            const float k = p.bend * t.w * s;
            c = from.scene({at.x + (t.x * 2 - 1) * k, at.y + (t.y * 2 - 1) * k}, blur) * p.color, a = clampf(t.w * s * 8, 0, 1);
            break;
        }
    }
    return {clampf(c.x, 0, 1), clampf(c.y, 0, 1), clampf(c.z, 0, 1), clampf(a, 0, 1)};
}

void screenCorners(const ScreenPicture& p, float aspect, Vec2 (&out)[4]) {
    const bool all = p.half.x == 0 && p.half.y == 0;
    const float sine = std::sin(p.turn), cosine = std::cos(p.turn);
    for (int i = 0; i < 4; ++i) {
        const float x = i & 1 ? 1.0f : -1.0f, y = i & 2 ? 1.0f : -1.0f;
        if (all) {
            out[i] = {x * 0.5f + 0.5f, y * 0.5f + 0.5f};
            continue;
        }
        const float dx = x * p.half.x + p.shift.x, dy = y * p.half.y + p.shift.y;
        out[i] = {p.at.x + (dx * cosine - dy * sine) / aspect, p.at.y + dx * sine + dy * cosine};
    }
}

bool drawable(const ScreenPicture& p, size_t textures) {
    const bool two = p.kind == ScreenPicture::Kind::Ring || p.kind == ScreenPicture::Kind::Spike || p.kind == ScreenPicture::Kind::Edge;
    return p.texture < textures && (!two || p.other < textures) && p.strength > 0.002f && std::isfinite(p.at.x + p.at.y + p.half.x + p.half.y + p.shift.x + p.shift.y + p.turn);
}

void showBends(const std::vector<AirBend>& bends, const Mat4& view, Vec3 eye, float fovY, const std::function<bool(Vec3)>& seen, ScreenEffects& out) {
    if (bends.empty()) return;
    const Vec3 right{view.at(0, 0), view.at(0, 1), view.at(0, 2)}, up{view.at(1, 0), view.at(1, 1), view.at(1, 2)}, back{view.at(2, 0), view.at(2, 1), view.at(2, 2)};
    constexpr float kLeast = 0.01f, kMost = 1.5f;  // half of one, in heights of the screen
    constexpr float kFar = 0.2f;                   // of the smaller half: how far it moves anything at most (guess)
    std::vector<std::pair<ScreenPicture, Vec3>> made;
    for (const AirBend& b : bends) {
        const Vec3 d = b.position - eye;
        const float away = -dot(d, back), high = 2 * std::tan(fovY * 0.5f) * away;  // of what the screen shows there
        if (!(away > 1) || b.texture == kNone) continue;
        ScreenPicture p;
        p.kind = ScreenPicture::Kind::Water, p.texture = b.texture, p.rect = b.rect, p.turn = -b.turn;
        p.half = {b.size * 0.5f / high, b.size * 0.5f * b.aspect / high};
        // One that lies flat is seen from the side.
        if (lengthSq(b.normal) > 0) p.turn = 0, p.half.y *= std::max(0.05f, std::fabs(dot(b.normal, normalize(d))));
        const float x = dot(d, right) / high, y = -dot(d, up) / high, larger = std::max(p.half.x, p.half.y);
        if (!(larger > kLeast) || !(larger < kMost) || std::fabs(y) > 0.5f + larger || std::fabs(x) > 1.2f + larger) continue;
        // From the middle of the screen, in its heights: so its shape need not be known here.
        const float s = std::sin(p.turn), c = std::cos(p.turn);
        p.shift = {x * c + y * s, y * c - x * s};
        // Nothing jumps when one grows out of the picture or comes too near.
        p.strength = clampf(b.strength, 0, 1) * clampf((kMost - larger) * 4, 0, 1) * clampf((larger - kLeast) * 100, 0, 1);
        p.bend = b.bend * kFar * std::min(p.half.x, p.half.y);
        made.push_back({p, b.position});
    }
    std::stable_sort(made.begin(), made.end(), [](const auto& a, const auto& b) { return a.first.half.x * a.first.half.y > b.first.half.x * b.first.half.y; });
    if (made.size() > kMostBends) made.resize(kMostBends);
    size_t at = 0;
    for (const auto& [picture, place] : made)
        if (!seen || seen(place)) out.pictures.insert(out.pictures.begin() + long(at++), picture);
}

uint32_t showAir(Scene& scene) {
    constexpr uint32_t n = 64;
    std::vector<uint8_t> px;
    for (uint32_t y = 0; y < n; ++y)
        for (uint32_t x = 0; x < n; ++x) {
            // A lens: the more to the side, the more it bends.
            const float u = (float(x) + 0.5f) / n, v = (float(y) + 0.5f) / n, r = std::sqrt((u - 0.5f) * (u - 0.5f) + (v - 0.5f) * (v - 0.5f)) * 2;
            for (float k : {u, v, 1.0f, clampf((1 - r) * 3, 0, 1)}) px.push_back(uint8_t(clampf(k, 0, 1) * 255 + 0.5f));
        }
    scene.textures.push_back(makeTextureRGBA8("test air", n, n, std::move(px), false));
    scene.environment.look.depthOfField = {0, scene.unitsPerMeter, 4 * scene.unitsPerMeter, 5};
    for (LookArea& a : scene.environment.areas) a.look.depthOfField = scene.environment.look.depthOfField;
    return uint32_t(scene.textures.size() - 1);
}

void showAir(uint32_t texture, const Mat4& view, Vec3 eye, float fovY, ScreenEffects& out) {
    const Vec3 right{view.at(0, 0), view.at(0, 1), view.at(0, 2)}, up{view.at(1, 0), view.at(1, 1), view.at(1, 2)}, ahead{-view.at(2, 0), -view.at(2, 1), -view.at(2, 2)};
    AirBend facing, flat;
    facing.position = eye + ahead * 5 - right * 1.5f + up * 0.3f, facing.size = 5, facing.turn = 0.5f, facing.texture = texture, facing.bend = 1;
    flat.position = eye + ahead * 5 + right * 2 - up, flat.normal = {0, 0, 1}, flat.size = 5, flat.texture = texture, flat.bend = 1;
    showBends({facing, flat}, view, eye, fovY, {}, out);
}

void showScreen(Scene& scene, ScreenEffects& out) {
    const auto add = [&](const char* name, uint32_t w, uint32_t h, const std::function<Vec4(float, float)>& shade) {
        std::vector<uint8_t> px;
        for (uint32_t y = 0; y < h; ++y)
            for (uint32_t x = 0; x < w; ++x) {
                const Vec4 c = shade((float(x) + 0.5f) / float(w), (float(y) + 0.5f) / float(h));
                for (float v : {c.x, c.y, c.z, c.w}) px.push_back(uint8_t(clampf(v, 0, 1) * 255 + 0.5f));
            }
        scene.textures.push_back(makeTextureRGBA8(name, w, h, std::move(px), false));
        return uint32_t(scene.textures.size() - 1);
    };
    const auto far = [](float x, float y) { return std::sqrt((x - 0.5f) * (x - 0.5f) + (y - 0.5f) * (y - 0.5f)) * 2; };
    const uint32_t frame = add("test border", 64, 64, [](float x, float y) { return Vec4{1, 0.2f, 0.1f, 1 - std::min(1.0f, std::sqrt(x * y) * 1.4f)}; });
    const uint32_t marks = add("test marks", 64, 64, [&](float x, float y) {
        const float r = far(x, y);
        return Vec4{0, clampf(1 - r, 0, 1), clampf(x * 1.2f - std::fabs(y - 0.5f), 0, 1), clampf(1 - std::fabs(r - 0.8f) * 8, 0, 1)};
    });
    const uint32_t ramp = add("test ramp", 64, 4, [](float x, float) { return Vec4{x * 2, x, x * 0.5f, 1}; });
    const uint32_t drop = add("test drop", 64, 64, [&](float x, float y) {
        const float r = far(x, y), in = clampf((1 - r) * 4, 0, 1);
        return Vec4{0.5f + (x - 0.5f) * in, 0.5f + (y - 0.5f) * in, 1 - in, in * (r < 0.3f ? 0.3f : 0)};
    });
    const uint32_t lens = add("test lens", 64, 64, [&](float x, float y) { return Vec4{x, y, 1, clampf((1 - far(x, y)) * 3, 0, 1)}; });

    using Kind = ScreenPicture::Kind;
    const auto put = [&](Kind kind, uint32_t texture, uint32_t other, Vec2 at, Vec2 half, float turn, float strength) -> ScreenPicture& {
        ScreenPicture p;
        p.kind = kind, p.texture = texture, p.other = other, p.at = at, p.half = half, p.turn = turn, p.strength = strength;
        out.pictures.push_back(p);
        return out.pictures.back();
    };
    put(Kind::Water, lens, kNone, {0.2f, 0.4f}, {0.2f, 0.2f}, 0, 1).bend = 0.05f;
    ScreenPicture& blood = put(Kind::Splat, drop, kNone, {0.75f, 0.3f}, {0.2f, 0.12f}, 0.5f, 0.9f);
    blood.color = {0.45f, 0.1f, 0.1f}, blood.bend = 0.06f;
    put(Kind::Border, frame, kNone, {0.5f, 0.5f}, {}, 0, 0.6f);
    put(Kind::Ring, marks, ramp, {0.5f, 0.5f}, {0.3f, 0.3f}, 0, 0.8f);
    put(Kind::Spike, marks, ramp, {0.3f, 0.8f}, {0.1f, 0.15f}, 0.7f, 0.9f);
    put(Kind::Edge, marks, frame, {0.95f, 0.6f}, {0.3f, 0.3f}, 0, 0.9f).color = {2, 2, 2};
    put(Kind::Plain, ramp, kNone, {0.5f, 0.92f}, {0.2f, 0.03f}, 0, 0.7f);
    out.blur = 1.5f, out.drained = 0.3f, out.doubleVision = {0.02f, 0};
}

}  // namespace rage
