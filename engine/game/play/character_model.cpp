#include "engine/game/play/character_model.h"

#include "engine/game/world/fields.h"
#include "engine/scene/light_field.h"

namespace rage::game {

JointMatrix inverseRigid(const JointMatrix& a) {
    // Joints may be scaled uniformly, so divide by the square of the length of an axis.
    JointMatrix r;
    const float s = 1 / std::max(1e-12f, a.m[0] * a.m[0] + a.m[4] * a.m[4] + a.m[8] * a.m[8]);
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) r.m[i * 4 + j] = a.m[j * 4 + i] * s;
        r.m[i * 4 + 3] = -(a.m[i] * a.m[3] + a.m[4 + i] * a.m[7] + a.m[8 + i] * a.m[11]) * s;
    }
    return r;
}

namespace {

// Plates that are worn on one side of a joint only: the spheres that the model gives for hits say on which. Splits `box`
// there; false if they do not say.
bool splitPlates(const AnimatedModel& m, const std::string& joint, Aabb& box, Aabb& plates) {
    std::vector<Vec3> at;
    for (const JointGroup& g : m.def.groups)
        if (sameName(g.kind, "hitTestGroup"))
            for (const JointGroup::Member& j : g.members)
                if (sameName(j.joint, joint)) at.push_back(j.offset);
    if (at.empty()) return false;
    for (int i = 0; i < 3; ++i) {
        float least = at[0][i], most = least, sum = 0;
        for (const Vec3& p : at) least = std::min(least, p[i]), most = std::max(most, p[i]), sum += p[i];
        const float middle = sum / float(at.size());
        if (least * most <= 0 || middle <= box.min[i] || middle >= box.max[i]) continue;
        plates = box;
        if (middle < 0) plates.max[i] = box.min[i] = middle;
        else plates.min[i] = box.max[i] = middle;
        return true;
    }
    return false;
}

}  // namespace

std::vector<HitBox> makeHitBoxes(const AnimatedModel& m) {
    const size_t n = m.skeleton.size();
    std::vector<Aabb> boxes(n);
    std::vector<size_t> count(n);
    for (size_t i = 0; i < m.vertices.size() && i < m.weights.size(); ++i) {
        const SkinWeights& w = m.weights[i];
        int best = 0;
        for (int k = 1; k < 4; ++k)
            if (w.weights[k] > w.weights[best]) best = k;
        const size_t j = w.joints[best];
        if (j >= n || j >= m.skeleton.inverseBind.size()) continue;
        boxes[j].add(transformPoint(m.skeleton.inverseBind[j], m.vertices[i].position));
        ++count[j];
    }
    // Each joint belongs to at most one group of a kind; one in none is like its parent.
    auto groups = [&](const char* kind) {
        std::vector<std::string> names(n);
        for (const JointGroup& g : m.def.groups)
            if (sameName(g.kind, kind))
                for (const JointGroup::Member& j : g.members)
                    if (const int at = m.skeleton.find(j.joint); at >= 0 && names[size_t(at)].empty()) names[size_t(at)] = lowerName(g.name);
        for (size_t j = 0; j < n; ++j)
            if (const int p = m.skeleton.parents[j]; names[j].empty() && p >= 0) names[j] = names[size_t(p)];
        return names;
    };
    const std::vector<std::string> damage = groups("damageGroup"), pain = groups("twitchGroup"), death = groups("deathGroup");
    std::vector<HitBox> out;
    for (size_t j = 0; j < n; ++j) {
        if (count[j] < 4) continue;
        const int parent = m.skeleton.parents[j];
        if (Aabb plates; parent >= 0 && damage[j].find("armor") != std::string::npos && splitPlates(m, m.skeleton.names[j], boxes[j], plates)) {
            out.push_back({int(j), plates, damage[j], pain[j], death[j]});
            out.push_back({int(j), boxes[j], damage[size_t(parent)], pain[j], death[j]});
            continue;
        }
        out.push_back({int(j), boxes[j], damage[j], pain[j], death[j]});
    }
    return out;
}

bool hitBody(const std::vector<HitBox>& boxes, const std::vector<JointMatrix>& model, Vec3 a, Vec3 b, BodyHit& hit) {
    hit = BodyHit();
    for (const HitBox& h : boxes) {
        if (size_t(h.joint) >= model.size()) continue;
        const JointMatrix inv = inverseRigid(model[size_t(h.joint)]);
        const Vec3 p = transformPoint(inv, a), d = transformPoint(inv, b) - p;
        float t0 = 0, t1 = hit.fraction;
        for (int i = 0; i < 3 && t0 <= t1; ++i) {
            if (std::fabs(d[i]) < 1e-9f) {
                if (p[i] < h.box.min[i] || p[i] > h.box.max[i]) t0 = 2;
                continue;
            }
            float u = (h.box.min[i] - p[i]) / d[i], v = (h.box.max[i] - p[i]) / d[i];
            if (u > v) std::swap(u, v);
            t0 = std::max(t0, u), t1 = std::min(t1, v);
        }
        if (t0 > t1 || (hit.box && t0 >= hit.fraction)) continue;
        hit.fraction = t0, hit.box = &h;
    }
    return hit.box != nullptr;
}

void findDeathClips(CharacterModel& m, const AnimSource& anims) {
    m.deaths.clear();
    const int hips = m.model.skeleton.find("hips"), head = m.model.skeleton.find("head");
    if (hips < 0 || head < 0 || !anims) return;
    // The body without helpers that hang off the root.
    std::vector<bool> body(m.model.skeleton.parents.size());
    for (size_t i = 0; i < body.size(); ++i) {
        const int parent = m.model.skeleton.parents[i];
        body[i] = int(i) == hips || (parent >= 0 && size_t(parent) < i && body[size_t(parent)]);
    }
    Pose pose;
    std::vector<JointMatrix> joints;
    std::vector<std::pair<float, DeathClip>> found;
    for (const AnimAlias& a : m.model.def.aliases) {
        const std::string name = lowerName(a.name);
        if (name.compare(0, 6, "death/") != 0) continue;
        const size_t s1 = name.find('/', 6), s2 = s1 == std::string::npos ? s1 : name.find('/', s1 + 1);
        if (s2 == std::string::npos || name.compare(6, 6, "crouch") == 0) continue;
        const std::string side = name.substr(s1 + 1, s2 - s1 - 1);
        std::string group = name.substr(s2 + 1);
        if (group.find("electrocute") != std::string::npos) continue;
        while (!group.empty() && group.back() >= '0' && group.back() <= '9') group.pop_back();
        const std::shared_ptr<const AnimClip> clip = anims(m.model.def, a.name, 0);
        if (!clip || clip->additive() || clip->lastFrame() < 2) continue;
        clip->sample(clip->lastFrame(), m.model.skeleton, pose);
        modelMatrices(m.model.skeleton, pose, joints);
        const float floor = clip->endRoot().translation.z;
        if (std::fabs(floor) > 16) continue;
        // Many clips stop in mid-fall, where the physics of the game takes over. Only a body at rest will do here.
        float top = 0;
        for (size_t i = 0; i < body.size(); ++i)
            if (body[i]) top = std::max(top, transformPoint(joints[i], {}).z - floor);
        found.push_back({top, {a.name, side, group}});
    }
    std::sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    const float limit = found.empty() ? 0 : std::max(30.0f, found.front().first + 4);
    for (auto& [top, clip] : found)
        (top <= limit ? m.deaths : m.falls).push_back(std::move(clip));
}

// Of a surface times the least light on it: what the darkest soldiers need. Who is paler gets there with less.
constexpr float kSeenBrightness = 0.054f;

float darkness(float brightness) {
    if (brightness < 0) return 0;
    const float least = kSeenBrightness / std::max(brightness, 0.01f);
    return clampf((least - kLeastLight) / (kLeastLightOfFoe - kLeastLight), 0, 1);
}

void splitPieces(CharacterModel& m, const std::vector<std::string>& surfaces) {
    AnimatedModel& a = m.model;
    for (const std::string& surface : surfaces) {
        CharacterModel::Piece piece;
        piece.surface = surface, piece.meshName = m.meshName + " " + surface;
        std::vector<uint32_t> moved(a.vertices.size(), kNone);
        for (const AnimatedModel::Part& p : a.parts) {
            if (lowerName(p.surface) != surface || size_t(p.firstIndex) + p.indexCount > a.indices.size()) continue;
            AnimatedModel::Part own = p;
            own.firstIndex = uint32_t(piece.shape.indices.size());
            for (size_t i = p.firstIndex; i < size_t(p.firstIndex) + p.indexCount; ++i) {
                const uint32_t v = a.indices[i];
                if (v >= a.vertices.size() || v >= a.weights.size()) return;
                if (moved[v] == kNone) {
                    moved[v] = uint32_t(piece.shape.vertices.size());
                    piece.shape.vertices.push_back(a.vertices[v]), piece.shape.weights.push_back(a.weights[v]);
                }
                piece.shape.indices.push_back(moved[v]);
            }
            piece.shape.parts.push_back(std::move(own));
        }
        if (piece.shape.parts.empty()) continue;
        a.parts.erase(std::remove_if(a.parts.begin(), a.parts.end(), [&](const auto& p) { return lowerName(p.surface) == surface; }), a.parts.end());
        m.pieces.push_back(std::move(piece));
    }
}

}  // namespace rage::game
