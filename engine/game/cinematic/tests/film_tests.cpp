// Cinematics with made-up clips. Fields are named as the maps write them.
#include <cstring>

#include "engine/game/cinematic/actors.h"
#include "engine/game/cinematic/music_cues.h"
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

// A clip for two joints: the second turns by `turn` and goes evenly from `a` to `b`. See md6_anim.cpp for the layout.
std::shared_ptr<const AnimClip> makeClip(const std::string& name, int frames, Vec3 a, Vec3 b, Quat turn = {}) {
    std::vector<uint8_t> d(144), out;
    const auto to16 = [](std::vector<uint8_t>& v, uint32_t x) { v.push_back(uint8_t(x >> 8)), v.push_back(uint8_t(x)); };
    const auto f32 = [&](float f) {
        uint32_t u;
        std::memcpy(&u, &f, 4);
        to16(d, u >> 16), to16(d, u);
    };
    const auto vec = [&](Vec3 v) { f32(v.x), f32(v.y), f32(v.z); };
    const auto put = [&](size_t at, size_t v) { d[at] = uint8_t(v >> 8), d[at + 1] = uint8_t(v); };
    const auto align = [&] { d.resize((d.size() + 15) & ~size_t(15)); };
    put(8, size_t(frames)), put(10, 30), put(12, 2);
    const size_t masks = d.size();
    for (uint8_t m : {2, 0, 0, 0, 0, 2}) d.push_back(m);  // constant rotation, scale, translation; the same animated
    for (size_t i = 0; i < 3; ++i) put(18 + 2 * i, masks + i), put(34 + 2 * i, masks + 3 + i);
    put(24, masks + 3), put(40, masks + 6);
    align();
    put(26, d.size());
    turn = normalize(turn);
    const float q[4] = {turn.x, turn.y, turn.z, turn.w};
    int big = 3;
    for (int i = 0; i < 4; ++i)
        if (std::fabs(q[i]) > std::fabs(q[big])) big = i;
    for (int i = 0; i < 3; ++i) {
        const int c = int(std::lround(q[(big + 1 + i) & 3] * (q[big] < 0 ? -1.0f : 1.0f) * 16384 / 0.70710678f)) + 0x4000;
        to16(d, uint32_t(std::min(c, 0x7fff)) | uint32_t(i < 2 ? ((3 - big) >> i) & 1 : 0) << 15);
    }
    align();
    for (size_t at : {28, 30, 32}) put(at, d.size());
    std::vector<uint8_t> body(d.begin() + 48, d.begin() + 48);
    for (size_t k = 0; k < 2; ++k)
        for (size_t i = 0; i < 12; ++i)
            if (i >= 3 && i < 8) put(48 + k * 48 + i * 4, 0x3f80);
    put(14, d.size());
    for (int f = 0; f < frames; ++f) d.push_back(f == frames - 1);
    if (d.size() % 2) d.push_back(0);
    const size_t table = d.size();
    put(16, table);
    for (int i = 0; i < 3; ++i) to16(d, 0);
    align();
    for (int s = 0; s < 2; ++s) {
        const size_t base = d.size();
        const int first = s ? frames - 1 : 0, count = s ? 1 : frames - 1;
        put(table + 2 * size_t(s), base / 16);
        if (s == 0) put(4, base);
        for (int i = 0; i < 17; ++i) to16(d, 0);
        to16(d, uint32_t(first)), to16(d, uint32_t(count));
        for (char c : std::string("_FRAMESET_")) d.push_back(uint8_t(c));
        const auto offset = [&](size_t field) { put(base + field, d.size() - base); };
        for (size_t field : {0, 2, 4}) offset(field);
        vec(s ? b : a);
        align();
        for (size_t field : {6, 8, 10, 12, 14, 16, 18, 20}) offset(field);
        d.resize(d.size() + size_t(count + 7) / 8);  // no keys in between
        align();
        put(base + 32, d.size() - base);
    }
    put(table + 4, d.size() / 16);
    put(2, d.size());
    const auto to32 = [&](uint32_t v) { to16(out, v >> 16), to16(out, v & 0xffff); };
    to32(0x1636414d), to32(0), to32(0xffffffff);
    out.push_back(uint8_t(name.size())), out.resize(out.size() + 3);
    out.insert(out.end(), name.begin(), name.end());
    for (int i = 0; i < 12; ++i) to16(out, 0);
    to32(uint32_t(d.size()));
    out.insert(out.end(), d.begin(), d.end());
    to16(out, 0);
    auto clip = std::make_shared<AnimClip>();
    std::string error;
    if (!clip->parse(out, error)) std::printf("%s: %s\n", name.c_str(), error.c_str());
    return clip;
}

AnimEvent happening(const char* type, int frame, std::vector<std::string> values = {}) {
    AnimEvent e;
    e.type = type, e.frame = frame;
    for (std::string& v : values) e.parameters.push_back({"string", std::move(v)});
    return e;
}

std::string node(const std::string& name, const std::string& clip, bool loops, const std::string& edges = "") {
    return "node \"" + name + "\" { blendTrees { tree { anims { alias {\nname \"" + clip + "\"\nwrap " + (loops ? "WRAP_REPEAT" : "WRAP_CLAMP") + "\n} } } } edges { " + edges + " } }\n";
}
std::string edge(const std::string& to, int leave, bool fromEnd, int blend) {
    return "edge { toState \"" + to + "\"\nblendParms {\nsourceStartFrame " + std::to_string(leave) + "\nsourceDuration 32767\ndestStartFrame 0\ndestDuration " + std::to_string(blend) + "\n" +
           (fromEnd ? "sourceEndRelative\n" : "") + "} }\n";
}

// A level with a camera of 61 frames along x and a man with a web of three poses.
struct Set : Rig {
    std::map<std::string, std::shared_ptr<const AnimClip>> clips;

    std::shared_ptr<CharacterModel> puppet(const std::string& name, const char* joint) {
        auto m = std::make_shared<CharacterModel>();
        m->def = name, m->meshName = name, m->mesh = 7;
        m->model.skeleton.names = {"origin", joint};
        m->model.skeleton.parents = {-1, 0};
        m->model.skeleton.bind.resize(2);
        m->model.skeleton.inverseBind.resize(2);
        assets.models[name] = m;
        return m;
    }
    Set() {
        const float half = std::sqrt(0.5f);
        clips["fly"] = makeClip("fly", 61, {0, 0, 100}, {60, 0, 100});
        clips["dark"] = makeClip("dark", 61, {0, 0, 100}, {60, 0, 100});
        clips["roll"] = makeClip("roll", 31, {0, 0, 100}, {0, 0, 100}, {half, 0, 0, half});  // a quarter turn about x
        clips["idle"] = makeClip("idle", 2, {0, 0, 0}, {0, 0, 0});
        clips["walk"] = makeClip("walk", 31, {0, 0, 0}, {30, 0, 0});
        clips["end"] = makeClip("end", 2, {100, 0, 0}, {100, 0, 0});
        clips["go"] = makeClip("go", 31, {0, 0, 0}, {0, 0, 0});
        assets.anims = [this](const Md6Def&, const std::string& alias, size_t) {
            const auto it = clips.find(alias);
            return it == clips.end() ? nullptr : it->second;
        };
        auto camera = puppet("camera/default.md6", "camera");
        camera->model.def.events = {{"fly",
                                     {happening("ae_trigger", 60, {"last"}), happening("ae_trigger", 0, {"first"}), happening("ae_trigger", 20, {"middle"}),
                                      happening("ae_cameraFade", 30, {"( 0 0 0 )", "1.0", "0.5"}), happening("ae_cameraLerpToFOV", 0, {"60", "1000"}),
                                      happening("ae_cameraTeleportClientToViewPos", 58), happening("ae_sound", 5, {"engine"})}},
                                    {"dark", {happening("ae_cameraFade", 0, {"( 0 0 0 )", "1.0", "0"}), happening("ae_cameraFade", 15, {"( 0 0 0 )", "0.0", "0.25"})}}};
        auto man = puppet("test/man.md6", "head");
        man->model.def.events = {{"walk", {happening("ae_trigger", 0, {"steps"}), happening("ae_trigger", 15, {"steps"}), happening("ae_trigger", 30, {"steps"}), happening("ae_sound", 10, {"creak"})}}};
        files["animweb/test/web"] = "{ subWebs { subWeb \"a\" {\n" + node("idle", "idle", true, edge("walk", 0, false, 0)) + node("walk", "walk", false, edge("end", 10, true, 10)) + node("end", "end", true) + "} } }";
    }
    static std::string man(const std::string& more = "", const std::string& looks = "") {
        return entity("man", "idAnimated_AnimWeb", at(500, 0, 0) + more + "renderModelInfo = { model = \"test/man.md6\"; " + looks + "} animWebParms = { webDecl = \"test/web\"; initialWebNode = \"test/web/a/idle\"; }") +
               entity("walk", "idTarget_AnimWebChangeStateVia", target("man") + "viaAnimRef = \"test/web/a/walk\"; destAnimRef = \"test/web/a/end\";");
    }
    static std::string camera(const std::string& name, const std::string& clip, const std::string& more = "") {
        return entity(name, "idAnimCamera", at(0, 0, 0) + facing(0, 1) + "renderModelInfo = { model = \"camera/default.md6\"; } animationName = \"" + clip + "\";" + more);
    }
    static std::string counters() {
        std::string s;
        for (const char* n : {"first", "middle", "last", "steps", "after"}) s += entity(n, "idTarget_Count", std::string("repeat = true; call = \"") + n + "\";");
        return s;
    }
    void set(const char* name) { game->world().activateByName(name, game->world().player()); }
    int calls(const std::string& name) const {
        int n = 0;
        for (const std::string& l : log) n += l.find("ScriptCall " + name) != std::string::npos;
        return n;
    }
    // Where the man's head is in the picture that would be drawn now.
    float head() {
        DynamicFrame f;
        game->draw(f);
        for (const DynamicInstance& i : f.world)
            if (i.mesh == 7) return transformPoint(i.transform, transformPoint(reinterpret_cast<const JointMatrix&>(f.joints[i.firstJoint + 1]), {})).x - 500;
        return -1;
    }
};

bool near(float a, float b, float by = 0.02f) { return std::fabs(a - b) <= by; }

}  // namespace

TEST(a_figure_takes_hold_of_something) {
    Set s;
    CharacterModel& man = *s.assets.models.at("test/man.md6");
    man.model.def.tags = {{"", "left_hand", "head", {}}};
    man.model.def.events = {{"walk", {happening("ae_attachEntity", 10, {"stone", "left_hand"}), happening("ae_detachEntity", 18, {"stone"})}}};
    s.start(Set::man() + entity("stone", "idDynamicEntity", at(515, 3, 4)));
    const auto stone = [&] { return s.game->world().find("stone")->origin; };
    s.set("walk");
    s.run(0.3f);
    CHECK(near(stone().x, 515));
    // A frame is a unit; it lies five units ahead of the hand when that closes.
    s.run(0.2f);
    CHECK(stone().x > 517 && stone().x < 522 && near(stone().y, 3) && near(stone().z, 4));
    s.run(0.6f);
    const float left = stone().x;
    CHECK(near(left, 523, 1.1f));
    s.run(1);
    CHECK(near(stone().x, left) && !s.game->world().find("stone")->hidden);
    // Never told to let go of it, he has put it away when he is called again.
    man.model.def.events = {{"walk", {happening("ae_attachEntity", 10, {"stone", "left_hand"})}}};
    s.set("walk");
    s.run(1.5);
    CHECK(!s.game->world().find("stone")->hidden);
    s.set("walk");
    s.run(0.1);
    CHECK(s.game->world().find("stone")->hidden);
}

TEST(looking_along_a_joint) {
    for (const GameView& v : {GameView{{1, 2, 3}, 0.5f, 0.3f, 1, 0}, GameView{{}, -2, -1.2f, 1, 3}, GameView{{}, 3, 1.4f, 1, -1.5f}}) {
        const Mat4 want = viewMatrix(v);
        // The rows of the view are where right, up and back are in the world.
        const Vec3 up{want.at(1, 0), want.at(1, 1), want.at(1, 2)}, ahead{-want.at(2, 0), -want.at(2, 1), -want.at(2, 2)};
        const Mat4 got = viewMatrix(viewAlong(v.eye, ahead, up));
        for (int i = 0; i < 16; ++i) CHECK(near(got.m[i], want.m[i], 1e-3f));
    }
    // Straight down, which way is up decides.
    const Mat4 down = viewMatrix(viewAlong({}, {0, 0, -1}, {1, 0, 0}));
    CHECK(near(down.at(1, 0), 1) && near(down.at(2, 2), 1));
    GameView a, b;
    b.eye = {10, 0, 0}, b.yaw = 1, b.roll = 1, b.fovY = 2;
    CHECK(near(blendViews(a, b, 0).yaw, 0) && near(blendViews(a, b, 1).roll, 1) && near(blendViews(a, b, 0.5f).eye.x, 5));
}

TEST(ramps_go_on_from_where_they_are) {
    Ramp r(1);
    r.go(0, 10, 2);
    CHECK(near(r.at(9), 1) && near(r.at(11), 0.5f) && near(r.at(13), 0));
    r.go(1, 11, 1);
    CHECK(near(r.at(11.5), 0.75f));
    r.go(0.25f, 12, 0);
    CHECK(near(r.at(0), 0.25f));
}

TEST(a_film_that_begins_in_the_black_is_black_from_its_first_picture_on) {
    Set s;
    CHECK(s.start(Set::camera("film", "dark")));
    s.run(0.2);
    s.set("film");
    for (int i = 0; i < 20; ++i) {
        s.run(1 / 60.0);
        CHECK(!s.game->hud().film || s.game->hud().fade == 1);
    }
    CHECK(s.game->hud().film);
    s.run(0.6);
    CHECK(s.game->hud().film && s.game->hud().fade == 0);
}

TEST(a_film_from_start_to_end) {
    Set s;
    CHECK(s.start(Set::counters() + Set::camera("film", "fly", "triggerWhenDone = \"after\";")));
    s.run(0.2);
    s.set("film");
    s.run(1 / 60.0);
    CHECK(s.calls("first") == 0);
    s.run(2 / 60.0);
    CHECK(s.game->phase() == Game::Phase::Cinematic && s.game->hud().film && s.game->hud().prompt == "Skip" && s.calls("first") == 1);
    s.run(0.5, forward());
    // The camera's own x is the world's y here. It has gone 15 frames or 16.
    CHECK(near(s.game->view().eye.y, 15.5f, 0.6f) && near(s.game->view().eye.x, 0) && near(s.game->view().yaw, kPi / 2) && near(s.game->view().eye.z, 100));
    CHECK(s.calls("middle") == 0 && s.game->hud().fade == 0);
    s.run(0.25);
    CHECK(s.calls("middle") == 1);
    s.run(0.5);
    CHECK(near(s.game->hud().fade, 0.5f, 0.1f) && near(s.game->view().fovY, fovFromDegrees(60), 0.001f) && s.calls("last") == 0);
    s.run(0.75);
    CHECK(s.calls("last") == 1 && s.calls("after") == 1 && s.calls("first") == 1 && s.calls("middle") == 1);
    s.run(0.2);
    CHECK(s.game->phase() == Game::Phase::Playing && !s.game->hud().film && s.game->hud().prompt.empty());
    // The player was put where the camera was, and the black goes.
    CHECK(near(s.game->playerFeet().y, 58, 1) && near(s.game->playerFeet().z, 0, 1) && near(s.game->yaw(), kPi / 2));
    CHECK(s.game->hud().fade > 0.3f);
    s.run(1);
    CHECK(s.game->hud().fade == 0);
}

TEST(a_film_that_carries_the_player_away_is_a_way) {
    Set s;
    s.clips["ride"] = makeClip("ride", 61, {0, 0, 100}, {600, 0, 100});
    s.assets.models["camera/default.md6"]->model.def.events.push_back({"ride", {happening("ae_cameraTeleportClientToViewPos", 60)}});
    const std::string grip = "scriptObject = { type = \"grip\"; }";
    CHECK(s.start(entity("here", "idMover", at(10, 0, 0) + grip) + entity("there", "idMover", at(300, 300, 0) + grip) + Set::camera("film", "ride") + Set::camera("short", "fly")));
    const std::vector<World::Passage>& ways = s.game->world().passages();
    CHECK(ways.size() == 1 && ways[0].down && ways[0].lever == s.game->world().find("here")->id && length(ways[0].b - Vec3{0, 600, 0}) < 5);
}

TEST(a_film_is_the_same_at_any_rate_and_when_skipped) {
    std::string ends[4];
    for (int way = 0; way < 4; ++way) {
        Set s;
        CHECK(s.start(Set::counters() + Set::man("flags = { hide = true; }") + entity("reveal", "idTarget_Show", target("man")) +
                      entity("later", "idTarget_Count", "delay = 1.5; " + target("late")) + entity("late", "idTarget_Count", "call = \"late\";") + Set::camera("film", "fly", "triggerWhenDone = \"after\";") +
                      entity("go", "idTarget_Count", "targets = { num = 4; item[0] = \"walk\"; item[1] = \"film\"; item[2] = \"reveal\"; item[3] = \"later\"; }")));
        s.set("go");
        const double rate = way == 1 ? 10 : way == 2 ? 144 : 60;
        double shown = 0;
        for (double t = 0; t < 4; t += 1 / rate) {
            GameInput in;
            in.use = way == 3 && t > 0.6 && t < 0.7;
            s.game->update(float(1 / rate), in);
            shown = s.game->hud().film ? t : shown;
            for (std::string& l : s.game->takeLog()) s.log.push_back(std::move(l));
        }
        CHECK(way == 3 ? shown < 1 : shown > 1.9);
        for (const char* n : {"first", "middle", "last", "after", "late"}) CHECK(s.calls(n) == 1);
        CHECK(s.calls("steps") == 2);  // it leaves for the last pose before frame 30
        for (const Entity& e : s.game->world().entities()) ends[way] += e.name + (e.present() ? "+ " : "- ");
        CHECK(near(s.head(), 100) && near(s.game->playerFeet().y, 58, 1));
    }
    CHECK(ends[0] == ends[1] && ends[0] == ends[2] && ends[0] == ends[3]);
}

TEST(one_film_after_another_and_a_button_held_down) {
    Set s;
    CHECK(s.start(Set::counters() + Set::camera("one", "roll", "triggerWhenDone = \"two\";") + Set::camera("two", "fly")));
    GameInput held;
    held.use = true;
    s.run(0.1, held);
    s.set("one");
    bool gap = false;
    for (int i = 0; i < 100; ++i) s.run(1 / 60.0, held), gap |= i > 2 && !s.game->hud().film;
    // Whoever held it before did not mean the film.
    CHECK(!gap && s.calls("first") == 1 && s.calls("last") == 0);
    s.run(0.1);
    s.run(0.1, held);
    s.run(0.3);
    CHECK(s.calls("last") == 1 && !s.game->hud().film);
}

TEST(a_turned_camera_tilts_the_picture) {
    Set s;
    CHECK(s.start(Set::camera("film", "roll")));
    s.set("film");
    s.run(0.3);
    // The joint is turned to the right about the way it looks.
    CHECK(near(std::fabs(s.game->view().roll), kPi / 2) && near(s.game->view().pitch, 0) && near(s.game->view().yaw, kPi / 2));
}

TEST(a_film_without_its_clip_is_left_to_the_black_picture) {
    Set s;
    CHECK(s.start(Set::counters() + Set::camera("film", "lost", "triggerWhenDone = \"after\";")));
    s.set("film");
    s.run(8);
    CHECK(s.calls("after") == 1 && s.game->phase() == Game::Phase::Playing);
}

TEST(poses_follow_the_web) {
    Set s;
    CHECK(s.start(Set::counters() + Set::man()));
    s.run(0.2);
    CHECK(near(s.head(), 0));
    s.set("walk");
    s.run(1 / 60.0);
    s.run(0.5);
    CHECK(near(s.head(), 15, 0.6f) && s.calls("steps") == 1);
    // Ten frames before its end it begins to turn into the last pose, which takes ten more.
    s.run(0.3);
    const float mixed = s.head();
    CHECK(mixed > 35 && mixed < 90);
    s.run(1);
    CHECK(near(s.head(), 100) && s.calls("steps") == 2);
    s.set("walk");
    s.run(0.2);
    CHECK(s.head() < 100 && s.calls("steps") >= 2);
}

// Whoever stands in a film has a shadow at his feet, a vehicle one between its wheels; who lies there has none.
TEST(the_cast_has_shadows) {
    using Joints = std::vector<std::pair<const char*, Vec3>>;
    const auto shadows = [](const Joints& joints) {
        Set s;
        CharacterModel& m = *s.assets.models.at("test/man.md6");
        Skeleton& k = m.model.skeleton;
        k.names = {"origin", "moved by the clip"}, k.parents = {-1, 0}, k.bind.resize(2);
        for (const auto& [name, where] : joints) {
            k.names.push_back(name), k.parents.push_back(0), k.bind.emplace_back();
            k.bind.back().translation = where;
        }
        k.inverseBind.resize(k.names.size());
        CHECK(s.start(Set::man()));
        s.run(0.2);
        DynamicFrame f;
        s.game->draw(f);
        std::vector<Sprite> out;
        for (const Sprite& sprite : f.sprites)
            if (sprite.shadow) out.push_back(sprite);
        return out;
    };
    const auto man = shadows({{"leftfoot", {20, 8, 4}}, {"rightfoot", {20, -8, 4}}, {"head", {20, 0, 66}}});
    CHECK(man.size() == 1 && near(man[0].position.x, 520) && near(man[0].position.y, 0) && near(man[0].position.z, 0, 0.5f));
    CHECK(shadows({{"leftfoot", {20, 8, 4}}, {"rightfoot", {20, -8, 4}}, {"head", {80, 0, 8}}}).empty());
    CHECK(shadows({{"head", {20, 0, 66}}}).empty());
    const Joints tyres = {{"left_front_tire", {80, 50, 23}}, {"right_front_tire", {80, -50, 23}}, {"left_back_tire", {-80, 50, 23}}, {"right_back_tire", {-80, -50, 23}}};
    const auto car = shadows(tyres);
    CHECK(car.size() == 1 && near(car[0].position.x, 500) && near(car[0].position.z, 0, 0.5f) && car[0].size > man[0].size && length(car[0].stretch) > 1);
    // All wheels in one place, as in a clip that has not begun: no direction, no shadow.
    CHECK(shadows({{"left_front_tire", {}}, {"right_front_tire", {}}, {"left_back_tire", {}}, {"right_back_tire", {}}}).empty());
}

TEST(figures_may_be_small) {
    Set s;
    CHECK(s.start(Set::counters() + Set::man("", "scale = { x = 0.2; y = 0.2; z = 0.2; } ")));
    s.run(0.2);
    s.set("walk");
    s.run(3);
    CHECK(near(s.head(), 20));  // 100 of his own
}

TEST(poses_can_be_held_and_are_saved) {
    const std::string level = Set::counters() + Set::man() + entity("hold", "idTarget_AnimWebPause", target("man")) + entity("on", "idTarget_AnimWebUnpause", target("man"));
    Set s;
    Story story(*s.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o;
    o.story = &story;
    CHECK(s.start(level, o));
    s.set("walk");
    s.run(0.4);
    s.set("hold");
    s.run(0.1);
    const float there = s.head();
    s.run(1);
    CHECK(near(s.head(), there) && there > 5 && there < 20);
    const std::vector<uint8_t> state = s.game->world().saveState();
    JobLog jobs(*s.assets.decls);
    World again(*s.assets.decls, jobs);
    registerCinematicClasses(again);
    WorldOptions w;
    w.state = &state, w.resume = true;
    CHECK(again.load(s.assets.entities, "game/test", s.assets.volumes, w, s.error) && again.stateProblem().empty());
    const PosedLogic *was = posedOf(s.game->world().find("man")), *is = posedOf(again.find("man"));
    CHECK(was && is && is->to == "test/web/a/end" && near(float(was->seconds(s.game->world())), float(is->seconds(again)), 0.001f));
    s.set("on");
    s.run(0.2);
    CHECK(s.head() > there + 3);
}

// In the dam a clip blows up the door that the player has to go through, and that comes only once.
TEST(what_a_clip_sets_off_comes_once_whenever_it_is_saved) {
    for (int ticks = 1; ticks < 45; ++ticks) {
        Set s;
        // At each frame up to where it goes over into the next one.
        AnimEvents all{"walk", {}};
        for (int f = 0; f < 20; ++f) all.events.push_back(happening("ae_trigger", f, {"steps"}));
        s.puppet("test/man.md6", "head")->model.def.events = {all};
        Story story(*s.assets.decls);
        story.newGame("game/test", "start");
        GameOptions o;
        o.story = &story;
        CHECK(s.start(Set::counters() + Set::man(), o));
        s.run(0.2);
        s.set("walk");
        s.run(ticks / 60.0);
        const std::vector<uint8_t> file = story.save(s.game->world());
        Story again(*s.assets.decls);
        CHECK(again.load(file, s.error));
        o.story = &again;
        CHECK(s.start(Set::counters() + Set::man(), o));
        s.run(1.5);
        CHECK(s.calls("steps") == 20);
    }
}

TEST(clips_that_carry_their_actor_away) {
    // Both clips move the joint only, so give the walk to the root: the pose starts over where the first one ended.
    Set s;
    s.files["animweb/test/web"] = "{ subWebs { subWeb \"a\" {\n" + node("idle", "idle", true, edge("walk", 0, false, 0)) + node("walk", "walk", false) + node("end", "idle", true) + "} } }";
    CHECK(s.start(Set::counters() + Set::man("applyAnimDelta = true;")));
    s.set("walk");
    s.run(3);
    const PosedLogic* p = posedOf(s.game->world().find("man"));
    CHECK(p && p->over && near(p->baseAt.x, 0) && near(s.head(), 0));
}

TEST(a_sequence_runs_once) {
    Set s;
    CHECK(s.start(Set::counters() + Set::man() +
                  entity("crash", "idMinigameMutantController", target("man") + "animSequence = { num = 2; item[0] = { destNode = \"test/web/a/idle\"; duration = -1; } item[1] = { destNode = \"test/web/a/walk\"; } } loopSequence = false;")));
    s.set("crash");
    s.run(2);
    CHECK(near(s.head(), 30) && s.calls("steps") == 3);
    s.set("crash");
    s.run(2);
    CHECK(s.calls("steps") == 3);
}

namespace {
std::string path(const std::string& name, const std::string& type, std::vector<Vec3> points) {
    std::string s = type + "controlPoints = { num = " + std::to_string(points.size()) + ";";
    for (size_t i = 0; i < points.size(); ++i)
        s += " item[" + std::to_string(i) + "] = { x = " + std::to_string(points[i].x) + "; y = " + std::to_string(points[i].y) + "; z = " + std::to_string(points[i].z) + "; }";
    return entity(name, "idSplinePath", s + " }");
}
const char* const kCues =
    "triggers = { num = 2;"
    " item[0] = { title = \"black\"; movement = { moveTime = 0; } fade = { transTime = 0.1; } }"
    " item[1] = { movement = { moveType = \"CAM_MOVE_SPLINE\"; spline = { path = \"way\"; } moveTime = 2; }"
    " focus = { focusType = \"CAM_FOCUS_SPLINE\"; spline = { path = \"seen\"; } splineTime = 4; } fade = { color = { a = 0; } transTime = 1; }"
    " activate = { entity = { num = 1; item[0] = \"first\"; } } } }";
}  // namespace

TEST(a_camera_along_splines) {
    Set s;
    const std::string way = path("way", "", {{0, 0, 200}, {50, 0, 200}, {100, 0, 200}}), seen = path("seen", "type = \"NURBS\"; ", {{0, 100, 200}, {50, 100, 200}, {100, 100, 200}, {150, 100, 200}});
    CHECK(s.start(Set::counters() + way + seen + entity("film", "idCinematicCamera", kCues)));
    s.set("film");
    s.run(3 / 60.0);
    CHECK(s.game->hud().film && s.game->hud().fade > 0.9f && s.calls("first") == 1 && near(s.game->view().yaw, kPi / 2, 0.05f));
    s.run(1);
    CHECK(s.game->hud().fade < 0.02f && near(s.game->view().eye.x, 50, 2) && near(s.game->view().eye.z, 200) && s.game->view().yaw > kPi / 2);
    s.run(1.2);
    CHECK(!s.game->hud().film && s.calls("first") == 1);
}

TEST(cameras_of_menus_are_left_alone) {
    Set s;
    CHECK(s.start(path("way", "", {{0, 0, 200}, {50, 0, 200}}) +
                  entity("film", "idCinematicCamera", "triggers = { num = 1; item[0] = { movement = { moveType = \"CAM_MOVE_SPLINE\"; spline = { path = \"way\"; } moveTime = 99999; } } }") +
                  entity("empty", "idCinematicCamera", "")));
    s.set("film"), s.set("empty");
    s.run(0.2);
    CHECK(s.game->phase() == Game::Phase::Playing && !s.game->hud().film);
}

TEST(prop_without_model_told_to_change) {
    Set s;
    std::string man = Set::man("applyAnimDelta = true;");
    man.replace(man.find("test/man.md6"), 12, "test/gone.md6");
    CHECK(s.start(Set::counters() + man));
    s.set("walk");
    s.run(1);
}

TEST(splines_pulled_by_their_points) {
    Entity e;
    std::string error;
    for (int n : {3, 4, 5, 9}) {
        std::vector<Vec3> points;
        for (int i = 0; i < n; ++i) points.push_back({float(i * 10), i % 2 ? 10.0f : 0.0f, 0});
        Set s;
        CHECK(s.start(path("p", "type = \"NURBS\"; ", points)));
        const Curve c = splineOf(*s.game->world().find("p"));
        CHECK(length(c.point(0) - points.front()) < 0.01f && length(c.point(c.length()) - points.back()) < 0.01f);
        // It stays within its points and does not reach the inner ones.
        for (float t = 0; t < 0.8f; t += 0.05f) CHECK(c.point(c.length() * t).y < (n == 3 ? 5.5f : 8) && c.point(c.length() * t).y > -0.5f);
    }
}

TEST(music_of_script_functions) {
    const auto m = readMusicCues(
        "object o { void init(); };\nvoid o::init() { $s.setSoundShader( @sound( \"music/no\" ) ); }\n"
        "void Reveal( entity a, entity b ) {\n\t// $s.setSoundShader( @sound( \"music/old\" ) );\n\tsys.wait( 1.5 );\n\t$s.setSoundShader( @sound( \"music/new\" ) );\n\tsys.wait (0.5);\n\t$s.on();\n"
        "\t$t.setSoundShader( @sound( \"door\" ) );\n\t$s.setSoundShader( @sound( \"music/then\" ) );\n}\nvoid quiet() { sys.wait( 1 ); }\nvoid cut() { $s.setSoundShader( @sound( \"music/");
    CHECK(m.size() == 1 && m.count("reveal"));
    if (!m.count("reveal")) return;
    const std::vector<MusicCue>& c = m.at("reveal");
    CHECK(c.size() == 2 && c[0].sound == "music/new" && near(c[0].seconds, 1.5f) && c[1].sound == "music/then" && near(c[1].seconds, 2));
}

TEST(what_goes_on_and_on_in_a_film_ends_with_it) {
    Set s;
    CHECK(s.start(Set::counters() + Set::camera("film", "fly")));
    s.set("film");
    Sounding heard;
    s.run(1), heard.hear(*s.game);
    CHECK(heard.of("engine") == 1);
    s.run(1.5), heard.hear(*s.game);
    CHECK(s.game->phase() == Game::Phase::Playing && heard.of("engine") == 0);
}
