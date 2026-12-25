// rageanim --data DIR check
//   Loads every skeleton, clip and md6Def, samples the clips and prints what does not hold.
// rageanim --data DIR render --def NAME --clip ALIAS --frames 0,10,20 --out sheet.png [options]
//   One picture per frame, side by side. Options:
//   --skin NAME            replace materials
//   --prop DEF[=ALIAS]     attach another md6Def at the model's tag for it, playing its own clip in step
//   --add ALIAS            put an additive clip on top, at the same frame
//   --upper ALIAS          use this clip for the upper body
//   --aim YAW,PITCH        turn the upper body, degrees, left and up positive
//   --yaw D --pitch D --distance N --fov D --height N    camera around the model, degrees
//   --eye                  camera of the first person view, at minus the def's offset
//   --motion               keep the root motion
//   --size WxH --normals --plain
// Pictures show game content: keep them out of the repository.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

#include "engine/anim/character.h"
#include "engine/formats/bmodel.h"
#include "engine/formats/material.h"
#include "engine/formats/resources.h"
#include "engine/formats/vt.h"
#include "engine/render/preview/software_renderer.h"

using namespace rage;

namespace {

float angleBetween(Quat a, Quat b) { return 2 * std::acos(std::min(1.0f, std::fabs(dot(a, b)))); }

int check(const GameData& game) {
    std::vector<uint8_t> bytes;
    std::string error;
    std::multimap<uint16_t, std::pair<std::string, Skeleton>> skeletons;
    size_t models = 0, bad = 0, joints = 0;
    float worstBind = 0;
    for (const auto& archive : game.archives())
        for (const ResourceEntry& e : archive->entries()) {
            if (e.type != "baseModel" || e.file.empty()) continue;
            AnimatedModel m;
            ++models;
            if (!archive->read(e, bytes, error) || !buildAnimatedModel(bytes, nullptr, m, error)) {
                std::printf("model %s: %s\n", std::string(e.name).c_str(), error.c_str());
                ++bad;
                continue;
            }
            joints = std::max(joints, m.skeleton.size());
            // The bind pose must skin to the stored vertices.
            std::vector<JointMatrix> model, palette;
            modelMatrices(m.skeleton, m.skeleton.bind, model);
            skinningPalette(m.skeleton, model, palette);
            std::vector<Vertex> skinned(m.vertices.size());
            skinVertices(m.vertices.data(), m.weights.data(), m.vertices.size(), palette, skinned.data());
            for (size_t i = 0; i < skinned.size(); ++i)
                worstBind = std::max(worstBind, length(skinned[i].position - m.vertices[i].position));
            skeletons.emplace(m.skeleton.checksum, std::make_pair(std::string(e.name), std::move(m.skeleton)));
        }
    std::printf("models %zu, failed %zu, most joints %zu, worst bind error %g\n", models, bad, joints, double(worstBind));

    size_t clips = 0, failed = 0, unmatched = 0, additive = 0, moving = 0, frames = 0, packed = 0;
    float worstTotal = 0, worstTurn = 0;
    Pose pose;
    for (const auto& archive : game.archives())
        for (const ResourceEntry& e : archive->entries()) {
            if (e.type != "anim" || e.file.empty()) continue;
            AnimClip clip;
            ++clips;
            packed += e.size;
            if (!archive->read(e, bytes, error) || !clip.parse(bytes, error)) {
                std::printf("clip %s: %s\n", std::string(e.name).c_str(), error.c_str());
                ++failed;
                continue;
            }
            const auto sk = skeletons.find(clip.skeletonChecksum());
            if (sk == skeletons.end()) {
                ++unmatched;
                continue;
            }
            additive += clip.additive();
            for (int f = 0; f < clip.frameCount(); ++f) {
                clip.sample(float(f) + 0.5f, sk->second.second, pose);
                ++frames;
                for (const JointPose& j : pose)
                    if (std::fabs(dot(j.rotation, j.rotation) - 1) > 1e-3f || !isFinite(j.translation)) {
                        std::printf("clip %s: bad value at frame %d\n", clip.name().c_str(), f);
                        break;
                    }
            }
            const RigidTransform moved = clip.root(clip.lastFrame()) * RigidTransform{};
            const RigidTransform total = moved, stored = clip.endRoot();
            if (length(stored.translation) > 1 || angleBetween(stored.rotation, {}) > 0.05f) {
                ++moving;
                const float d = length(total.translation - stored.translation), a = angleBetween(total.rotation, stored.rotation);
                if (!clip.additive() && (d > 0.1f || a > 0.02f)) std::printf("motion %s: off by %g, %g rad\n", clip.name().c_str(), double(d), double(a));
                if (!clip.additive()) worstTotal = std::max(worstTotal, d), worstTurn = std::max(worstTurn, a);
            }
        }
    std::printf("clips %zu (%zu bytes), failed %zu, no skeleton %zu, additive %zu, moving %zu, frames sampled %zu\n", clips,
                packed, failed, unmatched, additive, moving, frames);
    std::printf("total motion against root track: worst %g units, %g rad\n", double(worstTotal), double(worstTurn));

    size_t defs = 0, badDefs = 0, noMesh = 0, aliases = 0, noClip = 0, tags = 0, noJoint = 0, mismatched = 0, skinFiles = 0, skins = 0;
    ClipLibrary library(game);
    std::set<std::string> missing;
    std::map<std::string, const Skeleton*> byMesh;
    for (const auto& s : skeletons) byMesh[s.second.first] = &s.second.second;
    for (const auto& archive : game.archives())
        for (const ResourceEntry& e : archive->entries()) {
            if (e.type == "skins" && !e.file.empty() && archive->read(e, bytes, error)) {
                std::vector<Skin> list;
                ++skinFiles;
                if (!parseSkins(std::string(bytes.begin(), bytes.end()), list, error))
                    std::printf("skins %s: %s\n", std::string(e.name).c_str(), error.c_str());
                skins += list.size();
            }
            if (e.type != "md6Def" || e.file.empty()) continue;
            ++defs;
            Md6Def def;
            if (!loadMd6Def(game, e.name, def, error)) {
                std::printf("md6Def %s: %s\n", std::string(e.name).c_str(), error.c_str());
                ++badDefs;
                continue;
            }
            const GameData::Hit hit = game.find("baseModel", def.mesh);
            const auto mesh = byMesh.find(hit ? std::string(hit.entry->name) : def.mesh);
            if (mesh == byMesh.end()) {
                ++noMesh;
                std::printf("md6Def %s: no mesh '%s'\n", def.name.c_str(), def.mesh.c_str());
                continue;
            }
            for (const AnimAlias& a : def.aliases)
                for (const std::string& anim : a.anims) {
                    ++aliases;
                    const auto clip = library.load(anim);
                    if (!clip) {
                        ++noClip;
                        if (missing.insert(anim).second) std::printf("missing clip %s\n", anim.c_str());
                    }
                    else if (clip->skeletonChecksum() != mesh->second->checksum)
                        ++mismatched;
                }
            for (const JointTag& t : def.tags) {
                ++tags;
                if (mesh->second->find(t.joint) < 0) ++noJoint;
            }
        }
    std::printf("md6Defs %zu, failed %zu, without mesh %zu; alias clips %zu, missing %zu, other skeleton %zu; "
                "tags %zu, unknown joint %zu\nskin files %zu, skins %zu\n",
                defs, badDefs, noMesh, aliases, noClip, mismatched, tags, noJoint, skinFiles, skins);
    return failed || bad ? 1 : 0;
}

// A material's rectangle of the shared page file, at most 512 texels a side.
bool readRect(VtFile& file, const VirtualMapping& map, Texture& out) {
    const float whole = float(file.pagesWide()) * float(kVtPagePayload);
    float w = map.scaleS * whole, h = map.scaleT * whole;
    uint32_t level = 0;
    while (level + 1 < file.levels() && std::max(w, h) > 512) w /= 2, h /= 2, ++level;
    if (!(w >= 1 && h >= 1)) return false;
    const uint32_t width = uint32_t(w), height = uint32_t(h);
    const uint32_t x0 = uint32_t(map.biasS * whole / float(1u << level)), y0 = uint32_t(map.biasT * whole / float(1u << level));
    std::vector<uint8_t> pixels(size_t(width) * height * 4, 128), texels(kVtPagePixels * 4);
    constexpr uint32_t n = uint32_t(kVtPagePayload);
    for (uint32_t py = y0 / n; py * n < y0 + height; ++py)
        for (uint32_t px = x0 / n; px * n < x0 + width; ++px) {
            VtPageRef ref;
            VtPage page;
            if (!file.find(level, px, py, ref) || !file.read(ref, page) || !decodeVtDiffuse(page, texels.data())) continue;
            for (uint32_t y = std::max(y0, py * n); y < std::min(y0 + height, (py + 1) * n); ++y)
                for (uint32_t x = std::max(x0, px * n); x < std::min(x0 + width, (px + 1) * n); ++x) {
                    const size_t from = (y - py * n + kVtPageBorder) * size_t(kVtPageSize) + (x - px * n + kVtPageBorder);
                    std::memcpy(&pixels[(size_t(y - y0) * width + x - x0) * 4], &texels[from * 4], 3);
                    pixels[(size_t(y - y0) * width + x - x0) * 4 + 3] = 255;
                }
        }
    out = makeTextureRGBA8("", width, height, std::move(pixels));
    return true;
}

struct Options {
    std::string def, clip, skin, add, upper, out = "sheet.png";
    std::vector<std::string> props;
    std::vector<float> frames{0};
    float aimYaw = 0, aimPitch = 0;
    float yaw = 200, pitch = -5, distance = 170, fov = 40, height = 45;
    uint32_t width = 400, height_ = 560;
    bool eye = false, motion = false, normals = false, plain = false;
};

class Stage {
public:
    Stage(const GameData& game, bool plain) : game_(game), plain_(plain) {
        scene.environment.skyColor = {0.10f, 0.11f, 0.13f};
        scene.environment.ambientUp = {0.5f, 0.52f, 0.55f};
        scene.environment.ambientDown = {0.32f, 0.3f, 0.28f};
    }
    void add(const AnimatedModel& m, const std::vector<JointMatrix>& palette, const Mat4& placement) {
        Mesh mesh;
        mesh.name = m.def.name;
        mesh.vertices.resize(m.vertices.size());
        skinVertices(m.vertices.data(), m.weights.data(), m.vertices.size(), palette, mesh.vertices.data());
        mesh.indices = m.indices;
        for (const auto& p : m.parts) mesh.submeshes.push_back({p.firstIndex, p.indexCount, material(p.material), {}});
        scene.instances.push_back({uint32_t(scene.meshes.size()), placement});
        scene.meshes.push_back(std::move(mesh));
    }
    void clear() { scene.meshes.clear(), scene.instances.clear(); }
    Scene scene;

private:
    uint32_t material(const std::string& name) {
        auto [it, fresh] = materials_.try_emplace(name, uint32_t(scene.materials.size()));
        if (!fresh) return it->second;
        Material m;
        m.name = name;
        m.twoSided = true;
        m.baseColor = {0.55f, 0.55f, 0.55f, 1};
        std::vector<uint8_t> bytes;
        std::string error;
        MaterialDecl decl;
        const GameData::Hit hit = game_.find("material", name);
        if (!plain_ && hit && game_.read(hit, bytes, error) &&
            parseMaterial(name, std::string(bytes.begin(), bytes.end()), decl) && decl.kind == MaterialKind::Vmtr) {
            Texture t;
            if (!pages_.pagesWide()) pages_.open(game_.virtualTexturePath(decl.pageFile, ".pages"));
            if (pages_.pagesWide() && readRect(pages_, decl.mapping, t)) {
                m.albedoTexture = uint32_t(scene.textures.size());
                m.baseColor = {1, 1, 1, 1};
                scene.textures.push_back(std::move(t));
            }
        }
        if (m.albedoTexture == kNone && !plain_) std::printf("  no texture for %s\n", name.c_str());
        scene.materials.push_back(m);
        return it->second;
    }
    const GameData& game_;
    VtFile pages_;
    bool plain_;
    std::map<std::string, uint32_t> materials_;
};

int render(const GameData& game, const Options& o) {
    std::string error;
    AnimatedModel body;
    if (!loadAnimatedModel(game, o.def, o.skin, body, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    ClipLibrary clips(game);
    auto need = [&](const Md6Def& def, const std::string& name) {
        auto clip = clips.find(def, name);
        if (!clip) std::fprintf(stderr, "no clip %s\n", name.c_str());
        return clip;
    };
    const auto clip = need(body.def, o.clip);
    if (!clip) return 1;
    std::printf("%s: %zu joints, %zu vertices, %zu triangles, %zu materials\n%s: %d frames, %s, moves %g %g %g\n", o.def.c_str(),
                body.skeleton.size(), body.vertices.size(), body.indices.size() / 3, body.parts.size(), clip->name().c_str(),
                clip->frameCount(), clip->additive() ? "additive" : "absolute", double(clip->endRoot().translation.x),
                double(clip->endRoot().translation.y), double(clip->endRoot().translation.z));
    if (const AnimEvents* events = body.def.eventsOf(clip->name()))
        for (const AnimEvent& e : events->events) std::printf("  frame %d %s\n", e.frame, e.type.c_str());

    struct Prop {
        AnimatedModel model;
        const JointTag* tag;
        std::shared_ptr<const AnimClip> clip;
    };
    std::vector<Prop> props(o.props.size());
    for (size_t i = 0; i < props.size(); ++i) {
        const size_t eq = o.props[i].find('=');
        const std::string name = o.props[i].substr(0, eq);
        if (!loadAnimatedModel(game, name, "", props[i].model, error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
        props[i].tag = body.def.tag(name, "");
        if (!props[i].tag) return std::fprintf(stderr, "no tag for %s\n", name.c_str()), 1;
        if (eq != std::string::npos) props[i].clip = need(props[i].model.def, o.props[i].substr(eq + 1));
    }

    Image sheet;
    sheet.width = o.width * uint32_t(o.frames.size());
    sheet.height = o.height_;
    sheet.rgba.resize(size_t(sheet.width) * sheet.height * 4);
    Stage stage(game, o.plain);
    Pose pose, extra;
    std::vector<JointMatrix> model, palette;
    for (size_t i = 0; i < o.frames.size(); ++i) {
        stage.clear();
        const float frame = o.frames[i];
        if (clip->additive()) {
            pose = body.skeleton.bind;
            clip->sample(frame, body.skeleton, extra);
            addPose(pose, extra, 1, clip->jointWeights());
        } else {
            clip->sample(frame, body.skeleton, pose);
        }
        if (!o.upper.empty())
            if (const auto upper = need(body.def, o.upper)) {
                upper->sample(frame, body.skeleton, extra);
                blendPose(pose, extra, 1, body.skeleton.groups[Skeleton::Upper]);
            }
        if (!o.add.empty())
            if (const auto top = need(body.def, o.add)) {
                top->sample(frame, body.skeleton, extra);
                addPose(pose, extra, 1, top->jointWeights());
            }
        if (o.aimYaw != 0 || o.aimPitch != 0)
            if (const JointGroup* aim = body.def.group("headTrackingGroup", "aim"))
                turnJoints(body.skeleton, pose, jointShares(*aim, body.skeleton),
                           axisAngle({0, 0, 1}, radians(o.aimYaw)) * axisAngle({0, 1, 0}, -radians(o.aimPitch)));
        if (!o.motion) removeRootMotion(*clip, pose);
        modelMatrices(body.skeleton, pose, model);
        skinningPalette(body.skeleton, model, palette);
        stage.add(body, palette, Mat4());
        for (const Prop& p : props) {
            const Mat4 at = toMat4(toMatrix(tagTransform(*p.tag, body.skeleton, model)));
            Pose own = p.model.skeleton.bind;
            if (p.clip) p.clip->sample(frame, p.model.skeleton, own);
            std::vector<JointMatrix> m, pal;
            modelMatrices(p.model.skeleton, own, m);
            skinningPalette(p.model.skeleton, m, pal);
            stage.add(p.model, pal, at);
        }
        finalize(stage.scene);
        if (!validate(stage.scene, &error)) return std::fprintf(stderr, "scene: %s\n", error.c_str()), 1;
        RenderParams r;
        r.width = o.width, r.height = o.height_, r.supersample = 2;
        r.fovY = radians(o.fov);
        r.nearPlane = 1;
        r.threads = 2;
        r.cullBackFaces = false;
        if (o.normals) r.mode = ViewMode::Normals;
        float yaw = radians(o.yaw), pitch = radians(o.pitch);
        r.eye = Vec3{0, 0, o.height} - forwardFromAngles(yaw, pitch) * o.distance;
        if (o.eye) yaw = 0, pitch = 0, r.eye = -body.def.offset;
        r.view = viewFromAngles(r.eye, yaw, pitch);
        const Image image = renderSoftware(stage.scene, r);
        for (uint32_t y = 0; y < o.height_; ++y)
            std::memcpy(&sheet.rgba[(size_t(y) * sheet.width + i * o.width) * 4], image.pixel(0, y), size_t(o.width) * 4);
    }
    if (!writePng(o.out, sheet)) return std::fprintf(stderr, "cannot write %s\n", o.out.c_str()), 1;
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::string data, command, error;
    Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto value = [&]() -> const char* {
            if (i + 1 >= argc) std::fprintf(stderr, "%s needs a value\n", a.c_str()), std::exit(2);
            return argv[++i];
        };
        auto number = [&] { return float(std::atof(value())); };
        if (a == "--data") data = value();
        else if (a == "--def") o.def = value();
        else if (a == "--clip") o.clip = value();
        else if (a == "--skin") o.skin = value();
        else if (a == "--add") o.add = value();
        else if (a == "--upper") o.upper = value();
        else if (a == "--prop") o.props.push_back(value());
        else if (a == "--out") o.out = value();
        else if (a == "--yaw") o.yaw = number();
        else if (a == "--pitch") o.pitch = number();
        else if (a == "--distance") o.distance = number();
        else if (a == "--fov") o.fov = number();
        else if (a == "--height") o.height = number();
        else if (a == "--aim") {
            if (std::sscanf(value(), "%f,%f", &o.aimYaw, &o.aimPitch) != 2) return std::fprintf(stderr, "bad angles\n"), 2;
        }
        else if (a == "--eye") o.eye = true;
        else if (a == "--motion") o.motion = true;
        else if (a == "--normals") o.normals = true;
        else if (a == "--plain") o.plain = true;
        else if (a == "--frames") {
            o.frames.clear();
            for (const char* p = value(); *p;) {
                char* end;
                o.frames.push_back(std::strtof(p, &end));
                if (end == p) break;
                p = *end == ',' ? end + 1 : end;
            }
        } else if (a == "--size") {
            if (std::sscanf(value(), "%ux%u", &o.width, &o.height_) != 2 || !o.width || !o.height_ || o.width > 4096 || o.height_ > 4096)
                return std::fprintf(stderr, "bad size\n"), 2;
        } else if (command.empty()) command = a;
        else return std::fprintf(stderr, "unknown argument %s\n", a.c_str()), 2;
    }
    GameData game;
    if (data.empty() || !game.open(data, GameData::Mode::SinglePlayer, error))
        return std::fprintf(stderr, "cannot open the game data: %s\n", error.c_str()), 2;
    if (command == "check") return check(game);
    if (command == "render" && !o.frames.empty() && o.frames.size() <= 16) return render(game, o);
    std::fprintf(stderr, "usage: rageanim --data DIR check | render --def NAME --clip ALIAS --frames 0,5 --out sheet.png\n");
    return 2;
}
