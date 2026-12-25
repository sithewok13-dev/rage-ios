// Drives through a level without a screen, to check the driving and to take pictures.
//
//   rage_drive GAMEDIR [options] X,Y,Z X,Y,Z...
//
// The vehicle stands at the first place and a driver who only has a touch stick takes it along the roads to the
// others. Every step is checked: nothing falls through the ground and the camera sees the vehicle.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>

#include "engine/formats/level.h"
#include "engine/formats/resources.h"
#include "engine/game/vehicle/chase_camera.h"
#include "engine/game/vehicle/roads.h"
#include "engine/game/vehicle/vehicle_model.h"
#include "engine/game/vehicle/vehicle_sound.h"
#include "engine/render/preview/software_renderer.h"

using namespace rage;
using namespace rage::game;

namespace {

const char* kUsage =
    "usage: rage_drive GAMEDIR [options] X,Y,Z X,Y,Z...\n"
    "  --map MAP        default game/wasteland1/wasteland1\n"
    "  --vehicle DEF    entityDef, default vehicle/class1/jetter\n"
    "  --yaw DEG        which way it stands at the first place\n"
    "  --thumb LEVEL    how clumsy the driver is: 0 steady, 1 like a person in a hurry (default 0.5)\n"
    "  --boost          uses the boost on straight roads\n"
    "  --wild SECONDS   afterwards any stick at all, from places all over the roads\n"
    "  --seed N\n"
    "  --csv FILE       the way it went, one line for every tenth of a second\n"
    "  --out DIR        where pictures go\n"
    "  --shots T,T,...  pictures at these seconds\n"
    "  --film SECONDS   a picture every so often\n"
    "  --side DEG,DIST  pictures from there instead: 90 is its left, 180 its front\n"
    "  --size WxH       of pictures (default 960x540)\n"
    "  --wav FILE       what it sounds like\n";

double milliseconds(std::chrono::steady_clock::time_point since) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count(); }

bool readCollision(const GameData& game, const std::string& map, BcmModel& model, std::string& error) {
    std::vector<uint8_t> bytes, stream;
    if (!game.readFile(worldCollisionPath(map), bytes, error) || !parseBcm(bytes.data(), bytes.size(), model, error)) return false;
    if (!model.external) return true;
    if (!game.readFile(worldCollisionStreamPath(map), stream, error)) return false;
    model.chunks.resize(model.chunkInfo.size());
    for (size_t i = 0; i < model.chunks.size(); ++i) {
        const BcmChunkInfo& c = model.chunkInfo[i];
        if (c.offset > stream.size() || c.size > stream.size() - c.offset || !parseBcmChunk(stream.data() + c.offset, c.size, true, model.chunks[i], error)) return false;
    }
    return true;
}

// Someone with a thumb on the stick: looks ahead along the road, reacts late and not very precisely.
class Thumb {
public:
    Thumb(float clumsy, uint32_t seed) : clumsy_(clumsy), random_(seed) {}

    // False once there.
    bool drive(const Vehicle& v, const std::vector<RoadPoint>& way, bool boost, DriveInput& in) {
        const Vec3 p = v.position();
        // The nearest point of the way, not far from the last one.
        float best = FLT_MAX;
        size_t at = at_;
        for (size_t i = at_ > 3 ? at_ - 3 : 0; i < std::min(way.size(), at_ + 12); ++i)
            if (const float d = length(way[i].position - p); d < best) best = d, at = i;
        at_ = at;
        off = best;
        const Vec3 end = way.back().position - p;
        if (length(Vec3{end.x, end.y, 0}) < 130) return false;
        due_ -= Vehicle::kStep;
        if (due_ <= 0) {
            due_ = 0.05f + 0.2f * clumsy_;
            const float ahead = 170 + 0.55f * std::fabs(v.speed());
            size_t k = at_;
            float left = ahead;
            while (k + 1 < way.size() && left > 0) left -= length(way[k + 1].position - way[k].position), ++k;
            const auto bearing = [&](Vec3 q) { return std::remainder(std::atan2(q.y - p.y, q.x - p.x) - v.yaw(), 2 * kPi); };
            const float turn = bearing(way[k].position);
            // How sharp is the road further on?
            size_t far = k;
            for (left = ahead * 0.9f; far + 1 < way.size() && left > 0; ++far) left -= length(way[far + 1].position - way[far].position);
            const Vec3 a = way[k].position - way[at_].position, b = way[far].position - way[k].position;
            const float bend = lengthSq(a) > 1 && lengthSq(b) > 1 ? std::fabs(std::remainder(std::atan2(b.y, b.x) - std::atan2(a.y, a.x), 2 * kPi)) : 0;
            std::uniform_real_distribution<float> miss(-1, 1);
            const float side = clampf(-turn * 1.9f, -1, 1) + miss(random_) * 0.16f * clumsy_;
            const float narrow = clampf(way[std::min(k, way.size() - 1)].width / 250, 0.55f, 1);
            float wish = (1 - 0.45f * clampf(bend - 0.25f, 0, 1) - 0.35f * clampf(std::fabs(turn) - 0.3f, 0, 1)) * narrow;
            if (length(end) < 700) wish = std::min(wish, 0.45f);
            const float share = v.speed() / v.spec().maxSpeed;
            stick_.x = clampf(side, -1, 1);
            stick_.y = share > wish + 0.25f ? -0.7f : share > wish + 0.05f ? 0.0f : clampf(0.5f + (wish - share) * 2, 0, 1);
            if (std::fabs(turn) > 2.2f && v.speed() < 200) stick_ = {turn > 0 ? 0.9f : -0.9f, -0.7f};  // back out
            boost_ = boost && std::fabs(turn) < 0.12f && bend < 0.2f && v.boostLeft() > (boost_ ? 0.02f : 0.6f) && length(end) > 2500;
        }
        in = driveFromStick(stick_);
        in.engine = true, in.boost = boost_;
        return true;
    }
    void restart() { at_ = 0; }
    float off = 0;

private:
    float clumsy_, due_ = 0;
    std::minstd_rand random_;
    size_t at_ = 0;
    Vec2 stick_;
    bool boost_ = false;
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return std::fputs(kUsage, stderr), 2;
    std::string gameDir = argv[1], map = "game/wasteland1/wasteland1", def = "vehicle/class1/jetter", csv, out = ".", wav;
    std::vector<double> shots;
    std::vector<Vec3> places;
    float yaw = 0, thumb = 0.5f, film = 0, side = 0, distance = 0, wild = 0;
    uint32_t seed = 1, width = 960, height = 540;
    bool boost = false;
    for (int i = 2; i < argc; ++i) {
        const std::string o = argv[i];
        auto next = [&] { return i + 1 < argc ? argv[++i] : ""; };
        if (o == "--map") map = next();
        else if (o == "--vehicle") def = next();
        else if (o == "--yaw") yaw = radians(float(std::atof(next())));
        else if (o == "--thumb") thumb = float(std::atof(next()));
        else if (o == "--wild") wild = float(std::atof(next()));
        else if (o == "--boost") boost = true;
        else if (o == "--seed") seed = uint32_t(std::atoi(next()));
        else if (o == "--csv") csv = next();
        else if (o == "--out") out = next();
        else if (o == "--wav") wav = next();
        else if (o == "--side") {
            if (std::sscanf(next(), "%f,%f", &side, &distance) != 2) return std::fputs(kUsage, stderr), 2;
        } else if (o == "--film") film = float(std::atof(next()));
        else if (o == "--shots") {
            for (char* p = argv[std::min(i + 1, argc - 1)]; p && *p; p = std::strchr(p, ',') ? std::strchr(p, ',') + 1 : nullptr) shots.push_back(std::atof(p));
            ++i;
        } else if (o == "--size") {
            if (std::sscanf(next(), "%ux%u", &width, &height) != 2 || width < 16 || height < 16 || width > 4096 || height > 4096) return std::fputs(kUsage, stderr), 2;
        } else {
            Vec3 p;
            if (std::sscanf(o.c_str(), "%f,%f,%f", &p.x, &p.y, &p.z) != 3) return std::fputs(kUsage, stderr), 2;
            places.push_back(p);
        }
    }
    if (places.empty() || (places.size() < 2 && wild <= 0)) return std::fputs(kUsage, stderr), 2;
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    auto stop = [](const std::string& e) { return std::fprintf(stderr, "%s\n", e.c_str()), 1; };

    std::string error;
    GameData game;
    if (!game.open(gameDir, GameData::Mode::SinglePlayer, error)) return stop(error);
    auto t0 = std::chrono::steady_clock::now();
    BcmModel world;
    if (!readCollision(game, map, world, error)) return stop(error);
    const double collisionMs = milliseconds(t0);
    t0 = std::chrono::steady_clock::now();
    DeclLibrary decls = DeclLibrary::fromGame(game);
    VehicleSpec spec;
    VehicleModel model;
    if (!readVehicleSpec(decls, declReader(game), def, spec, error) || !model.load(game, spec, error)) return stop(error);
    const double vehicleMs = milliseconds(t0);
    t0 = std::chrono::steady_clock::now();
    std::vector<uint8_t> bytes;
    RoadNetwork roads;
    if (!game.readFile(entitiesPath(map), bytes, error) || !roads.load({reinterpret_cast<const char*>(bytes.data()), bytes.size()}, error)) return stop(error);
    std::printf("loaded: collision %.0f ms, vehicle %.0f ms, %zu roads %.0f ms\n", collisionMs, vehicleMs, roads.roads().size(), milliseconds(t0));
    std::printf("%s: top speed %.0f, brake %.0f, box %.0f %.0f %.0f .. %.0f %.0f %.0f, boost level %d\n", spec.decl.c_str(), double(spec.maxSpeed), double(spec.brake), double(spec.box.min.x),
                double(spec.box.min.y), double(spec.box.min.z), double(spec.box.max.x), double(spec.box.max.y), double(spec.box.max.z), spec.boostLevel);
    for (const WheelSpec& w : spec.wheels)
        std::printf("  wheel %s at %.1f %.1f %.1f radius %.1f travel -%.0f..%.0f grip %.2f to %.2f\n", w.joint.c_str(), double(w.hub.x), double(w.hub.y), double(w.hub.z), double(w.radius),
                    double(w.down), double(w.up), double(w.lateral(0)), double(w.lateral(12)));

    // ---- The level to look at.
    Scene scene;
    std::unique_ptr<SoftwarePages> pages;
    uint32_t glow = kNone;
    const bool pictures = film > 0 || !shots.empty();
    if (pictures) {
        t0 = std::chrono::steady_clock::now();
        LevelRegistry registry;
        LoadOptions options;
        model.addTo(options);
        bool found = false;
        for (const LevelRegistry::Entry& e : registry.list(gameDir))
            if (e.info.id == "sp:" + map) found = LevelRegistry::load(e, gameDir, options, scene, error);
        if (!found) return stop(error.empty() ? "no such level: " + map : error);
        // A soft disc for dust.
        constexpr uint32_t kSize = 32;
        std::vector<uint8_t> pixels(kSize * kSize * 4, 255);
        for (uint32_t y = 0; y < kSize; ++y)
            for (uint32_t x = 0; x < kSize; ++x) {
                const float u = (float(x) + 0.5f) / kSize * 2 - 1, w = (float(y) + 0.5f) / kSize * 2 - 1, a = clampf(1 - std::sqrt(u * u + w * w), 0, 1);
                pixels[(y * kSize + x) * 4 + 3] = uint8_t(a * a * (3 - 2 * a) * 255);
            }
        Material m;
        m.name = "glow", m.albedoTexture = uint32_t(scene.textures.size()), m.alphaMode = AlphaMode::Blend, m.twoSided = m.unlit = true;
        scene.textures.push_back(makeTextureRGBA8("glow", kSize, kSize, std::move(pixels)));
        scene.materials.push_back(m);
        Mesh square;
        square.name = "glow";
        const Vec3 corners[4] = {{0, -0.5f, -0.5f}, {0, 0.5f, -0.5f}, {0, 0.5f, 0.5f}, {0, -0.5f, 0.5f}};
        for (const Vec3& c : corners) {
            Vertex v;
            v.position = c, v.normal = {1, 0, 0}, v.uv = {c.y + 0.5f, 0.5f - c.z}, v.tangent = {0, 1, 0, 1};
            square.vertices.push_back(v);
        }
        square.indices = {0, 1, 2, 0, 2, 3};
        Submesh s;
        s.indexCount = 6, s.material = uint32_t(scene.materials.size() - 1);
        square.submeshes.push_back(s);
        glow = uint32_t(scene.meshes.size());
        scene.meshes.push_back(std::move(square));
        finalize(scene);
        if (!validate(scene, &error)) return stop(error);
        model.bind(scene);
        pages = std::make_unique<SoftwarePages>(scene, 2);
        std::printf("level loaded in %.1f s\n", milliseconds(t0) / 1000);
    }

    // ---- The drive.
    VehicleGround ground(world);
    Vehicle v(spec, ground);
    if (!v.place(places[0], yaw)) std::printf("FAILED there is no ground at the first place\n");
    ChaseCamera camera;
    camera.reset(v);
    VehicleTrail trail;
    DynamicFrame frame;
    std::unique_ptr<SoundLibrary> library;
    std::unique_ptr<Mixer> mixer;
    std::unique_ptr<SoundSystem> sounds;
    std::unique_ptr<VehicleSound> sound;
    std::vector<float> samples;
    if (!wav.empty()) {
        library = std::make_unique<SoundLibrary>(makeGameSoundSource(game));
        mixer = std::make_unique<Mixer>(48000);
        sounds = std::make_unique<SoundSystem>(*library, *mixer);
        sound = std::make_unique<VehicleSound>(*sounds, spec, 1);
        library->waitForLoads();
    }
    std::ofstream table;
    if (!csv.empty()) table.open(csv), table << "t,leg,x,y,z,speed,upz,grounded,off,eyex,eyey,eyez,travel,ground\n";

    auto shot = [&](const std::string& name, float alpha) {
        CameraView view = camera.view(alpha);
        if (distance > 0) {
            view.yaw = v.yaw() - radians(side), view.pitch = -0.2f, view.fovY = radians(50);
            view.eye = v.middle() + Vec3{0, 0, 15} - forwardFromAngles(view.yaw, view.pitch) * distance;
        }
        frame.clear();
        model.draw(v, alpha, true, frame);
        trail.draw(model, v, alpha, view.eye, glow, frame);
        RenderParams p;
        p.width = width, p.height = height, p.threads = 2;
        p.eye = view.eye, p.view = viewFromAngles(view.eye, view.yaw, view.pitch), p.fovY = view.fovY;
        p.nearPlane = 0.05f * scene.unitsPerMeter;
        p.dynamic = &frame;
        DynamicDraws draws;
        draws.build(scene);
        draws.cull(frame, perspectiveReversedInfinite(p.fovY, float(width) / float(height), p.nearPlane) * p.view, p.eye);
        const std::vector<PagePlan::Dynamic> moving = streamedMeshes(frame, draws, p.eye);
        for (int i = 0; i < 4; ++i) pages->update(streamingView(p), moving);
        const std::string path = out + "/" + name + ".png";
        if (!writePng(path, renderSoftware(scene, p, nullptr, pages.get()))) std::printf("could not write %s\n", path.c_str());
    };

    Thumb driver(thumb, seed);
    double t = 0, spent = 0, worst = 0, cameraMs = 0, nextFilm = 0;
    size_t steps = 0, below = 0, pit = 0, blind = 0, inside = 0, near = 0, offRoad = 0, nextShot = 0, hidden = 0;
    int failures = 0, filmed = 0, crashes = 0;
    float top = 0, hardest = 0, biggestLean = 1, furthest = 0;
    std::sort(shots.begin(), shots.end());
    if (sound) sound->enter(v);
    float off = 0, driven = 0;
    Vec3 last;
    auto advance = [&](const DriveInput& in, size_t leg) {
        t0 = std::chrono::steady_clock::now();
        v.step(in);
        const double ms = milliseconds(t0);
        spent += ms, worst = std::max(worst, ms);
        const std::vector<VehicleEvent> events = v.takeEvents();
        t0 = std::chrono::steady_clock::now();
        camera.step(v);
        cameraMs += milliseconds(t0);
        trail.step(v);
        ++steps, t += double(Vehicle::kStep);
        for (const VehicleEvent& e : events) {
            if (e.type == VehicleEvent::Type::Recovered) std::printf("%7.1f  put back on its wheels at %.0f %.0f %.0f\n", t, double(e.at.x), double(e.at.y), double(e.at.z)), camera.reset(v);
            if (e.type == VehicleEvent::Type::Crashed) ++crashes, hardest = std::max(hardest, e.strength);
        }
        if (sound) {
            const CameraView view = camera.view();
            sounds->setListener(view.eye, view.yaw, view.pitch);
            sound->update(v, events, Vehicle::kStep);
            sounds->update(Vehicle::kStep);
            float l[800], r[800];
            mixer->render(l, r, 800);
            for (int k = 0; k < 800; ++k) samples.push_back(l[k]), samples.push_back(r[k]);
        }
        const Vec3 p = v.position();
        driven += length(p - last), last = p;
        top = std::max(top, v.speed()), biggestLean = std::min(biggestLean, v.up().z), furthest = std::max(furthest, off);
        // ---- What must never happen: no ground below its middle, or above it the inside of ground.
        TraceHit hit;
        const bool floor = ground.trace(v.middle(), v.middle() - Vec3{0, 0, 1500}, hit);
        const float drop = floor ? p.z - hit.position.z : 1500;
        if (!floor) ++pit;
        if (ground.trace(v.middle(), v.middle() + Vec3{0, 0, 300}, hit) && hit.normal.z > 0.3f) ++below;
        const CameraView view = camera.view();
        if (ground.trace(v.middle(), view.eye, hit, kContentsSolid)) ++hidden;
        std::vector<SphereContact> around;
        ground.contacts(view.eye, 5, around, kContentsSolid);
        float deep = 0;
        for (const SphereContact& c : around) deep = std::max(deep, c.depth);
        if (deep > 4.9f) ++inside;
        else if (deep > 0.5f) ++near;
        if (!ground.trace(view.eye, view.eye - Vec3{0, 0, 6000}, hit, kVehicleContents)) ++blind;
        if (off > 700) ++offRoad;
        if (table && steps % 6 == 0) {
            float travel = -99;
            for (const Vehicle::Wheel& w : v.wheels()) travel = std::max(travel, w.travel);
            table << t << ',' << leg << ',' << p.x << ',' << p.y << ',' << p.z << ',' << v.speed() << ',' << v.up().z << ',' << v.groundedWheels() << ',' << off << ',' << view.eye.x << ','
                  << view.eye.y << ',' << view.eye.z << ',' << travel << ',' << drop << '\n';
        }
        if (pictures) {
            while (nextShot < shots.size() && t >= shots[nextShot]) {
                char name[32];
                std::snprintf(name, sizeof name, "drive_%05.1f", shots[nextShot++]);
                shot(name, 1);
            }
            if (film > 0 && t >= nextFilm) {
                char name[32];
                std::snprintf(name, sizeof name, "film_%04d", filmed++);
                nextFilm += double(film);
                shot(name, 1);
            }
        }
    };

    for (size_t leg = 1; leg < places.size(); ++leg) {
        std::vector<RoadPoint> way = roads.route(v.position(), places[leg]);
        if (way.empty()) return stop("no road leads there");
        way.push_back({places[leg], 200});
        float far = 0;
        for (size_t i = 1; i < way.size(); ++i) far += length(way[i].position - way[i - 1].position);
        const double begun = t;
        const float limit = 60 + far / 200;
        std::printf("leg %zu: %.0f units of road, %zu points\n", leg, double(far), way.size());
        driver.restart();
        DriveInput in;
        bool there = false;
        driven = 0, last = v.position();
        while (t - begun < double(limit)) {
            if (!driver.drive(v, way, boost, in)) {
                there = true;
                break;
            }
            off = driver.off;
            advance(in, leg);
        }
        const Vec3 p = v.position();
        std::printf("%7.1f  %s: %.1f s, drove %.0f units, mean speed %.0f, now at %.0f %.0f %.0f\n", t, there ? "arrived" : "FAILED to arrive", t - begun, double(driven),
                    double(driven) / std::max(0.1, t - begun), double(p.x), double(p.y), double(p.z));
        failures += !there;
        if (!there) break;
        // Stop before the next leg.
        for (int i = 0; i < 90; ++i) in = DriveInput(), v.step(in), camera.step(v), t += double(Vehicle::kStep);
    }
    // Someone who does not care: any stick, anywhere along the roads.
    std::minstd_rand dice(seed);
    auto chance = [&](float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(dice); };
    size_t starts = 0;
    for (double left = double(wild); left > 0 && !failures; ++starts) {
        const RoadNetwork::Road& road = roads.roads()[dice() % roads.roads().size()];
        const RoadPoint& at = road.points[dice() % road.points.size()];
        if (road.onFoot || !v.place(at.position, chance(-kPi, kPi))) continue;
        camera.reset(v);
        std::printf("start %zu at %.0f %.0f %.0f, %s, point %zu of %zu\n", starts, double(at.position.x), double(at.position.y), double(at.position.z), road.name.c_str(), size_t(&at - road.points.data()), road.points.size());
        off = 0, last = v.position();
        DriveInput in;
        for (float stay = 20; stay > 0;) {
            const float side = chance(-1.3f, 1.3f), hold = chance(0.1f, 2.5f);
            in = driveFromStick({clampf(side, -1, 1), chance(0, 1) < 0.8f ? chance(0.2f, 1) : chance(-1, 0.2f)});
            in.engine = true, in.boost = chance(0, 1) < 0.3f, in.handbrake = chance(0, 1) < 0.12f;
            const size_t was = below + inside;
            for (float t1 = 0; t1 < hold; t1 += Vehicle::kStep) advance(in, 99);
            if (below + inside != was) std::printf("  trouble near %.0f %.0f %.0f, up %.2f\n", double(last.x), double(last.y), double(last.z), double(v.up().z));
            stay -= hold, left -= double(hold);
        }
    }
    if (wild > 0) std::printf("wild driving from %zu places\n", starts);
    std::printf("steps %zu: %.4f ms each, worst %.3f; camera %.4f ms\n", steps, spent / double(std::max<size_t>(1, steps)), worst, cameraMs / double(std::max<size_t>(1, steps)));
    std::printf("top speed %.0f, most off the road's middle %.0f, crashes %d (hardest %.0f), least up %.2f, recoveries %d\n", double(top), double(furthest), crashes, double(hardest), double(biggestLean),
                v.recoveries());
    std::printf("under the ground %zu, over a chasm %zu, camera: in something %zu, close to something %zu, vehicle hidden %zu, over nothing %zu; far off the road %zu\n", below, pit, inside, near, hidden, blind, offRoad);
    failures += below > 0 || (pit > 0 && wild <= 0) || inside > 0;
    if (!wav.empty()) {
        std::ofstream f(wav, std::ios::binary);
        auto u32 = [&](uint32_t x) { f.write(reinterpret_cast<const char*>(&x), 4); };
        auto u16 = [&](uint16_t x) { f.write(reinterpret_cast<const char*>(&x), 2); };
        const uint32_t size = uint32_t(samples.size() * 2);
        f << "RIFF", u32(36 + size), f << "WAVEfmt ", u32(16), u16(1), u16(2), u32(48000), u32(192000), u16(4), u16(16), f << "data", u32(size);
        for (float x : samples) u16(uint16_t(int16_t(clampf(x, -1, 1) * 32767)));
        sound.reset();
    }
    std::puts(failures ? "FAILED" : "ok");
    return failures != 0;
}
