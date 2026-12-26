#include "engine/game/play/assets.h"

#include <set>

#include "engine/formats/level.h"
#include "engine/game/cinematic/actors.h"
#include "engine/game/opening/opening_classes.h"
#include "engine/game/play/car_combat.h"
#include "engine/game/play/huge_mutant.h"
#include "engine/game/play/inventory.h"
#include "engine/game/play/projectile.h"
#include "engine/game/play/stairs.h"
#include "engine/game/play/turret.h"
#include "engine/game/story/anim_web.h"
#include "engine/game/town/town_part.h"
#include "engine/game/world/game_level.h"
#include "engine/game/world/script_machine.h"

namespace rage::game {
namespace {

constexpr const char* kHands = "player/fp_hands.md6";
constexpr const char* kCharacterNav = "aas_monster48";
constexpr const char* kLargeNav = "aas_monster96";
// What the player can come to hold early in the game, whatever the level itself has lying around.
constexpr const char* kPlayerItems[] = {"weapon/pistol", "weapon/fists", "weapon/regimeshotgun", "weapon/settlermachinegun", "weapon/regimemachinegun", "weapon/rifle", "weapon/crossbow", "throwable/wingstick", "throwable/grenade/highexplosive"};

bool movable(const std::string&, const std::string& className) {
    static const std::set<std::string> kinds = {"idDynamicEntity", "idMover", "idDoor_Parametric", "idProp_Moveable", "idProp_LockGrinder", "idFuncRotate", "idProp_Boost", "idProp_Breakable"};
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
    for (auto& [name, m] : models) {
        AnimatedModel& a = m->model;
        if (a.vertices.empty() || !done.insert(m->meshName).second) continue;
        LoadOptions::ExtraMesh x;
        x.mesh.name = m->meshName;
        x.mesh.vertices = std::move(a.vertices);
        x.mesh.indices = std::move(a.indices);
        x.mesh.skin.resize(a.weights.size());
        for (size_t i = 0; i < a.weights.size(); ++i) std::memcpy(x.mesh.skin[i].joints, a.weights[i].joints, 4), std::memcpy(x.mesh.skin[i].weights, a.weights[i].weights, 4);
        for (const AnimatedModel::Part& p : a.parts) {
            Submesh s;
            s.firstIndex = p.firstIndex, s.indexCount = p.indexCount, s.material = uint32_t(x.materials.size());
            x.mesh.submeshes.push_back(s);
            x.materials.push_back(p.material);
        }
        options.extraMeshes.push_back(std::move(x));
    }
    for (auto& [name, m] : models) {
        m->model.vertices = {}, m->model.weights = {}, m->model.indices = {};
    }
    for (const auto& [name, mesh] : props) {
        LoadOptions::ExtraMesh x;
        x.mesh.name = name;
        options.extraMeshes.push_back(std::move(x));
    }
    options.movable = movable;
    particles.addTo(options);
    if (car) car->model.addTo(options);
    for (const auto& c : laterCars) c->model.addTo(options);
    for (const auto& [name, c] : foes) c->model.addTo(options);
    for (const auto& [name, c] : openingCars) c->model.addTo(options);
}

void GameAssets::bind(Scene& scene) {
    for (auto& [name, m] : models) m->mesh = findMesh(scene, m->meshName);
    // The level may have placed the same model under a name in other letters.
    for (size_t i = 0; i < scene.meshes.size() && !props.empty(); ++i)
        if (const auto it = props.find(lowerName(scene.meshes[i].name)); it != props.end()) it->second = uint32_t(i);
    objects.clear();
    for (const SceneObject& o : scene.objects) {
        const float* t = o.transform.m;
        objects[lowerName(o.name)] = {o.mesh, {length(Vec3{t[0], t[1], t[2]}), length(Vec3{t[4], t[5], t[6]}), length(Vec3{t[8], t[9], t[10]})}, o.tint, false};
    }
    if (car) car->model.bind(scene);
    for (const auto& c : laterCars) c->model.bind(scene);
    for (const auto& [name, c] : foes) c->model.bind(scene);
    for (const auto& [name, c] : openingCars) c->model.bind(scene);
    effects = addEffects(scene);
    particles.bind(scene);
    unitsPerMeter = scene.unitsPerMeter;
}

std::string mapOfLevel(const std::string& level) {
    const size_t colon = level.find(':');
    return colon == std::string::npos ? level : level.substr(colon + 1);
}

bool isPlayable(const std::string& level) {
    return level.compare(0, 3, "sp:") == 0 && mapOfLevel(level) == "game/wasteland1/ghost_hideout";
}

bool loadGameAssets(const std::string& gameDir, const std::string& map, GameAssets& out, std::string& error, const CarWishes& wishes, bool opening) {
    out = GameAssets();
    out.wishes = wishes, out.race = !wishes.raceVehicle.empty();
    out.map = map;
    if (map == "game/wasteland1/ghost_hideout") out.playerStart = "player_start_1";
    auto game = std::make_shared<GameData>();
    if (!game->open(gameDir, GameData::Mode::SinglePlayer, error)) return false;
    out.game = game;
    std::vector<uint8_t> bytes;
    if (!game->readFile(entitiesPath(map), bytes, error)) return false;
    out.entities.assign(bytes.begin(), bytes.end());
    if (!loadSolidWorld(*game, map, out.solids, error, out.entities)) return false;
    std::string ignored;
    if (!loadNavMesh(*game, map, kCharacterNav, out.nav, ignored)) out.nav = NavMesh();
    out.decls = std::make_shared<DeclLibrary>(DeclLibrary::fromGame(*game));
    addParticles(*game, out.particles);
    out.volumes = clipsFromGame(*game);
    out.shapes = shapesFromGame(*game);
    if (game->readFile("strings/english.lang", bytes, ignored))
        out.strings.load({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
    if (!runsLevelScript(map) && game->readFile("maps/" + map + ".script", bytes, ignored)) {
        const std::string script(bytes.begin(), bytes.end());
        out.flights = readFlights(script), out.music = readMusicCues(script);
        const char* const names[] = {"", "/level_one\"", "/level_two\"", "/level_three"};
        for (size_t i = 1; i < 4; ++i) {
            const size_t at = script.find(names[i]);
            const size_t from = at == std::string::npos ? at : script.rfind('"', at), to = at == std::string::npos ? at : script.find('"', at);
            if (from == std::string::npos || to == std::string::npos) continue;
            std::string name = script.substr(from + 1, to - from - 1);
            // The third one's first mention may be how it ends.
            const bool ends = name.size() > 6 && name.compare(name.size() - 6, 6, "_outro") == 0;
            if (ends) name.resize(name.size() - 6);
            // Some levels have a piece without that ending.
            out.levelMusic[i] = ends && script.find(name + "\"") == std::string::npos ? name + "_loop" : name;
        }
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
    const auto someone = [&](const std::string& model, const Field& fields, const char* carries) {
        wanted.insert(lowerName(model));
        for (const Field* item : fields.list(carries)) items.insert(lowerName(item->text("inventoryDecl")));
        const std::string at = fields.find("edit") ? "edit.aiConstants." : "aiConstants.";
        if (const std::string web = fields.text(at + "animation.animWebs.animWebs[0]"); !web.empty()) webs.insert(lowerName(web));
        large |= sameName(fields.text(at + "movement.aasName"), kLargeNav);
    };
    EntityFile file;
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
        if (e.className == "idVehicle_Car" && edit && !out.race) {
            if (opening && onlyInOpening(e.layers)) {
                auto car = std::make_shared<GameAssets::Car>();
                car->entity = e.name;
                if (readVehicleSpec(*out.decls, declReader(*game), e.inherit, car->spec, ignored) && car->model.load(*game, car->spec, ignored)) out.openingCars[e.name] = std::move(car);
                return;
            }
            // Those that wait for the player need a key. The same vehicle can stand in several places.
            const std::string key = lowerName(fieldsFrom(edit).text("keys"));
            if (key.compare(0, 15, "inventory/keys/") != 0 || out.carFor(key)) return;
            if (std::shared_ptr<GameAssets::Car> car = readCar(e.inherit, key)) {
                car->entity = e.name, car->key = key;
                if (out.car) out.laterCars.push_back(std::move(car));
                else out.car = std::move(car);
            }
        }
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
        // Whoever drives about to fight, and the gunners on the towers.
        if (e.className == "idVehicleAI" && edit && !out.race && !onlyInOpening(e.layers)) {
            VehicleOrders orders;
            if (readVehicleOrders(*out.decls, fieldsFrom(edit), orders) && !out.foes.count(orders.vehicleDef)) {
                auto foe = std::make_shared<GameAssets::Car>();
                if (readVehicleSpec(*out.decls, declReader(*game), orders.vehicleDef, foe->spec, ignored) && foe->model.load(*game, foe->spec, ignored)) steadyToy(foe->spec), out.foes[orders.vehicleDef] = std::move(foe);
            }
        }
        if (e.className == "idTowerTurret" || (e.className == "idAFEntity_Dummy" && edit && fieldsFrom(edit).boolean("isEnemyOfPlayer"))) wanted.insert(lowerName(e.renderModel));
        if (e.className == "idTarget_UpdateVehicleKey" && edit)
            for (const std::string& u : fieldsFrom(edit).names("upgradeDecls")) upgrades.insert(lowerName(u));
        // The doors of other levels are not opened by hand; without a model they stay out of the way.
        if (e.className == "idDoor_Animated" && sameName(map, Story::kFirstMap)) wanted.insert(lowerName(e.renderModel));
        if (e.className == "idAnimCamera") wanted.insert(lowerName(e.renderModel));
        if (e.className == "idHugeMutant") wanted.insert(lowerName(e.renderModel)), out.props[kGiantRock] = kNone;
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
                    else if (model.size() > 4 && lowerName(model).compare(model.size() - 4, 4, ".lwo") == 0) out.props[lowerName(model)] = kNone;
                }
        }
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
    if (large && !loadNavMesh(*game, map, kLargeNav, out.largeNav, ignored)) out.largeNav = NavMesh();
    // Only a small part of each web is wanted, so that the decls go away again at once.
    for (const std::string& name : webs) {
        DeclLibrary once = DeclLibrary::fromGame(*game);
        if (const Field* web = once.find("animweb", name)) out.moves[name] = std::make_shared<MoveTable>(AnimWeb(*web), name);
    }
    if (out.car && out.roads.load(out.entities, ignored))
        out.roads.avoid([&](Vec3 a, Vec3 b) {
            const auto wall = [&](Vec3 from, Vec3 to, float height) {
                TraceHit hit;
                return traceSegment(out.solids.model(), from + Vec3{0, 0, height}, to + Vec3{0, 0, height}, kContentsVehicleClip, hit) && std::fabs(hit.normal.z) < 0.3f;
            };
            return (wall(a, b, 45) && wall(a, b, 90)) || (wall(b, a, 45) && wall(b, a, 90));
        });
    // In a town, where the arrow leads to and fro all the time. It takes a moment, and elsewhere the floor will do.
    if (out.entities.find("idTownGarageCamera") != std::string::npos && out.roads.empty() && !out.nav.empty()) out.nav.join(findStairs(out.nav, out.solids));
    for (const std::string& m : vehicleGear(*out.decls, out, upgrades))
        if (m.size() > 4 && m.compare(m.size() - 4, 4, ".lwo") == 0) out.props[m] = kNone;
        else wanted.insert(m);
    wanted.insert(lowerName(deployedModel(*out.decls, "deployable/turret")));  // the player may have one with him
    const auto flies = [&](const std::string& projectile) {
        ProjectileDef def;
        if (readProjectile(*out.decls, projectile, def) && !def.model.empty()) out.props[lowerName(def.model)] = kNone;
    };
    for (const std::string& i : items) {
        WeaponDef def;
        if (isThrowable(i)) flies(projectileOf(*out.decls, i));
        // Settlers hold cups and tools.
        if (const Field* thing = isWeapon(i) ? nullptr : out.decls->find("inventoryitem", i)) wanted.insert(lowerName(thing->text("edit.thirdPersonMD6")));
        if (!isWeapon(i) || !readWeapon(*out.decls, i, def)) continue;
        flies(def.projectile);
        if (!def.worldModel.empty()) wanted.insert(lowerName(def.worldModel));
    }
    for (const std::string& i : playerItems) {
        WeaponDef def;
        if (isThrowable(i)) {
            flies(projectileOf(*out.decls, i));
            if (const Field* t = findItem(*out.decls, i)) wanted.insert(lowerName(t->text("handsModelMD6")));
        }
        if (!isWeapon(i) || !readWeapon(*out.decls, i, def) || def.handsModel.empty()) continue;
        wanted.insert(lowerName(def.handsModel));
        // Bolts and the like, of whatever kind he may load.
        flies(def.projectile);
        for (const WeaponDef::Load& l : def.loads)
            if (WeaponDef with; readWeapon(*out.decls, i, with, l.ammo)) flies(with.projectile);
        // The model has parts for every kind of ammunition and for upgrades.
        for (const std::string& part : def.hiddenParts) hidden.insert(lowerName(def.handsModel + " " + part));
    }
    // Several definitions share a mesh; its vertices are wanted once.
    std::set<std::string> hiddenOfMesh;
    for (const std::string& name : wanted) {
        auto m = std::make_shared<CharacterModel>();
        if (name.empty() || !loadAnimatedModel(*game, name, "", m->model, ignored)) continue;
        m->def = name;
        m->meshName = m->model.def.mesh;
        for (const AnimatedModel::Part& p : m->model.parts)
            if (hidden.count(lowerName(name + " " + p.surface))) hiddenOfMesh.insert(lowerName(m->meshName + " " + p.surface));
        m->hitBoxes = makeHitBoxes(m->model);
        if (const JointGroup* g = m->model.def.group("headTrackingGroup", "aim")) m->aim = jointShares(*g, m->model.skeleton);
        if (!m->aim.empty()) findDeathClips(*m, out.anims);
        out.models[name] = std::move(m);
    }
    for (auto& entry : out.models) {
        CharacterModel& m = *entry.second;
        std::vector<AnimatedModel::Part>& parts = m.model.parts;
        parts.erase(std::remove_if(parts.begin(), parts.end(), [&](const auto& p) { return hiddenOfMesh.count(lowerName(m.meshName + " " + p.surface)); }), parts.end());
    }
    if (!out.model(kHands)) return error = map + ": the player's hands could not be read", false;
    return true;
}

}  // namespace rage::game
