#include "engine/render/particles.h"

#include <algorithm>
#include <cmath>

#include "engine/render/look.h"

namespace rage {
namespace {

float lookUp(const std::vector<Vec2>& t, float x) {
    if (t.empty()) return 0;
    if (x <= t.front().x) return t.front().y;
    for (size_t i = 1; i < t.size(); ++i)
        if (x <= t[i].x) {
            const float w = t[i].x - t[i - 1].x;
            return w > 0 ? t[i - 1].y + (t[i].y - t[i - 1].y) * (x - t[i - 1].x) / w : t[i].y;
        }
    return t.back().y;
}

constexpr float kSunSoftness = 20;  // units, as for what moves

// The same numbers for the same particle in every frame.
struct Chance {
    uint32_t s;
    float next() {
        s += 0x9e3779b9u;
        uint32_t z = s;
        z = (z ^ (z >> 16)) * 0x85ebca6bu, z = (z ^ (z >> 13)) * 0xc2b2ae35u, z ^= z >> 16;
        return float(z >> 8) / 16777216.0f;
    }
    float side() { return next() * 2 - 1; }
};

}  // namespace

float ParticleParm::at(float age, float chance) const {
    const float vary = 1 + variance * (chance * 2 - 1);
    switch (kind) {
    case Kind::Fixed: return a + b * chance;
    case Kind::Range: return a + (b - a) * chance;
    case Kind::Ramp: return (a + (b - a) * age) * vary;
    case Kind::Table: return ((table ? lookUp(*table, age) : 0) * a + b) * vary;
    }
    return 0;
}

float ParticleParm::sum(float age, float chance) const {
    if (kind == Kind::Ramp) return (a + (b - a) * age * 0.5f) * age * (1 + variance * (chance * 2 - 1));
    if (kind != Kind::Table) return at(age, chance) * age;
    float s = 0;
    constexpr int kSteps = 8;
    for (int i = 0; i < kSteps; ++i) s += at(age * (float(i) + 0.5f) / kSteps, chance);
    return s * age / kSteps;
}

float ParticleDef::seconds() const {
    float most = 0;
    for (const ParticleStage& s : stages) {
        if (s.sceneMaterial == kNone) continue;
        const float life = std::max(s.life.at(0, 0), s.life.at(0, 1));
        most = std::max(most, std::max(0.0f, s.delay) + life * (1 + s.bunching));
    }
    return clampf(most, 0, 30);
}

void ParticleShow::start(std::shared_ptr<const ParticleDef> def, Vec3 at, const Vec3 (&axis)[3], float scale, float longest, float within) {
    if (!def || !isFinite(at) || !(scale > 0)) return;
    if (running_.size() >= kMostRunning) running_.pop_front();
    const float seconds = within > 0 ? std::min(within, def->seconds()) : def->seconds();
    running_.push_back({std::move(def), at, {axis[0], axis[1], axis[2]}, scale, 0, seconds, seed_ += 7919, longest});
}

void ParticleShow::start(std::shared_ptr<const ParticleDef> def, Vec3 at, Vec3 up, float scale, float longest) {
    Vec3 a[3];
    a[2] = normalize(up, {0, 0, 1});
    a[0] = normalize(cross(std::fabs(a[2].z) < 0.9f ? Vec3{0, 0, 1} : Vec3{0, 1, 0}, a[2]));
    a[1] = cross(a[2], a[0]);
    start(std::move(def), at, a, scale, longest);
}

Sprite* ParticleShow::mark(uint32_t material, Vec3 at, Vec3 normal, float size, float seconds, float turn) {
    if (material == kNone) return nullptr;
    if (marks_.size() >= kMostMarks) marks_.pop_front();
    Mark m{{}, 0, seconds};
    m.sprite.position = at, m.sprite.normal = normalize(normal, {0, 0, 1});
    m.sprite.size = size, m.sprite.turn = turn, m.sprite.material = material, m.sprite.encoded = true;
    marks_.push_back(m);
    return &marks_.back().sprite;
}

void ParticleShow::update(float dt) {
    for (Running& r : running_) r.age += dt;
    for (Mark& m : marks_) m.age += dt;
    running_.erase(std::remove_if(running_.begin(), running_.end(), [](const Running& r) { return r.age > r.seconds; }), running_.end());
    marks_.erase(std::remove_if(marks_.begin(), marks_.end(), [](const Mark& m) { return m.age > m.seconds; }), marks_.end());
}

void ParticleShow::draw(DynamicFrame& frame, const SunMap* sun, bool calm) const {
    for (const Mark& m : marks_) {
        frame.sprites.push_back(m.sprite);
        frame.sprites.back().color.w *= clampf((1 - m.age / m.seconds) * 5, 0, 1);
    }
    for (const Running& r : running_) {
        ParticlePlay p;
        p.at = r.at, p.scale = r.scale, p.age = r.age, p.seed = r.seed, p.sun = sun, p.longest = r.longest, p.calm = calm;
        for (int i = 0; i < 3; ++i) p.axis[i] = r.axis[i];
        drawParticles(*r.def, p, frame);
    }
}

size_t drawParticles(const ParticleDef& def, const ParticlePlay& r, DynamicFrame& frame) {
    const size_t before = frame.sprites.size();
    const Vec3* axis = r.axis;
    auto world = [&](Vec3 v) { return axis[0] * v.x + axis[1] * v.y + axis[2] * v.z; };
    uint32_t number = 0;
    float sunny = -1;  // looked up only if it matters
    for (const ParticleStage& s : def.stages) {
        ++number;
        if (s.sceneMaterial == kNone) continue;
        const float longest = std::max(0.02f, std::max(s.life.at(0, 0), s.life.at(0, 1)));
        const bool plate = s.plate[0] > 0 && s.plate[1] > 0;
        if (2 * std::max(s.size.at(0, 0.5f), s.size.at(1, 0.5f)) * (plate ? s.plate[0] : 1) * r.scale > r.largest) continue;
        const bool shaded = s.shaded && s.inShade < 1 && r.sun;
        if (shaded && sunny < 0) sunny = r.sun->visible(r.at, kSunSoftness);
        const float lit = shaded ? s.inShade + (1 - s.inShade) * sunny : 1;
        const Vec4 blink = s.blinks ? colorNow(*s.blinks, float(std::fmod(r.age, 3600.0)), r.calm) : Vec4{1, 1, 1, 1};
        for (uint32_t i = 0; i < s.count; ++i) {
            uint32_t round = 0;
            double begun = r.age - double(s.delay);
            if (r.goesOn) {
                // Every one of them has its own beat, all of the same length.
                const float offset = s.bunching * longest * float(i) / float(s.count), beat = longest + s.dead;
                if ((begun -= double(offset)) < 0) continue;
                round = uint32_t(begun / double(beat));
                if (s.cycles && round >= s.cycles) continue;
                begun -= double(round) * double(beat);
                if (r.age - begun > r.ended) continue;
            }
            const float since = float(begun);
            Chance chance{r.seed * 31 + number * 65537 + i * 257 + round * 7907};
            const float life = std::max(0.01f, s.life.at(0, chance.next()));
            const float t = r.goesOn ? since : since - s.bunching * life * float(i) / float(s.count);
            if (t < 0 || t > life) continue;
            const float u = t / life;

            Vec3 p, from;
            if (s.shape == ParticleStage::Shape::Box) {
                from = {chance.side(), chance.side(), chance.side()};
            } else {
                const float turn = chance.next() * 2 * kPi, up = chance.side(), far = chance.next();
                const bool ball = s.shape == ParticleStage::Shape::Sphere;
                const float flat = ball ? std::sqrt(std::max(0.0f, 1 - up * up)) * std::cbrt(far) : std::sqrt(far);
                from = {std::cos(turn) * flat, std::sin(turn) * flat, ball ? up * std::cbrt(far) : up};
            }
            for (int k = 0; k < 3; ++k) from[k] *= s.spread[k].at(0, 0.5f) * r.spread[k], p[k] = from[k] + s.offset[k].at(u, chance.next());

            Vec3 way{1, 1, 1};
            if (s.aim == ParticleStage::Aim::Cone) {
                const float low = std::cos(radians(clampf(s.cone, 0, 180))), z = 1 - chance.next() * (1 - low), turn = chance.next() * 2 * kPi;
                const float flat = std::sqrt(std::max(0.0f, 1 - z * z));
                way = {std::cos(turn) * flat, std::sin(turn) * flat, z};
            } else if (s.aim == ParticleStage::Aim::Outward) {
                way = normalize(normalize(from) + Vec3{0, 0, s.outward}, {0, 0, 1});
            }
            Vec3 moved, speed;
            for (int k = 0; k < 3; ++k) {
                const float c = chance.next(), brake = s.friction[k].at(0, 0.5f);
                float d = s.speed[k].sum(u, c) * life, v = s.speed[k].at(u, c);
                if (brake > 0) {
                    const float full = std::fabs(s.speed[k].at(0, c)), until = std::min(t, full / brake), sign = d < 0 ? -1.0f : 1.0f;
                    d = sign * std::max(0.0f, std::fabs(d) - brake * until * until * 0.5f), v = sign * std::max(0.0f, std::fabs(v) - brake * t);
                }
                moved[k] = way[k] * d, speed[k] = way[k] * v;
            }
            Vec3 pushed, gained;
            for (int k = 0; k < 3; ++k) {
                const float c = chance.next();
                const float mean = (s.push[k].at(0, c) * 2 + s.push[k].at(u, c)) / 3;
                pushed[k] = mean * t * t * 0.5f, gained[k] = mean * t;
            }
            if (!s.pushInWorld) pushed = world(pushed), gained = world(gained);
            const float g = s.gravity.at(0, chance.next());
            const Vec3 down = s.gravityInWorld ? Vec3{0, 0, -1} : -axis[2];
            Sprite o;
            o.position = r.at + (world(p + moved) + pushed + down * (g * t * t * 0.5f)) * r.scale;
            const Vec3 velocity = (world(speed) + gained + down * (g * t)) * r.scale;

            o.size = 2 * s.size.at(u, chance.next()) * r.scale, o.aspect = s.aspect.at(u, chance.next());
            if (r.longest > 0 && o.size > 0) o.aspect = std::min(o.aspect, std::max(1.0f, r.longest / o.size));
            const float angle = s.angle.at(0, chance.next()), any = chance.next() * 360;
            o.turn = radians((angle == 0 ? any : angle) + s.turning.sum(u, chance.next()) * life);
            if (s.facing == ParticleStage::Facing::Flat) {
                o.normal = axis[2];
            } else if (s.facing == ParticleStage::Facing::Trail) {
                // The way it has come lately, and no more than it has come at all. Bent ways are drawn straight, from where it was
                // then to where it is. The aspect is a factor on the time: the data give the same sparks trails of a twentieth of
                // a second with an aspect of 1 and of one and a half seconds with 0.05, which is about the same length.
                const float old = std::max(t, 0.001f), back = std::min(s.trail * std::max(0.0f, o.aspect), old);
                const Vec3 all = (world(moved) + pushed + down * (g * t * t * 0.5f)) * r.scale;
                o.stretch = velocity * back - (velocity * t - all) * (back * back / (old * old));
                o.position -= o.stretch * 0.5f;
            } else if (s.facing == ParticleStage::Facing::Along) {
                const Vec3 along = normalize(velocity, axis[2]);
                o.stretch = along * (o.size * 0.001f), o.position += along * (s.pivot * o.size * 0.5f * o.aspect);
            }

            if (plate) {
                const float high = std::fabs(s.high.at(u, chance.next())) * s.plate[1] * 2 * r.scale;
                o.size = std::fabs(o.size) * s.plate[0], o.aspect = high / std::max(1e-6f, o.size);
                // What says no angles begins anyhow if it turns, as all that does so flies about in pieces. The others lean by
                // almost nothing or by quarter turns, for which the order hardly matters: which one the game takes is not in its data.
                const bool turns = s.turning.at(0, 0.5f) != 0 || s.rolling[0].at(0, 0.5f) != 0 || s.rolling[1].at(0, 0.5f) != 0, anyhow = turns && !s.angled;
                float by[3];
                const ParticleParm* const angles[3] = {&s.angle, &s.tilt[0], &s.tilt[1]};
                const ParticleParm* const speeds[3] = {&s.turning, &s.rolling[0], &s.rolling[1]};
                for (int k = 0; k < 3; ++k) by[k] = radians((anyhow ? chance.next() * 360 : angles[k]->at(0, chance.next())) + speeds[k]->sum(u, chance.next()) * life);
                const auto turned = [&](Vec3 v) {
                    v = {v.x, v.y * std::cos(by[0]) - v.z * std::sin(by[0]), v.y * std::sin(by[0]) + v.z * std::cos(by[0])};
                    v = {v.x * std::cos(by[1]) + v.z * std::sin(by[1]), v.y, v.z * std::cos(by[1]) - v.x * std::sin(by[1])};
                    return world({v.x * std::cos(by[2]) - v.y * std::sin(by[2]), v.x * std::sin(by[2]) + v.y * std::cos(by[2]), v.z});
                };
                o.inAir = true, o.normal = normalize(turned({0, 0, 1}), {0, 0, 1}), o.stretch = turned({0, 1, 0}) * (std::max(o.size, high) * 0.001f);
            } else if (s.facing == ParticleStage::Facing::AcrossX || s.facing == ParticleStage::Facing::AcrossY) o.inAir = true, o.normal = axis[s.facing == ParticleStage::Facing::AcrossX ? 0 : 1];
            if (s.facing == ParticleStage::Facing::Tumbling && !s.angled && s.model.empty()) {
                // Begins anyhow, and goes on turning about all three axes.
                const float a = radians(chance.next() * 360 + s.rolling[0].sum(u, chance.next()) * life), b = radians(chance.next() * 360 + s.rolling[1].sum(u, chance.next()) * life);
                const Vec3 n = world({std::cos(a) * std::cos(b), std::cos(a) * std::sin(b), std::sin(a)}), up = world({-std::sin(a) * std::cos(b), -std::sin(a) * std::sin(b), std::cos(a)});
                o.inAir = true, o.normal = normalize(n, {0, 0, 1});
                // Says where its top is: what is worked out from the normal alone jumps where that points up.
                o.stretch = (up * std::cos(o.turn) + cross(o.normal, up) * std::sin(o.turn)) * (o.size * 0.001f);
            }

            const float first = s.firstFrame < 0 ? std::floor(chance.next() * float(s.frames)) : float(s.firstFrame);
            float at = first + (s.play == ParticleStage::Frames::Spread ? u * float(s.frames) : t * s.rate);
            at = s.play == ParticleStage::Frames::Once && s.firstFrame >= 0 ? std::min(at, float(s.frames) - 1) : std::fmod(at, float(s.frames));
            const float row = s.anyRow ? std::min(std::floor(chance.next() * float(s.rows)), float(s.rows) - 1) : 0;
            const float w = 1 / float(s.frames), h = 1 / float(s.rows);
            o.rect = {std::floor(std::max(at, 0.0f)) * w, row * h, w, h};
            if (s.flipS && chance.next() < 0.5f) o.rect.x += w, o.rect.z = -w;
            if (s.flipT && chance.next() < 0.5f) o.rect.y += h, o.rect.w = -h;

            float shown = 1;
            if (s.fadeIn > 0) shown = std::min(shown, u / s.fadeIn);
            if (s.fadeOut > 0) shown = std::min(shown, (1 - u) / s.fadeOut);
            shown = clampf(shown, 0, 1);
            const float bright = std::max(0.0f, s.brightness.at(u, chance.next())) * lit;
            Vec4 c{s.color[0].at(u, chance.next()), s.color[1].at(u, chance.next()), s.color[2].at(u, chance.next()), s.color[3].at(u, chance.next())};
            if (s.hasFadeColor) c = s.fadeColor * (1 - shown) + c * shown;
            else c.w *= shown;
            o.color = {std::max(0.0f, c.x) * bright, std::max(0.0f, c.y) * bright, std::max(0.0f, c.z) * bright, clampf(c.w, 0, 1)};
            o.color = {o.color.x * r.color.x, o.color.y * r.color.y, o.color.z * r.color.z, o.color.w * r.color.w};
            if (s.blinks) o.color = {o.color.x * blink.x, o.color.y * blink.y, o.color.z * blink.z, o.color.w};
            o.encoded = true, o.glow = s.additive ? 1.0f : 0.0f;
            if (s.bends > 0) {
                frame.bends.push_back({o.position, o.normal, o.size, o.aspect, o.turn, o.rect, s.bendTexture, o.color.w, s.bends});
                continue;
            }
            o.material = s.sceneMaterial, o.soft = s.soft;
            frame.sprites.push_back(o);
        }
    }
    return frame.sprites.size() - before;
}

float ParticleDef::reach() const {
    float most = 0;
    for (const ParticleStage& s : stages) {
        const float life = std::max(s.life.at(0, 0), s.life.at(0, 1));
        float r = std::max(s.size.at(0, 0.5f), s.size.at(1, 0.5f)) * std::max(1.0f, s.aspect.at(0, 0.5f));
        if (s.plate[0] > 0) r = std::max(r * s.plate[0], std::max(s.high.at(0, 0.5f), s.high.at(1, 0.5f)) * s.plate[1]);
        float moved = 0, off = 0;
        for (int k = 0; k < 3; ++k) {
            moved += std::fabs(s.speed[k].sum(1, 0.5f)) * life + 0.5f * std::fabs(s.push[k].at(0, 0.5f)) * life * life;
            off += std::fabs(s.offset[k].at(0, 0.5f)) + std::fabs(s.spread[k].at(0, 0.5f));
        }
        most = std::max(most, r + std::min(moved, 3000.0f) + off + 0.5f * std::fabs(s.gravity.at(0, 0.5f)) * life * life);
    }
    return std::min(most, 6000.0f);
}

namespace {

// How much of the picture it covers, 0 to 1.
float shareOf(const Sprite& s, Vec3 eye, Vec3 forward, float fovY) {
    const float high = 2 * std::tan(fovY * 0.5f), wide = high * 16 / 9;
    const Vec3 right = normalize(cross(forward, {0, 0, 1}), {0, 1, 0}), up = cross(right, forward), d = s.position - eye;
    const float away = dot(d, forward);
    if (away < 1) return 0;
    const auto inside = [](float at, float half, float edge) { return std::max(0.0f, std::min(at + half, edge) - std::max(at - half, -edge)); };
    const float w = high * away, h = s.size * s.aspect;
    if (std::max(s.size, h) > w) return 0.0f;  // buildSprites() leaves it out; made smaller it would come back
    return inside(dot(d, right) / w, s.size / w / 2, wide / high / 2) * inside(dot(d, up) / w, h / w / 2, 0.5f) * high / wide;
}

}  // namespace

float limitCover(std::vector<Sprite>& sprites, size_t from, Vec3 eye, Vec3 forward, float fovY, float most) {
    constexpr float kLarge = 0.02f;  // of the picture; smaller ones stay as they are
    const auto covers = [&](const Sprite& s) { return (lengthSq(s.normal) > 0 && !s.inAir) || s.onLens ? 0.0f : shareOf(s, eye, forward, fovY); };
    float all = 0, large = 0;
    for (size_t i = from; i < sprites.size(); ++i) {
        const float c = covers(sprites[i]);
        all += c, large += c > kLarge ? c : 0;
    }
    if (!(all > most) || !(large > 0)) return all;
    // What reaches over the edge gives nothing away at first: towards the goal in a few steps.
    float now = all;
    for (int round = 0; round < 4 && now > most * 1.05f; ++round) {
        const float k = std::sqrt(std::max(0.05f, (most - (now - large)) / large));
        now = large = 0;
        for (size_t i = from; i < sprites.size(); ++i) {
            const float c = covers(sprites[i]);
            // The larger one is, the more of it goes.
            sprites[i].size *= 1 - (1 - k) * clampf((c - kLarge) / kLarge, 0, 1);
            const float left = covers(sprites[i]);
            now += left, large += left > kLarge ? left : 0;
        }
        if (!(large > 0)) break;
    }
    return now;
}

void CalmGlow::apply(DynamicFrame& frame, uint32_t glowMesh, Vec3 eye, Vec3 forward, float fovY, double now) {
    constexpr float kFree = 0.12f, kGrows = 1.0f;  // a second: of a white picture, and of what is there
    constexpr float kFilled = 0.3f;                // of its square is bright (guess)
    const auto bright = [](Vec4 c) { return clampf(0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z, 0, 1) * clampf(c.w, 0, 1) * kFilled; };
    float all = 0;
    for (const Sprite& s : frame.sprites)
        if (s.glow > 0) all += (s.onLens ? 0.25f : shareOf(s, eye, forward, fovY)) * bright(s.color) * s.glow;
    const auto each = [&](const auto& use) {
        for (std::vector<DynamicInstance>* list : {&frame.world, &frame.viewModel})
            for (DynamicInstance& i : *list)
                if (glowMesh != kNone && i.mesh == glowMesh) use(i);
    };
    each([&](const DynamicInstance& i) {
        Sprite s;
        s.position = transformPoint(i.transform, {0, 0, 0}), s.size = 2 * length(transformPoint(i.transform, {0, 1, 0}) - s.position);
        all += shareOf(s, eye, forward, fovY) * bright(i.tint);
    });
    // At the beginning, and after a pause, it starts with what is there.
    const bool goesOn = now >= last_ && now - last_ < 0.5;
    allowed_ = goesOn ? std::min(all, allowed_ + float(now - last_) * (kFree + kGrows * allowed_)) : all;
    last_ = now;
    if (!(all > allowed_)) return;
    const float share = allowed_ / all;
    for (Sprite& s : frame.sprites)
        if (s.glow > 0) s.color.w *= 1 - s.glow * (1 - share);
    each([&](DynamicInstance& i) { i.tint.w *= share; });
}

}  // namespace rage
