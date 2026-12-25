// Plays the loop around the first mission without a screen, and shows the settlers of a level.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <set>

#include "engine/game/play/strings.h"
#include "engine/game/story/people.h"
#include "engine/game/story/save_file.h"
#include "engine/game/world/entities.h"
#include "engine/game/world/game_level.h"
#include "engine/render/preview/software_renderer.h"
#include "engine/scene/level_provider.h"

using namespace rage;
using namespace rage::game;

namespace {

const char* kUsage =
    "usage: rage_story_run GAMEDIR COMMAND\n"
    "  loop FILE            new game, the job from Dan Hagar, ghost_hideout and back, the reward; saves to FILE and\n"
    "                       goes on from it at every stage\n"
    "  people               the settlers near the start and what they would do\n"
    "  shots DIR [NAME...]  pictures of them talking (all in Hagar, or entities by name)\n"
    "  later DIR [NAME...]  the same after the hideout\n"
    "  info FILE            what a save is about\n";

const std::string kJob = "jobs/wasteland1/hagar/quell_bandit_threat";
const std::string kHideout = "game/wasteland1/ghost_hideout";

constexpr float kEyes = 72;
int failures = 0;
void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what.c_str());
    failures += !ok;
}

struct Data {
    std::shared_ptr<GameData> game = std::make_shared<GameData>();
    std::shared_ptr<ClipLibrary> clips;
    StringTable strings;
    std::map<std::string, AnimatedModel> models;

    bool open(const std::string& dir, std::string& error) {
        if (!game->open(dir, GameData::Mode::SinglePlayer, error)) return false;
        clips = std::make_shared<ClipLibrary>(*game);
        std::vector<uint8_t> bytes;
        if (!game->readFile("strings/english.lang", bytes, error)) return false;
        strings.load({reinterpret_cast<const char*>(bytes.data()), bytes.size()});
        return true;
    }
    const AnimatedModel* model(const std::string& def) {
        const auto [it, fresh] = models.try_emplace(def);
        std::string why;
        if (fresh && !loadAnimatedModel(*game, def, "", it->second, why)) std::printf("  no model %s: %s\n", def.c_str(), why.c_str());
        return it->second.skeleton.size() ? &it->second : nullptr;
    }
};

// The game as it runs: everything here is made anew after a save.
struct Session {
    Data& data;
    DeclLibrary decls;
    Story story;
    std::unique_ptr<World> world;
    std::unique_ptr<People> people;
    Listener who;
    std::vector<std::string> said;     // text keys
    std::vector<std::string> samples;  // recordings
    std::vector<Notice> notices;
    std::string lastLine;

    explicit Session(Data& d) : data(d), decls(DeclLibrary::fromGame(*d.game)), story(decls) {}

    PeopleSources sources() {
        PeopleSources s = peopleFromGame(data.game, data.clips, decls, [this](const std::string& k) { return data.strings.get(k); });
        s.model = [this](const std::string& def) { return data.model(def); };
        return s;
    }
    bool enter() {
        std::string error, problem;
        world = std::make_unique<World>(decls, story.jobs());
        if (!loadLevel(*world, *data.game, story.map(), story.worldOptions(), error)) return std::printf("%s\n", error.c_str()), false;
        const bool there = story.entered(*world, &problem);
        if (!problem.empty()) std::printf("  the level starts afresh: %s\n", problem.c_str());
        people = std::make_unique<People>(sources(), story, decls);
        people->enter(*world);
        const Entity* p = world->get(world->player());
        if (p) who.feet = p->origin, who.eye = p->origin + Vec3{0, 0, kEyes}, who.yaw = std::atan2(p->axis.x.y, p->axis.x.x);
        return there && problem.empty();
    }
    void stand(Vec3 feet, float yaw) {
        who.feet = feet, who.eye = feet + Vec3{0, 0, kEyes}, who.yaw = yaw;
        if (world->player() != kNoEntity) world->setTransform(world->player(), feet, Axis::fromAngles(0, yaw * 180 / kPi, 0));
    }
    // In front of somebody, looking at him.
    void face(const Entity& e, float distance) {
        const Vec3 at = e.origin + e.axis.x * distance;
        stand(at, std::atan2(-e.axis.x.y, -e.axis.x.x));
    }
    void step() {
        people->step(*world, who);
        world->step();
        story.handle(world->takeEvents());
        story.step(*world);
        for (const Notice& n : story.takeNotices()) notices.push_back(n);
        for (const SpeechCue& c : people->takeCues())
            if (!c.sample.empty()) samples.push_back(c.sample);
        const Subtitle s = people->subtitle();
        if (s.text != lastLine && !s.text.empty()) std::printf("  [%.1f] %s: %.60s...\n", world->seconds(), s.speaker.c_str(), s.text.c_str()), said.push_back(s.text);
        lastLine = s.text;
    }
    void wait(double seconds) {
        for (int n = int(seconds * kTicksPerSecond); n > 0; --n) step();
    }
    bool told(Notice::Kind kind, const std::string& decl) const {
        return std::any_of(notices.begin(), notices.end(), [&](const Notice& n) { return n.kind == kind && n.decl == decl; });
    }
};

std::set<std::string> splitList(const std::string& text) {
    std::set<std::string> out;
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find(',', at), text.size());
        if (end > at) out.insert(lowerName(text.substr(at, end - at)));
        at = end + 1;
    }
    return out;
}

// The game ships a table of the layers that are on after each step of a job.
void checkLayers(Session& s, const char* step) {
    const Field* d = s.decls.find("joblayers", kJob);
    const std::set<std::string> want = splitList(d ? d->text("edit." + std::string(step)) : "");
    std::string wrong;
    for (const std::string& l : want)
        if (!s.world->nextLayers().count(l)) wrong += " -" + l;
    for (const std::string& l : s.world->nextLayers())
        if (!want.count(l)) wrong += " +" + l;
    check(!want.empty() && wrong.empty(), "the layers are those of the game's table, " + std::string(step) + wrong);
}

// Saves, throws everything away, and goes on from the file.
bool reload(std::unique_ptr<Session>& s, const std::string& file, const char* stage) {
    std::string error;
    const std::vector<uint8_t> bytes = s->story.save(*s->world, 1234567);
    if (!writeSaveFile(file, bytes, error)) return check(false, error), false;
    auto next = std::make_unique<Session>(s->data);
    std::vector<uint8_t> read;
    bool ok = readSaveFile(file, read, error) && read == bytes && next->story.load(read, error) && next->enter();
    if (!ok) std::printf("  %s\n", error.c_str());
    // The same again from the loaded game: nothing was lost.
    ok = ok && next->story.save(*next->world, 1234567) == bytes;
    const Entity *a = s->world->get(s->world->player()), *b = ok ? next->world->get(next->world->player()) : nullptr;
    ok = ok && b && length(a->origin - b->origin) < 0.01f;

    // Damage of any kind is noticed.
    const std::vector<uint8_t> packed = packSave(bytes);
    int accepted = 0;
    for (size_t i = 0; i < 40; ++i) {
        std::vector<uint8_t> bad = packed, out;
        if (i % 2)
            bad.resize(packed.size() * i / 40);
        else
            bad[(packed.size() - 1) * i / 40] ^= uint8_t(1 + i);
        accepted += unpackSave(bad, out, error);
    }
    check(ok && accepted == 0, "saved and loaded " + std::string(stage) + ", " + std::to_string(packed.size()) + " bytes; 40 damaged copies refused");
    if (!ok) return false;
    next->said = s->said, next->samples = s->samples;
    s = std::move(next);
    return true;
}

// Walks up to Dan, whichever of him is there.
const Entity* findDan(Session& s) {
    for (const Entity& e : s.world->entities())
        if (e.present() && e.fields.text("aiEditable.interactions.playerInteraction") == "pcinteractions/hagar/dan") return &e;
    return nullptr;
}

bool pressUntil(Session& s, const std::function<bool()>& done, double seconds) {
    for (int n = 0; n < int(seconds * kTicksPerSecond) && !done(); ++n) s.step();
    return done();
}

void travel(Session& s, const std::string& volume, const std::string& map, const std::string& spot) {
    const Entity* v = s.world->find(volume);
    if (!v || !v->clip) return check(false, volume + " is there");
    // Stand in the middle of it, on its floor, and look where it wants.
    const Vec3 c = v->clipBounds.center();
    Vec3 at{c.x, c.y, v->clipBounds.min.z};
    const Entity* to = s.world->find(v->fields.text("facingTarget"));
    s.stand(at, to ? std::atan2(to->origin.y - at.y, to->origin.x - at.x) : 0);
    std::string prompt;
    const EntityId found = transitionAt(*s.world, s.who.feet, s.who.yaw, &prompt);
    check(found == v->id, "the way out offers itself: \"" + s.data.strings.get(prompt) + "\"");
    if (to) check(transitionAt(*s.world, s.who.feet, s.who.yaw + kPi) == kNoEntity, "but not with the back to it");
    s.world->use(v->id, s.world->player());
    s.step();
    check(s.story.leaving(), "using it leaves the level");
    if (!s.story.leaving()) return;
    s.story.leave(*s.world);
    check(s.story.map() == map && s.enter(), "arrived in " + map);
    const Entity *start = s.world->find(spot), *p = s.world->get(s.world->player());
    check(start && p && s.story.spot() == spot && length(start->origin - p->origin) < 1, "at " + spot);
}

int loop(Data& data, const std::string& file) {
    auto s = std::make_unique<Session>(data);
    std::printf("New game\n");
    s->story.newGame();
    const bool entered = s->enter();
    check(entered, "wasteland1 with " + std::to_string(s->world->entities().size()) + " entities");
    check(s->world->layerOn("lay/job/wl1/intro") && s->world->layerOn("lay/areas"), "the layers of a new game are on");
    if (!reload(s, file, "at the start")) return 1;

    std::printf("Dan Hagar\n");
    const Entity* dan = findDan(*s);
    if (!dan) return check(false, "Dan is there"), 1;
    check(!s->story.take(*s->world, s->world->find("dan_pistol_1")->id), "the pistol on the counter is not for taking yet");
    s->face(*dan, 90);
    s->wait(3);
    check(s->said.size() == 1 && s->people->find(dan->id)->talking(), "he speaks first");
    if (!reload(s, file, "while he speaks")) return 1;
    dan = findDan(*s);
    s->wait(1);
    check(s->people->usable() == dan->id, "he can be talked to");
    s->people->use(*s->world);
    check(pressUntil(*s, [&] { return s->people->offer() != nullptr; }, 60), "he describes the job and asks");
    if (!s->people->offer()) return 1;
    std::printf("  \"%s\" from %s\n", s->people->offer()->title.c_str(), s->people->offer()->giver.c_str());
    s->people->answer(*s->world, false);
    check(s->story.jobs().state(kJob) == JobState::None, "no is taken for an answer");
    s->wait(0.5);
    s->people->use(*s->world);
    for (int n = 0; n < 4 && !s->people->offer(); ++n) s->wait(0.5), s->people->use(*s->world);  // impatiently
    check(s->people->offer() != nullptr, "asked again, with the lines skipped");
    s->people->answer(*s->world, true);
    s->step();
    check(s->story.jobs().state(kJob) == JobState::Accepted && s->told(Notice::Kind::JobAccepted, kJob), "accepted");
    check(s->story.count("inventory/currency/currency_unit") == 50 && s->told(Notice::Kind::Item, "inventory/currency/currency_unit"), "50 on account");
    checkLayers(*s, "acceptLayers");
    Objective o = s->story.objective(*s->world);
    check(o.hasPlace && o.job == kJob, "to do: " + data.strings.get(o.noteKey));
    s->wait(11);
    if (!reload(s, file, "with the job accepted")) return 1;
    dan = findDan(*s);
    s->wait(0.2);
    s->people->use(*s->world);
    s->wait(1);
    check(std::count(s->said.begin(), s->said.end(), s->said.back()) == 1 && s->people->find(dan->id)->talking() && !s->people->offer(), "asked while at it, he explains");

    std::printf("Supplies\n");
    for (const char* n : {"dan_pistol_1", "dan_sixpack_1", "dan_sixpack_2", "dan_sixpack_3", "prop_health_bandages_dan_2"}) {
        const Entity* e = s->world->find(n);
        check(e && s->story.take(*s->world, e->id), std::string("took ") + n);
    }
    s->wait(12);
    std::printf("  pistol %d, rounds %d, bandages %d, key of the jetter %d\n", s->story.count("weapon/pistol"), s->story.count("ammo/pistol/standard"),
                s->story.count("inventory/health/bandages"), s->story.count("inventory/keys/jetter"));
    check(s->story.count("weapon/pistol") == 1 && s->story.count("inventory/keys/jetter") == 1, "the shelf gives the key of the jetter too");
    o = s->story.objective(*s->world);
    check(o.noteKey.find("2_atv") != std::string::npos, "to do: " + data.strings.get(o.noteKey));
    if (!reload(s, file, "with the supplies")) return 1;
    check(!s->world->find("dan_pistol_1"), "the pistol is gone from the counter");

    std::printf("Ghost hideout\n");
    travel(*s, "volume_showgui_leveltransition_ghost_hideout", kHideout, "player_start_from_wasteland");
    // They all wait out of sight for triggers, which are left out here.
    for (const Entity& e : s->world->entities())
        if (e.present() && e.className == "idTarget_Show") s->world->activate(e.id, s->world->player());
    s->step();
    int bandits = 0;
    EntityId victim = kNoEntity;
    for (const Entity& e : s->world->entities())
        if (e.active && e.className == "idAI2" && !isFriendly(e)) {
            ++bandits;
            if (e.present()) victim = e.id;
        }
    check(bandits > 5 && s->world->layerOn("lay/job/ghost/threat"), std::to_string(bandits) + " bandits are in");
    check(s->story.jobs().state(kJob) == JobState::Accepted, "the job is still on");
    s->world->damage(victim, 1e6f, s->world->player());
    s->wait(1);
    if (!reload(s, file, "in the hideout")) return 1;
    check(s->world->get(victim)->actor->dead, "the one who was shot stays dead");
    s->world->applyJob(kJob, JobState::ReadyToTurnIn);  // rage_play plays it for real
    s->wait(0.5);
    check(s->story.jobs().state(kJob) == JobState::ReadyToTurnIn && s->told(Notice::Kind::JobReady, kJob), "the job is done (by script)");
    checkLayers(*s, "readyLayers");
    if (!reload(s, file, "with the job done")) return 1;

    std::printf("Back in the wasteland\n");
    travel(*s, "volume_showgui_leveltransition_1", Story::kFirstMap, "player_start_ghost_hideout");
    check(!s->world->find("dan_sixpack_1") && !s->world->find("vehicle_jetter_hagar") && s->world->layerOn("lay/job/hagar/d_monocle"), "Hagar has moved on");
    s->wait(3);
    if (!reload(s, file, "on the way back")) return 1;
    dan = findDan(*s);
    if (!dan) return check(false, "Dan is there"), 1;
    check(dan->name == "ai_settlers_wasteland1_hagar_dan_monocular", "Dan is on the lookout now");
    o = s->story.objective(*s->world);
    check(!o.noteKey.empty(), "to do: " + data.strings.get(o.noteKey));
    s->face(*dan, 90);
    const size_t before = s->said.size();
    s->wait(1);
    const int money = s->story.count("inventory/currency/currency_unit");
    check(s->people->usable() == dan->id, "he can be talked to");
    s->people->use(*s->world);
    s->wait(1);
    check(s->said.size() == before + 1 && s->story.jobs().state(kJob) == JobState::Completed && s->told(Notice::Kind::JobCompleted, kJob), "handed in");
    check(s->story.count("inventory/currency/currency_unit") == money + 100 && s->story.count("playerarmor/arkarmor") == 1, "the armour and 100 more");
    for (const Notice& n : s->notices)
        if (n.kind == Notice::Kind::Item) std::printf("  received %d x %s\n", n.count, data.strings.get(n.key).c_str());
    checkLayers(*s, "completeLayers");
    if (!reload(s, file, "with the reward")) return 1;
    check(s->story.jobs().state(kJob) == JobState::Completed && s->story.count("playerarmor/arkarmor") == 1, "and still there");
    s->wait(0.2);
    s->people->use(*s->world);
    check(pressUntil(*s, [&] { return s->people->offer() != nullptr; }, 90), "he has more to do");
    if (s->people->offer()) std::printf("  \"%s\"\n", s->people->offer()->title.c_str());

    int missing = 0;
    std::vector<uint8_t> bytes;
    for (const std::string& n : s->samples) missing += !data.game->find("sample", n);
    check(!s->samples.empty() && missing == 0, std::to_string(s->samples.size()) + " lines were spoken, all of them recorded");
    std::printf("%s\n", failures ? "FAILED" : "all good");
    return failures ? 1 : 0;
}

int people(Data& data) {
    Session s(data);
    s.story.newGame();
    if (!s.enter()) return 1;
    int shown = 0;
    for (Person& p : s.people->all()) {
        if (!s.world->get(p.entity())->present()) continue;
        s.people->step(*s.world, s.who);
        if (length(p.feet() - s.who.feet) > 5000) continue;
        ++shown;
        std::printf("%-46s %-14s at %6.0f %6.0f %6.0f  %-28s %s\n", s.world->get(p.entity())->name.c_str(), p.name().c_str(), p.feet().x, p.feet().y, p.feet().z,
                    p.pose().c_str(), p.clipName().c_str());
    }
    std::printf("%d in Hagar, %zu in the level\n", shown, s.people->all().size());
    return shown ? 0 : 1;
}

int shots(Data& data, const std::string& gameDir, const std::string& out, bool later, const std::vector<std::string>& names) {
    Session s(data);
    s.story.newGame();
    if (!s.enter()) return 1;
    if (later) {  // as it is after the hideout
        s.world->applyJob(kJob, JobState::ReadyToTurnIn);
        s.story.goTo(s.story.map(), s.story.spot());
        s.story.leave(*s.world);
        if (!s.enter()) return 1;
    }
    s.wait(0.1);
    LoadOptions load;
    std::map<std::string, std::string> meshes;
    std::set<std::string> added;
    for (const std::string& def : peopleModels(*s.world, s.decls)) {
        const AnimatedModel* m = data.model(def);
        if (!m) continue;
        meshes[def] = m->def.mesh;
        if (!added.insert(m->def.mesh).second) continue;
        LoadOptions::ExtraMesh x;
        x.mesh.name = m->def.mesh;
        x.mesh.vertices = m->vertices, x.mesh.indices = m->indices;
        x.mesh.skin.resize(m->weights.size());
        static_assert(sizeof(x.mesh.skin[0]) == sizeof(m->weights[0]));
        if (!m->weights.empty()) std::memcpy(static_cast<void*>(x.mesh.skin.data()), m->weights.data(), m->weights.size() * sizeof(m->weights[0]));
        for (const AnimatedModel::Part& p : m->parts) {
            Submesh sub;
            sub.firstIndex = p.firstIndex, sub.indexCount = p.indexCount, sub.material = uint32_t(x.materials.size());
            x.mesh.submeshes.push_back(sub);
            x.materials.push_back(p.material);
        }
        load.extraMeshes.push_back(std::move(x));
    }
    LevelRegistry registry;
    Scene scene;
    std::string error = "no such level";
    bool loaded = false;
    const auto list = registry.list(gameDir);
    for (const LevelRegistry::Entry& e : list)
        if (e.info.id == "sp:" + s.story.map()) loaded = LevelRegistry::load(e, gameDir, load, scene, error);
    if (!loaded) return std::printf("%s\n", error.c_str()), 1;
    finalize(scene);
    if (!validate(scene, &error)) return std::printf("%s\n", error.c_str()), 1;
    SoftwarePages pages(scene, 2);
    const auto meshOf = [&](const std::string& def) {
        const auto it = meshes.find(def);
        for (size_t i = 0; it != meshes.end() && i < scene.meshes.size(); ++i)
            if (scene.meshes[i].name == it->second) return uint32_t(i);
        return kNone;
    };
    const auto shot = [&](const std::string& name, Vec3 eye, Vec3 at, float fov) {
        DynamicFrame frame;
        s.people->draw(frame, meshOf);
        const Vec3 d = normalize(at - eye);
        RenderParams p;
        p.width = 800, p.height = 600, p.threads = 2;
        p.eye = eye;
        p.view = viewFromAngles(eye, std::atan2(d.y, d.x), std::asin(d.z));
        p.fovY = radians(fov);
        p.nearPlane = 2;
        p.dynamic = &frame;
        DynamicDraws draws;
        draws.build(scene);
        draws.cull(frame, perspectiveReversedInfinite(p.fovY, 800.0f / 600, p.nearPlane) * p.view, p.eye);
        const std::vector<PagePlan::Dynamic> moving = streamedMeshes(frame, draws, p.eye);
        for (int i = 0; i < 4; ++i) pages.update(streamingView(p), moving);
        const Image image = renderSoftware(scene, p, nullptr, &pages);
        if (!writePng(out + "/" + name + ".png", image)) std::printf("could not write %s\n", name.c_str());
    };
    for (Person& p : s.people->all()) {
        const Entity& e = *s.world->get(p.entity());
        const bool asked = std::find(names.begin(), names.end(), e.name) != names.end();
        if (!e.present() || !(asked || (names.empty() && length(e.origin - Vec3{-14300, -7700, 0}) < 2600))) continue;
        s.stand({0, 0, 0}, 0);
        s.wait(2);
        const Vec3 ahead{std::cos(p.facing()), std::sin(p.facing()), 0}, up{0, 0, 45}, side = cross(Vec3{0, 0, 1}, ahead) * 45;
        shot(e.name + "_idle", e.origin + ahead * 130 + side + Vec3{0, 0, 70}, e.origin + up, 60);
        s.face(e, 85);
        s.wait(3.2);
        if (!p.talking()) s.people->use(*s.world), s.wait(1.6);
        shot(e.name + "_talk", s.who.eye, p.head(), 50);
        for (int i = 0; i < 3 && asked; ++i) {
            s.wait(1.1);
            shot(e.name + "_talk" + std::to_string(i + 2), s.who.eye, p.head(), 50);
        }
        std::printf("%s: %s, %s, talking %d\n", e.name.c_str(), p.pose().c_str(), p.clipName().c_str(), p.talking());
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    const std::vector<std::string> args(argv + 1, argv + argc);
    if (args.size() < 2) return std::fputs(kUsage, stderr), 2;
    std::string error;
    if (args[1] == "info" && args.size() > 2) {
        std::vector<uint8_t> bytes;
        SaveInfo info;
        if (!readSaveFile(args[2], bytes, error) || !Story::readInfo(bytes, info, error)) return std::printf("%s\n", error.c_str()), 1;
        std::printf("%s, %.0f s played, job %s\n", info.map.c_str(), info.playSeconds, info.jobKey.c_str());
        return 0;
    }
    Data data;
    if (!data.open(args[0], error)) return std::printf("%s\n", error.c_str()), 1;
    if (args[1] == "loop" && args.size() > 2) return loop(data, args[2]);
    if (args[1] == "people") return people(data);
    if ((args[1] == "shots" || args[1] == "later") && args.size() > 2) return shots(data, args[0], args[2], args[1] == "later", {args.begin() + 3, args.end()});
    return std::fputs(kUsage, stderr), 2;
}
