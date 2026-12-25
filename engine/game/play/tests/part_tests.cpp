// Parts of the game that run beside it: their steps, views and state. See part.h.
#include "engine/game/play/part.h"
#include "engine/game/play/tests/rig.h"

using namespace rage;
using namespace rage::game;
using namespace rig;

namespace {

struct Watch {
    std::string calls;  // in order, without the steps
    int steps = 0, events = 0, restored = -1;
};

// Shows the cinematics called "mine" for a second, and has a class and a thing for using.
class Projector : public GamePart {
public:
    explicit Projector(Watch& w) : w_(w) {}
    const char* name() const override { return "projector"; }
    void classes(World& world) override {
        struct Lever : EntityLogic {
            const char* prompt(World&, const Entity&) override { return "Pull"; }
            void use(World& w, Entity& e, EntityId by) override { w.emit(Event::Type::Signal, e.id, by, "pulled"); }
        };
        world.registerClass("idTestLever", [] { return std::make_unique<Lever>(); });
        w_.calls += "classes ";
    }
    void begin(Game& g) override { w_.calls += g.world().player() != kNoEntity ? "begin " : "early "; }
    void step(Game& g, const GameInput&) override {
        ++w_.steps, ++count_;
        if (camera_ == kNoEntity) return;
        at_ += 1 / 60.0f;
        view_.fade = at_ > 0.5f ? 0.25f : 0;
        if (at_ > 1) g.world().finishCinematic(camera_), camera_ = kNoEntity;
    }
    void event(Game&, const Event& e) override {
        ++w_.events;
        if (e.type == Event::Type::Signal) w_.calls += e.text + " ";
    }
    bool film(Game&, EntityId camera, const std::string& animation) override {
        if (animation != "mine") return false;
        camera_ = camera, at_ = 0, view_.eye = {1, 2, 3}, view_.roll = 0.5f;
        return true;
    }
    const GameView* view(float) override { return camera_ == kNoEntity ? nullptr : &view_; }
    void state(StateIo& io) override {
        io.io(count_);
        if (io.reading()) w_.restored = count_;
    }

private:
    Watch& w_;
    EntityId camera_ = kNoEntity;
    float at_ = 0;
    int count_ = 0;
    GameView view_;
};

GameOptions with(Watch& w) {
    GameOptions o;
    o.part = [&w] { return std::make_unique<Projector>(w); };
    return o;
}

}  // namespace

TEST(a_part_takes_the_picture_and_gives_it_back) {
    Watch w;
    Rig r;
    CHECK(r.start(entity("film", "idAnimCamera", "animationName = \"mine\"; triggerWhenDone = \"after\";") + entity("after", "idTarget_Count", "call = \"after\";"), with(w)));
    CHECK(w.calls == "classes begin ");
    r.run(0.5);
    CHECK(w.steps == 30 && r.game->phase() == Game::Phase::Playing);
    const Vec3 before = r.game->playerFeet();
    r.game->world().activateByName("film", r.game->world().player());
    r.run(0.1);
    CHECK(w.events > 0 && r.game->phase() == Game::Phase::Cinematic && r.game->view().eye.y == 2 && r.game->view().roll == 0.5f && r.game->hud().fade == 0);
    r.run(0.6, forward());
    CHECK(r.game->hud().fade == 0.25f && length(r.game->playerFeet() - before) < 1);
    r.run(0.5);
    CHECK(r.game->phase() == Game::Phase::Playing && r.game->view().roll == 0 && std::fabs(r.game->view().eye.x - r.game->playerEye().x) < 1 && r.game->hud().fade < 0.01f);
    r.run(0.5, forward());
    CHECK(r.game->playerFeet().x > before.x + 20);
}

TEST(other_cinematics_are_still_passed_over_and_parts_go_on) {
    Watch w;
    Rig r;
    CHECK(r.start(entity("film", "idAnimCamera", "animationName = \"other\";"), with(w)));
    r.game->world().activateByName("film", r.game->world().player());
    r.run(1.5);
    CHECK(w.steps > 200);  // faster than time
    CHECK(w.steps == int(r.game->world().tick()));
    r.run(6);
    CHECK(r.game->phase() == Game::Phase::Playing);
}

TEST(a_thing_to_use) {
    Watch w;
    Rig r;
    CHECK(r.start(entity("lever", "idTestLever", at(80, 0, 60)), with(w)));
    r.run(0.2);
    CHECK(r.game->hud().prompt == "Pull");
    GameInput in;
    in.use = true;
    r.run(1 / 60.0, in);
    r.run(0.1);
    CHECK(w.calls == "classes begin pulled ");
}

TEST(parts_are_saved_with_the_story) {
    Watch w;
    Rig r;
    Story story(*r.assets.decls);
    story.newGame("game/test", "start");
    GameOptions o = with(w);
    o.story = &story;
    CHECK(r.start("", o));
    r.run(0.5);
    r.game->store();
    CHECK(story.extras().count("part projector game/test") == 1 && w.restored < 0);
    CHECK(r.start("", o));
    CHECK(w.restored == 30);
}

TEST(a_tilted_head) {
    GameView v;
    v.roll = 0.5f;
    // Something above the middle of the picture goes to the left when the head tilts to the right.
    const Mat4 m = viewMatrix(v);
    CHECK(m.at(0, 0) * 100 + m.at(0, 2) * 50 < -10 && m.at(1, 2) * 50 > 10);
}
