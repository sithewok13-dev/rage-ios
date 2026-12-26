// Runs the logic of a level from the command line, without drawing. Run without arguments for help.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "engine/formats/level.h"
#include "engine/formats/rage_level.h"
#include "engine/game/world/entities.h"
#include "engine/game/world/entities_regime.h"
#include "engine/game/world/game_level.h"
#include "engine/game/world/script_machine.h"

using namespace rage;
using namespace rage::game;

namespace {

int usage() {
    std::fputs(
        "rage_world_run ROOT MAP [options] [commands]   run a level, MAP as in game/wasteland1/wellspring\n"
        "rage_world_run ROOT --survey                   load every map and check inheritance\n"
        "rage_world_run ROOT MAP --cores                destroy each energy core in a fresh level and say what it switches\n"
        "rage_world_run ROOT MAP --scripts              set off all that the level's script has, and list what nobody could do\n"
        "options:\n"
        "  --trace         print each activation\n"
        "  --layers-now    let jobs change layers at once\n"
        "  --layer NAME    start with these layers instead of the map's own (repeatable)\n"
        "commands, carried out in order:\n"
        "  spawn START     put the player at an idPlayerStart\n"
        "  touch NAME      stand in the middle of a trigger for a tenth of a second, then step out\n"
        "  at X Y Z        move the player\n"
        "  kill NAME       hurt a character until it dies; complains if it cannot be hurt\n"
        "  shoot NAME      do 1000 damage to a thing that is no character\n"
        "  fight SECONDS   wait, and kill every enemy 2.5 seconds after it has come\n"
        "  bring NAME VOLUME  put somebody into a trigger volume\n"
        "  use NAME        press use on an entity\n"
        "  trigger NAME    activate an entity, as an animation event would\n"
        "  done NAME       report the end of a camera's cinematic\n"
        "  wait SECONDS\n"
        "  job JOB STATE   stop with an error unless the job is in that state\n"
        "  note NOTE / nonote NOTE      the same for a note being active or not\n"
        "  hidden NAME / shown NAME     the same for an entity\n",
        stderr);
    return 2;
}

int fail(const std::string& error) {
    std::fprintf(stderr, "error: %s\n", error.c_str());
    return 1;
}

std::string nameOf(World& w, EntityId id) {
    const Entity* e = w.get(id);
    return e ? e->name : "-";
}

void print(World& w) {
    for (const Event& e : w.takeEvents()) {
        std::printf("%8.2f  %-17s", double(e.tick) / kTicksPerSecond, eventName(e.type));
        if (const Entity* s = w.get(e.entity)) std::printf(" %s (%s)", s->name.c_str(), s->className.c_str());
        if (e.other != kNoEntity) std::printf(" by %s", nameOf(w, e.other).c_str());
        if (!e.text.empty()) std::printf(" %s", e.text.c_str());
        if (!e.text2.empty()) std::printf(" %s", e.text2.c_str());
        if (e.value != 0) std::printf(" %g", double(e.value));
        std::putchar('\n');
    }
}

void run(World& w, double seconds) {
    for (uint64_t n = ticksFor(seconds); n; --n) {
        w.step();
        print(w);
    }
}

int commands(World& w, int argc, char** argv) {
    for (int i = 0; i < argc;) {
        const std::string cmd = argv[i++];
        const int needs = cmd == "at" ? 3 : cmd == "job" || cmd == "bring" ? 2 : 1;
        if (argc - i < needs) return usage();
        const std::string arg = argv[i];
        std::printf("> %s %s%s%s\n", cmd.c_str(), arg.c_str(), needs > 1 ? " " : "", needs > 1 ? argv[i + 1] : "");
        Entity* e = w.find(arg);
        Entity* player = w.get(w.player());
        if (cmd == "spawn") {
            if (w.spawnPlayer(arg) == kNoEntity) return fail("no such player start");
            run(w, 0.1);
        } else if (cmd == "wait") {
            run(w, std::strtod(arg.c_str(), nullptr));
        } else if (cmd == "fight") {
            std::map<EntityId, uint64_t> since;
            for (uint64_t n = ticksFor(std::strtod(arg.c_str(), nullptr)); n; --n) {
                std::vector<EntityId> due;
                for (const Entity& a : w.entities())
                    if (a.present() && a.actor && a.actor->kind == ActorKind::Ai && !a.actor->dead && !a.actor->unhurt && w.tick() - since.try_emplace(a.id, w.tick()).first->second > 150) due.push_back(a.id);
                for (EntityId id : due) w.damage(id, 1e6f, w.player());
                w.step();
                print(w);
            }
        } else if (cmd == "job") {
            const std::string now = jobStateName(w.jobs().state(arg));
            if (now != argv[i + 1]) return fail("the job is " + now);
        } else if (cmd == "note" || cmd == "nonote") {
            bool there = false;
            for (const std::string& n : w.jobs().notes()) there |= sameName(n, arg);
            if (there != (cmd == "note")) return fail(there ? "the note is active" : "the note is not active");
        } else if (!player) {
            return fail("spawn the player first");
        } else if (cmd == "at") {
            w.setTransform(player->id, {std::strtof(argv[i], nullptr), std::strtof(argv[i + 1], nullptr), std::strtof(argv[i + 2], nullptr)}, player->axis);
            run(w, 0.1);
        } else if (!e) {
            return fail(arg + " is not in the level");
        } else if (cmd == "touch") {
            if (!e->clip) return fail("not a trigger volume");
            const Vec3 back = player->origin;
            w.setTransform(player->id, e->clipBounds.center() - player->actor->box.center(), player->axis);
            for (int n = 0; n < 6; ++n) {
                w.step();
                print(w);
            }
            // Unless the trigger sent the player elsewhere, go back so that only this trigger is touched.
            if (length(player->origin + player->actor->box.center() - e->clipBounds.center()) < 1) w.setTransform(player->id, back, player->axis);
        } else if (cmd == "bring") {
            Entity* to = w.find(argv[i + 1]);
            if (!to || !to->clip || !e->actor) return fail("cannot bring that there");
            w.setTransform(e->id, to->clipBounds.center() - e->actor->box.center(), e->axis);
            run(w, 0.1);
        } else if (cmd == "kill") {
            if (!e->actor) return fail("not a character");
            for (int n = 0; n < 1000 && !e->actor->dead; ++n) {
                w.damage(e->id, 17, player->id);
                run(w, 0.25);
            }
            if (!e->actor->dead) return fail(arg + " cannot be hurt" + (e->hidden ? ": it is hidden" : ""));
        } else if (cmd == "shoot") {
            if (!w.strike(e->id, {1000, {}, player->id})) return fail(arg + " does not mind");
            run(w, 0.1);
        } else if (cmd == "use") {
            w.use(e->id, player->id);
            run(w, 0.1);
        } else if (cmd == "trigger") {
            w.activate(e->id, player->id);
            run(w, 0.1);
        } else if (cmd == "done") {
            w.finishCinematic(e->id);
            run(w, 0.1);
        } else if (cmd == "hidden" || cmd == "shown") {
            if (e->hidden != (cmd == "hidden")) return fail(arg + (e->hidden ? " is hidden" : " is shown"));
        } else {
            return usage();
        }
        i += needs;
    }
    return 0;
}

// Values in `f` as sorted "path=value" lines, leaving out what lies beyond a list's num.
void flatten(const Field& f, const std::string& path, std::set<std::string>& out) {
    for (const Field& c : f.children) {
        const std::string p = path + "." + lowerName(c.key);
        if (c.block)
            flatten(c, p, out);
        else
            out.insert(p + "=" + c.value);
    }
}

// Every core that shots can destroy, each in a level of its own with all layers on.
int cores(const GameData& game, const std::string& map) {
    DeclLibrary decls = DeclLibrary::fromGame(game);
    std::vector<std::string> names;
    std::set<std::string> layers;
    int silent = 0;
    for (size_t k = 0; k == 0 || k <= names.size(); ++k) {
        JobLog jobs(decls);
        World w(decls, jobs);
        WorldOptions o;
        std::string error;
        if (k) o.layers = std::vector<std::string>(layers.begin(), layers.end());
        if (!loadLevel(w, game, map, o, error)) return fail(error);
        if (k == 0) {
            for (const Entity& e : w.entities()) {
                layers.insert(e.layers.begin(), e.layers.end());
                if (e.className == "idRegimeTile" && e.fields.boolean("damageable") && e.fields.number("nonEMPDamageScale", 1) > 0) names.push_back(e.name);
            }
            continue;
        }
        w.spawnPlayer();
        for (int i = 0; i < 60; ++i) w.step();
        w.takeEvents();
        const Entity* core = w.find(names[k - 1]);
        if (!core || !core->target) return fail(names[k - 1] + " cannot be hit");
        const Vec3 middle = core->target->bounds(core->origin, core->axis).center();
        const bool hit = w.strikeAlong(middle + Vec3{200, 0, 0}, middle, {1000, {}, w.player()});
        std::string line = names[k - 1] + (hit ? ":" : ": NOT HIT");
        size_t tiles = 0, switched = 0;
        for (int i = 0; i < 30 * kTicksPerSecond; ++i) {
            w.step();
            for (const Event& e : w.takeEvents()) {
                if (e.type != Event::Type::Signal) continue;
                Entity* s = w.get(e.entity);
                if (tileOf(s)) ++tiles;
                else if (laserGateOf(s) || poweredOf(s)) line += " " + s->name + " " + e.text.substr(e.text.find(' ') + 1), ++switched;
            }
        }
        silent += !switched;
        std::printf("%s (%zu tiles)\n", line.c_str(), tiles);
    }
    std::printf("%s: %zu cores, %d switch nothing\n", map.c_str(), names.size(), silent);
    return 0;
}

int scripts(const GameData& game, const std::string& map) {
    std::string error;
    DeclLibrary decls = DeclLibrary::fromGame(game);
    JobLog jobs(decls);
    World w(decls, jobs);
    if (!loadLevel(w, game, map, {}, error)) return fail(error);
    w.spawnPlayer();
    const auto wait = [&](int ticks) {
        for (int i = 0; i < ticks; ++i) w.step(), w.takeEvents();
    };
    wait(300);
    size_t said = 0;
    const auto news = [&](const std::string& after) {
        const std::vector<std::string> all = scriptComplaints(w);
        for (; said < all.size(); ++said) std::printf("%s: %s\n", after.c_str(), all[said].c_str());
    };
    news("the start");
    int n = 0;
    for (EntityId id = 0; size_t(id) < w.entities().size(); ++id) {
        const Entity& e = *w.get(id);
        if (!e.active || !e.script || id == w.player()) continue;
        const std::string name = e.name;
        w.get(w.player())->actor->unhurt = true;
        w.activate(id, w.player()), wait(90);
        if (w.get(id)->active) w.use(id, w.player()), wait(90);
        news(name), ++n;
    }
    wait(3600);
    news("a minute later");
    std::printf("%s: %d things with a script set off, %zu complaints\n", map.c_str(), n, said);
    return 0;
}

int survey(const GameData& game) {
    size_t entities = 0, changed = 0, volumes = 0, noVolume = 0, boxOnly = 0;
    std::map<std::string, size_t> unhandled;
    const ClipSource clips = clipsFromGame(game);
    for (const std::string& map : rageMaps(game)) {
        std::vector<uint8_t> bytes;
        std::string error;
        if (!game.readFile(entitiesPath(map), bytes, error)) continue;
        const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        DeclLibrary decls = DeclLibrary::fromGame(game);
        EntityFile file;
        size_t differ = 0;
        std::string sample;
        if (!parseEntities(text, file, error, [&](const LevelEntity& e, const DeclNode* edit) {
                const Field own = fieldsFrom(edit);
                std::set<std::string> a, b;
                flatten(own, "", a);
                flatten(decls.withInherited(e.inherit, own), "", b);
                if (a == b) return;
                ++differ;
                for (const std::string& s : b)
                    if (sample.empty() && !a.count(s)) sample = e.name + s;
            }))
            return fail(map + ": " + error);
        JobLog jobs(decls);
        World w(decls, jobs);
        const auto t0 = std::chrono::steady_clock::now();
        if (!loadLevel(w, game, map, {}, error)) return fail(map + ": " + error);
        const auto t1 = std::chrono::steady_clock::now();
        const size_t loaded = w.entities().size();
        w.spawnPlayer();
        for (int i = 0; i < 600; ++i) {
            w.step();
            for (const Event& e : w.takeEvents())
                if (e.type == Event::Type::Unhandled) ++unhandled[e.text];
        }
        const auto t2 = std::chrono::steady_clock::now();
        size_t active = 0;
        for (const Entity& e : w.entities()) {
            active += e.active;
            if (e.className != "idTrigger" && e.className != "idTrigger_Hurt") continue;
            ClipVolume v;
            if (!clips(lowerName(e.fields.text("clipModelInfo.clipModelName")), v))
                ++noVolume;
            else
                ++volumes, boxOnly += v.pieces.size() == 1 && v.pieces[0].planes.empty();
        }
        using Ms = std::chrono::duration<double, std::milli>;
        std::printf("%-40s %5zu entities %5zu active  %4zu changed by inheriting  %4zu dangling  load %4.0f ms  step %.3f ms%s%s\n",
                    map.c_str(), loaded, active, differ, w.danglingTargets().size(), Ms(t1 - t0).count(), Ms(t2 - t1).count() / 600,
                    sample.empty() ? "" : "  e.g. ", sample.c_str());
    for (const std::string& p : decls.problems()) std::printf("    %s\n", p.c_str());
        entities += loaded;
        changed += differ;
    }
    std::printf("%zu entities, %zu changed by inheriting; trigger volumes: %zu read (%zu of them just a box), %zu missing\n", entities,
                changed, volumes, boxOnly, noVolume);
    for (const auto& [name, n] : unhandled) std::printf("  activated without behaviour: %s %zu\n", name.c_str(), n);
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return usage();
    GameData game;
    std::string error;
    if (!game.open(argv[1], GameData::Mode::SinglePlayer, error)) return fail(error);
    if (!std::strcmp(argv[2], "--survey")) return survey(game);
    if (argc == 4 && !std::strcmp(argv[3], "--scripts")) return scripts(game, argv[2]);
    if (argc == 4 && !std::strcmp(argv[3], "--cores")) return cores(game, argv[2]);

    WorldOptions options;
    int i = 3;
    for (; i < argc && !std::strncmp(argv[i], "--", 2); ++i) {
        if (!std::strcmp(argv[i], "--trace")) {
            options.trace = true;
        } else if (!std::strcmp(argv[i], "--layers-now")) {
            options.jobLayersNow = true;
        } else if (!std::strcmp(argv[i], "--layer") && i + 1 < argc) {
            if (!options.layers) options.layers.emplace();
            options.layers->push_back(argv[++i]);
        } else {
            return usage();
        }
    }
    DeclLibrary decls = DeclLibrary::fromGame(game);
    JobLog jobs(decls);
    World world(decls, jobs);
    if (!loadLevel(world, game, argv[2], options, error)) return fail(error);
    if (std::vector<uint8_t> script; runsLevelScript(argv[2]) && game.readFile("maps/" + std::string(argv[2]) + ".script", script, error)) {
        ScriptProgram program;
        program.read({reinterpret_cast<const char*>(script.data()), script.size()});
        for (const std::string& p : program.problems()) std::printf("script: %s\n", p.c_str());
    }
    size_t active = 0;
    for (const Entity& e : world.entities()) active += e.active;
    std::printf("%s: %zu entities, %zu active\n", argv[2], world.entities().size(), active);
    world.takeEvents();  // the sounds that start with the level
    const int result = commands(world, argc - i, argv + i);
    std::printf("notes:");
    for (const std::string& n : jobs.notes()) std::printf(" %s [%s]", n.c_str(), jobs.noteText(n).c_str());
    std::putchar('\n');
    for (const std::string& c : scriptComplaints(world)) std::printf("script: %s\n", c.c_str());
    for (const std::string& p : decls.problems()) std::printf("problem: %s\n", p.c_str());
    return result;
}
