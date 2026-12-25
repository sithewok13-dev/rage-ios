// Plays a level without a screen: a script says what the player does, and pictures can be taken on the way.
//
//   rage_play GAMEDIR LEVEL [options] COMMAND...
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>

#include "engine/game/play/cli/bot.h"
#include "engine/game/play/game_sound.h"
#include "engine/render/preview/software_renderer.h"

using namespace rage;
using namespace rage::game;

namespace {

const char* kUsage =
    "usage: rage_play GAMEDIR LEVEL [options] COMMAND...\n"
    "  LEVEL is an id such as sp:game/wasteland1/ghost_hideout\n"
    "options\n"
    "  --out DIR      where pictures go (default .)\n"
    "  --size WxH     of pictures (default 960x540)\n"
    "  --seed N       of everything random\n"
    "  --damage F     factor on what the player takes\n"
    "  --assist DEG   aim assist\n"
    "  --log          print what happens in the level\n"
    "  --film SECONDS a picture every so often, film_0000.png and so on\n"
    "  --wav FILE     what it sounds like\n"
    "commands\n"
    "  wait SECONDS                do nothing\n"
    "  move FORWARD RIGHT SECONDS  the stick, -1 to 1\n"
    "  sprint|crouch|aim on|off    held from here on\n"
    "  turn YAW PITCH              degrees; left and up are positive\n"
    "  look YAW PITCH              the same, absolute\n"
    "  face ENTITY                 look at it\n"
    "  fire N | jump | reload | use | heal | melee | throw | ammo\n"
    "  burst SECONDS               keeps the trigger down\n"
    "  give ITEM [N]               \"weapon/regimeshotgun\", \"throwable/wingstick\"\n"
    "  weapon NAME|next            and waits until it is in the hands\n"
    "  place X Y Z YAW             put the player somewhere\n"
    "  go ENTITY|X,Y,Z [SECONDS]   the bot walks there and fights on the way\n"
    "  touch ENTITY [SECONDS]      the bot walks into a trigger\n"
    "  run ENTITY|X,Y,Z [SECONDS]  the same without fighting\n"
    "  hunt [SECONDS]              the bot goes after everyone who is there\n"
    "  near ENTITY DISTANCE        put the player in front of it, looking at it\n"
    "  hold SECONDS                the bot defends itself\n"
    "  shot NAME                   save NAME.png\n"
    "  shotof ENTITY NAME [ANGLE DISTANCE]   the same, of somebody; degrees from its front\n"
    "  layer NAME                  put a layer on\n"
    "  show ENTITY                 as if the level showed it\n"
    "  until TEXT [SECONDS]        do nothing until a line with it turns up in the log\n"
    "  state                       print health, ammunition, mission and bandits\n"
    "  expect job NAME STATE | alive | dead | kills N | phase NAME   fail unless it is so\n";

class Session {
public:
    std::string gameDir, level, out = ".", wav;
    uint32_t width = 960, height = 540;
    GameOptions options;
    float filmEvery = 0;

    bool open(std::string& error) {
        auto now = [] { return std::chrono::steady_clock::now(); };
        const auto t0 = now();
        if (!loadGameAssets(gameDir, mapOfLevel(level), assets, error)) return false;
        const auto t1 = now();
        if (pictures) {
            LevelRegistry registry;
            LoadOptions load;
            assets.addTo(load);
            const LevelRegistry::Entry* entry = nullptr;
            const std::vector<LevelRegistry::Entry> list = registry.list(gameDir);
            for (const LevelRegistry::Entry& e : list)
                if (e.info.id == level) entry = &e;
            if (!entry) return error = "no such level: " + level, false;
            if (!LevelRegistry::load(*entry, gameDir, load, scene, error)) return false;
            assets.bind(scene);
            finalize(scene);
            if (!validate(scene, &error)) return false;
            pages = std::make_unique<SoftwarePages>(scene, 2);
        }
        const auto t2 = now();
        game = std::make_unique<Game>(assets);
        options.trace = true;
        if (!game->start(options, error)) return false;
        bot = std::make_unique<Bot>(*game);
        if (!wav.empty()) sound = std::make_unique<GameSound>(assets), sound->begin(*game);
        std::printf("loaded: game %.1f s, level %.1f s, start %.2f s; %zu models, %zu moving solids\n", std::chrono::duration<double>(t1 - t0).count(),
                    std::chrono::duration<double>(t2 - t1).count(), std::chrono::duration<double>(now() - t2).count(), assets.models.size(), game->solids().movingCount());
        flush();
        return true;
    }

    void step(GameInput in) {
        in.sprint |= sprint, in.crouch |= crouch, in.aim |= aim;
        const auto t = std::chrono::steady_clock::now();
        game->step(in);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
        total += ms, ++steps, worst = std::max(worst, ms);
        flush();
        if (sound) {
            sound->update(1.0f / kTicksPerSecond, *game);
            float left[800], right[800];
            sound->mixer().render(left, right, 800);
            for (int k = 0; k < 800; ++k) samples.push_back(left[k]), samples.push_back(right[k]);
        } else {
            game->takeSounds();
        }
        if (filmEvery > 0 && game->seconds() >= nextFilm) {
            char name[32];
            std::snprintf(name, sizeof name, "film_%04d", filmed++);
            nextFilm = game->seconds() + filmEvery;
            shot(name);
        }
    }

    void shot(const std::string& name) { shot(name, nullptr); }
    void shot(const std::string& name, const GameView* from) {
        if (!pictures) return;
        const GameView v = from ? *from : game->view();
        game->draw(frame);
        if (from) frame.viewModel.clear();
        RenderParams p;
        p.width = width, p.height = height;
        p.threads = 2;
        p.eye = v.eye;
        p.view = viewFromAngles(v.eye, v.yaw, v.pitch);
        p.fovY = v.fovY;
        p.nearPlane = 0.05f * assets.unitsPerMeter;
        p.dynamic = &frame;
        const PageStreamer::View view = streamingView(p);
        DynamicDraws draws;
        draws.build(scene);
        draws.cull(frame, perspectiveReversedInfinite(p.fovY, float(width) / float(height), p.nearPlane) * p.view, p.eye);
        const std::vector<PagePlan::Dynamic> moving = streamedMeshes(frame, draws, p.eye);
        for (int i = 0; i < 4; ++i) pages->update(view, moving);
        Image image = renderSoftware(scene, p, nullptr, pages.get());
        const float fade = game->hud().fade;
        if (fade > 0)
            for (size_t i = 0; i < image.rgba.size(); ++i)
                if (i % 4 != 3) image.rgba[i] = uint8_t(float(image.rgba[i]) * (1 - fade));
        const std::string path = out + "/" + name + ".png";
        if (!writePng(path, image)) std::printf("could not write %s\n", path.c_str());
    }

    void state() {
        const HudState h = game->hud();
        const Vec3 p = game->playerFeet();
        std::printf("%8.2f  state %s health %.0f ammo %d/%d kills %d at (%.0f %.0f %.0f) yaw %.0f objective \"%s\"%s\n", game->seconds(), phaseName(game->phase()), double(h.health),
                    h.clip, h.reserve, h.kills, double(p.x), double(p.y), double(p.z), double(game->yaw() * 180 / kPi), h.objective.c_str(), h.prompt.empty() ? "" : (" prompt " + h.prompt).c_str());
        std::printf("          %s%s%s, %d of %s, money %d\n", h.weapon.c_str(), h.ammo.empty() ? "" : " with ", h.ammo.c_str(), h.throwables, h.throwable.empty() ? "nothing to throw" : h.throwable.c_str(), h.money);
        for (const auto& b : game->bandits()) {
            const Entity* e = game->world().get(b->entity());
            if (!e || !e->present() || b->dead()) continue;
            std::printf("          %s %s health %.0f at (%.0f %.0f %.0f), %.0f away\n", e->name.c_str(), stateName(b->state()), double(e->actor->health), double(b->feet().x), double(b->feet().y),
                        double(b->feet().z), double(length(b->feet() - p)));
        }
    }

    // Writes 16-bit stereo.
    void saveSound() {
        if (wav.empty()) return;
        std::ofstream f(wav, std::ios::binary);
        auto u32 = [&](uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
        auto u16 = [&](uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
        const uint32_t bytes = uint32_t(samples.size() * 2);
        f << "RIFF", u32(36 + bytes), f << "WAVEfmt ", u32(16), u16(1), u16(2), u32(48000), u32(192000), u16(4), u16(16), f << "data", u32(bytes);
        for (float s : samples) u16(uint16_t(int16_t(clampf(s, -1, 1) * 32767)));
    }

    std::unique_ptr<Game> game;
    std::unique_ptr<Bot> bot;
    bool sprint = false, crouch = false, aim = false, pictures = true, log = false;
    std::string waitingFor;  // cleared when it was logged
    double total = 0, worst = 0;
    size_t steps = 0;

private:
    void flush() {
        for (const std::string& l : game->takeLog()) {
            if (log) std::printf("%s\n", l.c_str());
            if (!waitingFor.empty() && l.find(waitingFor) != std::string::npos) waitingFor.clear();
        }
    }

    GameAssets assets;
    Scene scene;
    std::unique_ptr<SoftwarePages> pages;
    std::unique_ptr<GameSound> sound;
    std::vector<float> samples;
    DynamicFrame frame;
    double nextFilm = 0;
    int filmed = 0;
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return std::fputs(kUsage, stderr), 2;
    Session s;
    s.gameDir = argv[1], s.level = argv[2];
    int i = 3;
    for (; i < argc && !std::strncmp(argv[i], "--", 2); ++i) {
        const std::string o = argv[i];
        auto next = [&] { return i + 1 < argc ? argv[++i] : ""; };
        if (o == "--out") s.out = next();
        else if (o == "--size") {
            const char* v = next();
            unsigned w = 0, h = 0;
            if (std::sscanf(v, "%ux%u", &w, &h) != 2 || w < 16 || h < 16 || w > 4096 || h > 4096) return std::fputs(kUsage, stderr), 2;
            s.width = w, s.height = h;
        } else if (o == "--seed") s.options.seed = uint32_t(std::atoi(next()));
        else if (o == "--damage") s.options.damageToPlayer = float(std::atof(next()));
        else if (o == "--assist") s.options.aimAssist = radians(float(std::atof(next())));
        else if (o == "--log") s.log = true;
        else if (o == "--film") s.filmEvery = float(std::atof(next()));
        else if (o == "--wav") s.wav = next();
        else return std::fputs(kUsage, stderr), 2;
    }
    s.pictures = s.filmEvery > 0;
    for (int k = i; k < argc; ++k) s.pictures |= !std::strcmp(argv[k], "shot") || !std::strcmp(argv[k], "shotof");
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::string error;
    if (!s.open(error)) return std::fprintf(stderr, "%s\n", error.c_str()), 1;
    Game& g = *s.game;
    int failures = 0;

    auto word = [&] { return std::string(i < argc ? argv[i++] : ""); };
    auto number = [&](float fallback) {
        if (i >= argc) return fallback;
        char* end = nullptr;
        const float v = std::strtof(argv[i], &end);
        if (end == argv[i] || *end) return fallback;
        ++i;
        return v;
    };
    auto run = [&](float seconds, const GameInput& in) {
        for (int n = int(seconds * kTicksPerSecond + 0.5f); n > 0; --n) s.step(in);
    };
    auto press = [&](bool GameInput::*button) {
        GameInput in;
        in.*button = true;
        run(0.1f, in);
        run(0.05f, {});
    };
    auto place = [&](const std::string& name, Vec3& p) {
        float x, y, z;
        if (std::sscanf(name.c_str(), "%f,%f,%f", &x, &y, &z) == 3) return p = {x, y, z}, true;
        for (const Entity& e : g.world().entities())
            if (sameName(e.name, name)) return p = e.clip && e.clipBounds.valid() ? Vec3{e.clipBounds.center().x, e.clipBounds.center().y, e.clipBounds.min.z} : e.origin, true;
        return false;
    };
    auto fail = [&](const std::string& what) {
        std::printf("%8.2f  FAILED %s\n", g.seconds(), what.c_str());
        ++failures;
    };

    while (i < argc) {
        const std::string c = word();
        if (c == "wait") {
            run(number(1), {});
        } else if (c == "move") {
            GameInput in;
            in.forward = number(0), in.right = number(0);
            run(number(1), in);
        } else if (c == "sprint" || c == "crouch" || c == "aim") {
            (c == "sprint" ? s.sprint : c == "crouch" ? s.crouch : s.aim) = word() == "on";
        } else if (c == "turn" || c == "look" || c == "face") {
            float yaw, pitch;
            if (c == "face") {
                Vec3 p;
                const std::string name = word();
                if (!place(name, p)) fail("face");
                for (const auto& b : g.bandits())
                    if (const Entity* e = g.world().get(b->entity()); e && sameName(e->name, name)) p = b->chest();
                const Vec3 d = p - g.playerEye();
                yaw = std::atan2(d.y, d.x) - g.yaw(), pitch = std::atan2(d.z, length(Vec3{d.x, d.y, 0})) - g.pitch();
            } else {
                yaw = radians(number(0)) - (c == "look" ? g.yaw() : 0), pitch = radians(number(0)) - (c == "look" ? g.pitch() : 0);
            }
            GameInput in;
            in.yaw = std::remainder(yaw, 2 * kPi), in.pitch = pitch;
            s.step(in);
        } else if (c == "fire") {
            for (int n = int(number(1)); n > 0; --n) press(&GameInput::fire), run(0.12f, {});
        } else if (c == "jump") {
            press(&GameInput::jump);
        } else if (c == "reload") {
            press(&GameInput::reload);
        } else if (c == "use") {
            press(&GameInput::use);
        } else if (c == "heal") {
            press(&GameInput::heal);
        } else if (c == "melee") {
            press(&GameInput::melee);
        } else if (c == "throw") {
            press(&GameInput::throwItem);
        } else if (c == "ammo") {
            press(&GameInput::nextAmmo), run(0.8f, {});
        } else if (c == "burst") {
            GameInput in;
            in.fire = true;
            run(number(1), in);
        } else if (c == "give") {
            const std::string item = word();
            if (g.give(item, int(number(1))) <= 0) fail("give " + item);
        } else if (c == "weapon") {
            const std::string name = word();
            if (name == "next") press(&GameInput::nextWeapon);
            else if (!g.selectWeapon(name)) fail("weapon " + name);
            run(1.3f, {});
        } else if (c == "near") {
            const std::string name = word();
            const float distance = number(150);
            const Entity* e = g.world().find(name);
            if (!e) {
                fail("near " + name);
                continue;
            }
            const Vec3 front = e->axis.x;
            Vec3 at = e->origin + front * distance;
            TraceHit up, down;
            Vec3 top = e->origin + Vec3{0, 0, 60};
            if (g.solids().trace(top, top + Vec3{0, 0, 400}, kShotContents, up)) top = up.position - Vec3{0, 0, 10};
            else top.z += 400;
            top.x = at.x, top.y = at.y;
            if (g.solids().trace(top, top - Vec3{0, 0, 2000}, kShotContents, down)) at = down.position + Vec3{0, 0, 4};
            g.placePlayer(at, std::atan2(-front.y, -front.x));
        } else if (c == "place") {
            const float x = number(0), y = number(0), z = number(0);
            g.placePlayer({x, y, z}, radians(number(0)));
        } else if (c == "go" || c == "run" || c == "touch") {
            const std::string name = word();
            const float limit = number(120);
            Vec3 p;
            if (!place(name, p)) {
                fail(c + " " + name + ": no such place");
                continue;
            }
            const double end = g.seconds() + double(limit);
            auto there = [&] {
                if (c != "touch") return s.bot->arrived(p);
                for (const Entity& e : g.world().entities())
                    if (sameName(e.name, name) && e.clip) {
                        const Vec3 f = g.playerFeet();
                        return !e.present() || e.clip->touches(e.origin, e.axis, {f - Vec3{16, 16, 0}, f + Vec3{16, 16, 88}});
                    }
                return s.bot->arrived(p);
            };
            while (!there() && g.seconds() < end) s.step(s.bot->toward(p, c != "run"));
            s.step({});
            if (!there()) fail(c + " " + name + (s.bot->noWay() ? ": no way there" : ": did not arrive")), s.state();
        } else if (c == "hunt") {
            const double end = g.seconds() + double(number(120));
            Bandit* b;
            double reachable = g.seconds();
            while ((b = s.bot->nearest(false)) && g.seconds() < end && g.seconds() - reachable < 6) {
                s.step(s.bot->toward(b->feet()));
                if (!s.bot->noWay()) reachable = g.seconds();
            }
            if (s.bot->nearest(false)) std::printf("%8.2f  hunt: someone is left\n", g.seconds());
        } else if (c == "hold") {
            const double end = g.seconds() + double(number(5));
            while (g.seconds() < end) s.step(s.bot->stay());
        } else if (c == "shot") {
            s.shot(word());
        } else if (c == "shotof") {
            const std::string who = word(), name = word();
            const float angle = radians(number(30)), distance = number(170);
            const Entity* e = g.world().find(who);
            if (!e) {
                fail("shotof " + who);
                continue;
            }
            GameView v;
            const float yaw = std::atan2(e->axis.x.y, e->axis.x.x) + angle;
            v.eye = e->origin + Vec3{std::cos(yaw) * distance, std::sin(yaw) * distance, 75};
            v.yaw = yaw + kPi, v.pitch = -0.12f;
            s.shot(name, &v);
        } else if (c == "layer") {
            g.world().changeLayers({}, {word()});
            s.step({});
        } else if (c == "show") {
            const std::string who = word();
            if (const Entity* e = g.world().find(who)) g.world().setHidden(e->id, false);
            else fail("show " + who);
            s.step({});
        } else if (c == "until") {
            s.waitingFor = word();
            const double end = g.seconds() + double(number(20));
            while (!s.waitingFor.empty() && g.seconds() < end) s.step({});
            if (!s.waitingFor.empty()) fail("until " + s.waitingFor);
            s.waitingFor.clear();
        } else if (c == "state") {
            s.state();
        } else if (c == "expect") {
            const std::string what = word();
            if (what == "job") {
                const std::string job = word(), state = word(), is = jobStateName(g.world().jobs().state(job));
                if (is != state) fail("expect job " + job + " " + state + ", is " + is);
            } else if (what == "alive" || what == "dead") {
                if (g.playerAlive() != (what == "alive")) fail("expect " + what);
            } else if (what == "kills") {
                const int n = int(number(0));
                if (g.hud().kills < n) fail("expect kills");
            } else if (what == "phase") {
                const std::string p = word();
                if (p != phaseName(g.phase())) fail("expect phase " + p + ", is " + phaseName(g.phase()));
            } else {
                return std::fputs(kUsage, stderr), 2;
            }
        } else {
            return std::fputs(kUsage, stderr), 2;
        }
    }
    s.state();
    s.saveSound();
    std::printf("%zu steps, %.3f ms each, worst %.1f ms; %d failures\n", s.steps, s.total / double(std::max<size_t>(1, s.steps)), s.worst, failures);
    return failures ? 1 : 0;
}
