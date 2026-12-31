#include "engine/render/look.h"

#include "engine/render/effects.h"

namespace rage {

float screenValue(float v) {
    if (!(v > 0)) return 0;
    return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
}
Vec3 screenColor(Vec3 c) { return {screenValue(c.x), screenValue(c.y), screenValue(c.z)}; }

// ---- Grading ------------------------------------------------------------------------------------
//
// The names and ranges are the game's, its formulas are not in its data. Dodge, burn, multiply and screen are used as
// picture editors define them. Colour balance is our own: three humps over the brightness, each 1 at its top and 0 at
// black and white, times kBalance at a setting of 100.

namespace {

constexpr float kBalance = 0.15f;

float lerpf(float a, float b, float t) { return a + (b - a) * t; }

Vec3 bent(Vec3 c, Vec3 by, float from) {
    const Vec3 one{1, 1, 1}, over = vmax(c - one * from, {});
    return vmin(c - over + Vec3{over.x / (1 + over.x * by.x), over.y / (1 + over.y * by.y), over.z / (1 + over.z * by.z)}, one);
}

}  // namespace

GradingTerms gradingTerms(const Grading& g, float brightest) {
    GradingTerms t;
    t.shadow = g.shadow * (6.75f * kBalance / 100), t.midtone = g.midtone * (4 * kBalance / 100), t.highlight = g.highlight * (6.75f * kBalance / 100);
    float dodge = 1, gain = 1;
    for (int i = 0; i < 3; ++i) dodge = std::max(dodge, 1 / std::max(0.01f, 1 - g.dodge[i])), gain = std::max(gain, g.multiply[i] * g.brightness);
    t.from = bendFrom(std::max(1.0f, brightest) * dodge * gain);
    for (int i = 0; i < 3; ++i) {
        t.dodge[i] = 1 / std::max(0.01f, 1 - g.dodge[i]);
        t.bend[i] = bendOf(t.dodge[i] * clampf(brightest, 0, 1), t.from);
        // Screen comes before burn: levels that burn by b mostly screen by about 1 - b, which cancels out only this way
        // round. The other way everything darker than 1 - b becomes one flat colour.
        t.burn[i] = (1 - g.screen[i]) / std::max(0.01f, g.burn[i]);
        t.burnOffset[i] = 1 - t.burn[i];
        t.toe[i] = toeOf(t.burnOffset[i]);
        t.gain[i] = g.multiply[i] * g.brightness;
        t.bendGain[i] = bendOf(t.gain[i], t.from);
    }
    t.desaturate = g.desaturate;
    return t;
}

Vec3 applyGrading(Vec3 c, const GradingTerms& g) {
    const Vec3 one{1, 1, 1};
    c = vmin(vmax(c, {}), one);
    const float gray = c.x * 0.33f + c.y * 0.59f + c.z * 0.11f;
    c = lerp(c, {gray, gray, gray}, g.desaturate);
    const Vec3 u = one - c;
    c += c * u * (g.shadow * u + g.midtone + g.highlight * c);
    c = bent(c * g.dodge, g.bend, g.from);
    c = c * g.burn + g.burnOffset;
    const Vec3 below = vmax(one * kToeTo - c, {});
    c = vmax(c + below - Vec3{below.x / (1 + below.x * g.toe.x), below.y / (1 + below.y * g.toe.y), below.z / (1 + below.z * g.toe.z)}, {});
    return vmax(bent(c * g.gain, g.bendGain, g.from), {});
}

FinishTerms finishTerms(const Look& look, const RenderQuality& quality) {
    FinishTerms f;
    f.look = look, f.grading = gradingTerms(look.grading, look.exposure);
    f.fog = quality.fog && look.fogDensity > 0, f.graded = quality.grading, f.lift = liftOf(quality.brightness);
    f.bend = bendOf(look.exposure, f.grading.from);
    f.under = applyGrading({kUnderGlow, kUnderGlow, kUnderGlow}, f.grading);
    if (const Vec4& d = look.depthOfField; d.w * look.gradedLess > 0)
        f.less = {d.y, d.y > d.x ? 1 / (d.y - d.x) : 0, d.z > d.y ? 1 / (d.z - d.y) : 0, d.w * look.gradedLess};
    return f;
}

Vec3 finishColor(Vec3 c, float depth, float glow, bool sky, const FinishTerms& f) {
    c = bent(c * f.look.exposure, Vec3{1, 1, 1} * f.bend, f.grading.from);
    if (f.fog && !sky) c = lerp(f.look.fogColor * (1 - glow), c, fogLeft(f.look, depth));
    if (f.graded) {
        const Vec3 one{1, 1, 1}, all = vmin(vmax(c + one * (kUnderGlow * glow), {}), one);
        c = applyGrading(all, f.grading) - f.under * glow;
        if (f.less.w > 0) {  // the same, but for the grey
            const float gray = all.x * 0.33f + all.y * 0.59f + all.z * 0.11f, away = depth - f.less.x;
            const float share = std::min(clampf(away < 0 ? -away * f.less.y : away * f.less.z, 0, 1) * f.less.w, 1.0f);
            c = lerp(c, lerp(all, {gray, gray, gray}, f.grading.desaturate) - one * (kUnderGlow * glow), share);
        }
    }
    if (f.lift != 1) {
        const Vec3 one{1, 1, 1}, under = one * (kUnderLift * glow);
        c = lifted(vmin(vmax(c + under, {}), one), f.lift) - lifted(under, f.lift);
    }
    return vmin(vmax(c, {}), {1, 1, 1});
}

float fogLeft(const Look& l, float depth) {
    return std::exp2(-clampf(depth - l.fogStart, 0, std::max(0.0f, l.fogEnd)) * l.fogDensity);
}

Look mix(const Look& a, const Look& b, float t) {
    Look r = b;
    r.exposure = lerpf(a.exposure, b.exposure, t);
    // Fog that is not there has no colour of its own.
    r.fogColor = a.fogDensity <= 0 ? b.fogColor : b.fogDensity <= 0 ? a.fogColor : lerp(a.fogColor, b.fogColor, t);
    r.fogDensity = lerpf(a.fogDensity, b.fogDensity, t);
    r.fogStart = lerpf(a.fogStart, b.fogStart, t), r.fogEnd = lerpf(a.fogEnd, b.fogEnd, t);
    r.glare = lerpf(a.glare, b.glare, t), r.glareOfParticles = lerpf(a.glareOfParticles, b.glareOfParticles, t), r.glareOfSky = lerpf(a.glareOfSky, b.glareOfSky, t);
    // The distances of one that blurs nothing say nothing.
    const Vec4 &p = a.depthOfField, &q = b.depthOfField;
    r.depthOfField = p.w <= 0 ? q : q.w <= 0 ? p : p * (1 - t) + q * t;
    r.depthOfField.w = lerpf(p.w, q.w, t), r.gradedLess = lerpf(a.gradedLess, b.gradedLess, t);
    r.around = b.around, r.aroundBefore = a.around, r.aroundShare = t;
    Grading& g = r.grading;
    const Grading &x = a.grading, &y = b.grading;
    g.desaturate = lerpf(x.desaturate, y.desaturate, t), g.brightness = lerpf(x.brightness, y.brightness, t);
    g.shadow = lerp(x.shadow, y.shadow, t), g.midtone = lerp(x.midtone, y.midtone, t), g.highlight = lerp(x.highlight, y.highlight, t);
    g.dodge = lerp(x.dodge, y.dodge, t), g.burn = lerp(x.burn, y.burn, t);
    g.multiply = lerp(x.multiply, y.multiply, t), g.screen = lerp(x.screen, y.screen, t);
    return r;
}

// ---- Areas --------------------------------------------------------------------------------------

const LookArea* areaAt(const Environment& env, Vec3 p, const DynamicFrame* now) {
    const bool told = now && now->areasThere.size() == env.areas.size();
    const LookArea* best = nullptr;
    float least = 0;
    for (const LookArea& a : env.areas) {
        if (!(told ? now->areasThere[size_t(&a - env.areas.data())] != 0 : a.there) || !a.contains(p)) continue;
        const float volume = a.extent.x * a.extent.y * a.extent.z;
        if (!best || volume < least) best = &a, least = volume;
    }
    return best;
}

const Look& LookBlend::update(const Environment& env, Vec3 eye, float time, const DynamicFrame* now) {
    const LookArea* area = areaAt(env, eye, now);
    const Look& wanted = area ? area->look : env.look;
    if (constexpr float round = float(kPictureSeconds); time < last_ && time + round - last_ <= 1) last_ -= round, start_ -= round;
    if (!known_ || env_ != &env || time < last_ || time > last_ + 1) {
        now_ = wanted, blending_ = false, ++version_;
    } else if (area != area_) {
        from_ = now_, start_ = last_, blending_ = true;
    }
    known_ = true, env_ = &env, area_ = area, last_ = time;
    if (blending_) {
        const float t = clampf((time - start_) / std::max(0.05f, wanted.blendTime), 0, 1);
        now_ = mix(from_, wanted, t * t * (3 - 2 * t));
        blending_ = t < 1, ++version_;
    }
    return now_;
}

Vec4 colorNow(const Material& m, float time, bool calm) {
    return m.motion && m.motion->colored ? colorNow(*m.motion, time, calm) : screenColor(m.baseColor);
}

Vec4 colorNow(const MaterialMotion& m, float time, bool calm) {
    Vec4 c = m.color.at(time);
    if (calm && m.color.moves()) {
        Vec4 mean{0, 0, 0, 0};
        for (int k = 0; k < kCalmLooks; ++k) mean = mean + m.color.at(calmLook(time, k)) * (1.0f / kCalmLooks);
        c = mean * (1 - kChosenSwing) + c * kChosenSwing;
    }
    return {std::max(c.x, 0.0f), std::max(c.y, 0.0f), std::max(c.z, 0.0f), clampf(c.w, 0, 1)};
}

Vec2 shiftNow(const Material& m, float time, bool calm) {
    if (!m.motion) return {};
    if (calm && m.motion->hops) time *= kCalmHops;
    const auto part = [](float v) { return std::isfinite(v) ? v - std::floor(v) : 0.0f; };  // textures repeat
    return {part(m.motion->across.at(time).w), part(m.motion->down.at(time).w)};
}

RenderQuality RenderQuality::of(EffectLevel level) {
    RenderQuality q;
    if (level == EffectLevel::High) return q;
    q.particles = level == EffectLevel::Medium ? 250 : 100;
    q.particleSize = level == EffectLevel::Medium ? 0.8f : 0.5f;
    q.marks = level == EffectLevel::Medium ? 48 : 24;
    if (level == EffectLevel::Low) q.shadows = false, q.sways = false, q.grading = false, q.glare = false, q.thrown = false, q.reflections = false, q.softSmoke = false;
    return q;
}

}  // namespace rage
