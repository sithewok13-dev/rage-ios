#include "engine/game/play/flight_trail.h"

#include <algorithm>
#include <cmath>

namespace rage::game {
namespace {

constexpr const char* kTrail = "FX_PROJECTILE_TRAIL";
constexpr float kFarthest = 7000;
constexpr float kBeforeEyes = 60, kClearBy = 160;  // smoke closer than this is not drawn; from there on it comes up

void axesAlong(Vec3 forward, float roll, Vec3 (&out)[3]) {
    out[0] = normalize(forward, {1, 0, 0});
    const Vec3 side = normalize(cross(std::fabs(out[0].z) < 0.99f ? Vec3{0, 0, 1} : Vec3{0, 1, 0}, out[0]), {0, 1, 0}), up = cross(out[0], side);
    out[1] = side * std::cos(roll) + up * std::sin(roll);
    out[2] = cross(out[0], out[1]);
}

Vec3 placed(Vec3 at, const Vec3 (&axis)[3], Vec3 offset) { return at + axis[0] * offset.x + axis[1] * offset.y + axis[2] * offset.z; }

}  // namespace

void addFlightEffect(const GameData& game, DeclLibrary& decls, const std::string& name, EffectLibrary& effects, ParticleLibrary& particles) {
    const auto fx = effects.fx(name);
    if (!fx) return;
    for (const FxPart& p : fx->parts) {
        if (p.extra || !p.startsWith(kTrail)) continue;
        if (!p.particle.empty()) particles.add(game, p.particle);
        if (p.flare.empty()) continue;
        FlareDef flare;
        const Field* d = decls.find("flare", p.flare);
        if (!d || !readFlare(*d, flare)) continue;
        particles.addMark(flare.parts.front().material);
        effects.addFlare(p.flare, std::move(flare));
    }
}

const FlightTrail::Kind* FlightTrail::kind(const std::string& fx) const {
    for (const Kind& k : kinds_)
        if (k.name == fx) return &k;
    return nullptr;
}

bool FlightTrail::knows(const EffectLibrary& effects, const ParticleLibrary& particles, const std::string& name) {
    if (name.empty()) return false;
    if (const Kind* k = kind(name)) return !k->fires.empty();
    Kind k;
    k.name = name;
    if (const auto fx = effects.fx(name))
        for (const FxPart& p : fx->parts) {
            if (p.extra || !p.startsWith(kTrail)) continue;
            if (const auto def = p.particle.empty() ? nullptr : particles.find(p.particle)) k.fires.push_back({def, p.offset, p.color, p.spacing, def->seconds()});
            const FlareDef* flare = p.flare.empty() ? nullptr : effects.flare(p.flare);
            // On the lens it has a dozen parts. Of a thing this small and fast the first will do: the light itself.
            if (flare && !flare->parts.empty()) k.light = particles.mark(flare->parts.front().material), k.lightSize = p.size, k.lightAt = p.offset, k.lightColor = flare->parts.front().color;
        }
    kinds_.push_back(std::move(k));
    return !kinds_.back().fires.empty();
}

void FlightTrail::moved(const std::string& fx, Way& way, Vec3 from, Vec3 to, float dt, float chance) {
    way.age += dt;
    const Kind* k = kind(fx);
    const float gone = length(to - from);
    if (!k || !(gone > 0)) return;
    for (const Fire& f : k->fires) {
        if (!(f.spacing > 0)) continue;
        float at = way.left;
        for (; at < gone; at += f.spacing) {
            Smoke s;
            s.seed = way.seed = way.seed * 1664525 + 1013904223;
            axesAlong(to - from, (chance + float(s.seed >> 8) / float(1 << 24)) * 2 * kPi, s.axis);
            s.def = f.def, s.at = placed(lerp(from, to, at / gone), s.axis, f.offset), s.color = f.color, s.seconds = f.seconds;
            // It began on the way, not at the end of it.
            s.age = dt * (1 - at / gone);
            if (smoke_.size() >= kMostSmoke) smoke_.pop_front();
            smoke_.push_back(std::move(s));
        }
        way.left = at - gone;
    }
}

void FlightTrail::step(float dt) {
    for (Smoke& s : smoke_) s.age += dt;
    smoke_.erase(std::remove_if(smoke_.begin(), smoke_.end(), [](const Smoke& s) { return s.age > s.seconds; }), smoke_.end());
}

void FlightTrail::draw(const std::string& fx, const Way& way, Vec3 at, Vec3 forward, float late, DynamicFrame& frame, const SunMap* sun) const {
    const Kind* k = kind(fx);
    if (!k) return;
    ParticlePlay p;
    p.sun = sun;
    axesAlong(forward, 0, p.axis);
    // They have burnt for a while when they come out: the first moment would show nothing.
    p.goesOn = true, p.age = way.age + late + 1, p.seed = way.seed;
    for (const Fire& f : k->fires) {
        if (f.spacing > 0) continue;
        p.at = placed(at, p.axis, f.offset), p.color = f.color, p.seed += 131;
        drawParticles(*f.def, p, frame);
    }
    if (k->light == kNone || !(k->lightSize > 0)) return;
    Sprite o;
    o.position = placed(at, p.axis, k->lightAt), o.size = k->lightSize, o.glow = 1, o.encoded = true, o.material = k->light;
    o.color = {k->lightColor.x, k->lightColor.y, k->lightColor.z, 1};
    frame.sprites.push_back(o);
}

void FlightTrail::drawSmoke(Vec3 eye, float late, DynamicFrame& frame, const SunMap* sun) const {
    ParticlePlay p;
    p.sun = sun;
    for (const Smoke& s : smoke_) {
        const float away = length(s.at - eye);
        if (away > kFarthest || away < kBeforeEyes) continue;
        p.at = s.at, p.age = s.age + late, p.seed = s.seed, p.color = s.color;
        p.color.w *= clampf((away - kBeforeEyes) / (kClearBy - kBeforeEyes), 0, 1);
        std::copy(std::begin(s.axis), std::end(s.axis), std::begin(p.axis));
        drawParticles(*s.def, p, frame);
    }
}

}  // namespace rage::game
