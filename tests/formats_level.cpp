// Loads a made-up level through the same path as the app, and damages it.
#include <cstdio>
#include <filesystem>
#include <random>

#include "engine/render/look.h"
#include "engine/formats/bcm.h"
#include "engine/formats/bimage.h"
#include "engine/formats/bmodel.h"
#include "engine/formats/particle_decl.h"
#include "engine/formats/level.h"
#include "engine/formats/rage_level.h"
#include "engine/formats/vt.h"
#include "engine/render/preview/software_renderer.h"
#include "tests/check.h"
#include "tests/formats_data.h"

using namespace rage;
namespace fs = std::filesystem;

namespace {

std::string str(const fake::Bytes& b) { return std::string(b.b.begin(), b.b.end()); }

void write(const fs::path& path, const std::string& data) {
    fs::create_directories(path.parent_path());
    std::FILE* f = std::fopen(path.string().c_str(), "wb");
    CHECK(f != nullptr);
    if (!f) return;
    CHECK(std::fwrite(data.data(), 1, data.size(), f) == data.size());
    std::fclose(f);
}

std::vector<fake::Entry> levelEntries() {
    const std::string at = "maps/game/toy/toy/";
    return {
        {"file", at + "_combo/toy.proc", at + "_combo/toy.proc",
         "mapProcFile005\ninterAreaPortals { 1 0 }\n"},
        {"model", at + "_combo/_area0.bmodel", at + "_combo/_area0.bmodel",
         str(fake::squareModel(at + "mega.decl", 100, 0))},
        {"model", "crate.bmodel", "crate.bmodel", str(fake::squareModel("crate", 10, 5))},
        {"material", at + "mega.decl", at + "mega.decl", "{\nstageProgram landUniqueBump\nlandDimensions 1\nlandPageFile \"toy\"\n}"},
        {"material", "crate", "crate.decl",
         "{\nvirtualmapping { 0.5, 0.5, 0.5, 0.0 }\nusevirtualmapping 1.0\npagetablemap _vmtrpagetable\n}"},
        {"cm", at + "_combo/world", at + "_combo/world.bcm", str(fake::floorCollision(100, 0x8))},
    };
}

// Folders are made next to the test program and removed again.
struct Folder {
    fs::path path;
    explicit Folder(const char* name) : path(fs::current_path() / (std::string("formats_test_") + name)) {
        fs::remove_all(path);
        write(path / "base/gameresources.resources", str(fake::archive(levelEntries())));
        write(path / "virtualtextures/toy.pages", str(fake::pagesFile()));
        write(path / "virtualtextures/_vmtr.pages", str(fake::pagesFile()));
    }
    ~Folder() { fs::remove_all(path); }
};

bool load(const Folder& f, const LoadOptions& options, Scene& scene, std::string& error) {
    LevelRegistry registry;
    registerFormatProviders(registry);
    auto levels = registry.list(f.path.string());
    if (levels.size() != 1) return error = "level not listed", false;
    return LevelRegistry::load(levels[0], f.path.string(), options, scene, error);
}

// Colour of the level's floor at a point, through the mesh and its texture.
int floorBrightness(const Scene& s, const SoftwarePages& pages, float x, float y) {
    for (const Submesh& u : s.meshes[0].submeshes)
        for (uint32_t i = 0; i < u.indexCount; i += 3) {
            const Vertex* v[3];
            for (int k = 0; k < 3; ++k) v[k] = &s.meshes[0].vertices[s.meshes[0].indices[u.firstIndex + i + uint32_t(k)]];
            auto edge = [&](const Vertex* a, const Vertex* b) {
                return (b->position.x - a->position.x) * (y - a->position.y) - (b->position.y - a->position.y) * (x - a->position.x);
            };
            const float w0 = edge(v[1], v[2]), w1 = edge(v[2], v[0]), w2 = edge(v[0], v[1]), sum = w0 + w1 + w2;
            if (w0 < 0 || w1 < 0 || w2 < 0 || sum <= 0) continue;
            const Vec2 uv = (v[0]->uv * w0 + v[1]->uv * w1 + v[2]->uv * w2) * (1 / sum);
            const Material& mat = s.materials[u.material];
            if (mat.virtualTexture == kNone) return -1;
            const float texel = 1.0f / 512;  // sharp enough for the finest level
            return int(std::lround(pages.sample(mat, uv, {texel, 0}, {0, texel}).y * 255));
        }
    return -1;
}

}  // namespace

TEST(only_devices_with_much_memory_get_a_large_pool_for_pages) {
    constexpr size_t mb = size_t(1) << 20;
    CHECK(mostForPages(0) == 184 * mb && mostForPages(1000 * mb) == 184 * mb);
    CHECK(mostForPages(1500 * mb) > 250 * mb && mostForPages(1500 * mb) < 320 * mb);
    CHECK(mostForPages(2100 * mb) == 480 * mb && mostForPages(SIZE_MAX) == 480 * mb);
    // Not compressed: never less than that, on a small phone up to 350 MB, on a larger one what leaves 400 free.
    CHECK(mostForRawPages(300 * mb, 300 * mb) == 184 * mb && mostForRawPages(100 * mb, 5000 * mb) == 184 * mb);
    CHECK(mostForRawPages(660 * mb, 300 * mb) == 350 * mb && mostForRawPages(660 * mb, 100 * mb) == 350 * mb);
    CHECK(mostForRawPages(540 * mb, 300 * mb) == 230 * mb && mostForRawPages(990 * mb, 700 * mb) == 630 * mb);
    CHECK(mostForRawPages(1450 * mb, 300 * mb) == 700 * mb && mostForRawPages(760 * mb, 600 * mb) == 350 * mb);
}

TEST(level_loads_from_archive) {
    Folder f("load");
    Scene s;
    std::string error;
    CHECK(load(f, {}, s, error));
    if (!error.empty()) std::printf("%s\n", error.c_str());
    CHECK(s.name == "Toy");
    CHECK(s.meshes.size() == 1 && s.instances.size() == 1);
    if (s.meshes.empty()) return;
    double area = 0;
    const Mesh& m = s.meshes[0];
    for (size_t i = 0; i < m.indices.size(); i += 3) {
        const Vec3 a = m.vertices[m.indices[i]].position;
        const Vec3 n = cross(m.vertices[m.indices[i + 1]].position - a, m.vertices[m.indices[i + 2]].position - a);
        CHECK(n.z > 0);
        area += n.z / 2;
    }
    CHECK_NEAR(area, 10000, 0.5);
    SoftwarePages pages(s, 1);
    PageStreamer::View view;
    view.eye = {50, 50, 20};
    view.viewProjection = perspectiveReversedInfinite(1, 1, 1) * viewFromAngles(view.eye, 0, radians(-89));
    pages.update(view);
    // The light in it is shown as it is stored, 32 and 64. The missing page falls back to the coarser level.
    CHECK_NEAR(floorBrightness(s, pages, 20, 80), 32, 3);
    CHECK_NEAR(floorBrightness(s, pages, 80, 80), 64, 3);
    CHECK_NEAR(floorBrightness(s, pages, 20, 20), 64, 3);
    CHECK_NEAR(floorBrightness(s, pages, 80, 20), 64, 3);
    CHECK(s.collision.indices.size() == 6);
    // For a game with solids of its own.
    Scene played;
    LoadOptions without;
    without.collision = false;
    CHECK(load(f, without, played, error) && played.collision.indices.empty() && played.collision.vertices.empty());
    CHECK(played.meshes.size() == s.meshes.size() && length(played.spawn.position - s.spawn.position) < 0.001f);
}

// A second area with a pond, and plants with a picture that is opaque on its lower half.
std::vector<fake::Entry> overgrownEntries() {
    const std::string at = "maps/game/toy/toy/";
    std::vector<fake::Entry> e = levelEntries();
    e[0].data = "mapProcFile005\ninterAreaPortals { 2 0 }\n";
    fake::Bytes image;
    image.be32(0).raw("\x07MIB", 4).be32(0).be32(64).be32(64).be32(1).be32(1).u8(0).be32(3).be32(5).be32(1);
    image.u8(0);
    image.be32(0).be32(0).be32(64).be32(64).be32(64 * 64 * 4);
    for (int i = 0; i < 64 * 64; ++i) image.u8(40).u8(200).u8(40).u8(i < 32 * 64 ? 0 : 255);
    e.push_back({"model", at + "_combo/_area1.bmodel", at + "_combo/_area1.bmodel", str(fake::squareModel("pond", 50, 1))});
    e.push_back({"material", "pond", "pond.decl", "{\nstageProgram waterSurfaceStill\nwaterFogNearColor { 0.1, 0.2, 0.3, 1 }\nenvMap leaf\n}"});
    e.push_back({"foliageModel", at + "toy.bfoliage", at + "toy.bfoliage", str(fake::foliageFile("bush", 10, 80, 0))});
    e.push_back({"foliage", "bush", "bush.decl", "{\nmaterial = \"leafy\";\n}"});
    e.push_back({"material", "leafy", "leafy.decl", "{\nstageProgram softParticleBlend\ntransSortMap leaf\n}"});
    e.push_back({"image", "leaf", bimagePath("leaf"), str(image)});
    return e;
}

// The darkness in a doorway: a constant colour that takes light away, less the nearer one comes.
TEST(constant_colours_and_fading_surfaces) {
    const std::string at = "maps/game/toy/toy/";
    std::vector<fake::Entry> e = levelEntries();
    e[0].data = "mapProcFile005\ninterAreaPortals { 4 0 }\n";
    e.push_back({"model", at + "_combo/_area3.bmodel", at + "_combo/_area3.bmodel", str(fake::squareModel("glass", 50, 1))});
    e.push_back({"material", "glass", "glass.decl", "{\nstageProgram basicFilter\ntransMap constantColor( .2, .4, .6, 0)\n}"});
    e.push_back({"renderProg", "basicfilter", "renderprogs/basicfilter.decl", "{\nstate {\nblend GL_DST_COLOR GL_ZERO\ndepthmask\n}\n}"});
    e.push_back({"model", at + "_combo/_area1.bmodel", at + "_combo/_area1.bmodel", str(fake::squareModel("shade", 50, 1))});
    e.push_back({"material", "shade", "shade.decl", "{\nstageProgram basicSoftInvertFilter\ntransMap constantColor( .6, .6, .6, 1)\nparticleFade 0.005\n}"});
    e.push_back({"renderProg", "basicsoftinvertfilter", "renderprogs/basicsoftinvertfilter.decl", "{\nstate {\nblend GL_ZERO GL_ONE_MINUS_SRC_COLOR\ndepthmask\n}\nhlsl_vp {\nresult.color.w *= $particleFade.x;\n}\n}"});
    // Light that fades towards its edges; what its material does not say comes from the parameters' own declarations.
    e.push_back({"model", at + "_combo/_area2.bmodel", at + "_combo/_area2.bmodel", str(fake::squareModel("shaft", 50, 1))});
    e.push_back({"material", "shaft", "shaft.decl", "{\nstageProgram softEdgeFadeAdd\ntransMap constantColor( .6, .6, .6, 1)\ncolor { 0.5, 1, 0, 0.25 }\n}"});
    e.push_back({"renderProg", "softedgefadeadd", "renderprogs/softedgefadeadd.decl", "{\ninherit softBase\nstate {\nblend GL_SRC_ALPHA GL_ONE\ndepthmask\n}\n}"});
    e.push_back({"renderProg", "softbase", "renderprogs/softbase.decl", "{\nhlsl_vp {\nresult.color.w *= $particleFade.x;\n}\nhlsl_fp {\nfloat s = ComputeSoftParticleScale( $viewDepthMap, tc, z, $alphaScale.y );\n}\n}"});
    Folder f("shade");
    write(f.path / "base/gameresources.resources", str(fake::archive(e)));
    Scene s;
    std::string error;
    CHECK(load(f, {}, s, error));
    size_t found = 0;
    for (const Material& m : s.materials) {
        if (m.name == "shaft") {
            ++found;
            CHECK(m.glow == 1 && m.edgeFade && m.softDepth > 0);
            CHECK_NEAR(m.nearFade, 0.009, 1e-6);
            CHECK_NEAR(linearToSrgb(m.baseColor.x), 0.5, 1e-3);
            CHECK_NEAR(m.baseColor.w, 0.25, 1e-6);
        }
        if (m.name == "glass") {
            ++found;
            CHECK(m.filter && m.alphaMode == AlphaMode::Blend && m.albedoTexture != kNone);
            const std::vector<uint8_t> px = decodeMip(s.textures[m.albedoTexture], 0);
            CHECK_NEAR(px[0], 51, 6);
            CHECK_NEAR(px[2], 153, 6);
            CHECK(px[3] == 255);
        }
        if (m.name != "shade") continue;
        ++found;
        CHECK(m.alphaMode == AlphaMode::Blend && m.unlit && m.albedoTexture != kNone);
        CHECK_NEAR(m.nearFade, 0.005, 1e-6);
        CHECK(!m.edgeFade && m.softDepth == 0);
        if (m.albedoTexture == kNone) continue;
        const std::vector<uint8_t> px = decodeMip(s.textures[m.albedoTexture], 0);
        CHECK(px[0] < 4);
        CHECK_NEAR(px[3], 153, 4);  // hides 60 % of what is behind, not all
    }
    CHECK(found == 3);
}

// What flies as a flat model has its sides, and a picture whose alpha says where there is something.
TEST(particles_on_flat_models_are_read) {
    std::vector<fake::Entry> e = levelEntries();
    const std::string stage = "count 1\nmaterial toy/chip\nsizeX constant 0.5\nsizeY constant 2\nangleY constant 90\n";
    e.push_back({"particle", "toy/burst", "toy/burst.prt", "{\n flat {\n" + stage + "staticMesh toy/flat.lwo\n }\n aside {\n" + stage + "staticMesh toy/aside.lwo\n }\n gone {\n" + stage + "staticMesh toy/gone.lwo\n }\n}\n"});
    e.push_back({"model", "toy/flat.lwo", "toy/flat.bmodel", str(fake::squareModel("any", 32, 0, -16))});
    e.push_back({"model", "toy/aside.lwo", "toy/aside.bmodel", str(fake::squareModel("any", 32, 0))});
    e.push_back({"material", "toy/chip", "chip.decl", "{\nstageProgram particleStaticMeshTwoSided\ntransMap constantColor( .6, .2, .2, .4)\n}"});
    e.push_back({"renderProg", "particlestaticmeshtwosided", "renderprogs/particlestaticmeshtwosided.decl", "{\nstate {\ncull none\n}\n}"});
    Folder f("plate");
    write(f.path / "base/gameresources.resources", str(fake::archive(e)));
    GameData game;
    std::string error;
    CHECK(game.open(f.path.string(), GameData::Mode::SinglePlayer, error));
    ParticleLibrary particles;
    particles.add(game, "toy/burst");
    LoadOptions options;
    particles.addTo(options);
    Scene s;
    CHECK(load(f, options, s, error));
    particles.bind(s);
    const auto def = particles.find("toy/burst");
    CHECK(def && def->stages.size() == 3);
    if (!def || def->stages.size() != 3) return;
    const ParticleStage& a = def->stages[0];
    CHECK(a.plate[0] == 16 && a.plate[1] == 16 && a.high.a == 2 && a.tilt[0].a == 90 && a.angled);
    CHECK(def->stages[1].plate[0] == 0 && def->stages[2].plate[0] == 0);
    CHECK(a.sceneMaterial != kNone && s.materials[a.sceneMaterial].alphaMode == AlphaMode::Blend && !a.additive);
}

// Pictures of blood are white where there is none, and what they lie on stays as bright as it is there.
TEST(blood_darkens_what_it_lies_on) {
    const std::string at = "maps/game/toy/toy/";
    std::vector<fake::Entry> e = levelEntries();
    e[0].data = "mapProcFile005\ninterAreaPortals { 4 0 }\n";
    e.push_back({"model", at + "_combo/_area3.bmodel", at + "_combo/_area3.bmodel", str(fake::squareModel("splash", 50, 1))});
    e.push_back({"material", "splash", "splash.decl", "{\nstageProgram bloodSplatDecal\ntransMap constantColor( .6, .2, .2, 0)\n}"});
    e.push_back({"renderProg", "bloodsplatdecal", "renderprogs/bloodsplatdecal.decl", "{\nstate {\ndepthmask\n}\n}"});
    Folder f("splash");
    write(f.path / "base/gameresources.resources", str(fake::archive(e)));
    Scene s;
    std::string error;
    CHECK(load(f, {}, s, error));
    size_t found = 0;
    for (const Material& m : s.materials) {
        if (m.name != "splash") continue;
        ++found;
        CHECK(m.filter && m.glow == 0 && m.alphaMode == AlphaMode::Blend && m.albedoTexture != kNone);
        if (m.albedoTexture == kNone) continue;
        const std::vector<uint8_t> px = decodeMip(s.textures[m.albedoTexture], 0);
        CHECK_NEAR(px[0], 153, 6);
        CHECK_NEAR(px[1], 51, 6);
        CHECK(px[3] == 255);
    }
    CHECK(found == 1);
}

// Glass: a tint, and how much of what is around it is added. Some have no tint at all.
TEST(glass_that_reflects) {
    const std::string at = "maps/game/toy/toy/";
    std::vector<fake::Entry> e = overgrownEntries();
    e[0].data = "mapProcFile005\ninterAreaPortals { 5 0 }\n";
    const auto pane = [&](const char* area, const char* name, const std::string& body) {
        const std::string model = at + "_combo/_area" + area + ".bmodel";
        e.push_back({"model", model, model, str(fake::squareModel(name, 50, 1))});
        e.push_back({"material", name, std::string(name) + ".decl", "{\nstageProgram environmentAdd\n" + body + "\n}"});
    };
    pane("2", "tinted", "blendProgram basicFilter\ntransMap leaf\nspareSpecularMap constantColor( 0.5, 0.25, 0, 1)\nenvScale { 2, 2, 2, 2 }");
    pane("3", "clear", "spareSpecularMap leaf");
    pane("4", "dull", "blendProgram basicFilter\ntransMap leaf");
    e.push_back({"renderProg", "environmentadd", "renderprogs/environmentadd.decl", "{\nstate {\nblend GL_ONE GL_ONE\ndepthmask\n}\n}"});
    e.push_back({"renderProg", "basicfilter", "renderprogs/basicfilter.decl", "{\nstate {\nblend GL_DST_COLOR GL_ZERO\ndepthmask\n}\n}"});
    Folder f("panes");
    write(f.path / "base/gameresources.resources", str(fake::archive(e)));
    Scene s;
    std::string error;
    CHECK(load(f, {}, s, error));
    size_t found = 0;
    for (const Material& m : s.materials) {
        if (m.name == "tinted") {
            ++found;
            CHECK(m.filter && m.alphaMode == AlphaMode::Blend && m.mirror.w == 0 && m.mirror.z == 0);
            CHECK_NEAR(m.mirror.x, 1, 1e-4);
            CHECK_NEAR(linearToSrgb(m.mirror.y), 0.5, 1e-3);
        }
        if (m.name == "clear") {
            ++found;
            CHECK(m.mirrors() && m.mirror.w == 1 && !m.filter && m.alphaMode == AlphaMode::Blend && m.albedoTexture != kNone);
            CHECK(m.baseColor.x == 0 && m.baseColor.y == 0 && m.baseColor.z == 0);
        }
        if (m.name == "dull") ++found, CHECK(m.filter && !m.mirrors());
    }
    CHECK(found == 3);
}

// A door is drawn as its leaf, not as the frame that its model may be; of anything else that field means nothing.
TEST(entities_end_at_their_own_brace) {
    // Where they end is found in a quick way, and word by word where there are comments in them.
    const auto read = [](const std::string& text, EntityFile& f, std::string& error) { return parseEntities("Version 3\n" + text, f, error); };
    const std::string odd = "entity {\n entityDef a {\n class = \"id}Thing\";\n edit = { path = a//b; name = \"\\\"}{\"; }\n}\n}\n";
    const std::string noted = "entity {\n entityDef b { // }\n class = /* } */ \"idB\";\n}\n}\n", plain = "entity { entityDef c { class = \"idC\"; } }";
    EntityFile f;
    std::string error;
    CHECK(read(odd + noted + plain, f, error) && f.entities.size() == 3);
    if (f.entities.size() == 3) CHECK(f.entities[0].className == "id}Thing" && f.entities[1].className == "idB" && f.entities[2].className == "idC");
    CHECK(!read(plain + "\nentity { entityDef d {", f, error) && error.find("missing '}' for entity at line 3") != std::string::npos);
    CHECK(!read(plain + "\nentity { entityDef d { class = \"idD", f, error) && error.find("line 3: unterminated string") != std::string::npos);
    CHECK(!read("entity c { }", f, error) && !read("entity", f, error));
}

TEST(door_has_the_model_of_its_leaf) {
    const auto thing = [](const char* type, const char* leaf) { return std::string("entity {\nentityDef a {\nclass = \"") + type + "\";\nedit = {\ndoor = \"" + leaf + "\";\nrenderModelInfo = {\nmodel = \"frame\";\n}\n}\n}\n}\n"; };
    EntityFile f;
    std::string error;
    CHECK(parseEntities("Version 3\n" + thing("idDoor_Parametric", "leaf") + thing("idDoor_Parametric", "") + thing("idDoor_Parametric", "NULL") + thing("idDynamicEntity", "leaf"), f, error));
    CHECK(f.entities.size() == 4);
    if (f.entities.size() == 4) CHECK(f.entities[0].renderModel == "leaf" && f.entities[1].renderModel == "frame" && f.entities[2].renderModel == "frame" && f.entities[3].renderModel == "frame");
}

// Blue while there is a shield, red without: the picture only says how bright.
TEST(lights_on_armour_tell_of_its_shield) {
    std::vector<fake::Entry> e = levelEntries();
    const auto picture = [&](const char* name, uint8_t r, uint8_t g, uint8_t b) {
        fake::Bytes i;
        i.be32(0).raw("\x07MIB", 4).be32(0).be32(16).be32(8).be32(1).be32(1).u8(0).be32(3).be32(5).be32(1).u8(0).be32(0).be32(0).be32(16).be32(8).be32(16 * 8 * 4);
        for (int k = 0; k < 16 * 8; ++k) i.u8(k % 16 < 8 ? 0 : r).u8(k % 16 < 8 ? 0 : g).u8(k % 16 < 8 ? 0 : b).u8(255);
        e.push_back({"image", name, bimagePath(name), str(i)});
    };
    picture("lamp", 200, 200, 200), picture("hot", 250, 60, 0), picture("cold", 0, 90, 240);
    e.push_back({"material", "suit", "suit.decl", "{\nstageProgram regimeSuitLights\ntransMap lamp\ntransMap1 hot\ntransMap2 cold\n}"});
    e.push_back({"material", "always", "always.decl", "{\nstageProgram regimeSuitLights\ntransMap lamp\ntransMap1 hot\ntransMap2 hot\n}"});
    e.push_back({"material", "torn", "torn.decl", "{\nstageProgram regimeSuitLights\ntransMap lamp\ntransMap1 hot\ntransMap2 nowhere\n}"});
    e.push_back({"renderProg", "regimesuitlights", "renderprogs/regimesuitlights.decl", "{\nstate {\nblend GL_ONE GL_ONE\ndepthmask\n}\n}"});
    Folder f("suit");
    write(f.path / "base/gameresources.resources", str(fake::archive(e)));
    GameData game;
    std::string error;
    CHECK(game.open(f.path.string(), GameData::Mode::SinglePlayer, error));
    CHECK(showsShield(game, "suit") && !showsShield(game, "always") && !showsShield(game, "crate") && !showsShield(game, "no such"));
    LoadOptions o;
    o.blockFormats = BlockFormats::None;
    LoadOptions::ExtraMesh x;
    x.mesh.name = "lights";
    for (int i = 0; i < 3; ++i) {
        Vertex v;
        v.position = {float(i == 1), float(i == 2), 0}, v.normal = {0, 0, 1}, v.tangent = {1, 0, 0, 1}, v.uv = {float(i == 1), float(i == 2)};
        x.mesh.vertices.push_back(v);
    }
    x.mesh.indices = {0, 1, 2};
    x.materials = {"suit", std::string("suit") + kShieldless, "always", "torn"};
    for (uint32_t i = 0; i < 4; ++i) {
        Submesh u;
        u.indexCount = 3, u.material = i;
        x.mesh.submeshes.push_back(u);
    }
    o.extraMeshes = {x};
    Scene s;
    CHECK(load(f, o, s, error));
    const uint32_t at = findMesh(s, "lights");
    CHECK(at != kNone && s.meshes[at].submeshes.size() == 4);
    if (at == kNone || s.meshes[at].submeshes.size() != 4) return;
    const auto lit = [&](size_t submesh) {
        const Material& m = s.materials[s.meshes[at].submeshes[submesh].material];
        CHECK(m.glow == 1 && m.unlit && m.alphaMode == AlphaMode::Blend);
        const std::vector<uint8_t> px = decodeMip(s.textures[m.albedoTexture], 0);
        CHECK(px.size() == 16 * 8 * 4 && px[0] == 0 && px[1] == 0 && px[2] == 0);
        const size_t p = 12 * 4;
        return px.size() > p + 2 ? std::array<int, 3>{px[p], px[p + 1], px[p + 2]} : std::array<int, 3>{};
    };
    CHECK((lit(0) == std::array<int, 3>{0, 90, 240}));
    CHECK((lit(1) == std::array<int, 3>{250, 60, 0}));
    CHECK((lit(2) == std::array<int, 3>{250, 60, 0}));
    CHECK((lit(3) == std::array<int, 3>{200, 200, 200}));  // as it is, without its colours
}

// The colour of an entity, and how strong it is, are for its light. What is solid keeps its own.
TEST(colour_and_strength_of_an_entity) {
    std::vector<fake::Entry> e = levelEntries();
    e.push_back({"model", "shaft.bmodel", "shaft.bmodel", str(fake::squareModel("shaft", 50, 1))});
    e.push_back({"material", "shaft", "shaft.decl", "{\nstageProgram softAdd\ntransMap constantColor( .6, .6, .6, 1)\n}"});
    e.push_back({"renderProg", "softadd", "renderprogs/softadd.decl", "{\nstate {\nblend GL_SRC_ALPHA GL_ONE\ndepthmask\n}\n}"});
    const auto thing = [](const char* name, const char* model) {
        return std::string("entity {\nentityDef ") + name + " {\nclass = \"idDynamicEntity\";\nedit = {\nrenderModelInfo = {\nmodel = \"" + model + "\";\ncolor = {\ng = 0;\na = 0.2;\n}\n}\n}\n}\n}\n";
    };
    e.push_back({"file", "maps/game/toy/toy.entities", "maps/game/toy/toy.entities", "Version 3\n" + thing("beam", "shaft") + thing("moves_beam", "shaft") + thing("box", "crate") + thing("moves_box", "crate")});
    Folder f("strength");
    write(f.path / "base/gameresources.resources", str(fake::archive(e)));
    LoadOptions options;
    options.movable = [](const std::string& name, const std::string&) { return name.compare(0, 5, "moves") == 0; };
    Scene s;
    std::string error;
    CHECK(load(f, options, s, error));
    CHECK(s.objects.size() == 2);
    int beams = 0, boxes = 0;
    const auto look = [&](uint32_t mesh) {
        for (const Submesh& u : s.meshes[mesh].submeshes) {
            const uint8_t* c = s.meshes[mesh].vertices[s.meshes[mesh].indices[u.firstIndex]].color;
            const std::string& name = s.materials[u.material].name;
            if (name == "shaft") CHECK(++beams && c[0] == 255 && c[1] == 0 && c[3] == 51);
            if (name == "_vmtr") CHECK(++boxes && c[1] * 2 > c[0] && c[3] == 255);  // lit, but not without its green
        }
    };
    for (const Instance& i : s.instances) look(i.mesh);
    for (const SceneObject& o : s.objects) CHECK(o.tint.y == 1 && o.tint.w == 1), look(o.mesh);
    CHECK(beams == 2 && boxes == 2);
}

TEST(lamps_have_a_glow_that_turns_with_the_viewer) {
    const std::string at = "maps/game/toy/toy/";
    std::vector<fake::Entry> e = levelEntries();
    e[0].data = "mapProcFile005\ninterAreaPortals { 3 0 }\n";
    e.push_back({"model", at + "_combo/_area1.bmodel", at + "_combo/_area1.bmodel", str(fake::glowModel("bulb", 10, 0, 32))});
    e.push_back({"model", at + "_combo/_area2.bmodel", at + "_combo/_area2.bmodel", str(fake::glowModel("beam", 20, 100, 23))});
    for (const char* name : {"bulb", "beam"}) {
        const std::string n = name, type = n == "bulb" ? "1" : "2";
        e.push_back({"material", n, n + ".decl", "{\nstageProgram sprite" + type + "\ntransMap constantColor( .6, .6, .6, 1)\nalphaScale 16\n}"});
        e.push_back({"renderProg", "sprite" + type, "renderprogs/sprite" + type + ".decl",
                     "{\nparms {\nstageSort sortTrans\nautoSpriteType " + type + "\n}\nstate {\nblend GL_SRC_ALPHA GL_ONE\ndepthmask\n}\nhlsl_fp {\nComputeSoftParticleScale( x );\n}\n}"});
    }
    Folder f("glow");
    write(f.path / "base/gameresources.resources", str(fake::archive(e)));
    Scene s;
    std::string error;
    CHECK(load(f, {}, s, error));
    CHECK(validate(s, &error));
    size_t found = 0;
    for (const Mesh& m : s.meshes)
        for (const Glow& g : m.glows) {
            const bool beam = s.materials[g.material].name == "beam";
            ++found;
            CHECK_NEAR(g.half, beam ? 23 : 32, 1e-3);
            CHECK_NEAR(length(g.to - g.from), beam ? 100 : 0, 1e-3);
            CHECK_NEAR(g.color.y, 1, 1e-3);  // the beam's bytes are no colour
            CHECK(g.uv[0].x == 0.25f && g.uv[1].x == 0.75f && g.uv[0].y == 1 && g.uv[2].y == 0.5f);
            CHECK(s.materials[g.material].softDepth > 0 && s.materials[g.material].glow == 1);
        }
    CHECK(found == 2);
}

TEST(level_has_plants_and_water) {
    Folder f("plants");
    write(f.path / "base/gameresources.resources", str(fake::archive(overgrownEntries())));
    Scene s;
    std::string error;
    CHECK(load(f, {}, s, error));
    CHECK(validate(s, &error));
    if (!error.empty()) std::printf("%s\n", error.c_str());
    const uint32_t plants = findMesh(s, "plants");
    CHECK(plants != kNone);
    if (plants == kNone) return;
    // Two pictures for the one that stands alone, one each for the other two.
    CHECK(s.meshes[plants].vertices.size() == 16 && s.meshes[plants].indices.size() == 24);
    const Material& m = s.materials[s.meshes[plants].submeshes[0].material];
    CHECK(m.alphaMode == AlphaMode::Mask && m.softEdge && m.twoSided && m.albedoTexture != kNone);
    CHECK_NEAR(screenColor(m.baseColor).x, 1, 1e-3);
    float top = 0;
    for (const Vertex& v : s.meshes[plants].vertices) top = std::max(top, v.position.z);
    CHECK(top > 29.9f && top < 46);  // of 60: above there is nothing to be seen on it
    // Each of them is gone before its square stops being drawn.
    const Submesh &close = s.meshes[plants].submeshes.front(), &all = s.meshes[plants].submeshes.back();
    float furthest = 0;
    for (const Vertex& v : s.meshes[plants].vertices) furthest = std::max(furthest, m.reaches * float(v.color[3]) / 255);
    CHECK(m.reaches > 0 && close.drawDistance > 0 && furthest <= all.drawDistance);
    size_t water = 0;
    for (const Material& w : s.materials)
        if (w.water > 0) {
            ++water;
            CHECK_NEAR(w.baseColor.y, double(srgbToLinear(0.3f)), 1e-5);
            CHECK(w.reflection.y > w.reflection.x && w.alphaMode == AlphaMode::Blend);
        }
    CHECK(water == 1);

    std::mt19937 random(9);
    const std::string good = str(fake::archive(overgrownEntries()));
    for (int i = 0; i < 100; ++i) {
        std::string a = good;
        for (int k = 0; k < 6; ++k) a[random() % a.size()] = char(random());
        write(f.path / "base/gameresources.resources", a);
        LevelRegistry registry;
        registerFormatProviders(registry);
        for (auto& l : registry.list(f.path.string()))
            if (LevelRegistry::load(l, f.path.string(), {}, s, error)) CHECK(validate(s, &error));
    }
}

TEST(level_respects_memory_budget_and_cancel) {
    Folder f("budget");
    Scene s;
    std::string error;
    LoadOptions o;
    o.memoryBudget = 1;  // still loads, with the smallest detail the loader accepts
    CHECK(load(f, o, s, error));
    o.progress = [](float, const char*) { return false; };
    CHECK(!load(f, o, s, error));
    CHECK(!error.empty());
}

TEST(level_without_page_files) {
    Folder f("nopages");
    fs::remove_all(f.path / "virtualtextures");
    Scene s;
    std::string error;
    CHECK(load(f, {}, s, error));
    CHECK(s.meshes.size() == 1);
    if (!s.materials.empty()) CHECK(s.materials[0].albedoTexture == kNone && s.materials[0].virtualTexture == kNone);
}

TEST(level_gives_the_gpu_what_it_can_sample) {
    Folder f("formats");
    for (BlockFormats formats : {BlockFormats::None, BlockFormats::BC, BlockFormats::ETC2}) {
        Scene s;
        std::string error;
        LoadOptions o;
        o.blockFormats = formats;
        CHECK(load(f, o, s, error));
        CHECK(!s.virtualTextures.empty());
        for (const auto& v : s.virtualTextures) CHECK(isSupported(v->info().format, formats));
        for (const Texture& t : s.textures) CHECK(isSupported(t.format, formats));
    }
}

TEST(level_adds_extra_meshes) {
    Folder f("extra");
    LoadOptions o;
    LoadOptions::ExtraMesh made, model, absent;
    made.mesh.name = "made";
    for (int i = 0; i < 3; ++i) {
        Vertex v;
        v.position = {float(i == 1), float(i == 2), 0}, v.normal = {0, 0, 1}, v.tangent = {1, 0, 0, 1};
        v.uv = {float(i == 1) * 3, float(i == 2)};  // repeats
        made.mesh.vertices.push_back(v);
        made.mesh.skin.push_back({});
    }
    made.mesh.indices = {0, 1, 2};
    Submesh u;
    u.indexCount = 3;
    made.mesh.submeshes.push_back(u);
    made.materials = {"crate"};
    model.mesh.name = "crate.bmodel", absent.mesh.name = "no such model";
    o.extraMeshes = {made, model, absent};
    Scene s;
    std::string error;
    CHECK(load(f, o, s, error));
    if (!error.empty()) std::printf("%s\n", error.c_str());
    const uint32_t a = findMesh(s, "made"), b = findMesh(s, "crate.bmodel");
    CHECK(a != kNone && b != kNone && findMesh(s, "no such model") == kNone);
    if (a == kNone || b == kNone) return;
    CHECK(s.meshes[a].skin.size() == s.meshes[a].vertices.size() && !s.meshes[a].vertices.empty());
    CHECK(s.instances.size() == 1);  // the level only
    Material m = s.materials[s.meshes[a].submeshes.at(0).material];
    CHECK(m.virtualTexture != kNone && m.grazing.w == 0);
    // What it is to look like from the side.
    std::vector<fake::Entry> e = levelEntries();
    std::string& text = e[4].data;
    text.insert(text.size() - 1, "viewGraze 0.5\ngrazingDiffuseColor { 0.1, 0.2, 0.3, 0 }\ngrazingSpecularColor { -1, 2, 0.5, 0 }\n");
    write(f.path / "base/gameresources.resources", str(fake::archive(e)));
    Scene edged;
    CHECK(load(f, o, edged, error) && findMesh(edged, "made") != kNone);
    if (const uint32_t i = findMesh(edged, "made"); i != kNone) m = edged.materials[edged.meshes[i].submeshes.at(0).material];
    CHECK(m.reflects && m.grazing.w == 0.5f && m.grazing.y == 0.2f && m.grazingShine.x == 0 && m.grazingShine.y == 2);
    // Broken ones are refused, not read out of bounds.
    o.extraMeshes = {made};
    o.extraMeshes[0].mesh.indices[1] = 1000;
    CHECK(!load(f, o, s, error) || findMesh(s, "made") == kNone);
    o.extraMeshes = {made};
    o.extraMeshes[0].materials.clear();
    (void)load(f, o, s, error);
}

// Made for menus, but on a surface of the level: it only adds light, as its vertex colours and its own alpha say.
TEST(a_picture_of_menus_on_a_wall_is_no_white_board) {
    Folder f("menupicture");
    write(f.path / "virtualtextures/_vmtr.pages", str(fake::pagesFile(true)));
    std::vector<fake::Entry> e = levelEntries();
    const std::string area = "maps/game/toy/toy/_combo/_area1.bmodel";
    e[0].data = "mapProcFile005\ninterAreaPortals { 2 0 }\n";
    e.push_back({"model", area, area, str(fake::squareModel("shaft", 50, 1))});
    e.push_back({"renderProg", "virtualguiblend", "renderprogs/virtualguiblend.decl", "{\nstate {\ndepthmask\ntwosided\n}\n}"});
    e.push_back({"material", "shaft", "shaft.decl", ""});
    const auto shows = [&](const std::string& mapping) {
        e.back().data = "{\nstageProgram virtualGuiBlend\nvirtualmapping { " + mapping + " }\nusevirtualmapping 1.0\npagetablemap _vmtrpagetable\n}";
        write(f.path / "base/gameresources.resources", str(fake::archive(e)));
        Scene s;
        std::string error;
        CHECK(load(f, {}, s, error));
        for (const Material& m : s.materials)
            if (m.name == "shaft") {
                CHECK(m.alphaMode == AlphaMode::Blend && m.glow == 1 && m.unlit && m.virtualTexture == kNone && m.albedoTexture != kNone);
                return int(s.textures.at(m.albedoTexture).width);
            } else CHECK(m.name.find("_vmtr") == m.name.npos);
        return 0;
    };
    CHECK(shows("0.1, 0.05, 0.5, 0.0") == 24);
    CHECK(shows("0.1, 0.05, 0.5, 0.5") == 0);  // no such page: rather nothing than a board
    // The picture itself, over the border of two pages, of which the left one is darker.
    VtFile pages;
    CHECK(pages.open((f.path / "virtualtextures/_vmtr.pages").string()));
    int w = 0, h = 0;
    std::vector<uint8_t> px;
    std::string error;
    const bool read = readVtPicture(pages, {0.1f, 0.05f, 0.45f, 0}, 512, w, h, px, &error);
    CHECK(read && w == 24 && h == 12 && px.size() == 24 * 12 * 4);
    if (!read) return;
    CHECK(px[4 * (5 * 24 + 11) + 1] < 48 && px[4 * (5 * 24 + 12) + 1] > 48 && px[3] == 64 && px.back() == 64);
    CHECK(!readVtPicture(pages, {0.1f, 0.05f, 0.45f, 0}, 20, w, h, px, &error) && !error.empty() && w == 24);
    CHECK(!readVtPicture(pages, {NAN, 0.05f, 0.45f, 0}, 512, w, h, px) && !readVtPicture(pages, {0.1f, 0.05f, 0.95f, 0}, 512, w, h, px) && !readVtPicture(pages, {0, 0, 0, 0}, 512, w, h, px));
}

TEST(level_survives_damage) {
    Folder f("damage");
    const std::string archive = str(fake::archive(levelEntries())), pages = str(fake::pagesFile());
    std::mt19937 random(1);
    LevelRegistry registry;
    registerFormatProviders(registry);
    for (int i = 0; i < 150; ++i) {
        std::string a = archive, p = pages;
        for (int k = 0; k < 4; ++k) {
            a[random() % a.size()] = char(random());
            p[random() % p.size()] = char(random());
        }
        if (i % 5 == 0) a.resize(random() % a.size());
        if (i % 7 == 0) p.resize(random() % p.size());
        write(f.path / "base/gameresources.resources", a);
        write(f.path / "virtualtextures/toy.pages", p);
        Scene s;
        std::string error;
        for (auto& l : registry.list(f.path.string())) {
            if (!LevelRegistry::load(l, f.path.string(), {}, s, error)) continue;
            SoftwarePages(s, 2).update({});  // reads the damaged pages
        }
    }
}

TEST(a_part_of_a_page_file_is_one_itself) {
    Folder f("extract");
    const std::string whole = (f.path / "virtualtextures/_vmtr.pages").string(), small = (f.path / "virtualtextures/_vmtr_small.pages").string();
    std::string error;
    CHECK(extractVtPages(whole, small, {{0, 0}, {1, 1}}, &error));  // there is no (1, 1)
    VtFile a, b;
    CHECK(a.open(whole) && b.open(small));
    CHECK(b.levels() == a.levels() && b.pagesWide() == a.pagesWide());
    std::vector<uint8_t> left(kVtPagePixels * 4), right(left.size());
    for (uint32_t level = 0; level < 2; ++level) {
        VtPageRef ra, rb;
        VtPage pa, pb;
        CHECK(a.find(level, 0, 0, ra) && b.find(level, 0, 0, rb) && a.read(ra, pa) && b.read(rb, pb));
        CHECK(decodeVtDiffuse(pa, left.data()) && decodeVtDiffuse(pb, right.data()) && left == right);
        CHECK(pb.level == level);
    }
    VtPageRef r;
    CHECK(a.find(0, 1, 0, r) && !b.find(0, 1, 0, r) && !b.find(0, 1, 1, r));
    CHECK(fs::file_size(small) < fs::file_size(whole));
    CHECK(!extractVtPages(whole, whole, {{0, 0}}, &error) && a.find(0, 1, 0, r));
    CHECK(!extractVtPages((f.path / "nothing").string(), small, {}, &error) && !error.empty());
    // The whole is read if it is there, else the extract.
    GameData game;
    CHECK(game.open(f.path.string(), GameData::Mode::SinglePlayer, error));
    CHECK(fs::equivalent(game.virtualTexturePath("_vmtr", ".pages"), whole));
    fs::remove(whole);
    CHECK(fs::exists(game.virtualTexturePath("_vmtr", ".pages")) && fs::equivalent(game.virtualTexturePath("_vmtr", ".pages"), small));
}

TEST(models_and_collision_reject_truncation) {
    const std::vector<uint8_t> model = fake::squareModel("m", 10, 1).b, floor = fake::floorCollision(64, 1).b;
    Model m;
    BcmModel c;
    std::string error;
    CHECK(parseBModel(model.data(), model.size(), m, &error));
    CHECK(m.surfaces.size() == 1 && m.surfaces[0].indices.size() == 6);
    CHECK(parseBcm(floor.data(), floor.size(), c, error));
    CHECK(c.chunks.size() == 1 && c.chunks[0].polygons.size() == 1);
    for (size_t n = 0; n < model.size(); ++n) {
        std::vector<uint8_t> cut(model.begin(), model.begin() + long(n));
        CHECK(!parseBModel(cut.data(), cut.size(), m));
    }
    for (size_t n = 0; n < floor.size(); ++n) {
        std::vector<uint8_t> cut(floor.begin(), floor.begin() + long(n));
        CHECK(!parseBcm(cut.data(), cut.size(), c, error));
    }
}

TEST(models_that_have_come_apart_are_read_piece_by_piece) {
    // Two pieces of a triangle each, of materials of their own.
    fake::Bytes m;
    m.be32(0x014c4d44).be32(0);
    for (int i = 0; i < 7; ++i) m.f32(1);
    m.string("genericvmtr").be32(2);
    for (int p = 0; p < 2; ++p) {
        for (int axis = 0; axis < 3; ++axis)
            for (int i = 0; i < 32; ++i) m.f32(i < 4 ? float(p + axis + i + 1) : 0);
        m.zeros(0x600 - 3 * 32 * 4);
    }
    m.be32(2);
    for (int p = 0; p < 2; ++p)
        for (int i = 0; i < 12; ++i) m.f32(i == 3 ? 10.f * float(p) : i % 5 == 0 ? 1.f : 0.f);
    m.be32(1).string("").be32(2).be32(6).be32(6);
    for (uint32_t i = 0; i < 6; ++i) m.f32(float(i)).f32(float(i % 3 == 1)).f32(float(i % 3 == 2)).f32(0.5f).f32(0.25f).raw("\x80\x80\xff\x00\xff\x80\x80\xff", 8).be32(i / 3 * 0x01010101u);
    for (uint32_t i = 0; i < 6; ++i) m.be16(i);
    m.be32(2).string("one").be32(0).be32(0).be32(2).string("two").be32(0).be32(3).be32(5);

    BrokenModel b;
    std::string error;
    CHECK(parseDModel(m.b.data(), m.b.size(), b, &error));
    CHECK(b.pieces.size() == 2 && b.pieces[1].corners.size() == 12 && b.pieces[1].placement[3] == 10);
    CHECK(b.model.surfaces.size() == 1 && b.model.surfaces[0].material == "genericvmtr" && b.model.surfaces[0].indices.size() == 6);
    const Model two = onePiece(b, 1);
    CHECK(two.surfaces.size() == 1 && two.surfaces[0].vertices.size() == 3 && two.surfaces[0].indices.size() == 3);
    CHECK(two.surfaces[0].vertices[0].position[0] == 3 && two.sources.size() == 1 && two.sources[0].material == "two" && two.sources[0].firstVertex == 0 && two.sources[0].lastVertex == 2);
    CHECK(onePiece(b, 2).surfaces.empty() && onePiece(BrokenModel(), 0).surfaces.empty());
    const Model all = allPieces(b);
    CHECK(all.surfaces.size() == 1 && all.surfaces[0].indices.size() == 6 && all.sources.size() == 2 && allPieces(BrokenModel()).surfaces.empty());
    CHECK(all.surfaces[0].vertices[1].position[0] == 1 && all.surfaces[0].vertices[3].position[0] == 13 && all.surfaces[0].boundsMax[0] == 15 && all.surfaces[0].vertices[3].normal[2] == 0xff);
    for (size_t n = 0; n < m.b.size(); ++n) {
        const std::vector<uint8_t> cut(m.b.begin(), m.b.begin() + long(n));
        CHECK(!parseDModel(cut.data(), cut.size(), b));
    }
    for (size_t n = 0; n < m.b.size(); n += 3) {
        std::vector<uint8_t> bent = m.b;
        bent[n] = 0xff;
        if (parseDModel(bent.data(), bent.size(), b))
            for (size_t p = 0; p <= b.pieces.size() + 1; ++p) p > b.pieces.size() ? allPieces(b) : onePiece(b, p);
    }
}

TEST(water_that_moves_has_a_surface_with_masks) {
    fake::Bytes m;
    m.be32(0x044c4d57).string("murk").f32(8).f32(0.98f).f32(90).f32(0.016f);
    for (int i = 0; i < 12; ++i) m.f32(0);
    m.be32(6).be32(12);
    // Three by two corners; the last column is dry, and so is the triangle that has only one such.
    for (uint32_t i = 0; i < 6; ++i)
        m.f32(float(i % 3) * 8).f32(float(i / 3) * 8).f32(5).f32(0).f32(0).raw("\x80\x80\xff\xff\xff\x80\x80\xff", 8).raw(i % 3 == 2 ? "\0\0\0\0" : "\x20\x40\0\xff", 4);
    for (uint16_t i : {0, 1, 3, 1, 4, 3, 1, 2, 4, 2, 5, 2}) m.u8(0).u8(uint8_t(i));
    WaterModel w;
    std::string error;
    CHECK(parseWModel(m.b.data(), m.b.size(), w, &error));
    CHECK(w.spacing == 8 && w.speed == 90 && w.model.surfaces.size() == 1);
    CHECK(w.model.surfaces[0].masks && w.model.surfaces[0].material == "murk" && w.model.surfaces[0].indices.size() == 9);
    CHECK(w.model.surfaces[0].boundsMax[0] == 16 && w.model.surfaces[0].vertices[0].color[1] == 0x40);
    for (size_t n = 0; n < m.b.size(); ++n) {
        const std::vector<uint8_t> cut(m.b.begin(), m.b.begin() + long(n));
        CHECK(!parseWModel(cut.data(), cut.size(), w));
        std::vector<uint8_t> bent = m.b;
        bent[n] = 0xff;
        parseWModel(bent.data(), bent.size(), w);
    }

    // Long file names are cut in two.
    Folder f("water");
    const std::string bytes(m.b.begin(), m.b.end());
    write(f.path / "base/gameresources.resources",
          str(fake::archive({{"file", "a", "generated/maps/x/pool_surface.wmodel", bytes}, {"file", "b", "generated/maps/x/a_pool_with_quite_a_long_name_/surface.wmodel", bytes}})));
    GameData game;
    CHECK(game.open(f.path.string(), GameData::Mode::SinglePlayer, error));
    CHECK(loadWaterModel(game, "maps/x/pool", w, error) && loadWaterModel(game, "maps/x/a_pool_with_quite_a_long_name", w, error));
    CHECK(!loadWaterModel(game, "maps/x/none", w, error) && !loadWaterModel(game, "", w, error));
}
