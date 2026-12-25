#include "engine/formats/rage_level.h"

#include <atomic>
#include <cstring>
#include <map>
#include <mutex>
#include <unordered_set>

#include "engine/formats/bcm.h"
#include "engine/formats/bimage.h"
#include "engine/formats/bmodel.h"
#include "engine/formats/level.h"
#include "engine/formats/material.h"
#include "engine/formats/page_atlas.h"

namespace rage {
namespace {

constexpr size_t kPageBytes = 86016;  // one atlas page as RGBA8 with its mip levels
constexpr size_t kMinPageBudget = 64u << 20;
constexpr float kGlowOffset = 0.25f;  // glow layers sit this far in front of their surface

std::string_view text(const std::vector<uint8_t>& b) { return {reinterpret_cast<const char*>(b.data()), b.size()}; }
bool startsWith(const std::string& s, const char* p) { return s.compare(0, std::strlen(p), p) == 0; }
bool endsWith(const std::string& s, const char* p) {
    const size_t n = std::strlen(p);
    return s.size() >= n && s.compare(s.size() - n, n, p) == 0;
}
Vec3 vec(const float* f) { return {f[0], f[1], f[2]}; }

// How a surface's material is drawn.
struct Look {
    enum class Kind { Hidden, Pages, Plain, ByPart, SkyBox } kind = Kind::Hidden;
    int pageFile = -1;                // Pages
    bool masked = false;              // Pages
    uint32_t material = kNone;        // Plain: index into Scene::materials
    uint32_t glow = kNone;            // Plain: an extra layer on top
    bool vertexColor = false;         // Plain: multiply by the model's colours
    uint32_t faces[6] = {};           // SkyBox: materials for +x -x +y -y +z -z
};

// Builds materials and small textures on demand, by material name.
class Materials {
public:
    Materials(const GameData& game, Scene& scene, PageAtlas& atlas, RageLevelReport& report)
        : game_(game), scene_(scene), atlas_(atlas), report_(report) {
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

    const Look& look(const std::string& name) {
        auto [it, fresh] = looks_.try_emplace(name);
        if (fresh) it->second = make(name);
        return it->second;
    }

    // The rectangles of _vmtr that props need.
    struct Prop {
        uint32_t material;
        VirtualMapping mapping;
        bool masked;
    };
    std::vector<Prop> props;
    std::string propFile;

private:
    uint32_t addMaterial(Material m) {
        scene_.materials.push_back(std::move(m));
        return uint32_t(scene_.materials.size()) - 1;
    }

    Look make(const std::string& name) {
        Look look;
        MaterialDecl decl;
        std::vector<uint8_t> bytes;
        std::string error;
        const GameData::Hit hit = game_.find("material", name);
        Material m;
        m.name = name;
        if (!hit || !game_.read(hit, bytes, error) || !parseMaterial(name, std::string(text(bytes)), decl)) {
            ++report_.missingTextures;
            m.baseColor = {0.3f, 0.3f, 0.3f, 1};
            look.kind = Look::Kind::Plain;
            look.material = addMaterial(m);
            return look;
        }
        SurfaceState state = surfaceState(decl, programs_);
        m.twoSided = state.state.cull == CullMode::None;
        switch (decl.kind) {
            case MaterialKind::Nothing: break;
            case MaterialKind::VmtrByPart: look.kind = Look::Kind::ByPart; break;
            case MaterialKind::Unique: {
                const int file = atlas_.addFile(game_.virtualTexturePath(decl.pageFile, ".pages"));
                if (atlas_.levels(file)) {
                    look.kind = Look::Kind::Pages;
                    look.pageFile = file;
                    look.masked = state.alphaTest;
                    break;
                }
                ++report_.missingTextures;
                m.baseColor = {0.35f, 0.32f, 0.28f, 1};
                look.kind = Look::Kind::Plain;
                look.material = addMaterial(m);
                break;
            }
            case MaterialKind::Vmtr:
                look.kind = Look::Kind::Plain;
                if (state.alphaTest) m.alphaMode = AlphaMode::Mask;
                look.material = addMaterial(m);
                props.push_back({look.material, decl.mapping, state.alphaTest});
                if (propFile.empty()) propFile = game_.virtualTexturePath(decl.pageFile, ".pages");
                if (decl.program("addprogram") && decl.mainImage())
                    look.glow = imageMaterial(name + " glow", *decl.mainImage(), SurfaceBlend::Add, false, m.twoSided, false);
                break;
            case MaterialKind::Images: {
                const std::string* stage = decl.program("stageprogram");
                const std::string* blend = decl.program("blendprogram");
                RenderProg prog;
                if (stage && blend && startsWith(*stage, "environment") && programs_.resolve(*blend, prog))
                    state.blend = classifyBlend(prog.state);  // reflections are not drawn, only the tint
                const bool sky = stage && startsWith(*stage, "sky");
                if (stage && startsWith(*stage, "skybox") && decl.image("envmap")) {
                    look.kind = Look::Kind::SkyBox;  // the cloud layers are not drawn
                    for (uint32_t f = 0; f < 6; ++f) {
                        look.faces[f] = imageMaterial(name, *decl.image("envmap"), SurfaceBlend::Opaque, false, true, true, f);
                        if (look.faces[f] == kNone) look.kind = Look::Kind::Hidden;
                    }
                    break;
                }
                const std::string* image = sky && decl.image("spare1map") ? decl.image("spare1map") : decl.mainImage();
                if (!image || state.blend == SurfaceBlend::Other) break;
                look.material = imageMaterial(name, *image, state.blend, state.alphaTest, m.twoSided, sky);
                if (look.material == kNone) break;
                look.kind = Look::Kind::Plain;
                look.vertexColor = !sky;
                break;
            }
        }
        return look;
    }

    // An unlit material showing one image, or kNone.
    uint32_t imageMaterial(const std::string& name, const std::string& image, SurfaceBlend blend, bool alphaTest,
                           bool twoSided, bool sky, uint32_t face = 0) {
        Material m;
        m.name = name;
        m.unlit = true;
        m.twoSided = twoSided;
        m.alphaMode = blend != SurfaceBlend::Opaque ? AlphaMode::Blend : alphaTest ? AlphaMode::Mask : AlphaMode::Opaque;
        const auto key = std::make_pair(image, int(blend) + 16 * int(face));
        auto it = textures_.find(key);
        if (it == textures_.end()) it = textures_.emplace(key, loadImage(image, blend, alphaTest, sky, face)).first;
        if (it->second == kNone) {
            ++report_.missingTextures;
            if (blend != SurfaceBlend::Opaque) return kNone;
            m.baseColor = {0.2f, 0.2f, 0.2f, 1};
        }
        m.albedoTexture = it->second;
        return addMaterial(m);
    }

    uint32_t loadImage(const std::string& name, SurfaceBlend blend, bool alphaTest, bool sky, uint32_t face) {
        const std::string wanted = normalizeImageName(name);
        Texture t;
        BImage image;
        std::vector<uint8_t> bytes, px;
        std::string error;
        uint32_t w = 4, h = 4;
        if (startsWith(wanted, "_white") || startsWith(wanted, "constantcolor")) {
            px.assign(64, 255);
        } else {
            GameData::Hit hit = game_.find("image", wanted);
            if (!hit) hit = game_.find("atlas", wanted);
            if (!hit) hit = game_.findFile(bimagePath(wanted));
            if (!hit || !game_.read(hit, bytes, error) || !parseBImage(std::move(bytes), image)) return kNone;
            const uint32_t limit = uint32_t(sky ? std::max<size_t>(maxImageSize, 2048) : maxImageSize);
            uint32_t skip = 0;
            while (skip + 1 < image.levelCount && std::max(image.width, image.height) >> skip > limit) ++skip;
            const BImageLevel* base = image.find(skip, face);
            if (!base) return kNone;
            w = base->width, h = base->height;
            const bool plain = blend == SurfaceBlend::Opaque || blend == SurfaceBlend::Alpha;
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
                if (ok) return addTexture(std::move(t), wanted);
                t = Texture();
            }
            if (!decodeBImage(image, *base, px)) return kNone;
            image = BImage();
        }
        // Renderers only know alpha blending, so express the other modes with it.
        for (size_t i = 0; i + 3 < px.size(); i += 4) {
            uint8_t* p = &px[i];
            const int top = std::max({p[0], p[1], p[2]});
            const int luma = (p[0] * 54 + p[1] * 183 + p[2] * 19) >> 8;
            auto black = [&](int alpha) { p[0] = p[1] = p[2] = 0, p[3] = uint8_t(std::clamp(alpha, 0, 255)); };
            auto light = [&](int alpha) {  // adds p: full colour, with the brightness moved to alpha
                for (int c = 0; c < 3; ++c) p[c] = uint8_t(top ? p[c] * 255 / top : 0);
                p[3] = uint8_t(top * alpha / 255);
            };
            switch (blend) {
                case SurfaceBlend::Add: light(255); break;
                case SurfaceBlend::AddAlpha: light(p[3]); break;
                case SurfaceBlend::Premultiplied:
                    for (int c = 0; c < 3; ++c) p[c] = uint8_t(p[3] ? std::min(255, p[c] * 255 / p[3]) : 0);
                    break;
                case SurfaceBlend::Multiply: black(255 - luma); break;
                case SurfaceBlend::MultiplyAlpha: black(p[3] - luma); break;
                case SurfaceBlend::InverseMultiply: black(luma); break;
                default: break;
            }
        }
        t = makeTextureRGBA8("", w, h, std::move(px));
        if (w % 4 == 0 && h % 4 == 0) t = compressTexture(t, alphaTest || blend != SurfaceBlend::Opaque);
        return addTexture(std::move(t), wanted);
    }

    uint32_t addTexture(Texture t, const std::string& name) {
        t.name = name;
        scene_.textures.push_back(std::move(t));
        return uint32_t(scene_.textures.size()) - 1;
    }

    const GameData& game_;
    Scene& scene_;
    PageAtlas& atlas_;
    RageLevelReport& report_;
    RenderProgSet programs_;
    std::map<std::string, Look> looks_;
    std::map<std::pair<std::string, int>, uint32_t> textures_;
};

Vertex convert(const ModelVertex& v, bool useColor) {
    Vertex o;
    o.position = vec(v.position);
    o.normal = normalize({unpackDirection(v.normal[0]), unpackDirection(v.normal[1]), unpackDirection(v.normal[2])}, {0, 0, 1});
    Vec3 t = normalize({unpackDirection(v.tangent[0]), unpackDirection(v.tangent[1]), unpackDirection(v.tangent[2])}, {1, 0, 0});
    o.tangent = {t.x, t.y, t.z, v.tangent[3] ? 1.0f : -1.0f};
    o.uv = {std::isfinite(v.st[0]) ? v.st[0] : 0, std::isfinite(v.st[1]) ? v.st[1] : 0};
    if (useColor) {
        for (int i = 0; i < 3; ++i) o.color[i] = uint8_t(srgbToLinear(float(v.color[i]) / 255) * 255 + 0.5f);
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
}

// Converts models to meshes.
class MeshBuilder {
public:
    MeshBuilder(Scene& scene, Materials& materials, PageAtlas& atlas) : scene_(scene), materials_(materials), atlas_(atlas) {}

    // `level` is the finest page level to use. Returns the mesh's index, or kNone if nothing is visible.
    uint32_t add(const std::string& name, Model& model, uint32_t level) {
        mesh_ = Mesh();
        mesh_.name = name;
        lists_.clear();
        for (size_t i = 0; i < model.surfaces.size(); ++i) {
            ModelSurface& s = model.surfaces[i];
            const Look look = materials_.look(s.material);
            if (look.kind == Look::Kind::Hidden) continue;
            if (look.kind == Look::Kind::SkyBox) {
                addSkyBox(look, s);
                continue;
            }
            addNormals(s);
            if (look.kind == Look::Kind::Pages) {
                addPages(s, look, level);
            } else if (look.kind == Look::Kind::Plain) {
                addPlain(s, look, 0, uint32_t(s.vertices.size()) - 1);
            } else {
                for (const ModelSourceMaterial& part : model.sources) {
                    if (part.surface != i || part.firstVertex > part.lastVertex || part.lastVertex == kNone) continue;
                    const Look partLook = materials_.look(part.material);
                    if (partLook.kind == Look::Kind::Plain) addPlain(s, partLook, part.firstVertex, part.lastVertex);
                }
            }
        }
        size_t total = 0;
        for (const auto& l : lists_) total += l.second.size();
        if (!total) return kNone;
        mesh_.indices.reserve(total);
        for (const auto& l : lists_) {
            if (l.second.empty()) continue;
            mesh_.submeshes.push_back({uint32_t(mesh_.indices.size()), uint32_t(l.second.size()), l.first, {}});
            mesh_.indices.insert(mesh_.indices.end(), l.second.begin(), l.second.end());
        }
        mesh_.vertices.shrink_to_fit();
        scene_.meshes.push_back(std::move(mesh_));
        return uint32_t(scene_.meshes.size()) - 1;
    }

    Vec3 skyCenter;  // of sky boxes, which look right only from their middle

    // Page materials know their texture only as a number within the atlas until the atlas is built.
    void assignTextures(uint32_t firstAtlasTexture) {
        for (int masked = 0; masked < 2; ++masked)
            for (size_t i = 0; i < pageMaterials_[masked].size(); ++i)
                scene_.materials[pageMaterials_[masked][i]].albedoTexture =
                    firstAtlasTexture + (masked ? atlas_.textureCount(false) : 0) + uint32_t(i);
    }

private:
    void addPlain(const ModelSurface& s, const Look& look, uint32_t first, uint32_t last) {
        std::vector<uint32_t> map(s.vertices.size(), kNone);
        for (int layer = 0; layer < (look.glow == kNone ? 1 : 2); ++layer) {
            std::fill(map.begin(), map.end(), kNone);
            std::vector<uint32_t>& list = lists_[layer ? look.glow : look.material];
            for (size_t i = 0; i + 2 < s.indices.size(); i += 3) {
                if (s.indices[i] < first || s.indices[i] > last) continue;
                for (int k = 0; k < 3; ++k) {
                    const uint16_t v = s.indices[i + size_t(k)];
                    if (map[v] == kNone) {
                        map[v] = uint32_t(mesh_.vertices.size());
                        mesh_.vertices.push_back(convert(s.vertices[v], look.vertexColor));
                        Vertex& o = mesh_.vertices.back();
                        if (layer) o.position += o.normal * kGlowOffset;
                    }
                    list.push_back(map[v]);
                }
            }
        }
    }

    void addPages(const ModelSurface& s, const Look& look, uint32_t level) {
        const uint32_t levels = atlas_.levels(look.pageFile);
        std::unordered_map<uint64_t, uint32_t> shared;  // atlas page and vertex to new vertex
        for (size_t i = 0; i + 2 < s.indices.size(); i += 3) {
            const uint16_t* v = &s.indices[i];
            const Vertex tri[3] = {convert(s.vertices[v[0]], false), convert(s.vertices[v[1]], false),
                                   convert(s.vertices[v[2]], false)};
            for (uint32_t l = std::min(level, levels - 1); l < levels; ++l) {
                const bool done = cutToPages(tri, 1u << (levels - 1 - l), [&](const PagePolygon& p) {
                    const PageAtlas::Tile tile = atlas_.place(look.pageFile, l, p.x, p.y, look.masked);
                    std::vector<uint32_t>& list = lists_[pageMaterial(tile.texture, look.masked)];
                    const uint64_t page = (uint64_t(tile.texture) << 8 | tile.y << 4 | tile.x) << 16;
                    uint32_t corner[8];
                    for (int c = 0; c < p.count; ++c) {
                        uint32_t next = uint32_t(mesh_.vertices.size());
                        if (p.source[c] >= 0) next = shared.try_emplace(page | v[p.source[c]], next).first->second;
                        corner[c] = next;
                        if (next < mesh_.vertices.size()) continue;
                        mesh_.vertices.push_back(p.corners[c]);
                        mesh_.vertices.back().uv = PageAtlas::atlasUv(tile, p.corners[c].uv);
                    }
                    for (int c = 2; c < p.count; ++c) list.insert(list.end(), {corner[0], corner[c - 1], corner[c]});
                });
                if (done) break;
            }
        }
    }

    // Six sides in place of the model, which the game textures by view direction.
    void addSkyBox(const Look& look, const ModelSurface& s) {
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
            std::vector<uint32_t>& list = lists_[look.faces[f]];
            for (uint32_t i : {0u, 1u, 2u, 2u, 1u, 3u}) list.push_back(base + i);
        }
    }

    uint32_t pageMaterial(uint32_t texture, bool masked) {
        std::vector<uint32_t>& known = pageMaterials_[masked];
        while (known.size() <= texture) {
            Material m;
            m.name = std::string(masked ? "masked pages " : "pages ") + std::to_string(known.size());
            m.unlit = true;
            m.alphaMode = masked ? AlphaMode::Mask : AlphaMode::Opaque;
            m.twoSided = masked;
            known.push_back(uint32_t(scene_.materials.size()));
            scene_.materials.push_back(std::move(m));
        }
        return known[texture];
    }

    Scene& scene_;
    Materials& materials_;
    PageAtlas& atlas_;
    Mesh mesh_;
    std::map<uint32_t, std::vector<uint32_t>> lists_;  // indices by material
    std::vector<uint32_t> pageMaterials_[2];
};

// A model being loaded: a piece of the world or an object.
struct Area {
    Model model;
    Aabb bounds;
    float distance = 0;               // from the start position
    std::vector<uint64_t> pages;      // finest level pages touched: file, masked, y, x
    uint32_t level = 0;
};

uint64_t coarser(uint64_t page, uint32_t level) {
    const uint64_t x = (page & 0xffff) >> level, y = (page >> 16 & 0xffff) >> level;
    return page >> 32 << 32 | y << 16 | x;
}

void listPages(Area& a, Materials& materials, const PageAtlas& atlas) {
    std::unordered_set<uint64_t> set;
    for (const ModelSurface& s : a.model.surfaces) {
        const Look& look = materials.look(s.material);
        if (look.kind != Look::Kind::Pages) continue;
        const int wide = 1 << (atlas.levels(look.pageFile) - 1);
        for (size_t i = 0; i + 2 < s.indices.size(); i += 3) {
            int lo[2] = {wide, wide}, hi[2] = {0, 0};
            for (int k = 0; k < 3; ++k)
                for (int c = 0; c < 2; ++c) {
                    const float st = s.vertices[s.indices[i + size_t(k)]].st[c];
                    const int p = std::min(int(clampf(std::isfinite(st) ? st : 0, 0, 1) * float(wide)), wide - 1);
                    lo[c] = std::min(lo[c], p), hi[c] = std::max(hi[c], p);
                }
            if (int64_t(hi[0] - lo[0] + 1) * (hi[1] - lo[1] + 1) > 4096) continue;
            for (int y = lo[1]; y <= hi[1]; ++y)
                for (int x = lo[0]; x <= hi[0]; ++x)
                    set.insert(uint64_t(look.pageFile) << 33 | uint64_t(look.masked) << 32 | uint64_t(y) << 16 | uint64_t(x));
        }
    }
    a.pages.assign(set.begin(), set.end());
}

// Picks a page level per area so that at most `limit` pages are used: the finest that fits everywhere,
// and one finer for as many of the nearest areas as possible.
void chooseLevels(std::vector<Area>& areas, size_t limit) {
    std::vector<Area*> near;
    for (Area& a : areas) near.push_back(&a);
    std::stable_sort(near.begin(), near.end(), [](const Area* a, const Area* b) { return a->distance < b->distance; });
    auto count = [&](size_t fine, uint32_t level) {  // the first `fine` areas use level - 1
        std::unordered_set<uint64_t> set;
        for (size_t i = 0; i < near.size() && set.size() <= limit; ++i) {
            const uint32_t l = i < fine ? level - 1 : level;
            for (uint64_t p : near[i]->pages) set.insert(coarser(p, l) | uint64_t(l) << 60);
        }
        return set.size();
    };
    uint32_t level = 0;
    while (level < 14 && count(0, level) > limit) ++level;
    size_t lo = 0, hi = level ? near.size() : 0;
    while (lo < hi) {
        const size_t mid = (lo + hi + 1) / 2;
        if (count(mid, level) <= limit) lo = mid;
        else hi = mid - 1;
    }
    for (size_t i = 0; i < near.size(); ++i) near[i]->level = i < lo ? level - 1 : level;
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

void loadCollision(const GameData& game, const std::string& map, CollisionMesh& out, Aabb& bounds) {
    std::vector<uint8_t> bytes, stream;
    std::string error;
    BcmModel model;
    if (!game.readFile(worldCollisionPath(map), bytes, error) || !parseBcm(bytes.data(), bytes.size(), model, error)) return;
    if (model.external && !game.readFile(worldCollisionStreamPath(map), stream, error)) return;
    bounds.add(vec(model.bounds.min));
    bounds.add(vec(model.bounds.max));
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

std::string titleOf(const std::string& map) {
    const size_t slash = map.rfind('/');
    std::string t = slash == std::string::npos ? map : map.substr(slash + 1);
    for (size_t i = t.size(); i-- > 1;)  // "deadcity1" to "deadcity 1"
        if (t[i] >= '0' && t[i] <= '9' && t[i - 1] >= 'a' && t[i - 1] <= 'z') t.insert(i, 1, ' ');
    bool start = true;
    for (char& c : t) {
        if (c == '_') c = ' ';
        if (start && c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
        start = c == ' ';
    }
    return t;
}

}  // namespace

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
        if (cancelled) error = "Loading was cancelled.";
        return !cancelled;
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
    if (game.readFile(entitiesPath(map), bytes, why)) parseEntities(text(bytes), entities, why);
    std::vector<uint8_t>().swap(bytes);
    if (!step(0.01f, "Collision")) return false;

    out.name = titleOf(map);
    out.unitsPerMeter = kRageUnitsPerMeter;
    Aabb playable;
    loadCollision(game, map, out.collision, playable);
    if (const LevelEntity* start = defaultPlayerStart(entities)) {
        out.spawn.position = vec(start->position.data());
        out.spawn.yaw = std::atan2(start->axis[0][1], start->axis[0][0]);
    } else if (playable.valid()) {
        out.spawn.position = playable.center();
    }

    // World geometry.
    std::vector<Area> areas(size_t(proc.numAreas));
    std::atomic<size_t> missing{0}, done{0};
    if (!parallelFor(areas.size(), [&](size_t i, unsigned) {
            Area& a = areas[i];
            if (!loadModel(game, game.findFile(areaModelPath(map, int(i))), a.model)) ++missing, a.model = Model();
            for (const ModelSurface& s : a.model.surfaces)
                if (s.boundsMin[0] <= s.boundsMax[0]) a.bounds.add(vec(s.boundsMin)), a.bounds.add(vec(s.boundsMax));
            const Vec3 p = out.spawn.position;
            if (a.bounds.valid()) a.distance = length(vmin(vmax(p, a.bounds.min), a.bounds.max) - p);
            const size_t n = ++done;
            return n % 32 || step(0.05f + 0.15f * float(n) / float(areas.size()), "Geometry");
        }))
        return false;
    report.areas = areas.size();
    report.missingAreas = missing;
    if (report.missingAreas == areas.size()) {
        error = map + ": the level's geometry could not be read";
        return false;
    }

    // Objects. Static ones are already part of the areas.
    struct Prop {
        std::string name;
        size_t piece = 0;  // index into areas, after those of the world
        std::vector<Mat4> placed;
    };
    std::map<const ResourceEntry*, Prop> props;
    for (const LevelEntity& e : entities.entities) {
        if (e.renderModel.empty() || e.className == "idStaticEntity" || e.hidden || !entities.initiallyActive(e)) continue;
        GameData::Hit hit = game.find("model", e.renderModel);
        if (!hit) hit = game.find("model", e.renderModel + ".bmodel");
        if (!hit) {
            report.missingModels += e.renderModel != "NULL";
            continue;
        }
        auto [it, fresh] = props.try_emplace(hit.entry);
        if (fresh) {
            it->second.name = e.renderModel;
            it->second.piece = areas.size();
            areas.emplace_back();
            areas.back().distance = FLT_MAX;
            if (!loadModel(game, hit, areas.back().model)) ++report.missingModels, areas.back().model = Model();
        }
        Area& piece = areas[it->second.piece];
        if (piece.model.surfaces.empty()) continue;
        it->second.placed.push_back(placement(e));
        piece.distance = std::min(piece.distance, length(vec(e.position.data()) - out.spawn.position));
        ++report.entities;
    }
    Model sky;
    loadModel(game, game.findFile(skyModelPath(map)), sky);
    if (!step(0.22f, "Materials")) return false;

    // Materials, and with them the ordinary images. This settles what is left for pages.
    PageAtlas atlas;
    Materials materials(game, out, atlas, report);
    if (options.memoryBudget) materials.maxImageSize = 512;
    size_t vertices = 0, indices = 0;
    auto prepare = [&](const Model& m) {
        for (const ModelSurface& s : m.surfaces) {
            vertices += s.vertices.size(), indices += s.indices.size();
            if (materials.look(s.material).kind == Look::Kind::ByPart)
                for (const ModelSourceMaterial& part : m.sources) materials.look(part.material);
        }
    };
    for (const Area& a : areas) prepare(a.model);
    prepare(sky);

    auto expanded = [](uint32_t w, uint32_t h) { return size_t(w) * h * 16 / 3; };
    size_t used = vertices * 5 / 4 * sizeof(Vertex) + indices * 5 / 4 * 4 + out.collision.vertices.size() * sizeof(Vec3) +
                  out.collision.indices.size() * 4;
    for (const Texture& t : out.textures) used += expanded(t.width, t.height);
    const size_t budget = options.memoryBudget ? options.memoryBudget : SIZE_MAX;
    const int propPages = materials.props.empty() ? -1 : atlas.addFile(materials.propFile);
    const uint32_t propLevels = propPages < 0 ? 0 : atlas.levels(propPages);
    uint32_t propSize = 1024;
    size_t propBytes = 0;
    for (; propLevels; propSize /= 2) {
        propBytes = 0;
        for (const Materials::Prop& p : materials.props) {
            uint32_t level, w, h;
            virtualRectSize({p.mapping.scaleS, p.mapping.scaleT}, 1u << (propLevels - 1), propSize, level, w, h);
            propBytes += expanded(w, h);
        }
        if (propBytes <= (budget > used ? budget - used : 0) / 4 || propSize <= 64) break;
    }
    used += propBytes;
    if (!parallelFor(areas.size(), [&](size_t i, unsigned) {
            listPages(areas[i], materials, atlas);  // every material is known by now, so this only reads
            return true;
        }))
        return false;
    const size_t pageBudget = std::max(kMinPageBudget, budget > used ? budget - used : 0);
    chooseLevels(areas, pageBudget / kPageBytes);

    // Meshes. Models are released as they are converted.
    MeshBuilder builder(out, materials, atlas);
    builder.skyCenter = out.spawn.position;
    for (size_t i = 0; i < report.areas; ++i) {
        const uint32_t mesh = builder.add("area " + std::to_string(i), areas[i].model, areas[i].level);
        if (mesh != kNone) out.instances.push_back({mesh, {}});
        areas[i].model = Model();
        if (i % 32 == 0 && !step(0.25f + 0.15f * float(i) / float(areas.size()), "Geometry")) return false;
    }
    for (auto& p : props) {
        Area& piece = areas[p.second.piece];
        const uint32_t mesh = p.second.placed.empty() ? kNone : builder.add(p.second.name, piece.model, piece.level);
        if (mesh != kNone)
            for (const Mat4& m : p.second.placed) out.instances.push_back({mesh, m});
        piece.model = Model();
    }
    const uint32_t skyMesh = builder.add("sky", sky, 0);
    if (skyMesh != kNone) out.instances.push_back({skyMesh, {}});
    sky = Model();

    // Textures.
    const size_t firstProp = out.textures.size();
    out.textures.resize(firstProp + (propLevels ? materials.props.size() : 0));
    std::atomic<size_t> unreadable{0};
    if (!parallelFor(out.textures.size() - firstProp, [&](size_t i, unsigned) {
            const Materials::Prop& p = materials.props[i];
            const std::string& name = out.materials[p.material].name;
            Texture t;
            if (!readVirtualRect(materials.propFile, {p.mapping.scaleS, p.mapping.scaleT},
                                 {p.mapping.biasS, p.mapping.biasT}, propSize, t)) {
                ++unreadable;
                t = makeTextureRGBA8("", 4, 4, std::vector<uint8_t>(64, 128));
            }
            t.name = name;
            out.textures[firstProp + i] = compressTexture(t, p.masked);
            return i % 8 || step(0.4f + 0.1f * float(i) / float(materials.props.size()), "Textures");
        }))
        return false;
    for (size_t i = 0; i < materials.props.size(); ++i) {
        Material& m = out.materials[materials.props[i].material];
        if (propLevels) {
            m.albedoTexture = uint32_t(firstProp + i);
        } else {
            m.baseColor = {0.3f, 0.3f, 0.3f, 1};
            m.alphaMode = AlphaMode::Opaque;
            ++report.missingTextures;
        }
    }
    const uint32_t firstAtlas = uint32_t(out.textures.size());
    if (!atlas.build(out.textures, [&](float f) { return step(0.5f + 0.5f * f, "Textures"); })) return false;
    builder.assignTextures(firstAtlas);
    report.missingTextures += unreadable + atlas.failedPages();
    report.pages = atlas.pageCount();
    report.finestPages = atlas.pageCount(0);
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
                out.push_back({(mp ? "mp:" : "sp:") + map, titleOf(map) + (mp ? " (multiplayer)" : "")});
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
