// rage_preview: renders a level to PNG on the CPU. Run with --help.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "engine/core/camera.h"
#include "engine/render/preview/software_renderer.h"
#include "engine/scene/level_provider.h"
#include "engine/scene/test_level.h"

using namespace rage;

static const char* kHelp = R"(rage_preview - render a level to PNG without a GPU

  --out FILE          write the image here (default preview.png)
  --data DIR          the game folder; without it the built-in test level is used
  --list              list the levels found in --data and exit
  --level ID          which level in --data to load (default: the first)
  --size WxH          default 1280x720
  --supersample N     N x N samples per pixel (default 2)
  --pos X,Y,Z         eye position (default: the spawn point's eye)
  --yaw DEG --pitch DEG   0 looks along +X; positive yaw turns left, positive pitch up
  --fov DEG           vertical field of view (default 65)
  --overview          look down on the whole level
  --mode M            shaded | albedo | normals | uv | triangles
  --collision         draw the collision mesh instead of the visible one
  --no-cull           draw back faces too (finds wrong winding)
  --stats             print scene statistics
)";

static int fail(const std::string& m) {
    std::fprintf(stderr, "rage_preview: %s\n", m.c_str());
    return 1;
}

static void showCollision(Scene& s) {
    Mesh m;
    m.name = "collision";
    const CollisionMesh& c = s.collision;
    for (size_t i = 0; i + 2 < c.indices.size(); i += 3) {
        Vec3 p[3];
        for (int k = 0; k < 3; ++k) p[k] = c.vertices[c.indices[i + k]];
        Vec3 n = normalize(cross(p[1] - p[0], p[2] - p[0]), {0, 0, 1});
        for (Vec3 q : p) {
            Vertex v;
            v.position = q, v.normal = n;
            m.indices.push_back(uint32_t(m.vertices.size()));
            m.vertices.push_back(v);
        }
    }
    Material mat;
    mat.twoSided = true;
    m.submeshes.push_back({0, uint32_t(m.indices.size()), 0, {}});
    s.meshes.assign(1, std::move(m));
    s.materials.assign(1, mat);
    s.instances.assign(1, Instance{});
    finalize(s);
}

int main(int argc, char** argv) {
    std::string out = "preview.png", data, level, mode = "shaded";
    RenderParams rp;
    rp.supersample = 2;
    bool list = false, stats = false, overview = false, collision = false, havePos = false;
    float yaw = NAN, pitch = NAN;
    Vec3 pos;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto flag = [&](const char* n) { return a == n; };
        if (flag("--help") || flag("-h")) return std::fputs(kHelp, stdout), 0;
        if (flag("--list")) { list = true; continue; }
        if (flag("--stats")) { stats = true; continue; }
        if (flag("--overview")) { overview = true; continue; }
        if (flag("--collision")) { collision = true; continue; }
        if (flag("--no-cull")) { rp.cullBackFaces = false; continue; }
        if (i + 1 >= argc) return fail("unknown option or missing value: " + a + " (try --help)");
        const char* v = argv[++i];
        if (flag("--out")) out = v;
        else if (flag("--data")) data = v;
        else if (flag("--level")) level = v;
        else if (flag("--mode")) mode = v;
        else if (flag("--yaw")) yaw = radians(float(std::atof(v)));
        else if (flag("--pitch")) pitch = radians(float(std::atof(v)));
        else if (flag("--fov")) rp.fovY = radians(clampf(float(std::atof(v)), 5, 170));
        else if (flag("--supersample")) rp.supersample = uint32_t(clampf(float(std::atof(v)), 1, 8));
        else if (flag("--size")) {
            if (std::sscanf(v, "%ux%u", &rp.width, &rp.height) != 2 || !rp.width || !rp.height ||
                rp.width > 8192 || rp.height > 8192)
                return fail("--size wants WxH, each 1..8192");
        } else if (flag("--pos")) {
            if (std::sscanf(v, "%f,%f,%f", &pos.x, &pos.y, &pos.z) != 3) return fail("--pos wants X,Y,Z");
            havePos = true;
        } else return fail("unknown option " + a + " (try --help)");
    }
    const char* names[] = {"shaded", "albedo", "normals", "uv", "triangles"};
    int m = 0;
    while (m < 5 && mode != names[m]) ++m;
    if (m == 5) return fail("unknown --mode " + mode);
    rp.mode = ViewMode(m);

    auto now = [] { return std::chrono::steady_clock::now(); };
    auto ms = [&](auto t) { return std::chrono::duration<double, std::milli>(now() - t).count(); };
    auto t0 = now();
    Scene scene;
    std::string error;
    if (data.empty()) {
        if (list || !level.empty()) return fail("--list and --level need --data");
        scene = makeTestLevel();
        if (!validate(scene, &error)) return fail("test level is invalid: " + error);
    } else {
        LevelRegistry registry;
        if (!registry.hasReaders()) return fail("this build has no level readers (engine/formats is absent)");
        std::string note;
        auto levels = registry.list(data, &note);
        if (!note.empty()) std::fprintf(stderr, "%s\n", note.c_str());
        if (list) {
            for (auto& e : levels) std::printf("%s\t%s\n", e.info.id.c_str(), e.info.title.c_str());
            return 0;
        }
        if (levels.empty()) return fail("no levels found in " + data);
        const LevelRegistry::Entry* pick = level.empty() ? &levels[0] : nullptr;
        for (auto& e : levels)
            if (e.info.id == level) pick = &e;
        if (!pick) return fail("no level called " + level + " (see --list)");
        if (!LevelRegistry::load(*pick, data, {}, scene, error)) return fail(error);
    }
    double loadMs = ms(t0);
    if (stats) {
        SceneStats st = sceneStats(scene);
        Aabb b = worldBounds(scene);
        std::printf("%s: %zu meshes, %zu instances, %zu materials, %zu textures\n", scene.name.c_str(),
                    scene.meshes.size(), scene.instances.size(), scene.materials.size(), scene.textures.size());
        std::printf("%zu triangles drawn from %zu stored, %zu vertices, %zu draws, %zu collision triangles\n",
                    st.triangles, st.meshTriangles, st.vertices, st.draws, scene.collision.indices.size() / 3);
        std::printf("%.1f MB geometry, %.1f MB textures, loaded in %.0f ms\n", st.geometryBytes / 1e6,
                    st.textureBytes / 1e6, loadMs);
        std::printf("bounds (%g %g %g) to (%g %g %g), %g units per metre\n", b.min.x, b.min.y, b.min.z,
                    b.max.x, b.max.y, b.max.z, scene.unitsPerMeter);
    }

    if (collision) {
        if (scene.collision.indices.empty()) return fail("the level has no collision mesh");
        showCollision(scene);
    }
    CameraTuning tuning = CameraTuning::forUnits(scene.unitsPerMeter);
    rp.nearPlane = tuning.nearPlane;
    Aabb b = worldBounds(scene);
    if (overview && b.valid()) {
        if (std::isnan(yaw)) yaw = radians(60);
        if (std::isnan(pitch)) pitch = radians(-55);
        float r = length(b.extent());
        if (!havePos) pos = b.center() - forwardFromAngles(yaw, pitch) * (r / std::sin(rp.fovY * 0.5f));
        rp.nearPlane = std::max(rp.nearPlane, r * 0.001f);
    } else if (!havePos) {
        pos = scene.spawn.position + Vec3{0, 0, tuning.eyeHeight};
    }
    if (std::isnan(yaw)) yaw = scene.spawn.yaw;
    if (std::isnan(pitch)) pitch = scene.spawn.pitch;
    rp.eye = pos;
    rp.view = viewFromAngles(pos, yaw, pitch);
    t0 = now();
    RenderStats rs;
    Image img = renderSoftware(scene, rp, &rs);
    if (stats) std::printf("rendered %zu of %zu draws, %zu triangles in %.0f ms\n", rs.drawsVisible, rs.drawsTotal, rs.trianglesDrawn, ms(t0));
    if (!writePng(out, img)) return fail("cannot write " + out);
    return 0;
}
