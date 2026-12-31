// Plays the cinematics of the levels and moves their cast; see timeline.h and actors.h. A cinematic is a camera that
// plays a clip (idAnimCamera) or flies along splines (idCinematicCamera). Its actors are set off by the level at the
// same moment, so one clock serves all. What a film cannot do for want of a clip is left to Game's black picture.
#include <algorithm>

#include "engine/game/cinematic/actors.h"
#include "engine/game/play/part.h"

namespace rage::game {
namespace {

constexpr float kStep = 1.0f / kTicksPerSecond;
constexpr int kHold = 6;               // steps the last picture stays for another film to follow
constexpr float kSkipAfter = 0.4f;     // seconds; whoever still holds the button did not mean it
constexpr float kDrawWithin = 8000;    // units; a body further away is a dot
constexpr float kGripNear = 40, kRide = 300;  // units; from the camera to what one takes hold of, and what counts as far away
constexpr float kGameFov = 80;         // what the films go back to at their end: the player's own
constexpr uint64_t kFilmSound = 1ull << 43;  // owner of sounds of the camera
constexpr const char* kFaceShapes = "slowdrawl";

class FilmPart : public GamePart {
public:
    const char* name() const override { return "films"; }
    void classes(World& world) override { registerCinematicClasses(world); }

    void begin(Game& g) override {
        world_ = &g.world();
        const GameAssets& a = g.assets();
        sources_.model = [&a](const std::string& def) { return a.model(def); };
        sources_.prop = [&a](const std::string& name) {
            const auto it = a.props.find(name);
            return it == a.props.end() ? kNone : it->second;
        };
        sources_.anims = a.anims;
        if (a.game && a.clips) line_ = peopleFromGame(a.game, a.clips, *a.decls, {}).line;
        if (const Field* d = a.decls->find("visemeset", kFaceShapes))
            if (const Field* list = d->find("visemes"))
                for (const Field& v : list->children) shapes_.push_back(v.text("alias"));
        for (const Entity& e : g.world().entities())
            if (e.className == "idAnimated_AnimWeb") {
                actors_.emplace_back(e.id, e, *a.decls, sources_);
                actors_.back().follow(g.world(), *a.decls, sources_);
            }
        addRides(g);
    }

    void step(Game& g, const GameInput& in) override {
        World& world = g.world();
        for (CastMember& a : actors_) {
            a.follow(world, *g.assets().decls, sources_);
            const Entity& e = *world.get(a.entity());
            for (const AnimEvent* event : a.events(world))
                if (e.active) act(g, *event, &a);
        }
        carry(world);
        for (size_t i = 0; i < music_.size();) {
            if (world.seconds() < music_[i].first) {
                ++i;
                continue;
            }
            g.music(music_[i].second, false);
            music_.erase(music_.begin() + std::ptrdiff_t(i));
        }
        puffs_.erase(std::remove_if(puffs_.begin(), puffs_.end(), [&](const Puff& p) { return world.seconds() > p.born + double(p.life); }), puffs_.end());
        if (speaker_ && world.seconds() > spokenAt_ + double(said_.seconds)) speaker_ = nullptr, said_ = {};
        stepFilm(g, in);
    }

    void event(Game& g, const Event& e) override {
        if (e.type == Event::Type::Signal && e.text == "film on" && e.entity == film_.camera) film_.held = false;
        if (e.type != Event::Type::ScriptCall || e.text.compare(0, 12, "music_level_") == 0) return;
        const auto it = g.assets().music.find(lowerName(e.text));
        if (it == g.assets().music.end()) return;
        music_.clear();
        for (const MusicCue& c : it->second) music_.push_back({g.world().seconds() + double(c.seconds), c.sound});
    }

    bool film(Game& g, EntityId id, const std::string& animation) override {
        World& world = g.world();
        const Entity* e = world.get(id);
        if (!e) return false;
        Film f;
        if (e->className == "idCinematicCamera") {
            f.flight = std::make_shared<CameraFlight>();
            // The layer may have gone off since, so look among all.
            const auto find = [&world](const std::string& name) -> const Entity* {
                for (const Entity& o : world.entities())
                    if (!name.empty() && sameName(o.name, name)) return &o;
                return nullptr;
            };
            if (!f.flight->read(*e, find)) return false;
            f.seconds = f.flight->seconds();
        } else if (!read(*e, animation, f)) {
            return false;
        }
        const bool follows = film_.running || holdFor_ > 0;
        if (!follows) before_ = g.view(), fade_.set(0);
        fov_.set(fov(float(e->fields.number("initialFov", kGameFov))));
        f.camera = id;
        f.hands = world.find(e->fields.text("cinematicHands")) ? world.find(e->fields.text("cinematicHands"))->id : kNoEntity;
        f.blendIn = follows ? 0 : clampf(float(e->fields.number("initialBlendTime")) / 1000, 0, 10);
        f.blendOut = clampf(float(e->fields.number("exitBlendTime")) / 1000, 0, 10);
        // Some wait until the picture has moved over to them.
        f.start = int64_t(world.tick());
        if (!e->fields.boolean("startCamAnimImmediately", true)) f.start += int64_t(f.blendIn * kTicksPerSecond);
        f.shown = int64_t(world.tick());
        f.running = true;
        f.held = !f.flight && e->fields.boolean("shouldPauseOnStart");
        film_ = std::move(f);
        // One that begins in the black would else show its first picture for a step before that.
        for (const FilmEvent& e : film_.events) {
            if (e.at > 0 || film_.held) break;
            if (e.event->type == "ae_cameraFade" && !(numberOf(*e.event, 2, 0) > 0)) fade_.set(clampf(numberOf(*e.event, 1, 0), 0, 1));
        }
        holdFor_ = 0;
        released_ = false;
        return true;
    }

    void state(StateIo& io) override {
        uint8_t layout = 1, n = uint8_t(std::min<size_t>(grips_.size(), kMostGrips));
        io.io(layout);
        if (layout != 1) return io.fail();
        io.io(n);
        if (n > kMostGrips) return io.fail();
        grips_.resize(n);
        for (Grip& p : grips_) {
            io.io(p.thing), io.io(p.holder), io.io(p.hand), io.io(p.at), io.io(p.axis.x), io.io(p.axis.y), io.io(p.axis.z);
            const float turned = lengthSq(p.axis.x) + lengthSq(p.axis.y) + lengthSq(p.axis.z);
            if (io.reading() && !(lengthSq(p.at) < 1e8f && turned > 2.9f && turned < 3.1f)) return grips_.clear(), io.fail();
        }
    }

    bool hurry() override { return film_.running && film_.fast; }
    const char* prompt() override { return film_.running && !film_.fast ? "Skip" : nullptr; }
    std::string subtitle(const StringTable& strings) override { return speaker_ ? subtitlePart(strings.get(said_.textKey), said_, float(world_->seconds() - spokenAt_)) : std::string(); }

    const GameView* view(float ahead) override {
        if (!film_.running && holdFor_ <= 0) return nullptr;
        const double now = world_->seconds() - double((1 - ahead) * kStep);
        const double shown = now - double(film_.shown) / kTicksPerSecond;
        view_ = cameraAt(film_.running ? float(now - double(film_.start) / kTicksPerSecond) : film_.seconds);
        view_.fade = std::max(film_.flight ? view_.fade : 0, fade_.at(now));
        if (!film_.flight) view_.fovY = fov_.at(now);
        if (film_.fast) return view_.fade = 1, &view_;
        if (shown < double(film_.blendIn)) view_ = blendViews(before_, view_, float(shown) / film_.blendIn);
        if (!film_.running && film_.blendOut > 0) view_ = blendViews(view_, back_, 1 - (float(holdFor_) - ahead) * kStep / film_.blendOut);
        return &view_;
    }

    void standing(std::vector<Standing>& out) const override { out.insert(out.end(), standing_.begin(), standing_.end()); }

    void draw(Game& g, DynamicFrame& frame, float ahead) override {
        World& world = g.world();
        const GameView v = g.view();
        standing_.clear();
        for (CastMember& a : actors_) {
            const Entity& e = *world.get(a.entity());
            if (!e.present() || !a.model() || (g.people() && g.people()->carries(e.id))) continue;
            if (!film_.running && lengthSq(e.origin - v.eye) > kDrawWithin * kDrawWithin) continue;
            const bool speaks = speaker_ == &a;
            a.pose(world, (1 - ahead) * kStep, speaks ? [&](const Skeleton& s, Pose& p) { talk(g, a, s, p, world.seconds() - double((1 - ahead) * kStep)); } : std::function<void(const Skeleton&, Pose&)>());
            a.draw(frame, e);
            if (Standing s; a.standing(e, s)) standing_.push_back(s);
        }
        const uint32_t glow = g.assets().effects.glow;
        if (glow == kNone) return;
        const double now = world.seconds() - double((1 - ahead) * kStep);
        for (const Puff& p : puffs_) {
            const float t = clampf(float(now - p.born) / p.life, 0, 1), size = p.size * (0.5f + t);
            const Vec3 at = p.at + p.speed * (t * p.life), x = normalize(v.eye - at, {1, 0, 0});
            const Vec3 y = normalize(cross(std::fabs(x.z) < 0.99f ? Vec3{0, 0, 1} : Vec3{1, 0, 0}, x)), z = cross(x, y);
            Mat4 m;
            const Vec3 rows[4] = {x, y * size, z * size, at};
            for (int i = 0; i < 4; ++i) m.m[i * 4] = rows[i].x, m.m[i * 4 + 1] = rows[i].y, m.m[i * 4 + 2] = rows[i].z;
            Vec4 tint = p.tint;
            tint.w *= 1 - t;
            frame.add(glow, m).tint = tint;
        }
    }

private:
    struct Film {
        bool running = false, fast = false;
        bool held = false;  // stands still at its first picture until the camera is set off again
        EntityId camera = kNoEntity, hands = kNoEntity;
        Vec3 origin;
        Axis axis;
        const CharacterModel* model = nullptr;
        std::shared_ptr<const AnimClip> clip;
        std::shared_ptr<CameraFlight> flight;  // instead of the clip
        int joint = -1;
        float seconds = 0, blendIn = 0, blendOut = 0;
        int64_t start = 0, shown = 0;  // steps of the World
        double done = 0;               // events before this have happened
        std::vector<FilmEvent> events;
    };
    struct Puff {
        Vec3 at, speed;
        double born = 0;
        float life = 1, size = 10;
        Vec4 tint;
    };

    // Something of the level in the hand of a figure, as it was when the hand closed around it.
    struct Grip {
        std::string thing, holder, hand;
        Vec3 at;
        Axis axis;
        uint32_t since = ~0u;  // PosedLogic::version then; not saved
    };
    static constexpr size_t kMostGrips = 16;

    static bool handOf(World& world, CastMember& a, const std::string& name, Vec3& at, Axis& axis) {
        const Entity* e = world.get(a.entity());
        Mat4 m;
        a.pose(world, 0);
        if (!e || !a.tag(*e, name, m)) return false;
        const auto row = [&m](int i) { return Vec3{m.m[i * 4], m.m[i * 4 + 1], m.m[i * 4 + 2]}; };
        at = row(3), axis = {normalize(row(0)), normalize(row(1)), normalize(row(2))};
        return true;
    }

    void take(World& world, CastMember& holder, const std::string& thing, const std::string& hand) {
        const Entity* e = world.find(thing);
        Grip p;
        Vec3 at;
        Axis axis;
        if (!e || e->id == holder.entity() || !handOf(world, holder, hand, at, axis)) return;
        letGo(thing);
        if (const PosedLogic* l = posedOf(world.get(holder.entity()))) p.since = l->version;
        if (grips_.size() >= kMostGrips) return;
        p.thing = thing, p.holder = world.get(holder.entity())->name, p.hand = hand;
        p.at = axis.toLocal(e->origin - at), p.axis = {axis.toLocal(e->axis.x), axis.toLocal(e->axis.y), axis.toLocal(e->axis.z)};
        grips_.push_back(std::move(p));
    }
    void letGo(const std::string& thing) {
        grips_.erase(std::remove_if(grips_.begin(), grips_.end(), [&](const Grip& p) { return sameName(p.thing, thing); }), grips_.end());
    }
    void carry(World& world) {
        for (size_t i = 0; i < grips_.size();) {
            Grip& p = grips_[i];
            const Entity *e = world.find(p.thing), *by = world.find(p.holder);
            const PosedLogic* l = by ? posedOf(world.get(by->id)) : nullptr;
            if (p.since == ~0u && l) p.since = l->version;
            // Called to do something else, it comes with empty hands: it has put away what it was not told to let go of.
            if (e && l && l->version != p.since) {
                world.setHidden(e->id, true);
                grips_.erase(grips_.begin() + std::ptrdiff_t(i));
                continue;
            }
            ++i;
            if (!e || !by || !e->active) continue;
            for (CastMember& a : actors_) {
                Vec3 at;
                Axis axis;
                if (a.entity() == by->id && handOf(world, a, p.hand, at, axis)) world.setTransform(e->id, at + axis.toWorld(p.at), axis * p.axis);
            }
        }
    }

    static float fov(float degrees) { return fovFromDegrees(std::fabs(degrees - kGameFov) < 0.01f ? Game::kHipFov : degrees); }

    bool read(const Entity& e, const std::string& animation, Film& f) const {
        f.model = sources_.model ? sources_.model(e.fields.text("renderModelInfo.model")) : nullptr;
        f.clip = f.model && sources_.anims ? sources_.anims(f.model->model.def, animation, 0) : nullptr;
        f.joint = f.model ? f.model->model.skeleton.find("camera") : -1;
        f.origin = e.origin, f.axis = e.axis;
        if (!f.clip || f.joint < 0 || f.clip->framesPerSecond() <= 0) return false;
        f.seconds = f.clip->seconds();
        if (const AnimEvents* list = f.model->model.def.eventsOf(f.clip->name()))
            for (const AnimEvent& event : list->events) f.events.push_back({double(event.frame) / f.clip->framesPerSecond(), &event});
        sortByTime(f.events);
        return true;
    }

    // A film that begins at something to take hold of and leaves the player far away is a ride, for finding the way.
    void addRides(Game& g) {
        for (const Entity& e : g.world().entities()) {
            if (e.className != "idAnimCamera") continue;
            const Entity* grip = nullptr;
            for (const Entity& o : g.world().entities())
                if (o.className == "idMover" && !o.fields.text("scriptObject.type").empty() && lengthSq(o.origin - e.origin) < kGripNear * kGripNear) grip = &o;
            Film f;
            if (!grip || !read(e, e.fields.text("animationName"), f)) continue;
            for (const FilmEvent& m : f.events)
                if (m.event->type == "ae_cameraTeleportClientToViewPos")
                    if (const Vec3 to = cameraAt(f, float(m.at)).eye; lengthSq(to - e.origin) > kRide * kRide) g.addRide(grip->id, e.origin, to);
        }
    }

    GameView cameraAt(float t) { return cameraAt(film_, t); }
    GameView cameraAt(const Film& film, float t) {
        if (film.flight) return film.flight->view(clampf(t, 0, film.seconds), fov(kGameFov));
        const Skeleton& s = film.model->model.skeleton;
        film.clip->sample(std::max(0.0f, t) * float(film.clip->framesPerSecond()), s, pose_);
        modelMatrices(s, pose_, joints_);
        const float* m = joints_[size_t(film.joint)].m;
        const Axis& a = film.axis;
        return viewAlong(film.origin + a.toWorld({m[3], m[7], m[11]}), a.toWorld({m[0], m[4], m[8]}), a.toWorld({m[2], m[6], m[10]}));
    }

    void stepFilm(Game& g, const GameInput& in) {
        World& world = g.world();
        if (!film_.running) {
            if (holdFor_ > 0) --holdFor_;
            return;
        }
        if (film_.held) film_.start = int64_t(world.tick());
        const double t = double(int64_t(world.tick()) - film_.start) / kTicksPerSecond;
        // The button that jumps is where people look for it on a controller.
        const bool pressed = in.use || in.jump;
        const bool wish = pressed && released_ && double(int64_t(world.tick()) - film_.shown) * double(kStep) > double(kSkipAfter);
        if (!pressed) released_ = true;
        // The last events are on the last frame, so it counts in full.
        const bool over = t >= double(film_.seconds);
        const double to = over ? double(film_.seconds) + 1 : t;
        if (wish && !over && !film_.fast) skip(g);
        if (film_.flight)
            for (const std::string& name : film_.flight->triggers(float(film_.done), float(to))) world.activateByName(name, world.player());
        for (const FilmEvent& e : between(film_.events, film_.done, to)) act(g, *e.event, nullptr);
        film_.done = std::max(film_.done, to);
        if (over) finish(g);
    }

    // The rest goes by fast, behind a black picture and in silence. The level goes through all of it, so it comes out
    // the same.
    void skip(Game& g) {
        g.log("film skipped");
        film_.fast = true;
        for (const CastMember& a : actors_) g.hush(uint64_t(a.entity()));
        g.hush(kFilmSound);
        if (speaker_) g.speak({}, {}, uint64_t(speaker_->entity())), speaker_ = nullptr;
    }

    void finish(Game& g) {
        film_.running = false;
        g.silence(kFilmSound);
        if (film_.hands != kNoEntity) g.silence(uint64_t(film_.hands));
        holdFor_ = std::max(kHold, int(film_.blendOut * kTicksPerSecond));
        g.world().finishCinematic(film_.camera);
        back_ = GameView();
        back_.eye = g.playerEye(), back_.yaw = g.yaw(), back_.pitch = g.pitch(), back_.fovY = fov(kGameFov);
    }

    // `actor` is null for the camera's own events.
    void act(Game& g, const AnimEvent& e, CastMember* actor) {
        World& world = g.world();
        const double now = world.seconds();
        const std::string& type = e.type;
        const Entity* self = actor ? world.get(actor->entity()) : nullptr;
        if (type == "ae_trigger") return world.activateByName(parameter(e, 0), world.player());
        if (actor && type == "ae_attachEntity") return take(world, *actor, parameter(e, 0), parameter(e, 1));
        if (actor && type == "ae_detachEntity") return letGo(parameter(e, 0));
        if (!actor) {
            if (type == "ae_cameraFade") return fade_.go(clampf(numberOf(e, 1, 0), 0, 1), now, clampf(numberOf(e, 2, 0), 0, 20));
            if (type == "ae_cameraLerpToFOV") return fov_.go(fov(numberOf(e, 0, kGameFov)), now, clampf(numberOf(e, 1, 0) / 1000, 0, 20));
            if (type == "ae_cameraTeleportClientToViewPos" && film_.running) {
                const GameView v = cameraAt(float(double(int64_t(world.tick()) - film_.start) / kTicksPerSecond));
                // From where the player's eyes are down to the feet.
                g.placePlayer(v.eye - (g.playerEye() - g.playerFeet()), v.yaw);
                return;
            }
        }
        if (film_.fast || (self && !self->present())) return;
        const bool own = !self || self->id == film_.hands;  // the player's own hands sound from nowhere
        if (type.compare(0, 8, "ae_sound") == 0) return g.sound(parameter(e, 0), own ? g.playerEye() : actor->joint(*self, "head"), self ? uint64_t(self->id) : kFilmSound);
        if (type == "ae_voiceOver" && self) {
            VoiceLine line;
            if (!line_ || !line_(parameter(e, 0), 0, line)) return;
            g.speak(line.sample, actor->joint(*self, "head"), uint64_t(self->id));
            said_ = std::move(line), speaker_ = actor, spokenAt_ = now;
            // Only what the shapes move; the rest of the face stays as the clip has it.
            const Skeleton& skeleton = actor->model()->model.skeleton;
            mouth_.assign(skeleton.size(), 0);
            for (const std::string& shape : shapes_)
                if (const auto clip = g.assets().anims(actor->model()->model.def, shape, 0))
                    for (size_t j = 0; j < mouth_.size(); ++j)
                        if (clip->hasTrack(j)) mouth_[j] = uint8_t(maskWeight(skeleton.groups[Skeleton::Mouth], j) * 255 + 0.5f);
            return;
        }
        if (type == "ae_declParticle" && self && puffs_.size() < 200) {
            const bool flesh = parameter(e, 0).find("flesh") != std::string::npos;
            const Vec3 at = actor->joint(*self, parameter(e, 1));
            for (int i = 0; i < 4; ++i) {
                Puff p;
                p.at = at + Vec3{g.random(-2, 2), g.random(-2, 2), g.random(-1, 1)}, p.speed = {g.random(-9, 9), g.random(-9, 9), g.random(-4, 10)};
                p.born = now, p.life = g.random(0.5f, 1.1f), p.size = flesh ? 5 : 9;
                p.tint = flesh ? Vec4{0.1f, 0.005f, 0.005f, 0.8f} : Vec4{0.42f, 0.36f, 0.3f, 0.3f};
                puffs_.push_back(p);
            }
        }
    }

    // Moves the mouth of whoever speaks.
    void talk(Game& g, const CastMember& a, const Skeleton& skeleton, Pose& pose, double now) {
        const float in = float(now - spokenAt_);
        Pose mouth, one;
        float total = 0;
        for (const VoiceLine::Viseme& v : said_.visemes) {
            if (v.start > in) break;
            const float t = in - v.start;
            if (t >= v.seconds || v.shape < 0 || size_t(v.shape) >= shapes_.size()) continue;
            const std::shared_ptr<const AnimClip> clip = g.assets().anims ? g.assets().anims(a.model()->model.def, shapes_[size_t(v.shape)], 0) : nullptr;
            const float rise = std::min(v.fadeIn, v.seconds);
            const float w = v.weight * (t < rise ? t / rise : (v.seconds - t) / std::max(1e-3f, v.seconds - rise));
            if (!clip || !(w > 0)) continue;
            clip->sample(0, skeleton, one);
            total += w;
            if (mouth.empty()) mouth = one;
            else blendPose(mouth, one, w / total);
        }
        if (!mouth.empty()) blendPose(pose, mouth, std::min(total, 1.0f), mouth_);
    }

    CastMember::Sources sources_;
    std::vector<CastMember> actors_;
    std::vector<Standing> standing_;  // of the last picture
    World* world_ = nullptr;
    std::vector<std::pair<double, std::string>> music_;  // to put on, and when

    Film film_;
    Ramp fade_, fov_;  // by the World's seconds; they go on after a clip has ended
    int holdFor_ = 0;
    bool released_ = false;
    GameView view_, before_, back_;
    Pose pose_;
    std::vector<JointMatrix> joints_;
    std::vector<Puff> puffs_;
    std::vector<Grip> grips_;

    std::function<bool(const std::string&, uint32_t, VoiceLine&)> line_;
    std::vector<std::string> shapes_;
    std::vector<uint8_t> mouth_;  // joints they move, for the one who speaks
    const CastMember* speaker_ = nullptr;
    VoiceLine said_;
    double spokenAt_ = 0;
};

}  // namespace

std::unique_ptr<GamePart> makeFilmPart() { return std::make_unique<FilmPart>(); }

}  // namespace rage::game
