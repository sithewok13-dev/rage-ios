// The start of the game: waking up in the Ark, the way out, and the ride to Hagar as Dan's passenger. The level sets all
// of it off by itself; what belongs to it here is the screen with the date, the voice of the Ark, the hands that are
// not there yet, and the vehicles that drive by orders; see ride.h.
//
// There is no saving during the ride. Saved while Dan waits for the player, he waits again.
#include <algorithm>
#include <cmath>

#include "engine/game/cinematic/actors.h"
#include "engine/game/opening/opening_classes.h"
#include "engine/game/opening/ride.h"
#include "engine/game/play/part.h"
#include "engine/game/vehicle/vehicle_ai.h"

namespace rage::game {
namespace {

constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr float kDateSeconds = 6, kFadeIn = 1.5f;
constexpr float kReachSeat = 130;
constexpr Vec3 kDoor{0, -40, 40};  // where one gets in
constexpr float kDrawWithin = 9000, kDriveWithin = 14000;
constexpr float kSkipAfter = 0.4f;
constexpr const char* kSeat = "passenger";       // tag of the vehicle's model
constexpr Vec3 kSeatEye{0, -17, 39};             // if it has none
constexpr float kLookAside = 2.2f;
constexpr uint64_t kLineSound = 1ull << 44;      // owner of what is said here
constexpr const char* kDoorClip = "open";

RigidTransform placeOf(Vec3 origin, const Axis& a) {
    // From the three axes to a turn.
    const float t = a.x.x + a.y.y + a.z.z;
    Quat q;
    if (t > 0) q = {a.y.z - a.z.y, a.z.x - a.x.z, a.x.y - a.y.x, 1 + t};
    else if (a.x.x > a.y.y && a.x.x > a.z.z) q = {1 + a.x.x - a.y.y - a.z.z, a.y.x + a.x.y, a.z.x + a.x.z, a.y.z - a.z.y};
    else if (a.y.y > a.z.z) q = {a.y.x + a.x.y, 1 + a.y.y - a.x.x - a.z.z, a.z.y + a.y.z, a.z.x - a.x.z};
    else q = {a.z.x + a.x.z, a.z.y + a.y.z, 1 + a.z.z - a.x.x - a.y.y, a.x.y - a.y.x};
    return {normalize(q), origin};
}
Axis axisOf(Quat q) { return {rotate(q, {1, 0, 0}), rotate(q, {0, 1, 0}), rotate(q, {0, 0, 1})}; }

class OpeningPart : public GamePart {
public:
    const char* name() const override { return "opening"; }
    void classes(World& w) override { registerOpeningClasses(w); }

    void state(StateIo& io) override {
        uint8_t version = 2;
        io.io(version);
        if (version != 1 && version != 2) return io.fail();
        io.io(noHands_);
        if (version > 1) io.io(asked_);
        bool waits = stage_ == Stage::Waiting;
        io.io(waits);
        if (io.failed()) noHands_ = waits = false, asked_.clear();
        if (waits) stage_ = Stage::Waiting;
    }

    void begin(Game& g) override {
        World& world = g.world();
        const GameAssets& a = g.assets();
        films_ = g.part("films");
        if (a.game && a.clips) line_ = peopleFromGame(a.game, a.clips, *a.decls, {}).line;
        for (const Entity& e : world.entities())
            if (e.className == "idDoor_Animated") addDoor(g, e);
        if (!g.story() || !openingUnderWay(world.jobs(), a.map)) return void(stage_ = Stage::Before);
        roads_.build(pathsForVehicles(world));
        for (const auto& [name, kind] : a.openingCars) {
            const Entity* e = world.find(name);
            if (!e || !e->actor) continue;
            Driven d;
            d.entity = e->id, d.car = std::make_unique<Game::Car>(*kind, a.solids.model());
            d.car->entity = e->id;
            d.mine = e->actor->kind == ActorKind::PlayerVehicle;
            d.driver = !d.mine;  // Dan is not there yet
            d.car->vehicle.place(e->origin, std::atan2(e->axis.x.y, e->axis.x.x));
            vehicles_.push_back(std::move(d));
        }
        for (const Entity& e : world.entities()) {
            RideOrders orders;
            if (e.className != "idVehicleAI" || !e.active || !onlyInOpening(e.layers) || !readRideOrders(e.fields, orders)) continue;
            for (Driven& d : vehicles_)
                if (!d.ride && sameName(world.get(d.entity)->name, orders.vehicle)) d.orders = e.id, d.ride = std::make_unique<Ride>(orders, world, roads_);
        }
        if (stage_ != Stage::Waiting) return;
        if (Driven* d = own(); d && d->ride) d->driver = true;  // his orders come again soon
        else stage_ = Stage::Before;
    }

    void step(Game& g, const GameInput& in) override {
        const bool pressed = in.use || in.jump;
        if (!pressed) released_ = true;
        const bool press = pressed && released_ && !held_;
        held_ = pressed;
        shown_ += kStep;
        if (said_ > 0 && (said_ -= kStep) <= 0) caption_.clear(), speaker_.clear();
        stepDate(g, press);
        if (!asked_.empty() && (said_ <= 0 || hurrying())) {
            const std::string name = std::exchange(asked_, {});
            if (const Entity* e = g.world().find(name)) g.world().activateTargets(*e, g.world().player());
        }
        if (noHands_ && g.inventory().count("weapon/pistol") > 0) noHands_ = false;
        Driven* const mine = own();
        if (!mine) return;
        const bool film = films_ && films_->view(1);
        if (stage_ == Stage::Entering) {
            // Without the film there is a black picture for a while, or nothing.
            if (film) seen_ = true;
            else if (seen_ || ((waited_ += kStep) > 0.1f && g.phase() != Game::Phase::Cinematic)) sit(g, *mine);
        } else if (stage_ == Stage::Leaving) {
            if (film) seen_ = true;
            else if (seen_ || (waited_ += kStep) > 0.1f) stage_ = Stage::Out;
        }
        for (Driven& d : vehicles_) drive(g, d);
        if (stage_ == Stage::Riding) ride(g, *mine, in, press);
        else if (stage_ == Stage::Waiting) offer(g, *mine, in);
        // Nothing of it counts any more. The vehicles become scenery, as they are for those who start at Hagar.
        if (arrived_ && stage_ == Stage::Out) finish(g);
    }

    // Out of the Ark, down to where the others are, and to Dan, who only calls whoever is near.
    bool goal(Game& g, Vec3& to) override {
        if (!g.playerAlive() || !g.story() || !openingUnderWay(g.world().jobs(), g.assets().map)) return false;
        if (stage_ == Stage::Waiting) {
            const Driven* const d = own();
            if (!d) return false;
            const RigidTransform at = d->car->vehicle.pose();
            return to = at.translation + rotate(at.rotation, kDoor), true;
        }
        if (stage_ != Stage::Before) return false;
        for (const char* const name : {"door_arkdoor_intro", "triggers_trigger_ghost_ambush"}) {
            const Entity* const e = g.world().find(name);
            if (!e || !e->present() || (e->className == "idTrigger" && e->logic && e->logic->idle())) continue;
            return to = e->clipBounds.valid() ? e->clipBounds.center() : e->origin, true;
        }
        return false;
    }

    void event(Game& g, const Event& e) override {
        World& world = g.world();
        const Entity* self = world.get(e.entity);
        if (!self) return;
        if (e.type == Event::Type::Teleported) {
            for (Driven& d : vehicles_)
                if (d.entity == e.entity) d.car->vehicle.place(self->origin, std::atan2(self->axis.x.y, self->axis.x.x));
            return;
        }
        if (e.type != Event::Type::Signal) return;
        if (e.text == "hands") {
            noHands_ = e.value == 0;
        } else if (e.text == "line") {
            say(g, e.text2, self->fields.text("voiceOverTalkerName"), self->origin);
        } else if (e.text == "show gui") {
            if (e.text2 == "SHOWGUI_INTRO_SEQUENCE") {
                date_ = kDateSeconds, dateEntity_ = e.entity;
                dateText_ = g.assets().strings.get(self->fields.text("guiString1"));
                shown_ = 0, released_ = false;
            } else if (e.text2 == "SHOWGUI_INVERT_QUESTION") {
                // That is in the settings here. The answer would have taken longer than what is being said, and the next
                // line comes with it.
                asked_ = self->name;
            }
        } else if (e.text == "vehicle ai") {
            for (Driven& d : vehicles_) {
                if (d.orders != e.entity || !d.ride) continue;
                if (!d.ride->active() && !d.ride->over() && d.ride->orders().fromHere) {
                    d.car->vehicle.place(self->origin, std::atan2(self->axis.x.y, self->axis.x.x));
                    moveEntity(g, d);
                }
                d.ride->trigger();
            }
        } else if (e.text == "scene step left out" && e.text2 == "action_EnterVehicle") {
            // He is the driver from now on.
            if (Driven* d = own(); d && !d->driver && !arrived_) {
                d->driver = true, d->who = e.entity;
                world.setHidden(e.entity, true);
                stage_ = Stage::Waiting;
                // The vehicle just does not reach this one, which has him start in three seconds: at the end of the film.
                world.activateByName("triggers_makedanentercar", d->entity);
                g.log("Dan sits in his buggy");
            }
        }
    }

    const GameView* view(float ahead) override {
        const GameView* film = films_ ? films_->view(ahead) : nullptr;
        if (date_ > 0) {
            view_ = film ? *film : GameView();
            view_.fade = 1;
            return &view_;
        }
        if (fadeIn_ > 0 && film) {
            view_ = *film;
            view_.fade = std::max(view_.fade, clampf((fadeIn_ - ahead * kStep) / kFadeIn, 0, 1));
            return &view_;
        }
        // He is seen to get out from the next step on; until then it is still the seat.
        if (film || !(stage_ == Stage::Riding || (stage_ == Stage::Entering && seen_) || (stage_ == Stage::Leaving && !seen_ && films_))) return nullptr;
        const Driven& d = *own();
        const RigidTransform at = d.car->vehicle.pose(ahead);
        RigidTransform seat{at.rotation, at.translation + rotate(at.rotation, kSeatEye)};
        d.car->kind->model.tag(d.car->vehicle, ahead, kSeat, seat);
        view_ = GameView();
        view_.eye = seat.translation;
        const Vec3 x = rotate(at.rotation, {1, 0, 0}), y = rotate(at.rotation, {0, 1, 0});
        // The head keeps level better than the vehicle.
        const Vec2 look = before_ + (look_ - before_) * ahead;
        view_.yaw = std::atan2(x.y, x.x) + look.x;
        const float pitch = std::asin(clampf(x.z, -1, 1)) * 0.6f, roll = -std::asin(clampf(y.z, -1, 1)) * 0.4f;
        view_.pitch = clampf(look.y + pitch * std::cos(look.x) - roll * std::sin(look.x), -1.4f, 1.4f);
        view_.roll = roll * std::cos(look.x);
        view_.fovY = 2 * std::atan(std::tan(radians(Game::kHipFov) / 2) * 9 / 16);
        view_.fade = std::max(skipping_ ? 1.0f : 0.0f, clampf(fadeRide_, 0, 1));
        return &view_;
    }
    bool hurry() override { return skipping_ || (fadeIn_ > 0 && date_ <= 0 && films_ && films_->hurry()); }
    const char* prompt() override {
        if (date_ > 0) return "Skip";
        if (stage_ != Stage::Riding) return films_ ? films_->prompt() : nullptr;
        return skipping_ ? nullptr : own()->ride->letsOut() ? "Get out" : "Skip";
    }
    std::string subtitle(const StringTable& strings) override { return stage_ == Stage::Riding || date_ > 0 || !films_ ? std::string() : films_->subtitle(strings); }

    void hud(const Game& g, HudState& h) override {
        if (date_ > 0) h.title.clear(), h.text = dateText_;
        if (h.subtitle.empty() && !caption_.empty()) h.speaker = speaker_, h.subtitle = subtitlePart(caption_, captionLine_, std::max(1.0f, captionLine_.seconds) - said_);
        if (near_ && h.prompt.empty() && !h.film && g.playerAlive()) h.prompt = "Get in";
        if (noHands_) h.weapon.clear(), h.ammo.clear(), h.fists = true, h.weapons = 0;
    }
    bool handsDown() override { return noHands_; }
    bool busy() override { return date_ > 0 || (stage_ != Stage::Before && stage_ != Stage::Waiting && stage_ != Stage::Out) || (stage_ == Stage::Out && !arrived_); }
    void vehicles(std::vector<Game::Car*>& out) override {
        for (Driven& d : vehicles_)
            if (d.there && d.driver) out.push_back(d.car.get());
    }
    void silent(std::vector<Game::Car*>& out) override {
        for (Driven& d : vehicles_)
            if (d.there && !d.driver) out.push_back(d.car.get());
    }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        World& world = g.world();
        const Vec3 eye = g.view().eye;
        for (Driven& d : vehicles_) {
            if (!d.there || lengthSq(d.car->vehicle.position() - eye) > kDrawWithin * kDrawWithin) continue;
            d.car->kind->model.draw(d.car->vehicle, ahead, d.driver, frame);
            if (g.assets().effects.glow != kNone) d.car->trail.draw(d.car->kind->model, d.car->vehicle, ahead, eye, g.assets().effects.glow, frame);
        }
        for (const Door& d : doors_) {
            Entity* e = world.get(d.entity);
            const AnimatedDoorLogic* logic = animatedDoorOf(e);
            if (!logic || !e->present() || d.model->mesh == kNone || lengthSq(e->origin - eye) > kDrawWithin * kDrawWithin) continue;
            const float t = logic->opened() ? std::max(0.0f, logic->seconds(world) - (1 - ahead) * kStep) : 0;
            const Skeleton& s = d.model->model.skeleton;
            d.clip->sample(std::min(t, d.clip->seconds()) * float(d.clip->framesPerSecond()), s, pose_);
            modelMatrices(s, pose_, joints_);
            skinningPalette(s, joints_, palette_);
            frame.pose(frame.add(d.model->mesh, toMat4(toMatrix(placeOf(e->origin, e->axis) * RigidTransform{{}, d.model->model.def.offset}))), palette_.data(), palette_.size());
        }
    }

private:
    enum class Stage : uint8_t { Before, Waiting, Entering, Riding, Leaving, Out };
    struct Driven {
        EntityId entity = kNoEntity, orders = kNoEntity, who = kNoEntity;
        std::unique_ptr<Game::Car> car;
        std::unique_ptr<Ride> ride;
        bool mine = false, driver = false, there = true;
    };
    struct Door {
        EntityId entity;
        const CharacterModel* model;
        std::shared_ptr<const AnimClip> clip;
    };

    Driven* own() {
        for (Driven& d : vehicles_)
            if (d.mine) return &d;
        return nullptr;
    }

    void addDoor(Game& g, const Entity& e) {
        AnimatedDoorLogic* const logic = animatedDoorOf(g.world().get(e.id));
        if (!logic) return;  // the other kind, see rcbase_part.cpp
        const GameAssets& a = g.assets();
        Door d{e.id, a.model(e.fields.text("renderModelInfo.model")), nullptr};
        d.clip = d.model && a.anims ? a.anims(d.model->model.def, kDoorClip, 0) : nullptr;
        if (!d.clip) return logic->missing();
        const Skeleton& s = d.model->model.skeleton;
        d.clip->sample(0, s, pose_);
        modelMatrices(s, pose_, joints_);
        for (const Field* part : e.fields.list("collisionParts")) {
            const int joint = s.find(part->text("joint"));
            if (joint < 0 || !a.shapes) continue;
            const float* m = joints_[size_t(joint)].m;
            g.solids().add(g.world(), e.id, a.shapes(part->text("clipModel")), Vec3{m[3], m[7], m[11]} + d.model->model.def.offset,
                           {{m[0], m[4], m[8]}, {m[1], m[5], m[9]}, {m[2], m[6], m[10]}});
        }
        doors_.push_back(std::move(d));
    }

    void stepDate(Game& g, bool press) {
        fadeIn_ = std::max(0.0f, fadeIn_ - (date_ > 0 ? 0 : kStep));
        if (date_ <= 0) return;
        date_ -= kStep;
        if (press && shown_ > kSkipAfter) date_ = 0;
        if (date_ > 0) return;
        date_ = 0, fadeIn_ = kFadeIn, released_ = false;
        if (const Entity* e = g.world().get(dateEntity_)) g.world().activateTargets(*e, g.world().player());
    }

    bool hurrying() { return skipping_ || (films_ && films_->hurry()); }

    float say(Game& g, const std::string& name, const std::string& who, Vec3 at) {
        VoiceLine line;
        if (hurrying() || !line_ || !line_(name, 0, line)) return 0;
        g.log("says " + name);
        // With the player's own ears: the voices come from all around, or from next to him.
        g.speak(line.sample, lengthSq(at - g.playerEye()) < 600 * 600 ? g.view().eye : at, kLineSound);
        caption_ = g.assets().strings.get(line.textKey), speaker_ = g.assets().strings.get(who);
        if (caption_ == line.textKey) caption_.clear();  // some are only sounds
        captionLine_ = std::move(line);
        return said_ = std::max(1.0f, captionLine_.seconds);
    }

    // ---- The vehicles.

    void moveEntity(Game& g, const Driven& d) {
        const RigidTransform at = d.car->vehicle.pose();
        g.world().setTransform(d.entity, at.translation, axisOf(at.rotation));
    }

    void drive(Game& g, Driven& d) {
        World& world = g.world();
        const Entity* e = world.get(d.entity);
        d.there = e && e->present();
        // At the end the level puts another one in its place while Dan still sits there.
        if ((!d.there && !(d.mine && e && stage_ != Stage::Waiting)) || !d.ride || !d.driver) return;
        if (!d.mine) {
            // The others wait for the ride, and nobody follows them for long.
            if (stage_ != Stage::Riding && stage_ != Stage::Leaving) return;
            if (!d.ride->active() || lengthSq(d.car->vehicle.position() - own()->car->vehicle.position()) > kDriveWithin * kDriveWithin) return;
        }
        RideHooks hooks;
        const std::string speaker = e->fields.text("voiceOverNameString");
        hooks.say = [&](const std::string& line) {
            RigidTransform head = d.car->vehicle.pose();
            d.car->kind->model.tag(d.car->vehicle, 1, "player_seat_driver", head);
            return say(g, line, speaker, head.translation);
        };
        hooks.fire = [&](const std::string& name) { world.activateByName(name, d.entity); };
        hooks.playerDistance = [&] { return length(g.playerFeet() - d.car->vehicle.position()); };
        hooks.left = [&](bool removed) {
            d.driver = false;
            if (d.mine) arrived_ = true;
            if (removed) world.setHidden(d.entity, true);
        };
        const bool hidden = d.mine && !d.ride->active();
        if (hidden) {  // Dan sits there and starts by himself soon
            waiting_ += kStep;
            if (waiting_ > 5 && stage_ == Stage::Waiting) world.activate(d.orders, d.entity);
        }
        d.ride->step(d.car->vehicle, hooks, skipping_);
        d.car->trail.step(d.car->vehicle);
        for (const VehicleEvent& v : d.car->vehicle.takeEvents())
            if (!skipping_ && d.car->events.size() < 32) d.car->events.push_back(v);
        moveEntity(g, d);
    }

    // The player stands next to it.
    void offer(Game& g, Driven& d, const GameInput& in) {
        near_ = false;
        const bool use = in.use && !useHeld_;
        useHeld_ = in.use;
        if (!d.ride->takesAlong() || !g.playerAlive()) return;
        const RigidTransform at = d.car->vehicle.pose();
        const Vec3 to = at.translation + rotate(at.rotation, kDoor) - g.playerEye();
        near_ = std::hypot(to.x, to.y) < kReachSeat && std::fabs(to.z) < 110 && dot(normalize(Vec3{to.x, to.y, 0}), forwardFromAngles(g.yaw(), 0)) > 0.3f;
        if (!near_ || !use) return;
        near_ = false;
        stage_ = Stage::Entering, seen_ = false, waited_ = 0;
        climb(g, d, "enter");
    }

    // The clips for getting in and out are made in the vehicle's own space, so their entities have to be where it is.
    void climb(Game& g, const Driven& d, const std::string& kind) {
        World& world = g.world();
        const RigidTransform at = d.car->vehicle.pose();
        const Field* seat = nullptr;
        for (const Field* s : world.get(d.entity)->fields.list("seatInfo"))
            if (s->find("enterAnim")) seat = s;
        if (!seat) return;
        for (const std::string& name : seat->names(kind + "Anim")) {
            Entity* e = world.find(name);
            if (!e) continue;
            world.setTransform(e->id, at.translation, axisOf(at.rotation));
            if (e->className == "idAnimCamera") {
                world.activate(e->id, world.player());
            } else if (PosedLogic* hands = posedOf(e)) {
                const std::string web = e->fields.text("animWebParms.webDecl") + "/";
                world.setHidden(e->id, false);
                hands->change(world, *e, web + seat->text(kind + "ViaAnimRefStr"), web + seat->text(kind + "DstAnimRefStr"));
            }
        }
        hands_ = seat->names("enterAnim");
        for (const std::string& name : seat->names("exitAnim")) hands_.push_back(name);
    }
    void hideHands(World& world) {
        for (const std::string& name : hands_)
            if (Entity* e = world.find(name); posedOf(e)) world.setHidden(e->id, true);
    }

    void sit(Game& g, Driven& d) {
        World& world = g.world();
        hideHands(world);
        world.setHidden(world.player(), true);  // the passenger sets nothing off, and nothing hurts him
        d.ride->board();
        stage_ = Stage::Riding, shown_ = 0, released_ = false;
        look_ = before_ = {};
        g.log("the ride begins");
    }

    void ride(Game& g, Driven& d, const GameInput& in, bool press) {
        before_ = look_;
        look_.x = clampf(look_.x + in.yaw, -kLookAside, kLookAside), look_.y = clampf(look_.y + in.pitch, -0.8f, 0.9f);
        fadeRide_ = skipping_ ? 1 : std::max(0.0f, fadeRide_ - kStep / 0.7f);
        if (d.ride->rescues() != rescues_) rescues_ = d.ride->rescues(), fadeRide_ = skipping_ ? 1 : 0.9f, g.log("the vehicle was put back on its way");
        const RigidTransform at = d.car->vehicle.pose();
        g.placePlayer(at.translation + rotate(at.rotation, {0, -20, 4}), d.car->vehicle.yaw() + look_.x);
        if (press && shown_ > kSkipAfter && !d.ride->letsOut() && !skipping_) {
            skipping_ = true;
            g.hush(kLineSound), caption_.clear(), said_ = 0;
            g.log("ride skipped");
        } else if ((press || skipping_) && d.ride->letsOut()) {
            skipping_ = false;
            World& world = g.world();
            world.setHidden(world.player(), false);
            g.placePlayer(at.translation + rotate(at.rotation, {11, -73, 6}), d.car->vehicle.yaw());
            stage_ = Stage::Leaving, seen_ = false, waited_ = 0;
            climb(g, d, "exit");
            g.log("the ride is over");
            // The clip of the hands tells the driver; without it he has to be told.
            if (!films_) world.activate(d.orders, world.player());
        }
    }

    void finish(Game& g) {
        World& world = g.world();
        for (Driven& d : vehicles_)
            if (Entity* e = world.get(d.entity)) e->actor.reset();
        hideHands(world);
        vehicles_.clear();
        g.log("arrived at Hagar");
    }

    GamePart* films_ = nullptr;
    std::function<bool(const std::string&, uint32_t, VoiceLine&)> line_;
    bool noHands_ = false;
    std::vector<Door> doors_;

    float date_ = 0, fadeIn_ = 0;
    EntityId dateEntity_ = kNoEntity;
    std::string dateText_, caption_, speaker_;
    std::string asked_;  // a question that the game puts to the player, until the line before it is over
    VoiceLine captionLine_;
    float said_ = 0, shown_ = 0;
    bool released_ = false, held_ = false, useHeld_ = false;

    RoadNetwork roads_;
    std::vector<Driven> vehicles_;
    Stage stage_ = Stage::Before;
    bool seen_ = false, near_ = false, arrived_ = false, skipping_ = false;
    float waited_ = 0, waiting_ = 0, fadeRide_ = 0;
    int rescues_ = 0;
    Vec2 look_, before_;
    std::vector<std::string> hands_;

    GameView view_;
    Pose pose_;
    std::vector<JointMatrix> joints_, palette_;
};

}  // namespace

std::unique_ptr<GamePart> makeOpeningPart() { return std::make_unique<OpeningPart>(); }

}  // namespace rage::game
