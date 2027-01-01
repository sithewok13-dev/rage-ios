#include "engine/formats/rage_level.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <sstream>
#include <string_view>
#include <tuple>
#include <unordered_map>

#include "engine/formats/bcm.h"
#include "engine/formats/bimage.h"
#include "engine/formats/bmodel.h"
#include "engine/render/cutout.h"
#include "engine/formats/environment.h"
#include "engine/formats/foliage.h"
#include "engine/formats/particle_decl.h"
#include "engine/formats/level.h"
#include "engine/formats/material.h"
#include "engine/formats/material_motion.h"
#include "engine/formats/page_atlas.h"
#include "engine/formats/texture_packer.h"
#include "engine/formats/screen_video.h"
#include "engine/formats/vt.h"
#include "engine/render/look.h"
#include "engine/render/shine.h"
#include "engine/render/simplify.h"

namespace rage {
namespace {

constexpr size_t kMinPageBudget = size_t(48) << 20;
constexpr size_t kChunkTriangles = 12000;       // static geometry is merged into pieces of about this size
constexpr size_t kRepeatedTriangles = 20000;    // objects adding more than this by being copied stay instances
constexpr float kRepeatSlack = 1e-3f;
constexpr uintmax_t kEmptyPageFile = 4096;     // no page fits into less
// Plants: how far they are drawn, small ones and tall ones, and the squares of ground that they are drawn by.
constexpr size_t kPlantPieces = 4;            // that a picture is cut into, see cutout(). More hardly save anything
constexpr float kPlantPieceSaves = 0.03f;     // of a picture, by one more
constexpr size_t kPlantBytes = size_t(20) << 20;  // of all plants of a level; with more, their pictures are cut into fewer pieces
constexpr float kNearPlants = 85, kFarPlants = 170, kPlantSquare = 40;  // metres
constexpr float kTallPlant = 55;                                        // units
constexpr uint32_t kPlantPicture = 256;                                 // most pixels along a side
constexpr float kGlowOffset = 0.25f;  // glow layers sit this far in front of their surface

std::string_view text(const std::vector<uint8_t>& b) { return {reinterpret_cast<const char*>(b.data()), b.size()}; }
bool startsWith(const std::string& s, const char* p) { return s.compare(0, std::strlen(p), p) == 0; }
bool endsWith(const std::string& s, const char* p) {
    const size_t n = std::strlen(p);
    return s.size() >= n && s.compare(s.size() - n, n, p) == 0;
}
Vec3 vec(const float* f) { return {f[0], f[1], f[2]}; }

// How a surface's material is drawn.
struct SurfaceLook {
    enum class Kind { Hidden, Plain, ByPart, SkyBox } kind = Kind::Hidden;
    uint32_t material = kNone;        // Plain: index into Scene::materials
    bool mapped = false;              // Plain: texture coordinates repeat within `mapping`
    VirtualMapping mapping;
    uint32_t glow = kNone;            // Plain: an extra layer on top
    bool vertexColor = false;         // Plain: multiply by the model's colours
    bool blended = false;             // Plain: also by the colour of the entity
    bool water = false;               // Plain: the model's colours are masks, if it has any of that kind
    int spriteType = 0;               // Plain: RenderProg::spriteType, becomes a Glow
    uint32_t faces[6] = {};           // SkyBox: materials for +x -x +y -y +z -z
    uint32_t clouds[3] = {kNone, kNone, kNone};  // SkyBox: layers above, the first one higher than the others
};

// Builds materials and small textures on demand, by material name.
class Materials {
public:
    Materials(const GameData& game, Scene& scene, BlockFormats formats, RageLevelReport& report)
        : game_(game), scene_(scene), formats_(formats), report_(report) {
        std::vector<uint8_t> bytes;
        std::string error;
        for (const auto& archive : game.archives())
            for (const ResourceEntry& e : archive->entries()) {
                if (e.type != "renderProg" && e.type != "renderprog") continue;
                if (!endsWith(std::string(e.file), ".decl")) continue;
                RenderProg prog;
                if (archive->read(e, bytes, error) && parseRenderProg(std::string(e.name), std::string(text(bytes)), prog))
                    programs_.add(std::move(prog));
            }
    }

    size_t maxImageSize = 16384;
    bool forSprites = false;  // for now; see kSpriteMeshes
    bool bends = false;       // LoadOptions::bends
    std::string around;       // what drops of water reflect: see loadSurroundings()
    std::string screenOf;     // for now: the entity whose screen it is; empty: screens are left out

    // One texture with the pictures of the plants and their places in it, by foliage decl. An empty rectangle
    // stands for a picture that is missing. `pieces`: those parts of each that show something, see cutout().
    // `cards`: how many show each. Returns the material, or kNone without any picture.
    uint32_t plantMaterial(const std::vector<std::string>& decls, std::vector<Vec4>& rects, std::vector<std::vector<Vec4>>& pieces, const std::vector<size_t>& cards) {
        struct Picture {
            uint32_t w = 0, h = 0, x = 0, y = 0;
            std::vector<uint8_t> px;
        };
        std::map<std::string, Picture> pictures;  // by image
        std::vector<std::string> images;          // by decl
        for (const std::string& name : decls) {
            images.emplace_back();
            MaterialDecl material;
            std::vector<uint8_t> bytes;
            std::string error;
            GameData::Hit hit = game_.find("foliage", name);
            if (!hit || !game_.read(hit, bytes, error)) continue;
            const std::string wanted = foliageMaterial(std::string(text(bytes)));
            hit = game_.find("material", wanted);
            if (!hit || !game_.read(hit, bytes, error) || !parseMaterial(wanted, std::string(text(bytes)), material)) continue;
            const std::string* image = material.mainImage();
            if (!image) image = material.image("transsortmap");
            if (!image) continue;
            auto [it, fresh] = pictures.try_emplace(*image);
            Picture& p = it->second;
            if (fresh && !readImage(*image, kPlantPicture, p.w, p.h, p.px)) p = Picture();
            if (p.w) images.back() = *image;
        }
        // Rows of pictures, tall ones first, on places that are multiples of 32, so that five levels stay apart.
        std::vector<Picture*> order;
        size_t area = 0;
        for (auto& p : pictures)
            if (p.second.w) order.push_back(&p.second), area += size_t(p.second.w + 31) / 32 * 32 * ((p.second.h + 31) / 32 * 32);
        rects.assign(decls.size(), {0, 0, 0, 0});
        pieces.assign(decls.size(), {});
        if (order.empty()) return kNone;
        std::stable_sort(order.begin(), order.end(), [](const Picture* a, const Picture* b) { return a->h > b->h; });
        uint32_t wide = 256;
        while (size_t(wide) * wide < area) wide *= 2;
        uint32_t x = 0, y = 0, row = 0;
        for (Picture* p : order) {
            const uint32_t w = (p->w + 31) / 32 * 32, h = (p->h + 31) / 32 * 32;
            if (x + w > wide) x = 0, y += row, row = 0;
            p->x = x, p->y = y;
            x += w, row = std::max(row, h);
        }
        const uint32_t high = y + row;
        std::vector<uint8_t> px(size_t(wide) * high * 4);
        for (Picture* p : order) {
            // What cannot be seen gets the average colour: it shows at the edges.
            uint64_t sum[3] = {}, count = 1;
            for (size_t i = 0; i < p->px.size(); i += 4)
                if (p->px[i + 3] > 127) sum[0] += p->px[i], sum[1] += p->px[i + 1], sum[2] += p->px[i + 2], ++count;
            for (size_t i = 0; i < p->px.size(); i += 4)
                if (p->px[i + 3] < 16)
                    for (size_t k = 0; k < 3; ++k) p->px[i + k] = uint8_t(sum[k] / count);
            for (uint32_t j = 0; j < p->h; ++j) std::memcpy(&px[(size_t(p->y + j) * wide + p->x) * 4], &p->px[size_t(j) * p->w * 4], size_t(p->w) * 4);
        }
        for (size_t i = 0; i < decls.size(); ++i) {
            if (images[i].empty()) continue;
            const Picture& p = pictures[images[i]];
            rects[i] = {(float(p.x) + 1) / float(wide), (float(p.y) + 1) / float(high), (float(p.w) - 2) / float(wide), (float(p.h) - 2) / float(high)};
        }
        // One piece needs no more memory than the whole picture, and is most of the gain.
        for (size_t most = kPlantPieces, bytes = 2 * kPlantBytes; most > 0 && bytes > kPlantBytes; --most) {
            bytes = 0;
            parallelFor(decls.size(), [&](size_t i, unsigned) {
                if (images[i].empty()) return true;
                const Picture& p = pictures.at(images[i]);
                pieces[i] = cutout(p.px, p.w, p.h, most, kPlantPieceSaves);
                return true;
            });
            for (size_t i = 0; i < decls.size(); ++i) {
                if (images[i].empty()) continue;
                bytes += cards[i] * pieces[i].size() * (4 * sizeof(Vertex) + 6 * sizeof(uint32_t));
            }
        }
        Texture full = makeTextureRGBA8("", wide, high, std::move(px)), t;
        const uint32_t levels = std::min<uint32_t>(5, uint32_t(full.mips.size()));
        t.width = wide, t.height = high, t.srgb = full.srgb;
        t.data.resize(layoutMips(t, levels));
        std::memcpy(t.data.data(), full.data.data(), t.data.size());
        Material m;
        m.name = "plants";
        m.unlit = true, m.twoSided = true;
        m.alphaMode = AlphaMode::Mask, m.alphaCutoff = 0.4f;
        m.softEdge = true;  // cut hard, thin leaves would vanish in the distance or run together
        m.albedoTexture = pack(std::move(t), "plants", [formats = formats_](const Texture& x) { return compressTexture(x, true, formats); });
        return addMaterial(m);
    }

    // The pictures of a light that is thrown on the walls, and how it changes. False if its material does not say so.
    bool throwing(const std::string& name, Vec4 color, ThrownLight& light) {
        MaterialDecl decl;
        std::vector<uint8_t> bytes;
        std::string error;
        const GameData::Hit hit = game_.find("material", name);
        if (!hit || !game_.read(hit, bytes, error) || !parseMaterial(name, std::string(text(bytes)), decl)) return false;
        const std::string* program = decl.program("stageprogram");
        if (!program || !startsWith(*program, "blendlight")) return false;
        light.shades = program->find("invfilter") != std::string::npos, light.fogged = program->find("nofog") == std::string::npos;
        const auto picture = [&](const char* slot, const char* common) {
            const std::string* image = decl.image(slot);
            const std::string wanted = image ? *image : common;
            const bool built = wanted.empty() || startsWith(wanted, "_");  // the game's own, white
            if (std::string(slot) == "lightfalloffmap" && (built || endsWith(wanted, "nofalloff"))) return softEnds();
            if (built) return kNone;
            const auto [it, fresh] = textures_.try_emplace({"thrown/" + wanted, 0}, kNone);
            if (fresh) it->second = loadImage(wanted, SurfaceBlend::Alpha, false, false, 0, false);
            if (it->second == kNone) ++report_.missingTextures;
            return it->second;
        };
        light.picture = picture("lightprojectmap", "lights/squarelight1.tga"), light.falloff = picture("lightfalloffmap", "lights/squarelight1.tga");
        const MotionTables tables = [&](const std::string& table) { return motionTable(table); };
        light.color = readMotion(decl, "lightcolor", color, tables), light.turn = readMotion(decl, "lightrotation", {}, tables);
        return true;
    }

    // Of the light of a shot, see Shine. kNone if the game has none.
    uint32_t roundLight() {
        const std::string image = "lights_blended/round";
        return findImage(image) ? loadImage(image, SurfaceBlend::Alpha, false, false, 0, false) : kNone;
    }

    // Those of the scene's textures that were added until now are there after this. More may follow, and then another call.
    const TexturePacker& finish() { return packer_.finish(scene_.textures), packer_; }

    // Of what is known already, any number of threads may ask at once.
    const SurfaceLook& look(const std::string& name) {
        const std::string& key = !screenOf.empty() ? screenTexture(screenOf) + "/" + name : forSprites ? kSpriteMeshes + name : name;
        if (const auto known = looks_.find(key); known != looks_.end()) return known->second;
        SurfaceLook& made = looks_[key];
        made = make(name);
        return made;
    }

private:
    // For lights that say they do not fade towards the ends of their box: they do, a little, or a line would cross the walls
    // where the box ends (ours, not the game's).
    uint32_t softEnds() {
        const auto [it, fresh] = textures_.try_emplace({"thrown/soft ends", 0}, kNone);
        if (!fresh) return it->second;
        constexpr uint32_t kLong = 64;
        std::vector<uint8_t> px(size_t(kLong) * 4 * 4, 255);
        for (uint32_t i = 0; i < kLong * 4; ++i) {
            const float x = (float(i % kLong) + 0.5f) / kLong, t = clampf(std::min(x, 1 - x) / 0.25f, 0, 1);
            px[i * 4 + 3] = uint8_t(t * t * (3 - 2 * t) * 255 + 0.5f);
        }
        return it->second = addTexture(makeTextureRGBA8("", kLong, 4, std::move(px)), "soft ends");
    }

    std::shared_ptr<const MotionTable> motionTable(const std::string& name) {
        const auto [it, fresh] = tables_.try_emplace(name);
        std::vector<uint8_t> bytes;
        std::string error;
        const GameData::Hit at = fresh ? game_.find("table", name) : GameData::Hit();
        if (at && game_.read(at, bytes, error)) it->second = parseMotionTable(text(bytes));
        return it->second;
    }

    // What of its picture moves, and its colour if that does. `number`: "1" for a second pair of coordinates.
    void setMotion(uint32_t material, const MaterialDecl& decl, const std::string& number = "", bool colored = true) {
        const MotionTables tables = [&](const std::string& table) { return motionTable(table); };
        MaterialMotion m;
        m.across = readMotion(decl, "smatrix" + number, {1, 0, 0, 0}, tables), m.down = readMotion(decl, "tmatrix" + number, {0, 1, 0, 0}, tables);
        if (colored) m.color = readMotion(decl, "color", {1, 1, 1, 1}, tables), m.colored = m.color.moves();
        m.hops = hops(m.across) || hops(m.down);
        if (m.across.moves() || m.down.moves() || m.colored) scene_.materials[material].motion = std::make_shared<MaterialMotion>(std::move(m));
    }

    // A layer of clouds over the sky, or kNone. Light that is only added, as bright as `scale`.
    uint32_t cloudMaterial(const std::string& name, const std::string* image, const MaterialDecl& decl, const char* scale, const std::string& number) {
        if (!image) return kNone;
        const uint32_t made = imageMaterial(name + " clouds", *image, SurfaceBlend::Add, false, true, true);
        if (made == kNone) return kNone;
        float c[4] = {1, 1, 1, 1};
        decl.constant(scale, c);
        scene_.materials[made].baseColor = {srgbToLinear(clampf(c[0], 0, 8)), srgbToLinear(clampf(c[1], 0, 8)), srgbToLinear(clampf(c[2], 0, 8)), 1};
        setMotion(made, decl, number, false);
        return made;
    }

    uint32_t addMaterial(Material m) {
        scene_.materials.push_back(std::move(m));
        return uint32_t(scene_.materials.size()) - 1;
    }

    SurfaceLook make(const std::string& wanted) {
        const bool shieldless = endsWith(wanted, kShieldless);
        const std::string name = shieldless ? wanted.substr(0, wanted.size() - std::strlen(kShieldless)) : wanted;
        SurfaceLook look;
        MaterialDecl decl;
        std::vector<uint8_t> bytes;
        std::string error;
        const GameData::Hit hit = game_.find("material", name);
        Material m;
        m.name = name;
        if (!hit || !game_.read(hit, bytes, error) || !parseMaterial(name, std::string(text(bytes)), decl)) {
            ++report_.missingTextures;
            m.baseColor = {0.3f, 0.3f, 0.3f, 1};
            look.kind = SurfaceLook::Kind::Plain;
            look.material = addMaterial(m);
            return look;
        }
        SurfaceState state = surfaceState(decl, programs_);
        m.twoSided = state.state.cull == CullMode::None;
        switch (decl.kind) {
            case MaterialKind::Nothing: break;
            case MaterialKind::VmtrByPart: look.kind = SurfaceLook::Kind::ByPart; break;
            case MaterialKind::Unique: {
                look.kind = SurfaceLook::Kind::Plain;
                const std::string* stage = decl.program("stageprogram");
                look.material = pageMaterial(decl.pageFile, true, state.alphaTest, state.alphaTest, false, stage && startsWith(*stage, "landuniquebump"));
                if (look.material != kNone) break;
                ++report_.missingTextures;
                m.baseColor = {0.35f, 0.32f, 0.28f, 1};
                look.material = addMaterial(m);
                break;
            }
            case MaterialKind::Vmtr:
                if (state.blend == SurfaceBlend::Premultiplied && name != "default") {  // that one is a black lid, one texel large
                    look.material = menuPicture(decl);
                    if (look.material != kNone) look.kind = SurfaceLook::Kind::Plain, look.vertexColor = look.blended = true;
                    break;
                }
                look.kind = SurfaceLook::Kind::Plain;
                look.mapped = true;
                look.mapping = decl.mapping;
                look.material = pageMaterial(decl.pageFile, false, state.alphaTest, m.twoSided, state.blend == SurfaceBlend::Add, state.blend != SurfaceBlend::Add, state.blend != SurfaceBlend::Add ? grazingOf(decl) : Grazing{});  // holograms, the shine on an eye
                if (look.material == kNone) {
                    ++report_.missingTextures;
                    m.baseColor = {0.3f, 0.3f, 0.3f, 1};
                    look.material = addMaterial(m);
                }
                if (decl.program("addprogram") && decl.mainImage()) {
                    look.glow = imageMaterial(name + " glow", *decl.mainImage(), SurfaceBlend::Add, false, m.twoSided, false);
                    if (look.glow != kNone) scene_.materials[look.glow].glare = glareOf(decl), setMotion(look.glow, decl);
                }
                break;
            case MaterialKind::Images: {
                const std::string* stage = decl.program("stageprogram");
                if (const std::string* on = decl.image("transmap"); on && *on == "_gui") {  // what the entity shows
                    if (screenOf.empty()) break;
                    m.unlit = true, m.alphaMode = AlphaMode::Blend, m.glow = state.blend == SurfaceBlend::Add ? 1 : 0;
                    m.albedoTexture = screenPicture();
                    look.kind = SurfaceLook::Kind::Plain;
                    look.material = addMaterial(m);
                    break;
                }
                if (stage && (startsWith(*stage, "watersurface") || startsWith(*stage, "flowingwater"))) {
                    look.kind = SurfaceLook::Kind::Plain;
                    look.material = waterMaterial(decl), look.water = true;
                    break;
                }
                if (forSprites && stage && (*stage == "particleenvadd" || *stage == "particleenvblend")) {
                    look.kind = SurfaceLook::Kind::Plain;
                    look.material = dropMaterial(decl, *stage == "particleenvadd"), look.blended = true, look.vertexColor = true;
                    if (look.material == kNone) look.kind = SurfaceLook::Kind::Hidden;
                    break;
                }
                if (forSprites && bends && stage && *stage == "particleheathaze" && decl.mainImage()) {
                    look.material = imageMaterial(name, *decl.mainImage(), SurfaceBlend::Alpha, false, true, false);
                    if (look.material == kNone) break;
                    look.kind = SurfaceLook::Kind::Plain, look.blended = true;
                    float scale[4] = {1, 0, 0, 0};
                    decl.constant("distortionscale", scale);
                    scene_.materials[look.material].bends = clampf(scale[0], 0.01f, 1);
                    break;
                }
                const std::string* blend = decl.program("blendprogram");
                RenderProg prog;
                if (stage && blend && startsWith(*stage, "environment") && programs_.resolve(*blend, prog))
                    state.blend = classifyBlend(prog.state);  // of the tint; what it reflects comes with mirrorOf()
                const bool sky = stage && startsWith(*stage, "sky");
                if (stage && startsWith(*stage, "skybox") && decl.image("envmap")) {
                    look.kind = SurfaceLook::Kind::SkyBox;
                    for (uint32_t f = 0; f < 6; ++f) {
                        look.faces[f] = imageMaterial(name, *decl.image("envmap"), SurfaceBlend::Opaque, false, true, true, f);
                        if (look.faces[f] == kNone) look.kind = SurfaceLook::Kind::Hidden;
                    }
                    const char* const layers[3] = {"transmap", "transmap1", "transmap2"};
                    for (size_t l = 0; l < 3 && *stage == "skyboxmerge"; ++l) look.clouds[l] = cloudMaterial(name, decl.image(layers[l]), decl, "color", l == 2 ? "1" : "");
                    break;
                }
                const std::string* image = sky && decl.image("spare1map") ? decl.image("spare1map") : decl.mainImage();
                std::string scaled;
                if (const std::string* scale = decl.image(shieldless ? "transmap1" : "transmap2"); scale && image && stage && *stage == "regimesuitlights")
                    if (addScaled(*image, *scale, scaled)) image = &scaled;
                if (!image && forSprites) image = decl.image("transsortmap");
                const Vec4 mirror = stage && startsWith(*stage, "environment") && !forSprites ? mirrorOf(decl, image) : Vec4{0, 0, 0, 0};
                // Some are nothing but a reflection.
                const bool clear = !image && mirror.x + mirror.y + mirror.z > 0;
                if (clear) image = decl.image("sparespecularmap");
                // Splinters and the like, whose program does not say how it blends: their pictures say by alpha where there is something.
                if (forSprites && stage && startsWith(*stage, "particlestaticmesh") && state.blend == SurfaceBlend::Opaque) state.blend = SurfaceBlend::Alpha, state.alphaTest = false;
                if (!image || state.blend == SurfaceBlend::Other) break;
                // A light without a picture, meant for the glow around bright things: here it would be a white board.
                if (forSprites && stage && *stage == "softparticleaddemissive") break;
                look.material = imageMaterial(name, *image, state.blend, state.alphaTest, m.twoSided, sky, 0, stage && stage->find("noalpha") != std::string::npos,
                                              forSprites && stage && (*stage == "decalfilter" || *stage == "decalblend" || *stage == "decaladd"));
                if (look.material == kNone) break;
                Material& made = scene_.materials[look.material];
                if (stage && startsWith(*stage, "eyehighquality")) made.unlit = false;  // they do not shine by themselves
                if (made.alphaMode == AlphaMode::Blend && !made.filter && !sky) made.glare = glareOf(decl);
                if (made.alphaMode == AlphaMode::Blend) made.mirror = mirror;
                made.nearFade = state.nearFade, made.softDepth = state.softDepth, made.edgeFade = state.edgeFade;
                // One that changes with time is an expression, and stays as it is.
                if (float c[4]; decl.constant("color", c)) {
                    const bool counts = state.blend == SurfaceBlend::Alpha || state.blend == SurfaceBlend::AddAlpha;
                    made.baseColor = {srgbToLinear(std::max(c[0], 0.0f)), srgbToLinear(std::max(c[1], 0.0f)), srgbToLinear(std::max(c[2], 0.0f)), counts ? clampf(c[3], 0, 1) : 1};
                }
                if (clear) made.baseColor = {0, 0, 0, 1};
                if (!sky) setMotion(look.material, decl);
                if (stage && *stage == "skydrawandscroll") look.glow = cloudMaterial(name, decl.image("transmap"), decl, "cloudscale", "");
                // Some skies have a second picture, of what is bright in them, that is drawn only for the glare.
                if (const std::string* add = decl.program("addprogram"); sky && look.glow == kNone && add && *add == "skyadd" && decl.image("transmap")) {
                    look.glow = imageMaterial(name + " light", *decl.image("transmap"), SurfaceBlend::Add, false, m.twoSided, true);
                    if (look.glow != kNone) scene_.materials[look.glow].glare = Glare::Sky;
                }
                look.kind = SurfaceLook::Kind::Plain;
                look.vertexColor = !sky && !startsWith(*image, "_video");  // which is black on some screens
                look.blended = !sky && state.blend != SurfaceBlend::Opaque;
                look.spriteType = state.spriteType;
                break;
            }
        }
        return look;
    }

    // Material::mirror. Which way its relief leans is left out. If only one picture is there for both the tint and how much is
    // reflected, that is looked at; of another only the mean counts.
    Vec4 mirrorOf(const MaterialDecl& decl, const std::string* picture) const {
        const std::string* how = decl.image("sparespecularmap");
        if (!how) return {0, 0, 0, 0};
        float scale[4] = {1, 1, 1, 1};
        decl.constant("envscale", scale);
        Vec3 c{1, 1, 1};
        const bool same = !picture || normalizeImageName(*picture) == normalizeImageName(*how);
        if (const std::vector<float> v = constantColor(*how); startsWith(normalizeImageName(*how), "constantcolor")) {
            if (v.size() < 3) return {0, 0, 0, 0};
            c = {v[0], v[1], v[2]};
        } else if (!same) {
            Vec3 mean;
            averageColor(*how, mean);
            const Vec4 q = screenColor(Vec4{mean.x, mean.y, mean.z, 1});
            c = {q.x, q.y, q.z};
        }
        const auto part = [&](float x) { return srgbToLinear(clampf(x * scale[0], 0, 1)); };  // a few ask for several times all of it
        return {part(c.x), part(c.y), part(c.z), same && !startsWith(normalizeImageName(*how), "constantcolor") ? 1.0f : 0.0f};
    }

    // Some programs draw what shines both into the picture and into the glare around it, others only into the latter:
    // particles have those besides the one that shows them.
    Glare glareOf(const MaterialDecl& decl) const {
        RenderProg prog;
        for (const char* slot : {"stageprogram", "addprogram"})
            if (const std::string* name = decl.program(slot); name && programs_.resolve(*name, prog)) {
                if (prog.stageSort == "sortemit") return Glare::Light;
                if (prog.stageSort == "sortemitonly") return Glare::Particle;
            }
        return Glare::None;
    }

    // Material::grazing and grazingShine; all 0 without.
    using Grazing = std::array<float, 7>;
    static Grazing grazingOf(const MaterialDecl& decl) {
        Grazing g{};
        float v[4];
        if (!decl.constant("viewgraze", v) || !(v[0] > 0)) return g;
        g[3] = clampf(v[0], 0.01f, 4);
        if (decl.constant("grazingdiffusecolor", v))
            for (size_t i = 0; i < 3; ++i) g[i] = clampf(v[i], 0, 4);
        if (decl.constant("grazingspecularcolor", v))
            for (size_t i = 0; i < 3; ++i) g[4 + i] = clampf(v[i], 0, 4);
        return g;
    }

    // The material for everything that shows pages of one file in the same way, or kNone without the file.
    // Surfaces of the level (`baked`) are already lit, and shown as they are stored: only what is not baked is doubled
    // (LightField::scale).
    uint32_t pageMaterial(const std::string& file, bool baked, bool masked, bool twoSided, bool glows = false, bool reflects = false, const Grazing& grazing = {}) {
        const auto source = std::make_tuple(file, baked, masked);
        auto known = sources_.find(source);
        if (known == sources_.end()) {
            PageFileSource::Options o;
            o.masked = masked, o.formats = formats_;
            auto pages = std::make_shared<PageFileSource>(game_.virtualTexturePath(file, ".pages"), o);
            uint32_t index = kNone;
            if (pages->usable()) {
                index = uint32_t(scene_.virtualTextures.size());
                pageFiles_[index] = pages;
                scene_.virtualTextures.push_back(std::move(pages));
            } else if (std::error_code ec; std::filesystem::file_size(game_.virtualTexturePath(file, ".pages"), ec) > kEmptyPageFile || ec) {
                // Some levels come with an empty one, as their picture is in another; that is not missing.
                const std::string name = "virtualtextures/" + file + ".pages";
                std::vector<std::string>& missing = scene_.missingFiles;
                if (std::find(missing.begin(), missing.end(), name) == missing.end()) missing.push_back(name);
            }
            known = sources_.emplace(source, index).first;
        }
        if (known->second == kNone) return kNone;
        if (reflects) pageFiles_[known->second]->setShines();
        auto [it, fresh] = pageMaterials_.try_emplace(std::make_tuple(known->second, twoSided, glows, reflects, grazing));
        if (fresh) {
            Material m;
            m.name = file + (masked ? " masked" : "") + (twoSided ? " two-sided" : "") + (glows ? " added" : "");
            m.unlit = baked;
            m.alphaMode = glows ? AlphaMode::Blend : masked ? AlphaMode::Mask : AlphaMode::Opaque;
            m.glow = glows ? 1 : 0, m.glare = glows ? Glare::Light : Glare::None;
            m.twoSided = twoSided;
            m.virtualTexture = known->second, m.reflects = reflects;
            m.grazing = {grazing[0], grazing[1], grazing[2], grazing[3]}, m.grazingShine = {grazing[4], grazing[5], grazing[6]};
            it->second = addMaterial(m);
        }
        return it->second;
    }

    // A picture made for menus on a surface of the level, as the light shafts in the hall of the power plant's boss. Its program
    // does not say how it blends. Its vertex colours are nearly black there, as of what only adds light, and so it does here.
    uint32_t menuPicture(const MaterialDecl& decl) {
        VtFile pages;
        const VirtualMapping& at = decl.mapping;
        int w = 0, h = 0;
        std::vector<uint8_t> px;
        if (!pages.open(game_.virtualTexturePath(decl.pageFile, ".pages")) || !readVtPicture(pages, {at.scaleS, at.scaleT, at.biasS, at.biasT}, 512, w, h, px)) {
            ++report_.missingTextures;
            return kNone;
        }
        Material m;
        m.name = decl.name;
        m.unlit = m.twoSided = true;
        m.alphaMode = AlphaMode::Blend, m.glow = 1;
        m.albedoTexture = addTexture(makeTextureRGBA8("", uint32_t(w), uint32_t(h), std::move(px)), decl.name);
        return addMaterial(m);
    }

    // An unlit material showing one image, or kNone.
    uint32_t imageMaterial(const std::string& name, const std::string& image, SurfaceBlend blend, bool alphaTest,
                           bool twoSided, bool sky, uint32_t face = 0, bool ignoresAlpha = false, bool round = false) {
        Material m;
        m.name = name;
        m.unlit = true, m.sky = sky;
        m.twoSided = twoSided;
        m.filter = blend == SurfaceBlend::Multiply || blend == SurfaceBlend::MultiplyAlpha;
        if (m.filter) blend = ignoresAlpha || blend == SurfaceBlend::Multiply ? SurfaceBlend::Add : SurfaceBlend::Alpha;
        else if (blend == SurfaceBlend::Add || blend == SurfaceBlend::AddAlpha) m.glow = 1;
        m.alphaMode = blend != SurfaceBlend::Opaque ? AlphaMode::Blend : alphaTest ? AlphaMode::Mask : AlphaMode::Opaque;
        const auto key = std::make_pair(image, int(blend) + 16 * int(face) + (forSprites ? 1024 : 0) + (round ? 2048 : 0));
        auto it = textures_.find(key);
        if (it == textures_.end()) it = textures_.emplace(key, loadImage(image, blend, alphaTest, sky, face, round)).first;
        if (it->second == kNone) {
            ++report_.missingTextures;
            if (blend != SurfaceBlend::Opaque) return kNone;
            m.baseColor = {0.2f, 0.2f, 0.2f, 1};
        }
        m.albedoTexture = it->second;
        if (const auto use = uses_.find(it->second); use != uses_.end() && m.alphaMode == AlphaMode::Blend && !m.filter) m.use = use->second;
        return addMaterial(m);
    }

    uint32_t waterMaterial(const MaterialDecl& decl) {
        Material m;
        m.name = decl.name;
        m.unlit = true, m.twoSided = true;
        m.alphaMode = AlphaMode::Blend;
        m.water = 2.5f * kRageUnitsPerMeter;
        float c[4] = {0.1f, 0.1f, 0.08f, 0};
        decl.constant("waterfognearcolor", c);
        // The game goes from this to the far one with the depth of what is below, which is not known here.
        float far[4] = {c[0], c[1], c[2], 0};
        decl.constant("waterfogfarcolor", far);
        for (int k = 0; k < 3; ++k) c[k] = clampf((c[k] + far[k]) / 2, 0, 1);
        if (const std::string* around = decl.image("envmap")) averageColor(*around, m.reflection), m.waterShows = *around;
        float rough[4] = {2, 0, 0, 0};  // what the game takes if nothing is said
        decl.constant("waterpowermip", rough);
        m.waterRough = int(clampf(rough[0], 0, 3));
        readWaterWaves(decl, m.waterWaves);
        // Those are colours of the screen, and half as bright again there. Others are kept linear.
        const auto seen = [&](int k) { return srgbToLinear(clampf(1.5f * c[k], 0, 1)); };
        m.baseColor = {seen(0), seen(1), seen(2), 0.72f};
        const std::string *waves = decl.image("sparebumpmap"), *foam = decl.image("transmap");
        if (waves) m.albedoTexture = waterTexture(*waves, foam ? *foam : std::string());
        return addMaterial(m);
    }

    // Drops, splashes and ripples, which are nothing but a reflection.
    uint32_t dropMaterial(const MaterialDecl& decl, bool adds) {
        const std::string *bumps = decl.image("sparebumpmap"), *shape = decl.image("sparespecularmap");
        uint32_t w = 0, h = 0, sw = 0, sh = 0;
        std::vector<uint8_t> slopes, mask, fitting;
        if (!bumps || !shape || !readImage(*shape, 256, w, h, mask) || !readImage(*bumps, 256, sw, sh, slopes)) return kNone;
        if (!surroundings_.mips && !loadSurroundings(game_, around, surroundings_)) return kNone;
        for (size_t y = 0; y < h; ++y)
            for (size_t x = 0; x < w; ++x) {
                const uint8_t* from = &slopes[(y * sh / h * sw + x * sw / w) * 4];
                fitting.insert(fitting.end(), from, from + 4);
            }
        Material m;
        m.name = decl.name;
        m.unlit = true, m.twoSided = true;
        m.alphaMode = AlphaMode::Blend, m.glow = adds ? 1.0f : 0.0f;
        m.albedoTexture = addTexture(makeTextureRGBA8("", w, h, paintDrops(surroundings_, fitting, mask)), "drops " + *shape);
        return addMaterial(m);
    }

    // Everything that a surface of water needs in one: the slopes of its waves in red and green, foam in blue and how
    // bright that is in alpha.
    uint32_t waterTexture(const std::string& waves, const std::string& foam) {
        constexpr uint32_t kSize = 256;
        const auto [known, fresh] = waters_.try_emplace(waves + "|" + foam, kNone);
        if (!fresh) return known->second;
        uint32_t w = 0, h = 0, fw = 0, fh = 0;
        std::vector<uint8_t> slopes, white;
        if (!readImage(waves, kSize, w, h, slopes)) return kNone;
        if (foam.empty() || !readImage(foam, kSize, fw, fh, white)) white.clear();
        std::vector<uint8_t> px(kSize * kSize * 4, 0);
        for (uint32_t y = 0; y < kSize; ++y)
            for (uint32_t x = 0; x < kSize; ++x) {
                uint8_t* p = &px[(y * kSize + x) * 4];
                const uint8_t* n = &slopes[(y * h / kSize * w + x * w / kSize) * 4];
                p[0] = n[3], p[1] = n[1];  // as such maps are packed
                if (white.empty()) continue;
                const uint8_t* q = &white[(y * fh / kSize * fw + x * fw / kSize) * 4];
                p[2] = q[3], p[3] = uint8_t((q[0] * 54 + q[1] * 183 + q[2] * 19) >> 8);
            }
        return known->second = addTexture(makeTextureRGBA8("", kSize, kSize, std::move(px), false), "water " + waves);
    }

    GameData::Hit findImage(const std::string& name) const {
        const std::string wanted = normalizeImageName(name);
        GameData::Hit hit = game_.find("image", wanted);
        if (!hit) hit = game_.find("atlas", wanted);
        if (!hit) hit = game_.findFile(bimagePath(wanted));
        return hit;
    }

    // The largest level of an image that fits.
    bool readImage(const std::string& name, uint32_t limit, uint32_t& w, uint32_t& h, std::vector<uint8_t>& px) const {
        BImage image;
        std::vector<uint8_t> bytes;
        std::string error;
        const GameData::Hit hit = findImage(name);
        if (!hit || !game_.read(hit, bytes, error) || !parseBImage(std::move(bytes), image)) return false;
        uint32_t skip = 0;
        while (skip + 1 < image.levelCount && std::max(image.width, image.height) >> skip > limit) ++skip;
        const BImageLevel* l = image.find(skip);
        if (!l || !l->width || !l->height || std::max(l->width, l->height) > 4 * limit || !decodeBImage(image, *l, px)) return false;
        w = l->width, h = l->height;
        return px.size() == size_t(w) * h * 4;
    }

    // Light whose colour is looked up in the first row of `scale` by how bright `image` is. From then on imageMaterial() knows it as `name`.
    bool addScaled(const std::string& image, const std::string& scale, std::string& name) {
        name = image + " on " + scale;
        const auto key = std::make_pair(name, int(SurfaceBlend::Add) + (forSprites ? 1024 : 0));
        if (textures_.count(key)) return true;
        uint32_t w = 0, h = 0, n = 0, rows = 0;
        std::vector<uint8_t> px, colors;
        if (!readImage(image, uint32_t(maxImageSize), w, h, px) || !readImage(scale, 1024, n, rows, colors)) return false;
        for (size_t i = 0; i < px.size(); i += 4) {
            const float at = std::max(0.0f, clampf(float(px[i]) / 255, 0.01f, 0.9f) * float(n) - 0.5f);
            const size_t a = std::min(size_t(at), size_t(n) - 1), b = std::min(a + 1, size_t(n) - 1);
            for (size_t c = 0; c < 3; ++c) {
                const float from = colors[a * 4 + c], to = colors[b * 4 + c];
                px[i + c] = uint8_t(from + (to - from) * (at - float(a)) + 0.5f);
            }
            px[i + 3] = 255;
        }
        auto use = std::make_shared<PictureUse>(px, w, h, true);
        Texture t = makeTextureRGBA8("", w, h, std::move(px));
        const uint32_t made = w % 4 == 0 && h % 4 == 0 && formats_ != BlockFormats::None
            ? pack(std::move(t), name, [formats = formats_](const Texture& x) { return compressTexture(x, true, formats); })
            : addTexture(std::move(t), name);
        uses_[made] = std::move(use), textures_[key] = made;
        return true;
    }

    // Of what surrounds a place, leaving out what is below.
    void averageColor(const std::string& name, Vec3& out) const {
        BImage image;
        std::vector<uint8_t> bytes, px;
        std::string error;
        const GameData::Hit hit = findImage(name);
        if (!hit || !game_.read(hit, bytes, error) || !parseBImage(std::move(bytes), image)) return;
        uint32_t skip = 0;
        while (skip + 1 < image.levelCount && std::max(image.width, image.height) >> skip > 16) ++skip;
        Vec3 sum;
        float count = 0;
        for (uint32_t face = 0; face < std::min(image.faceCount(), 5u); ++face) {
            const BImageLevel* l = image.find(skip, face);
            if (!l || !decodeBImage(image, *l, px)) continue;
            for (size_t i = 0; i + 3 < px.size(); i += 4, ++count)
                sum += {srgbToLinear(float(px[i]) / 255), srgbToLinear(float(px[i + 1]) / 255), srgbToLinear(float(px[i + 2]) / 255)};
        }
        if (count > 0) out = sum * (1 / count);
    }

    // The four numbers of "constantColor( r, g, b, a )", or nothing.
    static std::vector<float> constantColor(const std::string& name) {
        std::vector<float> v;
        const size_t open = name.find('(');
        for (const char* p = open == name.npos ? "" : name.c_str() + open + 1; *p && *p != ')' && v.size() < 4;) {
            char* end = nullptr;
            const float f = std::strtof(p, &end);
            if (end == p) ++p;
            else v.push_back(f), p = end;
        }
        if (v.size() != 4 || std::any_of(v.begin(), v.end(), [](float f) { return !std::isfinite(f); })) v.clear();
        return v;
    }

    // `round`: what explosions and bullets leave behind. The game lets it end in a circle, whatever the picture has in its corners.
    uint32_t loadImage(const std::string& name, SurfaceBlend blend, bool alphaTest, bool sky, uint32_t face, bool round) {
        const std::string wanted = normalizeImageName(name);
        Texture t;
        BImage image;
        BImageLevel level;
        std::vector<uint8_t> bytes, px;
        const bool adds = blend == SurfaceBlend::Add || blend == SurfaceBlend::AddAlpha;
        // Known only once the texture is packed; nothing asks while the level loads.
        const std::shared_ptr<PictureUse> use = blend != SurfaceBlend::Opaque && !sky ? std::make_shared<PictureUse>() : nullptr;
        const auto keep = [&](uint32_t texture) {
            if (use) uses_[texture] = use;
            return texture;
        };
        std::string error;
        uint32_t w = 4, h = 4;
        if (startsWith(wanted, "_white") || startsWith(wanted, "constantcolor")) {
            px.assign(64, 255);
            const std::vector<float> color = constantColor(wanted);
            for (size_t i = 0; i < px.size() && !color.empty(); ++i) px[i] = uint8_t(clampf(color[i % 4], 0, 1) * 255 + 0.5f);
        } else if (startsWith(wanted, "_video")) {
            // A screen: off until the game shows something on it, see DynamicFrame::pictures.
            t.width = t.height = ScreenVideo::kSize;
            t.data.resize(layoutMips(t, 1));
            for (size_t i = 3; i < t.data.size(); i += 4) t.data[i] = 255;
            return addTexture(std::move(t), wanted);
        } else {
            const GameData::Hit hit = findImage(name);
            if (!hit || !game_.read(hit, bytes, error) || !parseBImage(std::move(bytes), image)) return kNone;
            const uint32_t limit = uint32_t(sky || forSprites ? std::max<size_t>(maxImageSize, 2048) : maxImageSize);
            uint32_t skip = 0;
            while (skip + 1 < image.levelCount && std::max(image.width, image.height) >> skip > limit) ++skip;
            const BImageLevel* base = image.find(skip, face);
            if (!base) return kNone;
            w = base->width, h = base->height;
            const bool plain = !round && (blend == SurfaceBlend::Opaque || blend == SurfaceBlend::Alpha || blend == SurfaceBlend::AddAlpha);
            if (plain && image.blockCompressed() && image.encoding() == BImageEncoding::Color && w % 4 == 0 && h % 4 == 0) {
                t.format = image.format == BImageFormat::BC1 ? TextureFormat::BC1 : TextureFormat::BC3;
                t.width = w, t.height = h;
                const uint32_t mips = std::min(image.levelCount - skip, fullMipCount(w, h));
                t.data.resize(layoutMips(t, mips));
                bool ok = true;
                for (uint32_t l = 0; l < mips && ok; ++l) {
                    const BImageLevel* from = image.find(skip + l, face);
                    ok = from && from->size == t.mips[l].size;
                    if (ok) std::memcpy(t.data.data() + t.mips[l].offset, image.pixels(*from), from->size);
                }
                if (ok && isSupported(t.format, formats_)) {
                    if (use && decodeBImage(image, *base, px)) use->read(px, w, h, adds);
                    return keep(addTexture(std::move(t), wanted));
                }
                if (ok) {
                    level = *base;
                    if (!use) image = BImage();
                    const size_t holds = t.data.size() + image.data.size(), needs = 2 * t.data.size() + (use ? size_t(w) * h * 4 : 0);
                    return keep(pack(holds, needs, wanted, [formats = formats_, w, h, adds, use, level, from = share(std::move(t)), image = share(std::move(image))] {
                        std::vector<uint8_t> px;
                        if (use && decodeBImage(*image, level, px)) use->read(px, w, h, adds);
                        *image = BImage();
                        return convertTexture(std::move(*from), formats);
                    }));
                }
                t = Texture();
            }
            if (!canDecodeBImage(image, *base)) return kNone;
            level = *base;
        }
        const size_t holds = image.data.size() + px.size();
        const bool shapes = forSprites && blend == SurfaceBlend::Add;
        const auto make = [=, image = share(std::move(image)), known = share(std::move(px))] {
            std::vector<uint8_t> px = std::move(*known);
            if (px.empty()) decodeBImage(*image, level, px);
            *image = BImage();
            return picture(std::move(px), w, h, blend, shapes, round, adds, use.get());
        };
        if (w % 4 == 0 && h % 4 == 0 && formats_ != BlockFormats::None)
            return keep(pack(holds, size_t(w) * h * 16 / 3, wanted, [make, alpha = alphaTest || blend != SurfaceBlend::Opaque, formats = formats_] { return compressTexture(make(), alpha, formats); }));
        return keep(addTexture(make(), wanted));
    }

    // Of something that is to be moved into a job, which has to be copied.
    template <class T> static std::shared_ptr<T> share(T&& t) { return std::make_shared<T>(std::move(t)); }

    static Texture picture(std::vector<uint8_t> px, uint32_t w, uint32_t h, SurfaceBlend blend, bool shapeless, bool round, bool adds, PictureUse* use) {
        // Renderers know alpha blending and adding light, so express the other modes with them.
        // A few particles are bright all over, and only alpha has their shape. Without it they would be squares.
        for (size_t i = 0; i + 3 < px.size() && shapeless; i += 4) shapeless = std::max({px[i], px[i + 1], px[i + 2]}) > 64;
        for (size_t i = 0; i + 3 < px.size(); i += 4) {
            uint8_t* p = &px[i];
            const int luma = (p[0] * 54 + p[1] * 183 + p[2] * 19) >> 8;
            auto black = [&](int alpha) { p[0] = p[1] = p[2] = 0, p[3] = uint8_t(std::clamp(alpha, 0, 255)); };
            switch (blend) {
                case SurfaceBlend::Add: p[3] = shapeless ? p[3] : 255; break;  // Material::glow does the rest
                case SurfaceBlend::Premultiplied:
                    for (int c = 0; c < 3; ++c) p[c] = uint8_t(p[3] ? std::min(255, p[c] * 255 / p[3]) : 0);
                    break;
                case SurfaceBlend::InverseMultiply: black(luma); break;
                default: break;
            }
        }
        for (size_t i = 0; i + 3 < px.size() && round; i += 4) {
            const float x = (float(i / 4 % w) + 0.5f) * 2 / float(w) - 1, y = (float(i / 4 / w) + 0.5f) * 2 / float(h) - 1, d = std::min(1.0f, (x * x + y * y) * (x * x + y * y) * 1.25f);  // nothing at the rim
            px[i + 3] = uint8_t(float(px[i + 3]) * std::max(0.0f, 1 - d * d) + 0.5f);
        }
        if (use) use->read(px, w, h, adds);
        return makeTextureRGBA8("", w, h, std::move(px));
    }

    uint32_t screenPicture() {
        const std::string name = screenTexture(screenOf);
        for (size_t i = scene_.textures.size(); i-- > 0;)
            if (scene_.textures[i].name == name) return uint32_t(i);
        Texture t;  // clear
        t.width = t.height = kScreenSize;
        t.data.resize(layoutMips(t, fullMipCount(kScreenSize, kScreenSize)));
        return addTexture(std::move(t), name);
    }

    // One whose data comes with finish().
    uint32_t pack(size_t holds, size_t needs, const std::string& name, TexturePacker::Pack how) {
        const uint32_t at = addTexture({}, name);
        packer_.add(at, holds, needs, std::move(how));
        return at;
    }
    uint32_t pack(Texture t, const std::string& name, std::function<Texture(Texture)> how) {
        const uint32_t at = addTexture({}, name);
        packer_.add(at, std::move(t), std::move(how));
        return at;
    }
    uint32_t addTexture(Texture t, const std::string& name) {
        t.name = name;
        scene_.textures.push_back(std::move(t));
        return uint32_t(scene_.textures.size()) - 1;
    }

    const GameData& game_;
    Scene& scene_;
    BlockFormats formats_;
    RageLevelReport& report_;
    RenderProgSet programs_;
    std::map<std::tuple<std::string, bool, bool>, uint32_t> sources_;     // to Scene::virtualTextures
    std::map<std::tuple<uint32_t, bool, bool, bool, Grazing>, uint32_t> pageMaterials_;
    std::map<uint32_t, std::shared_ptr<PageFileSource>> pageFiles_;  // by virtual texture
    std::map<std::string, SurfaceLook> looks_;
    std::map<std::pair<std::string, int>, uint32_t> textures_;
    std::map<uint32_t, std::shared_ptr<const PictureUse>> uses_;  // by texture
    std::map<std::string, std::shared_ptr<const MotionTable>> tables_;
    std::map<std::string, uint32_t> waters_;
    Surroundings surroundings_;
    TexturePacker packer_;
};

Vertex convert(const ModelVertex& v, bool useColor) {
    Vertex o;
    o.position = vec(v.position);
    o.normal = normalize({unpackDirection(v.normal[0]), unpackDirection(v.normal[1]), unpackDirection(v.normal[2])}, {0, 0, 1});
    Vec3 t = normalize({unpackDirection(v.tangent[0]), unpackDirection(v.tangent[1]), unpackDirection(v.tangent[2])}, {1, 0, 0});
    o.tangent = {t.x, t.y, t.z, v.tangent[3] ? 1.0f : -1.0f};
    o.uv = {std::isfinite(v.st[0]) ? v.st[0] : 0, std::isfinite(v.st[1]) ? v.st[1] : 0};
    if (useColor) {
        for (int i = 0; i < 3; ++i) o.color[i] = v.color[i];
        o.color[3] = v.color[3];
    }
    return o;
}

// Some baked surfaces store no normals (all bytes zero). Derives them from the triangles.
void addNormals(ModelSurface& s) {
    if (s.format & kModelHasNormal) return;
    std::vector<Vec3> sum(s.vertices.size());
    for (size_t i = 0; i + 2 < s.indices.size(); i += 3) {
        const uint16_t* t = &s.indices[i];
        const Vec3 a = vec(s.vertices[t[0]].position);
        const Vec3 n = cross(vec(s.vertices[t[1]].position) - a, vec(s.vertices[t[2]].position) - a);
        for (int k = 0; k < 3; ++k) sum[t[k]] += n;
    }
    for (size_t i = 0; i < sum.size(); ++i) {
        const Vec3 n = normalize(sum[i], {0, 0, 1});
        const Vec3 t = normalize(cross(std::fabs(n.z) < 0.9f ? Vec3{0, 0, 1} : Vec3{0, 1, 0}, n));
        for (int k = 0; k < 3; ++k) {
            s.vertices[i].normal[k] = uint8_t(clampf(n[k] * 127.5f + 128, 0, 255));
            s.vertices[i].tangent[k] = uint8_t(clampf(t[k] * 127.5f + 128, 0, 255));
        }
    }
    s.format |= kModelHasNormal;
}

// Converts models to meshes. A mesh can hold many models; there is one submesh per material.
class MeshBuilder {
public:
    MeshBuilder(Scene& scene, Materials& materials) : scene_(scene), materials_(materials) {}

    void begin(const std::string& name) {
        mesh_ = Mesh();
        mesh_.name = name;
        lists_.clear();
    }

    void add(Model& model, const Mat4* transform = nullptr) {
        const size_t first = mesh_.vertices.size(), firstGlow = mesh_.glows.size();
        for (size_t i = 0; i < model.surfaces.size(); ++i) {
            ModelSurface& s = model.surfaces[i];
            const SurfaceLook& look = materials_.look(s.material);
            if (look.kind == SurfaceLook::Kind::Hidden) continue;
            if (look.kind == SurfaceLook::Kind::SkyBox) {
                addSkyBox(look, s);
                continue;
            }
            addNormals(s);
            if (look.kind == SurfaceLook::Kind::Plain) {
                addSurface(s, look, 0, uint32_t(s.vertices.size()) - 1);
            } else {
                for (const ModelSourceMaterial& part : model.sources) {
                    if (part.surface != i || part.firstVertex > part.lastVertex || part.lastVertex == kNone) continue;
                    const SurfaceLook& partLook = materials_.look(part.material);
                    if (partLook.kind == SurfaceLook::Kind::Plain) addSurface(s, partLook, part.firstVertex, part.lastVertex);
                }
            }
        }
        if (!transform) return;
        const NormalMatrix n = normalMatrix(*transform);
        for (size_t i = first; i < mesh_.vertices.size(); ++i) {
            Vertex& v = mesh_.vertices[i];
            v.position = transformPoint(*transform, v.position);
            v.normal = normalize(n * v.normal, v.normal);
            const Vec3 t = normalize(transformVector(*transform, {v.tangent.x, v.tangent.y, v.tangent.z}), {1, 0, 0});
            v.tangent = {t.x, t.y, t.z, v.tangent.w};
        }
        for (size_t i = firstGlow; i < mesh_.glows.size(); ++i) {
            Glow& g = mesh_.glows[i];
            g.from = transformPoint(*transform, g.from), g.to = transformPoint(*transform, g.to);
            g.half *= std::cbrt(std::fabs(n.determinant));
        }
    }

    // A mesh made elsewhere. Submesh materials count into `names`.
    void add(const Mesh& mesh, const std::vector<std::string>& names) {
        for (const Submesh& u : mesh.submeshes) {
            if (u.material >= names.size() || size_t(u.firstIndex) + u.indexCount > mesh.indices.size()) continue;
            const SurfaceLook& look = materials_.look(names[u.material]);
            if (look.kind != SurfaceLook::Kind::Plain) continue;
            part_ = u.part;
            for (int layer = 0; layer < (look.glow == kNone ? 1 : 2); ++layer) {
                Emitter e(*this, look, layer, mesh.vertices.size());
                if (mesh.skin.size() == mesh.vertices.size()) e.skin = mesh.skin.data();
                for (uint32_t i = 0; i + 2 < u.indexCount; i += 3) {
                    const uint32_t* v = &mesh.indices[u.firstIndex + i];
                    if (std::max({v[0], v[1], v[2]}) >= mesh.vertices.size()) continue;
                    e.triangle(v, {mesh.vertices[v[0]], mesh.vertices[v[1]], mesh.vertices[v[2]]});
                }
            }
        }
        part_ = 0;
    }

    // Returns the mesh's index, or kNone if nothing is visible.
    uint32_t finish() {
        Mesh made;
        if (!finish(made)) return kNone;
        scene_.meshes.push_back(std::move(made));
        return uint32_t(scene_.meshes.size()) - 1;
    }
    // The same for a mesh that the scene gets later; false if nothing is visible.
    bool finish(Mesh& made) {
        size_t total = 0;
        for (const auto& l : lists_) total += l.second.size();
        if (!total && mesh_.glows.empty()) return false;
        mesh_.indices.reserve(total);
        for (const auto& l : lists_) {
            if (l.second.empty()) continue;
            mesh_.submeshes.push_back({uint32_t(mesh_.indices.size()), uint32_t(l.second.size()), l.first.first, {}});
            mesh_.submeshes.back().part = l.first.second;
            mesh_.indices.insert(mesh_.indices.end(), l.second.begin(), l.second.end());
        }
        mesh_.vertices.shrink_to_fit();
        mesh_.skin.shrink_to_fit();
        made = std::move(mesh_);
        return true;
    }

    Vec4 tint{1, 1, 1, 1};      // for what add() adds: the entity's colour and how strong it is
    Vec3 skyCenter;             // of sky boxes, which look right only from their middle
    size_t squeezed = 0;        // triangles whose texture repeats too often to be cut

private:
    // Adds triangles of one surface, with texture coordinates moved to where the material's picture is.
    struct Emitter {
        MeshBuilder& to;
        const SurfaceLook& look;
        const bool glow;
        const VertexSkin* skin = nullptr;
        std::vector<uint32_t>& list;
        std::unordered_map<uint64_t, uint32_t> moved;  // vertex and repeat to new vertex
        std::vector<uint32_t> known;                   // for repeat (0, 0)

        Emitter(MeshBuilder& b, const SurfaceLook& l, int layer, size_t vertices)
            : to(b), look(l), glow(layer != 0), list(b.lists_[{layer ? l.glow : l.material, b.part_}]), known(vertices, kNone) {}

        void triangle(const uint32_t v[3], const std::array<Vertex, 3>& t) {
            if (!look.mapped || glow) {
                for (int k = 0; k < 3; ++k) list.push_back(corner(v[k], 0, 0, t[size_t(k)]));
                return;
            }
            // Repeating pictures are cut where they start again.
            int lo[2], cells = 1;
            for (int c = 0; c < 2; ++c) {
                float a = FLT_MAX, b = -FLT_MAX;
                for (const Vertex& q : t) a = std::min(a, c ? q.uv.y : q.uv.x), b = std::max(b, c ? q.uv.y : q.uv.x);
                if (!(a > -1e6f && b < 1e6f)) a = b = 0;
                lo[c] = int(std::floor(a + kRepeatSlack));
                cells = std::max(cells, int(std::ceil(b - kRepeatSlack)) - lo[c]);
            }
            const Vec2 origin{float(lo[0]), float(lo[1])};
            if (cells > 1) {
                std::array<Vertex, 3> grid = t;
                for (Vertex& q : grid) q.uv = (q.uv - origin) * (1 / float(cells));
                if (cells <= 64 && cutToPages(grid.data(), uint32_t(cells), [&](const PagePolygon& p) {
                        uint32_t c[8];
                        for (int k = 0; k < p.count; ++k) {
                            const int from = p.source[k];
                            c[k] = from >= 0 ? corner(v[from], lo[0] + int(p.x), lo[1] + int(p.y), p.corners[k])
                                             : put(p.corners[k], skin ? &skin[v[nearest(t, p.corners[k].position)]] : nullptr);
                        }
                        for (int k = 2; k < p.count; ++k) list.insert(list.end(), {c[0], c[k - 1], c[k]});
                    }, kRepeatSlack))
                    return;
                ++to.squeezed;
            }
            for (int k = 0; k < 3; ++k) {
                Vertex q = t[size_t(k)];
                q.uv = q.uv - origin;
                list.push_back(corner(v[k], lo[0], lo[1], q));
            }
        }

        uint32_t corner(uint32_t v, int x, int y, const Vertex& data) {
            if (!x && !y) {
                if (known[v] == kNone) known[v] = put(data, skin ? &skin[v] : nullptr);
                return known[v];
            }
            const uint64_t key = uint64_t(uint32_t(x) & 0xfffff) << 44 | uint64_t(uint32_t(y) & 0xfffff) << 24 | v;
            auto [it, fresh] = moved.try_emplace(key);
            if (fresh) it->second = put(data, skin ? &skin[v] : nullptr);
            return it->second;
        }

        uint32_t put(Vertex v, const VertexSkin* s) {
            if (look.mapped && !glow)
                v.uv = {clampf(v.uv.x, 0, 1) * look.mapping.scaleS + look.mapping.biasS,
                        clampf(v.uv.y, 0, 1) * look.mapping.scaleT + look.mapping.biasT};
            if (glow) v.position += v.normal * kGlowOffset;
            if (look.blended) {
                const float by[4] = {to.tint.x, to.tint.y, to.tint.z, to.tint.w};
                for (int c = 0; c < 4; ++c) v.color[c] = uint8_t(float(v.color[c]) * clampf(by[c], 0, 1) + 0.5f);
            }
            to.mesh_.vertices.push_back(v);
            if (s) to.mesh_.skin.resize(to.mesh_.vertices.size() - 1), to.mesh_.skin.push_back(*s);
            return uint32_t(to.mesh_.vertices.size()) - 1;
        }

        static size_t nearest(const std::array<Vertex, 3>& t, Vec3 p) {
            size_t best = 0;
            for (size_t k = 1; k < 3; ++k)
                if (lengthSq(t[k].position - p) < lengthSq(t[best].position - p)) best = k;
            return best;
        }
    };

    // Surfaces that turn with the viewer have all corners of a side on one point. Where they belong is in bytes that
    // are something else elsewhere: for those that face the viewer the tangent has half the size and the sides to the
    // left and up, the others have their longer axis and the side in the normal, and half the width in the colour.
    void addGlows(const ModelSurface& s, const SurfaceLook& look, uint32_t first, uint32_t last) {
        const Vec4 base = screenColor(scene_.materials[look.material].baseColor);
        for (size_t i = 0; i + 5 < s.indices.size(); i += 6) {
            Glow g;
            g.material = look.material;
            g.color = {base.x * tint.x, base.y * tint.y, base.z * tint.z, base.w * tint.w};
            const Vec3 start = vec(s.vertices[s.indices[i]].position);
            int found = 0;
            for (size_t k = i; k < i + 6; ++k) {
                if (s.indices[k] < first || s.indices[k] > last) break;
                const ModelVertex& v = s.vertices[s.indices[k]];
                const Vec3 at = vec(v.position);
                const bool line = look.spriteType == 2, second = line ? lengthSq(at - start) > 0 : v.tangent[2] < 128;
                const bool right = line ? v.normal[3] >= 128 : v.tangent[1] < 128;
                g.half = float(line ? v.color[0] : v.tangent[0]);
                (second ? g.to : g.from) = at;
                g.uv[second * 2 + right] = {v.st[0], v.st[1]};
                found |= 1 << (second * 2 + right);
            }
            if (found == 15 && isFinite(g.from) && isFinite(g.to)) mesh_.glows.push_back(g);
        }
    }

    void addSurface(const ModelSurface& s, const SurfaceLook& look, uint32_t first, uint32_t last) {
        if (look.spriteType) return addGlows(s, look, first, last);
        for (int layer = 0; layer < (look.glow == kNone ? 1 : 2); ++layer) {
            Emitter e(*this, look, layer, s.vertices.size());
            for (size_t i = 0; i + 2 < s.indices.size(); i += 3) {
                const uint32_t v[3] = {s.indices[i], s.indices[i + 1], s.indices[i + 2]};
                if (v[0] < first || v[0] > last) continue;
                std::array<Vertex, 3> t;
                for (size_t k = 0; k < 3; ++k) {
                    t[k] = convert(s.vertices[v[k]], look.water ? s.masks : look.vertexColor);
                    if (look.water && !s.masks) t[k].color[0] = t[k].color[1] = t[k].color[2] = 0;
                }
                e.triangle(v, t);
            }
        }
    }

    // Six sides in place of the model, which the game textures by view direction.
    void addSkyBox(const SurfaceLook& look, const ModelSurface& s) {
        float r = 1e5f;
        for (int c = 0; c < 3; ++c) r = std::max({r, std::fabs(s.boundsMin[c]), std::fabs(s.boundsMax[c])});
        r = std::min(r, 1e7f);
        // Per face the direction of its middle, of growing u and of growing v.
        static const Vec3 axes[6][3] = {{{1, 0, 0}, {0, 0, -1}, {0, -1, 0}}, {{-1, 0, 0}, {0, 0, 1}, {0, -1, 0}},
                                        {{0, 1, 0}, {1, 0, 0}, {0, 0, 1}},   {{0, -1, 0}, {1, 0, 0}, {0, 0, -1}},
                                        {{0, 0, 1}, {1, 0, 0}, {0, -1, 0}},  {{0, 0, -1}, {-1, 0, 0}, {0, -1, 0}}};
        for (int f = 0; f < 6; ++f) {
            const uint32_t base = uint32_t(mesh_.vertices.size());
            for (int k = 0; k < 4; ++k) {
                const float u = k & 1 ? 1.0f : -1.0f, v = k & 2 ? 1.0f : -1.0f;
                Vertex o;
                o.position = skyCenter + (axes[f][0] + axes[f][1] * u + axes[f][2] * v) * r;
                o.normal = -axes[f][0];
                o.tangent = {axes[f][1].x, axes[f][1].y, axes[f][1].z, 1};
                // Addressing repeats, so stay clear of the image's edge.
                o.uv = {0.5f + 0.499f * u, 0.5f + 0.499f * v};
                mesh_.vertices.push_back(o);
            }
            std::vector<uint32_t>& list = lists_[{look.faces[f], part_}];
            for (uint32_t i : {0u, 1u, 2u, 2u, 1u, 3u}) list.push_back(base + i);
        }
        // Clouds lie on a dome: the picture's coordinates are those of the direction, and they thin out towards the horizon.
        constexpr uint32_t kAround = 32, kUp = 10;
        for (int l = 0; l < 3; ++l) {
            if (look.clouds[l] == kNone) continue;
            const uint32_t base = uint32_t(mesh_.vertices.size());
            for (uint32_t j = 0; j <= kUp; ++j)
                for (uint32_t i = 0; i <= kAround; ++i) {
                    const float round = 2 * kPi * float(i) / float(kAround), rise = kPi / 2 * float(j) / float(kUp);
                    const Vec3 d{std::cos(round) * std::cos(rise), std::sin(round) * std::cos(rise), std::sin(rise)};
                    Vertex o;
                    o.position = skyCenter + d * (r * 0.9f);
                    o.normal = -d;
                    o.tangent = {1, 0, 0, 1};
                    const float size = 0.25f * (l == 0 ? 1.9f : 1);
                    o.uv = {d.x * size, d.y * size};
                    o.color[0] = o.color[1] = o.color[2] = uint8_t(clampf(d.z * d.z, 0, 1) * 255 + 0.5f), o.color[3] = 255;
                    mesh_.vertices.push_back(o);
                }
            std::vector<uint32_t>& list = lists_[{look.clouds[l], part_}];
            for (uint32_t j = 0; j < kUp; ++j)
                for (uint32_t i = 0; i < kAround; ++i) {
                    const uint32_t a = base + j * (kAround + 1) + i;
                    for (uint32_t k : {a, a + 1, a + kAround + 1, a + kAround + 1, a + 1, a + kAround + 2}) list.push_back(k);
                }
        }
    }

    Scene& scene_;
    Materials& materials_;
    Mesh mesh_;
    uint8_t part_ = 0;  // see Submesh::part
    std::map<std::pair<uint32_t, uint8_t>, std::vector<uint32_t>> lists_;  // indices by material
};

// A model being loaded: a piece of the world or an object.
struct Piece {
    std::string name;
    Model model;
    Aabb bounds;
    size_t triangles = 0;
};

void measure(Piece& p) {
    for (const ModelSurface& s : p.model.surfaces) {
        if (s.boundsMin[0] <= s.boundsMax[0]) p.bounds.add(vec(s.boundsMin)), p.bounds.add(vec(s.boundsMax));
        p.triangles += s.indices.size() / 3;
    }
}

// Something that never moves, to be merged with its neighbours.
struct Placement {
    size_t piece;
    bool world;
    Mat4 transform;
    Vec3 center;
    size_t triangles;
    Vec4 tint{1, 1, 1, 1};
};

// Splits the list in halves at the middle of its longer side until the parts are small enough.
void group(Placement* first, Placement* last, const std::function<void(Placement*, Placement*)>& done) {
    size_t triangles = 0;
    Aabb b;
    for (Placement* p = first; p != last; ++p) triangles += p->triangles, b.add(p->center);
    if (triangles <= kChunkTriangles || last - first < 2) {
        if (first != last) done(first, last);
        return;
    }
    const Vec3 e = b.extent();
    const int axis = e.x >= e.y && e.x >= e.z ? 0 : e.y >= e.z ? 1 : 2;
    std::stable_sort(first, last, [&](const Placement& x, const Placement& y) { return x.center[axis] < y.center[axis]; });
    size_t half = 0;
    Placement* middle = first;
    while (middle + 1 < last && half < triangles / 2) half += middle++->triangles;
    group(first, middle, done);
    group(middle, last, done);
}

bool loadModel(const GameData& game, const GameData::Hit& hit, Model& out) {
    std::vector<uint8_t> bytes;
    std::string error;
    return hit && game.read(hit, bytes, error) && parseBModel(bytes.data(), bytes.size(), out, &error);
}

Mat4 placement(const LevelEntity& e) {
    Mat4 m;
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r) m.at(r, c) = e.axis[size_t(c)][size_t(r)] * e.scale[size_t(c)];
    for (int r = 0; r < 3; ++r) m.at(r, 3) = e.position[size_t(r)];
    return m;
}

void loadCollision(const GameData& game, const std::string& map, bool wanted, CollisionMesh& out, Aabb& bounds) {
    std::vector<uint8_t> bytes, stream;
    std::string error;
    BcmModel model;
    if (!game.readFile(worldCollisionPath(map), bytes, error) || !parseBcm(bytes.data(), bytes.size(), model, error)) return;
    bounds.add(vec(model.bounds.min));
    bounds.add(vec(model.bounds.max));
    if (!wanted || (model.external && !game.readFile(worldCollisionStreamPath(map), stream, error))) return;
    std::vector<BcmVertex> vertices;
    std::vector<uint32_t> indices;
    for (size_t i = 0; i < model.chunkInfo.size(); ++i) {
        BcmChunk chunk;
        if (model.external) {
            const BcmChunkInfo& info = model.chunkInfo[i];
            if (info.offset > stream.size() || info.size > stream.size() - info.offset ||
                !parseBcmChunk(stream.data() + info.offset, info.size, true, chunk, error))
                continue;
        } else {
            chunk = std::move(model.chunks[i]);
        }
        vertices.clear(), indices.clear();
        appendTriangles(chunk, kPlayerContents, vertices, indices);
        // Take only the vertices in use: most of a chunk can belong to other contents.
        std::vector<uint32_t> moved(vertices.size(), kNone);
        for (uint32_t v : indices) {
            if (moved[v] == kNone) {
                moved[v] = uint32_t(out.vertices.size());
                out.vertices.push_back({vertices[v].x, vertices[v].y, vertices[v].z});
            }
            out.indices.push_back(moved[v]);
        }
    }
}

// Turns the level's plants into meshes, one per square of ground. The tall ones come first in each, so that they
// alone can be drawn further away.
size_t addPlants(const FoliageFile& file, const std::vector<Vec4>& rects, const std::vector<std::vector<Vec4>>& pieces, uint32_t material, Scene& scene) {
    std::map<std::pair<int, int>, std::vector<uint32_t>> squares;
    const float square = kPlantSquare * scene.unitsPerMeter;
    for (uint32_t i = 0; i < file.plants.size(); ++i) {
        const FoliagePlant& p = file.plants[i];
        if (rects[file.types[p.type].name].z <= 0) continue;
        squares[{int(std::floor(p.position[0] / square)), int(std::floor(p.position[1] / square))}].push_back(i);
    }
    size_t count = 0;
    float most = 0;  // units that anything sways
    for (const FoliagePlant& p : file.plants) {
        const FoliageType& t = file.types[p.type];
        most = std::max(most, t.sway * t.height * (1 + t.heightVariation));
    }
    scene.materials[material].sways = most;
    // One by one they go before their square does.
    scene.materials[material].reaches = kFarPlants * scene.unitsPerMeter;
    for (auto& s : squares) {
        auto tall = [&](uint32_t i) { return file.types[file.plants[i].type].height >= kTallPlant; };
        std::stable_partition(s.second.begin(), s.second.end(), tall);
        Mesh m;
        m.name = "plants";
        uint32_t tallIndices = 0;
        for (uint32_t i : s.second) {
            const FoliagePlant& p = file.plants[i];
            const FoliageType& t = file.types[p.type];
            const Vec4 rect = rects[t.name];
            // The same for both pictures of a plant.
            uint32_t h = uint32_t(int(p.position[0])) * 73856093u ^ uint32_t(int(p.position[1])) * 19349663u ^ uint32_t(int(p.position[2])) * 83492791u;
            h = (h ^ (h >> 13)) * 1274126177u, h ^= h >> 16;
            const float width = t.width * (1 + t.widthVariation * (float(h & 255) / 127.5f - 1));
            const float height = t.height * (1 + t.heightVariation * (float(h >> 8 & 255) / 127.5f - 1));
            const bool flip = t.mirrored && (h >> 16 & 1);
            const Vec3 up = normalize(vec(p.normal) + Vec3{0, 0, 1}, {0, 0, 1}), at = vec(p.position);
            // The game turns pictures that stand alone to the viewer. Here they become two that cross.
            for (int k = 0; k < (t.crossed ? 1 : 2); ++k) {
                const float turn = p.turn + (p.second || k ? kPi / 2 : 0);
                const Vec3 side = normalize(cross(cross(up, Vec3{std::cos(turn), std::sin(turn), 0}), up), {1, 0, 0}) * (width * 0.5f);
                for (const Vec4& part : pieces[t.name]) {
                    const uint32_t base = uint32_t(m.vertices.size());
                    for (int c = 0; c < 4; ++c) {
                        const float right = part.x + (c & 1 ? part.z : 0), down = part.y + (c & 2 ? part.w : 0);  // in the picture
                        Vertex v;
                        v.position = at + side * ((flip ? 1 - right : right) * 2 - 1) + up * (height * (1 - down));
                        v.normal = up, v.tangent = {most > 0 ? t.sway * height * (1 - down) / most : 0, 0, 0, 1};
                        v.uv = {rect.x + rect.z * right, rect.y + rect.w * down};
                        for (int j = 0; j < 3; ++j) v.color[j] = p.color[j];
                        v.color[3] = tall(i) ? 255 : uint8_t(kNearPlants / kFarPlants * 255);
                        m.vertices.push_back(v);
                    }
                    for (uint32_t c : {0u, 2u, 1u, 1u, 2u, 3u}) m.indices.push_back(base + c);
                }
                ++count;
            }
            if (tall(i)) tallIndices = uint32_t(m.indices.size());
        }
        const float near = kNearPlants * scene.unitsPerMeter;
        m.submeshes.push_back({0, uint32_t(m.indices.size()), material, {}, 0, near});
        if (tallIndices) m.submeshes.push_back({0, tallIndices, material, {}, near, kFarPlants * scene.unitsPerMeter});
        m.vertices.shrink_to_fit(), m.indices.shrink_to_fit();
        scene.instances.push_back({uint32_t(scene.meshes.size()), {}});
        scene.meshes.push_back(std::move(m));
    }
    return count;
}

}  // namespace

std::string levelTitle(const std::string& map) {
    const size_t slash = map.rfind('/');
    std::string t = slash == std::string::npos ? map : map.substr(slash + 1);
    // Words that are written together.
    for (const char* second : {"city", "cave", "canyon", "bomb", "base"})
        if (const size_t at = t.find(second); at != std::string::npos && at > 0 && t[at - 1] != '_') t.insert(at, 1, '_');
    for (size_t i = t.size(); i-- > 1;)  // "deadcity1" to "deadcity 1"
        if (t[i] >= '0' && t[i] <= '9' && t[i - 1] >= 'a' && t[i - 1] <= 'z') t.insert(i, 1, ' ');
    bool start = true;
    for (char& c : t) {
        if (c == '_') c = ' ';
        if (start && c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        start = c == ' ';
    }
    for (const auto& [from, to] : {std::pair{"Rc ", "RC "}, std::pair{" Tv", " TV"}})
        if (const size_t at = t.find(from); at != std::string::npos) t.replace(at, 3, to);
    return t;
}

std::string brokenModelOf(const GameData& game, const std::string& name) {
    constexpr std::string_view kEnd = ".break";
    if (name.size() <= kEnd.size() || name.compare(name.size() - kEnd.size(), kEnd.size(), kEnd) != 0) return name;
    std::vector<uint8_t> bytes;
    std::string ignored;
    const GameData::Hit hit = game.find("breakable", name.substr(0, name.size() - kEnd.size()));
    if (!hit || !game.read(hit, bytes, ignored)) return {};
    // "{ model path", before anything else that could be called so.
    std::istringstream words(std::string(bytes.begin(), bytes.end()));
    for (std::string w; words >> w;)
        if (w == "model" || w == "{model") {
            words >> w;
            for (char& c : w) c = c == '\\' ? '/' : c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
            return w;
        }
    return {};
}

bool loadBrokenModel(const GameData& game, const std::string& name, BrokenModel& out, std::string& error) {
    const GameData::Hit hit = game.find("discreteAnimation", name);
    std::vector<uint8_t> bytes;
    if (!hit) {
        error = "no broken model " + name;
        return false;
    }
    return game.read(hit, bytes, error) && parseDModel(bytes.data(), bytes.size(), out, &error);
}

bool loadWaterModel(const GameData& game, const std::string& name, WaterModel& out, std::string& error) {
    // Longer file names were cut in two.
    constexpr size_t kLongest = 30;
    const size_t slash = name.rfind('/'), start = slash == std::string::npos ? 0 : slash + 1;
    std::string file = name.substr(start) + "_surface";
    if (file.size() > kLongest) file.insert(kLongest, "/");
    std::vector<uint8_t> bytes;
    return game.readFile("generated/" + name.substr(0, start) + file + ".wmodel", bytes, error) && parseWModel(bytes.data(), bytes.size(), out, &error);
}

size_t mostForPages(size_t memoryBudget) {
    // With 480 MB nothing in view of a picture of 1200 lines is less sharp than it can be, in all levels measured.
    // Below 184 MB there would be fewer pages than before what reflects took its part.
    constexpr double kUsual = 184.0 * (1 << 20), kMost = 480.0 * (1 << 20), kLeftAlone = 320.0 * (1 << 20);
    return size_t(std::clamp(double(memoryBudget) * 0.4 - kLeftAlone, kUsual, kMost));
}

size_t mostForRawPages(size_t memoryBudget, size_t used) {
    // 4096 pages, and 8192 with which hardly anything looks different from compressed ones. Beyond what is counted
    // in `used` the largest level takes 250 MB while it is played, measured with rage_memory. The app gives half of what is free as the budget.
    constexpr double mb = 1 << 20, kGame = 250 * mb, kSome = 350 * mb, kMany = 700 * mb, kSmallPhone = 1500 * mb;
    const double all = double(memoryBudget) * 2, left = all - double(used) - kGame;
    const double most = all < kSmallPhone ? std::min(left - 300 * mb, kSome) : std::clamp(left - 400 * mb, std::min(left - 300 * mb, kSome), kMany);
    return size_t(std::max(most, double(mostForPages(0))));
}

bool showsShield(const GameData& game, const std::string& material) {
    const GameData::Hit hit = game.find("material", material);
    std::vector<uint8_t> bytes;
    std::string error;
    MaterialDecl decl;
    if (!hit || !game.read(hit, bytes, error) || !parseMaterial(material, std::string(text(bytes)), decl)) return false;
    const std::string *program = decl.program("stageprogram"), *red = decl.image("transmap1"), *blue = decl.image("transmap2");
    return program && *program == "regimesuitlights" && red && blue && *red != *blue;
}

bool loadRageLevel(const GameData& game, const std::string& map, const LoadOptions& options, Scene& out,
                   std::string& error, RageLevelReport* reportOut) {
    RageLevelReport ignored, &report = reportOut ? *reportOut : ignored;
    report = RageLevelReport();
    out = Scene();
    std::mutex progressMutex;
    bool cancelled = false;
    auto step = [&](float f, const char* what) {
        std::lock_guard<std::mutex> lock(progressMutex);
        if (!cancelled && options.progress && !options.progress(f, what)) cancelled = true;
        if (cancelled) error = "Loading was canceled.";
        return !cancelled;
    };

    std::string times;
    auto since = std::chrono::steady_clock::now();
    const auto took = [&](const char* what) {
        const auto now = std::chrono::steady_clock::now();
        char t[64];
        std::snprintf(t, sizeof(t), "%s%s %.2f s", times.empty() ? "" : ", ", what, std::chrono::duration<double>(now - since).count());
        times += t, since = now;
    };

    std::vector<uint8_t> bytes;
    ProcFile proc;
    if (!game.readFile(procPath(map), bytes, error) || !parseProc(text(bytes), proc, error)) return false;
    if (proc.numAreas < 1 || proc.numAreas > 100000) {
        error = map + ": bad number of areas";
        return false;
    }
    EntityFile entities;
    std::string why;
    LevelMood mood;
    if (game.readFile(entitiesPath(map), bytes, why))
        parseEntities(text(bytes), entities, why, [&](const LevelEntity& e, const DeclNode* edit) { mood.collect(e, edit); });
    std::vector<uint8_t>().swap(bytes);
    if (!step(0.01f, "Collision")) return false;

    out.name = levelTitle(map);
    out.unitsPerMeter = kRageUnitsPerMeter;
    Aabb playable;
    loadCollision(game, map, options.collision, out.collision, playable);
    if (const LevelEntity* start = defaultPlayerStart(entities)) {
        out.spawn.position = vec(start->position.data());
        out.spawn.yaw = std::atan2(start->axis[0][1], start->axis[0][0]);
    } else if (playable.valid()) {
        out.spawn.position = playable.center();
    }

    // World geometry.
    std::vector<Piece> pieces(size_t(proc.numAreas));
    std::atomic<size_t> missing{0}, done{0};
    if (!parallelFor(pieces.size(), [&](size_t i, unsigned) {
            Piece& a = pieces[i];
            if (!loadModel(game, game.findFile(areaModelPath(map, int(i))), a.model)) ++missing, a.model = Model();
            measure(a);
            const size_t n = ++done;
            return n % 32 || step(0.05f + 0.35f * float(n) / float(pieces.size()), "Geometry");
        }))
        return false;
    report.areas = pieces.size();
    report.missingAreas = missing;
    if (report.missingAreas == pieces.size()) {
        error = map + ": the level's geometry could not be read";
        return false;
    }

    // Objects. Static ones are already part of the areas.
    struct Placed {
        const LevelEntity* entity;
        size_t piece;
    };
    std::vector<Placed> placed;
    std::map<std::pair<const ResourceEntry*, std::string>, size_t> props;
    std::map<std::string, BrokenModel> broken;
    std::map<std::string, size_t> brokenPieces;
    auto prop = [&](const std::string& name, std::string material, size_t& piece) {
        // "….lwo#3": one piece of a model that has come apart.
        if (const size_t cut = name.rfind('#'); cut != std::string::npos) {
            const auto [known, first] = brokenPieces.try_emplace(name, pieces.size());
            piece = known->second;
            if (!first) return true;
            const std::string whole = name.substr(0, cut);
            const auto [it, fresh] = broken.try_emplace(whole);
            std::string why;
            if (fresh && !loadBrokenModel(game, whole, it->second, why)) ++report.missingModels, it->second = BrokenModel();
            pieces.emplace_back();
            pieces.back().name = name;
            pieces.back().model = onePiece(it->second, size_t(std::strtoul(name.c_str() + cut + 1, nullptr, 10)));
            measure(pieces.back());
            return true;
        }
        // What will fall to pieces has no other model.
        if (const std::string whole = brokenModelOf(game, name); whole != name) {
            const auto [known, first] = brokenPieces.try_emplace(name, pieces.size());
            piece = known->second;
            if (!first) return true;
            const auto [it, fresh] = broken.try_emplace(whole);
            std::string why;
            if (fresh && !loadBrokenModel(game, whole, it->second, why)) ++report.missingModels, it->second = BrokenModel();
            pieces.emplace_back();
            pieces.back().name = name;
            pieces.back().model = allPieces(it->second);
            measure(pieces.back());
            return true;
        }
        GameData::Hit hit = game.find("model", name);
        if (!hit) hit = game.find("model", name + ".bmodel");
        if (!hit) return false;
        // What blinks has its own material for that, but here the game makes it blink.
        if (!material.empty() && (material.find("_strobe") != std::string::npos || !game.find("material", material))) material.clear();
        auto [it, fresh] = props.try_emplace({hit.entry, material}, pieces.size());
        if (fresh) {
            pieces.emplace_back();
            pieces.back().name = material.empty() ? name : name + " as " + material;
            if (!loadModel(game, hit, pieces.back().model)) ++report.missingModels, pieces.back().model = Model();
            if (!material.empty())
                for (ModelSurface& s : pieces.back().model.surfaces)
                    if (!startsWith(s.material, "textures/common/")) s.material = material;  // those are for the engine: what one bumps into
            measure(pieces.back());
        }
        piece = it->second;
        return true;
    };
    for (const LevelEntity& e : entities.entities) {
        if (e.renderModel.empty() || e.className == "idStaticEntity") continue;
        // The game may show what is hidden at first, or put other layers on.
        if ((e.hidden || !entities.initiallyActive(e)) && !(options.movable && options.movable(e.name, e.className))) continue;
        size_t piece;
        if (e.className == "idDynamicWaterEntity") {
            WaterModel water;
            std::string why;
            if (loadWaterModel(game, e.renderModel, water, why)) {
                pieces.emplace_back();
                pieces.back().name = e.renderModel + " surface", pieces.back().model = std::move(water.model);
                measure(pieces.back());
                placed.push_back({&e, pieces.size() - 1});
                ++report.entities;
                continue;
            }
        }
        if (!prop(e.renderModel, e.customMaterial, piece)) {
            report.missingModels += e.renderModel != "NULL";
            continue;
        }
        if (pieces[piece].model.surfaces.empty()) continue;
        placed.push_back({&e, piece});
        ++report.entities;
    }
    std::vector<size_t> extra(options.extraMeshes.size(), SIZE_MAX);
    for (size_t i = 0; i < extra.size(); ++i)
        if (options.extraMeshes[i].mesh.vertices.empty()) prop(options.extraMeshes[i].mesh.name, "", extra[i]);
    Model sky;
    loadModel(game, game.findFile(skyModelPath(map)), sky);
    if (!step(0.42f, "Materials")) return false;
    took("models");

    // Materials, and with them the ordinary images.
    Materials materials(game, out, options.blockFormats, report);
    if (options.memoryBudget) materials.maxImageSize = 512;
    materials.bends = options.bends;
    if (Look look; mood.look.empty() || !loadLook(game, mood.look, look, &materials.around) || materials.around.empty()) loadLook(game, "default", look, &materials.around);
    size_t vertices = 0, indices = 0;
    auto prepare = [&](const Model& m) {
        for (const ModelSurface& s : m.surfaces) {
            vertices += s.vertices.size(), indices += s.indices.size();
            if (materials.look(s.material).kind == SurfaceLook::Kind::ByPart)
                for (const ModelSourceMaterial& part : m.sources) materials.look(part.material);
        }
    };
    for (const Piece& a : pieces) prepare(a.model);
    prepare(sky);
    if (!step(0.7f, "Geometry")) return false;
    took("materials");

    // Meshes. What does not move is merged, so that few draw calls are needed and small parts can still be
    // skipped. Models are released as they are converted.
    MeshBuilder builder(out, materials);
    builder.skyCenter = out.spawn.position;
    std::vector<Placement> still;
    for (size_t i = 0; i < report.areas; ++i)
        if (pieces[i].triangles) still.push_back({i, true, {}, pieces[i].bounds.center(), pieces[i].triangles, {1, 1, 1, 1}});
    std::vector<uint32_t> uses(pieces.size(), 0), meshes(pieces.size(), kNone);
    for (const Placed& p : placed) ++uses[p.piece];
    const auto colourOf = [](const LevelEntity& e) { return Vec4{e.color[0], e.color[1], e.color[2], e.strength}; };
    auto meshOf = [&](size_t piece) {
        if (meshes[piece] == kNone && pieces[piece].triangles) {
            builder.begin(pieces[piece].name);
            builder.add(pieces[piece].model);
            meshes[piece] = builder.finish();
        }
        return meshes[piece];
    };
    // The colour of an entity is that of its lights and glass, not of all of it.
    std::map<std::tuple<size_t, float, float, float, float>, uint32_t> coloured;
    auto colouredMesh = [&](size_t piece, Vec4 colour) {
        Model& model = pieces[piece].model;
        if ((colour.x == 1 && colour.y == 1 && colour.z == 1 && colour.w == 1) || !pieces[piece].triangles ||
            std::none_of(model.surfaces.begin(), model.surfaces.end(), [&](const ModelSurface& s) { return materials.look(s.material).blended; }))
            return meshOf(piece);
        const auto [it, fresh] = coloured.try_emplace(std::make_tuple(piece, colour.x, colour.y, colour.z, colour.w), kNone);
        if (fresh) {
            builder.begin(pieces[piece].name + " in colour " + std::to_string(coloured.size()));
            builder.tint = colour;
            builder.add(model);
            builder.tint = {1, 1, 1, 1};
            it->second = builder.finish();
        }
        return it->second;
    };
    for (const Placed& p : placed) {
        const Mat4 at = placement(*p.entity);
        const Piece& piece = pieces[p.piece];
        const bool movable = options.movable && options.movable(p.entity->name, p.entity->className);
        if (!movable && (uses[p.piece] - 1) * piece.triangles <= kRepeatedTriangles && normalMatrix(at).determinant > 0) {
            still.push_back({p.piece, false, at, transformPoint(at, piece.bounds.center()), piece.triangles, colourOf(*p.entity)});
            continue;
        }
        uint32_t mesh;
        if (movable && p.entity->className == "idGuiEntity" && piece.triangles) {
            materials.screenOf = p.entity->name;
            builder.begin(piece.name + " of " + p.entity->name);
            builder.tint = colourOf(*p.entity);
            builder.add(pieces[p.piece].model);
            builder.tint = {1, 1, 1, 1};
            mesh = builder.finish();
            materials.screenOf.clear();
        } else {
            mesh = colouredMesh(p.piece, colourOf(*p.entity));
        }
        if (mesh == kNone) continue;
        if (movable) out.objects.push_back({p.entity->name, mesh, at, {1, 1, 1, 1}, {std::copysign(1.0f, p.entity->scale[0]), std::copysign(1.0f, p.entity->scale[1]), std::copysign(1.0f, p.entity->scale[2])}});
        else out.instances.push_back({mesh, at});
    }
    for (size_t i = 0; i < extra.size(); ++i) {
        const LoadOptions::ExtraMesh& e = options.extraMeshes[i];
        if (extra[i] != SIZE_MAX) {
            meshOf(extra[i]);
        } else if (!e.mesh.vertices.empty()) {
            builder.begin(e.mesh.name);
            materials.forSprites = e.mesh.name.rfind(kSpriteMeshes, 0) == 0;
            builder.add(e.mesh, e.materials);
            materials.forSprites = false;
            builder.finish();
        }
    }
    std::fill(uses.begin(), uses.end(), 0);
    for (const Placement& p : still) ++uses[p.piece];
    for (size_t i = report.areas; i < pieces.size(); ++i)
        if (!uses[i]) pieces[i].model = Model();
    // Each part by itself. All their materials are known, and what they share is only read once it has its normals.
    std::vector<std::pair<Placement*, Placement*>> parts;
    group(still.data(), still.data() + still.size(), [&](Placement* first, Placement* last) { parts.push_back({first, last}); });
    materials.finish();  // the next take all threads
    std::vector<std::atomic<uint32_t>> left(pieces.size());
    for (size_t i = 0; i < pieces.size(); ++i) left[i] = uses[i];
    parallelFor(pieces.size(), [&](size_t i, unsigned) {
        if (uses[i])
            for (ModelSurface& s : pieces[i].model.surfaces) addNormals(s);
        return true;
    });
    std::vector<Mesh> merged(parts.size());
    std::vector<char> seen(parts.size());
    std::atomic<size_t> finished{0}, squeezed{0};
    if (!parallelFor(parts.size(), [&](size_t i, unsigned) {
            MeshBuilder part(out, materials);
            part.skyCenter = builder.skyCenter;
            part.begin("");
            for (Placement* p = parts[i].first; p != parts[i].second; ++p, ++finished) {
                Piece& piece = pieces[p->piece];
                part.tint = p->tint;
                part.add(piece.model, p->world ? nullptr : &p->transform);
                if (left[p->piece].fetch_sub(1) == 1) piece.model = Model();
            }
            seen[i] = part.finish(merged[i]);
            squeezed += part.squeezed;
            return step(0.7f + 0.2f * float(finished) / float(still.size()), "Geometry");
        }))
        return false;
    builder.squeezed += squeezed;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (!seen[i]) continue;
        merged[i].name = "part " + std::to_string(out.meshes.size());
        out.instances.push_back({uint32_t(out.meshes.size()), {}});
        out.meshes.push_back(std::move(merged[i]));
    }
    took("merging");
    SimplifyOptions simplify;
    simplify.unitsPerMeter = out.unitsPerMeter;
    std::vector<bool> placedMesh(out.meshes.size());
    for (const Instance& i : out.instances) placedMesh[i.mesh] = true;
    done = 0;
    if (!parallelFor(out.meshes.size(), [&](size_t i, unsigned) {
            finalize(out.meshes[i]);
            if (placedMesh[i]) addDistantLevels(out.meshes[i], out.materials, simplify);
            const size_t n = ++done;
            return n % 16 || step(0.9f + 0.1f * float(n) / float(out.meshes.size()), "Geometry");
        }))
        return false;
    took("shapes for the distance");
    builder.begin("sky");
    builder.add(sky);
    const uint32_t skyMesh = builder.finish();
    if (skyMesh != kNone) out.instances.push_back({skyMesh, {}});

    std::vector<uint8_t> plantBytes;
    FoliageFile plants;
    if (game.readFile(foliagePath(map), plantBytes, why) && parseFoliage(plantBytes.data(), plantBytes.size(), plants, why) && !plants.plants.empty()) {
        std::vector<Vec4> rects;
        std::vector<std::vector<Vec4>> pieces;
        std::vector<size_t> cards(plants.names.size());
        for (const FoliagePlant& p : plants.plants) cards[plants.types[p.type].name] += plants.types[p.type].crossed ? 1 : 2;
        const uint32_t material = materials.plantMaterial(plants.names, rects, pieces, cards);
        if (material != kNone) report.plants = addPlants(plants, rects, pieces, material, out);
    }
    applyMood(game, map, mood, entities, playable, out);
    for (LevelMood::Thrown& t : mood.thrown) {
        if (!materials.throwing(t.material, t.color, t.light)) continue;
        LevelEntity e;
        e.layers = std::move(t.layers);
        t.light.there = !t.off && entities.initiallyActive(e);
        out.thrown.push_back(std::move(t.light));
    }
    if (!options.extraMeshes.empty()) out.roundLight = materials.roundLight();
    const TexturePacker& packer = materials.finish();
    took("the rest");
    char packed[96];
    std::snprintf(packed, sizeof(packed), "; %zu of %zu textures packed as %s, waited %.2f s for that", packer.packed(), out.textures.size(),
                  options.blockFormats == BlockFormats::BC ? "BC" : options.blockFormats == BlockFormats::ETC2 ? "ETC2" : "nothing", packer.secondsWaited());
    out.loadTimes = times + packed;

    // What is left of the budget goes to the pages near the player.
    size_t used = out.collision.vertices.size() * sizeof(Vec3) + out.collision.indices.size() * 4;
    for (const Mesh& m : out.meshes) used += m.vertices.size() * sizeof(Vertex) + m.indices.size() * 4;
    for (const Texture& t : out.textures) used += t.data.size();
    const size_t budget = options.memoryBudget ? options.memoryBudget : SIZE_MAX;
    out.virtualPoolBytes = std::clamp(budget > used ? budget - used : 0, kMinPageBudget, mostForPages(options.memoryBudget));
    if (options.memoryBudget && options.blockFormats == BlockFormats::None) out.virtualPoolBytes = std::max(out.virtualPoolBytes, mostForRawPages(options.memoryBudget, used));
    report.virtualTextures = out.virtualTextures.size();
    report.squeezed = builder.squeezed;
    return true;
}

std::vector<std::string> rageMaps(const GameData& game) {
    std::vector<std::string> out;
    if (game.archives().empty()) return out;
    for (const ResourceEntry& e : game.archives()[0]->entries()) {
        const std::string file(e.file);
        const size_t at = file.find("/_combo/");
        if (!startsWith(file, "maps/") || !endsWith(file, ".proc") || at == std::string::npos) continue;
        const std::string map = file.substr(5, at - 5);
        if (procPath(map) == file && std::find(out.begin(), out.end(), map) == out.end()) out.push_back(map);
    }
    return out;
}

namespace {

class RageLevels : public LevelProvider {
public:
    std::vector<LevelInfo> list(const std::string& dir, std::string* note) override {
        std::vector<LevelInfo> out;
        for (GameData::Mode mode : {GameData::Mode::SinglePlayer, GameData::Mode::Multiplayer}) {
            const bool mp = mode == GameData::Mode::Multiplayer;
            GameData game;
            std::string error;
            if (!game.open(dir, mode, error)) {
                if (!mp && note) *note = error;
                continue;
            }
            for (const std::string& map : rageMaps(game))
                out.push_back({(mp ? "mp:" : "sp:") + map, levelTitle(map) + (mp ? " (multiplayer)" : "")});
        }
        return out;
    }

    bool load(const std::string& dir, const std::string& id, const LoadOptions& options, Scene& out,
              std::string& error) override {
        const bool mp = startsWith(id, "mp:");
        GameData game;
        if (!game.open(dir, mp ? GameData::Mode::Multiplayer : GameData::Mode::SinglePlayer, error)) return false;
        return loadRageLevel(game, id.size() > 3 ? id.substr(3) : "", options, out, error);
    }
};

}  // namespace

void registerFormatProviders(LevelRegistry& registry) { registry.add(std::make_unique<RageLevels>()); }

}  // namespace rage
