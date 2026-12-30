// What a hit and being close to death look and sound like.
#include "engine/game/play/tests/rig.h"

using namespace rig;

namespace {

struct Felt {
    std::map<std::string, std::string> files;
    DeclLibrary decls;
    SenseAssets assets;
    Senses senses;
    std::vector<std::string> played;
    std::map<std::string, float> hums;  // of the last step
    std::map<std::string, int> steps;   // that something was humming

    Felt() : decls([this](const std::string& type, const std::string& name, std::string& text) {
        const auto it = files.find(type + "/" + name);
        return it != files.end() && (text = it->second, true);
    }) {
        files["playerprops/player/default"] =
            "{ edit = { sounds = { sndHeartBeatLub = \"lub\"; sndHeartBeatDub = \"dub\"; sndAlmostDead = \"drone\"; sndBreatheHeavy = \"heavy\"; sndBreatheMedium = \"medium\";"
            " sndPainSmall = \"small\"; sndPainMedium = \"middle\"; sndPainLarge = \"large\"; } damageFeedback = { dryGainEnd = -10; } } }";
        files["damage/blast"] = "{ edit = { blur = 4; blurTime = 1000; doubleVision = 44; doubleVisionTime = 200; intensity = \"DAMAGEINTENSITY_HEAVY\"; } }";
        files["damage/fire"] = "{ edit = { intensity = \"DAMAGEINTENSITY_NONE\"; } }";
        files["damage/shot"] = "{ edit = { feedbackScreenEffects = { feedbackSmall = { parms = { screenDamageMtr = \"splat\"; screenDamageTime = 1; fadeOutTime = 1; screenDamageFrames = 4;"
                               " screenDamageSize = { x = 360; y = 720; } numQuads = 2; } radius = 100; } } } }";
        for (const char* name : {"textures/guis/damage_feedback/border_overlay_quarter", "textures/guis/damage_feedback/ring_tech", "textures/guis/damage_feedback/ring_ramp", "textures/particles/blood/screen/screensplat01_page"}) {
            Texture t;
            t.name = name, t.width = t.height = 4;
            t.data.resize(layoutMips(t, 1), 255);
            assets.images.add(name, std::move(t));
        }
        Scene scene;
        assets.images.bind(scene);
        CHECK(scene.textures.size() == 4);
        senses.begin(decls, assets, "");
    }
    void run(double seconds, float health, bool alive = true, bool shown = true) {
        for (int n = int(seconds * 60 + 0.5); n > 0; --n) {
            hums.clear();
            senses.step(1 / 60.0f, {health, alive, false, shown}, {[&](const std::string& s, float) { played.push_back(s); }, [&](int, const std::string& s, float db) { hums[s] = db, ++steps[s]; }});
        }
    }
    int heard(const std::string& s) const { return int(std::count(played.begin(), played.end(), s)); }
    ScreenEffects picture() const {
        ScreenEffects e;
        senses.draw(e);
        return e;
    }
    static int count(const ScreenEffects& e, ScreenPicture::Kind kind) {
        return int(std::count_if(e.pictures.begin(), e.pictures.end(), [&](const ScreenPicture& p) { return p.kind == kind; }));
    }
};

using Kind = ScreenPicture::Kind;

}  // namespace

TEST(who_is_well_sees_and_hears_nothing) {
    Felt f;
    f.run(5, 1);
    CHECK(f.played.empty() && f.steps.empty() && !f.picture().active() && f.senses.worldDb() == 0);
}

TEST(the_heart_beats_faster_the_closer_death_is) {
    Felt a, b;
    a.run(1, 0.35f), b.run(1, 0.05f);
    a.played.clear(), b.played.clear();
    a.run(10, 0.35f), b.run(10, 0.05f);
    CHECK(a.heard("lub") >= 9 && a.heard("lub") <= 11 && std::abs(a.heard("lub") - a.heard("dub")) <= 1);
    CHECK(b.heard("lub") >= 16 && b.heard("lub") <= 19);
    CHECK(a.hums.count("heavy") && !a.hums.count("drone") && !a.hums.count("medium"));
    CHECK(b.hums.count("drone") && b.hums["heavy"] > a.hums["heavy"]);
    CHECK(b.senses.worldDb() < a.senses.worldDb() && b.senses.worldDb() >= -10);
    CHECK(Felt::count(b.picture(), Kind::Border) == 1 && b.picture().pictures[0].strength > a.picture().pictures[0].strength && b.picture().pictures[0].strength <= 0.85f);
    // It is over when he is well again, and when he is dead.
    b.run(3, 1);
    CHECK(b.hums.empty() && !b.picture().active() && b.senses.worldDb() > -0.1f);
    a.run(0.1, 0, false);
    CHECK(a.hums.empty());
}

TEST(a_hit_shows_where_from_and_for_how_long_the_data_says) {
    Felt f;
    f.senses.struck(0.3f, 0.5f * kPi, "blast");
    f.run(1 / 60.0, 1);
    ScreenEffects e = f.picture();
    CHECK(f.heard("large") == 1 && e.blur > 3.5f && e.blur <= 4 && length(Vec3{e.doubleVision.x, e.doubleVision.y, 0}) < 0.06f);
    CHECK(Felt::count(e, Kind::Ring) == 1 && Felt::count(e, Kind::Spike) == 1 && Felt::count(e, Kind::Edge) == 1);
    for (const ScreenPicture& p : e.pictures)
        if (p.kind == Kind::Edge) CHECK(std::fabs(p.at.x) < 1e-4f && std::fabs(p.at.y - 0.5f) < 1e-4f);  // from the left
    f.run(0.5, 1);
    CHECK_NEAR(f.picture().blur, 2, 0.1);
    f.run(1.5, 1);
    CHECK(!f.picture().active());
    // Fire is all around, and other hits come from nowhere.
    f.senses.struck(0.02f, 0, "fire"), f.senses.struck(0.02f, Senses::kNowhere, "");
    CHECK(Felt::count(f.picture(), Kind::Ring) == 0 && f.picture().active());
}

TEST(a_burst_is_one_mark_and_one_cry) {
    Felt f;
    for (int i = 0; i < 6; ++i) f.senses.struck(0.02f, 0.02f * float(i), ""), f.run(0.05, 1);
    CHECK(Felt::count(f.picture(), Kind::Ring) == 1 && f.heard("small") == 1);
    for (int i = 0; i < 40; ++i) f.senses.struck(0.02f, float(i), "");
    CHECK(Felt::count(f.picture(), Kind::Ring) <= 4);
}

// Red over a quarter of the picture is a flash: three in a second are the most, whoever strikes and however often.
TEST(many_who_strike_at_once_do_not_make_the_edges_flash) {
    Felt f;
    std::vector<double> came;
    float before = 0;
    for (int i = 0; i < 300; ++i) {
        if (i % 5 == 0) f.senses.struck(0.05f, std::remainder(float(i) * 0.7f, 2 * kPi), "");
        f.run(1 / 60.0, 1);
        const ScreenEffects e = f.picture();
        float red = 0;
        for (const ScreenPicture& p : e.pictures)
            if (p.kind == Kind::Edge || p.kind == Kind::Border) red += p.strength;
        if (red > before + 0.05f) came.push_back(i / 60.0);
        before = red;
        CHECK(Felt::count(e, Kind::Ring) >= 1);
    }
    CHECK(came.size() >= 8);
    for (size_t i = 3; i < came.size(); ++i) CHECK(came[i] - came[i - 3] >= 1);
}

TEST(blood_of_somebody_close_lands_on_the_screen) {
    Felt f;
    f.senses.splash("shot", Senses::Splash::Small, 101);
    f.senses.splash("shot", Senses::Splash::Gib, 10);   // not in the data
    f.senses.splash("no such", Senses::Splash::Small, 10);
    CHECK(!f.picture().active());
    f.senses.splash("shot", Senses::Splash::Small, 50);
    const ScreenEffects e = f.picture();
    CHECK(Felt::count(e, Kind::Splat) == 2);
    CHECK_NEAR(e.pictures[0].half.x, 0.25, 1e-4);
    CHECK_NEAR(e.pictures[0].rect.z, 0.25, 1e-4);
    for (int i = 0; i < 50; ++i) f.senses.splash("shot", Senses::Splash::Small, 50);
    CHECK(f.picture().pictures.size() <= 10);
    f.run(2.1, 1);
    CHECK(!f.picture().active());
}

TEST(all_of_it_can_be_turned_down) {
    Felt f;
    f.senses.setAmount(0);
    f.senses.struck(0.3f, 1, "blast"), f.senses.splash("shot", Senses::Splash::Small, 50);
    f.run(3, 0.1f);
    CHECK(!f.picture().active() && !f.senses.showsHits() && f.steps.empty() && f.heard("lub") == 0 && f.senses.worldDb() == 0);
    CHECK(f.heard("large") == 1);  // a cry is not a matter of the picture
    f.senses.setAmount(0.5f);
    f.run(1, 0.1f);
    const float half = f.picture().pictures.at(0).strength;
    f.senses.setAmount(1);
    CHECK(half < 0.6f * f.picture().pictures.at(0).strength);
    // Nor in a cinematic.
    f.run(1, 0.1f, true, false);
    CHECK(!f.picture().active() && f.hums.empty());
}

TEST(a_game_without_any_of_it_goes_on) {
    Rig r;
    CHECK(r.start(""));
    r.game->hurtPlayer(80, {100, 0, 50}, kNoEntity, "no such");
    r.run(2);
    DynamicFrame frame;
    r.game->draw(frame);
    CHECK(r.game->playerAlive() && !r.game->hud().hurtShown && frame.screen.pictures.empty());
    r.game->hurtPlayer(1e6f, {}, kNoEntity);
    r.run(1);
}

TEST(the_game_tells_where_a_hit_came_from) {
    Rig r;
    Texture t;
    t.width = t.height = 4;
    t.data.resize(layoutMips(t, 1), 255);
    for (const char* name : {"textures/guis/damage_feedback/ring_tech", "textures/guis/damage_feedback/ring_ramp"}) r.assets.senses.images.add(name, t);
    Scene scene;
    r.assets.senses.images.bind(scene);
    CHECK(r.start(""));
    r.game->hurtPlayer(10, r.game->playerEye() + Vec3{0, 100, 0}, kNoEntity);
    r.run(0.1);
    DynamicFrame frame;
    r.game->draw(frame);
    CHECK(r.game->hud().hurtShown && frame.screen.pictures.size() == 2);
    if (!frame.screen.pictures.empty()) CHECK_NEAR(frame.screen.pictures[0].turn, -kPi / 2, 1e-3);
}
