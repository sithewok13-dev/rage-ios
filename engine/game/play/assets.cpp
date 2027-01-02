#include "engine/game/play/assets.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <future>
#include <set>
#include <utility>

#include "engine/formats/rage_level.h"
#include "engine/formats/level.h"
#include "engine/game/cinematic/actors.h"
#include "engine/game/play/gadget.h"
#include "engine/game/play/jointed_part.h"
#include "engine/game/opening/opening_classes.h"
#include "engine/game/play/car_combat.h"
#include "engine/game/play/flight_trail.h"
#include "engine/game/play/huge_mutant.h"
#include "engine/game/play/inventory.h"
#include "engine/game/play/projectile.h"
#include "engine/game/play/stairs.h"
#include "engine/game/play/turret.h"
#include "engine/game/play/zipline.h"
#include "engine/game/story/anim_web.h"
#include "engine/game/town/town_part.h"
#include "engine/game/world/legend.h"
#include "engine/game/world/script_machine.h"
#include "engine/game/world/game_level.h"
#include "engine/game/world/script_machine.h"
#include "engine/scene/surface_brightness.h"

namespace rage::game {
namespace {

constexpr const char* kHands = "player/fp_hands.md6";
constexpr const char* kCharacterNav = "aas_monster48";
constexpr float kDoorReach = 130;  // its origin is the hinge
// Enemies' bomb cars; rcbase_part.cpp drives them, and car_combat.cpp all other vehicles.
bool isBombCar(const std::string& vehicle) { return lowerName(vehicle).find("rcbombcar") != std::string::npos; }

constexpr float kDeck = 200;  // how far the floor of the paths may be from the middle of a lift
// Where the ground lets a vehicle leap down to another road, found by looking and tried by driving. The road on the edge
// just ends there.
struct Leap {
    const char* map;
    std::vector<Vec3> points;
};
const std::vector<Leap> kLeaps = {
    // Up a slope beside the road, where one of the meteors falls, and over its edge.
    {"game/wasteland1/wasteland1", {{9720, -4632, -398}, {9250, -4050, -420}, {8930, -3300, -95}, {8930, -2700, -25}, {9277, -1904, -698}}},
    // Through a gap beside a hill and down to the scientist: the jump that the game itself counts there.
    {"game/wasteland1/wasteland1", {{-4572, 17140, 997}, {-4900, 18300, 1010}, {-5900, 19500, 966}, {-6512, 21080, -90}}},
};
constexpr const char* kLargeNav = "aas_monster96";
// What the player can come to hold early in the game, whatever the level itself has lying around.
// All that the campaign gives the player, sooner or later; also what one may bring along from another level.
constexpr const char* kPlayerItems[] = {"weapon/pistol", "weapon/fists", "weapon/regimeshotgun", "weapon/settlermachinegun", "weapon/regimemachinegun", "weapon/doublebarrelshotgun",
                                        "weapon/crossbow", "weapon/rifle", "weapon/regimerocketlauncher", "weapon/plasmarifle", "throwable/wingstick", "throwable/wingstick_multitarget",
                                        "throwable/grenade/highexplosive", "throwable/grenade/emp", "throwable/grenade/cluster"};

// He can build these anywhere.
constexpr const char* kGadgets[] = {"deployable/turret", "deployable/turretfull", "deployable/sentrybot", "deployable/sentrybotupgrade", "vehicle/rcbombcontroller", "vehicle/rcbombcontroller_upgrade"};

bool hasJoints(const std::string& model) { return model.size() > 4 && sameName(std::string_view(model).substr(model.size() - 4), ".md6"); }

bool movable(const std::string&, const std::string& className) {
    static const std::set<std::string> kinds = {"idDynamicEntity", "idMover", "idDoor_Parametric", "idProp_Moveable", "idProp_OnlineCollectible", "idProp_Loot", "idProp_LockGrinder", "idFuncRotate", "idWingStickGameTarget", "idProp_Boost", "idRegimeTile", "idProp_Breakable", "idProp_BreakableLoot", "idProp_Flower", "idProp_JobPosting", "idFuncSwing", "idBreakable", "idDamageableEntity", "idProp_Explosive", "idProp_VehicleJump", "idGuiEntity", "idDynamicWaterEntity"};
    return kinds.count(className) != 0;
}

uint32_t addMaterial(Scene& scene, const char* name, const std::function<Vec4(float r)>& shade) {
    constexpr uint32_t kSize = 64;
    std::vector<uint8_t> pixels(kSize * kSize * 4);
    for (uint32_t y = 0; y < kSize; ++y)
        for (uint32_t x = 0; x < kSize; ++x) {
            const float u = (float(x) + 0.5f) / kSize * 2 - 1, v = (float(y) + 0.5f) / kSize * 2 - 1;
            const Vec4 c = shade(std::sqrt(u * u + v * v));
            const float parts[4] = {c.x, c.y, c.z, c.w};
            for (int i = 0; i < 4; ++i) pixels[(y * kSize + x) * 4 + size_t(i)] = uint8_t(clampf(parts[i], 0, 1) * 255 + 0.5f);
        }
    Material m;
    m.name = name;
    m.albedoTexture = uint32_t(scene.textures.size());
    m.alphaMode = AlphaMode::Blend;
    m.twoSided = m.unlit = true;
    scene.textures.push_back(makeTextureRGBA8(name, kSize, kSize, std::move(pixels)));
    scene.materials.push_back(m);
    return uint32_t(scene.materials.size() - 1);
}

void addQuad(Mesh& mesh, const Vec3 (&p)[4], Vec3 normal) {
    const Vec2 uv[4] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
    const uint32_t base = uint32_t(mesh.vertices.size());
    for (int i = 0; i < 4; ++i) {
        Vertex v;
        v.position = p[i], v.normal = normal, v.uv = uv[i];
        const Vec3 t = normalize(p[1] - p[0]);
        v.tangent = {t.x, t.y, t.z, 1};
        mesh.vertices.push_back(v);
    }
    for (uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u}) mesh.indices.push_back(base + i);
}

uint32_t addMesh(Scene& scene, Mesh mesh, uint32_t material) {
    Submesh s;
    s.indexCount = uint32_t(mesh.indices.size());
    s.material = material;
    mesh.submeshes.push_back(s);
    scene.meshes.push_back(std::move(mesh));
    return uint32_t(scene.meshes.size() - 1);
}

// Skins are grouped in files named after the models they belong to.
std::map<std::string, Skin> readSkins(const GameData& game, const std::map<std::string, std::string>& byModel) {
    std::set<std::string> names;
    for (const auto& [model, skin] : byModel) names.insert(skin);
    std::map<std::string, Skin> out;
    for (const auto& archive : game.archives())
        for (const ResourceEntry& e : archive->entries()) {
            std::vector<uint8_t> bytes;
            std::vector<Skin> all;
            std::string ignored;
            if (e.type != "skins" || e.file.empty() || !archive->read(e, bytes, ignored) || !parseSkins(std::string(bytes.begin(), bytes.end()), all, ignored)) continue;
            for (Skin& s : all)
                if (const std::string name = lowerName(s.name); names.count(name)) out[name] = std::move(s);
        }
    return out;
}

}  // namespace

EffectMeshes addEffects(Scene& scene) {
    EffectMeshes e;
    const uint32_t glow = addMaterial(scene, "effect glow", [](float r) {
        const float a = clampf(1 - r, 0, 1);
        return Vec4{1, 1, 1, a * a * (3 - 2 * a)};
    });
    const uint32_t mark = addMaterial(scene, "effect mark", [](float r) {
        const float a = clampf((1 - r) * 2.2f, 0, 1);
        const float c = r < 0.35f ? 0.05f : 0.3f;
        return Vec4{c, c, c, a};
    });
    Mesh square;
    square.name = "effect glow";
    addQuad(square, {{0, -0.5f, -0.5f}, {0, 0.5f, -0.5f}, {0, 0.5f, 0.5f}, {0, -0.5f, 0.5f}}, {1, 0, 0});
    Mesh spot = square, streak;
    spot.name = "effect mark", streak.name = "effect streak";
    addQuad(streak, {{0, -0.5f, 0}, {1, -0.5f, 0}, {1, 0.5f, 0}, {0, 0.5f, 0}}, {0, 0, 1});
    addQuad(streak, {{0, 0, -0.5f}, {1, 0, -0.5f}, {1, 0, 0.5f}, {0, 0, 0.5f}}, {0, -1, 0});
    e.glow = addMesh(scene, std::move(square), glow);
    e.mark = addMesh(scene, std::move(spot), mark);
    e.streak = addMesh(scene, std::move(streak), glow);
    return e;
}

const CharacterModel* GameAssets::model(const std::string& def) const {
    const auto it = models.find(lowerName(def));
    return it == models.end() ? nullptr : it->second.get();
}

GameAssets::Car* GameAssets::carFor(const std::string& key) const {
    if (car && car->key == key) return car.get();
    for (const auto& c : laterCars)
        if (c->key == key) return c.get();
    return nullptr;
}

bool GameAssets::isOwnCar(const std::string& entity) const {
    return (car && car->entity == entity) || std::any_of(laterCars.begin(), laterCars.end(), [&](const auto& c) { return c->entity == entity; });
}

void GameAssets::addTo(LoadOptions& options) {
    std::set<std::string> done;
    const auto add = [&](const std::string& meshName, AnimatedModel& a, const std::vector<std::string>* skin = nullptr) {
        if (a.vertices.empty() || !done.insert(meshName).second) return;
        LoadOptions::ExtraMesh x;
        x.mesh.name = meshName;
        if (skin) x.mesh.vertices = a.vertices, x.mesh.indices = a.indices;  // the shape is still wanted
        else x.mesh.vertices = std::move(a.vertices), x.mesh.indices = std::move(a.indices);
        x.mesh.skin.resize(a.weights.size());
        for (size_t i = 0; i < a.weights.size(); ++i) std::memcpy(x.mesh.skin[i].joints, a.weights[i].joints, 4), std::memcpy(x.mesh.skin[i].weights, a.weights[i].weights, 4);
        for (const AnimatedModel::Part& p : a.parts) {
            Submesh s;
            s.firstIndex = p.firstIndex, s.indexCount = p.indexCount, s.material = uint32_t(x.materials.size());
            // Armour can come off. Everything of the kind has a name like armor_head or plateShinLeft.
            const size_t part = size_t(&p - a.parts.data()) + 1;
            const std::string surface = lowerName(p.surface);
            if (part < 64 && (surface.find("armor") != std::string::npos || surface.find("plate") != std::string::npos || switched.count(surface))) s.part = uint8_t(part);
            x.mesh.submeshes.push_back(s);
            x.materials.push_back(skin ? (*skin)[part - 1] : p.material);
        }
        options.extraMeshes.push_back(std::move(x));
    };
    for (auto& [name, m] : models)
        if (!m->woundedName.empty() && m->woundedMaterials.size() == m->model.parts.size()) add(m->woundedName, m->model, &m->woundedMaterials);
    for (auto& [name, m] : models)
        if (!m->shieldlessName.empty()) add(m->shieldlessName, m->model, &m->shieldlessMaterials);
    for (auto& [name, m] : models) {
        add(m->meshName, m->model);
        for (CharacterModel::Piece& p : m->pieces) add(p.meshName, p.shape), p.shape = {};
    }
    for (auto& [name, m] : models) {
        m->model.vertices = {}, m->model.weights = {}, m->model.indices = {};
    }
    for (const auto& [name, mesh] : props) {
        LoadOptions::ExtraMesh x;
        x.mesh.name = name;
        options.extraMeshes.push_back(std::move(x));
    }
    for (const auto& [shape, mesh] : cloths) options.extraMeshes.push_back(clothMesh(shape));
    for (const auto& [kind, mesh] : cables) options.extraMeshes.push_back(cableMesh(kind.first, kind.second));
    options.movable = movable;
    particles.addTo(options);
    if (car) car->model.addTo(options);
    for (const auto& [name, c] : bombCars) c->model.addTo(options);
    for (const auto& c : laterCars) c->model.addTo(options);
    for (const auto& [name, c] : borrowed) c->model.addTo(options);
    for (const auto& [name, c] : foes) c->model.addTo(options);
    for (const auto& [name, c] : openingCars) c->model.addTo(options);
    for (const auto& [name, c] : rideCars) c->model.addTo(options);
}

void GameAssets::bind(Scene& scene) {
    settle();
    light = scene.light;
    for (auto& [name, m] : models) {
        m->mesh = findMesh(scene, m->meshName);
        if (!m->woundedName.empty()) m->wounded = findMesh(scene, m->woundedName);
        if (!m->shieldlessName.empty()) m->shieldless = findMesh(scene, m->shieldlessName);
        for (CharacterModel::Piece& p : m->pieces) p.mesh = findMesh(scene, p.meshName);
    }
    SurfaceBrightness surface(scene);
    for (auto& [name, m] : models)
        if (!m->hitBoxes.empty() && m->mesh != kNone) m->dark = darkness(surface.of(scene.meshes[m->mesh]));
    for (auto& [shape, mesh] : cloths) mesh = findMesh(scene, clothMeshName(shape));
    for (auto& [kind, mesh] : cables) mesh = findMesh(scene, cableMeshName(kind.first, kind.second));
    // The level may have placed the same model under a name in other letters.
    for (size_t i = 0; i < scene.meshes.size() && !props.empty(); ++i)
        if (const auto it = props.find(lowerName(scene.meshes[i].name)); it != props.end()) it->second = uint32_t(i);
    objects.clear(), consoles.clear();
    for (const SceneObject& o : scene.objects) {
        const float* t = o.transform.m;
        objects[lowerName(o.name)] = {o.mesh, {o.flip.x * length(Vec3{t[0], t[1], t[2]}), o.flip.y * length(Vec3{t[4], t[5], t[6]}), o.flip.z * length(Vec3{t[8], t[9], t[10]})}, o.tint, false};
        if (o.mesh >= scene.meshes.size()) continue;
        const Mesh& mesh = scene.meshes[o.mesh];
        for (const Submesh& s : mesh.submeshes) {
            const uint32_t picture = s.material < scene.materials.size() ? scene.materials[s.material].albedoTexture : kNone;
            if (picture < scene.textures.size() && scene.textures[picture].name == screenTexture(o.name)) {
                ConsolePlace& p = consoles[lowerName(o.name)];
                const Vec3 size = objects[lowerName(o.name)].scale, middle = s.bounds.center();
                p.texture = picture, p.middle = {middle.x * size.x, middle.y * size.y, middle.z * size.z};
            }
        }
    }
    if (car) car->model.bind(scene);
    for (const auto& [name, c] : bombCars) c->model.bind(scene);
    for (const auto& c : laterCars) c->model.bind(scene);
    for (const auto& [name, c] : borrowed) c->model.bind(scene);
    for (const auto& [name, c] : foes) c->model.bind(scene);
    for (const auto& [name, c] : openingCars) c->model.bind(scene);
    for (const auto& [name, c] : rideCars) c->model.bind(scene);
    for (size_t n = 0; n < screens.size(); ++n) {
        screens[n] = kNone;
        for (size_t i = 0; i < scene.textures.size() && screens[n] == kNone; ++i)
            if (scene.textures[i].name == "_video" + std::to_string(n)) screens[n] = uint32_t(i);
    }
    screenPlaces.clear();
    const auto findScreens = [&](uint32_t mesh, const Mat4& transform, bool moves) {
        const Mesh& m = scene.meshes[mesh];
        for (const Submesh& u : m.submeshes) {
            const uint32_t texture = u.material < scene.materials.size() ? scene.materials[u.material].albedoTexture : kNone;
            const auto n = std::find(screens.begin(), screens.end(), texture);
            if (texture == kNone || n == screens.end()) continue;
            Aabb box;
            for (size_t i = u.firstIndex; i < size_t(u.firstIndex) + u.indexCount && i < m.indices.size(); ++i) box.add(m.vertices[m.indices[i]].position);
            if (!box.valid()) continue;
            box = transformAabb(transform, box);
            screenPlaces.push_back({size_t(n - screens.begin()), (box.min + box.max) * 0.5f, moves ? 1e9f : length(box.max - box.min) * 0.5f});
        }
    };
    for (const Instance& i : scene.instances) findScreens(i.mesh, i.transform, false);
    for (const SceneObject& o : scene.objects) findScreens(o.mesh, o.transform, true);
    effects = addEffects(scene), roundLight = scene.roundLight;
    particles.bind(scene);
    senses.images.bind(scene);
    unitsPerMeter = scene.unitsPerMeter;
    thrownLights.clear();
    for (const ThrownLight& t : scene.thrown) thrownLights.push_back(t.name);
    lookLayers.clear();
    for (const LookArea& a : scene.environment.areas) lookLayers.push_back(a.layers);
}

struct GameAssets::PathWork {
    std::atomic<bool> stop{false};
    std::future<double> done;  // how long it took
    ~PathWork() {
        stop = true;
        if (done.valid()) done.wait();
    }
};

namespace {

using Clock = std::chrono::steady_clock;
double secondsSince(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }
std::string timeOf(const char* what, double seconds) {
    char t[64];
    std::snprintf(t, sizeof(t), "%s %.2f s", what, seconds);
    return t;
}

}  // namespace

void GameAssets::settle() {
    if (!paths_) return;
    const Clock::time_point from = Clock::now();
    const std::shared_ptr<PathWork> work = std::move(paths_);
    paths_ = nullptr;
    const double took = work->done.get();
    loadTimes += ", " + timeOf("paths", took) + " beside the level, " + timeOf("waited", secondsSince(from)) + " for them";
}

std::string mapOfLevel(const std::string& level) {
    const size_t colon = level.find(':');
    return colon == std::string::npos ? level : level.substr(colon + 1);
}

bool isPlayable(const std::string& level) {
    return level.compare(0, 3, "sp:") == 0 && mapOfLevel(level) == "game/wasteland1/ghost_hideout";
}

bool loadGameAssets(const std::string& gameDir, const std::string& map, GameAssets& out, std::string& error, const CarWishes& wishes, bool opening, const std::set<std::string>& tripLayers, const std::string& language) {
    out.paths_ = nullptr;  // ends what may still work on the old ones
    out = GameAssets();
    const Clock::time_point begun = Clock::now();
    out.wishes = wishes, out.race = !wishes.raceVehicle.empty();
    out.opening = opening, out.tripLayers = tripLayers;
    out.map = map;
    if (map == "game/wasteland1/ghost_hideout") out.playerStart = "player_start_1";
    auto game = std::make_shared<GameData>();
    if (!game->open(gameDir, isLegendMap(map) ? GameData::Mode::Multiplayer : GameData::Mode::SinglePlayer, error)) return false;
    game->preferLanguage(language);
    out.game = game;
    out.screenFiles = [game](const std::string& path, std::vector<uint8_t>& to, std::string& why) { return game->readFile(path, to, why); };
    std::vector<uint8_t> bytes;
    if (!game->readFile(entitiesPath(map), bytes, error)) return false;
    out.entities.assign(bytes.begin(), bytes.end());
    std::string ignored;
    // Beside the rest, as they take long and nothing needs them before the roads do.
    std::string solidsError;
    double solidsTook = 0;
    const auto paths = std::make_shared<GameAssets::PathWork>();
    std::shared_future<bool> solids = std::async(std::launch::async, [&] {
        const bool ok = loadSolidWorld(*game, map, out.solids, solidsError, out.entities);
        solidsTook = secondsSince(begun);
        return ok;
    });
    if (!loadNavMesh(*game, map, kCharacterNav, out.nav, ignored)) out.nav = NavMesh();
    // In a town, where the arrow leads to and fro all the time. It takes a moment, and elsewhere the floor will do.
    std::shared_future<std::vector<NavMesh::Join>> stairs;
    if (out.entities.find("idTownGarageCamera") != std::string::npos && !out.nav.empty())
        stairs = std::async(std::launch::async, [solids, &nav = std::as_const(out.nav), &world = std::as_const(out.solids), &stop = paths->stop] {
            return solids.get() ? findStairs(nav, world, &stop) : std::vector<NavMesh::Join>();
        });
    out.decls = std::make_shared<DeclLibrary>(DeclLibrary::fromGame(*game));
    addParticles(*game, *out.decls, out.particles);
    loadSenses(*game, *out.decls, out.senses);
    out.volumes = clipsFromGame(*game);
    out.shapes = shapesFromGame(*game);
    game->readStrings([&](std::string_view text) { out.strings.load(text); });
    if (game->readFile("maps/" + map + ".script", bytes, ignored)) {
        const std::string script(bytes.begin(), bytes.end());
        out.music = readMusicCues(script);
        if (runsLevelScript(map)) out.script = levelScript(*game, map);
        else {
            out.flights = readFlights(script);
            const auto read = [&](const std::string& path) {
                std::vector<uint8_t> file;
                return game->readFile(path, file, ignored) ? std::string(file.begin(), file.end()) : std::string();
            };
            // How somebody walks is a number for whoever does it, and has a name in the script.
            const std::string names = read("script/script_events.script");
            for (size_t at = 0; at < names.size();) {
                const size_t end = std::min(names.find('\n', at), names.size() - 1) + 1;
                if (names.compare(at, 7, "#define") == 0 && std::string_view(names).substr(at, end - at).find("WALKSTATE_") != std::string_view::npos) out.jobScript.append(names, at, end - at);
                at = end;
            }
            out.jobScript += withIncludes(script, read);
        }
        if (out.scriptParts = levelScriptParts(map); !out.scriptParts.empty()) out.script = script;
        const char* const names[] = {"", "/level_one\"", "/level_two\"", "/level_three"};
        for (size_t i = 1; i < 4; ++i) {
            const size_t at = script.find(names[i]);
            const size_t from = at == std::string::npos ? at : script.rfind('"', at), to = at == std::string::npos ? at : script.find('"', at);
            if (from == std::string::npos || to == std::string::npos) continue;
            std::string name = script.substr(from + 1, to - from - 1);
            // The third one's first mention may be how it ends.
            const bool ends = name.size() > 6 && name.compare(name.size() - 6, 6, "_outro") == 0;
            const std::string plain = name.substr(0, ends ? name.size() - 6 : name.size());
            out.levelMusic[i] = !ends ? name : script.find('"' + plain + '"') != std::string::npos ? plain : plain + "_loop";
        }
    }
    out.effectDecls.open(game);
    {
        std::string script = out.script + out.jobScript;
        if (game->readFile("maps/" + map + ".script", bytes, ignored)) script.append(bytes.begin(), bytes.end());
        findLevelEffects(*game, *out.decls, out.entities, script, out.effectDecls, out.particles, out.senses);
        for (const std::string& m : out.effectDecls.models) out.props[m] = kNone;
    }
    out.clips = std::make_shared<ClipLibrary>(*game);
    out.anims = [clips = out.clips](const Md6Def& def, const std::string& alias, size_t variation) { return clips->find(def, alias, variation); };
    out.films = [game, clips = out.clips](const std::string& model, const std::string& animation, GameAssets::Film& film) {
        Md6Def def;
        std::string why;
        if (!loadMd6Def(*game, model, def, why)) return false;
        const std::shared_ptr<const AnimClip> clip = clips->find(def, animation);
        if (!clip || clip->framesPerSecond() <= 0) return false;
        film.seconds = clip->seconds();
        if (const AnimEvents* events = def.eventsOf(clip->name()))
            for (const AnimEvent& e : events->events)
                if (e.type == "ae_trigger" && !e.parameters.empty())
                    film.triggers.push_back({float(e.frame) / float(clip->framesPerSecond()), e.parameters[0].second});
        return true;
    };

    // The models of the characters in the level, of what they carry and throw, and of the player's hands and
    // everything those may hold.
    std::set<std::string> wanted = {kHands}, webs, hidden, items, playerItems(std::begin(kPlayerItems), std::end(kPlayerItems)), upgrades;
    bool large = false;
    bool soldiers = false;
    std::map<std::string, std::string> stained;  // skins that show where somebody was hurt, by model
    const auto someone = [&](const std::string& model, const Field& fields, const char* carries) {
        wanted.insert(lowerName(model));
        const std::string part = fields.find("edit") ? "edit." : "";
        if (const std::string skin = lowerName(fields.text(part + "damageSwapSkin")); !skin.empty()) stained.emplace(lowerName(model), skin);
        if (const std::string spray = fields.text(part + "aiEditable.death.hurtSprayDecalParms.decalMat"); !spray.empty()) out.particles.addMark(spray);
        if (const std::string how = lowerName(fields.text(part + "aiEditable.death.goreDef")); !how.empty() && !out.gore.count(how)) {
            const GoreDef& d = out.gore[how] = readGore(*out.decls, how, [&](const std::string& broken) { return brokenPieces(*game, broken); });
            for (const std::string& m : d.models()) out.props[m] = kNone;
            for (const std::string& m : d.stains()) out.particles.addMark(m);
        }
        soldiers |= lowerName(model).compare(0, 7, "regime/") == 0;
        for (const Field* item : fields.list(carries)) items.insert(lowerName(item->text("inventoryDecl")));
        const std::string at = fields.find("edit") ? "edit.aiConstants." : "aiConstants.";
        if (const std::string web = fields.text(at + "animation.animWebs.animWebs[0]"); !web.empty()) webs.insert(lowerName(web));
        large |= sameName(fields.text(at + "movement.aasName"), kLargeNav);
    };
    const auto machine = [&](const std::string& className, const Field& fields) {
        AssetWishes wishes;
        for (auto* wish : {wishDropShip, wishDrone, wishEnemyTurret, wishMountedGun}) wish(className, fields, *out.decls, wishes);
        wanted.insert(wishes.models.begin(), wishes.models.end());
        for (const std::string& p : wishes.props) out.props[p] = kNone;
    };
    std::vector<std::string> handedOver;  // keys of the vehicles that the level can bring the player
    const auto addBombCar = [&](const std::string& def) {
        auto car = std::make_shared<GameAssets::Car>();
        if (def.empty() || out.bombCars.count(def)) return;
        if (readVehicleSpec(*out.decls, declReader(*game), def, car->spec, ignored) && car->model.load(*game, car->spec, ignored)) out.bombCars[def] = std::move(car);
    };
    std::map<std::string, std::shared_ptr<GameAssets::Car>> rideKinds;  // several are of the same
    EntityFile file;
    std::vector<Vec3> doors;
    std::vector<std::pair<std::string, std::string>> lifts;  // the places between which scripts move them
    std::map<std::string, Vec3> places;
    const auto readCar = [&](const std::string& def, const std::string& key) {
        auto car = std::make_shared<GameAssets::Car>();
        if (!readVehicleSpec(*out.decls, declReader(*game), def, car->spec, ignored)) return std::shared_ptr<GameAssets::Car>();
        if (const auto fit = wishes.fits.find(key); fit != wishes.fits.end()) applyFit(*out.decls, declReader(*game), fit->second, car->spec);
        return car->model.load(*game, car->spec, ignored) ? car : nullptr;
    };
    if (out.race) {
        out.car = readCar(wishes.raceVehicle, wishes.raceKey);
        // Without it the race sends the player home. To fail here would leave him with a save that never loads.
        for (const std::string& r : wishes.rivals)
            if (!out.foes.count(r))
                if (std::shared_ptr<GameAssets::Car> foe = readCar(r, "")) out.foes[r] = std::move(foe);
        // There are crates with fuel for it on the tracks, so everybody has one.
        if (out.car) out.car->spec.boostLevel = std::max(out.car->spec.boostLevel, 1);
        for (auto& [name, foe] : out.foes) foe->spec.boostLevel = std::max(foe->spec.boostLevel, 1);
    }
    parseEntities(out.entities, file, ignored, [&](const LevelEntity& e, const DeclNode* edit) {
        if (edit && (e.className == "idTarget_HideShowMesh" || e.className == "idAnimated_AnimWeb")) {
            const Field f = fieldsFrom(edit);
            for (const std::string& m : f.names("hideMeshes")) out.switched.insert(lowerName(m));
            if (const std::string m = lowerName(f.text("meshName")); !m.empty()) out.switched.insert(m);
        }
        if (e.className == "idVehicle_Car" && edit && !out.race) {
            // One that never comes, from what was shown before the game was out, has the same key as the one that waits for him.
            if (!e.layers.empty() && std::all_of(e.layers.begin(), e.layers.end(), [](const std::string& l) { return lowerName(l).compare(0, 11, "layer/demo/") == 0; })) return;
            const std::string key = lowerName(fieldsFrom(edit).text("keys"));
            const bool his = key.compare(0, 15, "inventory/keys/") == 0;
            if (opening && !his && onlyInOpening(e.layers)) {
                auto car = std::make_shared<GameAssets::Car>();
                car->entity = e.name;
                if (readVehicleSpec(*out.decls, declReader(*game), e.inherit, car->spec, ignored) && car->model.load(*game, car->spec, ignored)) out.openingCars[e.name] = std::move(car);
                return;
            }
            if (!tripLayers.empty() && std::any_of(e.layers.begin(), e.layers.end(), [&](const std::string& l) { return tripLayers.count(lowerName(l)) != 0; })) {
                const auto [kind, fresh] = rideKinds.try_emplace(lowerName(e.inherit));
                if (std::shared_ptr<GameAssets::Car>& car = kind->second; fresh) {
                    car = std::make_shared<GameAssets::Car>();
                    car->entity = e.name;
                    if (!readVehicleSpec(*out.decls, declReader(*game), e.inherit, car->spec, ignored) || !car->model.load(*game, car->spec, ignored)) car = nullptr;
                }
                if (kind->second) out.rideCars[e.name] = kind->second;
                return;
            }
            // Those that wait for the player need a key. The same vehicle can stand in several places.
            if (!his || out.carFor(key)) return;
            if (std::shared_ptr<GameAssets::Car> car = readCar(e.inherit, key)) {
                car->entity = e.name, car->key = key;
                if (out.car) out.laterCars.push_back(std::move(car));
                else out.car = std::move(car);
            }
        }
        if (e.className == "idTarget_AssignVehicle" && edit) handedOver.push_back(lowerName(fieldsFrom(edit).text("keyDecl")));
        if (e.className == "idVehicleEncounter_StanleyExpress" && edit)
            if (const std::string def = lowerName(fieldsFrom(edit).text("missionVehicle")); !def.empty() && !out.borrowed.count(def)) {
                auto car = std::make_shared<GameAssets::Car>();
                if (readVehicleSpec(*out.decls, declReader(*game), def, car->spec, ignored) && car->model.load(*game, car->spec, ignored)) out.borrowed[def] = std::move(car);
            }
        if ((e.className == "idVehicleMeteorRunEncounter" || e.className == "idVehicleMeteorShowerEncounter") && edit) {
            const Field f = fieldsFrom(edit);
            if (const Field* one = out.decls->entityDef(f.text("declMeteorite", "prop/vehicle/meteorite"))) out.props[lowerName(one->text("edit.renderModelInfo.model"))] = kNone;
            if (const Field* rocks = f.find("meteorModel"))
                for (const Field& r : rocks->children)
                    if (!r.value.empty()) out.props[lowerName(r.value)] = kNone;
        }
        if (e.className == "idDynamicWaterEntity") {
            WaterModel water;
            if (loadWaterModel(*game, e.renderModel, water, ignored))
                if (WaterSheet s = waterSheet(water); s.rows) out.waters.emplace(lowerName(e.renderModel), std::move(s));
        }
        if (e.className == "idFuncCloth" && edit)
            if (ClothShape s = clothShape(fieldsFrom(edit), *out.decls); !s.material.empty()) out.cloths.emplace(std::move(s), kNone);
        if (e.className == "idProp_Zipline" && edit) {
            const Field f = fieldsFrom(edit);
            wanted.insert(lowerName(e.renderModel));
            if (const std::string m = cableMaterial(f); !m.empty()) out.cables[{m, cableSides(f)}] = kNone;
        }
        if (e.className == "idInfo") places[lowerName(e.name)] = {e.position[0], e.position[1], e.position[2]};
        if (e.className == "idMover" && edit)
            if (const Field f = fieldsFrom(edit); f.text("scriptObject.type").compare(0, 19, "mover_roundElevator") == 0) lifts.emplace_back(lowerName(f.text("scriptObject.downPos")), lowerName(f.text("scriptObject.upPos")));
        if (e.className == "idDoor_Parametric" && edit && !fieldsFrom(edit).boolean("locked")) doors.push_back({e.position[0], e.position[1], e.position[2]});
        // The cast of the cinematics, and what else just plays a clip. Who begins after the intro will not see its people
        // and machines.
        if (e.className == "idAnimated_AnimWeb" && edit && (opening || !onlyInOpening(e.layers))) {
            const ActorNeeds needs = actorNeeds(fieldsFrom(edit), *out.decls);
            for (const std::string& m : needs.models) wanted.insert(m);
            for (const std::string& p : needs.props) out.props[p] = kNone;
            for (const std::string& gun : mountedGuns(fieldsFrom(edit))) {
                const MountedGun g = readMountedGun(*out.decls, gun);
                wanted.insert(lowerName(g.model)), wanted.insert(lowerName(g.gunnerModel));
                if (!g.shield.empty()) out.props[lowerName(g.shield)] = kNone;
            }
            for (const std::string& part : needs.hidden) hidden.insert(lowerName(needs.models[0] + " " + part));
        }
        if (edit && (e.className == "idDropShip" || e.className == "idDrone" || e.className == "idTurret" || e.className == "idProp_WeaponStatic")) machine(e.className, fieldsFrom(edit));
        // Whoever drives about to fight, and the gunners on the towers.
        if (e.className == "idVehicleAI" && edit && !out.race && !onlyInOpening(e.layers)) {
            VehicleOrders orders;
            const bool known = readVehicleOrders(*out.decls, fieldsFrom(edit), orders);
            if (known && isBombCar(orders.vehicleDef)) return addBombCar(orders.vehicleDef);
            if (known && !out.foes.count(orders.vehicleDef)) {
                auto foe = std::make_shared<GameAssets::Car>();
                if (readVehicleSpec(*out.decls, declReader(*game), orders.vehicleDef, foe->spec, ignored) && foe->model.load(*game, foe->spec, ignored)) steadyToy(foe->spec), out.foes[orders.vehicleDef] = std::move(foe);
            }
        }
        if (e.className == "idTowerTurret" || (e.className == "idAFEntity_Dummy" && edit && fieldsFrom(edit).boolean("isEnemyOfPlayer"))) wanted.insert(lowerName(e.renderModel));
        if (e.className == "idTarget_UpdateVehicleKey" && edit)
            for (const std::string& u : fieldsFrom(edit).names("upgradeDecls")) upgrades.insert(lowerName(u));
        if (e.className == "idDoor_Animated" || (e.className == "idRaceSpectator" && out.race)) wanted.insert(lowerName(e.renderModel));
        if (e.className == "idAnimCamera" || (e.className == "idMover" && hasJoints(e.renderModel))) wanted.insert(lowerName(e.renderModel));
        if ((e.className == "idTarget_DummyFire" || e.className == "idTrigger_DummyFire") && edit)
            if (const std::string gun = fieldsFrom(edit).text("weaponDecl"); !gun.empty()) items.insert(lowerName(gun));
        if (e.className == "idSplineFollower" && edit) wanted.insert(lowerName(e.renderModel)), addExplosion(*game, fieldsFrom(edit).text("fxDecl"), out.effectDecls, out.particles);
        if (standsJointed(e.className, e.renderModel)) wanted.insert(lowerName(e.renderModel));
        if (e.className == "idHugeMutant") wanted.insert(lowerName(e.renderModel)), out.props[kGiantRock] = kNone, out.particles.addMark(edit ? fieldsFrom(edit).text("targetDecal.decalMat") : "");
        if ((e.className == "idProp_Breakable" || e.className == "idBreakable" || e.className == "idDamageableEntity" || e.className == "idProp_BreakableLoot") && edit)
            if (const std::string into = breaksInto(fieldsFrom(edit)); !into.empty() && !out.breakables.count(into)) {
                const BreakDef& d = out.breakables[into] = readBreakable(*out.decls, into, [&](const std::string& broken) { return brokenPieces(*game, broken); });
                for (const GoreDef::Piece& p : d.pieces) {
                    out.props[p.model] = kNone;
                    if (!p.trail.empty()) out.particles.add(*game, p.trail);
                }
                addBlast(*game, d.blast, out.effectDecls, out.particles, out.senses);
            }
        if (e.className == "idProp_BreakableLoot" && edit)
            if (const std::string dust = lowerName(fieldsFrom(edit).text("effectsDef.lootParticle")); !dust.empty()) out.particles.add(*game, dust);
        if (e.className == "idProp_Moveable" && edit) {
            const std::string item = lowerName(fieldsFrom(edit).text("inventoryDecl"));
            if (isWeapon(item) || isThrowable(item)) playerItems.insert(item);
        }
        // Those who may come later: a map has a file for each kind of enemy that its spawners make.
        if (edit && e.className.compare(0, 14, "idTarget_Spawn") == 0) {
            const Field fields = fieldsFrom(edit);
            for (const Field* d : fields.list("entityDefs"))
                if (const Field* def = out.decls->entityDef(d->text("text"))) {
                    const std::string model = def->text("edit.renderModelInfo.model");
                    if (def->text("class") == "idAI2") someone(model, *def, "edit.startingInventory");
                    else if (def->text("class") == "idDropShip" && def->child("edit")) machine("idDropShip", *def->child("edit"));
                    else if (model.size() > 4 && lowerName(model).compare(model.size() - 4, 4, ".lwo") == 0) out.props[lowerName(model)] = kNone;
                }
        }
        if (e.className == "idAI2")
            if (const std::string shield = lowerName(fieldsFrom(edit).text("aiEditable.attachment.name")); !shield.empty()) out.props[shield] = kNone;
        if (e.className == "idAI2" && edit) {
            std::vector<std::string> sold;
            addTownNeeds(*out.decls, fieldsFrom(edit), sold);
            playerItems.insert(sold.begin(), sold.end());
        }
        if (e.className == "idAI2") someone(e.renderModel, fieldsFrom(edit), "startingInventory");
    });
    // The open levels are named for what they are; the others are not left by car.
    if (!out.race && map.compare(map.rfind('/') + 1, 9, "wasteland") == 0)
        for (const auto& [key, def] : wishes.owned)
            if (!out.carFor(key))
                if (std::shared_ptr<GameAssets::Car> car = readCar(def, key)) {
                    car->key = key;
                    if (out.car) out.laterCars.push_back(std::move(car));
                    else out.car = std::move(car);
                }
    // Where no vehicle stands waiting, the player's own comes along: its key tells which one that is.
    if (!out.car && !out.race)
        for (const std::string& key : handedOver) {
            const Field* own = out.carFor(key) ? nullptr : out.decls->find("key", key);
            if (!own) continue;
            auto car = std::make_shared<GameAssets::Car>();
            car->key = key;
            if (!readVehicleSpec(*out.decls, declReader(*game), own->text("edit.vehicleDef"), car->spec, ignored) || !car->model.load(*game, car->spec, ignored)) continue;
            if (out.car) out.laterCars.push_back(std::move(car));
            else out.car = std::move(car);
        }
    for (const char* item : kGadgets) {
        GadgetDef g;
        if (!readGadget(*out.decls, item, g)) continue;
        if (g.kind != GadgetDef::Kind::BombCar) {
            wanted.insert(lowerName(g.model));
            continue;
        }
        addBombCar(g.entity);
        if (const Field* left = g.scraps.empty() ? nullptr : out.decls->entityDef(g.scraps)) out.props[lowerName(left->text("edit.renderModelInfo.model"))] = kNone;
    }
    if (large && !loadNavMesh(*game, map, kLargeNav, out.largeNav, ignored)) out.largeNav = NavMesh();
    // Only a small part of each web is wanted, so that the decls go away again at once.
    for (const std::string& name : webs) {
        DeclLibrary once = DeclLibrary::fromGame(*game);
        if (const Field* web = once.find("animweb", name)) out.moves[name] = std::make_shared<MoveTable>(AnimWeb(*web), name);
    }
    if (const Field* pack = soldiers ? out.decls->find("inventoryitem", "inventory/ai/regime/jetpack") : nullptr)
        if (const std::string mesh = lowerName(pack->text("edit.thirdPersonStatic")); !mesh.empty()) out.props[mesh] = kNone;
    std::set<std::string> flights;
    for (const std::string& m : vehicleGear(*out.decls, out, upgrades, wishes.raceWeapons, &flights))
        if (m.size() > 4 && m.compare(m.size() - 4, 4, ".lwo") == 0) out.props[m] = kNone;
        else wanted.insert(m);
    for (const std::string& fx : flights) addFlightEffect(*game, *out.decls, fx, out.effectDecls, out.particles);
    const auto flies = [&](const std::string& projectile) {
        ProjectileDef def;
        if (!readProjectile(*out.decls, projectile, def)) return;
        if (!def.model.empty()) out.props[lowerName(def.model)] = kNone;
        addExplosion(*game, def.fxDecl, out.effectDecls, out.particles);
        if (def.trail == ProjectileDef::Trail::Smoke) addFlightEffect(*game, *out.decls, def.fxDecl, out.effectDecls, out.particles);
    };
    for (const std::string& i : items) {
        WeaponDef def;
        if (isThrowable(i)) flies(projectileOf(*out.decls, i));
        // Settlers hold cups and tools.
        if (const Field* thing = isWeapon(i) ? nullptr : out.decls->find("inventoryitem", i)) {
            wanted.insert(lowerName(thing->text("edit.thirdPersonMD6")));
            if (const std::string rigid = lowerName(thing->text("edit.thirdPersonStatic")); rigid.size() > 4 && rigid.compare(rigid.size() - 4, 4, ".lwo") == 0) out.props[rigid] = kNone;
        }
        if (!isWeapon(i) || !readWeapon(*out.decls, i, def)) continue;
        flies(def.projectile);
        if (!def.worldModel.empty()) wanted.insert(lowerName(def.worldModel));
        if (!def.casing.empty()) out.props[def.casing] = kNone;
    }
    std::map<std::string, std::vector<std::string>> changes;
    for (const std::string& i : playerItems) {
        WeaponDef def;
        if (isThrowable(i)) {
            flies(projectileOf(*out.decls, i));
            if (ProjectileDef def; readProjectile(*out.decls, projectileOf(*out.decls, i), def) && !def.child.empty()) flies(def.child);
            if (const Field* t = findItem(*out.decls, i)) wanted.insert(lowerName(t->text("handsModelMD6")));
        }
        if (!isWeapon(i) || !readWeapon(*out.decls, i, def) || def.handsModel.empty()) continue;
        wanted.insert(lowerName(def.handsModel));
        flies(def.projectile);
        if (!def.casing.empty()) out.props[def.casing] = kNone;
        std::vector<std::string>& changing = changes[lowerName(def.handsModel)];
        changing.insert(changing.end(), def.changingParts.begin(), def.changingParts.end());
        // Every kind of ammunition flies in its own way.
        for (const WeaponDef::Load& l : def.loads)
            if (const Field* ammo = findItem(*out.decls, l.ammo)) flies(ammo->text("projectileDecl"));
        // The model has parts for every kind of ammunition and for upgrades.
        for (const std::string& part : def.hiddenParts) hidden.insert(lowerName(def.handsModel + " " + part));
    }
    // Several definitions share a mesh; its vertices are wanted once.
    std::set<std::string> hiddenOfMesh;
    struct Reading {
        const std::string* name;
        std::shared_ptr<CharacterModel> model;
        std::vector<std::string> hidden;
    };
    std::vector<Reading> people;
    for (const std::string& name : wanted)
        if (!name.empty()) people.push_back({&name, nullptr, {}});
    KnownMd6Defs known;
    std::atomic<size_t> next{0};
    const auto readModel = [&](size_t i) {
        const std::string& name = *people[i].name;
        std::string why;
        auto m = std::make_shared<CharacterModel>();
        if (!loadAnimatedModel(*game, name, "", m->model, why, &known)) return;
        m->def = name;
        m->meshName = m->model.def.mesh;
        for (const AnimatedModel::Part& p : m->model.parts)
            if (hidden.count(lowerName(name + " " + p.surface))) people[i].hidden.push_back(lowerName(m->meshName + " " + p.surface));
        m->hitBoxes = makeHitBoxes(m->model);
        if (const JointGroup* g = m->model.def.group("headTrackingGroup", "aim")) m->aim = jointShares(*g, m->model.skeleton);
        if (const auto it = changes.find(name); it != changes.end() && !it->second.empty()) {
            // Not the mesh that others hold.
            m->meshName += " in hand";
            splitPieces(*m, it->second);
        }
        if (!m->aim.empty()) findDeathClips(*m, out.anims);
        people[i].model = std::move(m);
    };
    // Each by itself, on three threads: the solids are made on a fourth.
    {
        const auto work = [&] {
            for (size_t i; (i = next++) < people.size();) readModel(i);
        };
        std::future<void> second = std::async(std::launch::async, work), third = std::async(std::launch::async, work);
        work();
        second.get(), third.get();
    }
    for (Reading& r : people) {
        hiddenOfMesh.insert(r.hidden.begin(), r.hidden.end());
        if (r.model) out.models[*r.name] = std::move(r.model);
    }
    const std::map<std::string, Skin> skins = stained.empty() ? std::map<std::string, Skin>() : readSkins(*game, stained);
    std::map<std::string, bool> telling;
    for (auto& entry : out.models) {
        CharacterModel& m = *entry.second;
        std::vector<AnimatedModel::Part>& parts = m.model.parts;
        parts.erase(std::remove_if(parts.begin(), parts.end(), [&](const auto& p) { return hiddenOfMesh.count(lowerName(m.meshName + " " + p.surface)); }), parts.end());
        for (const AnimatedModel::Part& p : parts) {
            const auto [known, fresh] = telling.try_emplace(p.material, false);
            if (fresh) known->second = showsShield(*game, p.material);
            m.shieldlessMaterials.push_back(known->second ? p.material + kShieldless : p.material);
            if (known->second) m.shieldlessName = m.meshName + kShieldless;
        }
        if (m.shieldlessName.empty()) m.shieldlessMaterials.clear();
        const auto skin = stained.find(entry.first);
        if (skin == stained.end()) continue;
        const auto it = skins.find(skin->second);
        if (it == skins.end()) continue;
        bool differs = false;
        for (const AnimatedModel::Part& p : parts) m.woundedMaterials.push_back(it->second.replace(p.material)), differs |= m.woundedMaterials.back() != p.material;
        if (differs) m.woundedName = m.meshName + " " + skin->second;
        else m.woundedMaterials.clear();
    }
    // Nobody of these is kept, only what was read for them.
    if (!out.race) {
        JobLog jobs(*out.decls);
        World level(*out.decls, jobs);
        PeopleSources sources = peopleFromGame(game, out.clips, *out.decls, nullptr);
        sources.model = [&](const std::string& def) {
            const CharacterModel* m = out.model(def);
            return m ? &m->model : nullptr;
        };
        if (level.load(out.entities, map, out.volumes, WorldOptions(), ignored)) readPeople(level, std::move(sources), *out.decls);
    }
    // Last of all, so that nothing else has to wait for the solids.
    const Clock::time_point waiting = Clock::now();
    if (!solids.get()) return error = solidsError, false;
    const double solidsWaited = secondsSince(waiting);
    if (out.car && out.roads.load(out.entities, ignored)) {
        const auto ground = [&](Vec3& p, float above) {
            TraceHit hit;
            if (!traceSegment(out.solids.model(), p + Vec3{0, 0, above}, p - Vec3{0, 0, 400}, kContentsSolid | kContentsVehicleClip, hit) || hit.normal.z < 0.3f) return false;
            return p = hit.position, true;
        };
        // Neither a wall nor a bank that one gets up only by flying, seen from either end.
        const auto free = [&](Vec3 a, Vec3 b) {
            constexpr float kStep = 25, kSteep = 20, kBank = 32;
            const Vec3 d = b - a;
            const int n = std::max(1, int(length(d) / kStep));
            float up = 0, down = 0;
            Vec3 last = a;
            for (int i = 1; i <= n; ++i) {
                Vec3 at = a + d * (float(i) / float(n));
                at.z = last.z;
                if (!ground(at, 110)) return false;
                const float rise = at.z - last.z;
                up = rise > kSteep ? up + rise : 0, down = rise < -kSteep ? down - rise : 0;
                if (up > kBank || down > kBank) return false;
                last = at;
            }
            TraceHit hit;
            return !traceSegment(out.solids.model(), a + Vec3{0, 0, 60}, b + Vec3{0, 0, 60}, kContentsSolid | kContentsVehicleClip, hit) || hit.normal.z > 0.6f;
        };
        out.roads.lower(free, [&](Vec3& p) { return ground(p, 40); });
        // From inside of a rock one sees it from behind: above, and to about all sides, for some rocks have gaps below the ground.
        const auto buried = [&](Vec3 p) {
            constexpr int kWays = 12;
            constexpr float kLarge = 1500;
            const Vec3 from = p + Vec3{0, 0, 60};
            TraceHit hit;
            if (!traceSegment(out.solids.model(), from, from + Vec3{0, 0, kLarge}, kContentsSolid, hit) || hit.normal.z <= 0) return false;
            int behind = 0;
            for (int i = 0; i < kWays; ++i) {
                const float a = float(i) * 2 * kPi / kWays;
                const Vec3 d{std::cos(a), std::sin(a), 0};
                if (!traceSegment(out.solids.model(), from, from + d * kLarge, kContentsSolid, hit)) continue;
                if (dot(hit.normal, d) <= 0) return false;
                ++behind;
            }
            return behind >= kWays * 2 / 3;
        };
        out.roads.unbury(buried, free, [&](Vec3& p) { return ground(p, 120); });
        out.roads.bend(free, [&](Vec3& p) { return ground(p, 300); });
        const auto wall = [&](Vec3 from, Vec3 to, float height, Vec3* at = nullptr) {
            TraceHit hit;
            if (!traceSegment(out.solids.model(), from + Vec3{0, 0, height}, to + Vec3{0, 0, height}, kContentsVehicleClip, hit) || std::fabs(hit.normal.z) >= 0.3f) return false;
            if (at) *at = hit.position - Vec3{0, 0, height};
            return true;
        };
        out.roads.part([&](const RoadPoint& a, const RoadPoint& b, Vec3& at) {
            const auto across = [&](Vec3 from, Vec3 to) { return wall(from, to, 45, &at) && wall(from, to, 90); };
            if (!across(a.position, b.position) && !across(b.position, a.position)) return false;
            const Vec3 middle = at, d = normalize(Vec3{b.position.x - a.position.x, b.position.y - a.position.y, 0}), left{-d.y, d.x, 0};
            // The wall may be askew.
            const float width = std::min(std::min(a.width, b.width), 350.0f);
            for (float side = 80; side < width + 80; side += 80)
                for (const float s : {-std::min(side, width), std::min(side, width)}) {
                    const Vec3 from = middle + left * s - d * 300, to = middle + left * s + d * 300;
                    if (!wall(from, to, 45) && !wall(to, from, 45)) return false;
                }
            return at = middle, true;
        });
        for (const Leap& l : kLeaps) {
            if (lowerName(map) != l.map) continue;
            RoadNetwork::Road road{"leap", {}, false, 0, true};
            for (const Vec3& p : l.points) road.points.push_back({p});
            out.roads.add(std::move(road));
        }
        out.roads.avoid([&](Vec3 a, Vec3 b) {
            return (wall(a, b, 45) && wall(a, b, 90)) || (wall(b, a, 45) && wall(b, a, 90));
        });
        out.roads.settle([&](Vec3& p) { return ground(p, 40); });  // not from further up, where there may be a roof
    }
    std::vector<NavMesh::Join> rides;
    for (const auto& [low, high] : lifts)
        if (places.count(low) && places.count(high)) {
            const NavHit a = out.nav.nearest(places[low], kDeck), b = out.nav.nearest(places[high], kDeck);
            if (a && b) rides.push_back({a.area, b.area, a.position, b.position});
        }
    if (!out.roads.empty()) paths->stop = true, stairs = {};
    paths->done = std::async(std::launch::async, [stairs, rides, doors, &nav = out.nav] {
        const Clock::time_point from = Clock::now();
        if (stairs.valid()) nav.join(stairs.get());
        nav.join(rides);
        nav.joinDoors(doors, kDoorReach);  // after the stairs, which are looked for between floors that nothing joins
        return secondsSince(from);
    });
    out.paths_ = paths;
    out.loadTimes = timeOf("things of the game", secondsSince(begun)) + ", " + timeOf("solids", solidsTook) + " beside them, " + timeOf("waited", solidsWaited) + " for those";
    if (!out.model(kHands)) return error = map + ": the player's hands could not be read", false;
    return true;
}

}  // namespace rage::game
