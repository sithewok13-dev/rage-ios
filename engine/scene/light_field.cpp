#include "engine/scene/light_field.h"

#include <map>

#include "engine/scene/scene.h"

namespace rage {

PlaceLight mix(const PlaceLight& a, const PlaceLight& b, float t) {
    PlaceLight r;
    for (int i = 0; i < 6; ++i) r.cube[i] = lerp(a.cube[i], b.cube[i], t);
    r.toSun = normalize(lerp(a.toSun, b.toSun, t), b.toSun), r.sun = lerp(a.sun, b.sun, t);
    return r;
}

PlaceLight placeLight(const Environment& env) {
    PlaceLight l;
    const Vec3 side = (env.ambientUp + env.ambientDown) * 0.5f;
    for (int i = 0; i < 4; ++i) l.cube[i] = side;
    l.cube[4] = env.ambientUp, l.cube[5] = env.ambientDown;
    l.toSun = normalize(-env.sunDirection, {0, 0, 1}), l.sun = env.sunColor;
    return l;
}

// ---- Sun --------------------------------------------------------------------------------------

namespace {
constexpr uint32_t kMostDepth = 65535;
}

SunMap::SunMap(Vec3 toSun, const Aabb& area, uint32_t size) {
    if (!area.valid() || !isFinite(toSun) || lengthSq(toSun) < 1e-12f || size < 2 || size > 8192) return;
    axis_[2] = normalize(toSun);
    axis_[0] = normalize(cross(std::fabs(axis_[2].z) < 0.9f ? Vec3{0, 0, 1} : Vec3{1, 0, 0}, axis_[2]));
    axis_[1] = cross(axis_[2], axis_[0]);
    Vec3 lo{FLT_MAX, FLT_MAX, FLT_MAX}, hi = -lo;
    for (int k = 0; k < 8; ++k) {
        const Vec3 p{k & 1 ? area.max.x : area.min.x, k & 2 ? area.max.y : area.min.y, k & 4 ? area.max.z : area.min.z};
        const Vec3 q{dot(p, axis_[0]), dot(p, axis_[1]), dot(p, axis_[2])};
        lo = vmin(lo, q), hi = vmax(hi, q);
    }
    origin_ = lo, size_ = size;
    step_ = std::max({hi.x - lo.x, hi.y - lo.y, 1e-3f}) / float(size);
    // What stands higher than the area is clamped, which is still above everything in it.
    depthStep_ = std::max(hi.z - lo.z, 1e-3f) / float(kMostDepth - 1);
    depth_.assign(size_t(size) * size, 0);
}

void SunMap::add(Vec3 a, Vec3 b, Vec3 c) {
    if (empty()) return;
    const Vec3 p[3] = {local(a), local(b), local(c)};
    for (const Vec3& v : p)
        if (!isFinite(v)) return;
    const float most = float(size_);
    const float x0 = std::min({p[0].x, p[1].x, p[2].x}), x1 = std::max({p[0].x, p[1].x, p[2].x});
    const float y0 = std::min({p[0].y, p[1].y, p[2].y}), y1 = std::max({p[0].y, p[1].y, p[2].y});
    if (x1 < 0 || y1 < 0 || x0 >= most || y0 >= most) return;
    const float area = (p[1].x - p[0].x) * (p[2].y - p[0].y) - (p[2].x - p[0].x) * (p[1].y - p[0].y);
    if (std::fabs(area) < 1e-9f) return;
    const int fx = int(std::max(0.0f, std::ceil(x0 - 0.5f))), tx = int(std::min(most - 1, std::floor(x1 - 0.5f)));
    const int fy = int(std::max(0.0f, std::ceil(y0 - 0.5f))), ty = int(std::min(most - 1, std::floor(y1 - 0.5f)));
    for (int y = fy; y <= ty; ++y)
        for (int x = fx; x <= tx; ++x) {
            const float px = float(x) + 0.5f, py = float(y) + 0.5f;
            const float u = ((p[1].x - px) * (p[2].y - py) - (p[2].x - px) * (p[1].y - py)) / area;
            const float v = ((p[2].x - px) * (p[0].y - py) - (p[0].x - px) * (p[2].y - py)) / area;
            const float w = 1 - u - v;
            if (u < 0 || v < 0 || w < 0) continue;
            const float d = (p[0].z * u + p[1].z * v + p[2].z * w) / depthStep_;
            uint16_t& at = depth_[size_t(y) * size_ + size_t(x)];
            at = std::max(at, uint16_t(clampf(d + 1, 0, float(kMostDepth))));
        }
}

void SunMap::add(const SunMap& other) {
    if (other.size_ != size_) return;
    for (size_t i = 0; i < depth_.size(); ++i) depth_[i] = std::max(depth_[i], other.depth_[i]);
}

float SunMap::visible(Vec3 p, float softness) const {
    if (empty() || !isFinite(p)) return 1;
    const Vec3 q = local(p);
    const float r = std::max(0.75f, softness / step_);
    // Far enough in front of its own surface for the size of a texel.
    const float height = q.z / depthStep_ + 1 + 1.5f * step_ / depthStep_;
    float sum = 0;
    for (int k = 0; k < 9; ++k) {
        const int x = int(std::floor(q.x + float(k % 3 - 1) * r)), y = int(std::floor(q.y + float(k / 3 - 1) * r));
        const bool inside = x >= 0 && y >= 0 && x < int(size_) && y < int(size_);
        sum += !inside || float(depth_[size_t(y) * size_ + size_t(x)]) <= height ? 1.0f : 0.0f;
    }
    return sum / 9;
}

// ---- Field ------------------------------------------------------------------------------------

const std::array<Vec3, 6>* LightField::sample(Vec3 p) const {
    if (nodes.empty() || !isFinite(p)) return nullptr;
    Vec3 c;
    float half = halfSize * 0.5f;
    uint16_t node = 0;
    for (int depth = 0; depth < 24; ++depth, half *= 0.5f) {  // damaged files can have loops
        size_t child = 0;
        for (int a = 0; a < 3; ++a) {
            const bool up = p[a] >= c[a];
            child |= size_t(up) << a;
            c[a] += up ? half : -half;
        }
        node = nodes[node][child];
        if (node & kLeaf) {
            const size_t i = node & uint16_t(~kLeaf);
            return i < samples.size() ? &samples[i] : nullptr;
        }
        if (node >= nodes.size()) return nullptr;
    }
    return nullptr;
}

static bool dark(const std::array<Vec3, 6>& cube) {
    float sum = 0;
    for (const Vec3& c : cube) sum += c.x + c.y + c.z;
    return sum < 0.01f;
}

float LightField::Lamp::reaches(Vec3 p) const {
    float off = 0;
    if (spot) {
        // How it fades towards its edges and its end is a guess.
        const Vec3 d = p - center;
        const float t = dot(d, target) / std::max(lengthSq(target), 1e-3f);
        if (!(t > 1e-3f && t < 1)) return 0;
        const float u = dot(d, right) / (std::max(lengthSq(right), 1e-3f) * t), v = dot(d, up) / (std::max(lengthSq(up), 1e-3f) * t);
        off = u * u + v * v;
        return off < 1 ? (1 - off) * (1 - t * t) : 0;
    }
    for (int a = 0; a < 3; ++a) {
        const float t = dot(p - center, axis[a]) / std::max(radius[a], 1e-3f);
        off += t * t;
    }
    return off < 1 ? (1 - off) * (1 - off) : 0;
}

namespace {
// The most that arrives of any of them.
float shine(const std::vector<LightField::Lamp>& lamps, Vec3 p, Vec3 (&cube)[6]) {
    float most = 0;
    for (const LightField::Lamp& lamp : lamps) {
        const float much = lamp.reaches(p);
        if (!(much > 0)) continue;
        most = std::max(most, much);
        const Vec3 dir = normalize(lamp.source - p, {0, 0, 1}), c = lamp.color * much;
        for (int a = 0; a < 3; ++a) cube[2 * a + (dir[a] < 0)] += c * std::fabs(dir[a]);
    }
    return most;
}
}  // namespace

float LightField::portraitAt(Vec3 p, PlaceLight& out) const {
    out = PlaceLight();
    const float most = shine(portrait, p, out.cube);
    if (!(most > 0)) return 0;
    addBaked(p, out);
    for (Vec3& c : out.cube) c = c * scale;
    return std::min(1.0f, most * 8);
}

void LightField::addBaked(Vec3 p, PlaceLight& l) const {
    Vec3 sum[6];
    float count = 0;
    for (int k = 0; k < 9; ++k) {
        const Vec3 d = k == 8 ? Vec3{} : Vec3{k & 1 ? smooth : -smooth, k & 2 ? smooth : -smooth, k & 4 ? smooth : -smooth};
        const float w = k == 8 ? 2.0f : 1.0f;
        // Inside of walls it is black: that says nothing about the light in front of them.
        if (const auto* s = sample(p + d); s && (k == 8 || !dark(*s))) {
            for (size_t i = 0; i < 6; ++i) sum[i] += (*s)[i] * w;
            count += w;
        }
    }
    if (count > 0)
        for (int i = 0; i < 6; ++i) l.cube[i] += sum[i] * (1 / count);
}

PlaceLight LightField::at(Vec3 p, bool withLamps) const {
    PlaceLight l;
    addBaked(p, l);
    if (withLamps) shine(lamps, p, l.cube);
    for (Vec3& c : l.cube) c = c * scale;
    l.toSun = sun.empty() ? Vec3{0, 0, 1} : sun.toSun();
    if (!sun.empty()) l.sun = sunColor * (scale * sun.visible(p, sunSoftness));
    return l;
}

PlaceLight lightAt(const LightField* field, const Environment& env, Vec3 p) { return field ? field->at(p) : placeLight(env); }

float leastLight(const DynamicInstance& i) { return i.scenery || i.ownLamps ? kLeastLightOfScenery : kLeastLight + (kLeastLightOfFoe - kLeastLight) * clampf(i.foe, 0, 1); }

PlaceLight lightOnMoving(const LightField* field, const Environment& env, Vec3 p, bool held, float away, bool portrait, float least, bool ownLamps) {
    PlaceLight l, own;
    const float counts = (portrait || ownLamps) && field ? field->portraitAt(p, own) : 0;
    if (counts < 1) l = field ? field->at(p, !ownLamps) : placeLight(env);
    if (counts > 0) l = counts < 1 ? mix(l, own, counts) : own;
    auto gray = [](Vec3 c) { return c.x * 0.3f + c.y * 0.59f + c.z * 0.11f; };
    // The bare arm so close to a lamp would be nothing but white.
    const float near = held ? 1 : clampf((kHandsEnd - away) / (kHandsEnd - kHandsAway), 0, 1);
    if (near > 0)
        for (Vec3& c : l.cube) c = c * (1 - near + near * std::min(1.0f, kMostLightHeld / std::max(gray(c), 1e-3f)));
    Vec3 sum;
    for (const Vec3& c : l.cube) sum += c * (1.0f / 6);
    const float have = gray(sum) + gray(l.sun) * 0.2f, missing = (held ? kLeastLightHeld : least) - have;
    // Mostly gray, with a touch of the colour that is there, and a little more from above.
    const Vec3 tone = lerp(Vec3{1, 1, 1}, (sum + Vec3{0.02f, 0.02f, 0.02f}) * (1 / (gray(sum) + 0.02f)), 0.5f);
    if (missing > 0)
        for (int i = 0; i < 6; ++i) l.cube[i] += tone * (missing * (i == 4 ? 1.5f : i == 5 ? 0.5f : 1.0f));
    // Where it is bright, some of that comes back from all around: no side is black.
    const float side = std::min(kLeastOfSide, have * 0.5f);
    for (Vec3& c : l.cube) c += tone * std::max(0.0f, side - gray(c));
    // Several lamps for one person add up to far more than white: faces would lose their features.
    for (Vec3& c : l.cube)
        if (const float g = gray(c); g > kBrightLight) c = c * ((kBrightLight + kBrightRoom * (1 - std::exp((kBrightLight - g) / kBrightRoom))) / g);
    return l;
}

void bakePlaceLight(Scene& s, const LightField& field) {
    std::vector<uint32_t> uses(s.meshes.size(), 0);
    for (const Instance& i : s.instances) ++uses[i.mesh];
    std::map<uint32_t, uint32_t> baked;  // material to its copy
    auto copyOf = [&](uint32_t material) {
        auto [it, fresh] = baked.try_emplace(material);
        if (fresh) {
            Material m = s.materials[material];
            m.unlit = true, m.litByVertex = true;
            it->second = uint32_t(s.materials.size());
            s.materials.push_back(m);
        }
        return it->second;
    };
    for (const Instance& instance : s.instances) {
        Mesh& m = s.meshes[instance.mesh];
        if (uses[instance.mesh] != 1) continue;  // lit as a whole, where it stands
        std::vector<uint8_t> done;
        for (Submesh& u : m.submeshes) {
            const Material& mat = s.materials[u.material];
            if (mat.unlit || mat.sky || mat.water > 0) continue;
            done.resize(m.vertices.size());
            const NormalMatrix n = normalMatrix(instance.transform);
            for (uint32_t i = 0; i < u.indexCount; ++i) {
                const uint32_t index = m.indices[u.firstIndex + i];
                if (done[index]) continue;
                done[index] = 1;
                Vertex& v = m.vertices[index];
                const Vec3 normal = normalize(n * v.normal, {0, 0, 1});
                const Vec3 light = field.at(transformPoint(instance.transform, v.position) + normal * 4).on(normal);
                for (int c = 0; c < 3; ++c) v.color[c] = uint8_t(clampf(float(v.color[c]) * light[c] / kBakedScale + 0.5f, 0, 255));
            }
            u.material = copyOf(u.material);
        }
    }
}

}  // namespace rage
