// Made-up blood, blasts and broken things in the test level, for comparing the renderers. Nothing of it is from the game:
// the pictures are worked out here, and it only goes the ways that the game's go.
#include <cmath>
#include <functional>

#include "engine/render/effects.h"
#include "engine/render/particles.h"

namespace rage {
namespace {

using Parm = ParticleParm;
Parm fixed(float a, float upTo = 0) { return {Parm::Kind::Fixed, a, upTo, 0, nullptr}; }
Parm range(float a, float b) { return {Parm::Kind::Range, a, b, 0, nullptr}; }
Parm ramp(float a, float b) { return {Parm::Kind::Ramp, a, b, 0, nullptr}; }

float mix(float a, float b, float t) { return a + (b - a) * t; }
float smoothstep(float from, float to, float x) {
    const float t = clampf((x - from) / (to - from), 0, 1);
    return t * t * (3 - 2 * t);
}

// Blotches of about `cells` across the picture, 0 to 1.
float blotches(float x, float y, float cells) {
    float sum = 0, share = 0.5f;
    for (int k = 0; k < 4; ++k, share *= 0.5f, cells *= 2) {
        const float px = x * cells, py = y * cells, ix = std::floor(px), iy = std::floor(py);
        const auto at = [&](float a, float b) {
            uint32_t h = uint32_t(int(a)) * 374761393u + uint32_t(int(b)) * 668265263u + uint32_t(k) * 1274126177u;
            h = (h ^ (h >> 13)) * 1274126177u;
            return float((h ^ (h >> 16)) & 0xffff) / 65535;
        };
        const float u = smoothstep(0, 1, px - ix), v = smoothstep(0, 1, py - iy);
        sum += share * mix(mix(at(ix, iy), at(ix + 1, iy), u), mix(at(ix, iy + 1), at(ix + 1, iy + 1), u), v);
    }
    return sum / 0.9375f;
}

// `shade`: from -1 to 1 across and down.
uint32_t addPicture(Scene& s, const char* name, float glow, bool filter, const std::function<Vec4(float x, float y)>& shade) {
    constexpr uint32_t kSize = 128;
    std::vector<uint8_t> pixels(size_t(kSize) * kSize * 4);
    for (uint32_t y = 0; y < kSize; ++y)
        for (uint32_t x = 0; x < kSize; ++x) {
            const Vec4 c = shade((float(x) + 0.5f) / kSize * 2 - 1, (float(y) + 0.5f) / kSize * 2 - 1);
            const float parts[4] = {c.x, c.y, c.z, c.w};
            for (size_t i = 0; i < 4; ++i) pixels[(size_t(y) * kSize + x) * 4 + i] = uint8_t(clampf(parts[i], 0, 1) * 255 + 0.5f);
        }
    Material m;
    m.name = name, m.albedoTexture = uint32_t(s.textures.size());
    m.alphaMode = AlphaMode::Blend, m.twoSided = m.unlit = true, m.glow = glow, m.filter = filter;
    s.textures.push_back(makeTextureRGBA8(name, kSize, kSize, std::move(pixels)));
    s.materials.push_back(m);
    return uint32_t(s.materials.size() - 1);
}

// Part of the wall of a tank, `turns` of it round, seen from both sides.
uint32_t addShell(Scene& s, const char* name, float radius, float height, float turns, bool lid) {
    Material paint;
    paint.name = name, paint.baseColor = {0.45f, 0.06f, 0.03f, 1}, paint.twoSided = true;
    Mesh m;
    m.name = name;
    constexpr uint32_t kSides = 20;
    const auto add = [&](Vec3 at, Vec3 normal) {
        Vertex v;
        v.position = at, v.normal = normal, v.tangent = {-normal.y, normal.x, 0, 1};
        m.vertices.push_back(v);
        return uint32_t(m.vertices.size() - 1);
    };
    for (uint32_t i = 0; i <= kSides; ++i) {
        const float a = float(i) / kSides * turns * 2 * kPi;
        const Vec3 out{std::cos(a), std::sin(a), 0};
        const uint32_t low = add(out * radius, out);
        add(out * radius + Vec3{0, 0, height}, out);
        if (i < kSides) m.indices.insert(m.indices.end(), {low, low + 2, low + 3, low, low + 3, low + 1});
    }
    if (lid) {
        const uint32_t middle = add({0, 0, height * 1.1f}, {0, 0, 1});
        for (uint32_t i = 0; i <= kSides; ++i) {
            const float a = float(i) / kSides * 2 * kPi;
            const uint32_t k = add({std::cos(a) * radius, std::sin(a) * radius, height}, normalize(Vec3{std::cos(a), std::sin(a), 2}));
            if (i < kSides) m.indices.insert(m.indices.end(), {middle, k, k + 1});
        }
    }
    Submesh all;
    all.indexCount = uint32_t(m.indices.size()), all.material = uint32_t(s.materials.size());
    m.submeshes.push_back(all);
    s.materials.push_back(paint);
    s.meshes.push_back(std::move(m));
    return uint32_t(s.meshes.size() - 1);
}

struct Kind {
    Vec3 at;
    float age, fire, smoke, reach;  // seconds, and metres
    Vec4 color;
};
constexpr float kFar = 8;  // metres a second, of the sparks

ParticleDef blastOf(const MadeUpBlasts& b, const Kind& k) {
    const uint32_t fire = k.color.z > k.color.x ? b.light : b.fire;
    ParticleDef def;
    ParticleStage s;
    s.name = "fire", s.sceneMaterial = fire, s.additive = true;
    s.count = 7, s.aim = ParticleStage::Aim::Outward, s.outward = 0.8f, s.spread[0] = s.spread[1] = s.spread[2] = fixed(0.35f * k.reach), s.bunching = 0.2f, s.life = fixed(0.35f, 0.25f);
    s.speed[2] = range(0.4f * k.reach, 1.6f * k.reach), s.size = ramp(0.35f * k.fire, k.fire), s.turning = range(-60, 60);
    s.color[0] = fixed(k.color.x), s.color[1] = fixed(k.color.y), s.color[2] = fixed(k.color.z), s.fadeIn = 0.02f, s.fadeOut = 0.6f;
    def.stages.push_back(s);
    s = {};
    s.name = "smoke", s.sceneMaterial = b.smoke;
    s.count = 10, s.aim = ParticleStage::Aim::Outward, s.outward = 1, s.spread[0] = s.spread[1] = s.spread[2] = fixed(0.4f * k.reach), s.bunching = 0.3f, s.life = fixed(1.2f, 0.6f);
    s.speed[2] = range(0.3f * k.reach, k.reach), s.size = ramp(0.4f * k.smoke, k.smoke), s.turning = range(-30, 30);
    for (int i = 0; i < 3; ++i) s.color[i] = range(0.16f, 0.3f);
    s.color[3] = fixed(0.7f), s.fadeIn = 0.1f, s.fadeOut = 0.6f;
    def.stages.push_back(s);
    s = {};
    s.name = "sparks", s.sceneMaterial = fire, s.additive = true;
    s.count = 24, s.aim = ParticleStage::Aim::Outward, s.outward = 0.9f, s.spread[0] = s.spread[1] = s.spread[2] = fixed(0.1f), s.bunching = 0.05f, s.life = fixed(0.8f, 0.4f), s.facing = ParticleStage::Facing::Trail, s.trail = 0.05f;
    s.speed[2] = range(0.3f * kFar, kFar), s.gravity = fixed(9.8f), s.gravityInWorld = true, s.size = fixed(0.035f);
    s.color[0] = fixed(k.color.x), s.color[1] = fixed(0.8f * k.color.y), s.color[2] = fixed(k.color.z);
    def.stages.push_back(s);
    s = {};
    s.name = "splinters", s.sceneMaterial = b.splinter;
    s.count = 14, s.aim = ParticleStage::Aim::Outward, s.outward = 1.2f, s.spread[0] = s.spread[1] = s.spread[2] = fixed(0.1f), s.bunching = 0, s.life = fixed(1.5f), s.facing = ParticleStage::Facing::Tumbling;
    s.speed[2] = range(2, 5), s.gravity = fixed(9.8f), s.gravityInWorld = true, s.size = range(0.03f, 0.09f), s.aspect = fixed(0.5f);
    s.turning = s.rolling[0] = s.rolling[1] = range(-500, 500);
    def.stages.push_back(s);
    return def;
}

Mat4 aboutX(float a) {
    const float c = std::cos(a), s = std::sin(a);
    Mat4 r;
    r.m[5] = c, r.m[6] = s, r.m[9] = -s, r.m[10] = c;
    return r;
}

Sprite mark(Vec3 at, Vec3 normal, float size, float turn, uint32_t material) {
    Sprite o;
    o.position = at + normal * 0.005f, o.normal = normal, o.size = size, o.turn = turn, o.material = material, o.encoded = true;
    return o;
}

}  // namespace

MadeUpBlasts showBlasts(Scene& s) {
    MadeUpBlasts b;
    const auto rough = [](float x, float y, float cells) { return blotches(x * 0.5f + 0.5f, y * 0.5f + 0.5f, cells); };
    // White where there is none, for it multiplies what is below.
    b.blood = addPicture(s, "made-up blood", 0, true, [&](float x, float y) {
        const float r = std::sqrt(x * x + y * y), edge = 1 - smoothstep(0.8f, 1, r);
        const float there = edge * smoothstep(0.02f, 0.10f, 0.78f * rough(x, y, 7) + 0.25f - 0.72f * r), thick = smoothstep(0.1f, 0.5f, there * (1 - r));
        const Vec3 c = lerp(Vec3{1, 1, 1}, lerp(Vec3{0.62f, 0.09f, 0.06f}, Vec3{0.30f, 0.02f, 0.02f}, thick), there);
        return Vec4{c.x, c.y, c.z, 1};
    });
    b.light = addPicture(s, "made-up light", 1, false, [&](float x, float y) {
        const float heat = clampf(1.25f - 1.25f * std::sqrt(x * x + y * y), 0, 1) * (0.35f + rough(x, y, 5));
        return Vec4{1, 1, 1, smoothstep(0, 0.9f, heat)};
    });
    b.fire = addPicture(s, "made-up fire", 1, false, [&](float x, float y) {
        const float heat = clampf(1.25f - 1.25f * std::sqrt(x * x + y * y), 0, 1) * (0.35f + rough(x, y, 5));
        return Vec4{smoothstep(0, 0.45f, heat), smoothstep(0.1f, 0.8f, heat), smoothstep(0.35f, 1.1f, heat), smoothstep(0, 0.3f, heat)};
    });
    b.smoke = addPicture(s, "made-up smoke", 0, false, [&](float x, float y) {
        const float there = clampf(1.2f - 1.2f * std::sqrt(x * x + y * y), 0, 1) * rough(x, y, 4), light = 0.5f + 0.5f * rough(y, x, 6);
        return Vec4{light, light, light, smoothstep(0.05f, 0.5f, there)};
    });
    b.scorch = addPicture(s, "made-up scorch", 0, false, [&](float x, float y) {
        return Vec4{0.05f, 0.04f, 0.035f, 0.85f * smoothstep(0, 0.4f, 1 - std::sqrt(x * x + y * y) - 0.5f * rough(x, y, 9) + 0.15f)};
    });
    b.splinter = addPicture(s, "made-up splinter", 0, false, [&](float x, float y) {
        const float light = 0.3f + 0.4f * rough(x * 0.2f, y, 9);
        return Vec4{light, light * 0.7f, light * 0.45f, std::fabs(y) < 0.9f - 0.5f * std::fabs(x) ? 1.0f : 0.0f};
    });
    b.tank = addShell(s, "made-up tank", 0.3f, 1.2f, 1, true);
    b.shell = addShell(s, "made-up piece of a tank", 0.3f, 0.5f, 0.3f, false);
    b.crate = findMesh(s, "crate");
    finalize(s);
    return b;
}

void showBlasts(DynamicFrame& f, const MadeUpBlasts& b) {
    if (b.blood == kNone) return;
    // Blood on the wall and the floor of the first room.
    f.sprites.push_back(mark({0, 5.2f, 1.7f}, {1, 0, 0}, 1.6f, 0.4f, b.blood));
    f.sprites.push_back(mark({0, 3.6f, 1.1f}, {1, 0, 0}, 0.8f, 2.4f, b.blood));
    f.sprites.push_back(mark({1.6f, 4.8f, 0}, {0, 0, 1}, 1.5f, 1.1f, b.blood));
    f.sprites.push_back(mark({2.0f, 5.5f, 0}, {0, 0, 1}, 1.1f, 3.0f, b.blood));  // on the other one: darker
    f.sprites.push_back(mark({1.2f, 3.4f, 0}, {0, 0, 1}, 0.6f, 5.0f, b.blood));
    // One of each kind in the yard, some just begun and some nearly over. The last is a tank that has burst.
    const Kind kinds[] = {
        {{23, 16.6f, 0.1f}, 0.12f, 0.9f, 1.0f, 1.5f, {1, 0.8f, 0.55f, 1}},     // a rocket
        {{23, 19.2f, 0.1f}, 0.30f, 0.7f, 1.0f, 1.8f, {1, 0.75f, 0.45f, 1}},    // dynamite
        {{23, 21.5f, 0.1f}, 0.10f, 0.4f, 0.4f, 0.8f, {1, 0.7f, 0.3f, 1}},      // a small one
        {{23, 23.7f, 0.1f}, 0.70f, 0.7f, 1.1f, 1.2f, {1, 0.75f, 0.45f, 1}},    // a grenade, mostly smoke by now
        {{23, 26.0f, 0.1f}, 0.15f, 0.7f, 0.3f, 1.0f, {0.08f, 0.3f, 1, 1}},    // one of blue light
        {{16.2f, 13.5f, 0.3f}, 0.22f, 0.7f, 0.9f, 2.0f, {1, 0.75f, 0.4f, 1}},  // the tank
    };
    for (const Kind& k : kinds) f.sprites.push_back(mark({k.at.x, k.at.y, 0}, {0, 0, 1}, 2.2f * k.fire + 0.6f, k.at.y, b.scorch));
    uint32_t seed = 11;
    for (const Kind& k : kinds) {
        ParticlePlay p;
        p.at = k.at, p.age = k.age, p.seed = seed++;
        drawParticles(blastOf(b, k), p, f);
    }
    // Beside the burst tank one that is whole, and its pieces in the air.
    f.add(b.tank, Mat4::translation({14.9f, 12.6f, 0}));
    for (int i = 0; i < 5; ++i) {
        const float a = float(i) * 1.26f + 0.3f;
        f.add(b.shell, Mat4::translation(Vec3{16.2f + 0.9f * std::cos(a), 13.5f + 0.5f * std::sin(a), 0.5f + 0.35f * float(i % 3)}) * Mat4::rotationZ(a) * aboutX(a * 2));
    }
    // A crate that falls apart into boards.
    if (b.crate == kNone) return;
    for (int i = 0; i < 9; ++i) {
        const float a = float(i) * 0.7f, away = 0.25f + 0.09f * float(i);
        f.add(b.crate, Mat4::translation(Vec3{18.8f + away * std::cos(a), 13.6f + away * std::sin(a), 0.15f + 0.13f * float(i)}) * Mat4::rotationZ(a) * aboutX(0.5f * a) * Mat4::scale({0.9f, 0.2f, 0.06f}));
    }
}

}  // namespace rage
