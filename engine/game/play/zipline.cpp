#include "engine/game/play/zipline.h"

#include <algorithm>
#include <cmath>

#include "engine/game/cinematic/timeline.h"

namespace rage::game {
namespace {

constexpr float kEyeBelow = 130;       // where the model of the grip has its tag "eye"
constexpr float kNearCable = 8;        // the eyes at both ends, where there is a floor to come from and to
constexpr float kLetsDown = 300;       // units of the way until one hangs at full length
constexpr float kPointEvery = 40;
constexpr float kLongest = 20000;

float number(const Field& f, const char* key, float fallback, float least, float most) {
    const float v = float(f.number(key, double(fallback)));
    return std::isfinite(v) ? clampf(v, least, most) : fallback;
}

}  // namespace

std::string cableMaterial(const Field& fields) {
    const std::string m = lowerName(fields.text("ziplinePathParams.cableMaterial"));
    return m == "null" || m.find("nodraw") != std::string::npos ? std::string() : m;
}

int cableSides(const Field& fields) { return int(number(fields, "ziplinePathParams.cableDivisions", 6, 3, float(Zipline::kMostSides))); }

std::string cableMeshName(const std::string& material, int sides) { return "cable " + std::to_string(sides) + " " + material; }

LoadOptions::ExtraMesh cableMesh(const std::string& material, int sides) {
    LoadOptions::ExtraMesh x;
    Mesh& m = x.mesh;
    m.name = cableMeshName(material, sides);
    for (int r = 0; r < Zipline::kRings; ++r)
        for (int k = 0; k <= sides; ++k) {
            const float turn = 2 * kPi * float(k) / float(sides);
            Vertex v;
            v.position = v.normal = {0, std::cos(turn), std::sin(turn)};
            v.tangent = {1, 0, 0, 1};
            v.uv = {float(k) / float(sides), float(r & 1)};
            m.vertices.push_back(v);
            VertexSkin j;
            j.joints[0] = uint8_t(r);
            m.skin.push_back(j);
        }
    const uint32_t row = uint32_t(sides) + 1;
    for (uint32_t r = 0; r + 1 < uint32_t(Zipline::kRings); ++r)
        for (uint32_t k = 0; k + 1 < row; ++k) {
            const uint32_t a = r * row + k, b = a + row;
            for (uint32_t i : {a, b, b + 1, a, b + 1, a + 1}) m.indices.push_back(i);
        }
    Submesh u;
    u.indexCount = uint32_t(m.indices.size());
    m.submeshes.push_back(u);
    x.materials.push_back(material);
    return x;
}

Zipline readZipline(const Field& fields, const std::function<const Entity*(const std::string&)>& find) {
    Zipline z;
    const auto curve = [&](const char* key) {
        const Entity* const path = find(fields.text(key));
        Curve c = path ? splineOf(*path) : Curve();
        return c.length() > 1 && c.length() < kLongest ? c : Curve();
    };
    z.taut = curve("ziplinePathParams.travelPath"), z.slack = curve("ziplinePathParams.slackPath");
    if (z.taut.empty()) z.taut = z.slack;
    if (z.slack.empty()) z.slack = z.taut;
    if (z.taut.empty()) return z;
    z.material = cableMaterial(fields), z.sides = cableSides(fields);
    z.radius = number(fields, "ziplinePathParams.diameter", 1, 0.1f, 20) / 2;
    z.eyeBelow = kEyeBelow * number(fields, "renderModelInfo.scale.z", 1, 0.1f, 1.5f);
    z.endsBefore = number(fields, "ziplinePathParams.endDist", 0, 0, z.taut.length() / 2);
    z.returnSeconds = number(fields, "ziplineTimings.upMoveTime", 2000, 1000, 10000) / 1000;
    return z;
}

Vec3 Zipline::at(float share, float weight) const { return lerp(slack.point(share * slack.length()), taut.point(share * taut.length()), clampf(weight, 0, 1)); }

std::vector<Vec3> Zipline::ride(float eye) const {
    std::vector<Vec3> out;
    if (taut.empty()) return out;
    const float all = taut.length() - endsBefore;
    const int n = std::max(1, int(std::ceil(all / kPointEvery)));
    for (int i = 0; i <= n; ++i) {
        const float along = all * float(i) / float(n);
        float down = clampf(std::min(along, all - along) / kLetsDown, 0, 1);
        down = down * down * (3 - 2 * down);
        out.push_back(taut.point(along) - Vec3{0, 0, eye + kNearCable + (std::max(eyeBelow, kNearCable) - kNearCable) * down});
    }
    return out;
}

void Zipline::pose(float weight, Vec3 eye, float pixel, std::vector<PaletteMatrix>& out) const {
    out.resize(size_t(kRings));
    Vec3 before, here = at(0, weight), next;
    for (int i = 0; i < kRings; ++i, before = here, here = next) {
        next = at(float(std::min(i + 1, kRings - 1)) / float(kRings - 1), weight);
        const Vec3 along = normalize(next - (i ? before : here), {1, 0, 0});
        const Vec3 side = normalize(cross({0, 0, 1}, along), {0, 1, 0}), up = cross(along, side);
        // Thinner than a pixel it would come and go in pieces.
        const float r = std::max(radius, 0.6f * pixel * length(here - eye));
        const Vec3 columns[4] = {along, side * r, up * r, here};
        for (int c = 0; c < 4; ++c)
            for (int k = 0; k < 3; ++k) out[size_t(i)].m[k * 4 + c] = columns[c][k];
    }
}

}  // namespace rage::game
