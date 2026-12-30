#include "engine/render/effects.h"

#include "engine/render/shine.h"

#include <algorithm>

#include "engine/render/cutout.h"
#include "engine/render/draw_list.h"
#include "engine/render/look.h"

namespace rage {
namespace {

constexpr uint32_t kTile = 128, kTilesWide = 4;

// ---- Pictures ---------------------------------------------------------------------------------

uint32_t hash(uint32_t x, uint32_t y, uint32_t seed) {
    uint32_t h = x * 374761393u + y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
float cell(int x, int y, uint32_t seed) { return float(hash(uint32_t(x), uint32_t(y), seed) & 0xffff) / 65535.0f; }
float smooth(float t) { return t * t * (3 - 2 * t); }
float step(float from, float to, float v) { return smooth(clampf((v - from) / (to - from), 0, 1)); }

float noise(float x, float y, uint32_t seed) {
    const float fx = std::floor(x), fy = std::floor(y);
    const int ix = int(fx), iy = int(fy);
    const float u = smooth(x - fx), v = smooth(y - fy);
    const float a = cell(ix, iy, seed) * (1 - u) + cell(ix + 1, iy, seed) * u;
    const float b = cell(ix, iy + 1, seed) * (1 - u) + cell(ix + 1, iy + 1, seed) * u;
    return a * (1 - v) + b * v;
}
float cloud(float x, float y, uint32_t seed, int octaves = 4) {  // 0..1, around 0.5
    float sum = 0, weight = 0.5f, total = 0;
    for (int i = 0; i < octaves; ++i) {
        sum += noise(x, y, seed + uint32_t(i)) * weight, total += weight;
        x *= 2.03f, y *= 2.03f, weight *= 0.5f;
    }
    return sum / total;
}

// Colour and alpha at a place in a picture; x and y run from -1 to 1, y downwards.
Vec4 paint(EffectPicture p, float x, float y) {
    const float r = std::sqrt(x * x + y * y), angle = std::atan2(y, x);
    const uint32_t seed = 11 + uint32_t(p) * 17;
    const float inside = step(1.0f, 0.86f, std::max(std::fabs(x), std::fabs(y)));  // nothing reaches the edge
    auto gray = [&](float shade, float alpha) { return Vec4{shade, shade, shade, clampf(alpha, 0, 1) * inside}; };
    switch (p) {
    case EffectPicture::Smoke0:
    case EffectPicture::Smoke1:
    case EffectPicture::Smoke2: {
        const float n = cloud(x * 2.2f + 7, y * 2.2f + 3, seed), fine = cloud(x * 5 + 1, y * 5 + 9, seed + 5);
        const float body = step(0.95f, 0.15f, r + (n - 0.5f) * 0.9f);
        return gray(0.72f + 0.45f * (fine - 0.5f) - 0.14f * y, body * (0.35f + 0.65f * step(0.25f, 0.7f, fine)));
    }
    case EffectPicture::Soft: return gray(1, step(0.95f, 0.0f, r));
    case EffectPicture::Splash0:
    case EffectPicture::Splash1: {
        // An uneven blot with runs outwards and drops around it.
        const float rays = std::pow(noise((angle + kPi) * 2.4f, 3, seed), 3.0f) * 0.55f;
        const float edge = 0.30f + rays + 0.12f * (cloud(x * 4, y * 4, seed) - 0.5f);
        float a = step(edge + 0.05f, edge - 0.04f, r);
        for (uint32_t i = 0; i < 14; ++i) {
            const float t = cell(int(i), 1, seed) * 2 * kPi, d = 0.35f + 0.5f * cell(int(i), 2, seed);
            const float size = 0.02f + 0.055f * cell(int(i), 3, seed);
            const float dx = x - d * std::cos(t), dy = y - d * std::sin(t);
            a = std::max(a, step(size + 0.02f, size - 0.01f, std::sqrt(dx * dx + dy * dy)));
        }
        return gray(0.75f + 0.25f * cloud(x * 5, y * 5, seed + 3), a);
    }
    case EffectPicture::Drop: return gray(1, step(0.75f, 0.45f, std::sqrt(x * x * 1.6f + y * y * 0.7f)));
    case EffectPicture::Mist: return gray(1, step(0.95f, 0.05f, r) * step(0.35f, 0.75f, cloud(x * 6, y * 6, seed)));
    case EffectPicture::Flame0:
    case EffectPicture::Flame1:
    case EffectPicture::Flame2: {
        // Wide below, licking upwards.
        const float up = 0.5f - 0.5f * y;  // 0 at the bottom
        const float sway = (noise(up * 3, 2, seed) - 0.5f) * 0.7f * up;
        const float width = 0.62f * std::pow(clampf(1 - up, 0, 1), 0.65f) * step(0.02f, 0.22f, up) + 0.02f;
        const float n = cloud(x * 3 + 5, y * 2.2f + 5, seed + 2);
        const float d = std::fabs(x + sway) / width + (n - 0.5f) * 1.1f;
        const float a = step(1.05f, 0.35f, d) * step(0.02f, 0.16f, up) * step(1.0f, 0.8f, up);
        const float heat = clampf(1.25f - d * 0.8f - up * 0.55f, 0, 1);
        return {1, 0.22f + 0.70f * heat, 0.03f + 0.5f * heat * heat, a * inside};
    }
    case EffectPicture::Flash: {
        const float spikes = 0.24f + 0.62f * std::pow(std::fabs(std::cos(angle * 2.5f + 0.4f)), 6.0f) * (0.5f + 0.5f * noise(angle * 3 + 9, 1, seed));
        const float a = std::max(step(spikes, spikes * 0.2f, r), step(0.6f, 0, r) * 0.8f);
        return {1, 0.82f + 0.18f * step(0.4f, 0, r), 0.45f + 0.5f * step(0.35f, 0, r), a * inside};
    }
    case EffectPicture::Hole: {
        const float edge = 0.30f + 0.10f * (noise(angle * 3 + 12, 1, seed) - 0.5f);
        const float dark = step(edge + 0.06f, edge - 0.10f, r);
        const float chips = step(0.80f, 0.35f, r + (cloud(x * 5, y * 5, seed) - 0.5f) * 0.7f);
        return gray(0.55f * (1 - dark) + 0.02f, std::max(dark * 0.95f, chips * 0.6f));
    }
    case EffectPicture::Scorch: return gray(1, step(0.98f, 0.1f, r + (cloud(x * 3, y * 3, seed) - 0.5f) * 0.6f) * 0.9f);
    case EffectPicture::Spark: return {1, 0.9f, 0.7f, step(0.9f, 0.05f, std::sqrt(x * x * 3 + y * y)) * inside};
    case EffectPicture::Shade: return gray(1, step(0.86f, 0.5f, std::pow(x * x * x * x + y * y * y * y, 0.25f)));  // half dark at 0.68: kShadeSize
    }
    return {};
}

Vec4 fade(Vec4 c, float a) { return {c.x, c.y, c.z, c.w * a}; }

}  // namespace

Vec4 effectRect(EffectPicture p) {
    const float s = 1.0f / float(kTilesWide);
    return {float(uint32_t(p) % kTilesWide) * s, float(uint32_t(p) / kTilesWide) * s, s, s};
}

Texture effectPictures() {
    const uint32_t wide = kTile * kTilesWide;
    std::vector<uint8_t> px(size_t(wide) * wide * 4);
    for (uint32_t y = 0; y < wide; ++y)
        for (uint32_t x = 0; x < wide; ++x) {
            const EffectPicture p = EffectPicture(y / kTile * kTilesWide + x / kTile);
            const Vec4 c = paint(p, (float(x % kTile) + 0.5f) / float(kTile) * 2 - 1, (float(y % kTile) + 0.5f) / float(kTile) * 2 - 1);
            uint8_t* to = &px[(size_t(y) * wide + x) * 4];
            const float v[4] = {c.x, c.y, c.z, c.w};
            for (int k = 0; k < 4; ++k) to[k] = uint8_t(clampf(v[k], 0, 1) * 255 + 0.5f);
        }
    return makeTextureRGBA8("effects", wide, wide, std::move(px));
}

// ---- Effects ----------------------------------------------------------------------------------

float Effects::random(float lo, float hi) {
    random_ ^= random_ << 13, random_ ^= random_ >> 17, random_ ^= random_ << 5;
    return lo + (hi - lo) * float(random_ & 0xffffff) / float(0x1000000);
}

Vec3 Effects::randomDirection() {
    const float z = random(-1, 1), a = random(0, 2 * kPi), r = std::sqrt(std::max(0.0f, 1 - z * z));
    return {r * std::cos(a), r * std::sin(a), z};
}

void Effects::add(const Particle& p) {
    if (!isFinite(p.position) || !isFinite(p.velocity)) return;
    if (particles_.size() >= kMostParticles) particles_.pop_front();
    particles_.push_back(p);
}

void Effects::mark(EffectPicture picture, Vec3 at, Vec3 normal, float meters, Vec4 color) {
    const Vec3 n = normalize(normal);
    if (!isFinite(at) || !isFinite(n) || lengthSq(n) < 0.5f) return;
    if (marks_.size() >= kMostMarks) marks_.pop_front();
    Sprite s;
    s.position = at, s.normal = n;
    s.size = meters * unit_, s.turn = random(0, 2 * kPi);
    s.color = color, s.rect = effectRect(picture);
    marks_.push_back(s);
}

void Effects::muzzle(Vec3 tip, Vec3 direction) {
    const float m = unit_;
    const Vec3 d = normalize(direction, {1, 0, 0});
    Particle flash;
    flash.picture = EffectPicture::Flash;
    flash.position = tip + d * (0.05f * m), flash.velocity = d * (0.5f * m);
    flash.life = 0.05f, flash.size = random(0.22f, 0.32f) * m, flash.turn = random(0, 2 * kPi);
    flash.color = {3, 2.4f, 1.4f, 1}, flash.glow = 1;
    add(flash);
    for (int i = 0; i < 4; ++i) {
        Particle s;
        s.picture = EffectPicture(int(EffectPicture::Smoke0) + i % 3);
        s.position = tip + d * (random(0.02f, 0.12f) * m);
        s.velocity = d * (random(0.5f, 2.2f) * m) + randomDirection() * (0.15f * m) + Vec3{0, 0, 0.25f * m};
        s.life = random(0.5f, 1.1f), s.size = random(0.05f, 0.09f) * m, s.grow = random(0.25f, 0.4f) * m;
        s.turn = random(0, 2 * kPi), s.spin = random(-1, 1), s.drag = 3.5f, s.fadeIn = 0.08f;
        s.color = {light.x * 1.1f, light.y * 1.15f, light.z * 1.25f, 0.28f};
        add(s);
    }
}

void Effects::impact(Vec3 at, Vec3 normal) {
    const float m = unit_;
    const Vec3 n = normalize(normal, {0, 0, 1});
    mark(EffectPicture::Hole, at, n, random(0.09f, 0.13f), {0.5f, 0.45f, 0.4f, 1});
    for (int i = 0; i < 5; ++i) {
        Particle s;
        s.picture = EffectPicture::Spark;
        s.position = at + n * (0.02f * m), s.velocity = (n * random(1.5f, 4) + randomDirection() * 2.2f) * m;
        s.life = random(0.1f, 0.3f), s.size = 0.02f * m, s.stretch = 0.03f, s.gravity = 9.8f * m;
        s.color = {4, 2.6f, 1.2f, 1}, s.glow = 1;
        add(s);
    }
    for (int i = 0; i < 4; ++i) dust(at + n * (0.05f * m), (n * random(0.5f, 1.8f) + randomDirection() * 0.35f) * m, random(0.12f, 0.2f));
}

void Effects::dust(Vec3 at, Vec3 velocity, float meters) {
    Particle s;
    s.picture = EffectPicture(int(EffectPicture::Smoke0) + int(random(0, 2.99f)));
    s.position = at, s.velocity = velocity;
    s.life = random(0.7f, 1.3f) * (0.7f + meters), s.size = meters * unit_, s.grow = meters * 1.5f * unit_;
    s.turn = random(0, 2 * kPi), s.spin = random(-0.6f, 0.6f), s.drag = 2.5f, s.fadeIn = 0.1f;
    s.color = {light.x, light.y * 0.85f, light.z * 0.68f, 0.6f};
    add(s);
}

void Effects::blood(Vec3 at, Vec3 direction) {
    const float m = unit_;
    const Vec3 d = normalize(direction, {0, 0, 1});
    for (int i = 0; i < 3; ++i) {
        Particle s;
        s.picture = EffectPicture::Mist;
        s.position = at, s.velocity = (d * random(0.4f, 1.4f) + randomDirection() * 0.3f) * m;
        s.life = random(0.25f, 0.5f), s.size = random(0.12f, 0.2f) * m, s.grow = 0.6f * m, s.turn = random(0, 2 * kPi);
        s.drag = 3, s.color = {0.22f, 0.008f, 0.006f, 0.8f};
        add(s);
    }
    for (int i = 0; i < 9; ++i) {
        Particle s;
        s.picture = EffectPicture::Drop;
        s.position = at, s.velocity = (d * random(0.8f, 3) + randomDirection() * 1.1f + Vec3{0, 0, 0.8f}) * m;
        s.life = random(0.35f, 0.7f), s.size = random(0.015f, 0.04f) * m, s.stretch = 0.03f, s.gravity = 9.8f * m;
        s.color = {0.16f, 0.004f, 0.003f, 0.95f};
        add(s);
    }
}

void Effects::bloodMark(Vec3 at, Vec3 normal, float meters) {
    mark(random(0, 1) < 0.5f ? EffectPicture::Splash0 : EffectPicture::Splash1, at, normal, meters, {0.11f, 0.004f, 0.003f, 0.92f});
}

void Effects::explosion(Vec3 at, float meters) {
    const float m = unit_ * meters;
    Particle ball;
    ball.picture = EffectPicture::Soft;
    ball.position = at, ball.life = 0.18f, ball.size = 1.2f * m, ball.grow = 5 * m;
    ball.color = {5, 3, 1.2f, 0.9f}, ball.glow = 1;
    add(ball);
    for (int i = 0; i < 14; ++i) {
        Particle s;
        s.picture = EffectPicture(int(EffectPicture::Smoke0) + i % 3);
        const Vec3 d = randomDirection();
        s.position = at + d * (0.2f * m), s.velocity = (d + Vec3{0, 0, 0.5f}) * (random(0.8f, 2) * m);
        s.turn = random(0, 2 * kPi), s.spin = random(-1, 1), s.drag = 2.8f;
        if (i < 7) {
            s.life = random(0.25f, 0.5f), s.size = 0.5f * m, s.grow = 1.2f * m;
            s.color = {3, 1.1f, 0.25f, 0.8f}, s.glow = 0.8f;
        } else {
            s.life = random(1.5f, 2.8f), s.size = 0.5f * m, s.grow = 0.5f * m, s.fadeIn = 0.12f;
            s.color = {light.x * 0.3f, light.y * 0.28f, light.z * 0.27f, 0.7f};
        }
        add(s);
    }
    for (int i = 0; i < 12; ++i) {
        Particle s;
        s.picture = EffectPicture::Spark;
        s.position = at, s.velocity = (randomDirection() + Vec3{0, 0, 0.6f}) * (random(2, 5) * m);
        s.life = random(0.4f, 1), s.size = 0.03f * m, s.stretch = 0.04f, s.gravity = 9.8f * unit_, s.drag = 0.8f;
        s.color = {4, 2, 0.6f, 1}, s.glow = 1;
        add(s);
    }
    mark(EffectPicture::Scorch, at, {0, 0, 1}, meters * 1.3f, {0.012f, 0.01f, 0.009f, 0.85f});
}

int Effects::startFire(Vec3 at, float meters) {
    fires_.push_back({nextFire_, at, std::max(0.05f, meters)});
    return nextFire_++;
}
void Effects::moveFire(int fire, Vec3 at) {
    for (Fire& f : fires_)
        if (f.id == fire) f.at = at;
}
void Effects::stopFire(int fire) {
    fires_.erase(std::remove_if(fires_.begin(), fires_.end(), [&](const Fire& f) { return f.id == fire; }), fires_.end());
}

void Effects::burn(Fire& f, float dt) {
    f.owed = std::min(f.owed + dt * 36, 8.0f);
    for (; f.owed >= 1; f.owed -= 1) {
        const float m = unit_ * f.meters, a = random(0, 2 * kPi), r = std::sqrt(random(0, 1)) * 0.6f * m;
        Particle s;
        s.position = f.at + Vec3{r * std::cos(a), r * std::sin(a), random(0.35f, 0.6f) * m};
        const float kind = random(0, 1);
        if (kind < 0.68f) {
            s.picture = EffectPicture(int(EffectPicture::Flame0) + int(random(0, 2.99f)));
            s.velocity = Vec3{0, 0, random(1.2f, 2.2f) * m};
            s.life = random(0.4f, 0.75f), s.size = random(1, 1.6f) * m, s.grow = -0.7f * m, s.turn = random(-0.25f, 0.25f), s.fadeIn = 0.2f;
            s.color = {2.4f, 1.7f, 1.1f, 0.75f}, s.glow = 0.85f;
        } else if (kind < 0.85f) {
            s.picture = EffectPicture(int(EffectPicture::Smoke0) + int(random(0, 2.99f)));
            s.position.z += 1.1f * m, s.velocity = Vec3{random(-0.2f, 0.2f), random(-0.2f, 0.2f), random(1.6f, 2.4f)} * m;
            s.life = random(1.3f, 2.4f), s.size = 0.8f * m, s.grow = 0.9f * m, s.turn = random(0, 2 * kPi), s.spin = random(-0.6f, 0.6f), s.fadeIn = 0.25f;
            s.color = {light.x * 0.22f, light.y * 0.2f, light.z * 0.2f, 0.4f};
        } else {
            s.picture = EffectPicture::Spark;
            s.velocity = Vec3{random(-0.7f, 0.7f), random(-0.7f, 0.7f), random(2, 4)} * m;
            s.life = random(0.5f, 1.2f), s.size = 0.035f * unit_, s.stretch = 0.02f;
            s.color = {4, 1.8f, 0.5f, 1}, s.glow = 1;
        }
        add(s);
    }
}

void Effects::update(float dt) {
    if (!(dt > 0)) return;
    dt = std::min(dt, 0.25f);
    for (Fire& f : fires_) burn(f, dt);
    for (Particle& p : particles_) {
        p.age += dt;
        p.velocity = p.velocity * std::exp(-p.drag * dt) - Vec3{0, 0, p.gravity * dt};
        p.position += p.velocity * dt;
        p.size = std::max(0.0f, p.size + p.grow * dt);
        p.turn += p.spin * dt;
    }
    particles_.erase(std::remove_if(particles_.begin(), particles_.end(), [](const Particle& p) { return p.age >= p.life; }), particles_.end());
}

void Effects::draw(DynamicFrame& frame) const {
    frame.sprites.insert(frame.sprites.end(), marks_.begin(), marks_.end());
    for (const Particle& p : particles_) {
        const float t = p.age / p.life;
        Sprite s;
        s.position = p.position, s.size = p.size, s.turn = p.turn;
        s.stretch = p.velocity * p.stretch;
        const float in = p.fadeIn > 0 ? clampf(t / p.fadeIn, 0, 1) : 1;
        s.color = fade(p.color, in * (1 - t * t)), s.glow = p.glow;
        s.rect = effectRect(p.picture);
        frame.sprites.push_back(s);
    }
}

void Effects::clear() { particles_.clear(), marks_.clear(), fires_.clear(); }

// ---- For renderers ------------------------------------------------------------------------------

// What one walks on lies up to a hand's breadth below the ground one sees. So what lies on it is brought nearer to the eye, each
// point on its own line of sight: it stays where it is in the picture.
constexpr float kOverGround = 26, kShadowOverGround = 5;  // tyres stand in a shadow

void sidesOnSurface(const Sprite& s, Vec3& x, Vec3& y) {
    const float half = s.size * 0.5f, high = half * s.aspect, c = std::cos(s.turn), n = std::sin(s.turn);
    const Vec3 a = normalize(cross(std::fabs(s.normal.z) < 0.9f ? Vec3{0, 0, 1} : Vec3{0, 1, 0}, s.normal), {1, 0, 0});
    const Vec3 b = cross(s.normal, a);
    x = (a * c + b * n) * half, y = (b * c - a * n) * high;
    const Vec3 along = s.stretch - s.normal * dot(s.stretch, s.normal);
    const float l = length(along);
    if (l > 1e-6f) y = along * (0.5f + high / l), x = cross(y, s.normal) * (half / length(y));
}

// What Sprite::soft is where nothing is said (guess: about the middle of what the game's particles say), and what is
// too small to be worth it, both in units.
constexpr float kUsualSoft = 10, kSmallSprite = 6;

namespace {

constexpr float kWorthCutting = 0.06f;  // height in the picture; smaller ones cost little as they are
constexpr float kNotTooBright = 2.5f;   // PictureUse knows what is too dark to be seen, but not of what is made brighter still

// One quad, or if it is large only those parts of it where its picture shows something. Returns how many were made.
uint32_t addQuad(SpriteQuads& out, const SpriteVertex (&v)[4], const PictureUse* use, float high) {
    const auto whole = [&] { return out.vertices.insert(out.vertices.end(), v, v + 4), 1u; };
    const Vec4& c = v[0].color;
    if (!use || !(high > kWorthCutting) || std::max({c.x, c.y, c.z}) > kNotTooBright) return whole();
    const Vec2 o = v[0].uv, across{v[1].uv.x - o.x, v[1].uv.y - o.y}, down{v[2].uv.x - o.x, v[2].uv.y - o.y};
    const float slack = 1e-4f;
    // The picture has to lie straight on it, upright or on its side.
    if (std::fabs(v[3].uv.x - o.x - across.x - down.x) > slack || std::fabs(v[3].uv.y - o.y - across.y - down.y) > slack) return whole();
    const bool upright = std::fabs(across.y) < slack && std::fabs(down.x) < slack, lies = std::fabs(across.x) < slack && std::fabs(down.y) < slack;
    if (upright == lies) return whole();
    const std::vector<Vec4>* pieces = use->pieces(o, v[3].uv);
    if (!pieces) return whole();
    const float lengthS = upright ? across.x : across.y, lengthT = upright ? down.y : down.x;
    if (std::fabs(lengthS) < slack || std::fabs(lengthT) < slack) return whole();
    for (const Vec4& r : *pieces) {
        const float s0 = ((upright ? r.x : r.y) - (upright ? o.x : o.y)) / lengthS, s1 = s0 + (upright ? r.z : r.w) / lengthS;
        const float t0 = ((upright ? r.y : r.x) - (upright ? o.y : o.x)) / lengthT, t1 = t0 + (upright ? r.w : r.z) / lengthT;
        for (int k = 0; k < 4; ++k) {
            const float s = k & 1 ? std::max(s0, s1) : std::min(s0, s1), t = k & 2 ? std::max(t0, t1) : std::min(t0, t1);
            const auto at = [&](const auto& a, const auto& b, const auto& c, const auto& d) { return (a * (1 - s) + b * s) * (1 - t) + (c * (1 - s) + d * s) * t; };
            out.vertices.push_back({at(v[0].position, v[1].position, v[2].position, v[3].position), {o.x + across.x * s + down.x * t, o.y + across.y * s + down.y * t},
                                    at(v[0].color, v[1].color, v[2].color, v[3].color), v[0].glow});
        }
    }
    return uint32_t(pieces->size());
}

}  // namespace

void buildSprites(const std::vector<Sprite>& sprites, const std::vector<Material>& materials, const Mat4& view,
                  const Mat4& viewProjection, Vec3 eye, float nearPlane, SpriteQuads& out, const RenderQuality& quality, float fovY) {
    out.vertices.clear(), out.decals.clear(), out.glows.clear(), out.sprites.clear();
    if (sprites.empty()) return;
    const Vec3 right{view.at(0, 0), view.at(0, 1), view.at(0, 2)}, up{view.at(1, 0), view.at(1, 1), view.at(1, 2)};
    const Vec3 back{view.at(2, 0), view.at(2, 1), view.at(2, 2)};
    const Frustum frustum = Frustum::fromViewProjection(viewProjection);
    const float wide = std::tan(fovY * 0.5f);
    std::vector<std::pair<float, uint32_t>> order;  // distance along the view, number
    for (int pass = 0; pass < 2; ++pass) {
        order.clear();
        size_t shadows = 0;
        for (uint32_t i = 0; i < sprites.size(); ++i) {
            const Sprite& s = sprites[i];
            if ((lengthSq(s.normal) > 0 && !s.inAir) != (pass == 0)) continue;
            if (s.material != kNone && (s.material >= materials.size() || materials[s.material].albedoTexture == kNone)) continue;
            if (s.shadow && (pass || (!quality.shadows && !s.over) || shadows >= kShadowRoom)) continue;
            const float reach = s.size * 0.71f * std::max(1.0f, s.aspect) + length(s.stretch) * 0.5f;
            if (!isFinite(s.position) || !std::isfinite(reach) || !(s.size > 0) || !(s.aspect > 0) || !(s.color.w > 0)) continue;
            Aabb box;
            box.add(s.position - Vec3{reach, reach, reach}), box.add(s.position + Vec3{reach, reach, reach});
            if (!frustum.intersects(box)) continue;
            const float away = dot(eye - s.position, back);
            // What fills the picture is what costs, and up close it only blinds.
            if (pass && !s.onLens && s.size * std::max(1.0f, s.aspect) > quality.particleSize * wide * std::max(away, 0.0f) * 2) continue;
            shadows += s.shadow;
            order.push_back({away, i});
        }
        // Shadows first: marks are on the ground, too.
        if (shadows) std::stable_partition(order.begin(), order.end(), [&](const auto& o) { return sprites[o.second].shadow; });
        // The farthest and the oldest have to go first.
        const size_t most = pass ? quality.particles : quality.marks;
        if (pass) std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        if (order.size() - shadows > most) order.erase(order.begin() + long(shadows), order.end() - long(most));
        std::vector<SpriteBatch>& batches = pass ? out.sprites : out.decals;
        for (const auto& [distance, i] : order) {
            const Sprite& s = sprites[i];
            Vec3 x, y, at = s.position;  // half of the sides, to the right and up
            float alpha = s.color.w;
            const float half = s.size * 0.5f, high = half * s.aspect, c = std::cos(s.turn), n = std::sin(s.turn);
            if (pass == 0) {
                sidesOnSurface(s, x, y);
                // In front of its surface, also where depth is coarse.
                const float far = length(eye - at);
                at += s.normal * (nearPlane * 0.1f) + (eye - at) * std::min(0.5f, 0.002f + nearPlane * 0.1f / std::max(far, nearPlane));
            } else {
                if (s.inAir) sidesOnSurface(s, x, y);
                else x = (right * c + up * n) * half, y = (up * c - right * n) * high;
                const Vec3 along = s.stretch - back * dot(s.stretch, back);
                const float l = length(along);
                if (l > 1e-6f && !s.inAir) {
                    y = along * (0.5f + high / l), x = cross(y, back) * (half / std::max(1e-9f, length(y)));
                }
                // Fades between one size and a quarter of it.
                if (!s.onLens) alpha *= clampf((distance - nearPlane - half * 0.5f) / (half * 1.5f), 0, 1);
                if (alpha <= 0) continue;
            }
            const uint32_t quad = uint32_t(out.quads());
            const bool soft = pass && quality.softSmoke && !s.onLens && s.size > kSmallSprite && s.material != kNone && materials[s.material].softDepth > 0 && !materials[s.material].filter;
            const float softDepth = !soft ? 0 : s.soft > 0 ? s.soft : kUsualSoft;
            if (batches.empty() || batches.back().material != s.material || batches.back().softDepth != softDepth) batches.push_back({s.material, quad, 0, s.material != kNone && materials[s.material].filter, softDepth, s.material != kNone ? materials[s.material].glare : Glare::None});
            const size_t row = s.over && pass == 0 ? size_t(std::sqrt(float(s.over->size())) + 0.5f) : 0;
            const bool lies = row > 1 && row * row == s.over->size();
            Vec4 color = s.encoded ? s.color : screenColor(s.color);
            color.w = std::min(alpha, 1.0f);
            for (size_t cell = 0; lies && cell < (row - 1) * (row - 1); ++cell) {
                if (cell < 32 && s.gaps >> cell & 1) continue;
                ++batches.back().count;
                for (size_t k = 0; k < 4; ++k) {
                    const size_t i = cell % (row - 1) + (k & 1), j = cell / (row - 1) + k / 2;
                    const Vec3 p = (*s.over)[j * row + i];
                    const float u = float(i) / float(row - 1), v = float(j) / float(row - 1), far = length(eye - p);
                    out.vertices.push_back({p + s.normal * (nearPlane * 0.1f) + (eye - p) * std::min(0.5f, 0.004f + (s.shadow ? kShadowOverGround : kOverGround) / std::max(far, nearPlane)),
                                            {s.rect.x + s.rect.z * u, s.rect.y + s.rect.w * v}, color, clampf(s.glow, 0, 1)});
                }
            }
            if (lies && !batches.back().count) batches.pop_back();
            if (lies) continue;
            SpriteVertex corners[4];
            for (int k = 0; k < 4; ++k) {
                const float u = k & 1 ? 1.0f : 0.0f, v = k & 2 ? 1.0f : 0.0f;
                corners[k] = {at + x * (u * 2 - 1) - y * (v * 2 - 1), {s.rect.x + s.rect.z * u, s.rect.y + s.rect.w * v}, color, clampf(s.glow, 0, 1)};
            }
            batches.back().count += addQuad(out, corners, s.material != kNone ? materials[s.material].use.get() : nullptr, std::max(length(x), length(y)) / (wide * std::max(distance, nearPlane)));
            if (!batches.back().count) batches.pop_back();  // nothing of it shows; renderers are not to draw nothing
        }
    }
}

void addGlows(const std::vector<Glow>& still, const std::vector<Glow>& moving, const std::vector<Material>& materials,
              const Mat4& view, const Mat4& viewProjection, Vec3 eye, SpriteQuads& out) {
    const Vec3 right{view.at(0, 0), view.at(0, 1), view.at(0, 2)}, up{view.at(1, 0), view.at(1, 1), view.at(1, 2)};
    const Vec3 back{view.at(2, 0), view.at(2, 1), view.at(2, 2)};
    const Frustum frustum = Frustum::fromViewProjection(viewProjection);
    std::vector<std::pair<float, const Glow*>> order;
    for (const std::vector<Glow>* list : {&still, &moving})
        for (const Glow& g : *list) {
            Aabb box;
            for (Vec3 p : {g.from, g.to}) box.add(p - Vec3{1, 1, 1} * (g.half * 1.5f)), box.add(p + Vec3{1, 1, 1} * (g.half * 1.5f));
            const float away = distanceTo(box, eye);
            if (g.material >= materials.size() || materials[g.material].albedoTexture == kNone || !(g.half > away * kMinDrawSize) || !(g.color.w > 0) || !frustum.intersects(box)) continue;
            order.push_back({length((g.from + g.to) * 0.5f - eye), &g});
        }
    std::stable_sort(order.begin(), order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& entry : order) {
        const Glow& g = *entry.second;
        const Material& m = materials[g.material];
        const Vec3 along = g.to - g.from;
        const bool line = lengthSq(along) > 0;
        const Vec3 axis = normalize(along);
        const uint32_t quad = uint32_t(out.quads());
        if (out.glows.empty() || out.glows.back().material != g.material) out.glows.push_back({g.material, quad, 0, false, m.softDepth, m.glare});
        SpriteVertex corners[4];
        for (int k = 0; k < 4; ++k) {
            const float side = k & 1 ? 1.0f : -1.0f;
            const Vec3 end = k & 2 ? g.to : g.from;
            // A beam gets thinner the more one looks along it.
            const Vec3 at = line ? end + cross(axis, normalize(end - eye)) * (g.half * side)
                                 : end + right * (g.half * side) + up * (k & 2 ? -g.half : g.half);
            Vec4 color = g.color;
            if (m.nearFade > 0) color.w *= clampf(std::fabs(dot(eye - at, back)) * m.nearFade, 0, 1);
            corners[k] = {at, g.uv[k], color, m.glow};
        }
        out.glows.back().count += addQuad(out, corners, m.use.get(), g.half / std::max(entry.first, 1e-3f));
        if (!out.glows.back().count) out.glows.pop_back();
    }
}

// ---- Water --------------------------------------------------------------------------------------

Vec2 swayNow(Vec3 at, float time) {
    const float t = time * (2 * kPi / float(kPictureSeconds)), along = at.x * 0.011f + at.y * 0.007f;
    const float gust = 0.6f + 0.4f * std::sin(t * 70 - along * 0.3f);
    const float a = std::sin(t * 310 - along) * 0.35f * gust, b = std::sin(t * 790 - along * 2.3f) * 0.15f * gust;
    return {a * 0.8f - b * 0.6f, a * 0.6f + b * 0.8f};
}

Vec4 shadeWater(const Material& m, const Environment& env, Vec3 at, Vec3 eye, float time, const WaterPlace& place, float mirrors) {
    // Direction, waves per ripple length, height of the slope, and how often it comes by in kPictureSeconds. Must match Shaders.metal.
    static const float waves[4][5] = {{0.80f, 0.60f, 1.00f, 0.100f, 175}, {-0.55f, 0.84f, 1.73f, 0.090f, 255},
                                      {0.25f, -0.97f, 3.10f, 0.085f, 366}, {-0.92f, -0.39f, 5.30f, 0.070f, 493}};
    const Vec3 toEye = eye - at;
    const float distance = length(toEye);
    // Ripples smaller than a pixel would only flicker.
    const float calm = 1 / (1 + distance / (30 * m.water));
    float gx = 0, gy = 0, foam = 0, white = 1;
    if (place.texture) {
        // Large slow waves and small ones, and foam between them in scale.
        const auto seen = [&](const Vec4& w, float dx, float dy) {
            return place.texture({place.uv.x * w.x + time * w.z + dx, place.uv.y * w.y + time * w.w + dy}, {w.x, w.y});
        };
        const Vec4 a = seen(m.waterWaves[0], 0, 0), b = seen(m.waterWaves[1], 0, 0);
        const float steep = 1.2f + 3 * place.churns;
        gx = (a.x + b.x - 1) * steep, gy = (a.y + b.y - 1) * steep;
        if (place.foam > 0) {
            const Vec4 f = seen(m.waterWaves[2], gx * 0.03f, gy * 0.03f);
            foam = clampf(f.z * 1.6f, 0, 1) * place.foam, white = 0.6f + 1.2f * f.w;
        }
    } else {
        for (const float* w : waves) {
            const float s = std::cos((at.x * w[0] + at.y * w[1]) * w[2] * 2 * kPi / m.water + time * w[4] * 2 * kPi / float(kPictureSeconds)) * w[3] * calm;
            gx += w[0] * s, gy += w[1] * s;
        }
    }
    for (size_t i = 0; i < place.ringCount; ++i) {
        const Vec4& r = place.rings[i];
        const float dx = at.x - r.x, dy = at.y - r.y, d = std::sqrt(dx * dx + dy * dy), from = (d - r.z) * 0.08f;
        const float s = r.w * std::sin(from * 4.5f) * std::exp(-from * from) / std::max(d, 1.0f);
        gx += dx * s, gy += dy * s;
    }
    const Vec3 n = normalize({-gx, -gy, 1}), v = toEye * (1 / std::max(distance, 1e-6f));
    const float facing = clampf(std::fabs(dot(n, v)), 0, 1);
    const float mirror = 0.04f + 0.96f * std::pow(1 - facing, 5.0f);
    const Vec3 half = normalize(v + normalize(-env.sunDirection));
    const float glint = std::pow(clampf(dot(n, half), 0, 1), 300.0f) * calm;
    // Higher up the sky is brighter than what stands around the water.
    const float up = clampf(2 * dot(n, v) * n.z - v.z, 0, 1);
    const Vec4 below = screenColor(m.baseColor);
    // The side of a wave that leans away from the eye shows more of what is above, the near side less.
    const float relief = clampf(1 - 0.8f * (gx * v.x + gy * v.y), 0.4f, 2);
    Vec3 shown = screenColor(m.reflection) * (0.75f + 0.5f * up);
    if (mirrors > 0 && m.waterAround < env.around.size()) shown = lerp(shown, lookAround(env.around[m.waterAround], n * (2 * dot(n, v)) - v, m.waterRough), std::min(mirrors, 1.0f));
    Vec3 c = lerp({below.x, below.y, below.z}, shown, mirror) * relief + env.sunColor * glint;
    // Foam is as bright as what is around it.
    c = lerp(c, screenColor(m.reflection) * white, foam);
    return {c.x, c.y, c.z, clampf(m.baseColor.w + (1 - m.baseColor.w) * mirror + glint + foam, 0, 1) * place.covers};
}

void showWater(Scene& s, Vec3 middle) {
    Material m;
    m.name = "pond";
    m.unlit = true, m.twoSided = true;
    m.alphaMode = AlphaMode::Blend;
    m.water = 1.2f * s.unitsPerMeter;
    m.baseColor = {0.05f, 0.09f, 0.08f, 0.7f};
    m.reflection = {0.35f, 0.42f, 0.5f};
    Mesh mesh;
    mesh.name = "pond";
    for (int i = 0; i < 4; ++i) {
        Vertex v;
        v.position = middle + Vec3{i & 1 ? 1.5f : -1.5f, i & 2 ? -1.0f : 1.0f, 0} * s.unitsPerMeter;
        v.color[0] = v.color[1] = v.color[2] = 0;
        v.normal = {0, 0, 1}, v.tangent = {1, 0, 0, 1};
        mesh.vertices.push_back(v);
    }
    mesh.indices = {0, 2, 1, 1, 2, 3};
    Submesh u;
    u.indexCount = 6, u.material = uint32_t(s.materials.size());
    mesh.submeshes.push_back(u);
    s.materials.push_back(m);
    s.instances.push_back({uint32_t(s.meshes.size()), {}});
    s.meshes.push_back(std::move(mesh));
    finalize(s);
}

uint32_t showWounded(Scene& s) {
    const uint32_t from = findMesh(s, "glazed box");
    if (from == kNone) return kNone;
    const uint32_t first = uint32_t(s.meshes.size());
    Mesh m = s.meshes[from];
    m.name = "hurt box", m.skin.assign(m.vertices.size(), VertexSkin());
    for (VertexSkin& k : m.skin) k.weights[0] = 255;
    s.meshes.push_back(m);
    m.name = "hurt box, stained";
    for (Submesh& u : m.submeshes) {
        Material stained = s.materials[u.material];
        stained.name += ", stained", stained.baseColor = {0.6f, 0.02f, 0.01f, 1};
        u.material = uint32_t(s.materials.size());
        s.materials.push_back(stained);
    }
    s.meshes.push_back(std::move(m));
    finalize(s);
    return first;
}

void showWounded(DynamicFrame& f, uint32_t mesh, Vec3 at) {
    if (mesh == kNone) return;
    const PaletteMatrix still;
    DynamicInstance& i = f.add(mesh, Mat4::translation(at) * Mat4::rotationZ(0.4f));
    f.pose(i, &still, 1);
    i.firstWound = uint32_t(f.wounds.size()), i.woundCount = 2;
    f.wounds.insert(f.wounds.end(), {{-0.5f, 0.1f, 0.7f, 0.3f}, {-0.3f, -0.5f, 0.3f, 0.25f}});
    DynamicInstance twin = i;
    twin.mesh = mesh + 1, twin.wounded = true;
    f.world.push_back(twin);
}

MovingPicture showFilm(Scene& s, const char* name, bool copies) {
    MovingPicture film;
    for (uint32_t i = 0; i < s.textures.size() && film.texture == kNone; ++i)
        if (s.textures[i].name == name && s.textures[i].format == TextureFormat::RGBA8 && !s.textures[i].mips.empty()) film.texture = i;
    if (film.texture == kNone) return film;
    Texture& t = s.textures[film.texture];
    // Films have no smaller copies of their pictures.
    if (!copies) t.data.resize(size_t(t.width) * t.height * 4), t.mips.resize(1);
    // The picture that is there on its head and in other colours: nobody takes it for the one of the level.
    auto pixels = std::make_shared<std::vector<uint8_t>>(t.data.size());
    for (const auto& mip : t.mips)
        for (size_t p = 0, n = mip.size / 4; p < n; ++p) {
            const uint8_t* from = &t.data[mip.offset + (n - 1 - p) * 4];
            uint8_t* to = &(*pixels)[mip.offset + p * 4];
            to[0] = uint8_t(255 - from[1]), to[1] = from[2], to[2] = from[0], to[3] = 255;
        }
    film.pixels = std::move(pixels), film.stamp = 1;
    return film;
}

void showEffects(DynamicFrame& frame, Vec3 at, float m) {
    Effects e(m, 7);
    e.startFire(at + Vec3{0, -1.4f, 0} * m, 0.45f);
    for (int i = 0; i < 60; ++i) e.update(1 / 30.0f);
    e.bloodMark(at + Vec3{-0.6f, 1.5f, 0} * m, {0, 0, 1}, 0.9f);
    for (int i = 0; i < 6; ++i) e.dust(at + Vec3{0.2f, 2.0f + 0.15f * float(i), 0.25f} * m, Vec3{0, 0.3f, 0.5f} * m, 0.5f);
    e.muzzle(at + Vec3{-0.5f, 0.2f, 1.6f} * m, {0, 1, 0.1f});
    for (int i = 0; i < 8; ++i) e.update(1 / 30.0f);
    e.blood(at + Vec3{-0.4f, 1.4f, 1.2f} * m, {0, 0.6f, 0.3f});
    for (int i = 0; i < 2; ++i) e.update(1 / 30.0f);
    e.impact(at + Vec3{0.3f, 0.6f, 0.7f} * m, {-1, 0, 0});
    e.muzzle(at + Vec3{-0.5f, 0, 1.2f} * m, {0, 1, 0.1f});
    for (int i = 0; i < 4; ++i) e.update(1 / 120.0f);
    e.draw(frame);
}

}  // namespace rage
