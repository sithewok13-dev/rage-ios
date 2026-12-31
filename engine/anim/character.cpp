#include "engine/anim/character.h"

#include <algorithm>
#include <cmath>

#include "engine/formats/bmodel.h"
#include "engine/formats/resources.h"

namespace rage {
namespace {

Vertex convert(const ModelVertex& v) {
    Vertex o;
    o.position = {v.position[0], v.position[1], v.position[2]};
    o.normal = normalize(Vec3{unpackDirection(v.normal[0]), unpackDirection(v.normal[1]), unpackDirection(v.normal[2])},
                         {0, 0, 1});
    const Vec3 t = normalize(
        Vec3{unpackDirection(v.tangent[0]), unpackDirection(v.tangent[1]), unpackDirection(v.tangent[2])}, {1, 0, 0});
    o.tangent = {t.x, t.y, t.z, v.tangent[3] ? 1.0f : -1.0f};
    o.uv = {v.st[0], v.st[1]};
    return o;
}

std::string clipKey(std::string_view name) {
    std::string key(name);
    for (char& c : key) c = c == '\\' ? '/' : c >= 'A' && c <= 'Z' ? char(c + 32) : c;
    return key;
}

}  // namespace

bool buildAnimatedModel(const std::vector<uint8_t>& file, const Skin* skin, AnimatedModel& out, std::string& error) {
    SkinnedModel model;
    if (!parseBMd6Model(file.data(), file.size(), model, &error)) return false;
    if (!makeSkeleton(file, model, out.skeleton, error)) return false;
    out.vertices.clear(), out.weights.clear(), out.indices.clear(), out.parts.clear();
    out.bindBounds = Aabb();

    auto addPart = [&](const std::string& material, uint32_t first, const std::string& surface) {
        const uint32_t count = uint32_t(out.indices.size()) - first;
        if (count) out.parts.push_back({skin ? skin->replace(material) : material, first, count, surface});
    };
    for (size_t s = 0; s < model.surfaces.size(); ++s) {
        const SkinnedSurface& surface = model.surfaces[s];
        const uint32_t base = uint32_t(out.vertices.size());
        for (const SkinnedVertex& v : surface.vertices) {
            out.vertices.push_back(convert(v.base));
            out.weights.push_back(packWeights(v.joints, v.weights));
            out.bindBounds.add(out.vertices.back().position);
        }
        // Merged surfaces: each vertex belongs to one source material, and triangles do not mix them.
        std::vector<uint32_t> owner(surface.vertices.size(), kNone);
        for (size_t p = 0; p < model.sources.size(); ++p) {
            const ModelSourceMaterial& part = model.sources[p];
            if (part.surface != s || part.lastVertex == kNone) continue;
            for (size_t v = part.firstVertex; v <= part.lastVertex && v < owner.size(); ++v) owner[v] = uint32_t(p);
        }
        std::vector<uint32_t> present;
        for (size_t i = 0; i + 2 < surface.indices.size(); i += 3) {
            const uint32_t o = surface.indices[i] < owner.size() ? owner[surface.indices[i]] : kNone;
            if (std::find(present.begin(), present.end(), o) == present.end()) present.push_back(o);
        }
        for (uint32_t p : present) {
            const uint32_t first = uint32_t(out.indices.size());
            for (size_t i = 0; i + 2 < surface.indices.size(); i += 3) {
                const uint16_t* t = &surface.indices[i];
                if (t[0] >= owner.size() || t[1] >= owner.size() || t[2] >= owner.size() || owner[t[0]] != p) continue;
                for (int c = 0; c < 3; ++c) out.indices.push_back(base + t[c]);
            }
            addPart(p == kNone ? surface.material : model.sources[p].material, first, surface.name);
        }
    }
    return true;
}

bool loadAnimatedModel(const GameData& game, std::string_view md6Def, std::string_view skinName, AnimatedModel& out,
                       std::string& error, KnownMd6Defs* known) {
    out = AnimatedModel();
    if (!loadMd6Def(game, md6Def, out.def, error, known)) return false;
    if (out.def.mesh.empty()) return error = std::string(md6Def) + ": no mesh", false;
    std::vector<uint8_t> bytes;
    Skin skin;
    if (!skinName.empty()) {
        // Skins are grouped in files named after the model they belong to, so look through all of them.
        for (const auto& archive : game.archives())
            for (const ResourceEntry& e : archive->entries()) {
                std::vector<Skin> skins;
                std::string ignored;
                if (e.type != "skins" || e.file.empty() || !archive->read(e, bytes, ignored) ||
                    !parseSkins(std::string(bytes.begin(), bytes.end()), skins, ignored))
                    continue;
                for (Skin& s : skins)
                    if (clipKey(s.name) == clipKey(skinName)) skin = std::move(s);
            }
        if (skin.name.empty()) return error = "skin not found: " + std::string(skinName), false;
    }
    const GameData::Hit hit = game.find("baseModel", out.def.mesh);
    if (!hit) return error = "mesh not found: " + out.def.mesh, false;
    return game.read(hit, bytes, error) && buildAnimatedModel(bytes, skin.name.empty() ? nullptr : &skin, out, error);
}

RigidTransform tagTransform(const JointTag& tag, const Skeleton& skeleton, const std::vector<JointMatrix>& model) {
    const int joint = skeleton.find(tag.joint);
    if (joint < 0 || size_t(joint) >= model.size()) return tag.offset;
    const JointMatrix& m = model[size_t(joint)];
    // Rotation from the matrix's axes with any scale taken out.
    const Vec3 x = normalize(Vec3{m.m[0], m.m[4], m.m[8]}, {1, 0, 0});
    const Vec3 up{m.m[1], m.m[5], m.m[9]};
    const Vec3 y = normalize(up - x * dot(x, up), {0, 1, 0}), z = cross(x, y);
    const float trace = x.x + y.y + z.z;
    Quat q;
    if (trace > 0) {
        q = {y.z - z.y, z.x - x.z, x.y - y.x, 1 + trace};
    } else if (x.x > y.y && x.x > z.z) {
        q = {1 + x.x - y.y - z.z, x.y + y.x, z.x + x.z, y.z - z.y};
    } else if (y.y > z.z) {
        q = {x.y + y.x, 1 + y.y - x.x - z.z, y.z + z.y, z.x - x.z};
    } else {
        q = {z.x + x.z, y.z + z.y, 1 + z.z - x.x - y.y, x.y - y.x};
    }
    return RigidTransform{normalize(q), transformPoint(m, tag.offset.translation)} * RigidTransform{tag.offset.rotation, {}};
}

std::vector<JointShare> jointShares(const JointGroup& group, const Skeleton& skeleton) {
    std::vector<JointShare> out;
    for (const JointGroup::Member& m : group.members) {
        const int joint = skeleton.find(m.joint);
        if (joint >= 0) out.push_back({joint, m.weight});
    }
    std::sort(out.begin(), out.end(), [](const JointShare& a, const JointShare& b) { return a.joint < b.joint; });
    return out;
}

std::shared_ptr<const AnimClip> ClipLibrary::load(std::string_view name) {
    std::string key = clipKey(name);
    {
        std::lock_guard<std::mutex> l(lock_);
        if (const auto it = clips_.find(key); it != clips_.end()) return it->second;
    }
    // Two may read the same one at once. The first is kept.
    const GameData::Hit hit = game_.find("anim", name);
    std::vector<uint8_t> bytes;
    std::string error;
    auto clip = std::make_shared<AnimClip>();
    if (!hit || !game_.read(hit, bytes, error) || !clip->parse(bytes, error)) clip = nullptr;
    std::lock_guard<std::mutex> l(lock_);
    return clips_.try_emplace(std::move(key), std::move(clip)).first->second;
}

size_t ClipLibrary::size() const {
    std::lock_guard<std::mutex> l(lock_);
    return clips_.size();
}

std::shared_ptr<const AnimClip> ClipLibrary::find(const Md6Def& def, std::string_view name, size_t variation) {
    const AnimAlias* alias = def.alias(name);
    if (!alias || alias->anims.empty()) return load(name);
    return load(alias->anims[variation % alias->anims.size()]);
}

void Twitches::hit(std::shared_ptr<const AnimClip> clip) {
    for (One& o : all_) o.goes = true;
    if (!clip || !clip->additive()) return;
    if (all_.size() >= kMost) all_.erase(all_.begin());
    all_.push_back({std::move(clip)});
}

void Twitches::step(float dt) {
    if (all_.empty() || !(dt > 0)) return;
    for (One& o : all_) o.frame += dt * float(std::max(1, o.clip->framesPerSecond())), o.share = clampf(o.share + (o.goes ? -dt : dt) / kSeconds, 0, 1);
    all_.erase(std::remove_if(all_.begin(), all_.end(), [](const One& o) { return o.frame > o.clip->lastFrame() || (o.goes && o.share <= 0); }), all_.end());
    ++changes_;
}

void Twitches::add(const Skeleton& skeleton, Pose& pose) const {
    Pose change;
    for (const One& o : all_)
        if (o.share > 0) sampleChange(*o.clip, o.frame, skeleton, change), addPose(pose, change, o.share);
}

void ClipPlayer::play(std::shared_ptr<const AnimClip> clip, bool loop, float fadeSeconds) {
    if (lasted_) {
        if (fade_ >= fadeLength_) from_.clear(), past_.clear();  // nothing of those is left
        if (past_.size() >= kMostPast) past_.erase(past_.begin());
        past_.push_back({std::move(clip_), frame_, fade_, fadeLength_});
    }
    clip_ = std::move(clip);
    loop_ = loop, lasted_ = false;
    frame_ = previous_ = 0;
    fade_ = 0;
    fadeLength_ = from_.empty() && past_.empty() ? 0 : std::max(0.0f, fadeSeconds);
    ++changes_;
}

RigidTransform ClipPlayer::update(float seconds) {
    previous_ = frame_;
    if (!(seconds > 0) || !std::isfinite(seconds)) return {};
    fade_ += seconds;
    lasted_ = true, ++changes_;
    if (!clip_ || !(speed > 0) || clip_->lastFrame() <= 0) return {};
    const float last = clip_->lastFrame();
    const float next = frame_ + std::min(seconds * speed * float(clip_->framesPerSecond()), last * 100);
    RigidTransform motion;
    if (!loop_ || next < last) {
        frame_ = std::min(next, last);
        return rootMotion(*clip_, previous_, frame_);
    }
    const float rounds = std::floor(next / last);
    frame_ = next - rounds * last;
    motion = rootMotion(*clip_, previous_, last);
    const RigidTransform whole = rootMotion(*clip_, 0, last);
    for (int i = 1; i < int(rounds); ++i) motion = motion * whole;
    return motion * rootMotion(*clip_, 0, frame_);
}

void ClipPlayer::show(const Moment& m, const Skeleton& skeleton, const Pose& from, Pose& out) {
    if (m.clip) {
        m.clip->sample(m.frame, skeleton, out);
        removeRootMotion(*m.clip, out);
    } else {
        out = skeleton.bind;
    }
    if (m.fade < m.fadeLength && from.size() == out.size()) {
        const float t = m.fade / m.fadeLength;
        Pose mixed = from;
        blendPose(mixed, out, t * t * (3 - 2 * t));
        out = std::move(mixed);
    }
}

void ClipPlayer::pose(const Skeleton& skeleton, Pose& out) {
    for (const Moment& m : past_) show(m, skeleton, from_, out), std::swap(from_, out);
    past_.clear();
    show({clip_, frame_, fade_, fadeLength_}, skeleton, from_, out);
}

}  // namespace rage
