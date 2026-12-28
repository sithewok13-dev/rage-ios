// rage_preview: renders a level to PNG on the CPU. Run with --help.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "engine/core/camera.h"
#include "engine/render/effects.h"
#include "engine/render/screen.h"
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
  --effects           smoke, dust, blood and fire in front of the viewer; a pond in the test level
  --blasts            blood, each kind of blast and broken things, made up; in the test level
  --screen            blur, seeing double, blood and drops on the glass before the eye
  --air               hot air that bends what is behind, and what is far out of focus; in the test level
  --time SECONDS      for water (default 0)
  --budget MB         memory budget for the level, as the app passes it (default: none)
  --pool MB           memory for pages of virtual textures (default: what the level asks for)
  --feedback          let the picture decide which of those pages matter most, as the app does
  --formats F         bc | etc2 | none: compressed textures to assume the GPU can use (default bc)
)";

static int fail(const std::string& m) {
    std::fprintf(stderr, "rage_preview: %s\n", m.c_str());
    return 1;
}

// The most memory the process has had in RAM, in MB; 0 where that is unknown.
static double peakMemory() {
    double mb = 0;
#ifdef __linux__
    if (FILE* f = std::fopen("/proc/self/status", "r")) {
        char line[256];
        long kb;
        while (std::fgets(line, sizeof line, f))
            if (std::sscanf(line, "VmHWM: %ld", &kb) == 1) mb = double(kb) * 1024 / 1e6;
        std::fclose(f);
    }
#endif
    return mb;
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
    LoadOptions options;
    double pool = 0;
    bool feedback = false, effects = false, glass = false, blasts = false, air = false;
    Vec3 pos;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto flag = [&](const char* n) { return a == n; };
        if (flag("--help") || flag("-h")) return std::fputs(kHelp, stdout), 0;
        if (flag("--list")) { list = true; continue; }
        if (flag("--stats")) { stats = true; continue; }
        if (flag("--overview")) { overview = true; continue; }
        if (flag("--collision")) { collision = true; continue; }
        if (flag("--feedback")) { feedback = true; continue; }
        if (flag("--effects")) { effects = true; continue; }
        if (flag("--blasts")) { blasts = true; continue; }
        if (flag("--air")) { air = true; continue; }
        if (flag("--screen")) { glass = true; continue; }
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
        else if (flag("--budget")) options.memoryBudget = size_t(std::max(0.0, std::atof(v)) * 1e6);
        else if (flag("--time")) rp.time = float(std::atof(v));
        else if (flag("--pool")) pool = std::max(0.0, std::atof(v));
        else if (flag("--formats")) {
            const std::string f = v;
            if (f != "bc" && f != "etc2" && f != "none") return fail("--formats wants bc, etc2 or none");
            options.blockFormats = f == "bc" ? BlockFormats::BC : f == "etc2" ? BlockFormats::ETC2 : BlockFormats::None;
        }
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
    MovingPicture film, console;
    uint32_t hurt = kNone, bent = kNone;
    MadeUpBlasts burst;
    if (data.empty()) {
        if (list || !level.empty()) return fail("--list and --level need --data");
        scene = makeTestLevel();
        if (effects) hurt = showWounded(scene), showWater(scene, {9, 6, 0.06f}), film = showFilm(scene), console = showFilm(scene, "tiles", true);  // as the app with -RageEffects
        if (blasts) burst = showBlasts(scene);
        if (air) bent = showAir(scene);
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
        if (!LevelRegistry::load(*pick, data, options, scene, error)) return fail(error);
    }
    double loadMs = ms(t0);
    if (pool > 0) scene.virtualPoolBytes = size_t(pool * 1e6);
    if (stats) {
        SceneStats st = sceneStats(scene);
        Aabb b = worldBounds(scene);
        std::printf("%s: %zu meshes, %zu instances, %zu materials, %zu textures\n", scene.name.c_str(),
                    scene.meshes.size(), scene.instances.size(), scene.materials.size(), scene.textures.size());
        std::printf("%zu triangles drawn from %zu stored, %zu vertices, %zu draws, %zu collision triangles\n",
                    st.triangles, st.meshTriangles, st.vertices, st.draws, scene.collision.indices.size() / 3);
        std::printf("%.1f MB geometry, %.1f MB textures, loaded in %.0f ms\n", st.geometryBytes / 1e6,
                    st.textureBytes / 1e6, loadMs);
        std::printf("peak memory %.0f MB\n", peakMemory());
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
    std::unique_ptr<SoftwarePages> pages;
    if (!scene.virtualTextures.empty()) {
        pages = std::make_unique<SoftwarePages>(scene);
        const double listed = ms(t0);
        pages->update(streamingView(rp));
        if (feedback) {  // draw once to find out what is really seen
            renderSoftware(scene, rp, nullptr, pages.get());
            pages->addFeedback();
            pages->update(streamingView(rp));
        }
        const PageStreamer::Stats st = pages->streamer().stats();
        size_t bytes = 0;
        for (const PagePool& p : pages->streamer().pools()) bytes += p.bytes();
        if (stats)
            std::printf("%zu virtual textures, %zu pages in use, %zu wanted from here, %zu loaded into a pool of %zu (%.1f MB), "
                        "%zu failed, %.2f screen pixels per texel, %.1f MB of tables, listed in %.0f ms, read in %.0f ms\n",
                        scene.virtualTextures.size(), st.pagesInUse, st.wanted, st.loaded, st.capacity, double(bytes) / 1e6,
                        st.failed, double(st.sharpness), double(st.bookkeepingBytes) / 1e6, listed, ms(t0) - listed);
    }
    DynamicFrame frame;
    if (glass) showScreen(scene, frame.screen), rp.dynamic = &frame;
    if (blasts) showBlasts(frame, burst), rp.dynamic = &frame;
    if (bent != kNone) showAir(bent, rp.view, rp.eye, rp.fovY, frame.screen), rp.quality.focus = true, rp.dynamic = &frame;
    if (effects) {
        showEffects(frame, pos + Vec3{std::cos(yaw), std::sin(yaw), 0} * (4 * scene.unitsPerMeter) - Vec3{0, 0, tuning.eyeHeight}, scene.unitsPerMeter);
        showWounded(frame, hurt, {5.5f, 6.4f, 0});
        if (film.pixels) frame.pictures.push_back(film);
        if (console.pixels) frame.pictures.push_back(console);
        rp.dynamic = &frame;
    }
    t0 = now();
    Image img = renderSoftware(scene, rp, &rs, pages.get());
    if (stats) std::printf("rendered %zu of %zu draws in %zu calls with %zu triangles, in %.0f ms\n", rs.drawsVisible,
                           rs.drawsTotal, rs.drawCalls, rs.trianglesSubmitted, ms(t0));
    if (!writePng(out, img)) return fail("cannot write " + out);
    return 0;
}
