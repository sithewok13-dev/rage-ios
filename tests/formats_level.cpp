// Loads a made-up level through the same path as the app, and damages it.
#include <cstdio>
#include <filesystem>
#include <random>

#include "engine/formats/bcm.h"
#include "engine/formats/bmodel.h"
#include "engine/formats/rage_level.h"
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
            return int(std::lround(linearToSrgb(pages.sample(mat, uv, {texel, 0}, {0, texel}).y) * 255));
        }
    return -1;
}

}  // namespace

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
    // Stored 32 and 64 are shown doubled. The missing page falls back to the coarser level.
    CHECK_NEAR(floorBrightness(s, pages, 20, 80), 64, 6);
    CHECK_NEAR(floorBrightness(s, pages, 80, 80), 128, 6);
    CHECK_NEAR(floorBrightness(s, pages, 20, 20), 128, 6);
    CHECK_NEAR(floorBrightness(s, pages, 80, 20), 128, 6);
    CHECK(s.collision.indices.size() == 6);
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
    CHECK(m.virtualTexture != kNone);
    // Broken ones are refused, not read out of bounds.
    o.extraMeshes = {made};
    o.extraMeshes[0].mesh.indices[1] = 1000;
    CHECK(!load(f, o, s, error) || findMesh(s, "made") == kNone);
    o.extraMeshes = {made};
    o.extraMeshes[0].materials.clear();
    (void)load(f, o, s, error);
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
